"""Runs EdgeCross engines with fake input (docs/testing.md).

Needs only Python's standard library and a built engine.
"""

import argparse
import contextlib
import json
import os
import queue
import socket
import subprocess
import sys
import tempfile
import threading
import time
from dataclasses import dataclass
from pathlib import Path

REPOSITORY = Path(__file__).resolve().parent.parent
CERTIFICATES = REPOSITORY / "engine" / "net" / "tests" / "certificates"

# Every fake machine has one monitor of this size (engine/platform/fake).
SCREEN_WIDTH, SCREEN_HEIGHT = 1920, 1080
SCREEN_WIDTH_MM = 508

# Mouse movements that work from anywhere on the screen, because the pointer
# stops at its edges. Corners do not switch, so crossings start at half height.
TO_HALF_HEIGHT = [f"move_by 0 {-SCREEN_HEIGHT}", f"move_by 0 {SCREEN_HEIGHT // 2}"]
WAY_TO_RIGHT_EDGE = [*TO_HALF_HEIGHT, f"move_by {-SCREEN_WIDTH} 0", f"move_by {SCREEN_WIDTH - 1} 0"]

# USB HID usage IDs.
KEY_A = 0x04
KEY_F12 = 0x45
KEY_LEFT_CTRL, KEY_LEFT_SHIFT, KEY_LEFT_ALT = 0xE0, 0xE1, 0xE2


def default_engine():
    """The engine to test: ENGINE_BIN, or this checkout's build."""
    if path := os.environ.get("ENGINE_BIN"):
        return Path(path)
    if sys.platform == "win32":
        return REPOSITORY / "build/windows/engine/app/Release/edgecross-engine.exe"
    return REPOSITORY / "build/linux/engine/app/edgecross-engine"


@dataclass
class FakeEvent:
    microseconds: int  # on the clock all programs on this computer share
    text: str  # for example "key 4 down"


class Engine:
    """One running engine with fake input."""

    def __init__(self, name, engine, link_file):
        self.name = name
        self.output = []  # every line it printed, to explain failures
        self._events = queue.Queue()
        self._process = subprocess.Popen(
            [str(engine), "--link", str(link_file), "--fake-input"],
            stdin=subprocess.PIPE,
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            text=True,
            encoding="utf-8",
            bufsize=1,
        )
        self._reader = threading.Thread(target=self._read, daemon=True)
        self._reader.start()

    def _read(self):
        for line in self._process.stdout:
            line = line.rstrip("\n")
            self.output.append(line)
            if line.startswith("fake "):
                _, microseconds, text = line.split(" ", 2)
                self._events.put(FakeEvent(int(microseconds), text))

    def send(self, *lines):
        """Performs input events, such as "key 4 down" or "move_by 10 0"."""
        self._process.stdin.write("".join(line + "\n" for line in lines))
        self._process.stdin.flush()

    def wait_for(self, wanted, timeout=10.0):
        """Returns the next event that is, or for which, `wanted`; skips others."""
        matches = wanted if callable(wanted) else lambda text: text == wanted
        deadline = time.monotonic() + timeout
        while True:
            try:
                event = self._events.get(timeout=max(0.0, deadline - time.monotonic()))
            except queue.Empty:
                raise TimeoutError(f"{self.name} did not print {wanted!r}. Its last lines:\n" +
                                   "\n".join(self.output[-20:])) from None
            if matches(event.text):
                return event

    def wait_for_status(self, text, count=1, timeout=10.0):
        """Waits until the engine has printed `count` lines that contain `text`."""
        deadline = time.monotonic() + timeout
        while sum(text in line for line in self.output if not line.startswith("fake ")) < count:
            if time.monotonic() > deadline:
                raise TimeoutError(f"{self.name} did not print {text!r}. Its last lines:\n" +
                                   "\n".join(self.output[-20:]))
            time.sleep(0.01)

    def events(self):
        """The texts of all fake events so far, also those wait_for() took."""
        return [line.split(" ", 2)[2] for line in list(self.output) if line.startswith("fake ")]

    def stop(self):
        """Ends its input, which stops it cleanly. Returns the exit code."""
        self._process.stdin.close()
        self._process.wait(timeout=10)
        return self._finish()

    def kill(self):
        """Ends it without any warning, like a crash."""
        self._process.kill()
        self._process.wait(timeout=10)
        self._finish()

    def _finish(self):
        self._reader.join(timeout=10)
        self._process.stdout.close()
        with contextlib.suppress(OSError):  # it may have ended before reading everything
            self._process.stdin.close()
        return self._process.returncode


class FakePair:
    """The PC with the keyboard and mouse ("windows") next to the one it
    controls ("ubuntu", on its right). Use it in a `with` statement."""

    def __init__(self, engine):
        self.engine = engine
        self._folder = tempfile.TemporaryDirectory(prefix="edgecross-")
        self.windows = None
        self.ubuntu = None

    def __enter__(self):
        with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as probe:
            probe.bind(("127.0.0.1", 0))
            port = probe.getsockname()[1]
        self._write_link_file("ubuntu", "windows", {"listen": port})
        self._write_link_file("windows", "ubuntu", {
            "connect": f"127.0.0.1:{port}",
            "layout": {"monitors": [
                {"device": "windows", "monitor": "FAKE-1", "x": 0, "y": 0},
                {"device": "ubuntu", "monitor": "FAKE-1", "x": SCREEN_WIDTH_MM, "y": 0},
            ]},
        })
        try:
            self.start_ubuntu()
            self.windows = self._start("windows")
            self.windows.wait_for_status("Monitors of ubuntu")
        except BaseException:
            self.__exit__()
            raise
        return self

    def __exit__(self, *_):
        for engine in (self.windows, self.ubuntu):
            if engine is not None:
                engine.kill()
        self._folder.cleanup()

    def start_ubuntu(self):
        self.ubuntu = self._start("ubuntu")
        self.ubuntu.wait_for_status("Waiting for the other PC")

    def cross_to_ubuntu(self):
        """Pushes the pointer past the right edge, from anywhere on the screen. It
        arrives in the middle of the other one's left edge."""
        self.windows.send(*WAY_TO_RIGHT_EDGE, "move_by 1 0")
        self.windows.wait_for("control remote")

    def cross_to_windows(self):
        """The same back, from anywhere on the other screen."""
        self.windows.send(*TO_HALF_HEIGHT, f"move_by {-2 * SCREEN_WIDTH} 0")
        self.windows.wait_for("control local")

    def _write_link_file(self, name, peer, role):
        (Path(self._folder.name) / f"{name}.json").write_text(json.dumps({
            "device_name": name,
            "certificate": str(CERTIFICATES / f"{name}.crt"),
            "private_key": str(CERTIFICATES / f"{name}.key"),
            "peer_certificate": str(CERTIFICATES / f"{peer}.crt"),
            **role,
        }), encoding="utf-8")

    def _start(self, name):
        return Engine(name, self.engine, Path(self._folder.name) / f"{name}.json")


def add_engine_option(parser: argparse.ArgumentParser):
    parser.add_argument("--engine", type=Path, default=default_engine(),
                        help="the engine to run (default: ENGINE_BIN, or this checkout's build)")
