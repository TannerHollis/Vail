# Build, test, and extend Vail

The other chapters explain what the code does. This one shows how to turn it into a program, how to prove that it still calculates
correctly, and how to add to it. The second half follows four typical additions through the code, from a single field to a new kind
of equipment.

> **In this chapter:** You learn how to do the following:
>
> - Build the program, the Python package, and the C library.
> - Run the three test suites, and judge what a passing test proves.
> - Use the command-line program and the C interface.
> - Add a field, a relay curve, a toolbar action, and a kind of equipment without forgetting a place.
> - Follow the conventions of the code for units, errors, colors, and undo.

## What you need

The following table lists the tools. Only the first two are required. If Qt or Python is missing, then CMake prints a warning and
leaves out the parts that need it.

| Tool | Version | For |
|---|---|---|
| A C++20 compiler | Visual Studio 2022 or later on Windows, GCC or Clang on Linux, Xcode on macOS | Everything |
| CMake | 3.20 or later, and 3.26 for the Python module | Everything |
| Qt | 6.4 or later, with Core, Gui, Widgets, Svg, and Test | The window and its tests |
| Python | 3.10 or later, with its development files | The `vail` package and its tests |
| `matplotlib` and `pandas` | Any recent version | Plots and data frames in scripts |

There are no other libraries to install. The JSON reader, the compression, the sparse solver, and the workbook writer are part of the source code, and
so are the two small Python packages for completion, in `third_party`.

> **Limitation:** The daily work with Vail happens on Windows. On Linux, the three test suites pass on Ubuntu 24.04, with GCC 13 and with Qt
> 6.4 and 6.9. Nothing was tried on macOS.

## Build the program

Open a terminal in the folder of the repository, such as PowerShell on Windows, and run the following commands. The first one creates the build files in the folder
`build`, and the second one compiles.

```shell
cmake -S . -B build
cmake --build build --config Release
./build/Release/vail_studio
```

On Windows, the build also copies the Qt files next to the program. On Linux, the packages of the system are enough. For Ubuntu and Debian,
install them with this command:

```shell
sudo apt install g++ cmake qt6-base-dev qt6-svg-dev python3-dev
```

If CMake doesn't find Qt, then tell it where Qt is. These examples are for Windows and for macOS:

```shell
cmake -S . -B build -DCMAKE_PREFIX_PATH=C:/Qt/6.8.2/msvc2022_64
cmake -S . -B build -DCMAKE_PREFIX_PATH=/opt/homebrew/opt/qt
```

> **Important:** Always build with `--config Release` for real work. Without it, Visual Studio makes a debug build, which checks every
> access to a list and is many times slower. Makefiles and Ninja ignore the option, and make a release build unless you set
> `CMAKE_BUILD_TYPE`.

### What is built

The program is one library with several thin programs around it. The following figure shows the targets, which is CMake's word for the
things it can build.

![Five targets above the library vail_core, with arrows from each to the library.](figures/17-targets.svg "The targets. Everything that calculates is in `vail_core`.")

The separation is strict: `vail_core` contains no Qt, so a panel can't hide a calculation, and every number in the window can be
calculated without it. The window itself is a library too, `vail_app`, so that its tests can use it without starting the program.

### Options

Each part has a switch, and all of them are on. To leave a part out, pass, for example, `-DVAIL_BUILD_APP=OFF` to the first command.

| Option | What it controls |
|---|---|
| `VAIL_BUILD_APP` | The window, `vail_studio` |
| `VAIL_BUILD_PYTHON` | The `vail` package |
| `VAIL_BUILD_CLI` | The command-line program, `vail_cli` |
| `VAIL_BUILD_TESTS` | The tests |
| `VAIL_ENABLE_GPU` | Batch faults on a graphics processor, which is found at run time |

### Use the package outside the window

The build puts a complete package in `build/Release/python`. Set the search path, and any Python of version 3.10 or later can import it. In PowerShell:

```powershell
$env:PYTHONPATH = "$PWD/build/Release/python"
python -c "import vail; print(vail.sample().fault(3, '1LG').amps)"
```

In a terminal on macOS or Linux:

```shell
export PYTHONPATH="$PWD/build/Release/python"
python3 -c "import vail; print(vail.sample().fault(3, '1LG').amps)"
```

Both print the ground fault current at bus 3 of the sample study, about 4,574 A.

## How the folders are organized

