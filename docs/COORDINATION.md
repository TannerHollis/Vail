# Coordination viewer

A panel beside the diagram for setting relays and seeing whether they work together. It follows the open study and the
fault on screen: place or move a fault, and every time in the panel is for that fault.

## How it is put together

| Part | Where | What it does |
| --- | --- | --- |
| Calculations | `vale/protection/coordination.hpp` | Operating times, points of a curve, outline of a zone, check of relay pairs. No Qt |
| Changes | `vale/edit/relay_edit.hpp` | Starting values, checks, deleting, changing units. Used by the panel and by scripts. No Qt |
| Curves | `src/app/curve_plot` | Time-current curves on log-log axes. Draws, measures and drags; stores nothing |
| Reach | `src/app/reach_plot` | Distance zones and the fault on the R-X plane |
| Panel | `src/app/coordination_panel` | List of relays, settings, and the Curves, Reach, This Fault and Pairs pages |

Rules:

- **One way to change a setting.** Dragging a curve and typing a number both end in `Document::commit`, so both can be undone.
- **Changing a relay keeps results.** Relay settings do not affect a power flow or fault, so `Change::Relays` leaves them on screen.
- **Times come from the solver, not from the picture.** The engine uses each relay's own current, its direction and its CT.
  A curve alone cannot show infeed, or a relay that looks the other way.
- **No made-up settings.** A new relay starts with an empty CT ratio and a new element with an empty pickup. The panel says what is missing.
  What the model knows is filled in: bus voltage, line angle and zero-sequence compensation.

## Reading the curves

- Currents are primary amps. With relays at several voltages, each current is multiplied by the ratio of its own
  voltage to the one chosen in the toolbar.
- A dot marks each relay's own current and time for the fault on screen. Relays rarely see the same current, so the dots need not line up.
- Times are relay times, without the breaker. The margin between two relays therefore has to cover breaker time, overtravel and error.

## Curves

Time dial multiplies the whole equation. The IEEE equations (C37.112) and the US equations U1 to U5 give the same shape
on different dial scales, so take the family the relay's manual uses.

The two fuse curves are approximations from before the rewrite. For a real fuse, choose "Table of points" and enter the
manufacturer's curve.

An older study can contain "long-time inverse (IEEE)". It has always been calculated as the US inverse curve CO8, and is now
named that way. It is no longer offered, and its times have not changed.

## Pair check

For each relay on a line, faults are placed at 10, 50 and 90 % of the line, three-phase and one phase to ground. A backup is
any relay on another line or transformer that looks towards the primary relay's bus. Each pair gets one of these:

- **Short**: the backup is less than the required margin behind the primary, or ahead of it.
- **Primary does not operate**.
- **Backup does not operate**, although it carries current towards the fault. The settings leave a gap,
  or the relay is not finished, for example without a CT ratio.
- **Good**.
- **Backup not involved**: it does not operate, and does not feed the fault either. Its settings are not at
  fault, but another relay has to back up this one.

Clicking a row puts that fault on the diagram and shows the curves of both relays.

## Later

- Damage curves of transformers and conductors.
- Dragging the reach of a zone.
- The sequence of trips after a fault, step by step. The engine has this already, but it opens breakers on lines only.
- Reclosers, fuses as devices of their own, and a library of manufacturers' curves.
