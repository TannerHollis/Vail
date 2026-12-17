# Python scripting in Vail: plan

For a complete explanation with examples, see the [guide](guide/README.md).

**Built so far: stages 1 to 5: the Python module, saved cases, running scripts in the window, completion, and plots
and data.** The rest is still a plan. Goal: anything that can be done by hand in Vail can be done from a Python script, written and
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

Working now, without the window:

```python
import vail

study = vail.open("north.vail")                     # or vail.new(), vail.sample("6-bus")

# Search
weak = [b for b in study.buses if b.base_kv == 138 and "SUB" in b.name]
same = study.buses.where(base_kv=138, area=1)
line = study.lines["LINE_2_3_CKT1"]

# Edit: all of it happens, or none of it
with study.edit("Uprate the tie"):
    line.x1_pu *= 0.8
    study.loads["LOAD_SUBB_138"].p_mw = 180
study.save()

# Power flow
flow = study.power_flow(load_scale=1.15, outages=[line])
print(flow.converged, flow.losses_mw, flow.buses[3].v_pu)

# Faults
fault = study.fault(line.point(50), "1LG", r_ohm=5)
print(fault.amps, fault.branches[line].start.zero)

sweep = study.sweep(line.points(range(5, 100, 5)), ["3LG", "1LG"], outages=[None, *study.lines])
print(sweep.highest)
sweep.table().to_csv("line_sweep.csv")

# Cases, saved with the study and listed in the window
peak = study.power_flow_cases.add("Peak", load_scale=1.15, outages=[line])
case = study.fault_cases.add("Mid-line", at=line.point(50), type="1LG", r_ohm=5)
print(case.run().amps)
case.at = study.buses[3]
study.fault_cases["Mid-line"].remove()

# Power flow studies: contingencies of the base model (see STUDIES.md)
peak = study.case_studies.add("Summer peak", type="power flow")
peak.add("Normal")
peak.add_outages(study.lines)                      # one contingency per line
peak.add("Load 115%", load_scale=1.15, changes={study.loads[3]: {"p_mw": 55}})
for r in peak.results().problems:
    print(r.contingency, r.lowest_pu, r.loading_pct, r.changes)
peak.accept()                                      # what later changes are compared with
```

In a script run from the window (Script > New Script):

```python
import vail

study = vail.study                                  # the study open in the window
line = study.lines["LINE_2_3_CKT1"]

with study.edit("Uprate the tie"):                  # one step in Undo
    line.x1_pu *= 0.8

vail.view.select(line)
vail.view.zoom_to(line, study.buses[4])
vail.view.split("beside")                           # or "below", or None for one view
print(vail.view.selected)
vail.view.show(study.fault(line.point(50), "1LG"))  # a fault, a power flow or a saved case
study.save()
```

Plots and data:

```python
flow.plot()                                         # voltages against the limits of each bus
flow.plot("loading")                                # the most loaded lines and transformers
ax = sweep.plot(y="i0")                             # along the line, or one row for each bus
ax.figure.savefig("sweep.png")                      # ax is an ordinary matplotlib axes

vail.view.show(sweep.table(), "Sweep")              # a table in the Results panel
vail.to_excel("north.xlsx", {"Buses": flow.bus_table(), "Branches": flow.branch_table()})
```

Relays:

```python
relay = study.relays["RG1_SUBA_L1"]                 # or line.relays
relay.zones["Z2P"].delay_sec = 0.35
relay.zones["Z2P"].min_current_pct = 10             # of the CT rating; below this it does not trip
detector = relay.overcurrent.add("50P", pickup_sec_amps=2, trips=False, ct_primary_amps=800)
relay.zones["Z2P"].enabled_by = detector            # only operates while 50P picks up; None for always
for zone in relay.zones:                            # load encroachment; or load_blocking="area"
    zone.update(load_encroachment_enabled=True, load_blocking="blinders", blinder_right_ohms=8, blinder_left_ohms=8)
curve = relay.overcurrent.add("51P", curve="U3", pickup_sec_amps=5, time_dial=3, ct_primary_amps=800)
curve.time_dial = curve.dial_for(2500, seconds=0.8)  # primary amps
print(curve.time_at(4000))

new = study.relays.add(study.lines[4], "from", name="NORTH", breaker_interrupt_time_sec=0.033)
new.zones.add("Z1P", reach_ohms=12)                 # the angle and k0 come from the line
new.set_ratios(ct_primary_amps=1200)                # of every element it has now; each can have its own
new.pilot.scheme_type = "POTT"

fault = study.fault(line.point(20), "1LG")
print(fault.relays[relay].fastest, fault.relays[relay].time_sec)
print(fault.relay_table())                          # everything that operates, fastest first

study.plot_curves([relay, *study.lines[2].relays], fault)
relay.plot_reach(fault)                            # blinders=True draws whole zones with their blinders
relay.plot_reach(fault, trajectory=True)           # and what it measures as the fault moves along the line
print(relay.zones["Z1P"].trajectory(fault)[:3])     # the same as (percent, ohms)

study.plot_times(line.relays, fault)                # trip time by where the fault is on its line
print(study.trip_times([relay.zones["Z2P"], relay], fault))  # the same as a table; lines=[...] moves it along several lines

study.transformers[1].self_cooled_mva = 60          # what a damage curve needs
line.update(conductor_kcmil=336.4, conductor_start_c=75, conductor_limit_c=200)
print(line.damage_time(12000))                      # seconds it withstands this
study.plot_curves([relay, line], fault)             # also in vail.view.show_curves()

vail.view.show(relay.zones["Z2P"])                  # opens the coordination window, in a script run from the main window
vail.view.show_curves(relay, study.relays[2])       # draws these curves there and no others
```

Transformer sides, neutrals, and grounding banks:

```python
study.grounding_banks.add(study.buses[3], name="ZB1", x0_pu=0.1)
relay = study.relays.add(study.transformers["GSU_T1"], "primary neutral", name="GSU_N")
relay.overcurrent.add("51G", quantity="3I0", curve="U3", pickup_sec_amps=1, time_dial=2, ct_primary_amps=200)
fault = study.fault(2, "1LG")
print(fault.neutral_table())                        # the current up each grounded neutral
```

A two-winding transformer has the ends "primary" and "secondary", and a three-winding one also "tertiary". An autotransformer and a grounding
bank have one "neutral".

Several relays at one breaker:

```python
breaker = study.relays["RG3_SUBA_L2"]
main = breaker.devices.add("A", role="Primary", model="SEL-421", serial_number="1234")  # takes the elements already there
spare = breaker.devices.add("B", role="Backup")     # starts empty
zone = breaker.zones.add("B.Z1P", reach_ohms=8, line_angle_deg=80, ct_primary_amps=800)  # that of A is now "A.Z1P"
print(main.elements, zone.device)
main.in_service = False                             # what does B do alone?
main.in_service = True
zone.move_to(main)                                  # its name becomes "A.Z1P_2", because A has a Z1P
```

Coordination (see COORDINATION_STUDY.md):

```python
study.pairs.min_margin_sec = 0.3                    # for every pair without one of its own
study.pairs.fault_types = ["3LG", "LL", "1LG"]      # leaves out 2LG
study.pairs.find_worst()                            # results are those of the worst cases
for pair in study.pairs.of(relay):                  # Vail finds the pairs
    print(pair, pair.on, pair.results().problems)

pair = study.pairs["RG1_SUBA_L1", "RG4_SUBB_L2"]    # the one that operates first comes first
for check in pair.checks:                           # one for every tick of the trip matrix
    print(check.name, check.primary, check.backup)  # "*" is any element of that relay
pair.tick("Z1P", "67P")                             # another check: a zone against an overcurrent
study.pairs.add(1, 2, matrix=[("Z2P", "Z2P")])      # a pair that Vail does not find

tried = pair.find_worst(two_out=True, far_end_open=True, ground_r_ohm=20)  # every outage near it, the worst first
print(tried.table())
pair.rule_out(study.lines["LINE_4_5_230"], "Bus tie closes")
ground = ("67N", "67N")
print(pair.worst[ground]["1LG"].outages)            # the next worst one, for this check
mine = pair.choose_worst(ground, line.point(90), "1LG", name="Unit 1 off", outages=study.generators[1])
mine.remove()                                       # back to what a search finds
pair.add_case("Weak source", line.point(40), "1LG", check=ground, outages=study.generators[1])
pair.accept()

study.find_coverage(relay)                          # how far its elements see; without a relay, all of them
for r in relay.coverage():                          # the least of its own line, the farthest into the next ones
    print(r.element, r.line, r.own, round(r.percent), r.result, r.outages)
line.max_load_mva = 220                             # what relays have to let through
line.update(max_load_angle_deg=30, max_load_v_pu=0.85)
print(relay.coverage().load_table())                # where each phase element picks up, in percent of that
relay.rule_out(study.lines["LINE_4_5_230"], "Bus tie closes")  # for how far it sees, not for its pairs

upgrade = study.case_studies.add("Line upgrade", terminals=line)  # both ends, or (line, "from") for one
print(upgrade.results().problems)                   # every pair at those terminals
print(study.check_coordination().unchecked)         # pairs that could not be checked, and why
```

