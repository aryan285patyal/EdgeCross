# tools

Python scripts for testing and measurement. They need only Python's standard
library and a built engine, and are never part of the shipped engine.
[docs/testing.md](../docs/testing.md) explains them.

- `end_to_end_test.py` tests two engines on one computer.
- `latency.py` measures the delay EdgeCross adds.
- `fake_engines.py` starts the engines for both.
