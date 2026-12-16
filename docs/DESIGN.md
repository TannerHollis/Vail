# Vale desktop design

How the Vale window is put together, and why. The structure follows LogicElementsUI, so the two programs feel related.

## Taken from LogicElementsUI

| LogicElementsUI | Vale |
| --- | --- |
| Icon-only toolbar, 18 px, in short groups, with the name and shortcut in the tooltip | The same. Equipment icons are the one-line symbols themselves |
| One colour for icons; colour only where it means something (green Run) | The same. Green solves, red places a fault |
| Catalog on the left, canvas in the middle, tabbed inspector on the right, log along the bottom | Equipment list, diagram, inspector (Properties, Fault), findings and tables along the bottom |
| "Layer" box on the toolbar changes what the canvas shows | "Show" box picks the phase or sequence quantity written on the diagram |
| Theme presets built from a small set of named colours, with one generated stylesheet | The same. `Theme` in `src/app/theme.hpp`; Dark, Slate Blue, Nordic Frost and Light use its values |
| Panels can be moved, floated, closed and restored from View | View > Panels, plus Reset Layout |
| Number boxes without step arrows | The same |
| Small live curve plots beside the settings they come from | Coordination window: curves and settings side by side, each changes the other |
| Two cursors that read out the difference between them | Coordination window: two time cursors on the curves |

## Rules

- **Nothing in code names a colour** outside `theme.cpp`. Symbols and text on the diagram use `DiagramColors`.
- **PDF export always prints in the light diagram colours**, whatever theme is on screen.
- **Icons** are 24-unit outlines with one 1.6-unit stroke in `currentColor`, tinted when they are loaded.
- **The app icon** is one line that dips and recovers: a V, a valley, and the voltage sag of a fault.
- **Every toolbar button is also in a menu.**
- **Work that deserves its own monitor gets its own window.** Coordination and power flow studies are ordinary desktop windows, with
  a taskbar button and no tie to the main window. Everything else is a panel of the main window.
- **Panels show and edit; they do not calculate.** Studies live in `vale_core`, which has no Qt in it.

## Two views of one model

Small handles sit at the top of the vertical scroll bar and the left of the horizontal one. Pulling one opens a second
view of the same diagram. Both views share one scene, so selection, edits and results always agree; each has its own
position and zoom. Commands such as Zoom to Fit and Find Bus act on the active view, which has the coloured top edge.
Push the divider to an edge, or double-click it, to go back to one view.

## Fault studies

The fault tool takes a click on a bus, or anywhere along a line. Changing any setting solves again at once, and currents
and voltages are written on the diagram. Currents are those leaving each bus.

## Coordination viewer

Relays are set in the main window's Relays panel. Study > Relay Coordination (F7) opens their charts and the coordination study in a
window of its own. Both stay linked to the diagram and to the current fault.
[COORDINATION.md](COORDINATION.md) explains how it works.

- time-current curves on log-log axes for any set of relays, in primary amps at a chosen voltage;
- the present fault drawn on the curves, with each relay's operating time and the margin between pairs;
- pickup and time dial changed by dragging a curve, through the same undo as everything else;
- an R-X view of distance zones with the apparent impedance of the fault;
- a list of everything that operates for the present fault, fastest first;
- a table of primary and backup pairs, worst first, where a click shows that fault.

## Python scripting

Planned separately in [SCRIPTING.md](SCRIPTING.md).
