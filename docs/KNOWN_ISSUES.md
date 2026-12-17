# Known issues

What is known to be missing or wrong, and not fixed yet. The [guide](guide/19-limits.md) lists what the models assume.

## Solvers and relays

- `run_fault_sweep` leaves out inverters. The application and the Python module do not use it.
- The breaker of a line opens all three poles. One open pole can be studied as an open conductor, but not in the power flow.
- An open conductor and a ground fault at the same place can't be solved together.
- With a start from the power flow, an outage that splits the network has no solution, because only one part has a swing bus.
- The arc-flash function has the name of IEEE 1584 and does not follow it.
- The sparse solver has no tests of its own.

## Import, export, and the C interface

| Issue | Where |
| --- | --- |
| A PSS/E RAW import leaves out transformers, line ratings, and the machine impedances of the sequence file | `model_io.cpp` |
| A DXT file loses the system line, the CT and VT ratios, and the place of transformer relays | `model_io.cpp` |
| A COMTRADE file has no current before the fault, and records lines only | `model_io.cpp` |
| `olxapi.LoadDataFile` can't load DXT files | `olxapi.py` |
