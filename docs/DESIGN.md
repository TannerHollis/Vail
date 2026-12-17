# Vail desktop design

For a complete explanation with examples, see the [guide](guide/README.md).

How the Vail window is put together, and why. The structure follows LogicElementsUI, so the two programs feel related.

## Taken from LogicElementsUI

| LogicElementsUI | Vail |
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
- **The app icon** is a bold white serif V with a slate (`#5b6b80`) 3D side and a soft shadow, so it shows on light and dark. The background is transparent. It is drawn as shapes, not with a font, and `vail.svg` and `vail.ico` have to match. The shadow is tighter in the small sizes of the `.ico`.
- **Every toolbar button is also in a menu.**
- **Work that deserves its own monitor gets its own window.** Coordination and power flow studies are ordinary desktop windows, with
  a taskbar button and no tie to the main window. Everything else is a panel of the main window.
- **Panels show and edit; they do not calculate.** Studies live in `vail_core`, which has no Qt in it.

## Drawing

- Each tool has a letter key. Inverter is V, and Grounding Bank is Z.
- **R turns what is about to be placed**: a bus from upright to flat, and other equipment to the other side of its bus. The preview shows
  it before the click. With equipment selected, R turns that instead.

## Two views of one model

Small handles sit at the top of the vertical scroll bar and the left of the horizontal one. Pulling one opens a second
view of the same diagram. Both views share one scene, so selection, edits and results always agree; each has its own
position and zoom. Commands such as Zoom to Fit and Find Bus act on the active view, which has the coloured top edge.
Push the divider to an edge, or double-click it, to go back to one view.

## Fault studies

The fault tool takes a click on a bus, or anywhere along a line. Changing any setting solves again at once, and currents
and voltages are written on the diagram. Currents are those leaving each bus.
A small arrow next to each shows which way it flows to the fault. A phasor has no direction of its own, so the arrow compares it with the
current into the fault: ground and sequence currents with their own, and phase currents with all three sequences together, which also
works for a phase that is not faulted. There is no arrow where the two are about 90° apart, or where the current is zero.

**Out of service.** What is out of service is dimmed, dashed and drawn apart from its buses, and a breaker that is open is a hollow
square. That goes for the base model, for the outages of the case on screen, and for the one end of a line that has opened for a
fault. I switches the selected equipment in or out of service: in the open contingency or pair case, or else in the base model.

## Files and versions

Nobody has to learn version control. Open, Save, Save As, Export, and Issue do it all: each save is a version, a copy can be brought back into the
study that it came from, and an export or an issued study never changes. Files are compressed and end in `.vail`. [PROJECTS.md](PROJECTS.md)
explains the rules and the reasons.

- **The window asks only when it matters.** A newer version of the file shows as a button in the status bar. A question comes only if you save over it.
- **Compare, review, history, and issued results are panels** along the bottom. They stay hidden until there is something to show.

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
