# Cases and studies

One model of a network answers one question: what happens with everything as it is drawn. Planning and protection ask many more. What if a line is out? What if the load is 20% higher? Copying the model for each question doesn't work for long, because the next correction then has to go into every copy.

Vail keeps one model and stores each question as a short list of changes to it. This chapter shows what such a list contains, how Vail applies it before solving, and how it finds out that an answer has changed.

> **In this chapter:** You learn how to do the following:
>
> - Tell the base model from the changes that a case makes to it.
> - Choose between a single case, a power flow study, and a coordination study.
> - Set up contingencies, and read the table of their results.
> - Follow the order in which changes are applied, and predict what wins.
> - Use accepted results to see what a change of the model did.
> - Check the flow after an outage by hand.

## The base model and its changes {#base-model}

The network that you draw is the **base model**. It has one value for everything: each load, each tap, and whether each line is in service.

A **case** is a set of changes to the base model, with a name. It holds no copy of the network. If you correct the impedance of a line, every case uses the corrected value the next time that it is solved.

This arrangement has three effects that are good to know from the start:

- A correction goes in once, and all cases have it.
- A case never points to equipment that is gone. If you delete a line that a case takes out of service, Vail removes the line from the case as well.
- The study file stays small. A hundred outages need a hundred short lists and not a hundred networks.

The following figure shows what happens each time that a case is solved.

![The base model is copied, the changes of a case are applied to the copy, and the copy is solved. The base model is never changed.](figures/13-base-and-changes.svg "A case changes a copy, and the copy is thrown away after the solution.")

### What a case can change {#changes}

The following structure is all that a case holds. Cases for power flow, faults, contingencies, and relay pairs share it.

```cpp include/vail/study/cases.hpp
struct Case {
    int id{0};
    std::string name;
    Real load_scale{1.0};
    Real generation_scale{1.0};    // real power of generators and inverters
    std::vector<Ref> outages;      // anything but buses
    std::vector<Ref> restored;     // put in service, although out of service in the model
    std::vector<Setting> settings; // not scaled
    // ...
};
```

A `Ref` names one piece of equipment by its kind and number. A `Setting` is one number for one piece of equipment, such as 55 MW for a load. The following table lists the numbers that a case can set.

| Equipment | Values that a case can set |
|---|---|
| Generator, inverter | MW, Mvar, and voltage in per unit (pu) |
| Load | MW and Mvar |
| Shunt | Mvar |
| Two-winding transformer | primary and secondary tap |
| Three-winding transformer | primary, secondary, and tertiary tap |
| Line, grounding bank | none, only in or out of service |

A bus can't be taken out of service. To study the loss of a bus, take out everything that is connected to it.

Impedances aren't on the list. They belong to the equipment and not to a condition, so you change them in the base model.

## Cases, studies, and contingencies {#kinds}

There are four things in the **Studies** panel of the main window, and the difference is what they group. The following table compares them.

| Item | What it is | When to use it |
|---|---|---|
| Single power flow case | Changes and solver settings in one. | A quick question that stands alone. |
| Single fault case | Changes, and one fault. | A fault that you want to see again. |
| Power flow study | Solver settings, and any number of contingencies under them. | Comparing many conditions with each other. |
| Coordination study | A choice of relay terminals. Its cases belong to relay pairs. | The work of [Coordination](12-coordination.md). |

A **contingency** is a case inside a power flow study. It has the changes only. How the power flow is solved comes from the study, so all contingencies of a study are solved the same way and their results compare.

![The Studies panel with the base model, a coordination study, and a power flow study with its contingencies.](images/13-studies.png "Studies, their contingencies, and a short result for each."){small}

The result beside a study or a contingency is short: **Good**, a number of limits that are violated, a number of problems, or **to search** for a coordination study with pairs that need a search.

### Fault cases {#fault-cases}

A fault case has a place, a type, and a fault impedance in addition to the changes. Outages always count. The scales and the changes of MW, Mvar, and voltage count only if **Pre-fault** is **From power flow**, because the other choice, **1.0 pu everywhere**, uses no dispatch. In the dialog, **Load** and **Generation** are gray in that situation.

To make a case from what you see, place the fault, and then click the disk symbol in the **Fault** page of the inspector.

A case can also have one or two open conductors as its type. It then always starts from the power flow, and needs a place on a line.

### Solver settings

A power flow case or study has the settings of the solver, as the following dialog shows. [Power flow](08-power-flow.md) explains what they do.

