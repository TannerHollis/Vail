# Scripting reference

This appendix lists the public parts of the `vail` package: every class, property, and method. It is written by a program from the
descriptions in the code, so it has the same words as the hints in the script editor. [Python](16-python.md) explains the ideas
behind the package and has complete scripts.

## How to read the tables {#how-to-read}

Each class has a table of its properties and a table of its methods. The following rules apply to all of them:

- A type such as `float | None` means a number or nothing.
- In the column for methods, a value after `=` is what you get if you leave the argument out. You have to give the names of all
  arguments after a `*`, as in `study.fault(3, "1LG", r_ohm=5)`.
- For equipment, relays, pairs, and the study, you can change a property unless its description ends with *Read only*. Results can't
  be changed.
- Where a method takes equipment, you can pass the object. Most of them also take its number or name.
- Equipment that the diagram shows also has a property `graphic`, with the place and shape of its symbol. The tables leave it out.
- Units are in the names: `_pu`, `_mw`, `_kv`, `_amps`, `_ohm`, `_sec`, `_deg`. Per unit is on the MVA base of the study, unless the
  description says otherwise.

The following figure shows how you get from one object to the next.

![A study leads to collections, to equipment, and to its relays. The study also leads to results and tables.](figures/B-objects.svg "The main objects, and the code that leads from one to the next.")

## Functions of the package {#functions}

The following table lists the functions that you call on `vail` itself.

| Function | Returns | Description |
|---|---|---|
| <span style="white-space:nowrap">`vail.open(path)`</span> | <span style="white-space:nowrap">`Study`</span> | Open a study file. |
| <span style="white-space:nowrap">`vail.new(base_mva=100.0,`</span><br><span style="white-space:nowrap">`frequency_hz=60.0)`</span> | <span style="white-space:nowrap">`Study`</span> | An empty study. |
| <span style="white-space:nowrap">`vail.sample(name="6-bus")`</span> | <span style="white-space:nowrap">`Study`</span> | One of the sample studies. |
| <span style="white-space:nowrap">`vail.from_text(text)`</span> | <span style="white-space:nowrap">`Study`</span> | A study from the contents of a study file. |
| <span style="white-space:nowrap">`vail.to_excel(path, sheets)`</span> |  | Save tables as one Excel workbook, a sheet each: vail.to_excel("north.xlsx", {"Buses": flow.bus_table()}). |
| <span style="white-space:nowrap">`vail.angle(value)`</span> | <span style="white-space:nowrap">`float`</span> | Angle of a phasor, degrees. |
| <span style="white-space:nowrap">`vail.polar(value)`</span> | <span style="white-space:nowrap">`str`</span> | A phasor as text, such as 1.02∠-30.0°. |

Two more names belong to the package. `vail.study` is the study in the window, and exists only in scripts that run there. `vail.StudyError` is the error for everything that is wrong with the data, and a subclass of `ValueError`.

## Studies {#studies}

A study holds the network, its relays, and its cases.

The following table lists the collections of a study.

