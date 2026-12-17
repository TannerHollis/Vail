# Coordination viewer

For a complete explanation with examples, see the [guide](guide/README.md).

Relays are set in the main window, in the Relays panel beside the diagram. Their charts are in the coordination window. Both
follow the fault on screen: place or move a fault, and every time is for that fault.

## How it is put together

| Part | Where | What it does |
| --- | --- | --- |
| Calculations | `vail/protection/coordination.hpp` | Operating times, points of a curve, outline of a zone. No Qt |
| Pairs | `vail/protection/pairs.hpp` | Which relays back each other up, and how they do. No Qt. See [COORDINATION_STUDY.md](COORDINATION_STUDY.md) |
| Changes | `vail/edit/relay_edit.hpp` | Starting values, checks, deleting, changing units. Used by the panel and by scripts. No Qt |
| Damage | `vail/protection/damage.hpp` | How long transformers and conductors withstand current. No Qt |
| Curves | `src/app/curve_plot` | Time-current curves on log-log axes. Draws, measures and drags; stores nothing |
| Breaker | `src/app/breaker_dialog` | A relay group: its breaker, its relays, and its pilot scheme |
| Reach | `src/app/reach_plot` | Distance zones and the fault on the R-X plane |
| Time by distance | `src/app/time_plot`, `vail/study/trip_times.hpp` | Trip times against where the fault is. The second has no Qt and solves the faults |
| Window | `src/app/study_window` | A window of its own, for another monitor or snapped beside the main one |
| Relays | `src/app/relays_panel` | In the main window: the relays, the small window with the settings of one, and its pairs |
| Charts | `src/app/coordination_panel` | In the coordination window: the Curves, Reach, Times and This Fault pages |
| Both | `src/app/relay_view.hpp` | What those two have in common: the study they follow and what each relay does in the fault on screen |
| Boxes of text | `src/app/plot_box.hpp` | Legends, readouts and the frame that the charts share |

Rules:

- **One way to change a setting.** Dragging a curve and typing a number both end in `Document::commit`, so both can be undone.
- **Changing a relay keeps results.** Relay settings do not affect a power flow or fault, so `Change::Relays` leaves them on screen.
- **Times come from the solver, not from the picture.** The engine uses each relay's own current, its direction and its CT.
  A curve alone cannot show infeed, or a relay that looks the other way.
- **CT and VT ratios belong to each element, not to the breaker.** Every overcurrent element, distance zone and differential
  element has its own, with its other settings (double-click it in the list). The breaker has only what all its relays share: the trip
  time, a name and the pilot scheme. Those are in a dialog, with its relays: double-click the mark on the diagram, or the relay group in the list.
  Files from before this had one ratio for each breaker, and open with that ratio on everything there.
- **No made-up settings.** A new element starts without a pickup, and the first one at a breaker without a CT ratio. An element added while
  another is selected starts with the ratios of that one. The panel says what is missing.
  What the model knows is filled in: bus voltage, line angle and zero-sequence compensation.

## Relays at a breaker

A breaker often has more than one relay: a primary and a backup, or an older one that is left in. In the list:

```
SUBA Line 2-3
  A   Primary, SEL-421
    Z1P   Z2P   67N
  B   Backup, GE L90
    Z1P   Z2P   51N
```

- **Add one** in the dialog of the relay group. The elements that were there before get a relay of their own first.
- **Or add one** with + > Relay in the list. The first one takes the elements that are already there; the next ones start empty. A breaker
  without any is fine: it has elements, and nobody has written down which relay they are in. Older files open that way.
- **Records.** Double-click a relay for its role, manufacturer, model, serial number, firmware, settings date and notes. Everything but the name
  is optional. None of it changes a result.
- **In service.** Clear it to take one relay out with everything in it, and see whether the other one still coordinates.
- **Names.** An element belongs to a relay by its name: `A.Z1P` is the Z1P of relay A, so both relays can have a Z1P. The list
  shows the short name. Charts, checks, scripts and the trip equation use the whole name. That is why the name of a relay can
  only have letters, digits and underscores.