An element that has just been added has no pickup or reach and no CT ratio, so it does not operate until
those are set. The window starts them the same way and uses the same functions, so both give the same times.

Names carry their units (`p_mw`, `r_ohm`, `v_pu`) and match the study file. A misspelled property is an error, not a
silent new one. Phasors are ordinary Python complex numbers.

## How it is put together

**Scripts run in a separate Python process, not inside the window.** Stop always works, an endless loop does not freeze
the editor, and a crash in a script or a library cannot take an unsaved study with it.

```
Vail window  <------- pipes ------->  Python process
  diagram, undo, panels                  your script
  script editor, output, plots           vail module = the same C++ solver, compiled in
```

- **The solver is compiled into the Python module**, so studies run at full speed without talking to the window.
- **An edit block sends back one whole study**, which becomes one undo step. That is how Vail's undo works already.
- **If you changed the model by hand while a script was editing it**, the script's edit is refused with a clear message.
  Neither change is silently lost.
- **Changes outside an edit block** are sent together, as one undo step, before anything that needs the window and when
  the script ends. Changes made before an error are kept.
- **A request waits while a dialog is open or something is being dragged**, since both work on a copy of the study.
- **`vail.view.show` sends the conditions, not the numbers.** The window solves them again with the same solver, and
  refuses if the study has changed since.
- **Run starts a fresh Python.** Run Selection and the console carry on in it, with its variables. Stop asks first, then
  ends Python if the script does not respond.
- **The same module works without the window**, for scheduled runs and tests. Only `vail.view` needs the window.
- **Python will ship with Vail**, with numpy, pandas and matplotlib. Until then Vail uses a Python that is installed,
  version 3.10 or later. Script > Python lists them.
- **Opening a study never runs a script.** Scripts are plain `.py` files that run only when the user runs them.

### One list of fields

Saving, loading and Python all walk one list of fields for each kind of equipment, in `src/io/study_fields.hpp`. After
changing it, run `python/tools/generate_equipment.py`, which writes `python/vail/equipment.py`: typed classes with a
one-line description of every property. Completion and help read those. A test fails if the file is out of date or a new
field has no description.

### Cases are part of the study

A power flow or fault case is a named set of conditions stored in the study file. The window and Python use the same
cases: one made in a script appears in the Cases list, and one made by hand can be run from a script. A case stores
conditions, not results.

Running a case goes through one function, `study::run`, for the window, and the same conditions code for Python, so both
give the same answer. Cases follow the model: deleting equipment takes it out of every outage list and removes fault
cases placed on it, and renumbering a bus updates the cases that use it. Older files
still open, but older builds of Vail refuse newer files instead of dropping what they do not know.

### Versions and files

