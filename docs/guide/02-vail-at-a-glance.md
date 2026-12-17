# Vail at a glance

Before you look at any part closely, it helps to see how the parts fit together. This chapter describes what Vail does, how the program
is divided, and what happens between a click on the diagram and the result on the screen.

> **In this chapter:** You learn the following:
>
> - What studies Vail can do, and what each one answers.
> - Why the calculations are separate from the window.
> - Which folder holds what.
> - Which few design rules explain most of the code.

## What Vail does

An electric utility asks a small number of questions again and again. The following table lists them with the study that answers each one.

| Question | Study | Chapter |
| --- | --- | --- |
| What are the voltages and flows? Is anything overloaded? | Power flow | [8](08-power-flow.md) |
| What if a line or transformer is out? | Power flow study with contingencies | [13](13-cases-and-studies.md) |
| How much current flows in a fault? Can the breaker interrupt it? | Short circuit | [9](09-short-circuit.md) |
| Does this relay see the fault, and when does it trip? | Relay response | [10](10-relays-and-overcurrent.md), [11](11-distance-and-pilot.md) |
| Does the right relay trip first, whatever is out of service? | Coordination study | [12](12-coordination.md) |

All of them work on one model of the network. If you change the impedance of a line, every study sees the change. In many companies, power flow and
protection use separate programs with separate data, and keeping the two in step is work of its own.

## Parts of the program {#architecture}

The following figure shows the parts. Each box uses only what is below it.

![Four programs on top use one core library. Inside it, studies use power flow, short circuit, and protection, which use the sparse solver and the network model.](figures/02-layers.svg "The application, the scripts, the command line, and the C interface share one core")

The core library, `vail_core`, holds all of the engineering. It's written in C++20 and doesn't know about windows, mice, or Python. Four programs
sit on top of it:

- **vail_studio** is the desktop application. It's built with Qt, a library for windows, buttons, and drawing.
- **The `vail` module** gives Python scripts access to the same functions, inside the application or without it.
- **vail_cli** runs studies from a command line.
- **vail_c_api** is a library with a C interface, for other programs.

> **Key idea:** The window contains no engineering, and the core contains no window. A fault current comes from the same function whether you click on
> the diagram, run a script, or run a test. That's why a test of the core says something about what you see on the screen.

Inside the core, the parts depend on each other in one direction:

1. The *network model* is plain data: lists of buses, lines, relays, and so on.
2. The *sparse solver* solves the equations that come out of the model.
3. *Power flow*, *short circuit*, and *protection* are the three kinds of calculation.
4. *Studies* run many calculations under different conditions, and look for the worst result.
5. *Versions and files* save a study, keep its history, compare and merge versions, and check issued studies. They use all of the parts above, and the figure leaves them out.

## From a click to a result

Suppose you choose the fault tool and click on a line. The following figure shows what happens, and the text after it explains the steps.

![Eight steps in a row, from the click through the solver and the relays to the updated panels.](figures/02-click.svg "From a click with the fault tool to the result")

1. The diagram works out which line is under the pointer, and how far along it you clicked.
2. It sends a *signal* with that information. The diagram doesn't know who listens, and it doesn't calculate anything.
3. The main window receives the signal. It takes a copy of the network, and applies the conditions of the open case, such as a line that is out of service.
4. The solver puts a temporary bus at the fault. It builds the matrices for positive, negative, and zero sequence.
5. It solves the three networks, and joins them according to the type of fault.
6. From the result, it finds the currents and voltages everywhere: in each line end, transformer winding, neutral, and bus.
7. Each relay receives the currents and voltages at its own place. Its elements decide whether they operate, and after what time.
8. The window hands the results to everything that shows them: the diagram, the **Fault** panel, the relay list, and the plots.

On the sample network, all of this takes less than a thousandth of a second, so the result appears to be instant. That is why you can drag a fault along a line
and watch the values change.

## Where things are

The following figure shows the folders of the repository.

![The folders include, src, python, tests, docs, third_party, and build, with a short description of each.](figures/02-folders.svg "Folders of the repository")

Inside `src/`, each folder is one part of the program. The following table gives the size of each, so you can see where the work is. The declarations in
`include/` add about 4,300 lines.

| Folder | Lines | What it holds |
| --- | ---: | --- |
| `src/core` | 570 | The network model and its equations |
| `src/compute` | 1,200 | Sparse matrices and the graphics processor backend |
| `src/powerflow` | 700 | Power flow |
| `src/shortcircuit` | 1,320 | Faults and breaker duty |
| `src/protection` | 1,970 | Relay elements, pairs, and damage curves |
| `src/study` | 2,450 | Cases, worst-case search, coverage, and trip times |
| `src/edit` | 1,500 | Changes to a study, and routing of the diagram |
| `src/project` | 3,630 | Saving, history, comparison, review, and issued studies |
| `src/io` | 2,930 | The text of a study, compression, import, and export |
| `src/app` | 22,930 | The desktop application |
| `src/python`, `python/vail` | 11,110 | The Python module |
| `src/c_api`, `src/cli` | 800 | Interfaces for other programs |
| `tests` | 10,260 | Automatic checks in C++; Python has its own |

The application is the largest part by far. That's normal for a program with a window: one page of equations can need ten pages of code to show the result
well. The [source map](C-source-map.md) lists every file.

## Design rules

A few rules explain why the code looks the way it does. When you know them, you can often guess how a part works before you open it.

### One owner for the data

In the application, one object holds the study: the `Document`. Panels read from it, and none of them changes it. A panel that wants a change says so, and the window
hands a complete new study to the document. The document stores the old one for undo. [The desktop application](15-desktop-app.md) shows this in detail.

### Studies work on copies

A contingency takes a line out of service. A fault on a line splits the line in two. Neither touches your model. Each calculation gets a copy, changes it, and throws it away.
That makes it safe to run many calculations at the same time, one on each processor core.

### No invented data

If a value is missing, Vail says so. A line without a zero-sequence impedance stops a ground fault study with a message that names the line. Vail doesn't fill in a typical
value, because you couldn't tell it from real data afterward.

### The same calculation everywhere

The window, the scripts, and the tests call the same functions. There is no quick version for the screen and careful version for the report.

### Results name their conditions

A fault current without its conditions is worth little. Results carry the conditions that they were calculated with: what was out of service, the voltage before the fault, and whether
inverters took part.

## What Vail is compared with

Vail covers much of the ground of two established programs: a short circuit and protection program such as ASPEN OneLiner, and a power flow program. Some ideas in Vail, such as line-end
faults and stepped events, will look familiar if you know them. Vail can exchange data with other programs through files, and
[Study files and exchange formats](14-study-files.md) describes which.

Vail is young. It has been checked against formulas, published test systems, and its own independent calculations, as each chapter shows. It hasn't been compared with a commercial program
on a large real network.

> **Important:** Before you use a result to set a relay or rate a breaker on a real system, confirm it with a second method.
> [Limits and assumptions](19-limits.md) lists what to look out for.

## What to remember

- One core does all the engineering. The window, the scripts, and the tools sit on top of it.
- Data flows in one direction: model, matrices, solution, relays, screen.
- Calculations work on copies, so a study never changes your model.

Next, [A guided tour](03-guided-tour.md) takes you through the application with the sample network.
