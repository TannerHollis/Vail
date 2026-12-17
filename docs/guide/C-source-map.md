# Source map

This appendix lists every source file of Vail with one line on what it holds. Use it in two ways. To change something, start with the
first table, which goes from a task to a file. To find out what a file is for, look it up by folder.

## If you want to change something, start here {#start-here}

The following table names the files to open for common changes, the most important one first, and the chapter that explains them.

| To change this | Open these files | Chapter |
| --- | --- | --- |
| A field of a piece of equipment | `include/vail/core/network.hpp`, then `src/io/study_fields.hpp`, `src/app/equipment_dialog.cpp`, `python/tools/generate_equipment.py` | [6](06-network-model.md) |
| How a line or transformer enters the matrices | `src/compute/sparse_solver.cpp`, then `src/core/network.cpp` | [7](07-sparse-solver.md) |
| Power flow: convergence, limits, or flows | `src/powerflow/power_flow_solver.cpp`, then `tests/test_powerflow.cpp` | [8](08-power-flow.md) |
| A fault type, or the fault currents | `src/shortcircuit/short_circuit_solver.cpp`, then `tests/test_shortcircuit.cpp` | [9](09-short-circuit.md) |
| A time-current curve | `src/protection/protection_engine.cpp`, then `include/vail/protection/relay_models.hpp` | [10](10-relays-and-overcurrent.md) |
| The shape or logic of a distance zone | `src/protection/protection_engine.cpp`, then `src/protection/coordination.cpp`, which draws it | [11](11-distance-and-pilot.md) |
| What counts as a coordination problem | `src/protection/pairs.cpp`, then `src/study/pairs.cpp`, which searches | [12](12-coordination.md) |
| Coverage, or the maximum load check | `src/study/coverage.cpp`, then `tests/test_pairs.cpp` | [12](12-coordination.md) |
| What a case can change | `src/study/run.cpp`, then `src/app/case_dialogs.cpp` | [13](13-cases-and-studies.md) |
| The study file | `src/io/study_fields.hpp`, then `src/io/study_json.cpp`, `tests/test_study_file.cpp` | [14](14-study-files.md) |
| The messages of the model check | `src/edit/study_edit.cpp`, then `tests/test_edit.cpp` | [6](06-network-model.md) |
| A menu, button, or shortcut | `src/app/main_window.cpp`, then [Keyboard and mouse reference](D-shortcuts.md) | [15](15-desktop-app.md) |
| How equipment is drawn | `src/app/one_line_items.cpp`, then `src/edit/diagram.cpp`, for routes | [15](15-desktop-app.md#diagram) |
| What a click or drag on the diagram does | `src/app/one_line_scene.cpp`, then `tests/test_app.cpp` | [15](15-desktop-app.md#dragging) |
| A color or theme | `src/app/theme.cpp` | [15](15-desktop-app.md#themes) |
| A chart in the coordination window | `src/app/curve_plot.cpp`, `reach_plot.cpp`, `time_plot.cpp`, then `src/app/coordination_panel.cpp` | [15](15-desktop-app.md#coordination-window) |
| A Python method | `python/vail/_study.py`, then `src/python/core_module.cpp`, `python/tests/test_vail.py` | [16](16-python.md) |
| What the script editor suggests | `python/vail/_assist.py`, then `src/app/script_assist.cpp` | [16](16-python.md) |
| The build | `CMakeLists.txt` | [17](17-build-test-extend.md) |

## How much code there is {#size}

The following table counts all lines, with comments and blank lines. Icons and other resources aren't counted.

| Folder | What it is | Files | Lines |
| --- | --- | ---: | ---: |
| `include/vail` | Declarations of the core library | 39 | 4,609 |
| `src` without `src/app`, `src/python`, `src/c_api`, `src/cli` | The core library | 43 | 16,396 |
| `src/app` | The desktop application | 80 | 23,770 |
| `src/python` | The compiled Python module | 1 | 2,355 |
| `src/c_api`, `src/cli` | C interface and command-line program | 2 | 795 |
| `python/vail` | The Python package | 17 | 8,752 |
| `python/pyvail`, `python/tools` | Older package, and a tool | 3 | 1,391 |
| `tests`, `python/tests`, `python/test_pyvail.py` | Tests | 28 | 12,974 |
| **All** | | | **71,042** |

## Core library {#core}

The core library, `vail_core`, has no window and no Python in it. Headers in `include/vail` say what each part offers, and files in `src`
with the same folder name do the work.

### core: network and units

This folder is the base of everything else.

The following headers are in `include/vail/core`.

| File | Lines | What it holds |
| --- | ---: | --- |
| `benchmarks.hpp` | 311 | The sample networks: the 6-bus system with its relays, and IEEE 14-bus |
| `equipment_ref.hpp` | 27 | `Kind` and `Ref`: how the code names one piece of equipment, by kind and number |
| `identity.hpp` | 22 | `Identity`: what tells an item apart from every other one in any version of a study |
| `network.hpp` | 528 | Every equipment type with its data, and `NetworkModel`, which holds them |
| `parallel.hpp` | 35 | `in_parallel`: shares work over the processor cores |
| `schematic_layout.hpp` | 192 | Places the buses of a network that was never drawn |
| `types.hpp` | 195 | `Real`, `Complex`, and the change between phase and sequence values |
| `units.hpp` | 51 | Base current, base impedance, and conversions from and to per unit |

The following files are in `src/core`.

| File | Lines | What it holds |
| --- | ---: | --- |
| `network.cpp` | 570 | Adds and removes equipment, checks numbers, and works out line data and phase shifts |

### compute: sparse matrices

These files solve the linear equations that power flow and faults lead to.

The following headers are in `include/vail/compute`.

| File | Lines | What it holds |
| --- | ---: | --- |
| `sparse_solver.hpp` | 159 | Sparse matrices, the LU solver, and the builder of the admittance matrices |
| `gpu_backend.hpp` | 77 | Many faults in one batch, on a graphics card if the build has one, or on the processor |

The following files are in `src/compute`.

| File | Lines | What it holds |
| --- | ---: | --- |
| `sparse_solver.cpp` | 550 | Ordering, LU factorization, and the positive-, negative-, and zero-sequence matrices |
| `gpu_backend.cpp` | 648 | Batched faults on the graphics card, with the same work on the processor |

### powerflow: power flow

This folder has one solver.

The following headers are in `include/vail/powerflow`.

| File | Lines | What it holds |
| --- | ---: | --- |
| `power_flow_solver.hpp` | 92 | Options, results, and `PowerFlowSolver` |

The following files are in `src/powerflow`.

| File | Lines | What it holds |
| --- | ---: | --- |
| `power_flow_solver.cpp` | 713 | The iterations of the power flow, limits, and branch flows |

### shortcircuit: faults

This folder has the fault solver, and the duties that follow from its results.

The following headers are in `include/vail/shortcircuit`.

| File | Lines | What it holds |
| --- | ---: | --- |
| `short_circuit_solver.hpp` | 257 | Fault descriptions, results, and `ShortCircuitSolver` |
| `breaker_duty.hpp` | 54 | Breaker duty |

The following files are in `src/shortcircuit`.

| File | Lines | What it holds |
| --- | ---: | --- |
| `short_circuit_solver.cpp` | 1,257 | Fault types, pre-fault voltages, sliding faults, inverters, and branch currents |
| `breaker_duty.cpp` | 72 | Breaker duty |

### protection: relays

These files evaluate relays for one solved fault, and judge one pair at a time.

The following headers are in `include/vail/protection`.

| File | Lines | What it holds |
| --- | ---: | --- |
| `relay_models.hpp` | 385 | Overcurrent elements, distance zones, pilot schemes, relays, and relay groups |
| `stepped_event.hpp` | 69 | `ProtectionEngine`: which elements operate for a fault, and events in steps |
| `coordination.hpp` | 64 | What the charts draw: curve points, zone outlines, and operating times |
| `damage.hpp` | 47 | Damage curves of transformers and conductors |
| `pairs.hpp` | 132 | Pairs of relays, their trip matrix, and the verdict for one fault |

The following files are in `src/protection`.

| File | Lines | What it holds |
| --- | ---: | --- |
| `protection_engine.cpp` | 1,108 | Evaluates every relay element: curves, zones, direction, and logic |
| `coordination.cpp` | 322 | Curve points, zone outlines, load limits, and operating times for charts |
| `damage.cpp` | 163 | Damage curves and through-fault current |
| `pairs.cpp` | 373 | Finds pairs and judges them for one fault |

### study: cases, studies, and searches

These files apply the solvers and relays to many conditions.

The following headers are in `include/vail/study`.

| File | Lines | What it holds |
| --- | ---: | --- |
| `cases.hpp` | 218 | Saved conditions, cases, studies, contingencies, and accepted results |
| `run.hpp` | 69 | Solves one case under its conditions |
| `results.hpp` | 69 | Solves all studies, compares with accepted results, and duplicates or removes studies |
| `pairs.hpp` | 171 | Pairs in a study, and the search for their worst outages |
| `coverage.hpp` | 110 | How far one relay sees, and whether it ignores the maximum load |
| `trajectory.hpp` | 33 | What relays measure while a fault moves along a line |
| `trip_times.hpp` | 62 | Trip times by the place of the fault along a path |

The following files are in `src/study`.

| File | Lines | What it holds |
| --- | ---: | --- |
| `building.cpp` | 112 | Adds, duplicates, names, and removes studies and contingencies |
| `coverage.cpp` | 443 | Reach of one relay, coverage verdicts, and the maximum load check |
| `pairs.cpp` | 977 | Pairs of a study, the search for their worst cases, and the results kept with the study |
| `results.cpp` | 189 | Solves studies, finds differences, and accepts results |
| `run.cpp` | 362 | Applies conditions to a copy of the network and solves a case |
| `search_common.cpp` | 138 | What the searches for pairs and for coverage share |
| `search_common.hpp` | 46 | Declarations for the file above |
| `trajectory.cpp` | 61 | Solves a fault at many places along a line |
| `trip_times.cpp` | 126 | Trip times along a path of lines |

### edit: changes to a study

The window and the Python module both use these files, so an edit has the same effect from either.

The following headers are in `include/vail/edit`.

| File | Lines | What it holds |
| --- | ---: | --- |
| `records.hpp` | 49 | Visits every record and every reference in a study, gives out identities, and changes numbers |
| `diagram.hpp` | 51 | Geometry of the diagram: routes, lanes, and free places |
| `relay_edit.hpp` | 74 | Adds, renames, removes, and checks relays and their elements |
| `coupling.hpp` | 38 | Rules for lines that run side by side |
| `study_edit.hpp` | 57 | Deletes, renumbers, pastes, and checks equipment in a whole study |

The following files are in `src/edit`.

| File | Lines | What it holds |
| --- | ---: | --- |
| `records.cpp` | 290 | The lists of records and references, and what happens to identities and numbers |
| `diagram.cpp` | 346 | Routes, the choice of lanes, and `place_missing` |
| `relay_edit.cpp` | 406 | Relay edits, and checks of a relay's settings |
| `coupling.cpp` | 105 | Mutual coupling: what is possible, its strength, and k0m |
| `study_edit.cpp` | 473 | Study edits, change of base power, and the model check |

### project: versions of a model

These files compare two versions of a study.

The following headers are in `include/vail/project`.

| File | Lines | What it holds |
| --- | ---: | --- |
| `compare.hpp` | 76 | What differs between two versions of a study, and how to apply it |
| `merge.hpp` | 80 | Brings the changes of two people together |
| `issued.hpp` | 77 | Issued studies: their results, and the check in another model |
| `history.hpp` | 102 | The versions in a file, export, and the common version of two files |
| `model_file.hpp` | 107 | Opening and saving files that several people use, and copies of them on this computer |

The following files are in `src/project`.

| File | Lines | What it holds |
| --- | ---: | --- |
| `compare.cpp` | 531 | Matches items by identity, lists what differs, and applies such a list |
| `merge.cpp` | 910 | What each side changed, what fits together, and what needs a choice |
| `records.hpp` | 21 | What the comparison and the merge both need |
| `issued.cpp` | 647 | Writes and reads issued studies, and solves their cases in another model |
| `history.cpp` | 396 | Reads, writes, clears, and describes the versions |
| `delta.cpp` | 180 | The exact difference between two texts, and how to apply it |
| `delta.hpp` | 18 | Its functions |
| `model_file.cpp` | 481 | Stamps, the check before a save, and the copies |
| `words.cpp` | 215 | Writes values as the dialogs show them |
| `words.hpp` | 20 | Its functions |
| `field_names.cpp` | 175 | The label and unit of every field |
| `field_names.hpp` | 38 | The type of that list |

### io: files

These files read and write studies and foreign formats.

The following headers are in `include/vail/io`.

| File | Lines | What it holds |
| --- | ---: | --- |
| `gzip.hpp` | 30 | Compression in the gzip format |
| `json.hpp` | 31 | A small JSON reader and writer that keeps every digit |
| `model_io.hpp` | 131 | Study files, equipment text, PSS/E data, and COMTRADE |

The following files are in `src/io`.

| File | Lines | What it holds |
| --- | ---: | --- |
| `gzip.cpp` | 551 | Compression in the gzip format, written and read |
| `json.cpp` | 238 | The JSON reader and writer |
| `study_fields.hpp` | 347 | The list of fields of every type, written once for the study file and for Python |
| `study_json.cpp` | 532 | Reads and writes study files, with checks of numbers and references |
| `model_io.cpp` | 313 | Equipment text and COMTRADE |
| `psse.cpp` | 859 | PSS/E raw and sequence data |
| `records.hpp` | 88 | Lines of text with fields in them |

## Desktop application {#app}

The following files are in `src/app`. A row with two names has a header and a source file, and the count is their sum.
[The desktop application](15-desktop-app.md) explains how they work together.

| File | Lines | What it holds |
| --- | ---: | --- |
| `local_copies.hpp`, `.cpp` | 336 | Unsaved work that survives a crash, and the look for newer versions |
| `issued_panel.hpp`, `.cpp` | 476 | The **Issued Results** panel, its report, and the thread that checks |
| `main_window_issued.cpp` | 191 | What the window does with issued studies |
| `history_panel.hpp`, `.cpp` | 214 | The **Version History** panel: the versions in the file |
| `main_window_versions.cpp` | 373 | What the window does with versions: review, export, bring in, and clear |
| `review_panel.hpp`, `.cpp` | 285 | The **Review** panel: the changes of two people, and the choice between them |
| `compare_panel.hpp`, `.cpp` | 400 | The **Changes** panel, and what it marks on the diagram |
| `main.cpp` | 32 | Start of the program |
| `document.hpp`, `.cpp` | 328 | The open study, undo, opening, and saving |
| `main_window.hpp`, `.cpp` | 1,871 | Main window: panels, menus, files, faults, and requests from scripts |
| `main_window_cases.cpp` | 541 | The part of the main window for contingencies, cases, and power flow studies |
| `main_window_pairs.cpp` | 581 | The part of the main window for coordination pairs and their searches |
| `case_tools.hpp` | 37 | Small helpers for lists of cases |
| `one_line_scene.hpp`, `.cpp` | 1,999 | The diagram: mouse, keys, dragging, placing, and the clipboard. Also the view with zoom and pan |
| `one_line_items.hpp`, `.cpp` | 1,081 | Draws equipment, results, arrows, and relay marks |
| `split_view.hpp`, `.cpp` | 248 | One or two views of the diagram, and the handles that open the second |
| `coupling_editor.hpp`, `.cpp` | 504 | The table of mutual couplings in the dialog of a line |
| `equipment_dialog.hpp`, `.cpp` | 1,125 | Properties dialogs of all equipment, system settings, and `NumberField` |
| `equipment_sketch.hpp`, `.cpp` | 229 | The small drawing at the top of a properties dialog |
| `symbols.hpp`, `.cpp` | 212 | The symbols of transformers, sources, loads, shunts, and grounding banks, for the diagram and the dialogs |
| `file_type.hpp`, `.cpp` | 50 | On Windows, opens `.vail` files with Vail |
| `form_kit.hpp` | 120 | Common parts of the forms: headings, widths, and fields with a unit |
| `panels.hpp`, `.cpp` | 975 | Equipment list, properties, fault panel, and fault levels |
| `cases.hpp`, `.cpp` | 653 | The **Studies** tree |
| `case_dialogs.hpp`, `.cpp` | 631 | Dialogs for cases, contingencies, studies, and a set of outages |
| `relays_panel.hpp`, `.cpp` | 1,215 | The **Relays** panel and the settings of relays and elements |
| `relay_view.hpp` | 100 | What the two views of relays share |
| `breaker_dialog.hpp`, `.cpp` | 399 | Dialogs for a relay group with its breaker, and for one relay |
| `pair_dialog.hpp`, `.cpp` | 268 | A pair and its trip matrix |
| `pair_cases.hpp`, `.cpp` | 1,244 | Pairs and their worst cases in the coordination window, and `SearchRunner` |
| `coordination_panel.hpp`, `.cpp` | 1,258 | The four pages of the coordination window, and saving charts |
| `curve_plot.hpp`, `.cpp` | 736 | Time-current chart, with curves that you can drag |
| `reach_plot.hpp`, `.cpp` | 468 | Resistance-reactance chart with zones, blinders, and the path of a fault |
| `time_plot.hpp`, `.cpp` | 398 | Chart of trip time by the place of the fault |
| `plot_box.hpp` | 65 | Frame, axis steps, and labels that the charts share |
| `study_window.hpp`, `.cpp` | 82 | A separate window for one type of study |
| `study_results.hpp`, `.cpp` | 263 | `StudyRunner`, and the tables of power flow studies |
| `scripts_panel.hpp`, `.cpp` | 656 | Script tabs, output, and console |
| `script_editor.hpp`, `.cpp` | 888 | The text editor, colors for Python, and the find bar |
| `script_assist.hpp`, `.cpp` | 751 | Completion, hints, and checks in the editor, and the process that answers them |
| `script_host.hpp`, `.cpp` | 326 | Finds Python, runs scripts in a process, and passes on their requests |
| `message_pipe.hpp` | 32 | The format of messages to and from Python |
| `results_panel.hpp`, `.cpp` | 549 | Plots and tables from scripts |
| `theme.hpp`, `.cpp` | 400 | Themes, all colors, the style sheet, and icons |
| `title_bar.hpp`, `.cpp` | 530 | The title bar of a window, with its menus and buttons |
| `vail.rc` | 1 | Gives the program file its icon |
| `resources/` |  | 49 icons as SVG files, the program icon, and `vail.qrc`, which lists what goes into the program |

## Python {#python}

The compiled module is one file in `src/python`.

| File | Lines | What it holds |
| --- | ---: | --- |
| `core_module.cpp` | 2,355 | The compiled module `vail._core`: the calculations and edits that the Python package calls |

The package `vail` in `python/vail` is what scripts import. Names with an underscore are internal: scripts reach them through `vail`.

| File | Lines | What it holds |
| --- | ---: | --- |
| `__init__.py` | 78 | The names that `import vail` gives you |
| `_study.py` | 475 | `Study`: opening, saving, editing, and running power flows and faults |
| `_base.py` | 1,096 | What every kind of equipment, and every list of equipment, can do |
| `equipment.py` | 3,548 | One class for each kind of equipment. A tool writes this file |
| `_pairs.py` | 591 | Coordination pairs and their cases |
| `results.py` | 877 | Results of power flows, faults, and studies |
| `table.py` | 96 | `Table`: results that print, sort, and save |
| `_xlsx.py` | 99 | Writes Excel files |
| `_plots.py` | 401 | Ready-made plots, with matplotlib |
| `_issued.py` | 118 | Issued studies and their check |
| `_history.py` | 56 | The versions that a file keeps |
| `_compare.py` | 97 | What differs between two studies |
| `_merge.py` | 140 | The changes of two studies in one |
| `_live.py` | 252 | The study and the diagram in the window, for scripts that run there |
| `_host.py` | 329 | Runs your script for the window, and exchanges messages with it |
| `_assist.py` | 452 | Answers the questions of the editor, with the library Jedi |
| `_window_backend.py` | 47 | Sends matplotlib figures to the window |
| `py.typed` | 0 | An empty file. It tells editors that the package has types |

The following tool is in `python/tools`. Run it after a change of a field list.

| File | Lines | What it holds |
| --- | ---: | --- |
| `generate_equipment.py` | 598 | Writes `python/vail/equipment.py` from the field lists in C++ |

The editor needs the libraries Jedi and Parso. Their packages are in `third_party/python`, and the build unpacks them.

## C interface, pyvail, and command line {#c-api}

The window and the package `vail` don't use these files. The C interface is for programs in other languages. The following table is
`include/vail/c_api`.

| File | Lines | What it holds |
| --- | ---: | --- |
| `vail_c_api.h` | 277 | Plain C functions over the calculations, used by `pyvail` |

The following table is `src/c_api`.

| File | Lines | What it holds |
| --- | ---: | --- |
| `vail_c_api.cpp` | 628 | The C functions |

The package `pyvail` in `python/pyvail` uses the C interface.

| File | Lines | What it holds |
| --- | ---: | --- |
| `__init__.py` | 616 | Python classes over the C functions |
| `olxapi.py` | 177 | Functions with the names of the ASPEN OlxAPI |

The following table is `src/cli`.

| File | Lines | What it holds |
| --- | ---: | --- |
| `main.cpp` | 167 | A demonstration program for the command line. It takes no arguments |

## Tests {#tests}

The following tests are in C++, in the folder `tests`.

| File | Lines | What it holds |
| --- | ---: | --- |
| `test_main.cpp` | 71 | Runs all groups of core tests, and counts failures |
| `test_harness.hpp` | 52 | `VAIL_CHECK` and the other checks that the core tests use |
| `test_app.cpp` | 4,141 | The window, with mouse and keyboard events |
| `test_gzip.cpp` | 195 | Compressed files, and what happens when they are damaged |
| `test_model_file.cpp` | 272 | Newer versions, copies, and several programs that save one file at once |
| `test_compare.cpp` | 360 | Identities, and random pairs of studies that are compared and made equal |
| `test_issued.cpp` | 291 | Issued studies, and checks against other models |
| `test_history.cpp` | 419 | The versions in a file, damage, and copies |
| `test_merge.cpp` | 395 | The changes of two people, by hand and at random |
| `random_edits.hpp` | 15 | Random edits of a study, for the tests of the comparison and the merge |
| `test_cases.cpp` | 142 | Cases: file, editing, and solving |
| `test_coordination.cpp` | 516 | Curves, zones, load blocking, enabling conditions, and damage curves |
| `test_coupling.cpp` | 255 | Coupled sections against networks with real buses at their ends, the rules, and k0m |
| `test_edit.cpp` | 195 | Edits of a whole study, and the diagram geometry |
| `test_gpu_compute.cpp` | 64 | Batched faults against the ordinary solver |
| `test_open_conductors.cpp` | 322 | Open conductors, breakers of transformers, inverters at low voltage, and pilot roles |
| `test_pairs.cpp` | 910 | Pairs, verdicts, searches, coverage, and renaming |
| `test_powerflow.cpp` | 191 | Power flow |
| `test_ieee_cases.cpp` | 149 | Power flow of larger networks, checked without the solver |
| `ieee_cases.hpp` | 461 | Data of the IEEE systems with 39, 118, and 300 buses |
| `test_protection.cpp` | 362 | Relay operation, stepped events, breaker duty, and the C interface |
| `test_sparse.cpp` | 158 | The sparse solver against elimination on full matrices |
| `test_exchange.cpp` | 466 | PSS/E data, equipment text, COMTRADE, and fault sweeps with inverters |
| `test_shortcircuit.cpp` | 256 | Faults, checked with the laws of circuits |
| `test_studies.cpp` | 286 | Studies: conditions, file, results, building, and trip times |
| `test_study_file.cpp` | 152 | Study files keep every value |
| `test_transformers.cpp` | 341 | Winding connections, neutrals, grounding banks, and three windings |

The following tests are in Python. The first is in `python/tests`.

| File | Lines | What it holds |
| --- | ---: | --- |
| `test_vail.py` | 1,972 | Tests of the package `vail` |
| `data/version_5.json` | 129 | A study that an earlier version saved |

The second is in `python`.

| File | Lines | What it holds |
| --- | ---: | --- |
| `test_pyvail.py` | 124 | Tests of `pyvail` |

## Other files {#other}

The following table lists what is left in the repository.

| File or folder | What it holds |
| --- | --- |
| `CMakeLists.txt` | What to build, and from which files |
| `docs/guide` | This guide, its figures, its example scripts, and `build.py`, which makes the PDF |
| `docs/*.md` | Design notes on the application, scripting, studies, and coordination |
| `third_party/python` | Jedi and Parso for the script editor |
| `vail_studio_workbench.html` | A web page with a mock-up of a workbench. The program doesn't use it |

[Keyboard and mouse reference](D-shortcuts.md) lists every key and mouse action.
