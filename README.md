<div align="center">

<img src="src/app/resources/icons/vail.svg" alt="" width="120">

# Vail

**Draw the network. Place a fault. See which relay trips first.**

Power flow, short circuit, and relay coordination for Windows, macOS, and Linux, with Python built in.

**[Read the guide online](https://tannerhollis.github.io/Vail/)** &nbsp;·&nbsp; [Guide (PDF)](docs/guide/Vail-Guide.pdf) &nbsp;·&nbsp; [Get started](#get-started)

<br>

<a href="docs/guide/Vail-Guide.pdf">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="docs/images/window-dark.png">
    <img src="docs/images/window-light.png" alt="The Vail window with a ground fault on a line. Currents and voltages are written on the one-line diagram. Opens the guide.">
  </picture>
</a>

</div>

## See the answer on the diagram

Click a bus, or anywhere along a line, and Vail solves the fault at once. Currents, voltages, and directions appear where they belong. Change the type, the place, or the resistance, and the diagram follows.

## Coordinate relays with everything in view

<table>
  <tr>
    <td width="50%" valign="top">
      <picture>
        <source media="(prefers-color-scheme: dark)" srcset="docs/images/curves-dark.png">
        <img src="docs/images/curves-light.png" alt="Time-current curves of two relay elements, with the damage curves of a transformer and a line.">
      </picture>
      <br><b>Curves and damage</b><br>
      Compare trip times with what a transformer or a line can stand.
    </td>
    <td width="50%" valign="top">
      <picture>
        <source media="(prefers-color-scheme: dark)" srcset="docs/images/reach-dark.png">
        <img src="docs/images/reach-light.png" alt="Two distance zones on an impedance plot, with the line and the measured fault.">
      </picture>
      <br><b>Distance zones</b><br>
      See what each zone covers, and what the relay measures.
    </td>
  </tr>
</table>

Vail can also search for the worst case of each relay pair, over fault types, places along the line, and outages.

## Ask bigger questions in Python

Move three types of fault along a line, and plot the result:

```python
import vail

study = vail.sample("6-bus")
line = study.lines["LINE_2_3_CKT1"]

sweep = study.sweep(line.points(range(5, 100, 5)), ["3LG", "1LG", "LL"])
print(sweep.highest.amps)
sweep.plot().figure.savefig("sweep.png")
```

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="docs/images/plot-dark.png">
  <img src="docs/images/plot-light.png" alt="Fault current along the line for three types of fault.">
</picture>

Write scripts in the built-in editor with completion, or run them without the window, as [chapter 17 of the guide](docs/guide/Vail-Guide.pdf) shows. Tables go to CSV and Excel.

## Never lose a version

- **Save as usual.** Each save keeps the earlier versions, so you can open, compare, or name any of them.
- **Work on the same study.** If a coworker saved first, Vail shows both sets of changes, and you choose what to keep.
- **Issue a study.** Keep it together with its results, and check it against a newer model later.

## Get started

You need a C++20 compiler (Visual Studio 2022 or later, GCC, or Clang), CMake 3.26, Qt 6.4 or later, and Python 3.10 or later. In the folder of the repository, run the following commands:

```shell
cmake -S . -B build
cmake --build build --config Release
./build/Release/vail_studio
```

Then choose **File > Open Sample > 6-Bus Protection System**, and follow the guided tour in [chapter 3 of the guide](docs/guide/Vail-Guide.pdf).

Vail is tested on Windows and Linux, and has not been tried on macOS yet. See [Known issues](docs/KNOWN_ISSUES.md#platforms).

If CMake can't find Qt, see "Build the program" in [chapter 17 of the guide](docs/guide/Vail-Guide.pdf).

## Learn more

To learn how Vail works and how to use it, read [the Vail guide (PDF)](docs/guide/Vail-Guide.pdf). The following table shows where to start:

| If you want to | Go to |
| --- | --- |
| Find your way around, and place your first fault | Chapter 3, A guided tour |
| Understand the equations and the solvers | Chapters 4 to 9, from Per unit to Short circuit |
| Set and coordinate relays | Chapters 10 to 12, from Relays and overcurrent elements to Coordination |
| Write scripts | Chapter 16, Python, and appendix B, Scripting reference |
| Build, test, or extend Vail | Chapter 17, Build, test, and extend Vail |
| Follow one complete study by hand | Chapter 18, A complete study, step by step |
| Know what Vail leaves out | Chapter 19, Limits and assumptions |

> [!IMPORTANT]
> Vail is at version 0.1 and hasn't been compared with a commercial short circuit program on a large real network. Before a result decides a setting or a rating, calculate it a second way, and read "Limits and assumptions", [chapter 19 of the guide](docs/guide/Vail-Guide.pdf).

## License

Vail is under the [GNU General Public License v3.0](LICENSE). Copyright 2026 TannerHollis. The packages in `third_party/` keep their own licenses.