Scripts follow the same rules as the window. `study.save()` adds a version to the file, and refuses to write over what someone else saved.
`study.history()`, `study.export()`, `vail.compare()`, `vail.merge()`, and `vail.bring_in()` work with versions and copies. `study.issue()` writes a study
with its results, and `study.check_issued()` solves them again in another model. A name that ends in `.json` gives plain text, and any
other a compressed file. The [guide](guide/16-python.md#history) has examples.

## The script editor

Scripts open as tabs beside the diagram, so the two can be seen together.

- Highlighting, line numbers, indentation, find and replace, comment toggling, in every Vail theme
- Completion, parameter hints, hover help and go to definition. These come from **Jedi**, a Python library, using the
  generated type information. Completion runs in its own process, so it keeps working while a script runs
- Names from the open study complete too: `study.lines["` offers the real line names
- Errors underlined as you type; a traceback in the output is clickable and jumps to the line
- Run (the whole script or a selection), Stop, and a console that keeps the variables for trying things out
- Output panel for text, and a Results panel where plots and tables can be looked at, copied and saved
- A debugger with breakpoints, after the rest is solid

Working now: everything except the debugger, which belongs to stage 8. The line where a script
failed is marked too.

| Keys | |
| --- | --- |
| Ctrl+Enter, Shift+Enter | Run the script, run the selected lines or the current one |
| Ctrl+. | Stop |
| Ctrl+F, Ctrl+H, Ctrl+G, F3 | Find, replace, go to line, find next |
| Ctrl+/ | Comment or uncomment |
| Ctrl+Space, Ctrl+Shift+Space | Show completions, show the parameters of this call |
| F12 or Ctrl+click | Go to definition |
| Ctrl+S | Save the script being edited, otherwise the study |
| Ctrl+mouse wheel | Text size |

### How completion works

`python/vail/_assist.py` runs in a Python process of its own. It reads scripts and never runs them. Jedi supplies what
follows from the code; Vail adds what Jedi cannot know:

- the names in the open study, wherever a name is accepted: `study.lines["`, `study.fault("`, `load.bus = "`
- the values a parameter or property takes: fault types, solution methods, bus types
- completion inside f-strings and in `[b for b in study.buses if b.`
- descriptions of properties, from the same text that help shows
- a check for properties that vail equipment and results do not have. It says nothing where the type is not certain

Not understood yet: what `b` is in `key=lambda b: b.`, and the keywords of `where()`.

Jedi 0.20.2 and parso 0.8.8 are in `third_party/python`, both MIT licensed. The build unpacks them beside the programs,
and scripts do not see them.

### Plots and tables

- Any matplotlib figure made by a script appears in the Results panel, at `plt.show()` or when the script ends. Plots can
  be zoomed, copied, and saved as PNG or SVG. They stay light in dark themes, as they will be in a report.
- Tables sort by clicking a heading, filter by typing, copy into Excel, and save as CSV. The window shows up to 100,000
  rows.
- Running a script again replaces the tabs with the same names. Two results with one name from the same script are both kept.
- Plots need matplotlib in the Python that Vail uses. Tables, CSV and Excel files need nothing extra.
- With more than eight curves, a sweep plot colors up to three with everything in service, the highest and the lowest. The rest are
  gray.

The editor is adapted from the script editor in mgui Studio and built on Qt's own text widget. QScintilla, the ready-made alternative, is GPL or paid.

## The existing Python wrapper

`python/pyvail` is a thin layer over a C interface. It can add buses, lines, two-winding transformers, generators and
loads, and run basic studies. It cannot change or delete equipment, read it back field by field, or reach three-winding
transformers, relays or the diagram. Each new function has to be written out by hand in three places.

The new module replaces it. `pyvail.olxapi`, which imitates a few ASPEN calls, can be rebuilt on top if it is wanted.

## Order of work

Each stage is usable and tested before the next one starts.

1. **Module. Done.** Model, search, editing, power flow, faults, sweeps and tables, as a Python module without the window.
   Not in it yet: open-conductor faults.
2. **Cases. Done.** Named power flow and fault cases in the core, in the study file, in the window, and in Python.
3. **Run scripts in Vail. Done.** Editor tabs, Run and Stop, output, the live connection, undo, selection and zoom.
4. **Completion. Done.** Type information, Jedi, parameter hints, hover help, live study names, error underlining.
5. **Plots and data. Done.** Results panel, table viewer, CSV and Excel output, ready-made plots for profiles and sweeps.
6. **Relays. Done.** Settings, operating times, coordination pairs, curve and reach plots, and the coordination window from scripts.
7. **Versions. Done.** Comparison, merging, history, and issued studies.
8. **Later.** Debugger, a script library, scripts as menu commands.

## Risks to settle early

- **Packaging.** Settled: the module uses only Python's stable interface, so one compiled file works with Python 3.10 and
  every later version. Tried with 3.11, 3.12 and 3.14. Still to do: a run on a PC without the development tools.
- **Large studies.** Settled: on a made-up network of 5,041 buses and 9,940 lines, copying the study takes 1 ms, and
  writing and reading it as text takes 0.15 s, so sending the whole study on each edit is fine. A power flow takes 0.6 s,
  one fault 0.16 s, and 100 faults 1.2 s.
- **The interface lasts.** Scripts people write will depend on these names, so the names are reviewed before stage 3.