- **Conditions stay within a relay.** An element can only be enabled by another one in the same relay. Moving an element
  (right-click > Move to Relay) therefore takes its conditions off.
- The pilot scheme and the trip equation are for the whole breaker, and can use the elements of all its relays.

`protection::RelayGroup` is the breaker and `protection::RelayDevice` one of its relays.

## Conditions

Every zone and overcurrent element can be **enabled by** one other zone or overcurrent element of the same relay. It then only
operates while that one picks up: a zone with a fault detector, or an overcurrent that a zone lets through (torque control).

- Pickup counts, not the trip. The delay of the element that enables adds nothing.
- The whole element counts, not phase by phase: any phase or loop of the one enables the other.
- An element can wait for one that waits for another, but not in a ring. One that enables has to be in use.
- Clear **Trips the breaker** for an element that only enables others, sends a pilot signal or is in the trip equation. It has a
  pickup, but no curve or delay, and is left out of the charts and of checks that compare times. Blocking pairs still have it.
- The list says "picks up" for such an element, and "held back" for one that sees the fault but is not enabled.
- Renaming an element follows its name everywhere: in conditions, the trip equation, and the ticks and cases of pairs. Deleting one
  leaves what it enabled without a condition, and says so.

## Reading the curves

- Currents are primary amps. With relays at several voltages, each current is multiplied by the ratio of its own
  voltage to the one chosen above the chart.
- A check from the study's tree draws only its two elements. The + button adds any other curve, and those of damage. On the Reach
  page it chooses which zones are drawn.
- The phase and ground zone with the same number share a color. Where they also have the same outline and delay, they are drawn as one.
- For a check between zones, the Reach page shows both from the backup: its own line first, then the primary's. The fault is where
  each relay measures it. With infeed the backup measures it farther away than it is, so the two points come apart.
- The path button on the Reach page draws a faint line through what the relay measures as the fault moves along its line, with a dot every
  10 %. It is the same fault under the same conditions, solved again at each place, so it shows what infeed and fault resistance do.
  Percents count from the relay, or from the near end of a line beyond. It follows the loops that are marked for the fault on screen. The
  line stops where the relay has less current than the zone needs, and breaks where that current turns around.
- Experimental: the button beside the blinders one draws such a check as the lines lie. The primary relay is at the origin, with its line and
  zone as usual. The backup's line runs up to the origin from behind at its own angle, its zone starts at the backup, and the fault it
  measures moves with it. A backup at the far end of the primary's own line, or on another line from the same bus, looks the other way, so
  its zone is turned by 180°. Each fault label gives what that relay itself measures. The button is grayed out when the two
  lines do not meet. Nothing is calculated differently.
- Double-click a curve for its settings.
- A dot marks each relay's own current and time for the fault on screen. Relays rarely see the same current, so the dots need not line up.
- Times are relay times, without the breaker. The margin between two relays therefore has to cover breaker time, overtravel and error.

## Time by distance

The Times page has the place of the fault along the bottom and the trip time up the side. Each relay is a line: zones are
steps, and overcurrents are slopes, so the two can be compared directly.

- **What moves.** The fault on screen moves along its line, with the same type, impedance and conditions. Without one, it is a
  bolted 3LG on the line of the relay. The dashed line is where the fault is now.
- **What is drawn.** After choosing a check in the study, its two elements. The list at the top also offers the first trip of every relay,
  and each element of one relay. The first trip includes pilot schemes. In a check, "any element" leaves them out, as in the study.
- **The way there.** The line of the backup comes first when it leads to the primary's line. Lines share the width by impedance, with at
  least a fifth each.
- **The least time.** For a check, a bar marks the place with the worst result, judged with the same rules as the study
  ([COORDINATION_STUDY.md](COORDINATION_STUDY.md)). Places with too little time are red. The study also tries outages, and an open far breaker;
  this page shows the conditions on screen only.
- **Places.** The fault is solved at 1 %, every 5 % and 99 %, then again and again halfway wherever something else trips, until the
  place is known to 0.2 %. Something that starts and stops between two neighboring places would be missed.
