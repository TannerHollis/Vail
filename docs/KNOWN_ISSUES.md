# Known issues

What is known to be missing or wrong, and not fixed yet. The [guide](guide/19-limits.md) lists what the models assume.

## Solvers and relays

- The fast decoupled power flow doesn't solve the IEEE networks with 39, 118, and 300 buses at the default settings. Newton-Raphson does.
- The breaker of a line opens all three poles. One open pole can be studied as an open conductor, but not in the power flow.
- An open conductor and a ground fault at the same place can't be solved together.
- With a start from the power flow, an outage that splits the network has no solution, because only one part has a swing bus.

## Platforms

- On Linux, the automated tests pass on Ubuntu 24.04 with Qt 6.4 and 6.9, but nobody has worked with the application there yet. Nothing was tried on macOS.
- On macOS and Linux, Vail offers only the Python on the search path, and doesn't make itself the program for `.vail` files.

## Files and versions

- Saving at the same time was tested with several programs on one computer, and never with two people on a real server or on OneDrive.
- An issued study has no results for single power flow and fault cases outside a study.
- The version of Vail in an issued study tells two programs apart only if the number in `CMakeLists.txt` goes up with each change of the solvers.
- Copies of studies on the own computer can't be turned off.

## Import, export, and the C interface

- Vail can't read or write the files of ASPEN OneLiner. That needs a sample file or a description of the format.
- The import of PSS/E data was never tried on a file from PSS/E. The layout of the transformer records in sequence data is not confirmed.
- The PSS/E import leaves out neutral impedances, and the zero sequence of three-winding transformers. It says so each time.
- The application and the `vail` package can't import or export PSS/E data or COMTRADE. Only the core and `pyvail` can.