The following table shows where to look for what. The [source map](C-source-map.md) goes down to single files.

| Folder | Contents |
|---|---|
| `include/vail`, `src` | The C++ code, declarations and bodies, with the same subfolders |
| `core`, `compute` | The network model, types, the matrix, the sparse solver, and batches |
| `powerflow`, `shortcircuit`, `protection` | The solvers and the relays |
| `study` | Cases, contingency studies, searches for the worst case, and their results |
| `io`, `edit` | Files, and operations on a study such as copy, paste, and checks |
| `src/app` | The window |
| `src/python`, `python/vail` | The Python module and package |
| `src/c_api`, `python/pyvail` | The C interface and its Python wrapper |
| `tests`, `python/tests` | The tests |

## Run the tests

A change in a solver can be wrong without any sign: the program still shows numbers. Tests are the way to find out. Run all of them
with the program `ctest`, which is part of CMake:

```shell
ctest --test-dir build -C Release --output-on-failure
```

There are three suites, and the following table shows what each one covers.

| Name in CTest | Program | What it tests |
|---|---|---|
| `vail_unit_tests` | `vail_tests` | Solvers, protection, studies, files, editing, and the C interface |
| `vail_python_tests` | `python/tests/test_vail.py` | The `vail` package, with 96 tests |
| `vail_app_tests` | `vail_app_tests` | The window, driven with a simulated mouse and keyboard |

The window tests run without showing anything on the screen. They need the Qt files on the search path and a few environment
variables, and CTest sets all of them. That is the reason to start them through `ctest` and not directly.

### How a C++ test works

The C++ suite has no framework. A test calls the code and compares, with two macros, and the first failure ends the run:

```cpp tests/test_harness.hpp
#define VAIL_CHECK_NEAR(val, expected, tol)                                              \
    do {                                                                                 \
        const double _v = static_cast<double>(val);                                      \
        const double _e = static_cast<double>(expected);                                 \
        const double _t = static_cast<double>(tol);                                      \
        if (std::abs(_v - _e) > _t) {                                                    \
            throw std::runtime_error(std::string("Near check failed: |") + #val + " (" + \
            // ...
        }                                                                                \
    } while (0)
```

The symbol `#val` puts the text of the expression into the message, so a failure says which value was wrong, what it was, what it
should have been, and where the test is.

### What the tests compare with

A test is only as good as the number on its right side. If that number came from the program itself, then the test proves that nothing
changed, not that it was right. The following table shows the kinds of comparison in Vail, from the strongest to the weakest.

| Compared with | Example |
|---|---|
| Published results | The voltages and angles of the IEEE 14-bus power flow, within 0.002 pu and 0.03° |
| A calculation by hand | Two coupled parallel lines with $Z_0 = j0.45$, and a ground fault of $3/0.85$ pu |
| Physical laws | The currents into every bus add up to zero, for every fault type. The same for the power in the IEEE networks with 39, 118, and 300 buses |
| A different model of the same thing | A grounding bank, and a transformer with an unloaded delta |
| The same thing on another way | Graphics processor and main processor, or two power flow methods |
| A round trip | A study that is saved and opened again is the same |

Hand calculations stay next to the test as comments, so that you can check them. Here is one that you can do on paper:

```cpp tests/test_shortcircuit.cpp
// Each line has Z1 = Z2 = j0.20, Z0 = j0.50, and mutual coupling Zm0 = j0.30.
// Analytical equivalent impedance from Bus 1 to Bus 2:
//   Z1_th(Bus 2) = j0.10 + (j0.20 / 2) = j0.20 pu
//   Z2_th(Bus 2) = j0.20 pu
//   Z0_parallel_lines = (Z0_self + Zm0) / 2 = (j0.50 + j0.30) / 2 = j0.40 pu
//   Z0_th(Bus 2) = j0.05 + j0.40 = j0.45 pu
// ...
VAIL_CHECK_NEAR(f3lg.z1_thevenin_pu.imag(), 0.20, 1e-6);
VAIL_CHECK_NEAR(f3lg.z0_thevenin_pu.imag(), 0.45, 1e-6);
```

> **Limitation:** Tests cover what somebody thought of. [Limits and assumptions](19-limits.md) lists what Vail doesn't model, and a
> passing test suite says nothing about that.

## The command-line program

