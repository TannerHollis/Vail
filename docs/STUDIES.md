# Studies and contingencies

For a complete explanation with examples, see the [guide](guide/README.md).

A file holds one **base model**: the network and its relays. A **study** is a set of conditions to look at on top of
that model. It never holds a copy of it.

```
Base model
  Coordination study "Line 2-3 upgrade"   terminals: both ends of line 2-3
  Power flow study "Summer peak"          method, limits and tap changers, for all its contingencies
    Contingency "Normal"
    Contingency "T1 out, load 115%"
```

There are two types. A **coordination study** shows the relay pairs of some terminals with their worst cases; see
[COORDINATION_STUDY.md](COORDINATION_STUDY.md). A **power flow study** solves contingencies. The rest of this page is about
those, and about what any case can change.

Each type has a window of its own: coordination (F7) and power flow studies (F8). They can be put on another monitor or
snapped beside the main window, and they open where they were closed. View > Panels > Reset Layout brings them back.

## Rules

- **The base model is never changed by a contingency.** Solving works on a copy with the contingency's changes applied.
- **There is one set of relay settings, in the base model.** Changing a setting while a contingency is open changes it
  for every study.
- **Contingencies are made first, in the study list**, then given their conditions. Equipment can also be
  taken out or put back from the diagram's menu while a contingency is open.
- **Results are always calculated from the base model as it is now.** Each contingency also keeps the key numbers that
  were accepted for it. When they no longer match, the study says what changed until the new numbers are accepted.

## What a contingency can change

| Change | Meaning |
| --- | --- |
| Out of service | Any equipment except buses |
| Put in service | Equipment that is out of service in the base model |
| Load and generation | A factor on every load, and on the MW of every generator and inverter |
| One value | MW, Mvar or voltage of a generator or inverter, MW or Mvar of a load, Mvar of a shunt, a tap of a transformer |

A single value replaces the one in the base model and is not scaled. A tap set this way stays where it is: that
transformer's automatic tap changer is off in the contingency. A grounding bank can be taken out, and has no values to change.

A phase-shifting transformer keeps the angle that was entered. The **extra phase shift adds to the shift of the windings**, so a
delta-wye transformer with nothing entered still turns 30 degrees in a fault study. A file that entered those 30 degrees as the extra shift
counts them twice, and has to be corrected.

## Numbers that are compared

Whether it was solved, losses, lowest and highest voltage, and the highest loading. Differences too small to matter
(0.0005 pu, 0.1% in loading) are ignored.

Giving a contingency other conditions, accepts its numbers at the same time: what was just made on
purpose is what later changes are compared with. Contingencies from "Add One Contingency per Outage" stay "New" until
"Accept Results".

To send the numbers out with the model, issue the study: File > Issue Study. The issued file keeps them, and can be checked against a later model.

## Where it is

- `include/vail/study/cases.hpp`: what is stored. Contingencies are a flat list that names its studies.
- `src/study/run.cpp`: applying conditions and solving.
- `src/study/results.cpp`: the numbers, and comparing them with the accepted ones. The window and scripts both use it.
- `src/app/cases.*`: the study list. `src/app/case_dialogs.*`: its dialogs. `src/app/main_window_cases.cpp`: opening
  and changing them. `src/app/study_results.*`: the results table, calculated in the background.
  `src/app/study_window.*`: the windows.
- `python/vail/_base.py`: `CaseStudyBase` and `ContingencyBase`, for scripts.

Single cases, outside any study, still work as before.
