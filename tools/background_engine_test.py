"""Tests the background engine as a running program (docs/background-engine.md).

    python tools/background_engine_test.py

ENGINE_BIN names the engine to test; without it, this checkout's build is used.
The engines use their own empty settings folder, so they never share the real
keyboard and mouse. A tray icon may appear for a moment.
"""

import json
import os
import signal
import socket
import subprocess
import sys
import tempfile
import threading
import time
import unittest
from pathlib import Path

from fake_engines import default_engine

ON_WINDOWS = sys.platform == "win32"

# Starts the engine from a process without a console, like Windows does after
# the login. Ends with 1 if the engine then has a console window.
START_WITHOUT_CONSOLE = """
import ctypes, subprocess, sys, time
engine = subprocess.Popen(sys.argv[1:])
time.sleep(1)
has_console = ctypes.windll.kernel32.AttachConsole(engine.pid)
running = engine.poll() is None
engine.kill()
engine.wait(timeout=10)  # until Windows lets go of its log file
sys.exit(1 if has_console else 0 if running else 2)
"""


class BackgroundEngineTest(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory(prefix="edgecross-")
        self.addCleanup(folder.cleanup)
        self.folder = Path(folder.name)
        self.environment = {**os.environ, "APPDATA": folder.name, "XDG_CONFIG_HOME": folder.name}
        self.settings = self.folder / ("EdgeCross" if ON_WINDOWS else "edgecross")
        self.link_file = self.settings / "link.json"
        self.endpoint = (rf"\\.\pipe\edgecross-test-{os.getpid()}-{self.folder.name}" if ON_WINDOWS
                         else str(self.folder / "engine.sock"))
        self.output = []

    def start(self):
        engine = subprocess.Popen([default_engine(), "--endpoint", self.endpoint], env=self.environment, text=True,
                                  encoding="utf-8", stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        reader = threading.Thread(target=lambda: self.output.extend(engine.stdout))

        def stop():
            engine.kill()
            engine.wait(timeout=10)
            reader.join(timeout=10)
            engine.stdout.close()

        self.addCleanup(stop)
        reader.start()
        self.wait_for_output("listening on")
        return engine

    def wait_for_output(self, text, timeout=10):
        deadline = time.monotonic() + timeout
        while not any(text in line for line in list(self.output)):
            self.assertLess(time.monotonic(), deadline, f"the engine did not print {text!r}: {self.output}")
            time.sleep(0.02)

    def ask_for_status(self):
        """What the settings app does: connect, ask, and go away."""
        return self.call("engine.status")["result"]["state"]

    def call(self, method, params=None):
        message = {"jsonrpc": "2.0", "id": 1, "method": method}
        if params is not None:
            message["params"] = params
        request = json.dumps(message).encode() + b"\n"
        if ON_WINDOWS:
            with open(self.endpoint, "r+b", buffering=0) as pipe:
                pipe.write(request)
                answer = pipe.read(4096)
        else:
            with socket.socket(socket.AF_UNIX) as connection:
                connection.connect(self.endpoint)
                connection.sendall(request)
                answer = connection.recv(4096)
        return json.loads(answer)

    def test_keeps_running_when_the_settings_app_comes_and_goes(self):
        engine = self.start()
        for _ in range(3):
            self.assertEqual(self.ask_for_status(), "running")
            time.sleep(0.1)
        self.assertIsNone(engine.poll())

    def test_a_second_engine_refuses_to_start(self):
        engine = self.start()
        second = subprocess.run([default_engine(), "--endpoint", self.endpoint], env=self.environment, timeout=10,
                                capture_output=True, text=True, encoding="utf-8")
        self.assertEqual(second.returncode, 2)
        self.assertIn("already", second.stderr)
        self.assertIsNone(engine.poll())

    def pair_with_a_device(self, name="Ubuntu", certificate="AQID"):
        """Writes paired.json before the engine starts, as pairing would."""
        self.settings.mkdir(parents=True, exist_ok=True)
        devices = json.loads((self.settings / "paired.json").read_text(encoding="utf-8")) \
            if (self.settings / "paired.json").exists() else {"devices": []}
        devices["devices"].append({"name": name, "certificate": certificate, "address": "192.0.2.1:24850"})
        (self.settings / "paired.json").write_text(json.dumps(devices), encoding="utf-8")

    def test_waits_for_pairing_without_a_problem(self):
        self.start()
        status = self.call("engine.status")["result"]
        self.assertFalse(status["setUp"])
        self.assertIsNone(status["problem"])
        self.assertEqual(status["pairing"], {"state": "idle"})
        self.assertEqual(self.call("devices.list")["result"], {"devices": []})

    def test_says_what_is_wrong_with_the_settings_file_until_it_is_fixed(self):
        self.pair_with_a_device()
        self.link_file.write_text('{"certificate": "device.crt"}', encoding="utf-8")
        engine = self.start()
        self.wait_for_output("cannot use")
        self.assertIn("pairing replaced", "".join(self.output))
        self.assertEqual(self.ask_for_status(), "running")
        self.link_file.write_text("[]", encoding="utf-8")  # another mistake, another message
        self.output.clear()
        self.wait_for_output("cannot use", timeout=20)
        self.assertIsNone(engine.poll())

    def test_tells_the_settings_app_about_a_problem_and_its_fix(self):
        self.pair_with_a_device()
        self.link_file.write_text("[]", encoding="utf-8")
        self.start()
        self.wait_for_output("cannot use")
        status = self.call("engine.status")["result"]
        self.assertTrue(status["setUp"])
        self.assertEqual(status["problem"]["kind"], "setup")
        self.assertIn("Cannot use", status["problem"]["details"])
        self.assertEqual(status["problem"]["fix"]["action"], "try-again")
        self.assertEqual(status["link"], {"phase": "disconnected"})
        self.assertEqual(self.call("problem.fix", {"action": "try-again"})["result"], {})
        self.assertEqual(self.call("problem.fix", {"action": "format-disk"})["error"]["code"], -32602)

    def test_lists_and_removes_paired_devices(self):
        self.pair_with_a_device("Ubuntu", "AQID")
        self.pair_with_a_device("Laptop", "BAUG")
        self.start()
        devices = self.call("devices.list")["result"]["devices"]
        self.assertEqual([device["name"] for device in devices], ["Ubuntu", "Laptop"])
        self.assertEqual(self.call("devices.remove", {"id": devices[0]["id"]})["result"], {})
        self.assertEqual([device["name"] for device in self.call("devices.list")["result"]["devices"]], ["Laptop"])
        on_disk = json.loads((self.settings / "paired.json").read_text(encoding="utf-8"))
        self.assertEqual([device["name"] for device in on_disk["devices"]], ["Laptop"])
        self.assertEqual(self.call("devices.remove", {"id": devices[0]["id"]})["error"]["code"], -32602)

    def test_saves_the_layout_from_the_editor(self):
        self.pair_with_a_device("Ubuntu", "AQID")
        self.start()
        layout = self.call("layout.get")["result"]
        self.assertTrue(layout["devices"][0]["here"])
        self.assertEqual(layout["devices"][1], {"name": "Ubuntu", "here": False, "connected": False, "monitors": []})
        self.assertEqual(layout["placements"], [])
        self.assertIsNone(layout["editedAt"])

        placements = [{"device": "Ubuntu", "monitor": "DP-1", "x": 600, "y": 20.5}]
        self.assertEqual(self.call("layout.set", {"placements": placements})["result"], {})
        layout = self.call("layout.get")["result"]
        self.assertEqual(layout["placements"], placements)
        self.assertEqual(layout["editedBy"], layout["devices"][0]["name"])
        on_disk = json.loads((self.settings / "layout.json").read_text(encoding="utf-8"))
        self.assertEqual(on_disk["monitors"], placements)
        self.assertEqual(self.call("layout.set", {"placements": "everywhere"})["error"]["code"], -32602)

    def test_saves_the_settings_screen_into_link_json(self):
        self.settings.mkdir(parents=True, exist_ok=True)
        self.link_file.write_text(json.dumps({"device_name": "Desk"}), encoding="utf-8")
        self.pair_with_a_device("Ubuntu", "AQID")
        self.start()
        settings = self.call("settings.get")["result"]
        self.assertEqual(settings["deadCorner"], 20)
        self.assertEqual([device["name"] for device in settings["devices"]], ["Desk", "Ubuntu"])

        changes = {"deadCorner": 40, "lockKey": "Pause", "speeds": {"Ubuntu": 1.5}}
        if not ON_WINDOWS:  # there it would change the real registry; here XDG_CONFIG_HOME is the test's
            changes["autostart"] = True
        self.assertEqual(self.call("settings.set", changes)["result"], {})
        on_disk = json.loads(self.link_file.read_text(encoding="utf-8"))
        self.assertEqual(on_disk, {"device_name": "Desk", "dead_corner": 40, "lock_key": "Pause",
                                   "speed": {"Ubuntu": 1.5}})
        settings = self.call("settings.get")["result"]
        self.assertEqual(settings["devices"][1]["speed"], 1.5)
        if not ON_WINDOWS:
            self.assertTrue(settings["autostart"])
            self.assertTrue((self.folder / "autostart" / "edgecross-engine.desktop").exists())
        refused = self.call("settings.set", {"hotkeys": {"Ubuntu": "Ctrl+Alt+F12"}})["error"]
        self.assertEqual(refused["code"], -32602)
        self.assertIn("F12", refused["message"])

    def test_logs_to_a_file_and_exports_diagnostics_without_names(self):
        self.settings.mkdir(parents=True, exist_ok=True)
        self.link_file.write_text(json.dumps({"device_name": "Zephyrine", "hotkeys": {"Ubuntu": "Ctrl+Alt+2"}}),
                                  encoding="utf-8")
        self.pair_with_a_device("Ubuntu", "AQID")
        self.start()
        log = self.settings / "logs" / "engine.log"
        # The engine answers before it has necessarily written the log.
        deadline = time.monotonic() + 5
        while not (log.exists() and "listening on" in log.read_text(encoding="utf-8")):
            self.assertLess(time.monotonic(), deadline, "the engine wrote no log")
            time.sleep(0.05)

        bundle = self.call("diagnostics.export")["result"]
        self.assertRegex(bundle["engine"]["version"], r"^\d+\.\d+\.\d+$")
        self.assertEqual(bundle["pairedDevices"], 1)
        self.assertEqual(bundle["files"]["link.json"], {"device_name": "this PC", "hotkeys": {"PC 1": "Ctrl+Alt+2"}})
        self.assertNotIn("paired.json", bundle["files"])
        self.assertIn("listening on", bundle["logs"]["engine.log"])
        text = json.dumps(bundle)
        # A name that no message contains, unlike "Desk" in "RemoteDesktop".
        for secret in ("Zephyrine", "AQID", "local-api"):
            self.assertNotIn(secret, text)

    def test_rejects_a_code_that_is_not_six_digits(self):
        self.start()
        answer = self.call("pairing.enterCode", {"address": "192.0.2.1", "code": "12345"})
        self.assertEqual(answer["error"]["message"], "The code has 6 digits.")

    @unittest.skipIf(ON_WINDOWS, "Windows has no such signal")
    def test_stops_cleanly_at_the_end_of_the_session(self):
        engine = self.start()
        engine.send_signal(signal.SIGTERM)
        self.assertEqual(engine.wait(timeout=10), 0)

    @unittest.skipUnless(ON_WINDOWS, "only Windows opens console windows")
    def test_has_no_window_when_it_starts_after_the_login(self):
        result = subprocess.run([sys.executable, "-c", START_WITHOUT_CONSOLE, default_engine(), "--endpoint",
                                 self.endpoint], env=self.environment, timeout=20,
                                creationflags=subprocess.DETACHED_PROCESS)
        self.assertEqual(result.returncode, 0)

    @unittest.skipIf(ON_WINDOWS, "would change the registry; engine/platform/windows/tests covers it")
    def test_autostart_can_be_turned_on_and_off(self):
        def autostart(choice):
            return subprocess.run([default_engine(), "--autostart", choice], env=self.environment, timeout=10,
                                  capture_output=True, text=True, check=True).stdout

        self.assertIn("off", autostart("status"))
        self.assertIn("on", autostart("on"))
        desktop_file = (self.folder / "autostart" / "edgecross-engine.desktop").read_text(encoding="utf-8")
        self.assertIn(str(default_engine().resolve()), desktop_file)
        self.assertIn("off", autostart("off"))


def ipv6_works():
    """msquic needs IPv6 sockets; some containers have none."""
    try:
        with socket.socket(socket.AF_INET6, socket.SOCK_DGRAM) as probe:
            probe.bind(("::1", 0))
        return True
    except OSError:
        return False


def free_udp_port():
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as probe:
        probe.bind(("127.0.0.1", 0))
        return probe.getsockname()[1]


class Engine:
    """A background engine with its own settings folder, for tests with two."""

    def __init__(self, test, name):
        folder = tempfile.TemporaryDirectory(prefix=f"edgecross-{name}-")
        test.addCleanup(folder.cleanup)
        self.settings = Path(folder.name) / "edgecross"
        self.settings.mkdir()
        self.port = free_udp_port()
        (self.settings / "link.json").write_text(json.dumps({"device_name": name, "listen": self.port}),
                                                 encoding="utf-8")
        self.endpoint = str(Path(folder.name) / "engine.sock")
        self.output = []
        environment = {**os.environ, "XDG_CONFIG_HOME": folder.name}
        process = subprocess.Popen([default_engine(), "--endpoint", self.endpoint], env=environment, text=True,
                                   encoding="utf-8", stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        reader = threading.Thread(target=lambda: self.output.extend(process.stdout))

        def stop():
            if process.poll() is None:
                process.kill()
            process.wait(timeout=10)
            reader.join(timeout=10)
            process.stdout.close()

        self.process = process
        test.addCleanup(stop)
        reader.start()
        deadline = time.monotonic() + 10
        while not any("listening on" in line for line in list(self.output)):
            test.assertLess(time.monotonic(), deadline, f"{name} did not start: {self.output}")
            time.sleep(0.02)

    def stop(self):
        """Ends the engine the way the end of the session does."""
        self.process.send_signal(signal.SIGTERM)
        self.process.wait(timeout=10)

    def call(self, method, params=None):
        message = {"jsonrpc": "2.0", "id": 1, "method": method, "params": params or {}}
        with socket.socket(socket.AF_UNIX) as connection:
            connection.connect(self.endpoint)
            connection.sendall(json.dumps(message).encode() + b"\n")
            return json.loads(connection.recv(65536))

    def pairing(self):
        return self.call("engine.status")["result"]["pairing"]

    def wait_for_pairing(self, test, state, timeout=15):
        deadline = time.monotonic() + timeout
        while (pairing := self.pairing())["state"] != state:
            test.assertLess(time.monotonic(), deadline, f"pairing is {pairing}, not {state}: {self.output}")
            time.sleep(0.05)
        return pairing

    def paired_names(self):
        return [device["name"] for device in self.call("devices.list")["result"]["devices"]]


def nearby(engine):
    return engine.call("devices.nearby")["result"]


# Linux only: on Windows the firewall would ask (docs/discovery.md).
@unittest.skipIf(ON_WINDOWS, "Windows Firewall asks before an engine may use multicast")
class DiscoveryTest(unittest.TestCase):
    def test_two_engines_find_each_other_and_lose_each_other(self):
        first = Engine(self, "First")
        second = Engine(self, "Second")
        deadline = time.monotonic() + 15
        while True:
            found = nearby(first)
            self.assertIsNone(found["error"])
            names = [device["name"] for device in found["devices"]]
            if "Second" in names:
                break
            self.assertLess(time.monotonic(), deadline, f"First found {found}: {first.output}")
            time.sleep(0.2)
        device = next(device for device in found["devices"] if device["name"] == "Second")
        self.assertFalse(device["paired"])
        self.assertTrue(device["compatible"])
        self.assertTrue(device["address"].endswith(f":{second.port}"), device)
        self.assertNotIn("First", names)  # not itself

        second.stop()  # says goodbye
        deadline = time.monotonic() + 10
        while "Second" in [device["name"] for device in nearby(first)["devices"]]:
            self.assertLess(time.monotonic(), deadline, "Second is still listed after it stopped")
            time.sleep(0.2)


# Linux only: paired Windows engines would start capturing the real input.
@unittest.skipIf(ON_WINDOWS, "a paired Windows engine captures the real keyboard and mouse")
@unittest.skipUnless(ipv6_works(), "QUIC needs IPv6 sockets")
class PairingTest(unittest.TestCase):
    def test_the_same_code_pairs_two_engines(self):
        alpha = Engine(self, "Alpha")
        beta = Engine(self, "Beta")
        self.assertEqual(alpha.call("pairing.showCode")["result"], {})
        code = alpha.wait_for_pairing(self, "showing")["code"]
        self.assertRegex(code, r"^\d{3} \d{3}$")
        beta.call("pairing.enterCode", {"address": f"127.0.0.1:{alpha.port}", "code": code})
        self.assertEqual(beta.wait_for_pairing(self, "paired")["device"], "Alpha")
        self.assertEqual(alpha.wait_for_pairing(self, "paired")["device"], "Beta")
        self.assertEqual(alpha.paired_names(), ["Beta"])
        self.assertEqual(beta.paired_names(), ["Alpha"])
        stored = json.loads((beta.settings / "paired.json").read_text(encoding="utf-8"))
        self.assertEqual(stored["devices"][0]["address"], f"127.0.0.1:{alpha.port}")

    def test_a_wrong_code_pairs_nobody_and_changes_the_code(self):
        alpha = Engine(self, "Alpha")
        beta = Engine(self, "Beta")
        alpha.call("pairing.showCode")
        code = alpha.wait_for_pairing(self, "showing")["code"]
        wrong = f"{(int(code.replace(' ', '')) + 1) % 1000000:06d}"
        beta.call("pairing.enterCode", {"address": f"127.0.0.1:{alpha.port}", "code": wrong})
        self.assertIn("does not match", beta.wait_for_pairing(self, "failed")["message"])
        deadline = time.monotonic() + 10
        while "was wrong" not in alpha.pairing().get("message", ""):
            self.assertLess(time.monotonic(), deadline, alpha.pairing())
            time.sleep(0.05)
        self.assertNotEqual(alpha.pairing()["code"], code)
        self.assertEqual(alpha.paired_names(), [])
        self.assertEqual(beta.paired_names(), [])

    def test_nobody_answers_at_a_wrong_address(self):
        beta = Engine(self, "Beta")
        beta.call("pairing.enterCode", {"address": f"127.0.0.1:{free_udp_port()}", "code": "123456"})
        self.assertIn("does not answer", beta.wait_for_pairing(self, "failed")["message"])


if __name__ == "__main__":
    unittest.main()