The program `vail_cli` takes no arguments. It is a demonstration that runs one calculation of each kind on the 6-bus sample: a power
flow, four faults, two relay sequences, breaker duty, and 100,000 batch faults on both processors. Use it as a quick check
after a build:

```shell
./build/Release/vail_cli
```

The power flow part starts like this, shortened to three buses:

```output
[1] Power Flow Solution (Newton-Raphson): CONVERGED in 4 iterations (Max dP = 9.54e-08 MW)
  Bus  Name          kV_Base   V(pu)    Angle(deg)   V(kV_LL)   P_Gen(MW)  Q_Gen(MVAr)
    1  GEN1_13.8       13.8   1.0200       0.00      14.08      110.7        25.6
    2  SUBA_138       138.0   1.0040      -4.00     138.55        0.0         0.0
    3  SUBB_138       138.0   0.9905      -6.48     136.69        0.0         0.0
```

To work on your own studies without the window, use the Python package instead.

## The C interface

A program in another language, such as C#, Excel VBA, or MATLAB, can't call C++ directly. The library `vail_c_api` offers plain C
functions for it. Your program gets a *session*, an address that it doesn't look into, and passes it to each call:

```cpp include/vail/c_api/vail_c_api.h
VAIL_API VailSessionHandle vail_create_session(double base_mva, double frequency_hz);
VAIL_API VailSessionHandle vail_create_benchmark_6bus_session(void);
VAIL_API void vail_destroy_session(VailSessionHandle session);
// ...
VAIL_API int32_t vail_save_json(VailSessionHandle session, const char* filepath);
VAIL_API int32_t vail_load_json(VailSessionHandle session, const char* filepath);
```

The interface covers building a network from buses, lines, transformers, generators, and loads, files, power flow, bus and line faults,
batches, and stepped events. Functions return 1 for success and 0 for failure. After an import of PSS/E data,
`vail_get_import_messages()` tells what was left out, or why it failed.

> **Limitation:** Other failures have no message, and there are no functions for relays, cases, inverters, three-winding transformers, or
> grounding banks. Those reach a session only in a study file that it loads.

### The wrapper pyvail

The folder `python/pyvail` has a Python class for this interface, made with the standard module `ctypes`. It is older and smaller than
the `vail` package, and it is useful as an example of how to call the library. The following script asks both for the same fault.

```python ch17_pyvail.py
import sys
from pathlib import Path

import vail

sys.path.append(str(Path(__file__).resolve().parents[3] / "python"))  # the folder with pyvail
import pyvail

session = pyvail.VailSession.from_benchmark_6bus()
session.solve_power_flow()
fault = session.simulate_bus_fault(3, pyvail.FaultType.LG_A)
print(f"pyvail: {fault['ia_amps']:.1f} A, X/R {fault['xr_ratio']:.2f}")

same = vail.sample("6-bus").fault(3, "1LG", from_power_flow=True)
print(f"vail:   {same.amps:.1f} A, X/R {same.x_over_r:.2f}")
```

The output is as follows:

<!-- output: ch17_pyvail.py -->
```output
pyvail: 4536.9 A, X/R 19.94
vail:   4536.9 A, X/R 19.94
```

The numbers agree because both reach the same solver. The option `from_power_flow=True` matters here: pyvail starts from solved voltages
unless you tell it otherwise, and the `vail` package starts from 1.0 pu.

The module `pyvail/olxapi.py` offers functions with names such as `DoFault` and `GetSCCurrent`, so that a script written for another
program's interface looks familiar.

> **Limitation:** The functions in `olxapi.py` borrow the names only. `InitOlxAPI` always starts with the 6-bus sample, and arguments and
> results differ from the other program's, so existing scripts need changes.

## Add a field to a line

Suppose that you want to store the conductor temperature at which a line reaches its sag limit. This field isn't part of Vail. It
serves as the example, with the name `sag_limit_c`. The following figure shows what one line of code does for you, and what stays
your work.

![A struct member leads to one line in the list of fields, which leads to the study file, Python, the generated classes, and the known names. A separate box lists work by hand.](figures/17-field.svg "The path of a new field.")

Follow these steps:

1. Add a member with a default value to `TransmissionLine` in `include/vail/core/network.hpp`. Put the unit into the name. Choose
   the default so that it means "not entered", because every older study gets it.
