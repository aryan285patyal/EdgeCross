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
sys.exit(1 if has_console else 0 if running else 2)
"""


class BackgroundEngineTest(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory(prefix="edgecross-")
        self.addCleanup(folder.cleanup)
        self.folder = Path(folder.name)
        self.environment = {**os.environ, "APPDATA": folder.name, "XDG_CONFIG_HOME": folder.name}
        self.link_file = self.folder / ("EdgeCross" if ON_WINDOWS else "edgecross") / "link.json"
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

    def test_notices_a_link_file_that_appears_and_one_that_changes_after_a_problem(self):
        engine = self.start()
        self.link_file.parent.mkdir()
        self.link_file.write_text("{}", encoding="utf-8")
        self.wait_for_output("cannot use")
        self.assertEqual(self.ask_for_status(), "running")
        self.link_file.write_text("[]", encoding="utf-8")  # another mistake, another message
        self.output.clear()
        self.wait_for_output("cannot use", timeout=20)
        self.assertIsNone(engine.poll())

    def test_tells_the_settings_app_about_a_problem_and_its_fix(self):
        self.start()
        self.assertIsNone(self.call("engine.status")["result"]["problem"])
        self.link_file.parent.mkdir()
        self.link_file.write_text("{}", encoding="utf-8")
        self.wait_for_output("cannot use")
        status = self.call("engine.status")["result"]
        self.assertEqual(status["problem"]["kind"], "setup")
        self.assertIn("Cannot use", status["problem"]["details"])
        self.assertEqual(status["problem"]["fix"]["action"], "try-again")
        self.assertEqual(status["link"], {"phase": "disconnected"})
        self.assertEqual(self.call("problem.fix", {"action": "try-again"})["result"], {})
        self.assertEqual(self.call("problem.fix", {"action": "format-disk"})["error"]["code"], -32602)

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


if __name__ == "__main__":
    unittest.main()