![The dialog of a power flow case, with solver settings above and the changes from the base model below.](images/13-flow-case.png "A power flow case: the scales, the solver, and the changes. A changed row is bold and at the top.")

The lower part, **Changes from the base model**, is the same for every kind of case. Gray numbers are from the base model. Type a number to change it for this case, clear the cell to go back, and clear **In service** to take the equipment out. **Only changes** hides all rows that are as in the base model.

## How a case is applied {#apply}

All kinds of cases go through one function. It takes the base model and a case, and returns another network. It makes the changes in this order:

1. **Scales.** Loads change in MW and Mvar together, so the power factor stays. Generators and inverters change in MW only.
2. **Service.** Equipment is put in service, then taken out.
3. **Settings.** A value replaces what is there, scaled or not.

The following code is nearly all of the function:

```cpp src/study/run.cpp
NetworkModel with_conditions(const NetworkModel& net, const Case& conditions) {
    if (const auto problem = conditions_problem(net, conditions)) throw std::runtime_error(*problem);
    NetworkModel n = net;
    for (auto& l : n.loads_mut()) {
        l.p_mw *= conditions.load_scale;
        l.q_mvar *= conditions.load_scale;
    }
    for (auto& g : n.generators_mut()) g.p_mw *= conditions.generation_scale;
    for (auto& i : n.ibrs_mut()) i.p_mw *= conditions.generation_scale;

    for (const Ref& ref : conditions.restored) set_in_service(n, ref, true);
    for (const Ref& ref : conditions.outages) set_in_service(n, ref, false);
    for (const Setting& s : conditions.settings) {
        with_equipment(n, s.on, [&s](auto& e) {
            if (Real* number = number_in(e, s.what)) *number = s.value;
            if constexpr (requires { e.ultc_enabled; }) e.ultc_enabled = false; // ...
        });
    }
    return n;
}
```

`NetworkModel n = net;` makes the copy. From there on, only the copy changes, so the base model can't be damaged by a case. The order of the steps decides what wins.

Because settings come last, they aren't scaled. A load of 160 MW with a scale of 120% has 192 MW. If the same case sets that load to 200 MW, it has 200 MW and not 240. The power flow then solves slightly less than these values, because a part of this load falls with the voltage.

The last line inside the loop concerns transformers that change their taps under load. If a case sets a tap, the automatic control of that transformer is off, or the solver would move the tap away from where you put it.

> **Note:** The slack bus covers whatever is missing. In the sample, UNIT_1 is at the slack bus. Its MW value has no effect on a power flow, so neither the generation scale nor a setting of its MW changes the result.

### Checks before the work starts

`conditions_problem` looks for changes that make no sense. The dialog, Python, and the reader of study files all ask it and refuse such a case. It finds a negative scale, equipment that isn't in the study, the same equipment both taken out and put in service, and voltages and taps that aren't greater than zero.

After that, the changed copy goes through the same checks as a network that you solve yourself. This is where an outage that splits the network shows up. [Model checks](06-network-model.md) come before any solution.

### From a case to a solution {#run}

With the copy made, a case is an ordinary network. The program has one function for each kind of result, and it is one line long:

```cpp src/study/run.cpp
Outcome<powerflow::PowerFlowResult> run(const NetworkModel& net, const PowerFlowCase& c) {
    return solve(with_conditions(net, c), static_cast<const FlowSetup&>(c));
}
Outcome<shortcircuit::FaultResult> run(const NetworkModel& net, const FaultCase& c) {
    return solve(with_conditions(net, c), static_cast<const FaultSetup&>(c));
}
```

The solvers know nothing about cases. A result of a case is therefore the same as if you made its changes in the model by hand and solved that.

## A power flow study from start to end {#flow-study}

To make a study, do the following:

1. In the **Study** menu, choose **New Power Flow Study...**, and give it a name.
2. Vail adds a first contingency, **Normal**, without any changes. It is the reference for the others.
3. To add one outage after another, select **Normal** and choose **Add One Contingency per Outage...** in the same menu. In the **Add Outages** dialog, tick the equipment, or choose **Lines**, **Transformers**, or **Generators**.
4. To add a contingency with several changes, such as a summer peak with a line out, choose a new contingency and fill in its dialog.
5. Press <kbd>F8</kbd> to open the window with the results.

Each outage contingency starts as a copy of the selected one. If you select a summer peak instead of **Normal**, you get the same outages at summer peak.

### The table of results {#results-table}

The results window has one row for each contingency. The following table explains its columns.

