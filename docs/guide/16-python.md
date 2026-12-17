# Python

Everything that the window calculates, you can also calculate from a Python script: a thousand faults in a loop, an outage study that
writes a workbook, or a network that is built from a list. The package is called `vail`. This chapter explains how it is built on the
same C++ code as the window, how a script works on the open study without putting it at risk, and how to solve seven real tasks.

> **In this chapter:** You learn how to do the following:
>
> - Open, change, solve, and save a study from Python, inside and outside the window.
> - Explain what an object such as `study.lines[1]` is, and why it never goes stale.
> - Group changes so that all of them happen, or none.
> - Follow a script from the **Run Script** command to one undo step in the window.
> - Write scripts for fault profiles, outage studies, relay settings, weak buses, network building, and Excel reports.

## A first script

There are two places to run a script. In the window, open **Script > New Script**, type the code, and press
<kbd>Ctrl</kbd>+<kbd>Enter</kbd>. The name `vail.study` then stands for the study that is open. Outside the window, any Python of
version 3.10 or later works once it finds the package, and you open a study file yourself.

The following script works in the window. It changes a line, places a fault in the middle of it, and shows the result on the diagram.

```python
import vail

study = vail.study                       # the study in the window
line = study.lines["LINE_2_3_CKT1"]

with study.edit("Uprate the tie"):       # one undo step
    line.x1_pu *= 0.8

fault = study.fault(line.point(50), "1LG", r_ohm=5)
print(fault.amps)
vail.view.show(fault)
```

Outside the window, replace the third line with `study = vail.open("north.vail")` or `study = vail.sample("6-bus")`, and leave out the
last line, because there is no diagram to show it on. The following picture shows a longer version of this script after a run.

![The Vail window with a one-line diagram on the left, the Scripts panel with a script on the right, and the Output panel with printed currents below.](images/16-window.png "A script in the window. The diagram shows the fault that the script asked for, and the **Output** panel shows what it printed.")

> **Tip:** To use the package outside the window, set the environment variable `PYTHONPATH` to the folder that holds `vail`. After a
> build, that is `build\Release\python`. [Build, test, and extend Vail](17-build-test-extend.md) shows the commands.

## How the package is built

The package has no calculations of its own. Four layers lead from your script to the solvers, and the following figure shows them.

![Four layers from top to bottom: your script, the Python files of the package, the C++ module _core, and the core library.](figures/16-layers.svg "The layers of the `vail` package.")

### The C++ module

The file `_core.pyd`, or `_core.so` on macOS and Linux, is a C++ extension: a library that Python loads like a module. It holds a study of the same type as the window's
and calls the same functions. The module uses the *stable application binary interface* of Python, a subset of functions that stays
compatible from one version of Python to the next. So one file works with every version from 3.10 on, and you can update Python without
a new build of Vail.

The module doesn't have a function for each field. It walks the list of fields that also drives the study file, which
[Study files and exchange formats](14-study-files.md) describes. Setting one value looks like this:

```cpp src/python/core_module.cpp
T& item = need(model(self), k, all, id);
T draft = item;
if constexpr (std::is_same_v<T, protection::RelayGroup>) fill_relay(study.network, draft, values);
else Setter::fill(draft, values);
// ...
check_links(model(self), draft);
check_name(all, draft);
item = std::move(draft);
```

The change goes into a copy, named `draft`. Only when the type, the range, the links to other equipment, and the name have passed
their checks does the copy take the place of the item. If a check fails, Python gets an error, and the item is as it was.

A long calculation must not freeze everything else in Python. The module therefore solves on a copy of the study, and lets go of
Python's global lock while it does, so that other threads keep running.

### Generated classes

A C++ module with functions such as `get("line", 1, "x1_pu")` would work, but your editor couldn't help you with it. So the package
has a class for each kind of equipment, with a property for each field, its type, and a description. A program writes that file from
the list of fields:

```python python/vail/equipment.py
class Line(LineBase):
    """A transmission line."""

    __slots__ = ()
    kind = "line"
    # ...
    @property
    def bus_from(self) -> Bus:
        """Bus at the start. Positions along the line are measured from here."""
        return self._link("bus_from", "bus")
```

The file stores a bus number, but the property returns the bus itself, because the generator has a list of fields that are links.
What can't be generated, such as `line.point(50)`, is in the class `LineBase`, written by hand. A test compares the generated file
with the present list of fields, so a forgotten field can't stay unnoticed.

### Handles instead of copies

What is `study.lines[1]`? It isn't the line. It is a *handle*: a small object that holds the study, the kind, and the number. Each time
that you read a property, the handle asks the module, which looks up where the line is at that moment. The following figure shows two
handles to one line.

![Two handles with kind line and number 1 point to an index, which points to the first entry in the list of lines.](figures/16-handles.svg "Two handles, one line. An index from kind and number to the position makes each look-up a single step.")

The alternative would be a pointer to the line in memory. A pointer breaks as soon as you add a line and the list moves to a larger
block of memory, or when you undo. A handle survives all of that. It has three consequences for your scripts:

- Two handles to the same equipment are equal, and you can use them as keys in a dictionary.
- A change through one handle is visible through every other one.
- After you delete the equipment, `line.exists` is `False`, and any other use gives an error instead of old numbers.

The base class shows how little there is in a handle:

```python python/vail/_base.py
class Equipment:
    """One item in a study. Reading or setting a property reads or changes the study itself."""

    __slots__ = ("study", "id")
    # ...
    def _get(self, field: str) -> Any:
        return self.study._core.get(self.kind, self.id, field)

    def _set_all(self, fields: dict[str, Any]) -> None:
        self.study._core.set(self.kind, self.id, fields)
        self.study._changed()
```

Python normally lets you create an attribute by assigning to it, so a misspelled name would be accepted and do nothing. The classes
refuse that: `line.lenght_miles = 30` gives an error that suggests `length_miles`.

### Collections

Each kind has a collection, such as `study.buses`, `study.lines`, or `study.relays`. The following table lists what you can do with any
of them.

| Code | Result |
|---|---|
| `study.lines[1]`, `study.lines["LINE_2_3_CKT1"]` | One item by number or by name, or an error that suggests a similar name |
| `study.lines.get("TIE")` | The same, but `None` if there is none |
| `study.lines.find("LINE_2*")` | All items whose name matches |
| `study.buses.where(base_kv=138)` | All items with these values |
| `study.lines.values("x1_pu")` | One property of all items as a list, faster than a loop |
| `study.lines.table("name", "x1_pu")` | Several properties as a table |
| `study.buses.add(138, name="TAP")` | Adds an item and returns its handle |
| `len(...)`, `for line in study.lines` | Count, and loop in study order |

[Scripting reference](B-scripting-reference.md) lists every collection, class, property, and method.

## Changing a study safely

A change that fails halfway is worse than one that fails. Think of a script that raises the rating of a line, changes its impedance,
and then stops at a typing mistake: the model is now half of one thing and half of another. A block with `study.edit` prevents that:

```python python/vail/_study.py
@contextmanager
def edit(self, name: str = "Edit") -> Iterator[Study]:
    # ...
    before = self._core.copy()
    try:
        yield self
    except BaseException:
        self._core.restore(before)
        self._changed()
        raise
```

The method copies the study when the block starts, and puts the copy back if anything goes wrong inside. Copying is affordable because
a study is small: thousands of records, not millions. This is the idea of a *transaction* in a database: all changes or none.

The following script shows the three safety nets: the block, the checks of names and types, and an independent copy for trying
something out.

```python ch16_edit.py
import vail

study = vail.sample("6-bus")
line = study.lines[1]
try:
    with study.edit("Upgrade the line"):
        line.rate_a_mva = 250
        line.x1_pu = 0.06
        study.buses.add(-138, name="SUBA_138B")
except vail.StudyError as error:
    print(f"Refused: {error}")
print(f"After the block: {line.rate_a_mva:g} MVA, {line.x1_pu} pu, {len(study.buses)} buses")

mistakes = (lambda: setattr(line, "lenght_miles", 30),
            lambda: study.buses["SUBA"],
            lambda: setattr(line, "x1_pu", "high"))
for attempt in mistakes:
    try:
        attempt()
    except (AttributeError, vail.StudyError, TypeError) as error:
        print(f"{type(error).__name__}: {error}")

copy = study.copy()
copy.lines[1].remove()
print(f"The copy has {len(copy.lines)} lines, the study {len(study.lines)}")
print("The handle of the removed line:", repr(copy.lines.get(1)))
```

The output is as follows:

<!-- output: ch16_edit.py -->
```output
Refused: base_kv should be greater than zero.
After the block: 150 MVA, 0.08 pu, 6 buses
AttributeError: Line has no property 'lenght_miles'. Did you mean 'length_miles'?
StudyError: There is no Bus 'SUBA' in this study. Did you mean 'SUBA_138'?
StudyError: x1_pu should be a number.
The copy has 3 lines, the study 4
The handle of the removed line: None
```

The bad voltage undid the new rating and the new reactance too. The next three lines show how the messages help you find a mistake.

> **Limitation:** A study that you opened from a file has no undo in Python. You have the edit block, `study.copy()`, and the file on
> disk. Undo steps exist only for the study in the window.

## Results

The methods `power_flow`, `fault`, and `sweep` return objects that don't change any more. They hold numbers, not handles, so you can
solve, change the model, solve again, and compare the two. The following table lists the most used ones.

| Object, and where it comes from | Examples |
|---|---|
| `PowerFlow`, from `study.power_flow()` | `flow.losses_mw`, `flow.buses[3].v_pu`, `flow.branches[line].loading_pct` |
| `Fault`, from `study.fault(bus, "1LG")` | `fault.amps`, `fault.z1_pu`, `fault.buses[2].voltage.a`, `fault.relays[relay].fastest` |
| `Sweep`, from `study.sweep(places, types)` | `sweep.highest`, `sweep.table()`, `sweep.plot()` |
| `Phasors`, for any three-phase quantity | `.a`, `.b`, `.c`, `.zero`, `.positive`, `.negative`, `.residual` |
| `Table`, from the `table` methods | `.sort()`, `.where()`, `.to_csv()`, `.to_excel()`, `.to_pandas()` |