2. Add it to the list in `src/io/study_fields.hpp`, next to its neighbors:

   ```cpp src/io/study_fields.hpp
   template <class V> void fields(V& v, TransmissionLine& o) {
       // ...
       v("conductor_start_c", o.conductor_start_c); v("conductor_limit_c", o.conductor_limit_c);
       v("breaker_from_closed", o.breaker_from_closed); v("breaker_to_closed", o.breaker_to_closed);
       v("in_service", o.in_service); v("graphic", o.graphic);
   }
   ```

   The study file and the Python module know the field from that moment on. [Study files and exchange formats](14-study-files.md)
   explains how.
3. Describe it in `python/tools/generate_equipment.py`, build, and write the Python classes again:

   ```shell
   python python/tools/generate_equipment.py build/Release/python/vail
   ```

4. Add it to the dialog, in `src/app/equipment_dialog.cpp`. If a value can be wrong, then add a check that returns a sentence. The
   maximum load of a line is a good model:

   ```cpp src/app/equipment_dialog.cpp
   checks_.push_back([&line]() -> QString {
       if (line.max_load_mva < 0.0) return tr("The maximum load cannot be negative.");
       // ...
       return line.max_load_v_pu > 0.0 ? QString()
                                       : tr("The voltage at the maximum load must be above 0.");
   ```

5. If the value is in per unit, then add it to `rebase_mva` in `src/edit/study_edit.cpp`. Otherwise it is wrong after somebody changes
   the system base.
6. Give it a label and a unit in `src/project/field_names.cpp`, for the list of changes between two versions.
7. Use it where it matters, and write a test.

> **Caution:** The compiler doesn't remind you of steps 4 and 5. A per-unit field that is missing from `rebase_mva` gives wrong results
> only after a change of base, which can be months later. Put a check of the rebased value into your test.

The tests catch steps 3 and 6. The Python tests compare `equipment.py` with the present list, and they fail if a field has no
description. The comparison tests in `tests/test_compare.cpp` fail if a field has no label.

A field that depends on others belongs to a set in `group_of()` in `src/project/merge.cpp`. Otherwise, a review could take it from one person
and the others from another.

## Add a relay curve

The curves in Vail follow the general equation of IEEE C37.112, with $M$ as the multiple of pickup and $TD$ as the time dial:

$$ t = TD \left( \frac{A}{M^P - 1} + B \right) + C \tag{1} $$

You can try a new curve without changing the code. Choose **Own equation** in the **Relays** panel, or the curve `"equation"` in a
script, and enter the constants. If you need the curve once, then you are done.

### Worked example: check the constants first

The extremely inverse curve of IEEE C37.112 has $A = 28.2$, $B = 0.1217$, and $P = 2$. At five times pickup and a time dial of 2,
equation (17.1) gives the following:

$$ t = 2 \left( \frac{28.2}{5^2 - 1} + 0.1217 \right) = 2 \times (1.175 + 0.1217) = 2.5934\ \text{s} \tag{2} $$

The following script compares three values: the equation by hand, the curve `"equation"`, and the built-in curve.

```python ch17_curve.py
import vail

study = vail.sample("6-bus")
element = study.relays["RG1_SUBA_L1"].overcurrent["67P"]
A, B, P = 28.2, 0.1217, 2.0
with study.edit("Try a curve"):
    element.time_dial = 2.0
    element.curve = "IEEE extremely inverse"
    built_in = [element.time_at(m * element.pickup_amps) for m in (2, 5, 10)]
    element.curve = "equation"
    element.custom_a, element.custom_b, element.custom_p = A, B, P
    own = [element.time_at(m * element.pickup_amps) for m in (2, 5, 10)]

print("  M   by hand  equation  built in")
for m, e, b in zip((2, 5, 10), own, built_in):
    print(f"{m:3}  {2.0 * (A / (m**P - 1) + B):8.4f}  {e:8.4f}  {b:8.4f}")
```

The output is as follows:

<!-- output: ch17_curve.py -->
```output
  M   by hand  equation  built in
  2   19.0434   19.0434   19.0434
  5    2.5934    2.5934    2.5934
 10    0.8131    0.8131    0.8131
```

### Put the curve into the code

To make the curve a choice for everybody, change the following places, in this order:

1. `include/vail/protection/relay_models.hpp`: add a value at the **end** of `TCCCurveType`. Study files store the number, so a value in
   the middle would turn the curves of old files into other ones.
