"""Measures the delay EdgeCross adds to input (docs/testing.md).

    python tools/latency.py                 the engines' own share, on this computer
    python tools/latency.py --echo          on the other PC, to measure the network
    python tools/latency.py --peer <host>   the engines' share plus the network to that PC

Two engines run on this computer with fake input. For each sample one event goes
in, and the time until it comes out at the other end is taken.
"""

import argparse
import socket
import statistics
import sys
import time

from fake_engines import KEY_A, SCREEN_HEIGHT, FakePair, add_engine_option

ECHO_PORT = 24851
PAYLOAD = b"EdgeCross latency probe"


def engine_delays(pair, samples, interval):
    """Milliseconds from capture to arrival, for mouse movement and for keys."""
    pair.cross_to_ubuntu()
    pair.ubuntu.wait_for(f"move_to 0 {SCREEN_HEIGHT // 2}")
    delays = {"mouse": [], "keys": []}
    lost = 0
    for i in range(samples):
        # Away from the edge and back, so the pointer stays on that screen.
        step = 10 if i % 2 == 0 else -5
        for kind, event, arrives in (
            ("mouse", f"move_by {step} 0", lambda text: text.startswith("move_to ")),
            ("keys", f"key {KEY_A} {'down' if i % 2 == 0 else 'up'}", lambda text: text.startswith("key ")),
        ):
            time.sleep(interval)
            pair.windows.send(event)
            sent = pair.windows.wait_for(f"captured {event}")
            try:
                arrived = pair.ubuntu.wait_for(arrives, timeout=1)
            except TimeoutError:
                if kind == "keys":
                    raise  # only mouse movement may get lost
                lost += 1
                continue
            delays[kind].append((arrived.microseconds - sent.microseconds) / 1000)
    return delays, lost


def network_delays(host, samples, interval):
    """Milliseconds for one way to `host`: half of each round trip."""
    delays = []
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as probe:
        probe.connect((host, ECHO_PORT))
        probe.settimeout(0.5)
        for i in range(samples):
            time.sleep(interval)
            payload = PAYLOAD + i.to_bytes(4, "big")
            start = time.perf_counter()
            try:
                probe.send(payload)
                while probe.recv(64) != payload:  # skips answers that came too late
                    pass
            except OSError:
                continue
            delays.append((time.perf_counter() - start) * 1000 / 2)
    return delays


def serve_echo():
    """Answers network_delays() of another PC until Ctrl+C."""
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as server:
        server.bind(("", ECHO_PORT))
        server.settimeout(0.5)  # so that Ctrl+C works on Windows, too
        print(f"Answering on UDP port {ECHO_PORT}. Now run latency.py --peer on the other PC. Press Ctrl+C to stop.")
        while True:
            try:
                data, sender = server.recvfrom(64)
            except (TimeoutError, ConnectionResetError):
                continue
            if data.startswith(PAYLOAD):
                server.sendto(data, sender)


def percentile_95(delays):
    return statistics.quantiles(delays, n=20)[-1]


def report(name, delays):
    print(f"{name:<18} median {statistics.median(delays):7.3f} ms   95% within {percentile_95(delays):7.3f} ms   "
          f"longest {max(delays):7.3f} ms")


def at_least_two(text):
    value = int(text)
    if value < 2:
        raise argparse.ArgumentTypeError("must be 2 or more")
    return value


def main():
    parser = argparse.ArgumentParser(description="Measures the delay EdgeCross adds to input.")
    add_engine_option(parser)
    parser.add_argument("--samples", type=at_least_two, default=500, help="events of each kind (default: 500)")
    parser.add_argument("--interval", type=float, default=5, help="milliseconds between events (default: 5)")
    parser.add_argument("--target", type=float, default=10,
                        help="fail if more than 5%% of the events take longer, in ms (default: 10)")
    group = parser.add_mutually_exclusive_group()
    group.add_argument("--peer", metavar="HOST", help="also measure the network to this PC, which runs --echo")
    group.add_argument("--echo", action="store_true", help="answer another PC's --peer instead of measuring")
    args = parser.parse_args()

    if args.echo:
        try:
            serve_echo()
        except KeyboardInterrupt:
            return 0
    interval = args.interval / 1000

    with FakePair(args.engine) as pair:
        delays, lost = engine_delays(pair, args.samples, interval)
    for name, values in delays.items():
        report(f"engines, {name}", values)
    if lost:
        print(f"{lost} mouse movements got lost on this computer")
    slowest = max(percentile_95(values) for values in delays.values())

    if args.peer:
        network = network_delays(args.peer, args.samples, interval)
        if len(network) < max(2, args.samples // 2):
            print(f"{args.peer} answered only {len(network)} of {args.samples} times. Is latency.py --echo running "
                  f"there, and does its firewall allow UDP port {ECHO_PORT}?", file=sys.stderr)
            return 1
        report("network, one way", network)
        slowest += percentile_95(network)

    met = slowest <= args.target
    print(f"Added delay: 95% within {slowest:.3f} ms. Target: {args.target:g} ms, {'met' if met else 'MISSED'}.")
    return 0 if met else 1


if __name__ == "__main__":
    sys.exit(main())