A phasor quantity stores the three sequence components and works out the phases when you ask, with the equations of
[Symmetrical components](05-symmetrical-components.md). The results also remember the conditions that they were solved for. That is how
`vail.view.show(fault)` can show them in the window, as the section about the window explains.

The package needs no other packages for calculations, tables, and Excel files. The workbook writer is a short module that writes the
compressed text files inside an `.xlsx` file directly. Plots need `matplotlib`, and `to_pandas()` needs `pandas`.

## Compare two studies {#compare}

The function `vail.compare` lists what differs between two studies. Each can be a study or a file:

```python
import vail

before = vail.sample("6-bus")
after = before.copy()
after.lines[1].x1_pu = 0.09
after.lines[1].name = "NORTH 1"
after.loads[1].remove()
print(vail.compare(before, after))
```

The output is as follows:

```output
Line NORTH 1: Name: LINE_2_3_CKT1 → NORTH 1, X1: 0.08 pu → 0.09 pu, X2: 0.08 pu → 0.09 pu
Load LOAD_SUBB_138 deleted
```

The result is a tuple of changes, each with its `kind`, `name`, and `fields`, so a script can act on it. To leave out what only moved on
the diagram, use `.about("model")`. To get a table for Excel, use `.table().to_excel("changes.xlsx")`.

