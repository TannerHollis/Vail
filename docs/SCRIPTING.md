# Python scripting in Vale: plan

Nothing here is built yet. Goal: anything that can be done by hand in Vale can be done from a Python script, written and
run inside the application, with completion, plots and data output.

## What it must do

| Area | From a script |
| --- | --- |
| Model | Read, add, change and delete any equipment, including diagram positions and relays |
| Search | Find equipment by name, number, voltage, area, kind or any condition |
| Diagram | Select, zoom to, highlight, open the second view, choose the quantity shown |
| Power flow | Create, change, store and run cases; read every result |
| Faults | Create, change, store and run cases; sweep buses, line positions, types and outages |
| Output | Plots, tables, CSV and Excel files, text in the output panel |

## What it should feel like

```python
import vale

study = vale.study                                  # what is open in the editor

# Search
weak = [b for b in study.buses if b.kv == 138 and "SUB" in b.name]
line = study.lines["LINE_2_3_CKT1"]

# Edit: one entry in Undo, however much it changes
with study.edit("Uprate the tie"):
    line.x1 *= 0.8
    study.loads["LOAD_SUBB_138"].mw = 180

# Power flow
peak = study.power_flow_cases.add("Peak", load_scale=1.15, outages=[line])
flow = peak.run()
print(flow.converged, flow.losses_mw, flow.bus[3].v_pu)

# Faults
case = study.fault_cases.add("Mid-line", at=line.point(50), type="1LG", r_ohm=5)
fault = case.run()
print(fault.amps, fault.branch[line].start.i0)

sweep = vale.sweep(line.points(range(5, 100, 5)), types=["3LG", "1LG"])
sweep.plot(x="percent", y="amps")
sweep.table().to_csv("line_sweep.csv")

# Drive the window
vale.view.zoom_to(line)
vale.view.show(fault)
```

Names carry their units (`mw`, `r_ohm`, `v_pu`). Phasors are ordinary Python complex numbers.

## How it is put together

**Scripts run in a separate Python process, not inside the window.** Stop always works, an endless loop does not freeze
the editor, and a crash in a script or a library cannot take an unsaved study with it.

```
Vale window  <-- local connection -->  Python process
  diagram, undo, panels                  your script
  script editor, output, plots           vale module = the same C++ solver, compiled in
```

- **The solver is compiled into the Python module**, so studies run at full speed without talking to the window.
- **An edit block sends back one whole study**, which becomes one undo step. That is how Vale's undo works already.
- **If you changed the model by hand while a script was editing it**, the script's edit is refused with a clear message.
  Neither change is silently lost.
- **The same module works without the window**, for scheduled runs and tests. Only `vale.view` needs the window.
- **Python ships with Vale**, at a fixed version, with numpy, pandas and matplotlib. Users can point Vale at their own
  Python environment of the same version instead.
- **Opening a study never runs a script.** Scripts are plain `.py` files that run only when the user runs them.

### One list of fields

Saving and loading already walk a single list of fields for each kind of equipment. The Python properties and the type
information for completion will be generated from that same list, so a new field cannot be missing from one of them. It
needs a unit and a one-line description added per field; those also become the help text shown while typing.

### Cases are part of the study

A power flow or fault case is a named set of conditions stored in the study file. The window and Python use the same
cases: one made in a script appears in the Cases list, and one made by hand can be run from a script. A case stores
conditions, not results.

This is new work in the core, and useful without Python. Today the fault panel and the power flow settings are not saved.

## The script editor

Scripts open as tabs beside the diagram, so the two can be seen together.

- Highlighting, line numbers, indentation, find and replace, comment toggling, in every Vale theme
- Completion, parameter hints, hover help and go to definition. These come from **Jedi**, a Python library, using the
  generated type information. Completion runs in its own process, so it keeps working while a script runs
- Names from the open study complete too: `study.lines["` offers the real line names
- Errors underlined as you type; a traceback in the output is clickable and jumps to the line
- Run (the whole script or a selection), Stop, and a console that keeps the variables for trying things out
- Output panel for text, and a Plots panel where each figure can be zoomed, copied and saved
- A debugger with breakpoints, after the rest is solid

The editor is built on Qt's own text widget. QScintilla, the ready-made alternative, is GPL or paid.

## The existing Python wrapper

`python/pyvale` is a thin layer over a C interface. It can add buses, lines, two-winding transformers, generators and
loads, and run basic studies. It cannot change or delete equipment, read it back field by field, or reach three-winding
transformers, relays or the diagram. Each new function has to be written out by hand in three places.

The new module replaces it. `pyvale.olxapi`, which imitates a few ASPEN calls, can be rebuilt on top if it is wanted.
The wrapper's arc-flash function is labelled IEEE 1584-2018 but does not follow that standard, so it is not carried over.

## Order of work

Each stage is usable and tested before the next one starts.

1. **Module.** Model, search, editing, power flow, faults, sweeps and tables, as a Python module without the window.
   Every sample study gives the same numbers as the C++ tests.
2. **Cases.** Named power flow and fault cases in the core, in the study file, in the window, and in Python.
3. **Run scripts in Vale.** Editor tabs, Run and Stop, output, the live connection, undo, selection and zoom.
4. **Completion.** Type information, Jedi, parameter hints, hover help, live study names, error underlining.
5. **Plots and data.** Plots panel, table viewer, CSV and Excel output, ready-made plots for profiles and sweeps.
6. **Later.** Debugger, coordination curves and relay settings from Python, a script library, scripts as menu commands.

## Risks to settle early

- **Packaging.** The compiled module must match the bundled Python version exactly. Stage 1 proves this on a clean PC.
- **Large studies.** Sending the whole study on each edit is simple, and measured on a large network in stage 1. If it is
  too slow, only the changed equipment is sent.
- **The interface lasts.** Scripts people write will depend on these names, so the names are reviewed before stage 3.
