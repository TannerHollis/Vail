# About this guide

Vail is a desktop program for studies of electric power systems. You draw a network, and Vail calculates how power flows through it,
what happens when something fails, and whether the relays clear the fault in the right order. This guide explains how all of that works,
from the equations to the lines of code.

> **In this chapter:** You learn the following:
>
> - Who the guide is for, and what it assumes.
> - Which chapters to read for what you want to do.
> - How to run the examples next to the text.

## Who this guide is for

The guide is for an engineer who wants to understand Vail completely: to trust its results, to explain them to someone else, and to
decide what to change.

You need the basics of three-phase power: phasors, complex impedance, and what a transformer does. You don't need to know how to program.
The code excerpts come with an explanation, and you can skip them without losing the thread. If you do program, they show where to look.

## How the guide is organized

The chapters build on each other, and the following table shows what each part covers.

| Part | Chapters | What you get from it |
| --- | --- | --- |
| I: Get oriented | 1 to 3 | What Vail consists of, and a tour of the application |
| II: Power system foundations | 4 to 6 | Per unit, symmetrical components, and the network as a matrix |
| III: How the solvers work | 7 to 9 | Solving large systems, power flow, and short circuit |
| IV: Protection | 10 to 12 | Relays, distance zones, and coordination |
| V: Studies and files | 13 and 14 | Cases, contingencies, and the file format |
| VI: The application | 15 to 17 | The window, Python scripting, and building and extending Vail |
| VII: Put it together | 18 and 19 | One complete study by hand, and what Vail can't do |
| Appendixes | A to F | Formulas, scripting reference, source files, shortcuts, terms, and sources |

### Reading paths

If you have limited time, choose one of the following paths:

- **The whole idea in one sitting.** Read chapters [2](02-vail-at-a-glance.md), [3](03-guided-tour.md), and
  [18](18-full-walkthrough.md). Then follow the links from chapter 18 into whatever you want to understand better.
- **Trust the numbers.** Read chapters [4](04-per-unit.md) to [9](09-short-circuit.md) in order, and work through the boxes with examples.
- **Protection work.** Read chapters [5](05-symmetrical-components.md), [10](10-relays-and-overcurrent.md),
  [11](11-distance-and-pilot.md), and [12](12-coordination.md).
- **Change the program.** Read chapters [2](02-vail-at-a-glance.md), [15](15-desktop-app.md), and
  [17](17-build-test-extend.md), and keep the [source map](C-source-map.md) at hand.

To check a method against the literature, see [Sources](F-sources.md). Whichever path you take, read [Limits and assumptions](19-limits.md) before you rely on a result for a real system.

## Conventions

The guide uses the following styles:

| Style | Meaning | Example |
| --- | --- | --- |
| **Bold** | Text in the user interface | Click **Solve Power Flow**. |
| `Code` | Names of fields, functions, files, and equipment | `x1_pu`, `network.cpp`, `LINE_2_3_CKT1` |
| *Italic* | A term where it's defined | The *slack bus* balances the network. |
| Keys | Press them together | **Ctrl+Z** |

Formulas use $j$ for the imaginary unit, as is usual in electrical engineering. A value like $3811 \angle -88\degree$ is a phasor with a size and an
angle. Important formulas have a number, and the text refers to it: equation (9.3) is the third one in chapter 9. All of them appear again in
[Formulas](A-formulas.md).

Colored boxes mark text with a special role. The following ones appear most:

> **Key idea:** One thought that the rest of a chapter depends on.

> **Try it:** Something to do in Vail while you read.

> **Limitation:** Something that Vail doesn't do, or does approximately.

Green frames hold worked examples. Each one goes through a calculation by hand, with the numbers in between, and ends with the value that Vail
gives.

## The sample network

Almost every example uses the same network, so the numbers become familiar. It has six buses at three voltage levels, two generators, a solar
plant with an inverter, and two parallel lines with relays at both ends. The following figure shows it.

![One-line diagram of the sample network with six buses, two parallel lines, two transformers, two generators, and an inverter.](figures/01-sample.svg "The sample network")

To open it, start Vail, and choose **File > Open Sample > 6-Bus Protection System**. The following tables list its data, in per unit on
100 MVA.

