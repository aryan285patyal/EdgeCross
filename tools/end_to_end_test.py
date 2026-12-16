"""Tests two real engines on this computer, with fake input (docs/testing.md).

    python tools/end_to_end_test.py

ENGINE_BIN names the engine to test; without it, this checkout's build is used.
"""

import random
import time
import unittest

from fake_engines import (KEY_A, KEY_F12, KEY_LEFT_ALT, KEY_LEFT_CTRL, KEY_LEFT_SHIFT, SCREEN_HEIGHT,
                          WAY_TO_RIGHT_EDGE, FakePair, default_engine)


def without_motion(events):
    return [event for event in events if not event.startswith("move_")]


def still_held(events, extra_releases=False):
    """The keys and buttons that are down at the end. Fails if one goes down
    twice in a row or, unless `extra_releases` are fine, up twice."""
    held = set()
    for event in events:
        kind, name, *state = event.split()
        if kind not in ("key", "button"):
            continue
        if state == ["down"]:
            assert (kind, name) not in held, f"{event} twice in a row"
            held.add((kind, name))
        else:
            assert extra_releases or (kind, name) in held, f"{event}, but it was not down"
            held.discard((kind, name))
    return held


class EndToEndTest(unittest.TestCase):
    def setUp(self):
        self.pair = FakePair(default_engine())
        self.pair.__enter__()
        self.addCleanup(self.pair.__exit__)

    def local_events(self):
        """What the programs on the PC with the keyboard and mouse saw."""
        prefix = "local "
        return [event[len(prefix):] for event in self.pair.windows.events() if event.startswith(prefix)]

    def test_input_arrives_in_order(self):
        windows, ubuntu = self.pair.windows, self.pair.ubuntu
        self.pair.cross_to_ubuntu()
        sent = []
        for i in range(500):
            key = KEY_A + i % 26
            sent += [f"key {key} down", f"key {key} up"]
            if i % 10 == 0:
                sent += ["button left down", "button left up", f"scroll 0 {i + 1}"]
            windows.send(*sent[-5 if i % 10 == 0 else -2:], "move_by 1 1")
        windows.send("key 40 down")
        ubuntu.wait_for("key 40 down")
        self.assertEqual(without_motion(ubuntu.events()), sent + ["key 40 down"])
        # Movements may be combined, but the pointer never goes back.
        across = [float(event.split()[1]) for event in ubuntu.events() if event.startswith("move_to ")]
        self.assertEqual(across, sorted(across))
        self.assertEqual(across[-1], 500)
        # Here, only the way to the edge was seen.
        self.assertEqual(self.local_events(), WAY_TO_RIGHT_EDGE)

    def test_the_pointer_arrives_exactly(self):
        windows, ubuntu = self.pair.windows, self.pair.ubuntu
        self.pair.cross_to_ubuntu()
        ubuntu.wait_for(f"move_to 0 {SCREEN_HEIGHT // 2}")
        windows.send("move_by 300 -40")
        x, y = map(float, ubuntu.wait_for(lambda text: text.startswith("move_to ")).text.split()[1:])
        self.assertAlmostEqual(x, 300, places=3)
        self.assertAlmostEqual(y, SCREEN_HEIGHT // 2 - 40, places=3)

    def test_keys_held_while_switching_do_not_stick(self):
        windows, ubuntu = self.pair.windows, self.pair.ubuntu
        windows.send(f"key {KEY_LEFT_SHIFT} down")
        self.pair.cross_to_ubuntu()
        windows.send(f"key {KEY_LEFT_SHIFT} up", f"key {KEY_A} down")
        ubuntu.wait_for(f"key {KEY_A} down")
        self.pair.cross_to_windows()
        ubuntu.wait_for(f"key {KEY_A} up")
        self.assertEqual(without_motion(ubuntu.events()), [f"key {KEY_A} down", f"key {KEY_A} up"])
        self.assertEqual(without_motion(self.local_events()),
                         [f"key {KEY_LEFT_SHIFT} down", f"key {KEY_LEFT_SHIFT} up"])

    def test_random_input_never_leaves_anything_held(self):
        seed = random.randrange(1_000_000)
        chance = random.Random(seed)
        down = set()  # what the fake user is holding
        controls = [f"key {key}" for key in (KEY_A, KEY_A + 1, KEY_LEFT_SHIFT, KEY_LEFT_CTRL, KEY_LEFT_ALT, KEY_F12)]
        controls += ["button left", "button right"]
        lines = []
        for _ in range(3000):
            if chance.random() < 0.3:
                lines.append(f"move_by {chance.randint(-1500, 1500)} {chance.randint(-200, 200)}")
                continue
            control = chance.choice(controls)
            lines.append(f"{control} {'up' if control in down else 'down'}")
            down ^= {control}
        lines += [f"{control} up" for control in sorted(down)]
        with self.subTest(seed=seed):
            windows, ubuntu = self.pair.windows, self.pair.ubuntu
            for start in range(0, len(lines), 50):
                windows.send(*lines[start:start + 50])
            windows.send("key 41 down", "key 41 up")
            windows.wait_for("captured key 41 up")
            switches = [event for event in windows.events() if event.startswith("control ")]
            self.assertGreater(len(switches), 10)  # usually about 80
            if switches[-1] == "control remote":
                self.pair.cross_to_windows()
            # The fake user has let go of everything, so both PCs must agree. Do
            # not enter Ubuntu again first: that releases what is stuck there.
            time.sleep(0.5)  # lets the last events arrive
            deadline = time.monotonic() + 10
            while still_held(ubuntu.events()) and time.monotonic() < deadline:
                time.sleep(0.1)
            self.assertEqual(still_held(ubuntu.events()), set())
            # A key that went down on the other PC and is let go here is released
            # here as well: that does no harm, and a missing release would.
            self.assertEqual(still_held(self.local_events(), extra_releases=True), set())
            self.assertGreater(len(without_motion(ubuntu.events())), 100)

    def test_the_clipboard_moves_with_the_pointer(self):
        windows, ubuntu = self.pair.windows, self.pair.ubuntu
        windows.send("copy from Windows")
        self.pair.cross_to_ubuntu()
        ubuntu.wait_for("clipboard from Windows")
        ubuntu.send("copy from Ubuntu")
        self.pair.cross_to_windows()
        windows.wait_for("clipboard from Ubuntu")

    def test_a_large_clipboard_does_not_hold_up_the_keys(self):
        windows, ubuntu = self.pair.windows, self.pair.ubuntu
        windows.send("copy_large 10000000")
        self.pair.cross_to_ubuntu()
        windows.send(f"key {KEY_A} down", f"key {KEY_A} up")
        ubuntu.wait_for(f"key {KEY_A} up")
        ubuntu.wait_for("clipboard 10000000 bytes", timeout=30)

    def test_a_crash_of_the_controlling_engine_releases_keys(self):
        self.pair.cross_to_ubuntu()
        self.pair.windows.send(f"key {KEY_A} down", "button left down")
        self.pair.ubuntu.wait_for("button left down")
        self.pair.windows.kill()
        self.pair.ubuntu.wait_for("button left up")
        self.assertEqual(still_held(self.pair.ubuntu.events()), set())

    def test_a_crash_of_the_controlled_engine_returns_control_and_it_can_come_back(self):
        windows = self.pair.windows
        self.pair.cross_to_ubuntu()
        self.pair.ubuntu.kill()
        windows.wait_for("control local")
        windows.send(f"key {KEY_A} down", f"key {KEY_A} up")
        windows.wait_for(f"local key {KEY_A} up")
        self.pair.start_ubuntu()
        windows.wait_for("ready")
        self.pair.cross_to_ubuntu()
        windows.send(f"key {KEY_A} down")
        self.pair.ubuntu.wait_for(f"key {KEY_A} down")

    def test_both_engines_stop_cleanly(self):
        self.pair.cross_to_ubuntu()
        self.pair.windows.send(f"key {KEY_A} down")
        self.pair.ubuntu.wait_for(f"key {KEY_A} down")
        self.assertEqual(self.pair.windows.stop(), 0)
        self.pair.ubuntu.wait_for(f"key {KEY_A} up")
        self.assertEqual(self.pair.ubuntu.stop(), 0)


if __name__ == "__main__":
    unittest.main()