| Column | What it shows |
|---|---|
| **Losses** | The real power lost in all lines and transformers. |
| **Lowest voltage**, **Highest voltage** | The extreme voltages in per unit, and the bus of each. |
| **Highest loading** | The highest loading in percent of rating A, and the branch. |
| **Result** | **Good**, or what is violated: low voltage, high voltage, or overloaded, each with a count. |

The loading of a branch is the larger MVA of its two ends, divided by its rating. Branches without a rating don't count. A bus counts as low or high if it is outside its own limits, which are 0.95 and 1.05 pu in the sample.

> **Limitation:** The highest loading considers lines and two-winding transformers. The windings of a three-winding transformer aren't part of it.

If a contingency has no solution, **Result** gives the reason. Two kinds are common:

- **The network is split.** In the sample, LINE_4_5_230 is the only connection to NORTH_230. With the line out, Vail reports that the bus is not connected to the swing bus, and doesn't solve.
- **The solver doesn't converge.** The message is *The power flow has no solution*. It usually means that the remaining lines can't carry the power, and [Power flow](08-power-flow.md) explains what to try.

## Worked example: the flow after an outage {#example-outage}

This example takes circuit 1 out of the sample and checks the flow on circuit 2 by hand. The following figure shows both states, with the numbers that Vail finds.

![Before the outage, each circuit carries 55.2 MW. After it, circuit 2 carries 110.9 MW.](figures/13-outage-flow.svg "Circuit 2 picks up what circuit 1 carried.")

### The power that has to pass

You can find the total without a power flow. SUBA has no load and no other line, so everything that UNIT_1 makes goes through the two circuits. UNIT_1 is at the slack bus and covers what is missing:

$$ P_\text{UNIT 1} = P_\text{loads} - P_\text{NORTH GEN} - P_\text{PV BESS 1} + P_\text{losses} \tag{1} $$

The loads are 160, 90, and 70 MW, together 320 MW. The other sources make 150 and 60 MW. Without losses, that leaves 320 − 210 = 110 MW. An outage of circuit 1 changes neither the loads nor the dispatch, so the same 110 MW has to arrive. Before the outage, the two equal circuits share it, 55 MW each. After it, circuit 2 carries all 110 MW.

Vail finds 55.2 MW before and 110.9 MW after. The difference is the losses, and a little less load at SUBB_138, where part of the load falls with the voltage.

### The loading, the angle, and the losses

**Loading.** Circuit 2 has a rating of 150 MVA. With 110 MW, its loading is at least 110 / 150 = 73.3%. Vail finds 74.4%, because it counts reactive power and losses as well.

**Angle.** The power through a reactance is $P = V_2 V_3 \sin\delta / X$. With voltages near 1.0, the angle across a circuit is as follows:

$$ \delta \approx P X = 1.10 \times 0.08 = 0.088\ \text{rad} = 5.0\degree \tag{2} $$

With both circuits in service, the reactance is half of that and so is the angle, 2.5°. Vail finds 5.02° and 2.48°. The angle doubles at every outage like this, which is how you recognize a weak connection.

**Losses.** The current in per unit is the MVA divided by the voltage. Before the outage, each circuit has 0.559 / 1.004 = 0.557 pu, so both together lose the following:

$$ 2 \times 0.012 \times 0.557^2 \times 100\ \text{MVA} = 0.74\ \text{MW} \tag{3} $$

After the outage, one circuit has 1.115 / 1.007 = 1.107 pu and loses 0.012 × 1.107² × 100 = 1.47 MW. Twice the current in half as many circuits gives twice the losses. The increase is 0.73 MW. Vail has 1.76 MW in the whole network before and 2.52 MW after, 0.76 MW more. The remaining 0.03 MW is from the other branches, where the reactive flow changes.

### The same outage at a higher load

With the loads at 120%, equation (13.1) gives 384 − 210 = 174 MW without losses. With both circuits, that is 87 MW each. With circuit 1 out, it is 174 / 150 = 116% of the rating, so you expect an overload before you solve anything. Vail finds 117.1%.

The transformer GSU_T1 carries the same 174 MW in both states. At 99.3% of its 180 MVA, it has almost no reserve, even with nothing out. This is something that a list of outages at normal load doesn't show.

The following output has the whole study.