A line is recognized by its identity, `line.uid`, which stays the same when you change its name or number.
[Study files](14-study-files.md#identities) explains identities.

## Bring the changes of two people together {#merge}

The function `vail.merge` does the [review of the window](14-study-files.md#review) in a script. It takes the study that both started from, and
the two studies that came from it:

```python
import vail

base = vail.sample("6-bus")
mine, theirs = base.copy(), base.copy()
mine.lines[1].rate_a_mva = 200
mine.buses[4].name = "SUBB 230"
theirs.lines[1].rate_a_mva = 180
theirs.loads[1].p_mw = 95

print(vail.merge(base, mine, theirs))
result = vail.merge(base, mine, theirs, choose="theirs")
print(result)
print(result.study.lines[1].rate_a_mva, result.study.buses[4].name)
```

The output is as follows:

```output
To choose:
  Line LINE_2_3_CKT1, Ratings: Rating: 150 MVA → mine 200 MVA, theirs 180 MVA
3 changes fit together.
180.0 SUBB 230
```

Until every conflict has an answer, `result.study` is `None`, so a script can't save half a result by accident. The argument `choose` can
also be a function. It gets one conflict at a time, and returns `"mine"`, `"theirs"`, or `None` to leave it open:

```python
def relays_from_me(conflict):
    return "mine" if conflict.kind in ("Relay group", "Distance zone") else "theirs"
```

Each of the three can also be a file. If `theirs` is `"north.vail"`, then
`result.study.save("north.vail")` replaces that file only if nobody has saved it since.

### Versions and copies {#history}

Each `study.save()` adds a version to the [history in the file](14-study-files.md#history), as in the window. The method `study.history()` returns
them, the newest first:

```python
import tempfile
from pathlib import Path

import vail

folder = Path(tempfile.mkdtemp())
study = vail.sample("6-bus")
study.save(folder / "north.vail")
study.lines[1].rate_a_mva = 200
study.save(name="As sent out")

study.save(folder / "north - trial.vail")
study.loads[1].p_mw = 95
study.save()

north = vail.open(folder / "north.vail")
for version in north.history():
    print(version.name or "-", "|", version.what or "First version")
print(north.history()[-1].study().lines[1].rate_a_mva)

result = vail.bring_in(north, folder / "north - trial.vail")
result.study.save()
print(result.study.history()[0].brought, vail.open(folder / "north.vail").loads[1].p_mw)
```

The output is as follows:

```output
As sent out | Line LINE_2_3_CKT1 changed
- | First version
150.0
('north - trial.vail',) 95.0
```

The function `vail.bring_in` finds the last version that both files have in common, and returns the same kind of result as `vail.merge`. It also
takes the argument `choose`. `study.export(path)` writes the saved version without its history, and `study.clear_history()` removes the earlier
versions with the next save.

### Issued studies {#issued}

The method `study.issue(path)` writes the saved version [with its results](14-study-files.md#issue), and returns the reasons to look at it again. Later,
`check_issued` solves the same cases in another model:

```python
import tempfile
from pathlib import Path

import vail

folder = Path(tempfile.mkdtemp())
study = vail.sample("6-bus")
study.pairs.find_worst()
study.pairs.accept()
study.save(folder / "north.vail")
print(study.issue(folder / "north - issued.vail"))

for source in study.generators:
    source.xd_sub_pu *= 1.6
    source.x2_pu *= 1.6
study.save()

issued = vail.open(folder / "north - issued.vail")
print(len(issued.issued.results), "results, solved again:", issued.check_issued().same)

check = issued.check_issued(folder / "north.vail", search=True)
for result in check.changed()[:3]:
    print(result.item, "|", result.issued, "|", result.now)
```

The output is as follows:

```output
()
76 results, solved again: True
Phase overcurrent, 3LG | The primary does not operate | -0.715 s, margin too short
Phase overcurrent, LL B-C | The primary does not operate | -2.360 s, margin too short
Phase overcurrent, 2LG B-C | The primary does not operate | -0.475 s, margin too short
```

Without `search=True`, only the issued cases are solved. If `check.search_again` is true, then another outage can be the worst one now.

## Seven tasks

The first six of the following scripts are complete. They use the sample studies, so you can run them as they are. In the window, replace
`vail.sample("6-bus")` with `vail.study`.

### Faults along a line

**Task:** Find how the fault current changes along a line, and which relay element trips first at each place.

The method `line.points` makes the places, and `study.sweep` solves every combination of place and type on all processor cores. With
`relays=True`, each result also has what every relay does.

```python ch16_line_profile.py
import vail

study = vail.sample("6-bus")
line = study.lines["LINE_2_3_CKT1"]
relay = study.relays["RG1_SUBA_L1"]

sweep = study.sweep(line.points(range(10, 100, 20)), types=["3LG", "1LG"], relays=True)

print("  %  type  fault A  relay A  3I0 A  first trip")
for point in sorted(sweep, key=lambda p: (p.type, p.percent)):
    seen = point.relays[relay]
    trip = f"{seen.fastest} {seen.time_sec:.3f} s" if seen.operates else "none"
    ground = abs(seen.current.residual)
    print(f"{point.percent:3.0f}  {point.type[:3]}  {point.amps:8.0f}",
          f" {seen.current.highest:7.0f}  {ground:5.0f}  {trip}")

worst = sweep.highest
print(f"\nHighest: {worst.amps:.0f} A, {worst.type} at {worst.percent:.0f}% of {line}")
```

The output is as follows:

<!-- output: ch16_line_profile.py -->
```output
  %  type  fault A  relay A  3I0 A  first trip
 10  1LG      4526     3418   3777  Z1G 0.000 s
 30  1LG      4044     2553   2756  Z1G 0.000 s
 50  1LG      3874     1964   2048  Z1G 0.000 s
 70  1LG      3946     1509   1482  Z1G 0.000 s
 90  1LG      4282     1104    954  Z2G 0.300 s
 10  3LG      3998     2868      0  Z1P 0.000 s
 30  3LG      3811     2314      0  Z1P 0.000 s
 50  3LG      3747     1865      0  Z1P 0.000 s
 70  3LG      3792     1475      0  Z1P 0.000 s
 90  3LG      3959     1112      0  Z2P 0.300 s

Highest: 4526 A, 1LG at 10% of LINE_2_3_CKT1
```

The current at the fault is highest near the ends, where a source is close, and lowest near the middle. The current that the relay
sees falls all the way. That is the reason why a fault current alone can't tell a relay how far away a fault is, and a distance relay
divides voltage by current instead. Zone 1 covers the faults up to 70%, and zone 2 takes the one at 90% after 0.3 s. Compare that with
the reach of 80% in [Study files and exchange formats](14-study-files.md).

### An outage study

**Task:** Take each line and transformer out in turn, and list the outages that overload something. This is the N-1 study of a
planner: the system has to work with any one element missing.

```python ch16_outages.py
import vail

study = vail.sample("14-bus")
rows, unsolved = [], []
for branch in [None, *study.lines, *study.transformers]:
    name = branch.name if branch else "(nothing)"
    try:
        flow = study.power_flow(outages=[branch] if branch else [])
    except vail.StudyError as error:
        unsolved.append(f"{name}: {str(error).splitlines()[-1].strip()}")
        continue
    if not flow.converged:
        unsolved.append(f"{name}: no solution")
        continue
    low = min(flow.buses, key=lambda b: b.v_pu)
    full = max(flow.branches, key=lambda b: b.loading_pct or 0)
    rows.append((name, flow.losses_mw, low.v_pu, low.name, full.loading_pct, full.name))

table = vail.Table(("out", "losses_mw", "lowest_pu", "at", "loading_pct", "on"), rows)
print(table.sort("loading_pct", descending=True).to_text(rows=8))
print(f"\n{len(rows)} solved. Without a solution:", *unsolved or ["none"], sep="\n  ")
```

The output is as follows:

<!-- output: ch16_outages.py -->
```output
out           losses_mw  lowest_pu  at         loading_pct  on
------------  ---------  ---------  ---------  -----------  ------------
L01_1_2_CKT1     41.973    0.99348  BUS05_138       175.81  L02_1_5
L02_1_5              21     1.0064  BUS05_138       161.97  L01_1_2_CKT1
L07_4_5            16.1       1.01  BUS03_138       119.86  L01_1_2_CKT1
L06_3_4          13.677       1.01  BUS03_138        109.3  L01_1_2_CKT1
XFMR_5_6         16.676       1.01  BUS03_138        108.6  L01_1_2_CKT1
L11_6_13         14.382    0.99798  BUS13_69        106.07  L01_1_2_CKT1
L09_6_11          13.56       1.01  BUS03_138       105.76  L01_1_2_CKT1
L16_13_14        13.526       1.01  BUS03_138       105.67  L01_1_2_CKT1
... 12 more rows

20 solved. Without a solution:
  XFMR_7_8: Not connected to the swing bus: 8 BUS08_13KV8.
```

An outage that cuts off a part of the network has no solution, and `study.power_flow` raises a `StudyError` that names the buses. The
script collects those instead of stopping. The worst outage is the first circuit from bus 1 to bus 2: it puts 176% of its rating on
the other line out of bus 1.

The choice `min(flow.buses, key=...)` works because a result collection is a normal Python sequence. The expression `b.loading_pct or 0`
covers branches without a rating, which have no loading.

> **Tip:** If you want to keep the outages with the study and see them in the window, then make a power flow study with
> `study.case_studies.add` and `add_outages`. [Cases and studies](13-cases-and-studies.md) describes it.

### A time dial for a chosen time

**Task:** The ground element of a relay should trip in 0.8 s for a fault to ground at the far bus. Find the time dial.

The element uses the very inverse curve of IEEE C37.112. With $M$ as the multiple of pickup and $TD$ as the time dial, its time is as
follows:

$$ t = TD \left( \frac{19.61}{M^2 - 1} + 0.491 \right) \tag{1} $$

The time is proportional to the time dial, so you can solve for it directly. The script works out the numbers by hand first, and then
asks Vail.

```python ch16_time_dial.py
import vail

study = vail.sample("6-bus")
relay = study.relays["RG1_SUBA_L1"]
element = relay.overcurrent["67N"]
fault = study.fault(study.buses["SUBB_138"], "1LG")

amps = abs(fault.relays[relay].current.residual)
multiple = amps / element.pickup_amps
print(f"{element}: pickup {element.pickup_amps:.0f} A, {element.curve}, time dial {element.time_dial}")
print(f"1LG at {fault.place}: 3I0 is {amps:.1f} A, or {multiple:.3f} times pickup")

A, B, P = 19.61, 0.491, 2.0  # the very inverse curve of IEEE C37.112
shape = A / (multiple**P - 1) + B
print(f"Time by hand {element.time_dial * shape:.3f} s, from Vail {element.time_at(amps):.3f} s")

wanted = 0.8
dial = element.dial_for(amps, wanted)
print(f"Time dial for {wanted} s by hand {wanted / shape:.3f}, from Vail {dial:.3f}")

with study.edit("Set the ground time dial"):
    element.time_dial = round(wanted / shape, 2)
print(f"With time dial {element.time_dial}: {element.time_at(amps):.3f} s")
```

The output is as follows:

<!-- output: ch16_time_dial.py -->
```output
RG1_SUBA_L1 67N: pickup 240 A, IEEE very inverse, time dial 1.2
1LG at SUBB_138: 3I0 is 669.1 A, or 2.788 times pickup
Time by hand 4.063 s, from Vail 4.063 s
Time dial for 0.8 s by hand 0.236, from Vail 0.236
With time dial 0.24: 0.813 s
```

Follow the numbers: $669.1 / 240 = 2.788$, and $2.788^2 - 1 = 6.773$. The bracket of equation (16.1) is $19.61 / 6.773 + 0.491 = 3.386$.
With the time dial of 1.2, the time is 4.063 s. For 0.8 s, you need $0.8 / 3.386 = 0.236$. Rounded to a setting that a relay accepts,
0.24 gives 0.813 s.

> **Important:** The current is the one that the relay measures, three times the zero-sequence current in its line. The current at the
> fault is much higher, because it also comes through the other line and the transformer.

### Weak buses

**Task:** Rank the buses by strength, and estimate how much the voltage moves when the reactive load changes.

The fault level $S_{sc}$ in megavolt-amperes (MVA) is a common measure of strength. A rule of thumb says that a change of reactive
power $\Delta Q$ moves the voltage by the following share:

$$ \frac{\Delta V}{V} \approx \frac{\Delta Q}{S_{sc}} \tag{2} $$

The script adds a capacitor of 10 Mvar to each bus in turn, solves, removes it, and compares the change with the rule.

```python ch16_weak_buses.py
import vail

study = vail.sample("6-bus")
base = study.power_flow(tap_changers=False)
rows = []
for bus in study.buses:
    level = study.fault(bus, "3LG", inverters=False).mva
    with study.edit("Try"):
        extra = study.shunts.add(bus, b_mvar=10)
    after = study.power_flow(tap_changers=False).buses[bus].v_pu
    extra.remove()
    rows.append((bus.name, bus.type, level, 100 * 10 / level, 100 * (after - base.buses[bus].v_pu)))

table = vail.Table(("bus", "type", "fault_mva", "rule_pct", "flow_pct"), rows)
print(table.sort("fault_mva").to_text())
```

The output is as follows:

<!-- output: ch16_weak_buses.py -->
```output
bus        type   fault_mva  rule_pct  flow_pct
---------  -----  ---------  --------  --------
SOLAR_138  PV        676.64    1.4779         0
SUBB_138   PQ        888.81    1.1251   0.21262
SUBA_138   PQ        916.33    1.0913   0.33376
SUBB_230   PQ        964.69    1.0366   0.33759
GEN1_13.8  Slack     1135.3   0.88086         0
NORTH_230  PV        1280.9   0.78071         0
```

The ranking by fault level puts the solar bus last, as you would expect at the end of a line. The rule, though, overstates the change
by a factor of three to five, and the power flow shows no change at all at three buses. The reason is the generators. In the rule,
a generator is a voltage behind its subtransient reactance, which is right for the first cycles. In a power flow, the voltage
regulator has had time to act and holds the voltage of its own bus, so the bus has type `PV` or `Slack`, and buses nearby are held too.

The lesson is general: fault level answers a question about the first instant, and a power flow answers one about the steady state.
[Power flow](08-power-flow.md) shows what happens when a generator runs into its limit of reactive power.

### A network from nothing

**Task:** Model a utility source, a 69 kV line, and a transformer for a plant, and check the faults at the plant by hand.

```python ch16_new_study.py
from math import sqrt

import vail

study = vail.new(base_mva=100)
with study.edit("Build the network"):
    source = study.buses.add(69, name="SOURCE 69")
    plant = study.buses.add(69, name="PLANT 69")
    low = study.buses.add(13.8, name="PLANT 13.8")
    study.generators.add(source, name="UTILITY", mva_base=1000, p_mw=0,
                         xd_sub_pu=0.10, x2_pu=0.10, x0_pu=0.10)
    study.lines.add(source, plant, name="LINE 69", length_miles=5,
                    r1_pu=0.02, x1_pu=0.10, r0_pu=0.06, x0_pu=0.30)
    study.transformers.add(plant, low, name="T1", r1_pu=0.0, x1_pu=0.40, r0_pu=0.0, x0_pu=0.40,
                           conn_primary="delta-lagging", conn_secondary="wye-grounded")
    study.loads.add(low, name="PLANT LOAD", p_mw=12, q_mvar=5)
print(study, "problems:", [str(p) for p in study.check()])

flow = study.power_flow()
print(f"Voltage at {low}: {flow.buses[low].v_pu:.4f} pu, losses {flow.losses_mw:.3f} MW")

z1 = 0.10j + complex(0.02, 0.10) + 0.40j  # source, line, and transformer in series
z0 = 0.40j  # the delta keeps the zero sequence of the line and the source out
base_amps = 100_000 / (sqrt(3) * 13.8)
for type, by_hand in (("3LG", 1 / abs(z1)), ("1LG", 3 / abs(2 * z1 + z0))):
    amps = study.fault(low, type).amps
    print(f"{type} at {low}: {by_hand * base_amps:.1f} A by hand, {amps:.1f} A from Vail")
```

The output is as follows:

<!-- output: ch16_new_study.py -->
```output
<Study not saved: 3 buses, 1 lines> problems: []
Voltage at PLANT 13.8: 0.9699 pu, losses 0.036 MW
3LG at PLANT 13.8: 6969.0 A by hand, 6969.0 A from Vail
1LG at PLANT 13.8: 7842.0 A by hand, 7842.0 A from Vail
```

You can follow the faults on paper. All values are per unit on 100 MVA. The positive-sequence impedances of source, line, and
transformer are in series:

$$ Z_1 = j0.10 + (0.02 + j0.10) + j0.40 = 0.02 + j0.60, \quad |Z_1| = 0.60033 \tag{3} $$

The base current at 13.8 kV is $100000 / (\sqrt{3} \times 13.8) = 4183.7$ A. A three-phase fault gives

$$ I_{3LG} = \frac{4183.7}{0.60033} = 6969\ \text{A} \tag{4} $$

For a line-to-ground fault, the zero-sequence current flows from ground through the grounded wye. The delta on the 69 kV side closes its path,
so nothing beyond the transformer matters, and $Z_0 = j0.40$:

$$ I_{1LG} = \frac{3 \times 4183.7}{|2 Z_1 + Z_0|} = \frac{12551}{|0.04 + j1.60|} = 7842\ \text{A} \tag{5} $$

The ground fault is the larger one. That is normal next to a transformer with a delta and a grounded wye, and it is the reason why a
breaker there has to be checked for both.

Equipment that you add without a position gets one when the study opens in the window, so a network from a script has a diagram at once.

### Results in a workbook

**Task:** Write voltages, loadings, and fault levels to one Excel file with a sheet each.

```python ch16_to_excel.py
import tempfile
from pathlib import Path

import vail

study = vail.sample("6-bus")
flow = study.power_flow()
levels = study.sweep(study.buses, types=["3LG", "1LG"], from_power_flow=True)
table = levels.table().select("place", "type", "amps", "x_over_r")
path = Path(tempfile.mkdtemp()) / "six-bus.xlsx"
vail.to_excel(path, {
    "Voltages": flow.bus_table(),
    "Loading": flow.branch_table().sort("loading_pct", descending=True),
    "Fault levels": table,
})
print(f"{path.name}: {path.stat().st_size:,} bytes")
print(table.sort("amps", descending=True).to_text(rows=5))
```

The output is as follows:

<!-- output: ch16_to_excel.py -->
```output
six-bus.xlsx: 4,924 bytes
place      type     amps  x_over_r
---------  ----  -------  --------
GEN1_13.8  1LG   51422.9    34.614
GEN1_13.8  3LG   50756.3    34.614
SUBA_138   1LG    4975.9    24.016
SUBB_138   1LG    4536.9    19.944
SUBA_138   3LG    4124.2    24.016
... 7 more rows
```

The file opens in Excel with a bold heading row that stays in view. The numbers are numbers, not text, so you can calculate with them.
To get a comma-separated file instead, call `to_csv` on any table.

### A plot

**Task:** Draw the fault current along a line for three types of fault.

```python
sweep = study.sweep(line.points(range(5, 100, 5)), ["3LG", "1LG", "LL"])
sweep.plot()
```

In the window, the plot appears as a tab in the **Results** panel, with buttons to copy and save it. Outside the window, `plot()`
returns the axes of `matplotlib`, and you call `savefig` on the figure as usual. The following picture shows the result for the line of
the first script, with its lower reactance.

![The Results panel with a plot of three curves of fault current over the distance along a line.](images/16-plot.png "The plot in the **Results** panel. The ground fault rises most near the ends.")

## How the window runs a script

A script can do anything that a program can do: loop without end, use up all memory, or crash in a library. If it ran inside the
window's own process, then each of these would take your unsaved study with it. Vail therefore starts Python as a separate process.
The following figure shows who holds what.

![Two dashed groups, the Vail window and Python, with the parts of each, and two arrows for the messages between them.](figures/16-processes.svg "The window and the script are separate programs. Only messages go between them.")

### Which Python

Vail doesn't bring a Python of its own. It uses one that is installed on the computer, with the packages that you have there. It looks
in this order:

1. The environment variable `VAIL_PYTHON`.
2. The one that you chose in **Script > Python**.
3. An installed one. On Windows, Vail looks at all that the system lists, from version 3.10. One with `numpy` and `matplotlib` comes first,
   and then the newest. On macOS and Linux, it takes `python3` or `python` from the search path.

The working folder of a script is the folder of its file. A script that isn't saved runs in the folder of the study, or else in your
home folder.

### The messages

The two programs talk over the standard input and output of the Python process. Each message is JSON text with its length in front, as
four bytes. The opening comment of the host program lists them all:

```python python/vail/_host.py
"""...
From the window                                     To the window
  {"do": "run", "code", "name", "path", "study"}      {"do": "output", "text", "error": bool}
  {"do": "console", "code", "study"}                  {"do": "ask", "id", "what", ...}
  {"do": "stop"}                                      {"do": "done", "status", "revision", "line"}
  {"do": "answer", "id", ...}
"""
```

When you run a script, the window sends the code and the text of the study. The process makes its own study from that text, so a
thousand faults in a loop don't exchange a single message with the window. Text that you print is collected and sent every 40 ms,
which keeps a loop with many `print` calls fast.

**Run Script** always starts a fresh process, so nothing is left from the last run. **Run Selection** and the line at the bottom of the
**Output** panel continue in the process that is there, with its variables. Use them to look at results after a run.

### From an edit block to an undo step

The study in the script is a `LiveStudy`, a class that adds one thing to a normal study: it sends changes to the window. Every change
in the window raises a number, the *revision*. The script remembers the revision that its copy is based on. The following figure
follows one edit block.

![Three columns, script, LiveStudy, and window, with arrows in order of time from the start of an edit block to the answer of the window.](figures/16-commit.svg "One edit block. The window gets the complete study text, and answers with the next revision.")

The window's side of this exchange is as follows:

```cpp src/app/main_window.cpp
if (what == "commit") {
    if (request["base"].toInt() != doc_.revision()) {
        const QJsonObject mine = host_->study_message();
        return {{"refused", true}, {"study", mine["text"]}, {"revision", mine["revision"]}};
    }
    const Study& now = doc_.study();
    Study edited = io::JsonModelIO::from_json_string(request["study"].toString().toStdString());
    // ...
        doc_.commit(request["name"].toString(), std::move(edited), change);
    // ...
    return {{"revision", doc_.revision()}};
}
```

The first test protects your work. If you changed the study in the window while the script was running, then the revisions differ, and
the window refuses. The script gets an error that says so, and its copy is replaced by the window's study. Without the test, the script
would overwrite your change with its older copy.

The text then passes the same checks as a study file. The name of the block becomes the name of the undo step, so **Edit > Undo** takes
back everything that the block did. Changes outside a block are collected and become one step with the name of the script.

> **Important:** Changes that a script made before an error stay in the study, as one undo step, unless they were in an edit block that
> failed. Put changes that belong together in one block.

### Showing results

The object `vail.view` acts on the window: it selects equipment, zooms, splits the view, and shows results, relays, and tables. A
fault that you show isn't sent as numbers. The script sends its *conditions*, and the window solves the fault itself, so the diagram
never shows something that the window can't explain. That works only while both have the same study, so a result from before a change
is refused with the message that you have to solve it again.

While a dialog is open or a mouse button is down, the window doesn't answer. A dialog works on a copy of the study, and a change from a
script in that moment would be lost when you click **OK**. The script waits, and continues when you are done.

### Stopping a script

When you click **Stop** or press <kbd>Ctrl</kbd>+<kbd>.</kbd>, the window first asks politely and then insists. The following figure
shows the two stages.

![A time line with the stop command, a KeyboardInterrupt shortly after, and the end of the process after 1,500 ms.](figures/16-stop.svg "Stopping. Most scripts end at the first stage and keep their variables for the console.")

The request raises `KeyboardInterrupt` in the script, the same as <kbd>Ctrl</kbd>+<kbd>C</kbd> in a terminal, and it also ends a
`time.sleep`. A script that is deep inside a C++ calculation can't react. After 1,500 ms, the window ends the process and prints **The
script did not respond, so Python was ended. Its variables are gone.** The study in the window isn't affected, because it lives in the
other process.

### Errors

A script that fails prints a traceback in the **Output** panel and marks the line in the editor. The following picture shows one.

![The Output panel with the printed lines of a script, and then a traceback in red that ends with: There is no Bus 99 in this study.](images/16-error.png "A failed script. The underlined place is a link to the line in the editor.")

For an error in the data, such as a name that doesn't exist, the host leaves the package's own lines out of the traceback, so that the
last place shown is yours. All errors of this kind are of class `vail.StudyError`.

> **Limitation:** The function `input()` doesn't work in the window, because the standard input carries the messages. Put the value in
> the script.

> **Caution:** A script has all the rights that you have on the computer. The separate process protects the window from crashes, not
> your files from a harmful script. Read a script from somebody else before you run it. Opening a study never runs a script.

## Completion in the editor

While you type in the **Scripts** panel, Vail suggests names, shows the arguments of a function, and underlines mistakes. The
suggestions come from a second Python process, which runs the *Jedi* library that is part of the package. Jedi reads your code and works
out types without running it. The type annotations in the generated classes are what make it accurate.

The process also gets the open study, so it can complete names of equipment inside quotation marks, as the following picture shows.

![The script editor with the text study.fault, an open quotation mark, SUB, and a list with three buses and their voltage levels.](images/16-complete-names.png "Completion of names from the open study, with number and voltage level."){small}

The following table lists the commands of the editor that use it.

| Key | What it does |
|---|---|
| <kbd>Ctrl</kbd>+<kbd>Space</kbd> | Suggests names |
| <kbd>Ctrl</kbd>+<kbd>Shift</kbd>+<kbd>Space</kbd> | Shows the arguments of the function |
| <kbd>F12</kbd>, or <kbd>Ctrl</kbd> and a click | Goes to the definition |

Because completion never shares a process with your script, it can't slow a run down, and a problem with it can't stop one. If the
process fails three times in a row, then Vail goes on without completion until you choose a Python again or restart the program.

## Where to find it in the code

The following table lists the files behind this chapter.

| File | What it holds |
|---|---|
| `src/python/core_module.cpp` | The C++ module `_core` |
| `python/vail/equipment.py` | The generated classes |
| `python/tools/generate_equipment.py` | The generator, with the descriptions of all fields |
| `python/vail/_base.py`, `_study.py`, `_pairs.py` | Handles, collections, the study, and coordination pairs |
| `python/vail/_compare.py`, `_merge.py` | The comparison of two studies, and their changes in one |
| `python/vail/results.py`, `table.py`, `_xlsx.py`, `_plots.py` | Results, tables, workbooks, and plots |
| `python/vail/_host.py`, `_live.py`, `_window_backend.py` | Running in the window: messages, live study, and plots |
| `src/app/script_host.cpp` | Starting, stopping, and answering the Python process |
| `python/vail/_assist.py`, `src/app/script_assist.cpp` | Completion, hints, and checks |
| `python/tests/test_vail.py` | The tests of the package |

## What to remember

- The package calls the same C++ solvers as the window. It has no calculations of its own.
- An object such as `study.lines[1]` is a handle of kind and number. It reads and changes the study itself.
- An edit block keeps all of its changes or none. In the window, it is one undo step.
- Results are fixed once they are solved. Change the model, solve again, and compare.
- The window runs scripts in a separate process and exchanges messages with it. A script that hangs or crashes can't take your study
  with it.
- The revision number keeps a script from overwriting a change that you made in the meantime.

The next chapter, [Build, test, and extend Vail](17-build-test-extend.md), shows how to build the program and add to it.