| Collection | Holds |
|---|---|
| `study.buses` | [`Bus`](#bus) |
| `study.lines` | [`Line`](#line) |
| `study.transformers` | [`Transformer`](#transformer) |
| `study.transformers3` | [`Transformer3`](#transformer3) |
| `study.generators` | [`Generator`](#generator) |
| `study.inverters` | [`Inverter`](#inverter) |
| `study.loads` | [`Load`](#load) |
| `study.shunts` | [`Shunt`](#shunt) |
| `study.grounding_banks` | [`GroundingBank`](#groundingbank) |
| `study.mutuals` | [`MutualCoupling`](#mutualcoupling) |
| `study.substations` | [`Substation`](#substation) |
| `study.relays` | [`Relay`](#relay) |
| `study.power_flow_cases` | [`PowerFlowCase`](#powerflowcase) |
| `study.fault_cases` | [`FaultCase`](#faultcase) |
| `study.case_studies` | [`CaseStudy`](#casestudy) |
| `study.contingencies` | [`Contingency`](#contingency) |
| `study.pairs` | [`Pair`](#pair), by its two relays |
| `study.pair_cases` | [`PairCase`](#paircase) |

### Study {#study}

A power system model. Make one with vail.open(), vail.new() or vail.sample().

The following table lists the properties of a `Study`.

| Property | Type | Description |
|---|---|---|
| <span style="white-space:nowrap">`path`</span> | <span style="white-space:nowrap">`str \| None`</span> | The file it was opened from or last saved to. |
| <span style="white-space:nowrap">`warnings`</span> | <span style="white-space:nowrap">`list[str]`</span> | Anything to know about the file it was opened from. |
| <span style="white-space:nowrap">`base_mva`</span> | <span style="white-space:nowrap">`float`</span> | System MVA base. Changing it converts every impedance, so the equipment stays the same. |
| <span style="white-space:nowrap">`frequency_hz`</span> | <span style="white-space:nowrap">`float`</span> | System frequency, Hz. |
| <span style="white-space:nowrap">`issued`</span> | <span style="white-space:nowrap">`Issued \| None`</span> | The results that came with the file, or None if it isn't an issued study. *Read only.* |

The following table lists the methods of a `Study`.

| Method | Returns | Description |
|---|---|---|
| <span style="white-space:nowrap">`edit(name="Edit")`</span> | <span style="white-space:nowrap">`with block`</span> | Make several changes as one. If anything in the block fails, none of them is kept. with study.edit("Uprate the tie"): line.x1_pu `*`= 0.8. |
| <span style="white-space:nowrap">`copy()`</span> | <span style="white-space:nowrap">`Study`</span> | An independent copy, for trying something without changing this study. |
| <span style="white-space:nowrap">`save(path=None, name="")`</span> |  | Save to a file, or to the file it was opened from. The window opens the same files. Each save adds a version to the history in the file, unless nothing changed. The version can get a name, such as "As sent out". |
| <span style="white-space:nowrap">`history()`</span> | <span style="white-space:nowrap">`tuple[Version,`</span><br><span style="white-space:nowrap">`...]`</span> | The versions in the file, as it was opened or last saved here. The newest comes first. |
| <span style="white-space:nowrap">`export(path)`</span> |  | Write the saved version to another file without its history, to send it out. |
| <span style="white-space:nowrap">`issue(path)`</span> | <span style="white-space:nowrap">`tuple[str, ...]`</span> | Write the saved version to another file together with the results of its studies, to send it out. Returns reasons to look at it again, such as pairs without worst cases. An issued study is never replaced, so a correction needs another name. |
| <span style="white-space:nowrap">`check_issued(model=None,`</span><br><span style="white-space:nowrap">`search=False)`</span> | <span style="white-space:nowrap">`IssuedCheck`</span> | Solve the cases of an issued study again, and compare the results with the issued ones. With another model, such as the one of today, this tells whether the study still holds there. The equipment and the relay settings are then those of that model. search=True also searches for the worst cases again, which takes longer. |
| <span style="white-space:nowrap">`clear_history()`</span> |  | Remove the earlier versions with the next save. The history then says who cleared it, and how many versions it had. |
| <span style="white-space:nowrap">`find(text)`</span> | <span style="white-space:nowrap">`list[Equipment]`</span> | Equipment of any kind whose name contains the text. `*` and ? match anything. |
| <span style="white-space:nowrap">`check(what="power flow")`</span> | <span style="white-space:nowrap">`list[Problem]`</span> | Look for missing or doubtful data. |
| <span style="white-space:nowrap">`power_flow(*,`</span><br><span style="white-space:nowrap">`load_scale=1.0,`</span><br><span style="white-space:nowrap">`generation_scale=1.0,`</span><br><span style="white-space:nowrap">`outages=(), restored=(),`</span><br><span style="white-space:nowrap">`changes=None,`</span><br><span style="white-space:nowrap">`method="newton",`</span><br><span style="white-space:nowrap">`flat_start=False,`</span><br><span style="white-space:nowrap">`max_iterations=50,`</span><br><span style="white-space:nowrap">`tolerance_pu=1e-06,`</span><br><span style="white-space:nowrap">`q_limits=True,`</span><br><span style="white-space:nowrap">`tap_changers=True)`</span> | <span style="white-space:nowrap">`PowerFlow`</span> | Solve the power flow. The study itself is not changed. load_scale and generation_scale multiply every load and every generator's real power. outages is the equipment to take out of service for this solution, restored is equipment to put in service. changes gives equipment other values for this solution, such as {study.loads[3]: {"p_mw": 55}}. flat_start begins from 1.0 per unit instead of the voltages stored in the study. Check .converged on the result before using its numbers. |
| <span style="white-space:nowrap">`fault(at, type="3LG", *,`</span><br><span style="white-space:nowrap">`r_ohm=0.0, x_ohm=0.0,`</span><br><span style="white-space:nowrap">`outages=(), restored=(),`</span><br><span style="white-space:nowrap">`changes=None,`</span><br><span style="white-space:nowrap">`from_power_flow=False,`</span><br><span style="white-space:nowrap">`load_scale=1.0,`</span><br><span style="white-space:nowrap">`generation_scale=1.0,`</span><br><span style="white-space:nowrap">`inverters=True)`</span> | <span style="white-space:nowrap">`Fault`</span> | Solve one fault, with the voltages and currents it causes everywhere. The study itself is not changed. at is a bus, or a point on a line from line.point(50) or line.open_end("from"). type is "3LG", "2LG", "1LG" or "LL", optionally with the phases, as in "1LG-B" or "LL-CA". On a line it can also be "1OPEN" or "2OPEN": one or two conductors open. These always start from the power flow, because they change the current that the line carries, and have no fault impedance. The currents of the fault are then those that still flow through the line at the opening. r_ohm and x_ohm are the fault impedance. outages, restored and changes are as in power_flow(). from_power_flow starts from solved voltages instead of 1.0 per unit everywhere. The scales only matter then. inverters set to False leaves out inverter-based sources. |
| <span style="white-space:nowrap">`sweep(at, types=("3LG",), *,`</span><br><span style="white-space:nowrap">`r_ohm=0.0, x_ohm=0.0,`</span><br><span style="white-space:nowrap">`outages=(None,),`</span><br><span style="white-space:nowrap">`from_power_flow=False,`</span><br><span style="white-space:nowrap">`load_scale=1.0,`</span><br><span style="white-space:nowrap">`generation_scale=1.0,`</span><br><span style="white-space:nowrap">`inverters=True,`</span><br><span style="white-space:nowrap">`relays=False)`</span> | <span style="white-space:nowrap">`Sweep`</span> | Solve every combination of place, type and single outage, using all processor cores. outages lists equipment to take out one at a time. Include None for everything in service: study.sweep(study.buses, ["3LG", "1LG"], outages=[None, `*`study.lines]) A line is not faulted while it is itself the outage; that combination is left out. For "1OPEN" and "2OPEN" set from_power_flow to True. relays set to True also works out what every relay does for every fault, for Sweep.relay_table(). |
| <span style="white-space:nowrap">`coverage(relays=None)`</span> | <span style="white-space:nowrap">`Coverage`</span> | How far the elements of some relays see, or of all. See relay.coverage(). |
| <span style="white-space:nowrap">`find_coverage(relays=None)`</span> | <span style="white-space:nowrap">`Coverage`</span> | Try nearby outages for how far some relays see, or all, on all processor cores. See relay.find_coverage(). |
| <span style="white-space:nowrap">`check_coordination()`</span> | <span style="white-space:nowrap">`Coordination`</span> | Check every coordination pair that is on, in its worst cases and in your own. The same as study.pairs.results(). Run study.pairs.find_worst() first. study.pairs also lets you choose what is checked. |
| <span style="white-space:nowrap">`plot_curves(elements,`</span><br><span style="white-space:nowrap">`fault=None, *, base_kv=None)`</span> | <span style="white-space:nowrap">`Any`</span> | Plot time-current curves on log-log axes, with the operating times for a fault. elements is one or more of relay.overcurrent["51P"], whole relays, and lines or transformers for their damage curves. base_kv is the voltage the amps are given at, for relays at different voltages. It starts as that of the first one. Returns the matplotlib axes, to change or save. |
| <span style="white-space:nowrap">`trip_times(elements, fault,`</span><br><span style="white-space:nowrap">`*, lines=None)`</span> | <span style="white-space:nowrap">`Table`</span> | When relays trip, by where this fault is on its line: seconds for each, or None where it does not trip. elements is one or more relays, for their first trip, or zones and overcurrent elements such as relay.zones["Z2P"]. lines is where to move the fault, instead of its own line: lines that follow each other, in that order. Percents count in the direction of the path, and from the start of the line if there is only one. Places are closer together where something starts or stops tripping. These are relay times, without the breaker. |
| <span style="white-space:nowrap">`plot_times(elements, fault,`</span><br><span style="white-space:nowrap">`*, lines=None)`</span> | <span style="white-space:nowrap">`Any`</span> | Plot trip_times(): time against distance, with one line for each relay or element. Returns the matplotlib axes. |

### Problem {#problem}

Something wrong or missing in the study. From `study.check()`.

The following table lists the properties of a `Problem`.

| Property | Type | Description |
|---|---|---|
| <span style="white-space:nowrap">`text`</span> | <span style="white-space:nowrap">`str`</span> | What is wrong, as a sentence. |
| <span style="white-space:nowrap">`blocks`</span> | <span style="white-space:nowrap">`bool`</span> | True when the study cannot be solved until it is fixed. |
| <span style="white-space:nowrap">`equipment`</span> | <span style="white-space:nowrap">`list[Equipment]`</span> | The equipment that it is about. |

## What all equipment has in common {#common}

Each item of equipment has the members of `Equipment`, and each collection, such as `study.lines`, has those of `Collection`.

### Equipment {#equipment}

One item in a study. Reading or setting a property reads or changes the study itself.

The following table lists the properties of an `Equipment`.

| Property | Type | Description |
|---|---|---|
| <span style="white-space:nowrap">`kind`</span> | <span style="white-space:nowrap">`str`</span> | What it is, as a word such as "line". |
| <span style="white-space:nowrap">`study`</span> | <span style="white-space:nowrap">`Study`</span> | The study it is in. |
| <span style="white-space:nowrap">`id`</span> | <span style="white-space:nowrap">`int`</span> | Its number in the study. |
| <span style="white-space:nowrap">`uid`</span> | <span style="white-space:nowrap">`str`</span> | What tells it apart from every other item, for as long as it exists. Unlike its number, it never changes and is never used again, so it finds the same item in another version of the study. *Read only.* |
| <span style="white-space:nowrap">`exists`</span> | <span style="white-space:nowrap">`bool`</span> | False once it has been deleted. *Read only.* |

The following table lists the methods of an `Equipment`.

| Method | Returns | Description |
|---|---|---|
| <span style="white-space:nowrap">`values()`</span> | <span style="white-space:nowrap">`dict[str, Any]`</span> | Every property and its value. |
| <span style="white-space:nowrap">`update(**values)`</span> |  | Set several properties. If one is refused, none is changed. |
| <span style="white-space:nowrap">`remove()`</span> |  | Delete it, with anything that cannot exist without it, such as the branches on a deleted bus. |

### Collection {#collection}

All equipment of one kind. Look items up by number or name: study.buses[3], study.lines["NORTH TIE"].

The following table lists the properties of a `Collection`.

| Property | Type | Description |
|---|---|---|
| <span style="white-space:nowrap">`study`</span> | <span style="white-space:nowrap">`Study`</span> | The study it is in. |

The following table lists the methods of a `Collection`.

| Method | Returns | Description |
|---|---|---|
| <span style="white-space:nowrap">`get(key)`</span> | <span style="white-space:nowrap">`item \| None`</span> | The item with this number or name, or None. |
| <span style="white-space:nowrap">`find(text)`</span> | <span style="white-space:nowrap">`list[item]`</span> | Items whose name contains the text, ignoring case. `*` and ? match anything, as in "SUB_?_138`*`". |
| <span style="white-space:nowrap">`where(**conditions)`</span> | <span style="white-space:nowrap">`list[item]`</span> | Items whose properties have these values, such as study.buses.where(base_kv=138, area=1). |
| <span style="white-space:nowrap">`values(name)`</span> | <span style="white-space:nowrap">`list[Any]`</span> | One property of every item, in order. Much faster than a loop. |
| <span style="white-space:nowrap">`table(*names)`</span> | <span style="white-space:nowrap">`Table`</span> | The items as a table, with every property or just the ones named. |

## Network {#network}

The following classes are the equipment of the network. Each section starts with the call that adds one. All other properties can follow as named arguments, such as `rate_a_mva=250`.

### Bus {#bus}

A bus. Look one up in `study.buses`, or add one with `study.buses.add(base_kv, name=...)`.

The following table lists the properties of a `Bus`.

| Property | Type | Description |
|---|---|---|
| <span style="white-space:nowrap">`name`</span> | <span style="white-space:nowrap">`str`</span> | Name shown on the diagram. |
| <span style="white-space:nowrap">`base_kv`</span> | <span style="white-space:nowrap">`float`</span> | Nominal line-to-line voltage, kV. |
| <span style="white-space:nowrap">`type`</span> | <span style="white-space:nowrap">`BusType`</span> | How the power flow treats it: load (PQ), voltage-controlled (PV), swing (Slack) or disconnected (Isolated). |
| <span style="white-space:nowrap">`area`</span> | <span style="white-space:nowrap">`int`</span> | Area number. |
| <span style="white-space:nowrap">`zone`</span> | <span style="white-space:nowrap">`int`</span> | Zone number. |
| <span style="white-space:nowrap">`substation`</span> | <span style="white-space:nowrap">`Substation \| None`</span> | Substation it belongs to, or None. |
| <span style="white-space:nowrap">`v_mag_pu`</span> | <span style="white-space:nowrap">`float`</span> | Starting voltage for the power flow, per unit. Solved voltages are in the power flow's results. |
| <span style="white-space:nowrap">`v_ang_deg`</span> | <span style="white-space:nowrap">`float`</span> | Starting voltage angle for the power flow, degrees. |
| <span style="white-space:nowrap">`v_min_pu`</span> | <span style="white-space:nowrap">`float`</span> | Lowest acceptable voltage, per unit. |
| <span style="white-space:nowrap">`v_max_pu`</span> | <span style="white-space:nowrap">`float`</span> | Highest acceptable voltage, per unit. |
| <span style="white-space:nowrap">`pos_x`</span> | <span style="white-space:nowrap">`float`</span> | Horizontal position on the diagram. See also move_to(). |
| <span style="white-space:nowrap">`pos_y`</span> | <span style="white-space:nowrap">`float`</span> | Vertical position on the diagram, increasing downwards. See also move_to(). |
| <span style="white-space:nowrap">`bar_length`</span> | <span style="white-space:nowrap">`float`</span> | Length of the bus bar on the diagram. 0 lets Vail choose. |
| <span style="white-space:nowrap">`bar_vertical`</span> | <span style="white-space:nowrap">`bool`</span> | True draws the bus bar upright. |
| <span style="white-space:nowrap">`equipment`</span> | <span style="white-space:nowrap">`list[Equipment]`</span> | Everything connected to this bus: branches, sources, loads, shunts and grounding banks. *Read only.* |
| <span style="white-space:nowrap">`lines`</span> | <span style="white-space:nowrap">`list[Line]`</span> | The lines connected to this bus. *Read only.* |
| <span style="white-space:nowrap">`neighbors`</span> | <span style="white-space:nowrap">`list[Bus]`</span> | The buses one branch away, whether or not the branch is in service. *Read only.* |

The following table lists the methods of a `Bus`.

| Method | Returns | Description |
|---|---|---|
| <span style="white-space:nowrap">`renumber(number)`</span> |  | Give the bus another number. Everything connected to it follows. |
| <span style="white-space:nowrap">`move_to(x, y)`</span> |  | Place the bus on the diagram. y increases downwards. |

### Line {#line}

A transmission line. Look one up in `study.lines`, or add one with `study.lines.add(bus_from, bus_to, name=...)`.

The following table lists the properties of a `Line`.

| Property | Type | Description |
|---|---|---|
| <span style="white-space:nowrap">`name`</span> | <span style="white-space:nowrap">`str`</span> | Name shown on the diagram. |
| <span style="white-space:nowrap">`ckt`</span> | <span style="white-space:nowrap">`str`</span> | Circuit number, which tells parallel branches apart. |
| <span style="white-space:nowrap">`bus_from`</span> | <span style="white-space:nowrap">`Bus`</span> | Bus at the start. Positions along the line are measured from here. |
| <span style="white-space:nowrap">`bus_to`</span> | <span style="white-space:nowrap">`Bus`</span> | Bus at the end. |
| <span style="white-space:nowrap">`r1_pu`</span> | <span style="white-space:nowrap">`float`</span> | Positive-sequence resistance, per unit on the system MVA base. The negative sequence follows unless it was made different. |
| <span style="white-space:nowrap">`x1_pu`</span> | <span style="white-space:nowrap">`float`</span> | Positive-sequence reactance, per unit on the system MVA base. The negative sequence follows unless it was made different. |
| <span style="white-space:nowrap">`b1_pu`</span> | <span style="white-space:nowrap">`float`</span> | Positive-sequence charging, whole line, per unit on the system MVA base. The negative sequence follows unless it was made different. |
| <span style="white-space:nowrap">`r2_pu`</span> | <span style="white-space:nowrap">`float`</span> | Negative-sequence resistance, per unit on the system MVA base. |
| <span style="white-space:nowrap">`x2_pu`</span> | <span style="white-space:nowrap">`float`</span> | Negative-sequence reactance, per unit on the system MVA base. |
| <span style="white-space:nowrap">`b2_pu`</span> | <span style="white-space:nowrap">`float`</span> | Negative-sequence charging, whole line, per unit on the system MVA base. |
| <span style="white-space:nowrap">`r0_pu`</span> | <span style="white-space:nowrap">`float`</span> | Zero-sequence resistance, per unit on the system MVA base. |
| <span style="white-space:nowrap">`x0_pu`</span> | <span style="white-space:nowrap">`float`</span> | Zero-sequence reactance, per unit on the system MVA base. |
| <span style="white-space:nowrap">`b0_pu`</span> | <span style="white-space:nowrap">`float`</span> | Zero-sequence charging, whole line, per unit on the system MVA base. |
| <span style="white-space:nowrap">`length_miles`</span> | <span style="white-space:nowrap">`float`</span> | Length, miles. |
| <span style="white-space:nowrap">`long_line_correction`</span> | <span style="white-space:nowrap">`bool`</span> | True corrects the impedances for a long line. |
| <span style="white-space:nowrap">`rate_a_mva`</span> | <span style="white-space:nowrap">`float`</span> | Normal rating, MVA. Loading is measured against this one. |
| <span style="white-space:nowrap">`rate_b_mva`</span> | <span style="white-space:nowrap">`float`</span> | Second rating, MVA. |
| <span style="white-space:nowrap">`rate_c_mva`</span> | <span style="white-space:nowrap">`float`</span> | Third rating, MVA. |
| <span style="white-space:nowrap">`max_load_mva`</span> | <span style="white-space:nowrap">`float`</span> | The most load that relays have to let through, MVA at rated voltage. 0 means it has not been entered yet. |
| <span style="white-space:nowrap">`max_load_angle_deg`</span> | <span style="white-space:nowrap">`float`</span> | Largest angle between voltage and current at that load, leading or lagging, degrees. |
| <span style="white-space:nowrap">`max_load_v_pu`</span> | <span style="white-space:nowrap">`float`</span> | Lowest voltage at that load, per unit. |
| <span style="white-space:nowrap">`conductor_metal`</span> | <span style="white-space:nowrap">`Metal`</span> | Metal that carries the current. Use aluminum for a conductor with a steel core. |
| <span style="white-space:nowrap">`conductor_kcmil`</span> | <span style="white-space:nowrap">`float`</span> | Size of one conductor, kcmil, without any steel. 0 means it has not been entered yet. |
| <span style="white-space:nowrap">`conductors_per_phase`</span> | <span style="white-space:nowrap">`int`</span> | Number of conductors in each phase. |
| <span style="white-space:nowrap">`conductor_start_c`</span> | <span style="white-space:nowrap">`float`</span> | Temperature of the conductor before a fault, degrees Celsius. |
| <span style="white-space:nowrap">`conductor_limit_c`</span> | <span style="white-space:nowrap">`float`</span> | Highest temperature allowed during a fault, degrees Celsius. |
| <span style="white-space:nowrap">`breaker_from_closed`</span> | <span style="white-space:nowrap">`tuple[bool, bool,`</span><br><span style="white-space:nowrap">`bool]`</span> | Breaker poles A, B and C at the start: True is closed. All three have to be the same. |
| <span style="white-space:nowrap">`breaker_to_closed`</span> | <span style="white-space:nowrap">`tuple[bool, bool,`</span><br><span style="white-space:nowrap">`bool]`</span> | Breaker poles A, B and C at the end: True is closed. |
| <span style="white-space:nowrap">`in_service`</span> | <span style="white-space:nowrap">`bool`</span> | False takes it out of service without deleting it. |
| <span style="white-space:nowrap">`relays`</span> | <span style="white-space:nowrap">`list[Relay]`</span> | The relays on this line or transformer. *Read only.* |

The following table lists the methods of a `Line`.

| Method | Returns | Description |
|---|---|---|
| <span style="white-space:nowrap">`point(percent)`</span> | <span style="white-space:nowrap">`LinePoint`</span> | A point along the line, in percent of its length from bus_from. |
| <span style="white-space:nowrap">`points(percents)`</span> | <span style="white-space:nowrap">`list[LinePoint]`</span> | Several points along the line, such as line.points(range(5, 100, 5)). |
| <span style="white-space:nowrap">`open_end(end)`</span> | <span style="white-space:nowrap">`LinePoint`</span> | The line side of the breaker at one end, with that breaker open. |
| <span style="white-space:nowrap">`damage_points()`</span> | <span style="white-space:nowrap">`list[tuple[float,`</span><br><span style="white-space:nowrap">`float]]`</span> | How long it withstands current, as (amps, seconds). Amps are at the voltage of the line, or of the primary bus of a transformer. Transformers follow the IEEE C57.109 curve for liquid-immersed units, conductors ICEA P-32-382. Above 5 MVA the largest current through a transformer is taken from faults at both sides, so it depends on the network. |
| <span style="white-space:nowrap">`damage_time(amps)`</span> | <span style="white-space:nowrap">`float \| None`</span> | Seconds it withstands this current, or None if the curve does not reach down to it. Amps as in damage_points(). |

### LinePoint {#linepoint}

A place to put a fault on a line. Made by Line.point() and Line.open_end(). From `line.point(50)` or `line.open_end("from")`.

The following table lists the properties of a `LinePoint`.

| Property | Type | Description |
|---|---|---|
| <span style="white-space:nowrap">`line`</span> | <span style="white-space:nowrap">`Line`</span> | The line. |
| <span style="white-space:nowrap">`percent`</span> | <span style="white-space:nowrap">`float`</span> | Distance from bus_from, percent of the line. |
| <span style="white-space:nowrap">`open_end`</span> | <span style="white-space:nowrap">`bool`</span> | True for the line side of an open breaker. |

### Transformer {#transformer}

A two-winding transformer. Look one up in `study.transformers`, or add one with `study.transformers.add(bus_primary, bus_secondary, name=...)`.

The following table lists the properties of a `Transformer`.

| Property | Type | Description |
|---|---|---|
| <span style="white-space:nowrap">`name`</span> | <span style="white-space:nowrap">`str`</span> | Name shown on the diagram. |
| <span style="white-space:nowrap">`ckt`</span> | <span style="white-space:nowrap">`str`</span> | Circuit number, which tells parallel branches apart. |
| <span style="white-space:nowrap">`bus_primary`</span> | <span style="white-space:nowrap">`Bus`</span> | Bus on the primary side. |
| <span style="white-space:nowrap">`bus_secondary`</span> | <span style="white-space:nowrap">`Bus`</span> | Bus on the secondary side. |
| <span style="white-space:nowrap">`r1_pu`</span> | <span style="white-space:nowrap">`float`</span> | Positive-sequence resistance, per unit on the system MVA base. |
| <span style="white-space:nowrap">`x1_pu`</span> | <span style="white-space:nowrap">`float`</span> | Positive-sequence reactance, per unit on the system MVA base. |
| <span style="white-space:nowrap">`r0_pu`</span> | <span style="white-space:nowrap">`float`</span> | Zero-sequence resistance, per unit on the system MVA base. |
| <span style="white-space:nowrap">`x0_pu`</span> | <span style="white-space:nowrap">`float`</span> | Zero-sequence reactance, per unit on the system MVA base. |
| <span style="white-space:nowrap">`g_mag_pu`</span> | <span style="white-space:nowrap">`float`</span> | Magnetizing conductance, per unit on the system MVA base. |
| <span style="white-space:nowrap">`b_mag_pu`</span> | <span style="white-space:nowrap">`float`</span> | Magnetizing susceptance, per unit on the system MVA base. |
| <span style="white-space:nowrap">`conn_primary`</span> | <span style="white-space:nowrap">`Connection`</span> | Primary winding connection. |
| <span style="white-space:nowrap">`conn_secondary`</span> | <span style="white-space:nowrap">`Connection`</span> | Secondary winding connection. |
| <span style="white-space:nowrap">`rg_primary_pu`</span> | <span style="white-space:nowrap">`float`</span> | Primary neutral grounding resistance, per unit on the system MVA base. For an autotransformer, that of the one neutral. |
| <span style="white-space:nowrap">`xg_primary_pu`</span> | <span style="white-space:nowrap">`float`</span> | Primary neutral grounding reactance, per unit on the system MVA base. |
| <span style="white-space:nowrap">`rg_secondary_pu`</span> | <span style="white-space:nowrap">`float`</span> | Secondary neutral grounding resistance, per unit on the system MVA base. |
| <span style="white-space:nowrap">`xg_secondary_pu`</span> | <span style="white-space:nowrap">`float`</span> | Secondary neutral grounding reactance, per unit on the system MVA base. |
| <span style="white-space:nowrap">`has_buried_tertiary_delta`</span> | <span style="white-space:nowrap">`bool`</span> | True when it has a buried delta tertiary. |
| <span style="white-space:nowrap">`r0_tertiary_pu`</span> | <span style="white-space:nowrap">`float`</span> | Zero-sequence resistance of the buried tertiary, per unit on the system MVA base. |
| <span style="white-space:nowrap">`x0_tertiary_pu`</span> | <span style="white-space:nowrap">`float`</span> | Zero-sequence reactance of the buried tertiary, per unit on the system MVA base. |
| <span style="white-space:nowrap">`tap_primary_pu`</span> | <span style="white-space:nowrap">`float`</span> | Primary tap, per unit of nominal. |
| <span style="white-space:nowrap">`tap_secondary_pu`</span> | <span style="white-space:nowrap">`float`</span> | Secondary tap, per unit of nominal. |
| <span style="white-space:nowrap">`phase_shift_deg`</span> | <span style="white-space:nowrap">`float`</span> | Angle by which the primary voltage leads the secondary, degrees, on top of the shift that the winding connections cause. |
| <span style="white-space:nowrap">`ultc_enabled`</span> | <span style="white-space:nowrap">`bool`</span> | True when it changes taps under load to hold a voltage. |
| <span style="white-space:nowrap">`controlled_bus`</span> | <span style="white-space:nowrap">`Bus \| None`</span> | Bus whose voltage the tap changer holds, or None. |
| <span style="white-space:nowrap">`v_target_pu`</span> | <span style="white-space:nowrap">`float`</span> | Voltage the tap changer aims for, per unit. |
| <span style="white-space:nowrap">`v_deadband_pu`</span> | <span style="white-space:nowrap">`float`</span> | Deadband of the tap changer, per unit. |
| <span style="white-space:nowrap">`tap_min_pu`</span> | <span style="white-space:nowrap">`float`</span> | Lowest tap, per unit. |
| <span style="white-space:nowrap">`tap_max_pu`</span> | <span style="white-space:nowrap">`float`</span> | Highest tap, per unit. |
| <span style="white-space:nowrap">`tap_step_pu`</span> | <span style="white-space:nowrap">`float`</span> | Size of one tap step, per unit. |
| <span style="white-space:nowrap">`rate_a_mva`</span> | <span style="white-space:nowrap">`float`</span> | Normal rating, MVA. Loading is measured against this one. |
| <span style="white-space:nowrap">`self_cooled_mva`</span> | <span style="white-space:nowrap">`float`</span> | Three-phase rating at the lowest cooling stage, MVA, for the damage curve. 0 means it has not been entered yet. |
| <span style="white-space:nowrap">`frequent_faults`</span> | <span style="white-space:nowrap">`bool`</span> | True when through faults are frequent, so that mechanical damage counts from 0.5 to 30 MVA. |
| <span style="white-space:nowrap">`breaker_primary_closed`</span> | <span style="white-space:nowrap">`bool`</span> | False when its breaker on the primary side is open. The other side keeps it energized. |
| <span style="white-space:nowrap">`breaker_secondary_closed`</span> | <span style="white-space:nowrap">`bool`</span> | False when its breaker on the secondary side is open. |
| <span style="white-space:nowrap">`mva_base`</span> | <span style="white-space:nowrap">`float`</span> | Nameplate MVA used for data entry. The impedances here stay on the system base. |
| <span style="white-space:nowrap">`in_service`</span> | <span style="white-space:nowrap">`bool`</span> | False takes it out of service without deleting it. |
| <span style="white-space:nowrap">`relays`</span> | <span style="white-space:nowrap">`list[Relay]`</span> | The relays on this line or transformer. *Read only.* |

The following table lists the methods of a `Transformer`.

| Method | Returns | Description |
|---|---|---|
| <span style="white-space:nowrap">`damage_points()`</span> | <span style="white-space:nowrap">`list[tuple[float,`</span><br><span style="white-space:nowrap">`float]]`</span> | How long it withstands current, as (amps, seconds). Amps are at the voltage of the line, or of the primary bus of a transformer. Transformers follow the IEEE C57.109 curve for liquid-immersed units, conductors ICEA P-32-382. Above 5 MVA the largest current through a transformer is taken from faults at both sides, so it depends on the network. |
| <span style="white-space:nowrap">`damage_time(amps)`</span> | <span style="white-space:nowrap">`float \| None`</span> | Seconds it withstands this current, or None if the curve does not reach down to it. Amps as in damage_points(). |

### Transformer3 {#transformer3}

A three-winding transformer, as three impedances meeting at a star point. Look one up in `study.transformers3`, or add one with `study.transformers3.add(bus_primary, bus_secondary, bus_tertiary, name=...)`.

The following table lists the properties of a `Transformer3`.

| Property | Type | Description |
|---|---|---|
| <span style="white-space:nowrap">`name`</span> | <span style="white-space:nowrap">`str`</span> | Name shown on the diagram. |
| <span style="white-space:nowrap">`bus_primary`</span> | <span style="white-space:nowrap">`Bus`</span> | Bus on the primary side. |
| <span style="white-space:nowrap">`bus_secondary`</span> | <span style="white-space:nowrap">`Bus`</span> | Bus on the secondary side. |
| <span style="white-space:nowrap">`bus_tertiary`</span> | <span style="white-space:nowrap">`Bus`</span> | Bus on the tertiary side. |
| <span style="white-space:nowrap">`z1_p_pu`</span> | <span style="white-space:nowrap">`complex`</span> | Positive-sequence impedance, primary to star point, per unit on the system MVA base. |
| <span style="white-space:nowrap">`z1_s_pu`</span> | <span style="white-space:nowrap">`complex`</span> | Positive-sequence impedance, secondary to star point, per unit on the system MVA base. |
| <span style="white-space:nowrap">`z1_t_pu`</span> | <span style="white-space:nowrap">`complex`</span> | Positive-sequence impedance, tertiary to star point, per unit on the system MVA base. |
| <span style="white-space:nowrap">`z0_p_pu`</span> | <span style="white-space:nowrap">`complex`</span> | Zero-sequence impedance, primary to star point, per unit on the system MVA base. |
| <span style="white-space:nowrap">`z0_s_pu`</span> | <span style="white-space:nowrap">`complex`</span> | Zero-sequence impedance, secondary to star point, per unit on the system MVA base. |
| <span style="white-space:nowrap">`z0_t_pu`</span> | <span style="white-space:nowrap">`complex`</span> | Zero-sequence impedance, tertiary to star point, per unit on the system MVA base. |
| <span style="white-space:nowrap">`conn_primary`</span> | <span style="white-space:nowrap">`Connection`</span> | Primary winding connection. |
| <span style="white-space:nowrap">`conn_secondary`</span> | <span style="white-space:nowrap">`Connection`</span> | Secondary winding connection. |
| <span style="white-space:nowrap">`conn_tertiary`</span> | <span style="white-space:nowrap">`Connection`</span> | Tertiary winding connection. |
| <span style="white-space:nowrap">`zg_primary_pu`</span> | <span style="white-space:nowrap">`complex`</span> | Primary neutral grounding impedance, per unit on the system MVA base. For an autotransformer, that of the one neutral. |
| <span style="white-space:nowrap">`zg_secondary_pu`</span> | <span style="white-space:nowrap">`complex`</span> | Secondary neutral grounding impedance, per unit on the system MVA base. |
| <span style="white-space:nowrap">`zg_tertiary_pu`</span> | <span style="white-space:nowrap">`complex`</span> | Tertiary neutral grounding impedance, per unit on the system MVA base. |
| <span style="white-space:nowrap">`tap_primary_pu`</span> | <span style="white-space:nowrap">`float`</span> | Primary tap, per unit of nominal. |
| <span style="white-space:nowrap">`tap_secondary_pu`</span> | <span style="white-space:nowrap">`float`</span> | Secondary tap, per unit of nominal. |
| <span style="white-space:nowrap">`tap_tertiary_pu`</span> | <span style="white-space:nowrap">`float`</span> | Tertiary tap, per unit of nominal. |
| <span style="white-space:nowrap">`breaker_primary_closed`</span> | <span style="white-space:nowrap">`bool`</span> | False when its breaker on the primary side is open. |
| <span style="white-space:nowrap">`breaker_secondary_closed`</span> | <span style="white-space:nowrap">`bool`</span> | False when its breaker on the secondary side is open. |
| <span style="white-space:nowrap">`breaker_tertiary_closed`</span> | <span style="white-space:nowrap">`bool`</span> | False when its breaker on the tertiary side is open. |
| <span style="white-space:nowrap">`in_service`</span> | <span style="white-space:nowrap">`bool`</span> | False takes it out of service without deleting it. |

### Generator {#generator}

A synchronous generator. Look one up in `study.generators`, or add one with `study.generators.add(bus, name=...)`.

The following table lists the properties of a `Generator`.

| Property | Type | Description |
|---|---|---|
| <span style="white-space:nowrap">`name`</span> | <span style="white-space:nowrap">`str`</span> | Name shown on the diagram. |
| <span style="white-space:nowrap">`bus`</span> | <span style="white-space:nowrap">`Bus`</span> | Bus it is connected to. |
| <span style="white-space:nowrap">`p_mw`</span> | <span style="white-space:nowrap">`float`</span> | Real power output, MW. |
| <span style="white-space:nowrap">`q_mvar`</span> | <span style="white-space:nowrap">`float`</span> | Reactive power output, Mvar. Used where the bus does not hold its voltage. |
| <span style="white-space:nowrap">`q_min_mvar`</span> | <span style="white-space:nowrap">`float`</span> | Lowest reactive power, Mvar. |
| <span style="white-space:nowrap">`q_max_mvar`</span> | <span style="white-space:nowrap">`float`</span> | Highest reactive power, Mvar. |
| <span style="white-space:nowrap">`v_set_pu`</span> | <span style="white-space:nowrap">`float`</span> | Voltage it holds at its bus, per unit. |
| <span style="white-space:nowrap">`mva_base`</span> | <span style="white-space:nowrap">`float`</span> | Nameplate MVA used for data entry. The impedances here stay on the system base. |
| <span style="white-space:nowrap">`ra_pu`</span> | <span style="white-space:nowrap">`float`</span> | Armature resistance, per unit on the system MVA base. |
| <span style="white-space:nowrap">`xd_sub_pu`</span> | <span style="white-space:nowrap">`float`</span> | Subtransient reactance, per unit on the system MVA base. Fault studies use this one. |
| <span style="white-space:nowrap">`xd_tran_pu`</span> | <span style="white-space:nowrap">`float`</span> | Transient reactance, per unit on the system MVA base. |
| <span style="white-space:nowrap">`xd_sync_pu`</span> | <span style="white-space:nowrap">`float`</span> | Synchronous reactance, per unit on the system MVA base. |
| <span style="white-space:nowrap">`r2_pu`</span> | <span style="white-space:nowrap">`float`</span> | Negative-sequence resistance, per unit on the system MVA base. |
| <span style="white-space:nowrap">`x2_pu`</span> | <span style="white-space:nowrap">`float`</span> | Negative-sequence reactance, per unit on the system MVA base. |
| <span style="white-space:nowrap">`r0_pu`</span> | <span style="white-space:nowrap">`float`</span> | Zero-sequence resistance, per unit on the system MVA base. |
| <span style="white-space:nowrap">`x0_pu`</span> | <span style="white-space:nowrap">`float`</span> | Zero-sequence reactance, per unit on the system MVA base. |
| <span style="white-space:nowrap">`rn_pu`</span> | <span style="white-space:nowrap">`float`</span> | Neutral grounding resistance, per unit on the system MVA base. |
| <span style="white-space:nowrap">`xn_pu`</span> | <span style="white-space:nowrap">`float`</span> | Neutral grounding reactance, per unit on the system MVA base. |
| <span style="white-space:nowrap">`grounded`</span> | <span style="white-space:nowrap">`bool`</span> | True when the neutral is grounded. |
| <span style="white-space:nowrap">`in_service`</span> | <span style="white-space:nowrap">`bool`</span> | False takes it out of service without deleting it. |

### Inverter {#inverter}

An inverter-based source: wind, solar or battery. Look one up in `study.inverters`, or add one with `study.inverters.add(bus, name=...)`.

The following table lists the properties of an `Inverter`.

| Property | Type | Description |
|---|---|---|
| <span style="white-space:nowrap">`name`</span> | <span style="white-space:nowrap">`str`</span> | Name shown on the diagram. |
| <span style="white-space:nowrap">`bus`</span> | <span style="white-space:nowrap">`Bus`</span> | Bus it is connected to. |
| <span style="white-space:nowrap">`p_mw`</span> | <span style="white-space:nowrap">`float`</span> | Real power output, MW. |
| <span style="white-space:nowrap">`q_mvar`</span> | <span style="white-space:nowrap">`float`</span> | Reactive power output, Mvar. Used where the bus does not hold its voltage. |
| <span style="white-space:nowrap">`v_set_pu`</span> | <span style="white-space:nowrap">`float`</span> | Voltage it holds at its bus, per unit. |
| <span style="white-space:nowrap">`q_min_mvar`</span> | <span style="white-space:nowrap">`float`</span> | Lowest reactive power, Mvar. |
| <span style="white-space:nowrap">`q_max_mvar`</span> | <span style="white-space:nowrap">`float`</span> | Highest reactive power, Mvar. |
| <span style="white-space:nowrap">`mva_rating`</span> | <span style="white-space:nowrap">`float`</span> | Rating, MVA. |
| <span style="white-space:nowrap">`i_max_pu`</span> | <span style="white-space:nowrap">`float`</span> | Largest current during a fault, per unit of its own rating. |
| <span style="white-space:nowrap">`k_v1`</span> | <span style="white-space:nowrap">`float`</span> | Positive-sequence reactive current added per unit of voltage drop. |
| <span style="white-space:nowrap">`k_v2`</span> | <span style="white-space:nowrap">`float`</span> | Negative-sequence current per unit of negative-sequence voltage. |
| <span style="white-space:nowrap">`inject_negative_sequence`</span> | <span style="white-space:nowrap">`bool`</span> | True when it supplies negative-sequence current during a fault. |
| <span style="white-space:nowrap">`reactive_priority`</span> | <span style="white-space:nowrap">`bool`</span> | True gives reactive current priority at the current limit; False gives it to real current. |
| <span style="white-space:nowrap">`low_voltage_mode`</span> | <span style="white-space:nowrap">`LowVoltageMode`</span> | What it does when a close fault leaves almost no voltage: 'hold angle' keeps the angle of before the fault, 'follow voltage' uses the angle of what is left, 'cease' stops its current below cease_below_pu. |
| <span style="white-space:nowrap">`cease_below_pu`</span> | <span style="white-space:nowrap">`float`</span> | For 'cease': the positive-sequence voltage below which it supplies nothing, per unit, judged without the current of any inverter. |
| <span style="white-space:nowrap">`in_service`</span> | <span style="white-space:nowrap">`bool`</span> | False takes it out of service without deleting it. |

### Load {#load}

A load. Look one up in `study.loads`, or add one with `study.loads.add(bus, name=...)`.

The following table lists the properties of a `Load`.

| Property | Type | Description |
|---|---|---|
| <span style="white-space:nowrap">`name`</span> | <span style="white-space:nowrap">`str`</span> | Name shown on the diagram. |
| <span style="white-space:nowrap">`bus`</span> | <span style="white-space:nowrap">`Bus`</span> | Bus it is connected to. |
| <span style="white-space:nowrap">`p_mw`</span> | <span style="white-space:nowrap">`float`</span> | Real power, MW. |
| <span style="white-space:nowrap">`q_mvar`</span> | <span style="white-space:nowrap">`float`</span> | Reactive power, Mvar. |
| <span style="white-space:nowrap">`zip_z_frac`</span> | <span style="white-space:nowrap">`float`</span> | Share that behaves as a constant impedance, 0 to 1. |
| <span style="white-space:nowrap">`zip_i_frac`</span> | <span style="white-space:nowrap">`float`</span> | Share that behaves as a constant current, 0 to 1. |
| <span style="white-space:nowrap">`zip_p_frac`</span> | <span style="white-space:nowrap">`float`</span> | Share that behaves as constant power, 0 to 1. |
| <span style="white-space:nowrap">`include_in_short_circuit`</span> | <span style="white-space:nowrap">`bool`</span> | True includes it in fault studies. |
| <span style="white-space:nowrap">`grounded_wye`</span> | <span style="white-space:nowrap">`bool`</span> | True when it is connected in grounded wye. |
| <span style="white-space:nowrap">`in_service`</span> | <span style="white-space:nowrap">`bool`</span> | False takes it out of service without deleting it. |

### Shunt {#shunt}

A shunt capacitor or reactor. Look one up in `study.shunts`, or add one with `study.shunts.add(bus, name=...)`.

The following table lists the properties of a `Shunt`.

| Property | Type | Description |
|---|---|---|
| <span style="white-space:nowrap">`name`</span> | <span style="white-space:nowrap">`str`</span> | Name shown on the diagram. |
| <span style="white-space:nowrap">`bus`</span> | <span style="white-space:nowrap">`Bus`</span> | Bus it is connected to. |
| <span style="white-space:nowrap">`g_mw`</span> | <span style="white-space:nowrap">`float`</span> | Real power at nominal voltage, MW. |
| <span style="white-space:nowrap">`b_mvar`</span> | <span style="white-space:nowrap">`float`</span> | Reactive power supplied at nominal voltage, Mvar. Positive is a capacitor, negative a reactor. |
| <span style="white-space:nowrap">`grounded_wye`</span> | <span style="white-space:nowrap">`bool`</span> | True when it is connected in grounded wye. |
| <span style="white-space:nowrap">`in_service`</span> | <span style="white-space:nowrap">`bool`</span> | False takes it out of service without deleting it. |

### GroundingBank {#groundingbank}

A grounding bank: a zigzag or other transformer that only gives ground current a way back. Look one up in `study.grounding_banks`, or add one with `study.grounding_banks.add(bus, x0_pu, name=...)`.

The following table lists the properties of a `GroundingBank`.

| Property | Type | Description |
|---|---|---|
| <span style="white-space:nowrap">`name`</span> | <span style="white-space:nowrap">`str`</span> | Name shown on the diagram. |
| <span style="white-space:nowrap">`bus`</span> | <span style="white-space:nowrap">`Bus`</span> | Bus it is connected to. |
| <span style="white-space:nowrap">`r0_pu`</span> | <span style="white-space:nowrap">`float`</span> | Zero-sequence resistance, per unit on the system MVA base. |
| <span style="white-space:nowrap">`x0_pu`</span> | <span style="white-space:nowrap">`float`</span> | Zero-sequence reactance, per unit on the system MVA base. |
| <span style="white-space:nowrap">`rn_pu`</span> | <span style="white-space:nowrap">`float`</span> | Resistance between its neutral and ground, per unit on the system MVA base. |
| <span style="white-space:nowrap">`xn_pu`</span> | <span style="white-space:nowrap">`float`</span> | Reactance between its neutral and ground, per unit on the system MVA base. |
| <span style="white-space:nowrap">`in_service`</span> | <span style="white-space:nowrap">`bool`</span> | False takes it out of service without deleting it. |

### MutualCoupling {#mutualcoupling}

Zero-sequence mutual coupling between two lines. Look one up in `study.mutuals`, or add one with `study.mutuals.add(line1, line2)`.

The following table lists the properties of a `MutualCoupling`.

| Property | Type | Description |
|---|---|---|
| <span style="white-space:nowrap">`line1`</span> | <span style="white-space:nowrap">`Line`</span> | First line. |
| <span style="white-space:nowrap">`line2`</span> | <span style="white-space:nowrap">`Line`</span> | Second line. |
| <span style="white-space:nowrap">`from_pct_1`</span> | <span style="white-space:nowrap">`float`</span> | Where the coupled section starts on the first line, percent. Stored only: faults are solved as if the whole line were coupled. |
| <span style="white-space:nowrap">`to_pct_1`</span> | <span style="white-space:nowrap">`float`</span> | Where the coupled section ends on the first line, percent. Stored only: faults are solved as if the whole line were coupled. |
| <span style="white-space:nowrap">`from_pct_2`</span> | <span style="white-space:nowrap">`float`</span> | Where the coupled section starts on the second line, percent. Stored only: faults are solved as if the whole line were coupled. |
| <span style="white-space:nowrap">`to_pct_2`</span> | <span style="white-space:nowrap">`float`</span> | Where the coupled section ends on the second line, percent. Stored only: faults are solved as if the whole line were coupled. |
| <span style="white-space:nowrap">`rm0_pu`</span> | <span style="white-space:nowrap">`float`</span> | Zero-sequence mutual resistance of the whole section, per unit on the system MVA base. |
| <span style="white-space:nowrap">`xm0_pu`</span> | <span style="white-space:nowrap">`float`</span> | Zero-sequence mutual reactance of the whole section, per unit on the system MVA base. |

### Substation {#substation}

A named group of buses at one place. Look one up in `study.substations`, or add one with `study.substations.add(name=...)`.

The following table lists the properties of a `Substation`.

| Property | Type | Description |
|---|---|---|
| <span style="white-space:nowrap">`name`</span> | <span style="white-space:nowrap">`str`</span> | Name shown on the diagram. |
| <span style="white-space:nowrap">`latitude`</span> | <span style="white-space:nowrap">`float`</span> | Latitude, degrees. |
| <span style="white-space:nowrap">`longitude`</span> | <span style="white-space:nowrap">`float`</span> | Longitude, degrees. |

## Relays {#relays}

A `Relay` is the protection at one end of a branch. Its elements are in lists by name, such as `relay.overcurrent["67N"]`.

### Relay {#relay}

The relay group at one breaker or neutral: the protection at one end of a line or transformer. Look one up in `study.relays`, or add one with `study.relays.add(branch, end, name=...)`.

The following table lists the properties of a `Relay`.

| Property | Type | Description |
|---|---|---|
| <span style="white-space:nowrap">`name`</span> | <span style="white-space:nowrap">`str`</span> | Name of the relay. |
| <span style="white-space:nowrap">`in_service`</span> | <span style="white-space:nowrap">`bool`</span> | False takes it out of service without deleting it. |
| <span style="white-space:nowrap">`breaker_interrupt_time_sec`</span> | <span style="white-space:nowrap">`float`</span> | Time its breaker takes to open, seconds. |
| <span style="white-space:nowrap">`branch`</span> | <span style="white-space:nowrap">`Line \| Transformer`</span><br><span style="white-space:nowrap">`\| Transformer3 \|`</span><br><span style="white-space:nowrap">`GroundingBank`</span> | The line, transformer or grounding bank it protects. |
| <span style="white-space:nowrap">`end`</span> | <span style="white-space:nowrap">`End`</span> | The end it is at: "from" or "to" of a line, "primary", "secondary" or "tertiary" of a transformer. It looks into the branch. Or a neutral: "primary neutral" and so on where that winding is grounded, and "neutral" for an autotransformer or grounding bank. There it measures the current that comes up from ground, as 3I0, and forward is out of the winding. |
| <span style="white-space:nowrap">`bus`</span> | <span style="white-space:nowrap">`Bus`</span> | The bus it is at. For a neutral, the bus of its winding. *Read only.* |
| <span style="white-space:nowrap">`devices`</span> | <span style="white-space:nowrap">`RelayDevices`</span> | The relays at this breaker, if they are recorded: relay.devices["A"]. The first one added is the one that the elements already there are in, so their names get its own in front: "Z1P" becomes "A.Z1P". *Read only.* |
| <span style="white-space:nowrap">`overcurrent`</span> | <span style="white-space:nowrap">`OvercurrentElements`</span> | Its overcurrent elements: relay.overcurrent["51P"]. *Read only.* |
| <span style="white-space:nowrap">`zones`</span> | <span style="white-space:nowrap">`DistanceZones`</span> | Its distance zones: relay.zones["Z1P"]. *Read only.* |
| <span style="white-space:nowrap">`differential`</span> | <span style="white-space:nowrap">`DifferentialElements`</span> | Its differential elements: relay.differential["87L"]. *Read only.* |
| <span style="white-space:nowrap">`pilot`</span> | <span style="white-space:nowrap">`PilotScheme`</span> | How it works together with the relay at the other end. *Read only.* |
| <span style="white-space:nowrap">`ruled_out`</span> | <span style="white-space:nowrap">`list[RuledOut]`</span> | Outages that do not count for how far it sees. *Read only.* |

The following table lists the methods of a `Relay`.

| Method | Returns | Description |
|---|---|---|
| <span style="white-space:nowrap">`set_ratios(*,`</span><br><span style="white-space:nowrap">`ct_primary_amps=None,`</span><br><span style="white-space:nowrap">`ct_secondary_amps=None,`</span><br><span style="white-space:nowrap">`vt_primary_kv_ll=None,`</span><br><span style="white-space:nowrap">`vt_secondary_v_ll=None)`</span> |  | Give all its elements the same CT and VT ratio. Each has its own: relay.overcurrent["51P"].ct_primary_amps. |
| <span style="white-space:nowrap">`coverage()`</span> | <span style="white-space:nowrap">`Coverage`</span> | How far each zone and overcurrent element sees, with the worst outage for each line. On the line that the relay protects, the worst is the least it covers. On every line that leaves the far end, it is the farthest it reaches. Run find_coverage() first. If the line has a maximum load, .load says how close that comes. |
| <span style="white-space:nowrap">`find_coverage()`</span> | <span style="white-space:nowrap">`Coverage`</span> | Try nearby outages for how far it sees, and keep the worst ones. Returns all of them, the worst first. What to try is set for all searches: study.pairs.buses_out, two_out and fault_types. |
| <span style="white-space:nowrap">`rule_out(outages, note="")`</span> |  | Say that an outage does not count for how far this relay sees. The next worst one takes its place. Equipment given together is one outage of all of it. If anything has changed since the last find_coverage(), run it again. |
| <span style="white-space:nowrap">`bring_back(outages)`</span> |  | Let an outage count again that was ruled out. |
| <span style="white-space:nowrap">`plot_reach(fault=None, *,`</span><br><span style="white-space:nowrap">`blinders=False,`</span><br><span style="white-space:nowrap">`trajectory=False)`</span> | <span style="white-space:nowrap">`Any`</span> | Plot its distance zones on the R-X plane in primary ohms, with what it sees of a fault. Returns the matplotlib axes. With blinders, zones that are blocked for load are drawn whole, with their blinders or load area. With trajectory, a faint line shows what it measures while the fault moves along its line, marked every 10 %. |

### Elements {#elements}

Elements of one relay, by name. The lists `relay.overcurrent`, `relay.zones`, and so on are of this kind.

The following table lists the properties of an `Elements`.

| Property | Type | Description |
|---|---|---|
| <span style="white-space:nowrap">`relay`</span> | <span style="white-space:nowrap">`Relay`</span> | The relay it belongs to. |

The following table lists the methods of an `Elements`.

| Method | Returns | Description |
|---|---|---|
| <span style="white-space:nowrap">`get(name)`</span> | <span style="white-space:nowrap">`element \| None`</span> | The element with this name, or None. |

### OvercurrentElement {#overcurrentelement}

An overcurrent element: a curve, an instantaneous setting, or both. From `relay.overcurrent`.

The following table lists the properties of an `OvercurrentElement`.

| Property | Type | Description |
|---|---|---|
| <span style="white-space:nowrap">`ct_primary_amps`</span> | <span style="white-space:nowrap">`float`</span> | Primary current of its CT ratio, amps. 0 means it has not been entered yet. |
| <span style="white-space:nowrap">`ct_secondary_amps`</span> | <span style="white-space:nowrap">`float`</span> | Secondary current of its CT ratio, amps. |
| <span style="white-space:nowrap">`vt_primary_kv_ll`</span> | <span style="white-space:nowrap">`float`</span> | Primary voltage of its VT ratio, kV between phases. |
| <span style="white-space:nowrap">`vt_secondary_v_ll`</span> | <span style="white-space:nowrap">`float`</span> | Secondary voltage of its VT ratio, volts between phases. |
| <span style="white-space:nowrap">`quantity`</span> | <span style="white-space:nowrap">`Quantity`</span> | What it measures: the highest phase current, 3I0, 3I2 or I1. |
| <span style="white-space:nowrap">`curve`</span> | <span style="white-space:nowrap">`Curve`</span> | The time-current curve. U1 to U5 and C1 to C5 are the US and IEC curves by their usual relay names. |
| <span style="white-space:nowrap">`pickup_sec_amps`</span> | <span style="white-space:nowrap">`float`</span> | Pickup, secondary amps. 0 means it has not been entered yet. |
| <span style="white-space:nowrap">`time_dial`</span> | <span style="white-space:nowrap">`float`</span> | Time dial, or the delay in seconds for definite time. |
| <span style="white-space:nowrap">`min_definite_time_sec`</span> | <span style="white-space:nowrap">`float`</span> | The curve never operates faster than this, seconds. |
| <span style="white-space:nowrap">`inst_enabled`</span> | <span style="white-space:nowrap">`bool`</span> | True when the instantaneous setting is in use. |
| <span style="white-space:nowrap">`inst_pickup_sec_amps`</span> | <span style="white-space:nowrap">`float`</span> | Instantaneous pickup, secondary amps. |
| <span style="white-space:nowrap">`inst_delay_sec`</span> | <span style="white-space:nowrap">`float`</span> | Delay of the instantaneous setting, seconds. |
| <span style="white-space:nowrap">`direction`</span> | <span style="white-space:nowrap">`Direction`</span> | Forward is into the branch. |
| <span style="white-space:nowrap">`polarization`</span> | <span style="white-space:nowrap">`Polarization`</span> | What its direction is compared with. With 'dual', ground current is compared with that in the neutral of polarizing_relay, and with V0 while the neutral has none. |
| <span style="white-space:nowrap">`mta_deg`</span> | <span style="white-space:nowrap">`float`</span> | Maximum torque angle, degrees. |
| <span style="white-space:nowrap">`polarizing_relay`</span> | <span style="white-space:nowrap">`Relay \| None`</span> | For 'dual': a relay in a neutral, whose current shows the direction, or None for V0 alone. |
| <span style="white-space:nowrap">`custom_a`</span> | <span style="white-space:nowrap">`float`</span> | A in time = dial x (A / (M^P - 1) + B) + C, for the 'equation' curve. |
| <span style="white-space:nowrap">`custom_b`</span> | <span style="white-space:nowrap">`float`</span> | B in the equation. |
| <span style="white-space:nowrap">`custom_p`</span> | <span style="white-space:nowrap">`float`</span> | P in the equation. |
| <span style="white-space:nowrap">`custom_c`</span> | <span style="white-space:nowrap">`float`</span> | C in the equation. |
| <span style="white-space:nowrap">`tabular_points`</span> | <span style="white-space:nowrap">`list[tuple[float,`</span><br><span style="white-space:nowrap">`float]]`</span> | Points of the 'table' curve: (multiple of pickup, seconds). |
| <span style="white-space:nowrap">`enabled`</span> | <span style="white-space:nowrap">`bool`</span> | False leaves it out without deleting it. |
| <span style="white-space:nowrap">`enabled_by`</span> | <span style="white-space:nowrap">`str`</span> | Name of the zone or overcurrent element of the same relay that enables it, or '' for none. It only operates while that one picks up. |
| <span style="white-space:nowrap">`trips`</span> | <span style="white-space:nowrap">`bool`</span> | False for an element that picks up without tripping: to enable others, for a pilot scheme or for the trip equation. |
| <span style="white-space:nowrap">`pilot_role`</span> | <span style="white-space:nowrap">`PilotRole`</span> | What it does in the pilot scheme. 'automatic' takes zone 1 as underreaching, zone 2 as overreaching and anything that looks in reverse as blocking. |
| <span style="white-space:nowrap">`pickup_amps`</span> | <span style="white-space:nowrap">`float`</span> | Pickup in primary amps. *Read only.* |
| <span style="white-space:nowrap">`name`</span> | <span style="white-space:nowrap">`str`</span> | Its name within the relay. Setting it also changes it where the relay and its pairs use it. Pilot schemes look for Z1, Z2, Z3 and 67 in the names of elements. |
| <span style="white-space:nowrap">`device`</span> | <span style="white-space:nowrap">`RelayDevice \| None`</span> | Which of the relays at the breaker it is in, or None if that is not recorded. *Read only.* |
| <span style="white-space:nowrap">`exists`</span> | <span style="white-space:nowrap">`bool`</span> | False once it has been deleted. *Read only.* |
| <span style="white-space:nowrap">`relay`</span> | <span style="white-space:nowrap">`Relay`</span> | The relay it belongs to. |

The following table lists the methods of an `OvercurrentElement`.

| Method | Returns | Description |
|---|---|---|
| <span style="white-space:nowrap">`time_at(amps)`</span> | <span style="white-space:nowrap">`float \| None`</span> | Operating time in seconds for a current in primary amps, or None if it does not operate. Ignores direction. |
| <span style="white-space:nowrap">`dial_for(amps, seconds)`</span> | <span style="white-space:nowrap">`float \| None`</span> | The time dial that gives this time at a current in primary amps, or None if no dial does. Does not set it. |
| <span style="white-space:nowrap">`curve_points(to_amps=100000.0)`</span> | <span style="white-space:nowrap">`list[tuple[float,`</span><br><span style="white-space:nowrap">`float]]`</span> | The whole curve as (primary amps, seconds), from a vertical line at pickup. |
| <span style="white-space:nowrap">`move_to(device)`</span> |  | Put it in another relay at the same breaker, which changes its name. What enabled it, or was enabled by it, no longer does. |
| <span style="white-space:nowrap">`remove()`</span> |  | Delete it from the relay. Elements that it enabled work without a condition from then on. |
| <span style="white-space:nowrap">`values()`</span> | <span style="white-space:nowrap">`dict[str, Any]`</span> | Every property and its value. |
| <span style="white-space:nowrap">`update(**values)`</span> |  | Set several properties. If one is refused, none is changed. |

### DistanceZone {#distancezone}

A distance zone. From `relay.zones`.

The following table lists the properties of a `DistanceZone`.

| Property | Type | Description |
|---|---|---|
| <span style="white-space:nowrap">`ct_primary_amps`</span> | <span style="white-space:nowrap">`float`</span> | Primary current of its CT ratio, amps. 0 means it has not been entered yet. |
| <span style="white-space:nowrap">`ct_secondary_amps`</span> | <span style="white-space:nowrap">`float`</span> | Secondary current of its CT ratio, amps. |
| <span style="white-space:nowrap">`vt_primary_kv_ll`</span> | <span style="white-space:nowrap">`float`</span> | Primary voltage of its VT ratio, kV between phases. |
| <span style="white-space:nowrap">`vt_secondary_v_ll`</span> | <span style="white-space:nowrap">`float`</span> | Secondary voltage of its VT ratio, volts between phases. |
| <span style="white-space:nowrap">`zone_number`</span> | <span style="white-space:nowrap">`int`</span> | Number of the zone. |
| <span style="white-space:nowrap">`loop_type`</span> | <span style="white-space:nowrap">`Loop`</span> | Whether it protects against phase or ground faults. |
| <span style="white-space:nowrap">`shape`</span> | <span style="white-space:nowrap">`Shape`</span> | Shape on the R-X plane. |
| <span style="white-space:nowrap">`direction`</span> | <span style="white-space:nowrap">`Direction`</span> | Forward is into the branch. |
| <span style="white-space:nowrap">`reach_ohms`</span> | <span style="white-space:nowrap">`float`</span> | Reach, ohms. 0 means it has not been entered yet. |
| <span style="white-space:nowrap">`min_current_pct`</span> | <span style="white-space:nowrap">`float`</span> | Least current in the faulted phases, percent of the CT rating. With less, the zone does not trip. |
| <span style="white-space:nowrap">`line_angle_deg`</span> | <span style="white-space:nowrap">`float`</span> | Angle of the reach, degrees. |
| <span style="white-space:nowrap">`reverse_offset_ohms`</span> | <span style="white-space:nowrap">`float`</span> | Reach behind the relay, ohms. Only for a circle with the direction 'both'. |
| <span style="white-space:nowrap">`delay_sec`</span> | <span style="white-space:nowrap">`float`</span> | Delay, seconds. |
| <span style="white-space:nowrap">`in_primary_ohms`</span> | <span style="white-space:nowrap">`bool`</span> | True when the ohms of this zone are primary. Setting it leaves the numbers alone; see convert_ohms(). |
| <span style="white-space:nowrap">`memory_polarization_factor`</span> | <span style="white-space:nowrap">`float`</span> | Share of pre-fault voltage in the polarizing voltage, 0 to 1. |
| <span style="white-space:nowrap">`quad_r_right_ohms`</span> | <span style="white-space:nowrap">`float`</span> | Reach to the right of a quadrilateral, ohms. |
| <span style="white-space:nowrap">`quad_r_left_ohms`</span> | <span style="white-space:nowrap">`float`</span> | Reach to the left of a quadrilateral, ohms. |
| <span style="white-space:nowrap">`quad_tilt_deg`</span> | <span style="white-space:nowrap">`float`</span> | Tilt of the top of a quadrilateral, degrees. |
| <span style="white-space:nowrap">`k0_factor`</span> | <span style="white-space:nowrap">`complex`</span> | Zero-sequence compensation, (Z0 - Z1) / 3 Z1. |
| <span style="white-space:nowrap">`k0m_factor`</span> | <span style="white-space:nowrap">`complex`</span> | Compensation for the parallel line, Z0M / 3 Z1. |
| <span style="white-space:nowrap">`parallel_line`</span> | <span style="white-space:nowrap">`Line \| None`</span> | Parallel line whose ground current is compensated, or None. |
| <span style="white-space:nowrap">`load_encroachment_enabled`</span> | <span style="white-space:nowrap">`bool`</span> | True blocks the zone for load, in the way that load_blocking says. |
| <span style="white-space:nowrap">`load_blocking`</span> | <span style="white-space:nowrap">`LoadBlocking`</span> | What blocks it: an 'area' from min_load_impedance_ohms outwards, up to max_load_angle_deg, or everything outside two 'blinders'. |
| <span style="white-space:nowrap">`blinder_right_ohms`</span> | <span style="white-space:nowrap">`float`</span> | Where the right blinder crosses the R axis, ohms. 0 leaves this side open. |
| <span style="white-space:nowrap">`blinder_left_ohms`</span> | <span style="white-space:nowrap">`float`</span> | Where the left blinder crosses the R axis, ohms to the left of the origin. 0 leaves this side open. |
| <span style="white-space:nowrap">`blinder_angle_deg`</span> | <span style="white-space:nowrap">`float`</span> | Angle of both blinders, degrees. 0 makes them parallel to the reach. |
| <span style="white-space:nowrap">`min_load_impedance_ohms`</span> | <span style="white-space:nowrap">`float`</span> | For an area: impedance above which it can be load, ohms. |
| <span style="white-space:nowrap">`max_load_angle_deg`</span> | <span style="white-space:nowrap">`float`</span> | For an area: largest angle that can be load, degrees. |
| <span style="white-space:nowrap">`enabled`</span> | <span style="white-space:nowrap">`bool`</span> | False leaves it out without deleting it. |
| <span style="white-space:nowrap">`enabled_by`</span> | <span style="white-space:nowrap">`str`</span> | Name of the zone or overcurrent element of the same relay that enables it, or '' for none. It only operates while that one picks up. |
| <span style="white-space:nowrap">`trips`</span> | <span style="white-space:nowrap">`bool`</span> | False for an element that picks up without tripping: to enable others, for a pilot scheme or for the trip equation. |
| <span style="white-space:nowrap">`pilot_role`</span> | <span style="white-space:nowrap">`PilotRole`</span> | What it does in the pilot scheme. 'automatic' takes zone 1 as underreaching, zone 2 as overreaching and anything that looks in reverse as blocking. |
| <span style="white-space:nowrap">`name`</span> | <span style="white-space:nowrap">`str`</span> | Its name within the relay. Setting it also changes it where the relay and its pairs use it. Pilot schemes look for Z1, Z2, Z3 and 67 in the names of elements. |
| <span style="white-space:nowrap">`device`</span> | <span style="white-space:nowrap">`RelayDevice \| None`</span> | Which of the relays at the breaker it is in, or None if that is not recorded. *Read only.* |
| <span style="white-space:nowrap">`exists`</span> | <span style="white-space:nowrap">`bool`</span> | False once it has been deleted. *Read only.* |
| <span style="white-space:nowrap">`relay`</span> | <span style="white-space:nowrap">`Relay`</span> | The relay it belongs to. |

The following table lists the methods of a `DistanceZone`.

| Method | Returns | Description |
|---|---|---|
| <span style="white-space:nowrap">`outline(*, whole=False)`</span> | <span style="white-space:nowrap">`list[complex]`</span> | Corners of the zone on the R-X plane, in primary ohms. Without what is blocked for load, unless you ask for the whole zone. |
| <span style="white-space:nowrap">`trajectory(fault)`</span> | <span style="white-space:nowrap">`list[tuple[float,`</span><br><span style="white-space:nowrap">`complex]]`</span> | What it measures while this fault moves along its line: (percent of the line, primary ohms), from 1 % to 99 %. Percents count from the relay, or from the near end of a line beyond. It follows the loop that the zone measures for the fault itself. Places where the relay has less current than the zone needs are left out. Empty if the zone measures nothing. |
| <span style="white-space:nowrap">`load_limits()`</span> | <span style="white-space:nowrap">`list[list[complex]]`</span> | Its blinders, or the edges of its load area, as lines on the R-X plane in primary ohms. Empty if nothing blocks load. |
| <span style="white-space:nowrap">`convert_ohms(to)`</span> |  | Give its ohms in primary or secondary values. The zone itself stays the same. |
| <span style="white-space:nowrap">`move_to(device)`</span> |  | Put it in another relay at the same breaker, which changes its name. What enabled it, or was enabled by it, no longer does. |
| <span style="white-space:nowrap">`remove()`</span> |  | Delete it from the relay. Elements that it enabled work without a condition from then on. |
| <span style="white-space:nowrap">`values()`</span> | <span style="white-space:nowrap">`dict[str, Any]`</span> | Every property and its value. |
| <span style="white-space:nowrap">`update(**values)`</span> |  | Set several properties. If one is refused, none is changed. |

### DifferentialElement {#differentialelement}

A differential element. From `relay.differential`.

The following table lists the properties of a `DifferentialElement`.

| Property | Type | Description |
|---|---|---|
| <span style="white-space:nowrap">`ct_primary_amps`</span> | <span style="white-space:nowrap">`float`</span> | Primary current of its CT ratio, amps. 0 means it has not been entered yet. |
| <span style="white-space:nowrap">`ct_secondary_amps`</span> | <span style="white-space:nowrap">`float`</span> | Secondary current of its CT ratio, amps. |
| <span style="white-space:nowrap">`vt_primary_kv_ll`</span> | <span style="white-space:nowrap">`float`</span> | Primary voltage of its VT ratio, kV between phases. |
| <span style="white-space:nowrap">`vt_secondary_v_ll`</span> | <span style="white-space:nowrap">`float`</span> | Secondary voltage of its VT ratio, volts between phases. |
| <span style="white-space:nowrap">`is_alpha_plane`</span> | <span style="white-space:nowrap">`bool`</span> | True restrains by the ratio of the two currents, False by percentage slopes. |
| <span style="white-space:nowrap">`remote_relay`</span> | <span style="white-space:nowrap">`Relay \| None`</span> | Relay at the other end, or None. |
| <span style="white-space:nowrap">`second_remote_relay`</span> | <span style="white-space:nowrap">`Relay \| None`</span> | Relay at the third side, or None. Only for a transformer with three windings. |
| <span style="white-space:nowrap">`pickup_diff_sec_amps`</span> | <span style="white-space:nowrap">`float`</span> | Pickup, secondary amps. 0 means it has not been entered yet. |
| <span style="white-space:nowrap">`alpha_restraint_ratio`</span> | <span style="white-space:nowrap">`float`</span> | Largest ratio of the two currents that restrains. |
| <span style="white-space:nowrap">`alpha_restraint_angle_deg`</span> | <span style="white-space:nowrap">`float`</span> | Width of the sector around 180 degrees that restrains in the alpha plane, degrees. |
| <span style="white-space:nowrap">`slope1_pct`</span> | <span style="white-space:nowrap">`float`</span> | First slope, percent. |
| <span style="white-space:nowrap">`slope2_pct`</span> | <span style="white-space:nowrap">`float`</span> | Second slope, percent. |
| <span style="white-space:nowrap">`slope_breakpoint_sec_amps`</span> | <span style="white-space:nowrap">`float`</span> | Restraint current where the second slope starts, secondary amps. |
| <span style="white-space:nowrap">`delay_sec`</span> | <span style="white-space:nowrap">`float`</span> | Delay, seconds. |
| <span style="white-space:nowrap">`enabled`</span> | <span style="white-space:nowrap">`bool`</span> | False leaves it out without deleting it. |
| <span style="white-space:nowrap">`name`</span> | <span style="white-space:nowrap">`str`</span> | Its name within the relay. Setting it also changes it where the relay and its pairs use it. Pilot schemes look for Z1, Z2, Z3 and 67 in the names of elements. |
| <span style="white-space:nowrap">`device`</span> | <span style="white-space:nowrap">`RelayDevice \| None`</span> | Which of the relays at the breaker it is in, or None if that is not recorded. *Read only.* |
| <span style="white-space:nowrap">`exists`</span> | <span style="white-space:nowrap">`bool`</span> | False once it has been deleted. *Read only.* |
| <span style="white-space:nowrap">`relay`</span> | <span style="white-space:nowrap">`Relay`</span> | The relay it belongs to. |

The following table lists the methods of a `DifferentialElement`.

| Method | Returns | Description |
|---|---|---|
| <span style="white-space:nowrap">`move_to(device)`</span> |  | Put it in another relay at the same breaker, which changes its name. What enabled it, or was enabled by it, no longer does. |
| <span style="white-space:nowrap">`remove()`</span> |  | Delete it from the relay. Elements that it enabled work without a condition from then on. |
| <span style="white-space:nowrap">`values()`</span> | <span style="white-space:nowrap">`dict[str, Any]`</span> | Every property and its value. |
| <span style="white-space:nowrap">`update(**values)`</span> |  | Set several properties. If one is refused, none is changed. |

### PilotScheme {#pilotscheme}

How a relay works together with the one at the other end of its line. From `relay.pilot`.

The following table lists the properties of a `PilotScheme`.

| Property | Type | Description |
|---|---|---|
| <span style="white-space:nowrap">`scheme_type`</span> | <span style="white-space:nowrap">`Scheme`</span> | The scheme, or 'none'. |
| <span style="white-space:nowrap">`remote_relay`</span> | <span style="white-space:nowrap">`Relay \| None`</span> | Relay at the other end, or None. |
| <span style="white-space:nowrap">`channel_delay_sec`</span> | <span style="white-space:nowrap">`float`</span> | Time a signal takes to arrive, seconds. |
| <span style="white-space:nowrap">`dcb_coord_delay_sec`</span> | <span style="white-space:nowrap">`float`</span> | Time a DCB scheme waits for a blocking signal, seconds. |
| <span style="white-space:nowrap">`pott_echo_enabled`</span> | <span style="white-space:nowrap">`bool`</span> | True sends a permissive signal back while the breaker at the other end is open. |
| <span style="white-space:nowrap">`breaker_failure_enabled`</span> | <span style="white-space:nowrap">`bool`</span> | True when breaker failure protection is in use. Stored only: fault results do not include it. |
| <span style="white-space:nowrap">`breaker_failure_delay_sec`</span> | <span style="white-space:nowrap">`float`</span> | Breaker failure delay, seconds. |
| <span style="white-space:nowrap">`custom_trip_equation`</span> | <span style="white-space:nowrap">`str`</span> | A trip equation of your own, such as 'Z1P OR (Z2G AND RX_PERM)'. |
| <span style="white-space:nowrap">`relay`</span> | <span style="white-space:nowrap">`Relay`</span> | The relay it belongs to. |

The following table lists the methods of a `PilotScheme`.

| Method | Returns | Description |
|---|---|---|
| <span style="white-space:nowrap">`values()`</span> | <span style="white-space:nowrap">`dict[str, Any]`</span> | Every property and its value. |
| <span style="white-space:nowrap">`update(**values)`</span> |  | Set several properties. If one is refused, none is changed. |

### RelayDevice {#relaydevice}

One of the relays at a breaker: what it is, for the records, and whether it is in service. From `relay.devices`.

The following table lists the properties of a `RelayDevice`.

| Property | Type | Description |
|---|---|---|
| <span style="white-space:nowrap">`role`</span> | <span style="white-space:nowrap">`str`</span> | What it is for, such as 'Primary' or 'Backup'. Any text. |
| <span style="white-space:nowrap">`manufacturer`</span> | <span style="white-space:nowrap">`str`</span> | Manufacturer. |
| <span style="white-space:nowrap">`model`</span> | <span style="white-space:nowrap">`str`</span> | Model. |
| <span style="white-space:nowrap">`serial_number`</span> | <span style="white-space:nowrap">`str`</span> | Serial number. |
| <span style="white-space:nowrap">`firmware`</span> | <span style="white-space:nowrap">`str`</span> | Firmware version. |
| <span style="white-space:nowrap">`settings_date`</span> | <span style="white-space:nowrap">`str`</span> | When its settings were issued. Any text. |
| <span style="white-space:nowrap">`notes`</span> | <span style="white-space:nowrap">`str`</span> | Notes. |
| <span style="white-space:nowrap">`in_service`</span> | <span style="white-space:nowrap">`bool`</span> | False takes this relay out of service, and leaves the others at the breaker in. |
| <span style="white-space:nowrap">`name`</span> | <span style="white-space:nowrap">`str`</span> | Its name at this breaker, with letters, digits and underscores. Setting it also changes the names of its elements. |
| <span style="white-space:nowrap">`elements`</span> | <span style="white-space:nowrap">`list[RelayElement]`</span> | Its overcurrent elements, zones and differential elements. *Read only.* |
| <span style="white-space:nowrap">`device`</span> | <span style="white-space:nowrap">`RelayDevice \| None`</span> | The relay itself. *Read only.* |
| <span style="white-space:nowrap">`exists`</span> | <span style="white-space:nowrap">`bool`</span> | False once it has been deleted. *Read only.* |
| <span style="white-space:nowrap">`relay`</span> | <span style="white-space:nowrap">`Relay`</span> | The relay it belongs to. |

The following table lists the methods of a `RelayDevice`.

| Method | Returns | Description |
|---|---|---|
| <span style="white-space:nowrap">`remove()`</span> |  | Delete it with its elements. |
| <span style="white-space:nowrap">`values()`</span> | <span style="white-space:nowrap">`dict[str, Any]`</span> | Every property and its value. |
| <span style="white-space:nowrap">`update(**values)`</span> |  | Set several properties. If one is refused, none is changed. |

## Cases and power flow studies {#cases}

Cases are conditions with a name, saved with the study. [Cases and studies](13-cases-and-studies.md) explains them.

### PowerFlowCase {#powerflowcase}

A power flow case: named conditions, saved with the study. Look one up in `study.power_flow_cases`, or add one with `study.power_flow_cases.add(name)`.

The following table lists the properties of a `PowerFlowCase`.

| Property | Type | Description |
|---|---|---|
| <span style="white-space:nowrap">`name`</span> | <span style="white-space:nowrap">`str`</span> | Name of the case. |
| <span style="white-space:nowrap">`load_scale`</span> | <span style="white-space:nowrap">`float`</span> | Multiplies every load. |
| <span style="white-space:nowrap">`generation_scale`</span> | <span style="white-space:nowrap">`float`</span> | Multiplies the real power of every generator and inverter. |
| <span style="white-space:nowrap">`method`</span> | <span style="white-space:nowrap">`Method`</span> | How it is solved. |
| <span style="white-space:nowrap">`flat_start`</span> | <span style="white-space:nowrap">`bool`</span> | True starts from 1.0 per unit instead of the voltages stored in the study. |
| <span style="white-space:nowrap">`max_iterations`</span> | <span style="white-space:nowrap">`int`</span> | Steps to try before giving up. |
| <span style="white-space:nowrap">`tolerance_pu`</span> | <span style="white-space:nowrap">`float`</span> | Largest power mismatch accepted, per unit. |
| <span style="white-space:nowrap">`q_limits`</span> | <span style="white-space:nowrap">`bool`</span> | True keeps generators within their reactive limits. |
| <span style="white-space:nowrap">`tap_changers`</span> | <span style="white-space:nowrap">`bool`</span> | True lets transformers with tap control change taps. |
| <span style="white-space:nowrap">`outages`</span> | <span style="white-space:nowrap">`list[Equipment]`</span> | Equipment taken out of service. |
| <span style="white-space:nowrap">`restored`</span> | <span style="white-space:nowrap">`list[Equipment]`</span> | Equipment put in service, although it is out of service in the base model. |
| <span style="white-space:nowrap">`changes`</span> | <span style="white-space:nowrap">`dict[Equipment,`</span><br><span style="white-space:nowrap">`dict[str, float]]`</span> | Values that differ from the base model, such as {study.loads[3]: {"p_mw": 55.0}}. Set all of them at once. Generators and inverters can change p_mw, q_mvar and v_set_pu, loads p_mw and q_mvar, shunts b_mvar, and transformers their taps. The scales do not apply to these values. |

The following table lists the methods of a `PowerFlowCase`.

| Method | Returns | Description |
|---|---|---|
| <span style="white-space:nowrap">`run()`</span> | <span style="white-space:nowrap">`PowerFlow`</span> | Solve it. |

### FaultCase {#faultcase}

A fault case: named conditions, saved with the study. Look one up in `study.fault_cases`, or add one with `study.fault_cases.add(name, at)`.

The following table lists the properties of a `FaultCase`.

| Property | Type | Description |
|---|---|---|
| <span style="white-space:nowrap">`name`</span> | <span style="white-space:nowrap">`str`</span> | Name of the case. |
| <span style="white-space:nowrap">`r_ohm`</span> | <span style="white-space:nowrap">`float`</span> | Fault resistance, ohms. |
| <span style="white-space:nowrap">`x_ohm`</span> | <span style="white-space:nowrap">`float`</span> | Fault reactance, ohms. |
| <span style="white-space:nowrap">`from_power_flow`</span> | <span style="white-space:nowrap">`bool`</span> | True starts from solved voltages instead of 1.0 per unit everywhere. The scales only matter then. |
| <span style="white-space:nowrap">`load_scale`</span> | <span style="white-space:nowrap">`float`</span> | Multiplies every load. |
| <span style="white-space:nowrap">`generation_scale`</span> | <span style="white-space:nowrap">`float`</span> | Multiplies the real power of every generator and inverter. |
| <span style="white-space:nowrap">`inverters`</span> | <span style="white-space:nowrap">`bool`</span> | False leaves out inverter-based sources. |
| <span style="white-space:nowrap">`at`</span> | <span style="white-space:nowrap">`Bus \| LinePoint`</span> | What is faulted: a bus, or a point on a line. |
| <span style="white-space:nowrap">`type`</span> | <span style="white-space:nowrap">`FaultType`</span> | Type of fault, with its phases. "1OPEN" and "2OPEN" need a point on a line, and turn from_power_flow on. |
| <span style="white-space:nowrap">`outages`</span> | <span style="white-space:nowrap">`list[Equipment]`</span> | Equipment taken out of service. |
| <span style="white-space:nowrap">`restored`</span> | <span style="white-space:nowrap">`list[Equipment]`</span> | Equipment put in service, although it is out of service in the base model. |
| <span style="white-space:nowrap">`changes`</span> | <span style="white-space:nowrap">`dict[Equipment,`</span><br><span style="white-space:nowrap">`dict[str, float]]`</span> | Values that differ from the base model, such as {study.loads[3]: {"p_mw": 55.0}}. Set all of them at once. Generators and inverters can change p_mw, q_mvar and v_set_pu, loads p_mw and q_mvar, shunts b_mvar, and transformers their taps. The scales do not apply to these values. |

The following table lists the methods of a `FaultCase`.

| Method | Returns | Description |
|---|---|---|
| <span style="white-space:nowrap">`run()`</span> | <span style="white-space:nowrap">`Fault`</span> | Solve it, with the voltages and currents it causes everywhere. |

### CaseStudy {#casestudy}

A coordination study of some terminals, or a power flow study with its contingencies, saved with the model. Look one up in `study.case_studies`, or add one with `study.case_studies.add(name)`.

The following table lists the properties of a `CaseStudy`.

| Property | Type | Description |
|---|---|---|
| <span style="white-space:nowrap">`name`</span> | <span style="white-space:nowrap">`str`</span> | Name of the study. |
| <span style="white-space:nowrap">`type`</span> | <span style="white-space:nowrap">`StudyType`</span> | 'coordination' shows the relay pairs of its terminals, 'power flow' solves contingencies. It cannot be changed later. |
| <span style="white-space:nowrap">`notes`</span> | <span style="white-space:nowrap">`str`</span> | Notes. |
| <span style="white-space:nowrap">`method`</span> | <span style="white-space:nowrap">`Method`</span> | How its power flows are solved. |
| <span style="white-space:nowrap">`flat_start`</span> | <span style="white-space:nowrap">`bool`</span> | True starts from 1.0 per unit instead of the voltages stored in the study. |
| <span style="white-space:nowrap">`max_iterations`</span> | <span style="white-space:nowrap">`int`</span> | Steps to try before giving up. |
| <span style="white-space:nowrap">`tolerance_pu`</span> | <span style="white-space:nowrap">`float`</span> | Largest power mismatch accepted, per unit. |
| <span style="white-space:nowrap">`q_limits`</span> | <span style="white-space:nowrap">`bool`</span> | True keeps generators within their reactive limits. |
| <span style="white-space:nowrap">`tap_changers`</span> | <span style="white-space:nowrap">`bool`</span> | True lets transformers with tap control change taps. |
| <span style="white-space:nowrap">`terminals`</span> | <span style="white-space:nowrap">`list[Terminal]`</span> | The terminals a coordination study shows the pairs of. Set it to lines, transformers, relays or (line, "from"). A line or transformer stands for all of its ends. Its neutrals only count where they have a relay. |
| <span style="white-space:nowrap">`pairs`</span> | <span style="white-space:nowrap">`list[Pair]`</span> | The pairs of a coordination study: those that are on, with a relay at one of its terminals. *Read only.* |
| <span style="white-space:nowrap">`contingencies`</span> | <span style="white-space:nowrap">`list[Contingency]`</span> | The contingencies of a power flow study, in order. *Read only.* |
| <span style="white-space:nowrap">`outages`</span> | <span style="white-space:nowrap">`list[Equipment]`</span> | Equipment taken out of service. |
| <span style="white-space:nowrap">`restored`</span> | <span style="white-space:nowrap">`list[Equipment]`</span> | Equipment put in service, although it is out of service in the base model. |
| <span style="white-space:nowrap">`changes`</span> | <span style="white-space:nowrap">`dict[Equipment,`</span><br><span style="white-space:nowrap">`dict[str, float]]`</span> | Values that differ from the base model, such as {study.loads[3]: {"p_mw": 55.0}}. Set all of them at once. Generators and inverters can change p_mw, q_mvar and v_set_pu, loads p_mw and q_mvar, shunts b_mvar, and transformers their taps. The scales do not apply to these values. |

The following table lists the methods of a `CaseStudy`.

| Method | Returns | Description |
|---|---|---|
| <span style="white-space:nowrap">`add(name, *, outages=(),`</span><br><span style="white-space:nowrap">`restored=(), changes=None,`</span><br><span style="white-space:nowrap">`load_scale=1.0,`</span><br><span style="white-space:nowrap">`generation_scale=1.0,`</span><br><span style="white-space:nowrap">`notes="")`</span> | <span style="white-space:nowrap">`Contingency`</span> | Add a contingency. With only a name it is the base model as it is. outages is taken out of service, restored is put in service, and changes gives equipment other values: peak.add("Tie out", outages=[tie], changes={study.loads[3]: {"p_mw": 55}}). |
| <span style="white-space:nowrap">`add_outages(equipment,`</span><br><span style="white-space:nowrap">`start=None)`</span> | <span style="white-space:nowrap">`list[Contingency]`</span> | Add one contingency for each piece of equipment, with that one out of service. They start from the first contingency or the one given, with its changes. Equipment that is out of service already is left out. |
| <span style="white-space:nowrap">`results()`</span> | <span style="white-space:nowrap">`StudyResults \|`</span><br><span style="white-space:nowrap">`Coordination`</span> | Solve everything in this study with the model as it is now, and compare with the accepted results. |
| <span style="white-space:nowrap">`accept()`</span> |  | Solve everything, and keep the results as the ones that later changes are compared with. |
| <span style="white-space:nowrap">`duplicate()`</span> | <span style="white-space:nowrap">`CaseStudy`</span> | Copy the study with everything in it. |

### Contingency {#contingency}

A contingency in a power flow study: what differs from the base model. Look one up in `study.contingencies`, or add one with `study.contingencies.add(case_study, name)`.

The following table lists the properties of a `Contingency`.

| Property | Type | Description |
|---|---|---|
| <span style="white-space:nowrap">`name`</span> | <span style="white-space:nowrap">`str`</span> | Name of the contingency. |
| <span style="white-space:nowrap">`case_study`</span> | <span style="white-space:nowrap">`CaseStudy`</span> | The power flow study it is in. |
| <span style="white-space:nowrap">`load_scale`</span> | <span style="white-space:nowrap">`float`</span> | Multiplies every load. |
| <span style="white-space:nowrap">`generation_scale`</span> | <span style="white-space:nowrap">`float`</span> | Multiplies the real power of every generator and inverter. |
| <span style="white-space:nowrap">`notes`</span> | <span style="white-space:nowrap">`str`</span> | Notes. |
| <span style="white-space:nowrap">`outages`</span> | <span style="white-space:nowrap">`list[Equipment]`</span> | Equipment taken out of service. |
| <span style="white-space:nowrap">`restored`</span> | <span style="white-space:nowrap">`list[Equipment]`</span> | Equipment put in service, although it is out of service in the base model. |
| <span style="white-space:nowrap">`changes`</span> | <span style="white-space:nowrap">`dict[Equipment,`</span><br><span style="white-space:nowrap">`dict[str, float]]`</span> | Values that differ from the base model, such as {study.loads[3]: {"p_mw": 55.0}}. Set all of them at once. Generators and inverters can change p_mw, q_mvar and v_set_pu, loads p_mw and q_mvar, shunts b_mvar, and transformers their taps. The scales do not apply to these values. |

The following table lists the methods of a `Contingency`.

| Method | Returns | Description |
|---|---|---|
| <span style="white-space:nowrap">`run()`</span> | <span style="white-space:nowrap">`PowerFlow`</span> | Solve the power flow under this contingency, the way its study says. |
| <span style="white-space:nowrap">`results()`</span> | <span style="white-space:nowrap">`StudyResults`</span> | Solve only this contingency of the study, and compare with the accepted results. |
| <span style="white-space:nowrap">`accept()`</span> |  | Solve it, and keep its results as the ones that later changes are compared with. |
| <span style="white-space:nowrap">`duplicate()`</span> | <span style="white-space:nowrap">`Contingency`</span> | Copy it within the study. |

### StudyResults {#studyresults}

The results of a power flow study, in order: one for each contingency. From `case_study.results()`.

The following table lists the properties of a `StudyResults`.

| Property | Type | Description |
|---|---|---|
| <span style="white-space:nowrap">`problems`</span> | <span style="white-space:nowrap">`list[Any]`</span> | Those that are not good. *Read only.* |
| <span style="white-space:nowrap">`changed`</span> | <span style="white-space:nowrap">`list[Any]`</span> | Those that differ from the accepted results. *Read only.* |

The following table lists the methods of a `StudyResults`.

| Method | Returns | Description |
|---|---|---|
| <span style="white-space:nowrap">`table()`</span> | <span style="white-space:nowrap">`Table`</span> | A row for each result. |

### StudyFlowResult {#studyflowresult}

The power flow under one contingency of a power flow study. Numbers are None when there is no solution. One row of `StudyResults`.

The following table lists the properties of a `StudyFlowResult`.

| Property | Type | Description |
|---|---|---|
| <span style="white-space:nowrap">`contingency`</span> | <span style="white-space:nowrap">`Contingency`</span> | The contingency that was solved. |
| <span style="white-space:nowrap">`problem`</span> | <span style="white-space:nowrap">`str`</span> | Why there is no solution, or empty. |
| <span style="white-space:nowrap">`changes`</span> | <span style="white-space:nowrap">`tuple[str, ...]`</span> | What is different from the accepted result, in words. |
| <span style="white-space:nowrap">`loss_mw`</span> | <span style="white-space:nowrap">`float \| None`</span> | Losses, MW. |
| <span style="white-space:nowrap">`lowest_pu`</span> | <span style="white-space:nowrap">`float \| None`</span> | Lowest voltage of any bus, per unit. |
| <span style="white-space:nowrap">`lowest_bus`</span> | <span style="white-space:nowrap">`Bus \| None`</span> | The bus with that voltage. |
| <span style="white-space:nowrap">`highest_pu`</span> | <span style="white-space:nowrap">`float \| None`</span> | Highest voltage of any bus, per unit. |
| <span style="white-space:nowrap">`highest_bus`</span> | <span style="white-space:nowrap">`Bus \| None`</span> | The bus with that voltage. |
| <span style="white-space:nowrap">`loading_pct`</span> | <span style="white-space:nowrap">`float \| None`</span> | Highest loading of any branch with a rating. |
| <span style="white-space:nowrap">`loaded`</span> | <span style="white-space:nowrap">`Equipment \| None`</span> | The branch with that loading. |
| <span style="white-space:nowrap">`low`</span> | <span style="white-space:nowrap">`int`</span> | Number of buses below their lowest acceptable voltage. |
| <span style="white-space:nowrap">`high`</span> | <span style="white-space:nowrap">`int`</span> | Number of buses above their highest acceptable voltage. |
| <span style="white-space:nowrap">`overloaded`</span> | <span style="white-space:nowrap">`int`</span> | Number of branches above their rating. |
| <span style="white-space:nowrap">`swing_over`</span> | <span style="white-space:nowrap">`bool`</span> | True when the sources at the swing bus would have to give more or less Mvar than their limits allow. |
| <span style="white-space:nowrap">`good`</span> | <span style="white-space:nowrap">`bool`</span> | True when it is solved with every voltage and loading within limits. *Read only.* |

## Coordination {#checking-relays}

These classes check relays against each other and against the lines that they protect. [Coordination](12-coordination.md) explains the method.

### Pairs {#pairs}

The coordination pairs of a study. Vail finds them from the network and the relays in service. This is `study.pairs`.

The following table lists the properties of a `Pairs`.

| Property | Type | Description |
|---|---|---|
| <span style="white-space:nowrap">`study`</span> | <span style="white-space:nowrap">`Study`</span> | The study it is in. |
| <span style="white-space:nowrap">`min_margin_sec`</span> | <span style="white-space:nowrap">`float`</span> | Smallest margin for every pair without one of its own, seconds. |
| <span style="white-space:nowrap">`buses_out`</span> | <span style="white-space:nowrap">`int`</span> | How far from a pair find_worst() takes equipment out, in buses. |
| <span style="white-space:nowrap">`two_out`</span> | <span style="white-space:nowrap">`bool`</span> | True when find_worst() also takes out two at a time. |
| <span style="white-space:nowrap">`far_end_open`</span> | <span style="white-space:nowrap">`bool`</span> | True when find_worst() also tries a fault at the far end of the line with that breaker already open. |
| <span style="white-space:nowrap">`ground_r_ohm`</span> | <span style="white-space:nowrap">`float`</span> | Fault resistance that find_worst() also tries in faults to ground, ohms. 0 tries none. |
| <span style="white-space:nowrap">`fault_types`</span> | <span style="white-space:nowrap">`tuple[PairFault,`</span><br><span style="white-space:nowrap">`...]`</span> | The types of fault that pairs are searched with and report. Cases of your own can have any type. study.pairs.fault_types = ["3LG", "1LG"]. |
| <span style="white-space:nowrap">`from_power_flow`</span> | <span style="white-space:nowrap">`bool`</span> | True when find_worst() starts its faults from a power flow solved with each outage, not from 1.0 per unit everywhere. |
| <span style="white-space:nowrap">`check_load`</span> | <span style="white-space:nowrap">`bool`</span> | True when relay.coverage() also looks at the maximum load of lines that have one: line.max_load_mva. |

The following table lists the methods of a `Pairs`.

| Method | Returns | Description |
|---|---|---|
| <span style="white-space:nowrap">`get(primary, backup,`</span><br><span style="white-space:nowrap">`kind="time")`</span> | <span style="white-space:nowrap">`Pair \| None`</span> | The pair of these two relays, or None. |
| <span style="white-space:nowrap">`of(relay)`</span> | <span style="white-space:nowrap">`list[Pair]`</span> | The pairs of one relay, whichever of the two it is. |
| <span style="white-space:nowrap">`add(primary, backup,`</span><br><span style="white-space:nowrap">`kind="time", *, matrix=None,`</span><br><span style="white-space:nowrap">`min_margin_sec=None,`</span><br><span style="white-space:nowrap">`notes="")`</span> | <span style="white-space:nowrap">`Pair`</span> | Add a pair that Vail does not find. matrix lists the elements that have to coordinate; see Pair.matrix. |
| <span style="white-space:nowrap">`results(pairs=None)`</span> | <span style="white-space:nowrap">`Coordination`</span> | Work out how pairs do now, or every pair that is on, in their worst cases and in your own. Run find_worst() first: search_again lists the pairs whose worst cases are not known. |
| <span style="white-space:nowrap">`accept(pairs=None)`</span> |  | Keep the results of the cases as the ones that later changes are compared with. |
| <span style="white-space:nowrap">`find_worst(pairs=None, *,`</span><br><span style="white-space:nowrap">`buses_out=None,`</span><br><span style="white-space:nowrap">`two_out=None,`</span><br><span style="white-space:nowrap">`far_end_open=None,`</span><br><span style="white-space:nowrap">`ground_r_ohm=None,`</span><br><span style="white-space:nowrap">`fault_types=None,`</span><br><span style="white-space:nowrap">`from_power_flow=None)`</span> | <span style="white-space:nowrap">`Coordination`</span> | Try the outages near pairs, or near every pair that is on, using all processor cores. The worst outage for each check and type of fault is kept with the pair, unless it is ruled out or you chose another worst case. Returns every outage that was tried, the worst first. What to try is kept for the next search too. from_power_flow solves the power flow with each outage and starts the faults from its voltages. Outages whose power flow has no solution are passed over, and listed in .unsolved of the result. |
| <span style="white-space:nowrap">`table()`</span> | <span style="white-space:nowrap">`Table`</span> | A row for each pair. |

### Pair {#pair}

Two relays that have to work together. Vail finds most pairs by itself; see study.pairs. From `study.pairs[primary, backup]`.

The following table lists the properties of a `Pair`.

| Property | Type | Description |
|---|---|---|
| <span style="white-space:nowrap">`study`</span> | <span style="white-space:nowrap">`Study`</span> | The study it is in. |
| <span style="white-space:nowrap">`primary`</span> | <span style="white-space:nowrap">`Relay`</span> | The relay that has to operate first. *Read only.* |
| <span style="white-space:nowrap">`backup`</span> | <span style="white-space:nowrap">`Relay`</span> | The relay that has to wait. *Read only.* |
| <span style="white-space:nowrap">`kind`</span> | <span style="white-space:nowrap">`PairKind`</span> | What is checked: "time" between the two, or whether "blocking" works. *Read only.* |
| <span style="white-space:nowrap">`found`</span> | <span style="white-space:nowrap">`bool`</span> | True when Vail finds this pair by itself. *Read only.* |
| <span style="white-space:nowrap">`on`</span> | <span style="white-space:nowrap">`bool`</span> | False leaves the pair out of studies. |
| <span style="white-space:nowrap">`min_margin_sec`</span> | <span style="white-space:nowrap">`float \| None`</span> | Smallest margin for this pair alone, seconds. None uses study.pairs.min_margin_sec. |
| <span style="white-space:nowrap">`notes`</span> | <span style="white-space:nowrap">`str`</span> | Notes. |
| <span style="white-space:nowrap">`searched`</span> | <span style="white-space:nowrap">`bool`</span> | True once find_worst() has been run. Results say when it has to be run again. *Read only.* |
| <span style="white-space:nowrap">`elements`</span> | <span style="white-space:nowrap">`tuple[list[str],`</span><br><span style="white-space:nowrap">`list[str]]`</span> | The rows and columns of the trip matrix: the elements of the primary, and those of the backup. *Read only.* |
| <span style="white-space:nowrap">`matrix`</span> | <span style="white-space:nowrap">`set[tuple[str,`</span><br><span style="white-space:nowrap">`str]]`</span> | The ticks of the trip matrix: (element of the primary, element of the backup). Each is a check of its own. "`*`" is any element of a relay, so ("`*`", "`*`") compares the first trip of each. ("", "`*`") checks that the backup sees the faults. Vail ticks these two, zones 1 and 2, 2 and 2, 2 and 3, and overcurrents, phase with phase and ground with ground. Others, such as ("Z2G", "67N"), are yours to tick. Set the whole matrix at once, or one tick with tick(). |
| <span style="white-space:nowrap">`checks`</span> | <span style="white-space:nowrap">`list[Check]`</span> | The ticks of the trip matrix in order, with names. *Read only.* |
| <span style="white-space:nowrap">`cases`</span> | <span style="white-space:nowrap">`list[PairCase]`</span> | Its stored cases: the worst ones that were found, then your own. *Read only.* |
| <span style="white-space:nowrap">`worst`</span> | <span style="white-space:nowrap">`dict[tuple[str,`</span><br><span style="white-space:nowrap">`str], dict[str,`</span><br><span style="white-space:nowrap">`PairCase]]`</span> | The worst case of each check and type of fault: pair.worst["Z1P", "Z2P"]["3LG"]. *Read only.* |
| <span style="white-space:nowrap">`unsolved`</span> | <span style="white-space:nowrap">`int`</span> | How many outages the last find_worst() passed over, because their power flow has no solution. Those ruled out do not count. *Read only.* |
| <span style="white-space:nowrap">`ruled_out`</span> | <span style="white-space:nowrap">`list[RuledOut]`</span> | Outages that do not count for this pair. *Read only.* |
| <span style="white-space:nowrap">`exists`</span> | <span style="white-space:nowrap">`bool`</span> | False once it is no longer a pair. *Read only.* |

The following table lists the methods of a `Pair`.

| Method | Returns | Description |
|---|---|---|
| <span style="white-space:nowrap">`tick(primary, backup,`</span><br><span style="white-space:nowrap">`on=True)`</span> |  | Tick one cell of the trip matrix, or clear it. |
| <span style="white-space:nowrap">`add_case(name, at,`</span><br><span style="white-space:nowrap">`type="3LG", *,`</span><br><span style="white-space:nowrap">`check=WHOLE_RELAY,`</span><br><span style="white-space:nowrap">`r_ohm=0.0, x_ohm=0.0,`</span><br><span style="white-space:nowrap">`outages=(), restored=(),`</span><br><span style="white-space:nowrap">`changes=None,`</span><br><span style="white-space:nowrap">`load_scale=1.0,`</span><br><span style="white-space:nowrap">`generation_scale=1.0,`</span><br><span style="white-space:nowrap">`from_power_flow=False,`</span><br><span style="white-space:nowrap">`inverters=True, notes="")`</span> | <span style="white-space:nowrap">`PairCase`</span> | Add a case of your own: any conditions and any fault, for one check. The other arguments are as in study.fault(). |
| <span style="white-space:nowrap">`choose_worst(check, at,`</span><br><span style="white-space:nowrap">`type="3LG", *,`</span><br><span style="white-space:nowrap">`name="Chosen", **conditions)`</span> | <span style="white-space:nowrap">`PairCase`</span> | Say yourself what the worst case of a check is for a type of fault, in place of the one that is found. The other arguments are as in add_case(). Searches leave it alone. Delete it with remove() to go back. |
| <span style="white-space:nowrap">`results()`</span> | <span style="white-space:nowrap">`Coordination`</span> | Work out how the two do now, in the worst cases and in your own. Run find_worst() first. |
| <span style="white-space:nowrap">`accept()`</span> |  | Keep the results of its cases as the ones that later changes are compared with. |
| <span style="white-space:nowrap">`find_worst(*,`</span><br><span style="white-space:nowrap">`buses_out=None,`</span><br><span style="white-space:nowrap">`two_out=None,`</span><br><span style="white-space:nowrap">`far_end_open=None,`</span><br><span style="white-space:nowrap">`ground_r_ohm=None,`</span><br><span style="white-space:nowrap">`fault_types=None,`</span><br><span style="white-space:nowrap">`from_power_flow=None)`</span> | <span style="white-space:nowrap">`Coordination`</span> | Try nearby outages for this pair and keep the worst for each check and type of fault. See study.pairs.find_worst(). |
| <span style="white-space:nowrap">`rule_out(outages, note="")`</span> |  | Say that an outage cannot happen, or does not count for this pair. The next worst one takes its place. Equipment given together is one outage of all of it. If anything has changed since the last find_worst(), run it again. |
| <span style="white-space:nowrap">`bring_back(outages)`</span> |  | Let an outage count again that was ruled out. |
| <span style="white-space:nowrap">`remove()`</span> |  | Delete everything stored about the pair, with its cases. One that Vail finds stays, as it was found. |

### PairCase {#paircase}

A case of a coordination pair: the worst one found for a type of fault, or your own. From `pair.cases`. Look one up in `study.pair_cases`, or add one with `study.pair_cases.add(pair, name, at)`.

The following table lists the properties of a `PairCase`.

| Property | Type | Description |
|---|---|---|
| <span style="white-space:nowrap">`name`</span> | <span style="white-space:nowrap">`str`</span> | Name of the case. A worst case is named after its outage. |
| <span style="white-space:nowrap">`r_ohm`</span> | <span style="white-space:nowrap">`float`</span> | Fault resistance, ohms. |
| <span style="white-space:nowrap">`x_ohm`</span> | <span style="white-space:nowrap">`float`</span> | Fault reactance, ohms. |
| <span style="white-space:nowrap">`from_power_flow`</span> | <span style="white-space:nowrap">`bool`</span> | True starts from solved voltages instead of 1.0 per unit everywhere. The scales only matter then. |
| <span style="white-space:nowrap">`load_scale`</span> | <span style="white-space:nowrap">`float`</span> | Multiplies every load. |
| <span style="white-space:nowrap">`generation_scale`</span> | <span style="white-space:nowrap">`float`</span> | Multiplies the real power of every generator and inverter. |
| <span style="white-space:nowrap">`inverters`</span> | <span style="white-space:nowrap">`bool`</span> | False leaves out inverter-based sources. |
| <span style="white-space:nowrap">`notes`</span> | <span style="white-space:nowrap">`str`</span> | Notes. |
| <span style="white-space:nowrap">`pair`</span> | <span style="white-space:nowrap">`Pair`</span> | The coordination pair it belongs to. *Read only.* |
| <span style="white-space:nowrap">`check`</span> | <span style="white-space:nowrap">`tuple[str, str]`</span> | What it checks, as in Pair.matrix: (element of the primary, element of the backup), with "`*`" for any element. |
| <span style="white-space:nowrap">`custom`</span> | <span style="white-space:nowrap">`bool`</span> | True for a case that you added, False for the worst case of a check. *Read only.* |
| <span style="white-space:nowrap">`fixed`</span> | <span style="white-space:nowrap">`bool`</span> | True for a worst case that you chose yourself with pair.choose_worst(). A search leaves it alone. *Read only.* |
| <span style="white-space:nowrap">`at`</span> | <span style="white-space:nowrap">`Bus \| LinePoint`</span> | What is faulted: a bus, or a point on a line. |
| <span style="white-space:nowrap">`type`</span> | <span style="white-space:nowrap">`FaultType`</span> | Type of fault, with its phases. "1OPEN" and "2OPEN" need a point on a line, and turn from_power_flow on. |
| <span style="white-space:nowrap">`outages`</span> | <span style="white-space:nowrap">`list[Equipment]`</span> | Equipment taken out of service. |
| <span style="white-space:nowrap">`restored`</span> | <span style="white-space:nowrap">`list[Equipment]`</span> | Equipment put in service, although it is out of service in the base model. |
| <span style="white-space:nowrap">`changes`</span> | <span style="white-space:nowrap">`dict[Equipment,`</span><br><span style="white-space:nowrap">`dict[str, float]]`</span> | Values that differ from the base model, such as {study.loads[3]: {"p_mw": 55.0}}. Set all of them at once. Generators and inverters can change p_mw, q_mvar and v_set_pu, loads p_mw and q_mvar, shunts b_mvar, and transformers their taps. The scales do not apply to these values. |

The following table lists the methods of a `PairCase`.

| Method | Returns | Description |
|---|---|---|
| <span style="white-space:nowrap">`remove()`</span> |  | Delete it. A worst case that you chose makes place for the one that was found, which stays until it is ruled out. |
| <span style="white-space:nowrap">`run()`</span> | <span style="white-space:nowrap">`Fault`</span> | Solve it, with the voltages and currents it causes everywhere. |

### Check {#check}

One tick of a trip matrix. From `pair.checks`.

The following table lists the properties of a `Check`.

| Property | Type | Description |
|---|---|---|
| <span style="white-space:nowrap">`primary`</span> | <span style="white-space:nowrap">`str`</span> | Element of the primary, or "`*`" for any. |
| <span style="white-space:nowrap">`backup`</span> | <span style="white-space:nowrap">`str`</span> | Element of the backup, or "`*`" for any. |
| <span style="white-space:nowrap">`name`</span> | <span style="white-space:nowrap">`str`</span> | Such as "Zone 1 / Zone 2, ground". |

### RuledOut {#ruledout}

An outage that does not count for a pair, or for how far a relay sees. From `pair.ruled_out`.

The following table lists the properties of a `RuledOut`.

| Property | Type | Description |
|---|---|---|
| <span style="white-space:nowrap">`outages`</span> | <span style="white-space:nowrap">`tuple[Equipment,`</span><br><span style="white-space:nowrap">`...]`</span> | The equipment that is out together. |
| <span style="white-space:nowrap">`note`</span> | <span style="white-space:nowrap">`str`</span> | Why it does not count. |

### Terminal {#terminal}

One end of a line or transformer, or a neutral, with every relay at it. One of the places in a coordination study.

The following table lists the properties of a `Terminal`.

| Property | Type | Description |
|---|---|---|
| <span style="white-space:nowrap">`branch`</span> | <span style="white-space:nowrap">`Equipment`</span> | The line, transformer, or grounding bank. |
| <span style="white-space:nowrap">`end`</span> | <span style="white-space:nowrap">`End`</span> | The end or neutral of it. |
| <span style="white-space:nowrap">`bus`</span> | <span style="white-space:nowrap">`Bus`</span> | The bus it is at. For a neutral, the bus of its winding. *Read only.* |

### Coordination {#coordination}

How coordination pairs do: a result for each pair and fault. From `pair.results()` or `study.check_coordination()`.

The following table lists the properties of a `Coordination`.

| Property | Type | Description |
|---|---|---|
| <span style="white-space:nowrap">`results`</span> | <span style="white-space:nowrap">`list[PairResult]`</span> | One result for each pair, check, and fault. |
| <span style="white-space:nowrap">`search_again`</span> | <span style="white-space:nowrap">`list[Pair]`</span> | Pairs to run find_worst() for: never searched, or something changed since. |
| <span style="white-space:nowrap">`unchecked`</span> | <span style="white-space:nowrap">`dict[Pair, str]`</span> | Pairs that could not be checked, and why. They have no results. |
| <span style="white-space:nowrap">`unsolved`</span> | <span style="white-space:nowrap">`dict[Pair,`</span><br><span style="white-space:nowrap">`list[tuple[Equipment,`</span><br><span style="white-space:nowrap">`...]]] \| None`</span> | From find_worst() with from_power_flow: outages that were passed over, because their power flow has no solution. |
| <span style="white-space:nowrap">`problems`</span> | <span style="white-space:nowrap">`list[PairResult]`</span> | Those that need attention: too little margin, or a primary that does not operate. *Read only.* |
| <span style="white-space:nowrap">`changed`</span> | <span style="white-space:nowrap">`list[PairResult]`</span> | Those that differ from the accepted results. *Read only.* |

The following table lists the methods of a `Coordination`.

| Method | Returns | Description |
|---|---|---|
| <span style="white-space:nowrap">`table()`</span> | <span style="white-space:nowrap">`Table`</span> | One row per pair, check and fault. |

### PairResult {#pairresult}

How one check of a coordination pair comes out in one fault. One item of `Coordination`.

The following table lists the properties of a `PairResult`.

| Property | Type | Description |
|---|---|---|
| <span style="white-space:nowrap">`pair`</span> | <span style="white-space:nowrap">`Pair`</span> | The pair. |
| <span style="white-space:nowrap">`check`</span> | <span style="white-space:nowrap">`tuple[str, str]`</span> | The check, as in Pair.matrix. |
| <span style="white-space:nowrap">`case`</span> | <span style="white-space:nowrap">`PairCase \| None`</span> | The case it is of, or None for an outage that find_worst() tried. |
| <span style="white-space:nowrap">`at`</span> | <span style="white-space:nowrap">`Bus \| LinePoint`</span> | Where the fault is. Without a case, it is the worst place along the primary's line. |
| <span style="white-space:nowrap">`type`</span> | <span style="white-space:nowrap">`str`</span> | Type of fault, with its phases. |
| <span style="white-space:nowrap">`outages`</span> | <span style="white-space:nowrap">`tuple[Equipment,`</span><br><span style="white-space:nowrap">`...]`</span> | Equipment out of service. |
| <span style="white-space:nowrap">`result`</span> | <span style="white-space:nowrap">`str`</span> | How they work together. "not involved" means that this fault says nothing about the check. "backup overreaches" is for zones: the backup's sees past the primary's, and no other zone of the primary is fast enough. "backup does not see it" is for the check that it does. One of "primary does not operate", "neither operates", "too short", "good", "backup does not operate", "not involved", "backup overreaches", "backup does not see it", "no solution". |
| <span style="white-space:nowrap">`problem`</span> | <span style="white-space:nowrap">`str`</span> | Why there is no solution, or empty. |
| <span style="white-space:nowrap">`primary_element`</span> | <span style="white-space:nowrap">`str`</span> | The element of the primary that operates first, or nothing. |
| <span style="white-space:nowrap">`primary_sec`</span> | <span style="white-space:nowrap">`float \| None`</span> | Operating time of the primary, seconds, or None. |
| <span style="white-space:nowrap">`backup_element`</span> | <span style="white-space:nowrap">`str`</span> | The element of the backup that leaves the least time, or nothing. |
| <span style="white-space:nowrap">`backup_sec`</span> | <span style="white-space:nowrap">`float \| None`</span> | Operating time of the backup, seconds, or None. |
| <span style="white-space:nowrap">`primary_reach`</span> | <span style="white-space:nowrap">`float \| None`</span> | How far along the line the primary's zone trips, percent from the primary. None for other elements, and for cases. |
| <span style="white-space:nowrap">`backup_reach`</span> | <span style="white-space:nowrap">`float \| None`</span> | The same for the backup's zone, or where the backup stops seeing faults. |
| <span style="white-space:nowrap">`share`</span> | <span style="white-space:nowrap">`float \| None`</span> | The backup's current as part of the primary's. The less, the more infeed between them. None if their voltages differ. |
| <span style="white-space:nowrap">`r_ohm`</span> | <span style="white-space:nowrap">`float`</span> | Fault resistance, ohms. |
| <span style="white-space:nowrap">`changes`</span> | <span style="white-space:nowrap">`tuple[str, ...]`</span> | What is different from the accepted result, in words. |
| <span style="white-space:nowrap">`from_power_flow`</span> | <span style="white-space:nowrap">`bool`</span> | True if the fault starts from solved voltages instead of 1.0 per unit everywhere. |
| <span style="white-space:nowrap">`margin_sec`</span> | <span style="white-space:nowrap">`float \| None`</span> | How much later the backup operates, seconds. None if one of them does not, or if the pair is a blocking one. *Read only.* |
| <span style="white-space:nowrap">`sensitivity`</span> | <span style="white-space:nowrap">`float \| None`</span> | For a blocking pair: how far the primary is above its pickup, compared with the backup. Less than 1 is a problem. For the check that the backup sees the fault: how far it is above its own pickup. *Read only.* |
| <span style="white-space:nowrap">`good`</span> | <span style="white-space:nowrap">`bool`</span> | False when this needs attention: too little margin, a primary that does not operate, or no solution. *Read only.* |

The following table lists the methods of a `PairResult`.

| Method | Returns | Description |
|---|---|---|
| <span style="white-space:nowrap">`fault()`</span> | <span style="white-space:nowrap">`Fault`</span> | Solve this fault, to look at it or show it on the diagram. |

### Coverage {#coverage}

How far relays see: a result for each element and line. From `study.coverage()` or `relay.coverage()`.

The following table lists the properties of a `Coverage`.

| Property | Type | Description |
|---|---|---|
| <span style="white-space:nowrap">`results`</span> | <span style="white-space:nowrap">`list[CoverageResult]`</span> | One result for each element and line. |
| <span style="white-space:nowrap">`load`</span> | <span style="white-space:nowrap">`list[LoadResult]`</span> | How close the maximum load comes, for lines that have one. |
| <span style="white-space:nowrap">`search_again`</span> | <span style="white-space:nowrap">`list[Relay]`</span> | Relays to run find_coverage() for: never searched, or something changed since. |
| <span style="white-space:nowrap">`unchecked`</span> | <span style="white-space:nowrap">`dict[Relay, str]`</span> | Relays that could not be checked, and why. They have no results. |
| <span style="white-space:nowrap">`unsolved`</span> | <span style="white-space:nowrap">`dict[Relay,`</span><br><span style="white-space:nowrap">`list[tuple[Equipment,`</span><br><span style="white-space:nowrap">`...]]] \| None`</span> | From find_coverage() with study.pairs.from_power_flow: outages that were passed over, because their power flow has no solution. |
| <span style="white-space:nowrap">`problems`</span> | <span style="white-space:nowrap">`list[CoverageResult`</span><br><span style="white-space:nowrap">`\| LoadResult]`</span> | Those that need attention. *Read only.* |

The following table lists the methods of a `Coverage`.

| Method | Returns | Description |
|---|---|---|
| <span style="white-space:nowrap">`table()`</span> | <span style="white-space:nowrap">`Table`</span> | One row per relay, element and line. |
| <span style="white-space:nowrap">`load_table()`</span> | <span style="white-space:nowrap">`Table`</span> | One row per relay and element that measures phases and trips. |

### CoverageResult {#coverageresult}

How far one element of a relay sees along one line. One item of `coverage.results`.

The following table lists the properties of a `CoverageResult`.

| Property | Type | Description |
|---|---|---|
| <span style="white-space:nowrap">`relay`</span> | <span style="white-space:nowrap">`Relay`</span> | The relay it belongs to. |
| <span style="white-space:nowrap">`element`</span> | <span style="white-space:nowrap">`str`</span> | Name of the zone or overcurrent element. |
| <span style="white-space:nowrap">`instantaneous`</span> | <span style="white-space:nowrap">`bool`</span> | True for the instantaneous part of an overcurrent element. |
| <span style="white-space:nowrap">`line`</span> | <span style="white-space:nowrap">`Line`</span> | The line it looks along. |
| <span style="white-space:nowrap">`own`</span> | <span style="white-space:nowrap">`bool`</span> | True for the line that the relay protects, False for one that leaves its far end. |
| <span style="white-space:nowrap">`percent`</span> | <span style="white-space:nowrap">`float`</span> | How far it sees along the line, percent from the end towards the relay. |
| <span style="white-space:nowrap">`result`</span> | <span style="white-space:nowrap">`str`</span> | What that means. "reaches past its line" is for zone 1 and others without a delay. One of "good", "does not cover its line", "sees nothing", "reaches past its line", "sees all of the next line". |
| <span style="white-space:nowrap">`good`</span> | <span style="white-space:nowrap">`bool`</span> | False when this needs attention. An overcurrent element need not cover its line, so that is good too. |
| <span style="white-space:nowrap">`type`</span> | <span style="white-space:nowrap">`str`</span> | The type of fault that gives this reach, with its phases. |
| <span style="white-space:nowrap">`at`</span> | <span style="white-space:nowrap">`LinePoint`</span> | Where the reach ends. |
| <span style="white-space:nowrap">`outages`</span> | <span style="white-space:nowrap">`tuple[Equipment,`</span><br><span style="white-space:nowrap">`...]`</span> | Equipment out of service. |
| <span style="white-space:nowrap">`from_power_flow`</span> | <span style="white-space:nowrap">`bool`</span> | True if the faults start from solved voltages instead of 1.0 per unit everywhere. |

The following table lists the methods of a `CoverageResult`.

| Method | Returns | Description |
|---|---|---|
| <span style="white-space:nowrap">`fault()`</span> | <span style="white-space:nowrap">`Fault`</span> | Solve the fault where the reach ends, to look at it or show it on the diagram. |

### LoadResult {#loadresult}

How close the maximum load of a line comes to an element. One item of `coverage.load`.

The following table lists the properties of a `LoadResult`.

| Property | Type | Description |
|---|---|---|
| <span style="white-space:nowrap">`relay`</span> | <span style="white-space:nowrap">`Relay`</span> | The relay it belongs to. |
| <span style="white-space:nowrap">`element`</span> | <span style="white-space:nowrap">`str`</span> | Name of the zone or overcurrent element. |
| <span style="white-space:nowrap">`percent`</span> | <span style="white-space:nowrap">`float \| None`</span> | The load that it picks up at, percent of the maximum load. None if load never gets near it. |
| <span style="white-space:nowrap">`max_load_amps`</span> | <span style="white-space:nowrap">`float`</span> | The maximum load, primary amperes. |
| <span style="white-space:nowrap">`good`</span> | <span style="white-space:nowrap">`bool`</span> | False when it picks up at the maximum load or less. |

## Results {#results}

Results keep their numbers when the study changes. Look a result up by its equipment, as in `fault.buses[bus]`.

### Phasors {#phasors}

A three-phase quantity, kept as its zero, positive and negative sequence parts. Any three-phase voltage or current.

The following table lists the properties of a `Phasors`.

| Property | Type | Description |
|---|---|---|
| <span style="white-space:nowrap">`zero`</span> | <span style="white-space:nowrap">`complex`</span> | The zero-sequence part. |
| <span style="white-space:nowrap">`positive`</span> | <span style="white-space:nowrap">`complex`</span> | The positive-sequence part. |
| <span style="white-space:nowrap">`negative`</span> | <span style="white-space:nowrap">`complex`</span> | The negative-sequence part. |
| <span style="white-space:nowrap">`a`</span> | <span style="white-space:nowrap">`complex`</span> | Phase A. |
| <span style="white-space:nowrap">`b`</span> | <span style="white-space:nowrap">`complex`</span> | Phase B. |
| <span style="white-space:nowrap">`c`</span> | <span style="white-space:nowrap">`complex`</span> | Phase C. |
| <span style="white-space:nowrap">`residual`</span> | <span style="white-space:nowrap">`complex`</span> | The sum of the three phases. For a current, this is the ground current. |
| <span style="white-space:nowrap">`highest`</span> | <span style="white-space:nowrap">`float`</span> | Size of the largest phase. |
| <span style="white-space:nowrap">`lowest`</span> | <span style="white-space:nowrap">`float`</span> | Size of the smallest phase. |

### PowerFlow {#powerflow}

A power flow solution. From `study.power_flow()`.

The following table lists the properties of a `PowerFlow`.

| Property | Type | Description |
|---|---|---|
| <span style="white-space:nowrap">`converged`</span> | <span style="white-space:nowrap">`bool`</span> | False means no solution was found. The other numbers are then only the last attempt. |
| <span style="white-space:nowrap">`iterations`</span> | <span style="white-space:nowrap">`int`</span> | Iterations it took. |
| <span style="white-space:nowrap">`tap_changes`</span> | <span style="white-space:nowrap">`int`</span> | Adjustments made by automatic tap changers. |
| <span style="white-space:nowrap">`mismatch_mw`</span> | <span style="white-space:nowrap">`float`</span> | Largest real power error left at any bus, MW. |
| <span style="white-space:nowrap">`mismatch_mvar`</span> | <span style="white-space:nowrap">`float`</span> | Largest reactive power error left at any bus, Mvar. |
| <span style="white-space:nowrap">`generation_mw`</span> | <span style="white-space:nowrap">`float`</span> | Total generation, MW. |
| <span style="white-space:nowrap">`generation_mvar`</span> | <span style="white-space:nowrap">`float`</span> | Total reactive generation, Mvar. |
| <span style="white-space:nowrap">`load_mw`</span> | <span style="white-space:nowrap">`float`</span> | Total load, MW. |
| <span style="white-space:nowrap">`load_mvar`</span> | <span style="white-space:nowrap">`float`</span> | Total reactive load, Mvar. |
| <span style="white-space:nowrap">`losses_mw`</span> | <span style="white-space:nowrap">`float`</span> | Total real power losses, MW. |
| <span style="white-space:nowrap">`buses`</span> | <span style="white-space:nowrap">`Results[BusFlow]`</span> | Voltage, generation and load at each bus. |
| <span style="white-space:nowrap">`branches`</span> | <span style="white-space:nowrap">`Results[BranchFlow]`</span> | Flow in each line and transformer. |
| <span style="white-space:nowrap">`warnings`</span> | <span style="white-space:nowrap">`tuple[str, ...]`</span> | What to look at before relying on the numbers, such as a swing bus beyond its Mvar limits. |

The following table lists the methods of a `PowerFlow`.

| Method | Returns | Description |
|---|---|---|
| <span style="white-space:nowrap">`bus_table()`</span> | <span style="white-space:nowrap">`Table`</span> | One row per bus. |
| <span style="white-space:nowrap">`branch_table()`</span> | <span style="white-space:nowrap">`Table`</span> | One row per line and transformer. |
| <span style="white-space:nowrap">`plot(what="voltages")`</span> | <span style="white-space:nowrap">`Any`</span> | Plot the bus voltages against their limits, or the most loaded lines and transformers. Returns the matplotlib axes, to change or save: flow.plot().figure.savefig("voltages.png"). |

### BusFlow {#busflow}

A bus in a solved power flow. From `flow.buses`.

The following table lists the properties of a `BusFlow`.

| Property | Type | Description |
|---|---|---|
| <span style="white-space:nowrap">`kind`</span> | <span style="white-space:nowrap">`str`</span> | What it is, as a word such as "line". |
| <span style="white-space:nowrap">`id`</span> | <span style="white-space:nowrap">`int`</span> | Its number in the study. |
| <span style="white-space:nowrap">`name`</span> | <span style="white-space:nowrap">`str`</span> | Its name. |
| <span style="white-space:nowrap">`v_pu`</span> | <span style="white-space:nowrap">`float`</span> | Voltage, per unit. |
| <span style="white-space:nowrap">`angle_deg`</span> | <span style="white-space:nowrap">`float`</span> | Voltage angle, degrees. |
| <span style="white-space:nowrap">`kv`</span> | <span style="white-space:nowrap">`float`</span> | Line-to-line voltage, kV. |
| <span style="white-space:nowrap">`generation_mw`</span> | <span style="white-space:nowrap">`float`</span> | Real power generated at the bus, MW. |
| <span style="white-space:nowrap">`generation_mvar`</span> | <span style="white-space:nowrap">`float`</span> | Reactive power generated at the bus, Mvar. |
| <span style="white-space:nowrap">`load_mw`</span> | <span style="white-space:nowrap">`float`</span> | Real power used at the bus, MW. |
| <span style="white-space:nowrap">`load_mvar`</span> | <span style="white-space:nowrap">`float`</span> | Reactive power used at the bus, Mvar. |
| <span style="white-space:nowrap">`v_min_pu`</span> | <span style="white-space:nowrap">`float`</span> | Lowest acceptable voltage, per unit. |
| <span style="white-space:nowrap">`v_max_pu`</span> | <span style="white-space:nowrap">`float`</span> | Highest acceptable voltage, per unit. |
| <span style="white-space:nowrap">`voltage`</span> | <span style="white-space:nowrap">`complex`</span> | Voltage phasor, per unit. |

### BranchFlow {#branchflow}

A line or transformer in a solved power flow. Power is counted into the branch, as MW + j Mvar. From `flow.branches`.

The following table lists the properties of a `BranchFlow`.

| Property | Type | Description |
|---|---|---|
| <span style="white-space:nowrap">`kind`</span> | <span style="white-space:nowrap">`str`</span> | What it is, as a word such as "line". |
| <span style="white-space:nowrap">`id`</span> | <span style="white-space:nowrap">`int`</span> | Its number in the study. |
| <span style="white-space:nowrap">`name`</span> | <span style="white-space:nowrap">`str`</span> | Its name. |
| <span style="white-space:nowrap">`ends_mva`</span> | <span style="white-space:nowrap">`tuple[complex,`</span><br><span style="white-space:nowrap">`...]`</span> | Power into each end: from and to, or primary, secondary and tertiary. |
| <span style="white-space:nowrap">`loading_pct`</span> | <span style="white-space:nowrap">`float \| None`</span> | Percent of the normal rating, or None where there is no rating. |
| <span style="white-space:nowrap">`mw`</span> | <span style="white-space:nowrap">`float`</span> | Real power into the first end, MW. |
| <span style="white-space:nowrap">`mvar`</span> | <span style="white-space:nowrap">`float`</span> | Reactive power into the first end, Mvar. |
| <span style="white-space:nowrap">`mva`</span> | <span style="white-space:nowrap">`float`</span> | Apparent power into the first end, MVA. |
| <span style="white-space:nowrap">`losses_mw`</span> | <span style="white-space:nowrap">`float`</span> | Real power lost in the branch, MW. |

### Fault {#fault}

A fault, with the voltages and currents it causes in the whole study. From `study.fault(...)`.

The following table lists the properties of a `Fault`.

| Property | Type | Description |
|---|---|---|
| <span style="white-space:nowrap">`buses`</span> | <span style="white-space:nowrap">`Results[BusFault]`</span> | Voltage at each bus. |
| <span style="white-space:nowrap">`branches`</span> | <span style="white-space:nowrap">`Results[BranchFault]`</span> | Current in each line and transformer. |
| <span style="white-space:nowrap">`sources`</span> | <span style="white-space:nowrap">`Results[SourceFault]`</span> | Generators and inverters. Empty when the fault starts from a power flow. |
| <span style="white-space:nowrap">`neutrals`</span> | <span style="white-space:nowrap">`list[NeutralFault]`</span> | Current in each grounded neutral of the transformers and grounding banks. |
| <span style="white-space:nowrap">`at`</span> | <span style="white-space:nowrap">`Equipment \|`</span><br><span style="white-space:nowrap">`LinePoint`</span> | The bus or the point on a line that is faulted. |
| <span style="white-space:nowrap">`place`</span> | <span style="white-space:nowrap">`str`</span> | The same place, as text. |
| <span style="white-space:nowrap">`type`</span> | <span style="white-space:nowrap">`str`</span> | Type of fault, with its phases. |
| <span style="white-space:nowrap">`outage`</span> | <span style="white-space:nowrap">`str`</span> | What was out of service for this fault, or nothing. |
| <span style="white-space:nowrap">`base_kv`</span> | <span style="white-space:nowrap">`float`</span> | Nominal line-to-line voltage at the fault, kV. |
| <span style="white-space:nowrap">`current`</span> | <span style="white-space:nowrap">`Phasors`</span> | Current into the fault, amps. |
| <span style="white-space:nowrap">`voltage`</span> | <span style="white-space:nowrap">`Phasors`</span> | Voltage to ground at the fault, per unit. |
| <span style="white-space:nowrap">`z0_pu`</span> | <span style="white-space:nowrap">`complex`</span> | Zero-sequence impedance seen from the fault, per unit on the system MVA base. |
| <span style="white-space:nowrap">`z1_pu`</span> | <span style="white-space:nowrap">`complex`</span> | Positive-sequence impedance seen from the fault, per unit on the system MVA base. |
| <span style="white-space:nowrap">`z2_pu`</span> | <span style="white-space:nowrap">`complex`</span> | Negative-sequence impedance seen from the fault, per unit on the system MVA base. |
| <span style="white-space:nowrap">`x_over_r`</span> | <span style="white-space:nowrap">`float`</span> | X/R ratio at the fault. |
| <span style="white-space:nowrap">`inverters_settled`</span> | <span style="white-space:nowrap">`bool`</span> | False when the inverter currents and the voltages did not agree in the end, so the currents are only approximate. |
| <span style="white-space:nowrap">`relays`</span> | <span style="white-space:nowrap">`Results[RelayFault]`</span> | What each relay measures and does. A sweep has this only with relays=True. |
| <span style="white-space:nowrap">`amps`</span> | <span style="white-space:nowrap">`float`</span> | Largest phase current into the fault, amps. |
| <span style="white-space:nowrap">`ground_amps`</span> | <span style="white-space:nowrap">`float`</span> | Current into the ground at the fault, amps. |
| <span style="white-space:nowrap">`mva`</span> | <span style="white-space:nowrap">`float`</span> | Fault level, MVA: the largest phase current at nominal voltage. |
| <span style="white-space:nowrap">`percent`</span> | <span style="white-space:nowrap">`float \| None`</span> | Position along the line, percent from bus_from, or None for a bus. |

The following table lists the methods of a `Fault`.

| Method | Returns | Description |
|---|---|---|
| <span style="white-space:nowrap">`bus_table()`</span> | <span style="white-space:nowrap">`Table`</span> | Voltages to ground at every bus, per unit. |
| <span style="white-space:nowrap">`branch_table()`</span> | <span style="white-space:nowrap">`Table`</span> | Currents into each end of every line and transformer, amps. |
| <span style="white-space:nowrap">`neutral_table()`</span> | <span style="white-space:nowrap">`Table`</span> | Current in each grounded neutral, amps. |
| <span style="white-space:nowrap">`relay_table()`</span> | <span style="white-space:nowrap">`Table`</span> | Every relay element that operates, fastest first. |

### BusFault {#busfault}

A bus during a fault. From `fault.buses`.

The following table lists the properties of a `BusFault`.

| Property | Type | Description |
|---|---|---|
| <span style="white-space:nowrap">`kind`</span> | <span style="white-space:nowrap">`str`</span> | What it is, as a word such as "line". |
| <span style="white-space:nowrap">`id`</span> | <span style="white-space:nowrap">`int`</span> | Its number in the study. |
| <span style="white-space:nowrap">`name`</span> | <span style="white-space:nowrap">`str`</span> | Its name. |
| <span style="white-space:nowrap">`base_kv`</span> | <span style="white-space:nowrap">`float`</span> | Nominal line-to-line voltage, kV. |
| <span style="white-space:nowrap">`voltage`</span> | <span style="white-space:nowrap">`Phasors`</span> | Voltage to ground, per unit. |
| <span style="white-space:nowrap">`voltage_kv`</span> | <span style="white-space:nowrap">`Phasors`</span> | Voltage to ground, kV. |

### BranchFault {#branchfault}

A line or transformer during a fault. Currents are in amps, counted from each bus into the branch. From `fault.branches`.

The following table lists the properties of a `BranchFault`.

| Property | Type | Description |
|---|---|---|
| <span style="white-space:nowrap">`kind`</span> | <span style="white-space:nowrap">`str`</span> | What it is, as a word such as "line". |
| <span style="white-space:nowrap">`id`</span> | <span style="white-space:nowrap">`int`</span> | Its number in the study. |
| <span style="white-space:nowrap">`name`</span> | <span style="white-space:nowrap">`str`</span> | Its name. |
| <span style="white-space:nowrap">`ends`</span> | <span style="white-space:nowrap">`tuple[Phasors,`</span><br><span style="white-space:nowrap">`...]`</span> | Current into each end: from and to, or primary, secondary and tertiary. |
| <span style="white-space:nowrap">`start`</span> | <span style="white-space:nowrap">`Phasors`</span> | Current into the first end: from, or primary. |
| <span style="white-space:nowrap">`end`</span> | <span style="white-space:nowrap">`Phasors`</span> | Current into the second end: to, or secondary. |

### SourceFault {#sourcefault}

A generator or inverter during a fault. From `fault.sources`.

The following table lists the properties of a `SourceFault`.

| Property | Type | Description |
|---|---|---|
| <span style="white-space:nowrap">`kind`</span> | <span style="white-space:nowrap">`str`</span> | What it is, as a word such as "line". |
| <span style="white-space:nowrap">`id`</span> | <span style="white-space:nowrap">`int`</span> | Its number in the study. |
| <span style="white-space:nowrap">`name`</span> | <span style="white-space:nowrap">`str`</span> | Its name. |
| <span style="white-space:nowrap">`current`</span> | <span style="white-space:nowrap">`Phasors`</span> | Current out of the source, amps. |

### NeutralFault {#neutralfault}

The neutral of a transformer winding or grounding bank during a fault. From `fault.neutrals`.

The following table lists the properties of a `NeutralFault`.

| Property | Type | Description |
|---|---|---|
| <span style="white-space:nowrap">`kind`</span> | <span style="white-space:nowrap">`str`</span> | What it is, as a word such as "line". |
| <span style="white-space:nowrap">`id`</span> | <span style="white-space:nowrap">`int`</span> | Its number in the study. |
| <span style="white-space:nowrap">`name`</span> | <span style="white-space:nowrap">`str`</span> | Its name. |
| <span style="white-space:nowrap">`end`</span> | <span style="white-space:nowrap">`str`</span> | Which neutral: "primary neutral", "secondary neutral", "tertiary neutral", or "neutral" where there is only one. |
| <span style="white-space:nowrap">`current`</span> | <span style="white-space:nowrap">`complex`</span> | Current up from ground, amps. |
| <span style="white-space:nowrap">`amps`</span> | <span style="white-space:nowrap">`float`</span> | Size of that current. |

### RelayFault {#relayfault}

A relay during a fault, with all breakers still closed. From `fault.relays`.

The following table lists the properties of a `RelayFault`.

| Property | Type | Description |
|---|---|---|
| <span style="white-space:nowrap">`kind`</span> | <span style="white-space:nowrap">`str`</span> | What it is, as a word such as "line". |
| <span style="white-space:nowrap">`id`</span> | <span style="white-space:nowrap">`int`</span> | Its number in the study. |
| <span style="white-space:nowrap">`name`</span> | <span style="white-space:nowrap">`str`</span> | Its name. |
| <span style="white-space:nowrap">`silent`</span> | <span style="white-space:nowrap">`str`</span> | Why it measures nothing, such as "no CT ratio", or nothing. |
| <span style="white-space:nowrap">`fastest`</span> | <span style="white-space:nowrap">`str`</span> | Name of the element that operates first, or nothing. |
| <span style="white-space:nowrap">`time_sec`</span> | <span style="white-space:nowrap">`float \| None`</span> | Operating time of the relay, seconds, or None if it does not operate. |
| <span style="white-space:nowrap">`clear_sec`</span> | <span style="white-space:nowrap">`float \| None`</span> | Time until its breaker has opened, seconds. |
| <span style="white-space:nowrap">`current`</span> | <span style="white-space:nowrap">`Phasors`</span> | Current into the branch, primary amps. Each element measures it through its own CT. |
| <span style="white-space:nowrap">`voltage`</span> | <span style="white-space:nowrap">`Phasors`</span> | Voltage to ground at its bus, primary kV. |
| <span style="white-space:nowrap">`elements`</span> | <span style="white-space:nowrap">`tuple[ElementFault,`</span><br><span style="white-space:nowrap">`...]`</span> | Each of its elements that is in use. |
| <span style="white-space:nowrap">`operates`</span> | <span style="white-space:nowrap">`bool`</span> | True if any element operates. |

### ElementFault {#elementfault}

One element of a relay during a fault. From `relay_fault.elements`.

The following table lists the properties of an `ElementFault`.

| Property | Type | Description |
|---|---|---|
| <span style="white-space:nowrap">`relay`</span> | <span style="white-space:nowrap">`str`</span> | Name of the relay. |
| <span style="white-space:nowrap">`element`</span> | <span style="white-space:nowrap">`str`</span> | Name of the element, or what the pilot scheme calls its trip. |
| <span style="white-space:nowrap">`kind`</span> | <span style="white-space:nowrap">`str`</span> | What kind of element it is. One of "overcurrent", "distance", "differential", "pilot". |
| <span style="white-space:nowrap">`operates`</span> | <span style="white-space:nowrap">`bool`</span> | True if it trips. |
| <span style="white-space:nowrap">`direction_ok`</span> | <span style="white-space:nowrap">`bool`</span> | False when the fault is on the side it does not look at. |
| <span style="white-space:nowrap">`loop`</span> | <span style="white-space:nowrap">`str`</span> | The phase or loop it measures most on, such as "A", "3I0" or "BC". |
| <span style="white-space:nowrap">`amps`</span> | <span style="white-space:nowrap">`float \| None`</span> | Current it measures, primary amps. None for distance zones. |
| <span style="white-space:nowrap">`multiple`</span> | <span style="white-space:nowrap">`float \| None`</span> | The same current as a multiple of its pickup. |
| <span style="white-space:nowrap">`ohms`</span> | <span style="white-space:nowrap">`complex \| None`</span> | Impedance a distance zone sees, primary ohms, or None if there is too little current to tell. |
| <span style="white-space:nowrap">`time_sec`</span> | <span style="white-space:nowrap">`float \| None`</span> | Operating time of the relay, seconds, or None if it does not operate. |
| <span style="white-space:nowrap">`clear_sec`</span> | <span style="white-space:nowrap">`float \| None`</span> | Time until its breaker has opened, seconds. |
| <span style="white-space:nowrap">`picks_up`</span> | <span style="white-space:nowrap">`bool`</span> | True if it sees the fault, also when it is not one that trips. |
| <span style="white-space:nowrap">`held_by`</span> | <span style="white-space:nowrap">`str`</span> | The element that enables it, if that keeps it from picking up now, or nothing. |
| <span style="white-space:nowrap">`silent`</span> | <span style="white-space:nowrap">`str`</span> | Why it measures nothing, such as a differential element without a relay at the other end, or nothing. |

### Sweep {#sweep}

Many faults. Holds what happens at each fault, not in the rest of the study. From `study.sweep(...)`.

The following table lists the properties of a `Sweep`.

| Property | Type | Description |
|---|---|---|
| <span style="white-space:nowrap">`points`</span> | <span style="white-space:nowrap">`list[FaultPoint]`</span> | The faults, in order. You can also loop over the sweep itself. |
| <span style="white-space:nowrap">`highest`</span> | <span style="white-space:nowrap">`FaultPoint`</span> | The fault with the most current. |
| <span style="white-space:nowrap">`lowest`</span> | <span style="white-space:nowrap">`FaultPoint`</span> | The fault with the least current. |

The following table lists the methods of a `Sweep`.

| Method | Returns | Description |
|---|---|---|
| <span style="white-space:nowrap">`table()`</span> | <span style="white-space:nowrap">`Table`</span> | One row per fault. |
| <span style="white-space:nowrap">`relay_table()`</span> | <span style="white-space:nowrap">`Table`</span> | Every relay element that operates, for every fault. Needs a sweep with relays=True. |
| <span style="white-space:nowrap">`plot(x=None, y="amps")`</span> | <span style="white-space:nowrap">`Any`</span> | Plot the faults: along the line if they are all on lines, or else one row for each place. Returns the matplotlib axes, to change or save. |

### FaultPoint {#faultpoint}

The current and voltage at a fault. One fault of a `Sweep`. A `Fault` has these members too.

The following table lists the properties of a `FaultPoint`.

| Property | Type | Description |
|---|---|---|
| <span style="white-space:nowrap">`at`</span> | <span style="white-space:nowrap">`Equipment \|`</span><br><span style="white-space:nowrap">`LinePoint`</span> | The bus or the point on a line that is faulted. |
| <span style="white-space:nowrap">`place`</span> | <span style="white-space:nowrap">`str`</span> | The same place, as text. |
| <span style="white-space:nowrap">`type`</span> | <span style="white-space:nowrap">`str`</span> | Type of fault, with its phases. |
| <span style="white-space:nowrap">`outage`</span> | <span style="white-space:nowrap">`str`</span> | What was out of service for this fault, or nothing. |
| <span style="white-space:nowrap">`base_kv`</span> | <span style="white-space:nowrap">`float`</span> | Nominal line-to-line voltage at the fault, kV. |
| <span style="white-space:nowrap">`current`</span> | <span style="white-space:nowrap">`Phasors`</span> | Current into the fault, amps. |
| <span style="white-space:nowrap">`voltage`</span> | <span style="white-space:nowrap">`Phasors`</span> | Voltage to ground at the fault, per unit. |
| <span style="white-space:nowrap">`z0_pu`</span> | <span style="white-space:nowrap">`complex`</span> | Zero-sequence impedance seen from the fault, per unit on the system MVA base. |
| <span style="white-space:nowrap">`z1_pu`</span> | <span style="white-space:nowrap">`complex`</span> | Positive-sequence impedance seen from the fault, per unit on the system MVA base. |
| <span style="white-space:nowrap">`z2_pu`</span> | <span style="white-space:nowrap">`complex`</span> | Negative-sequence impedance seen from the fault, per unit on the system MVA base. |
| <span style="white-space:nowrap">`x_over_r`</span> | <span style="white-space:nowrap">`float`</span> | X/R ratio at the fault. |
| <span style="white-space:nowrap">`inverters_settled`</span> | <span style="white-space:nowrap">`bool`</span> | False when the inverter currents and the voltages did not agree in the end, so the currents are only approximate. |
| <span style="white-space:nowrap">`relays`</span> | <span style="white-space:nowrap">`Results[RelayFault]`</span> | What each relay measures and does. A sweep has this only with relays=True. |
| <span style="white-space:nowrap">`amps`</span> | <span style="white-space:nowrap">`float`</span> | Largest phase current into the fault, amps. |
| <span style="white-space:nowrap">`ground_amps`</span> | <span style="white-space:nowrap">`float`</span> | Current into the ground at the fault, amps. |
| <span style="white-space:nowrap">`mva`</span> | <span style="white-space:nowrap">`float`</span> | Fault level, MVA: the largest phase current at nominal voltage. |
| <span style="white-space:nowrap">`percent`</span> | <span style="white-space:nowrap">`float \| None`</span> | Position along the line, percent from bus_from, or None for a bus. |

## Comparing {#comparing}

`vail.compare(a, b)` lists what differs between two studies. [Study files](14-study-files.md#compare) explains how items are matched.

### Comparison {#comparison}

The differences between two studies: one Change for each item. Empty if they are the same. From `vail.compare(before, after)`. It is a tuple of `Change`.

The following table lists the properties of a `Comparison`.

| Property | Type | Description |
|---|---|---|
| <span style="white-space:nowrap">`other_base`</span> | <span style="white-space:nowrap">`bool`</span> | True if the studies have different bases. Values in per unit are then on the base of the first one. |
| <span style="white-space:nowrap">`by_number`</span> | <span style="white-space:nowrap">`bool`</span> | True if some items were matched by their number, because a file is older than identities. If two such files were changed separately, the same number can be something else in each. |

The following table lists the methods of a `Comparison`.

| Method | Returns | Description |
|---|---|---|
| <span style="white-space:nowrap">`about(what)`</span> | <span style="white-space:nowrap">`Comparison`</span> | Only the changes of this kind. "model" leaves out what only moved on the diagram, and new results. |
| <span style="white-space:nowrap">`table()`</span> | <span style="white-space:nowrap">`Table`</span> | One row for each value that changed, and for each item that was added or deleted. |

### Change {#change}

An item that was added, deleted, or changed. One item of a `Comparison`.

The following table lists the properties of a `Change`.

| Property | Type | Description |
|---|---|---|
| <span style="white-space:nowrap">`what`</span> | <span style="white-space:nowrap">`str`</span> | What happened to it. One of "added", "deleted", "changed". |
| <span style="white-space:nowrap">`kind`</span> | <span style="white-space:nowrap">`str`</span> | Such as "Line" or "Distance zone". |
| <span style="white-space:nowrap">`name`</span> | <span style="white-space:nowrap">`str`</span> | What it is called in the second study. |
| <span style="white-space:nowrap">`within`</span> | <span style="white-space:nowrap">`str`</span> | The relay group or study that it belongs to, or an empty text. |
| <span style="white-space:nowrap">`number`</span> | <span style="white-space:nowrap">`int`</span> | Its number in the second study, or in the first one if it was deleted. For a part of a relay group, that of the group. |
| <span style="white-space:nowrap">`uid`</span> | <span style="white-space:nowrap">`str`</span> | Its identity, which is the same in both studies. Empty for what belongs to the whole study. |
| <span style="white-space:nowrap">`about`</span> | <span style="white-space:nowrap">`str`</span> | "model" if any of the values is. One of "model", "drawing", "results". |
| <span style="white-space:nowrap">`fields`</span> | <span style="white-space:nowrap">`tuple[FieldChange,`</span><br><span style="white-space:nowrap">`...]`</span> | The values that differ. For something new or deleted, those that differ from a blank one. |

### FieldChange {#fieldchange}

One value that differs. From `change.fields`.

The following table lists the properties of a `FieldChange`.

| Property | Type | Description |
|---|---|---|
| <span style="white-space:nowrap">`field`</span> | <span style="white-space:nowrap">`str`</span> | What it is, as the dialogs call it, such as "X1". |
| <span style="white-space:nowrap">`before`</span> | <span style="white-space:nowrap">`str`</span> | The value in the first study with its unit. Empty if it had none. |
| <span style="white-space:nowrap">`after`</span> | <span style="white-space:nowrap">`str`</span> | The value in the second study. |
| <span style="white-space:nowrap">`about`</span> | <span style="white-space:nowrap">`str`</span> | "drawing" for a place on the diagram, "results" for what follows from the rest, such as accepted numbers. One of "model", "drawing", "results". |
| <span style="white-space:nowrap">`name`</span> | <span style="white-space:nowrap">`str`</span> | The name of the value in the file, such as "x1_pu". |

## Merging {#merging}

`vail.merge(base, mine, theirs)` brings the changes of two studies together. [Scripting with Python](16-python.md#merge) has an example.

### Merged {#merged}

What became of the changes of both: one MergedChange for each. From `vail.merge(base, mine, theirs)`. It is a tuple of `MergedChange`.

The following table lists the properties of a `Merged`.

| Property | Type | Description |
|---|---|---|
| <span style="white-space:nowrap">`study`</span> | <span style="white-space:nowrap">`Study \| None`</span> | The study with the changes of both. None while there are conflicts. |
| <span style="white-space:nowrap">`notes`</span> | <span style="white-space:nowrap">`tuple[str, ...]`</span> | What had to change so that both fit, such as the number of a bus, and what looks like the same thing twice. |
| <span style="white-space:nowrap">`by_number`</span> | <span style="white-space:nowrap">`bool`</span> | True if something that both added was matched by its number, because a file is older than identities. |
| <span style="white-space:nowrap">`conflicts`</span> | <span style="white-space:nowrap">`tuple[MergedChange,`</span><br><span style="white-space:nowrap">`...]`</span> | What both changed in different ways, and nobody has chosen between. *Read only.* |

### MergedChange {#mergedchange}

An item that was added or deleted, or values of an item that belong together, such as the impedances of a line. One item of a `Merged`.

The following table lists the properties of a `MergedChange`.

| Property | Type | Description |
|---|---|---|
| <span style="white-space:nowrap">`kind`</span> | <span style="white-space:nowrap">`str`</span> | Such as "Line" or "Distance zone". |
| <span style="white-space:nowrap">`name`</span> | <span style="white-space:nowrap">`str`</span> | Its name. |
| <span style="white-space:nowrap">`within`</span> | <span style="white-space:nowrap">`str`</span> | The relay group or study that it belongs to, or an empty text. |
| <span style="white-space:nowrap">`label`</span> | <span style="white-space:nowrap">`str`</span> | What the values are, such as "Impedances". Empty if it is about the whole item. |
| <span style="white-space:nowrap">`about`</span> | <span style="white-space:nowrap">`str`</span> |  One of "model", "drawing", "results". |
| <span style="white-space:nowrap">`mine`</span> | <span style="white-space:nowrap">`str`</span> | What your study did with it. Empty for nothing. One of "added", "deleted", "changed", "". |
| <span style="white-space:nowrap">`theirs`</span> | <span style="white-space:nowrap">`str`</span> | What the other study did with it. One of "added", "deleted", "changed", "". |
| <span style="white-space:nowrap">`taken`</span> | <span style="white-space:nowrap">`str`</span> | Whose version is in the result. "both" if they made the same change, and empty while that has to be chosen. One of "mine", "theirs", "both", "". |
| <span style="white-space:nowrap">`because`</span> | <span style="white-space:nowrap">`str`</span> | The item that it goes with, or that needs it, if that decided. Otherwise empty. |
| <span style="white-space:nowrap">`values`</span> | <span style="white-space:nowrap">`tuple[MergedValue,`</span><br><span style="white-space:nowrap">`...]`</span> |  |

### MergedValue {#mergedvalue}

One value that at least one of them changed. From `change.values`.

The following table lists the properties of a `MergedValue`.

| Property | Type | Description |
|---|---|---|
| <span style="white-space:nowrap">`field`</span> | <span style="white-space:nowrap">`str`</span> | What it is, as the dialogs call it, such as "X1". |
| <span style="white-space:nowrap">`base`</span> | <span style="white-space:nowrap">`str`</span> | The value that both started from, with its unit. |
| <span style="white-space:nowrap">`mine`</span> | <span style="white-space:nowrap">`str`</span> |  |
| <span style="white-space:nowrap">`theirs`</span> | <span style="white-space:nowrap">`str`</span> |  |

## Versions {#versions}

Every `study.save()` adds a version to the file. [Scripting with Python](16-python.md#history) has an example.

### Version {#version}

One saved version of a study, from study.history(). From `study.history()`.

The following table lists the properties of a `Version`.

| Property | Type | Description |
|---|---|---|
| <span style="white-space:nowrap">`id`</span> | <span style="white-space:nowrap">`str`</span> | Its identity. Copies of a file have the same one for the versions that they share. |
| <span style="white-space:nowrap">`by`</span> | <span style="white-space:nowrap">`str`</span> | Who saved it, as the name of the user in Windows. |
| <span style="white-space:nowrap">`at`</span> | <span style="white-space:nowrap">`datetime \| None`</span> | When, with the time zone UTC. None for a version from before the history. |
| <span style="white-space:nowrap">`what`</span> | <span style="white-space:nowrap">`str`</span> | What changed since the version before, in words. Empty for the first one. |
| <span style="white-space:nowrap">`name`</span> | <span style="white-space:nowrap">`str`</span> | The name that someone gave it, or an empty text. |
| <span style="white-space:nowrap">`brought`</span> | <span style="white-space:nowrap">`tuple[str, ...]`</span> | The files whose changes came in with it. |
| <span style="white-space:nowrap">`cleared`</span> | <span style="white-space:nowrap">`int`</span> | If it isn't 0, then this is no version, but a note: so many versions were cleared here. |
| <span style="white-space:nowrap">`since`</span> | <span style="white-space:nowrap">`datetime \| None`</span> | For such a note, when the first of these versions was saved. |

The following table lists the methods of a `Version`.

| Method | Returns | Description |
|---|---|---|
| <span style="white-space:nowrap">`study()`</span> | <span style="white-space:nowrap">`Study`</span> | The study exactly as it was saved. Raises StudyError if the history in the file is damaged. |

## Issued studies {#issued-studies}

`study.issue(path)` writes a study with its results. [Scripting with Python](16-python.md#issued) has an example.

### Issued {#issued}

What an issued study holds besides the model, from study.issued. From `study.issued`.

The following table lists the properties of an `Issued`.

| Property | Type | Description |
|---|---|---|
| <span style="white-space:nowrap">`by`</span> | <span style="white-space:nowrap">`str`</span> | Who issued it, as the name of the user in Windows. |
| <span style="white-space:nowrap">`at`</span> | <span style="white-space:nowrap">`datetime \| None`</span> | When, with the time zone UTC. |
| <span style="white-space:nowrap">`vail`</span> | <span style="white-space:nowrap">`str`</span> | The version of Vail that solved it. |
| <span style="white-space:nowrap">`intact`</span> | <span style="white-space:nowrap">`bool`</span> | False if someone changed the study or the results in the file afterwards. |
| <span style="white-space:nowrap">`results`</span> | <span style="white-space:nowrap">`tuple[IssuedResult,`</span><br><span style="white-space:nowrap">`...]`</span> | The results as they were issued. |

The following table lists the methods of an `Issued`.

| Method | Returns | Description |
|---|---|---|
| <span style="white-space:nowrap">`table()`</span> | <span style="white-space:nowrap">`Table`</span> | One row for each result. |

### IssuedCheck {#issuedcheck}

The results of an issued study beside those of now, from study.check_issued(). From `study.check_issued()`.

The following table lists the properties of an `IssuedCheck`.

| Property | Type | Description |
|---|---|---|
| <span style="white-space:nowrap">`searched`</span> | <span style="white-space:nowrap">`bool`</span> | True if the worst cases were searched for again. |
| <span style="white-space:nowrap">`search_again`</span> | <span style="white-space:nowrap">`bool`</span> | True if the model changed, so that another outage can be the worst one now. Then use search=True. |
| <span style="white-space:nowrap">`same`</span> | <span style="white-space:nowrap">`bool`</span> | True if every result is still the same. *Read only.* |

The following table lists the methods of an `IssuedCheck`.

| Method | Returns | Description |
|---|---|---|
| <span style="white-space:nowrap">`changed()`</span> | <span style="white-space:nowrap">`IssuedCheck`</span> | Only the results that aren't the same. |
| <span style="white-space:nowrap">`table()`</span> | <span style="white-space:nowrap">`Table`</span> | One row for each result. |

### IssuedResult {#issuedresult}

One result of an issued study, in words. One result of either.

The following table lists the properties of an `IssuedResult`.

| Property | Type | Description |
|---|---|---|
| <span style="white-space:nowrap">`about`</span> | <span style="white-space:nowrap">`str`</span> | "coverage" for how far an element sees along a line, "load" for how close the maximum load comes to it. One of "power flow", "pair", "coverage", "load". |
| <span style="white-space:nowrap">`state`</span> | <span style="white-space:nowrap">`str`</span> | What became of it. "worse" was good and needs a look now, "gone" can't be solved any more, "new" wasn't in the issued study. Always "same" before a check. One of "same", "changed", "worse", "gone", "new". |
| <span style="white-space:nowrap">`subject`</span> | <span style="white-space:nowrap">`str`</span> | The study, the pair of relays, or the relay. |
| <span style="white-space:nowrap">`item`</span> | <span style="white-space:nowrap">`str`</span> | The contingency, the check with its type of fault, or the element with its line. |
| <span style="white-space:nowrap">`conditions`</span> | <span style="white-space:nowrap">`str`</span> | What is out, and where the fault is. |
| <span style="white-space:nowrap">`issued`</span> | <span style="white-space:nowrap">`str`</span> | The result as it was issued. Empty if it is new. |
| <span style="white-space:nowrap">`now`</span> | <span style="white-space:nowrap">`str`</span> | The result of the check. Empty if there is none. |
| <span style="white-space:nowrap">`issued_bad`</span> | <span style="white-space:nowrap">`bool`</span> | True if the issued result needs a look. |
| <span style="white-space:nowrap">`now_bad`</span> | <span style="white-space:nowrap">`bool`</span> |  |
| <span style="white-space:nowrap">`notes`</span> | <span style="white-space:nowrap">`tuple[str, ...]`</span> | What changed, or why there is nothing to compare. |

## Tables and the window {#tables}

Tables hold rows for printing and export. The object `vail.view` exists in scripts that run in the window.

### Table {#table}

Rows of values under named columns. From the `table` methods, or `vail.Table(columns, rows)`.

The following table lists the properties of a `Table`.

| Property | Type | Description |
|---|---|---|
| <span style="white-space:nowrap">`columns`</span> | <span style="white-space:nowrap">`list[str]`</span> | The names of the columns. |
| <span style="white-space:nowrap">`rows`</span> | <span style="white-space:nowrap">`list[tuple[Any,`</span><br><span style="white-space:nowrap">`...]]`</span> | The rows. |

The following table lists the methods of a `Table`.

| Method | Returns | Description |
|---|---|---|
| <span style="white-space:nowrap">`select(*columns)`</span> | <span style="white-space:nowrap">`Table`</span> | Only these columns. |
| <span style="white-space:nowrap">`where(keep)`</span> | <span style="white-space:nowrap">`Table`</span> | Only the rows for which keep(row) is true, such as table.where(lambda r: r["v_pu"] < 0.95). |
| <span style="white-space:nowrap">`sort(column,`</span><br><span style="white-space:nowrap">`descending=False)`</span> | <span style="white-space:nowrap">`Table`</span> | The rows in order of one column. Empty values go last. |
| <span style="white-space:nowrap">`to_csv(path)`</span> |  | Save as a CSV file that Excel opens correctly. |
| <span style="white-space:nowrap">`to_excel(path,`</span><br><span style="white-space:nowrap">`sheet="Sheet1")`</span> |  | Save as an Excel workbook with one sheet. Use vail.to_excel() for several. |
| <span style="white-space:nowrap">`to_pandas()`</span> | <span style="white-space:nowrap">`Any`</span> | A pandas DataFrame. Needs pandas installed. |
| <span style="white-space:nowrap">`to_text(rows=None)`</span> | <span style="white-space:nowrap">`str`</span> | The table as aligned text, optionally only the first rows. |

### View {#view}

The diagram in the Vail window. This is `vail.view`.

The following table lists the properties of a `View`.

| Property | Type | Description |
|---|---|---|
| <span style="white-space:nowrap">`selected`</span> | <span style="white-space:nowrap">`list[Equipment]`</span> | What is selected on the diagram. |

The following table lists the methods of a `View`.

| Method | Returns | Description |
|---|---|---|
| <span style="white-space:nowrap">`select(*items)`</span> |  | Select equipment on the diagram. With nothing given, select nothing. A relay selects its line or transformer. |
| <span style="white-space:nowrap">`zoom_to(*items)`</span> |  | Zoom so that this equipment fills the view. With nothing given, show the whole diagram. |
| <span style="white-space:nowrap">`split(how="beside")`</span> |  | Open a second view beside or below the first. None goes back to one view. |
| <span style="white-space:nowrap">`show(result, name=None)`</span> |  | Show a result in the window. A power flow, a fault, one fault of a sweep or a saved case goes on the diagram. A contingency or a case of a coordination pair opens there too, and a study opens its results. A relay or one of its elements opens in the coordination window. A table or a matplotlib figure goes in the Results panel, in a tab with this name. |
| <span style="white-space:nowrap">`show_curves(*elements)`</span> |  | Draw these time-current curves in the coordination window, and no others. A relay stands for all of its curves, a line or transformer for its damage curve. |

## Words for choices {#choices}

Some properties take one of a few words. The following table lists them under the name of the type in the tables above.

| Type | Words |
|---|---|
| <span style="white-space:nowrap">`FaultType`</span> | `"3LG"`, `"2LG"`, `"1LG"`, `"LL"`, `"3L"`, `"2LG-BC"`, `"2LG-CA"`, `"2LG-AB"`, `"1LG-A"`, `"1LG-B"`, `"1LG-C"`, `"LL-BC"`, `"LL-CA"`, `"LL-AB"`, `"1OPEN"`, `"2OPEN"`, `"1OPEN-A"`, `"1OPEN-B"`, `"1OPEN-C"`, `"2OPEN-BC"`, `"2OPEN-CA"`, `"2OPEN-AB"` |
| <span style="white-space:nowrap">`Method`</span> | `"newton"`, `"fast decoupled"`, `"dc"` |
| <span style="white-space:nowrap">`End`</span> | `"from"`, `"to"`, `"primary"`, `"secondary"`, `"tertiary"`, `"neutral"`, `"primary neutral"`, `"secondary neutral"`, `"tertiary neutral"` |
| <span style="white-space:nowrap">`BusType`</span> | `"PQ"`, `"PV"`, `"Slack"`, `"Isolated"` |
| <span style="white-space:nowrap">`Connection`</span> | `"wye-grounded"`, `"wye"`, `"delta-lagging"`, `"delta-leading"`, `"auto"` |
| <span style="white-space:nowrap">`Metal`</span> | `"aluminum"`, `"copper"` |
| <span style="white-space:nowrap">`Curve`</span> | `"U1"`, `"U2"`, `"U3"`, `"U4"`, `"U5"`, `"C1"`, `"C2"`, `"C3"`, `"C4"`, `"C5"`, `"IEEE moderately inverse"`, `"IEEE very inverse"`, `"IEEE extremely inverse"`, `"CO2"`, `"CO8"`, `"CO9"`, `"definite time"`, `"table"`, `"equation"`, `"fast fuse"`, `"slow fuse"`, `"CO8 (older study)"` |
| <span style="white-space:nowrap">`Quantity`</span> | `"phase"`, `"3I0"`, `"3I2"`, `"I1"` |
| <span style="white-space:nowrap">`Direction`</span> | `"both"`, `"forward"`, `"reverse"` |
| <span style="white-space:nowrap">`Polarization`</span> | `"quadrature"`, `"V0"`, `"V2"`, `"dual"` |
| <span style="white-space:nowrap">`Loop`</span> | `"phase"`, `"ground"` |
| <span style="white-space:nowrap">`Shape`</span> | `"mho"`, `"quadrilateral"` |
| <span style="white-space:nowrap">`LoadBlocking`</span> | `"area"`, `"blinders"` |
| <span style="white-space:nowrap">`Scheme`</span> | `"none"`, `"PUTT"`, `"POTT"`, `"DCB"`, `"DCUB"` |
| <span style="white-space:nowrap">`PilotRole`</span> | `"automatic"`, `"none"`, `"underreaching"`, `"overreaching"`, `"blocking"` |
| <span style="white-space:nowrap">`LowVoltageMode`</span> | `"hold angle"`, `"follow voltage"`, `"cease"` |
| <span style="white-space:nowrap">`StudyType`</span> | `"coordination"`, `"power flow"` |
| <span style="white-space:nowrap">`PairKind`</span> | `"time"`, `"blocking"` |
| <span style="white-space:nowrap">`PairFault`</span> | `"3LG"`, `"LL"`, `"2LG"`, `"1LG"` |

## What to remember

- Start from `vail.study` in the window, and from `vail.open` or `vail.sample` outside it.
- Equipment is in collections of the study. Look it up by number or name.
- Properties have their units in their names.
- Results and tables don't change after they are made.

The next appendix, [Source map](C-source-map.md), lists the files of the program.