<!-- output: ch13_contingencies.py -->
```output
Contingency                losses   lowest  loading
Normal                       1.76   0.9881    63.1%  GSU_T1
LINE_2_3_CKT1 out            2.52   0.9863    74.4%  LINE_2_3_CKT2
LINE_2_3_CKT2 out            2.52   0.9863    74.4%  LINE_2_3_CKT1
LINE_4_5_230 out           Not connected to the swing bus: 5 NORTH_230.
SOLAR_TIE_6_3 out          Not connected to the swing bus: 6 SOLAR_138.
Summer peak                  3.18   0.9832    99.3%  GSU_T1
Summer peak, line 1 out      5.16   0.9705   117.1%  LINE_2_3_CKT2, overloaded

Circuit 2, MW:     hand 55.0 and 110.0, Vail 55.2 and 110.9
Angle, degrees:    hand 2.52 and 5.04, Vail 2.48 and 5.02
Losses, MW:        hand 0.73 more, Vail 0.76 more

What a setting does to a scaled load:
  load at SUBB_138 189.9 MW at 0.9842 pu
  load at SUBB_138 197.6 MW at 0.9830 pu

After accepting, with 200 MW in the base model:
  Normal
    Lowest voltage was 0.9881 pu at bus 4 SUBB_230 and is now 0.9871 pu at bus 4 SUBB_230.
    Highest loading was 63.1% on GSU_T1 and is now 85.5% on GSU_T1.
    Losses were 1.76 MW and are now 2.61 MW.
  LINE_2_3_CKT1 out
    Lowest voltage was 0.9863 pu at bus 4 SUBB_230 and is now 0.9843 pu at bus 3 SUBB_138.
    Highest loading was 74.4% on LINE_2_3_CKT2 and is now 101.2% on LINE_2_3_CKT2.
    Losses were 2.52 MW and are now 4.03 MW.
```