| Line | From | To | $Z_1$ | $Z_0$ | $B_1$ | Miles |
| --- | --- | --- | --- | --- | --- | ---: |
| `LINE_2_3_CKT1` | 2 | 3 | $0.012 + j0.08$ | $0.036 + j0.24$ | 0.02 | 25 |
| `LINE_2_3_CKT2` | 2 | 3 | $0.012 + j0.08$ | $0.036 + j0.24$ | 0.02 | 25 |
| `LINE_4_5_230` | 4 | 5 | $0.008 + j0.06$ | $0.024 + j0.18$ | 0.04 | 35 |
| `SOLAR_TIE_6_3` | 6 | 3 | $0.005 + j0.035$ | $0.015 + j0.105$ | 0.008 | 8 |

The two parallel lines have a zero-sequence mutual impedance of $0.018 + j0.14$.

| Transformer | Buses | Connection | $Z_1$ | $Z_0$ |
| --- | --- | --- | --- | --- |
| `GSU_T1` | 2 (138 kV) and 1 (13.8 kV) | Grounded wye and delta | $0.002 + j0.065$ | $0.002 + j0.065$ |
| `AUTO_T2` | 4 (230 kV) and 3 (138 kV) | Autotransformer with buried delta | $0.0015 + j0.05$ | $0.0015 + j0.045$, delta $0.003 + j0.12$ |

| Source or load | Bus | Data |
| --- | ---: | --- |
| `UNIT_1` | 1 | Generator, 120 MW, $X''_d = X_2 = 0.12$, $X_0 = 0.05$, neutral $j0.01$ |
| `NORTH_GEN` | 5 | Generator, 150 MW, $X''_d = X_2 = 0.10$, $X_0 = 0.04$, solidly grounded |
| `PV_BESS_1` | 6 | Inverter, 60 MW, rated 75 MVA, at most 1.2 times rated current |
| `LOAD_SUBB_138` | 3 | 160 MW and 55 Mvar, half of it at constant power |
| `LOAD_SUBB_230` | 4 | 90 MW and 30 Mvar |
| `LOAD_NORTH_230` | 5 | 70 MW and 20 Mvar |
| `CAP_SUBB_138` | 3 | Capacitor, 25 Mvar |

Each end of the two parallel lines has a relay with the same settings. They have a first distance zone at 80% of the line without delay, and a second
zone at 125% after 0.30 seconds. They also have directional overcurrent elements for phases (67P) and ground (67N). The relays are named `RG1_SUBA_L1`,
`RG2_SUBB_L1`, `RG3_SUBA_L2`, and `RG4_SUBB_L2`.

## Run the examples {#run-the-examples}

The scripts of the worked examples are in `docs/guide/examples/`. Each one prints values worked out step by step next to those that Vail
calculates. You can run them in two ways.

### In the application

To run an example in the application, follow these steps:

1. Start Vail, and show the script editor with the last button in the toolbar.
2. Choose **Script > Open Script**, and select a file from `docs/guide/examples/`.
3. Press **Ctrl+Enter**.

The result appears in the **Output** panel. The examples open their own copy of the sample network, so they don't change the study in your window.

### From a terminal

To run an example from a terminal, tell Python where the `vail` package is, and then start the script. Run the commands from the
top of the repository. In PowerShell:

```powershell
$env:PYTHONPATH = "build/Release/python"
python docs/guide/examples/ch04_per_unit.py
```

In a terminal on macOS or Linux:

```shell
export PYTHONPATH="build/Release/python"
python3 docs/guide/examples/ch04_per_unit.py
```

The other chapters write `python` for both.

You need Python 3.10 or later. A few examples also use `numpy` or `matplotlib`.

> **Tip:** Change a value in a script, and predict the result before you run it. You learn more from one wrong guess than from ten correct
> printouts.

## What to remember

- Chapters 4 to 9 are the theory, 10 to 13 the application of it, and 14 to 17 the software around it.
- The sample network appears everywhere. Keep the tables in this chapter at hand.
- Every number in a green frame can be checked with a script.

Next, [Vail at a glance](02-vail-at-a-glance.md) shows the parts of the program, and how they work together.