- Times are those of the relays, without the breaker. The time axis is logarithmic, as for curves, down to 0.01 s. Below
  that it is linear to zero, as zones without a delay trip at 0 s. The chart starts with up to 1000 seconds; turn the wheel for more.

## Curves

Time dial multiplies the whole equation. The IEEE equations (C37.112) and the US equations U1 to U5 give the same shape
on different dial scales, so take the family the relay's manual uses.

The two fuse curves are approximations from before the rewrite. For a real fuse, choose "Table of points" and enter the
manufacturer's curve.

An older study can contain "long-time inverse (IEEE)". It has always been calculated as the US inverse curve CO8, and is now
named that way. It is no longer offered, and its times have not changed.

## Load encroachment

Every zone, phase or ground, can be kept out of the load. Choose how under **Load encroachment** in its settings:

- **Blinders** are two parallel lines. The zone only trips between them. Each is set by where it crosses the R axis, to the right and to
  the left of the origin. 0 leaves that side open. Their angle is 0 for parallel to the reach, or any other.
- **Load area** blocks everything from an impedance outwards, up to an angle, for load in either direction.

Both are in the ohms of the zone, and both apply to the loop that the zone measures, for every type of fault. **Use in All Zones**
gives the relay's other zones the same settings, converted if they are in other ohms. The Reach page draws the true shape of each
zone, which is what is left of it. The blinders button above the chart shows the whole zones instead, with their blinders or load area and
hatching over what is blocked. The maximum load of the line is shaded if it has one. How close that comes is checked in the study window: see COORDINATION_STUDY.md.

A relay usually measures load with positive-sequence quantities, and some let a fault through that is not balanced. Vail does neither:
it blocks whatever its loop measures outside the blinders or in the area.

## Damage curves

Select a line or transformer on the diagram, then press + above the curves and choose its damage curve. The data is stored with the equipment, and starts empty. The curve
is fixed by that data, so it cannot be dragged. With a fault on screen, the square marks the branch's own current and how
long it withstands it.

**Transformers** follow the IEEE C57.109 curve for liquid-immersed three-phase units.

- Heat: 2 times rated current for 1800 s, 3 for 300 s, 4.75 for 60 s, 6.3 for 30 s, 11.3 for 10 s, 25 for 2 s.
- Mechanical: 2 s at the largest current, 1/Z, and the same I2t down to 0.7/Z (over 0.5 MVA) or 0.5/Z (over 5 MVA). It counts
  when through faults are frequent, and always above 30 MVA. Where heat is the lower limit, that is used.
- The dashed curve is for delta and grounded-wye transformers. A ground fault on the wye side shows only 58 % of its
  current on the delta side, so a relay there has to clear the dashed curve.
- Up to 5 MVA, Z is the transformer's own. Above that the standard adds the system's. Vail solves a three-phase fault at each
  side of the transformer and takes the larger current through it, so the curve changes with the network around it.
- The points and rules were taken from published summaries of the standard, not from its text.

**Conductors** follow ICEA P-32-382: all the heat of the fault stays in the metal. Use the aluminum area of a conductor with a
steel core. Reclosing is not counted: the conductor heats again before it has cooled, so add the times of all shots together.
The curve stops at 10 s, beyond which the method is too strict.

Three-winding transformers have no damage curve yet. Relays can be at each of their three sides, and in every grounded neutral.

## Pairs

The Relays panel lists the pairs of the selected relay. What is checked, the trip matrix and the search for worst cases are
in [COORDINATION_STUDY.md](COORDINATION_STUDY.md). Each check gets one of these:

- **Primary does not operate**, or neither of the two.
- **Margin too short**: the backup is less than the required margin behind the primary, or ahead of it.
- **The backup's zone reaches past the primary's.**
- **Good**.
- **The backup does not see the fault**, although it carries current towards it. The settings leave a gap,
  or an element is not finished, for example without a CT ratio.
- **Not involved**: the fault says nothing about this check.

## Later

- Dragging the reach of a zone.
- The sequence of trips after a fault, step by step. The engine has this already, but it opens breakers on lines only.
- Reclosers, fuses as devices of their own, and a library of manufacturers' curves.