2. `src/protection/protection_engine.cpp`: add the constants to `compute_curve_time_sec`.

   ```cpp src/protection/protection_engine.cpp
   case TCCCurveType::IEEE_ExtremelyInverse_U3:
       A = 28.200; B = 0.1217; P = 2.0000; break;
   ```

3. `src/io/study_fields.hpp`: the list names the last valid value of the curve. Change it to yours, or the file reader refuses the curve.
4. `src/python/core_module.cpp`: add the name for scripts to `Names<TCCCurveType>`, in the same position as the number. Then add it to
   `Curve` in `generate_equipment.py`, and run that program.
5. `src/app/relays_panel.cpp`: add the name in the window to `curve_name`, and the curve to the list in `curve_form`.
6. `tests/test_coordination.cpp`: extend the loop over all curves to the new last one, and add a time from the manual of the relay.

The plot, the coordination checks, and the searches need no change, because all of them ask `compute_curve_time_sec`.

> **Note:** Equation (17.1) isn't evaluated below 1.001 times pickup, where the denominator is close to zero. The minimum time of the
> element, `min_definite_time_sec`, limits the result from below.

## Add a toolbar action

Actions of the window are created in `MainWindow::build_actions`, in `src/app/main_window.cpp`. One statement makes the menu item, the
shortcut, the toolbar button, and the tooltip:

```cpp src/app/main_window.cpp
bar->addAction(with_icon(add(study, tr("&Check Model"), QKeySequence("F4"), [this] { check_model();
}), "check"));
```

Read it from the inside. The function `add` puts an item into the menu `study`, with its text, its key, and the function to call.
Then `with_icon` gives it the picture `check.svg` and a tooltip with the shortcut, and `addAction` puts the same action on the toolbar.

For an action of your own, do the following:

1. Draw an icon of 24 × 24 units as an SVG file in `src/app/resources/icons`, with lines 1.6 units wide in the color `currentColor`.
   The window replaces that color to match the theme.
2. Add the file to `src/app/resources/vail.qrc`, which is the list of files inside the program.
3. Add the statement in `build_actions`. Check that the key isn't taken in the [list of shortcuts](D-shortcuts.md).
4. Write the function that it calls. If it changes the study, then go through `doc_.commit`, as the section about conventions explains.

Every button on the toolbar is also in a menu. Follow that rule, because a menu shows the text and the shortcut, and a button doesn't.

## Add a kind of equipment

A new kind is the largest of the four additions, since every part of the program has to handle it. The grounding bank is a good model.
It is small, and it touches everything. The following figure shows the eight groups of places.

![Eight numbered boxes: model, file, solvers, editing, relays and cases, Python, window, and tests, with the files of each.](figures/17-kind.svg "What the grounding bank touches. Work through the groups in this order.")

### The physics

A delta winding gives ground fault current no way back, so a single-phase fault on that side has almost no current, and relays can't
see it. A *grounding bank*, usually a zigzag transformer, provides the path. It has a low impedance for zero sequence. For positive
and negative sequence, its impedance is so high that Vail leaves it out.

The neutral carries three times the zero-sequence current. An impedance $Z_n$ there has three times the voltage, so it counts three
times in the circuit of one phase:

$$ Z_{0,bank} = (R_0 + 3R_n) + j(X_0 + 3X_n) \tag{3} $$

### Model and file

The struct holds the numbers, with the unit in each name, and equation (17.3) is a short function of it:

```cpp include/vail/core/network.hpp
struct GroundingBank {
    int id{0};
    std::string name;
    int bus_id{0};

    Real r0_pu{0.0};
    Real x0_pu{0.0};
    Real rn_pu{0.0}; // neutral to ground
    Real xn_pu{0.0};
    bool in_service{true};

    EquipmentGraphic graphic;

    [[nodiscard]] Complex z0_fault_pu() const noexcept { return {r0_pu + 3.0 * rn_pu, x0_pu
        + 3.0 * xn_pu}; }
};
```

The network gets a list of them, functions to read it and to add to it, and a line in `remove_bus`, so that deleting a bus takes its
bank along. The enumeration `Kind` gets a value at its end, because files store this number too. The field list gets a function for the
struct, and `study_json.cpp` gets four lines: unique numbers, a check that the bus exists, writing, and reading.

### Solvers

A shunt path to ground adds its admittance to one diagonal element of the matrix, and only in the zero-sequence one:

```cpp src/compute/sparse_solver.cpp
for (const auto& bank : net.grounding_banks()) {
    const auto idx = net.bus_index(bank.bus_id);
    if (seq != 0 || !bank.in_service || !idx) continue;
    const Complex z = bank.z0_fault_pu();
    builder.add(*idx, *idx, Complex{1.0, 0.0} / (std::abs(z) < 1e-12 ? Complex{0.0, 1e-6} : z));
}
```

That is all that the fault solver needs for correct voltages. A second loop, in `short_circuit_solver.cpp`, works out the current in the
bank from the voltage at its bus. The relays and the window use that current. The power flow needs nothing, because it works with
positive sequence.

A bank without an impedance is a data error. The function `check_fault_data` reports it before a ground fault is solved, and the tiny
impedance in the excerpt only prevents a division by zero.

### Editing, cases, and relays

Many functions have to find equipment by its kind. Most of them have a `switch` with one case for each:

```cpp src/edit/study_edit.cpp
case Kind::GroundingBank: erase_id(net.grounding_banks_mut(), r.id); break;
```

Search the source code for a kind that behaves like yours, such as `Kind::Shunt`, and look at every place. For the grounding bank,
these were existence, removal, copy and paste, the change of base, the position on the diagram, and outages in cases. A relay can
measure the current in the neutral of a bank, so it is also among the places for relays in `coordination.cpp`. A load doesn't need that.

### Python and the window

For Python, the kind gets a name and a number in `core_module.cpp`, an entry with descriptions in the generator, and a collection in
`_study.py`. The entry in the generator is all that the class needs:

```python python/tools/generate_equipment.py
"grounding_bank": ("GroundingBank", "GroundingBanks", "A grounding bank: ...",
                   ["bus_id", "x0_pu"], {
    "r0_pu": f"Zero-sequence resistance, {PU}.",
    "x0_pu": f"Zero-sequence reactance, {PU}.",
    # ...
}),
```

In the window, the kind needs a tool, a drawing on the diagram, a dialog, an icon, rows in the properties, and a group in the model
tree. The tool is one statement, with its key and the name of its icon:

```cpp src/app/main_window.cpp
add_tool(draw, Tool::GroundingBank, tr("Grounding Bank"), "Z", "grounding");
```

The dialog shows ohms, since the nameplate of a bank does, and the model stores per unit. The conversion happens in the dialog and
nowhere else.

### Worked example: prove it

The test of the bank uses the network in the following figure: a source, a transformer with its delta on the 69 kV side, a line, and a
fault to ground at its end.

![A generator, a transformer with a delta, the bus DELTA_69 with the bank ZZ to ground, a line, and the bus FAR_69 with a fault. Below, the zero-sequence circuit of bank and line.](figures/17-bank.svg "The test network, and its zero-sequence circuit. The transformer isn't in it, because the delta is open to zero sequence.")

Without the bank, $Z_0$ is infinite and the fault has no current. With a bank of $X_0 = 0.20$ and a neutral resistance of 0.05, the
circuit has the bank and the line in series:

$$ Z_0 = (3 \times 0.05 + j0.20) + j0.30 = 0.15 + j0.50 \tag{4} $$

The positive-sequence impedance is that of the generator, the transformer, and the line, $Z_1 = j0.30$. The current follows from it,
with a base current of $100000 / (\sqrt{3} \times 69) = 836.7$ A:

$$ I = \frac{3}{|2 \times j0.30 + 0.15 + j0.50|} \times 836.7 = \frac{3}{1.1102} \times 836.7 = 2261\ \text{A} \tag{5} $$

The following script does the same with Vail.

```python ch17_grounding_bank.py
import vail

study = vail.new(base_mva=100)
with study.edit("Build the network"):
    source = study.buses.add(138, name="SOURCE")
    delta = study.buses.add(69, name="DELTA_69")
    far = study.buses.add(69, name="FAR_69")
    study.generators.add(source, name="G", xd_sub_pu=0.10, x2_pu=0.10, x0_pu=0.05)
    study.transformers.add(source, delta, name="T1", x1_pu=0.10, x0_pu=0.10,
                           conn_primary="wye-grounded", conn_secondary="delta-lagging")
    study.lines.add(delta, far, name="L1", x1_pu=0.10, x0_pu=0.30)

before = study.fault(far, "1LG")
print(f"Without a bank: {before.amps:.1f} A")

bank = study.grounding_banks.add(delta, name="ZZ", x0_pu=0.20, rn_pu=0.05)
after = study.fault(far, "1LG")

z1 = 0.10j + 0.10j + 0.10j       # generator, transformer, and line
z0 = (0.20j + 3 * 0.05) + 0.30j  # bank with three times its neutral, and line
by_hand = abs(3 / (2 * z1 + z0)) * 100_000 / (3**0.5 * 69)
print(f"Z0 by hand {z0:.2f}, from Vail {after.z0_pu:.2f}")
print(f"With the bank: {by_hand:.1f} A by hand, {after.amps:.1f} A from Vail")
```

