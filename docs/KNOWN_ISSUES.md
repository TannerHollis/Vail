# Known issues

What is known to be missing or wrong, and not fixed yet. The [guide](guide/19-limits.md) lists what the models assume.

## Solvers and relays

- The angle of an inverter's current during a close fault is a model choice. Below 10% of the voltage before the fault, it moves toward the angle from before the fault. Real controls differ.
- In a stepped event, a transformer goes out as a whole, because the model has no breakers at its sides.
- Elements get their role in a pilot scheme from their names. Their direction can only rule a role out.
- The search for worst cases always uses a flat voltage profile.
- `run_fault_sweep` leaves out inverters. The application and the Python module do not use it.
- The arc-flash function has the name of IEEE 1584 and does not follow it.
- The open-phase faults of the C++ core give the current in the line, and no voltages elsewhere.
- The sparse solver has no tests of its own.

## Import, export, and the C interface

| Issue | Where |
| --- | --- |
| A PSS/E RAW import leaves out transformers, line ratings, and the machine impedances of the sequence file | `model_io.cpp` |
| A DXT file loses the system line, the CT and VT ratios, and the place of transformer relays | `model_io.cpp` |
| A COMTRADE file has no current before the fault, and records lines only | `model_io.cpp` |
| `olxapi.LoadDataFile` can't load DXT files | `olxapi.py` |
