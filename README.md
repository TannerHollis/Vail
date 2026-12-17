<img src="src/app/resources/icons/vail.svg" alt="Vail logo" width="96">

# Vail

Vail is a Windows program for power flow, short circuit, and relay coordination studies of electric power systems. You draw a one-line
diagram, and the results appear on it. The solvers are in C++, the window uses Qt, and you can write scripts in Python.

![The sample network with a ground fault on a line, and the currents and voltages written on the diagram.](docs/guide/images/03-fault.png)

## What you can do with it

- **Power flow:** Solve the base case, and study outages and load changes as contingencies.
- **Short circuit:** Place a fault on a bus or anywhere along a line, with fault resistance, outages, open conductors, and inverters.
- **Protection:** Set distance, overcurrent, and pilot elements, and see which relay trips first.
- **Coordination:** Compare curves, reach, and trip times, and search for the worst case of a pair of relays.
- **Python:** Write scripts in the built-in editor or run them on their own, with plots, CSV, and Excel files.
- **Study files:** Each save keeps the earlier versions. Compare two studies, review the changes of two people, and issue a study with
  its results.

Before you rely on a result for a real system, read [Limits and assumptions](docs/guide/19-limits.md). Vail hasn't been compared with a
commercial short circuit program on a large real network, and it can't read ASPEN OneLiner files.

## Build and start Vail

You need the following tools:

| Tool | Version | For |
| --- | --- | --- |
| Visual Studio with C++ | 2022 or later | Everything |
| CMake | 3.20 or later, and 3.26 for the Python module | Everything |
| Qt | 6 | The window |
| Python | 3.10 or later | Scripting |

In the folder of the repository, run the following commands in PowerShell:

```powershell
cmake -S . -B build
cmake --build build --config Release
.\build\Release\vail_studio.exe
```

If Qt isn't in `C:\Qt\6.9.0\msvc2022_64`, then add `-DCMAKE_PREFIX_PATH=` and its folder to the first command. If Qt or Python is
missing, then CMake prints a warning and leaves out the parts that need it.

To try Vail, choose **File > Open Sample > 6-Bus Protection System**, and follow the [guided tour](docs/guide/03-guided-tour.md).

## Use Vail from Python

This script solves the power flow of the sample study, calculates a ground fault in the middle of a line, and then moves the fault along
the line with each line out of service in turn:

```python
import vail

study = vail.sample("6-bus")
line = study.lines["LINE_2_3_CKT1"]

flow = study.power_flow()
print(flow.converged, flow.losses_mw)

fault = study.fault(line.point(50), "1LG", r_ohm=5)
print(fault.amps)

sweep = study.sweep(line.points(range(5, 100, 5)), ["3LG", "1LG"], outages=[None, *study.lines])
sweep.table().to_csv("line_sweep.csv")
```

To run it outside the window, set the search path first:

```powershell
$env:PYTHONPATH = "$PWD\build\Release\python"
```

## Run the tests

```powershell
ctest --test-dir build -C Release --output-on-failure
```

## Learn more

| Document | What it covers |
| --- | --- |
| [Guide](docs/guide/README.md), also as a [PDF](docs/guide/Vail-Guide.pdf) | How Vail works, from the equations to the code |
| [Scripting reference](docs/guide/B-scripting-reference.md) | Every class and function of the `vail` package |
| [Build, test, and extend](docs/guide/17-build-test-extend.md) | Build options, tests, and how to add to Vail |
| [Source map](docs/guide/C-source-map.md) | What each source file does |
| [Known issues](docs/KNOWN_ISSUES.md) | What is missing or wrong |

The design notes are in [`docs`](docs).