The output is as follows:

<!-- output: ch17_grounding_bank.py -->
```output
Without a bank: 0.0 A
Z0 by hand 0.15+0.50j, from Vail 0.15+0.50j
With the bank: 2261.1 A by hand, 2261.1 A from Vail
```

The C++ test checks this impedance and goes on. It replaces the bank with a wye-delta transformer whose delta has no load, which is a
different path through the code to the same physics, and compares the two currents. It also checks that a line-to-line fault sends
nothing through the bank, and that the bank survives a change of base, a save, a copy, and the deletion of its bus. Plan the same kinds
of checks for your own equipment.

## Conventions

The code follows a few rules throughout. Keep to them, and your addition fits in.

| Topic | Rule |
|---|---|
| Units | The name of a quantity ends in its unit: `_pu`, `_mw`, `_mvar`, `_kv`, `_amps`, `_ohm`, `_sec`, `_deg` |
| Impedances | The model stores per unit on the system base. Dialogs convert |
| Errors | An exception with a plain sentence that names the equipment and says what to do |
| Numbers in files | Values of an enumeration never change. New ones go to the end |
| Calculations | In `vail_core`. A panel shows results and doesn't calculate them |
| Colors | Only in `src/app/theme.cpp`, for light and dark |
| Text in the window | Inside `tr()`, and menus have an access key with `&` |
| Comments | Say why, not what |

### One way to change a study

The window never changes the open study in place. It copies the study, edits the copy, and hands it over with a name for the undo step:

```cpp src/app/document.cpp
void Document::commit(const QString& description, Study edited, Change change) {
    undo_.push(new StudyCommand(*this, description, std::make_shared<const Study>(std::move(edited)),
        change));
}
```

Undo is then a matter of showing the earlier copy again, and no feature needs its own code for undo. The word `const` makes the
compiler enforce the rule: a panel that tries to change the study directly doesn't compile. The last argument says what changed, such
as `Change::Network` or `Change::Relays`, so that the panels know what to update.

## Check the numbers yourself

The scripts of this chapter are in the folder `docs/guide/examples`. Run one like this, after you set `PYTHONPATH` as shown earlier:

```shell
python docs/guide/examples/ch17_grounding_bank.py
```

For more on the examples, see [About this guide](01-about-this-guide.md#run-the-examples).

## Where to find it in the code

The following table lists the files behind this chapter.

| File | What it holds |
|---|---|
| `CMakeLists.txt` | Targets, options, and tests |
| `tests/test_harness.hpp`, `tests/test_main.cpp` | The macros, and the order of the C++ tests |
| `tests/test_transformers.cpp` | The tests of the grounding bank |
| `src/cli/main.cpp` | The command-line demonstration |
| `include/vail/c_api/vail_c_api.h`, `python/pyvail` | The C interface and its wrapper |
| `src/io/study_fields.hpp` | The list of all fields |
| `include/vail/protection/relay_models.hpp`, `src/protection/protection_engine.cpp` | The curves |
| `src/app/main_window.cpp` | Menus, toolbar, and tools |
| `src/app/document.cpp` | The open study and its undo steps |

## What to remember

- Everything that calculates is in `vail_core`. The window, Python, and the C library are thin layers above it.
- One command builds, and `ctest` runs all three suites with the right environment.
- The best tests compare with published results, hand calculations, and physical laws. Write yours that way.
- A new field is one member and one line in the list. The dialog, the limits, and the change of base stay your work.
- Numbers of enumerations are stored in files. Add new values at the end.
- For a new kind of equipment, follow a similar one through every file, and finish with a test against a different model of the same
  physics.

The next chapter, [A complete study, step by step](18-full-walkthrough.md), takes one study through everything that you have read about.