The fourth and fifth rows are the two outages that split the network. The last lines show the order of changes from [How a case is applied](#apply), and what happens after a change of the base model, which is the next topic.

## Accepted results {#accepted}

A study is rarely finished once. The network changes, a rating is corrected, a load is added, and you want to know which of your forty contingencies that affects. To answer it, Vail has to remember what the results were.

**Accepting** stores a few numbers with the contingency: whether it converged, the losses, the lowest and highest voltage with their buses, and the highest loading with its branch. After every change of the model, Vail solves the contingencies again and compares.

The following figure shows the states of a contingency.

![A contingency is new until you accept it. After a change of the model, it stays accepted if the numbers are the same, and is marked changed if they differ.](figures/13-accept.svg "The life of a result.")

### When a difference counts

Numbers from a solver are never the same to the last digit. A difference counts only if it's larger than in the following table.

| Number | Counts if it changes by more than |
|---|---|
| Lowest or highest voltage | 0.0005 pu |
| Highest loading | 0.1 percentage points |
| Losses | 0.01 MW, or 0.1% of the accepted losses if that is more |
| Solution | a solution that appears or disappears |

The code for the losses shows the pattern. Each line of text is complete, so you can read it without looking anything up:

```cpp src/study/results.cpp
if (std::abs(was.loss_mw - now.loss_mw) > std::max(0.01, 0.001 * std::abs(was.loss_mw))) {
    out.push_back("Losses were " + text(was.loss_mw, 2) + " MW and are now " +
                  text(now.loss_mw, 2) + " MW.");
}
```

In the output above, the load at SUBB_138 was raised from 160 to 200 MW after accepting. The outage of circuit 1 then says that its highest loading went from 74.4% to 101.2%. You see at once that this change turned a good contingency into an overload.

### When to accept

A contingency that you make yourself in the dialog is accepted right away, and so is **Normal**. You made it on purpose, so there is nothing to review. Contingencies from **Add Outages** stay **New** until you choose **Accept Results**, because you haven't seen their results yet.

> **Important:** Accepting isn't approval. A contingency with an overload stays red after you accept it. Accepting only sets the mark from which Vail measures changes.

> **Tip:** Accept the results of a study before you change the model, and not after. Otherwise the comparison starts from the changed state, and the effect of the change is lost.

Coordination studies work the same way, with the margin of a pair in place of voltages and loadings. [What an accepted result does](12-coordination.md) describes the details.

## Show a case on the diagram {#show}

To see a contingency on the one-line diagram, double-click it, or select it and choose **Show**. A band above the diagram then has its name and its conditions, and **Back to Base Model** ends it. The following picture shows a fault case in which GSU_T1 is out of service.

![Part of the diagram with GSU_T1 out of service. The transformer is gray and dashed, and fault currents flow through both circuits.](images/13-conditions.png "GSU_T1 is out in this case, so it is gray and dashed. The currents are those of the changed network.")

Everything on the diagram belongs to the case that is shown: the flows, the voltages, the currents of a fault, and which equipment is in service. Vail keeps the changed copy of the network for as long as the case is open, and draws from that copy.

Taking equipment out of service has a different meaning while a contingency is open. The menu item has the name of the contingency in it, such as **Take Out in "Summer peak"**, and the change goes into that contingency. The base model stays as it is. Cases that the search for worst cases found can't be edited this way. To change one, make a case of your own.

> **Caution:** Other edits still change the base model, even while a case is open. An impedance that you correct in **Properties** is corrected for all cases.

## Many cases at once {#threads}

Contingencies don't depend on each other, so a computer with sixteen cores can solve sixteen at the same time. Vail uses one small function for this everywhere: for contingencies, for faults along a line, and for the search for worst cases. The following code is its core:

```cpp include/vail/core/parallel.hpp
std::atomic<std::size_t> next{0};
// ...
const auto work = [&] {
    for (std::size_t i = next++; i < count && !stop; i = next++) {
        try {
            f(i);
        } catch (...) {
            if (!stop.exchange(true)) failed = std::current_exception();
        }
    }
};
```

All threads run `work`. `next` is a counter that only one thread at a time can raise, so each number is handed out once. A thread that finishes early takes the next number. No thread waits for a slow case, and the order of the results doesn't depend on which thread was faster, because each result has its own place in the list.

The following figure shows four threads at work.

![Four threads take contingencies from a shared counter. A thread that finishes early takes the next one.](figures/13-threads.svg "Work goes to whichever thread is free.")

If a case fails with an error, the others stop, and the error goes to the caller. A contingency without a solution isn't such an error. It is a result like any other.

In the program, all of this runs in the background. After an edit, Vail waits for 150 ms without another edit before it starts, so typing a number doesn't start a calculation for each digit. If you edit again during a calculation, Vail stops it and starts over, because its answer is no longer needed.

## Do the same in Python {#python}

Scripts use the same cases and the same functions. The following script makes a study with outages of all lines, and prints what isn't good:

```python
import vail

study = vail.sample("6-bus")
peak = study.case_studies.add("Summer peak", type="power flow")
peak.add("All in service", load_scale=1.2)
for line in study.lines:
    peak.add(f"{line.name} out", load_scale=1.2, outages=[line])
for result in peak.results():
    if not result.good:
        why = result.problem or f"{result.loading_pct:.1f}% on {result.loaded}"
        print(result.contingency.name, why)
peak.accept()
```

For a single question, you don't need a study. `study.power_flow(load_scale=1.2, outages=[line])` solves it and stores nothing. [Python](16-python.md) describes all arguments.

## Check the numbers yourself {#check}

The script of the worked example also accepts the results, changes a load, and prints the differences. To run it from the repository folder, use the following command:

```powershell
python docs/guide/examples/ch13_contingencies.py
```

> **Try it:** Change the rating of circuit 2 to 120 MVA in the base model and look at all contingencies again. No flow changes, but the loading of circuit 2 does. The outage of circuit 1 goes to 93%, and the one at summer peak to 146%.

## Where to find it in the code {#code}

The following table lists the files of this chapter.

| File | What it holds |
|---|---|
| `include/vail/study/cases.hpp` | what cases, studies, and contingencies store |
| `src/study/run.cpp` | applying a case, and solving it |
| `src/study/results.cpp` | results of studies, accepting, and differences |
| `src/study/building.cpp` | adding outages, duplicating, and free names |
| `include/vail/core/parallel.hpp` | running many jobs on all cores |
| `src/app/cases.cpp` | the **Studies** panel |
| `src/app/case_dialogs.cpp` | the dialogs of cases, studies, and **Add Outages** |
| `src/app/study_results.cpp` | the results window, and the calculation in the background |
| `src/app/main_window_cases.cpp` | showing a case on the diagram |

## What to remember

- There is one base model. A case is a list of changes, and Vail applies it to a copy.
- Scales come first, then service, then settings. A value that you set is never scaled.
- A power flow study holds the solver settings, and its contingencies hold the changes.
- An accepted result is a mark to compare with. **Changed** tells you which contingencies a change of the model affects.
- An outage doesn't change how much power has to pass. Work out that total first.

Next, [Study files](14-study-files.md) shows how the model, the cases, and the accepted results are saved.
