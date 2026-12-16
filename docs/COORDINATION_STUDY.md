# Coordination studies

How a coordination study is made, and the rules behind it. Power flow studies are in [STUDIES.md](STUDIES.md).

Relays are entered and chosen on the diagram in the main window. The study itself is in the **coordination window** (F7),
which can be on another monitor. It has two parts: the study as a tree, with the details of the selected row and the
outages that were tried below it, and the charts.

## The flow

1. **Enter the relays.** Every breaker with relays has a square mark on the diagram, next to its bus. Double-click one for its
   settings and pairs. Right-click a line or transformer to add relays at an end that has none.
2. **Start a study.** New Coordination Study highlights every mark. Click the relays the study is about, a second click
   leaves one out again, then press Done or Enter. Esc gives up. To get both ends of a line at once, right-click it and choose
   New Coordination Study Here. "Relays..." in the study's window goes back to the diagram to change the choice.
3. **Find the worst cases.** Vale tries nearby outages for every check and ranks them. The engineer rules out those that cannot
   happen, until the worst one left is real, or says what the worst case is. Then they accept it.
4. **Adjust the checks** of a pair in its trip matrix, and add custom cases.

## What belongs where

**Pairs and their cases belong to the model, not to a study.** They are facts about the relays. A study only says which
terminals to look at, so two studies that share a terminal show the same pairs and the same worst cases.

```
Study "Line 2-3 upgrade"                         terminals: SUBA Line 2-3, SUBB Line 2-3
  Terminal SUBA, Line 2-3
    Pair  SUBA Line 2-3, then NORTH Line 1-2
      Whole relay
        3LG normal      0.42 s
        3LG worst       0.31 s    T1 out, close in
        LL normal ...
      Zone 1 / Zone 2, phase
        3LG normal ...  3LG worst ...  LL ...  2LG ...
      Ground overcurrent
        2LG normal ...  1LG normal ...  1LG worst ...
        "Both units off, 1LG at 40%"  0.38 s
      Backup sees the fault
        ...
  Terminal SUBB, Line 2-3
    ...
```

- A **pair** is two relays. A **check** is two of their elements, and a tick in the trip matrix. A check has only the types
  of fault that test its elements. A phase zone, for example, has no 1LG.
- A **terminal** is one end of a line, or one side of a transformer, with every relay group at it.
- A study shows every pair with a relay at one of its terminals, whichever of the two that is. A pair between two of
  its terminals shows once, under the relay that should operate first.
- Deleting a study deletes no pairs, cases or decisions.

## Pairs found automatically

For relay R on a line from bus A (where it is) to bus B:

| Pair | The other relay | Faults | What has to be true |
| --- | --- | --- | --- |
| Remote backup | On another line, looking towards A | On R's line | It operates later than R, by the margin |
| Next lines | On another line at B, looking away from R | On that line | R operates later than it, by the margin |
| Across a transformer | On the other side of a transformer at A or B | On either side | The margin, each relay with its own side's current |

The first two are the same pair seen from its two relays, and are stored once.

A **blocking** pair is a relay with reverse elements and the one at the other end of its line. Vale does not add these by
itself: use New Pair. It is about sensitivity, so it has no margin in seconds. It shows how far the reverse element is above its
pickup, compared with the forward one.

A transformer without a relay of its own on the far side is looked through.

Only what the engineer decided is stored: pairs turned off or added by hand, changed ticks, and cases. The rest is found
again from the model, so a new line brings its pairs along.

## The trip matrix

A grid of checkboxes: the elements of the primary down the side, those of the backup across the top. **Each tick is a check of
its own**, with its own normal and worst cases. The row and column "Any" stand for whichever element of that relay trips first.

| Vale ticks | Because |
| --- | --- |
| Any with Any ("Whole relay") | What the system sees: the first trip of one relay against the first trip of the other |
| Zone 1 / Zone 2, Zone 2 / Zone 2, Zone 2 / Zone 3 | The usual overlaps between steps. Phase with phase, ground with ground |
| Phase overcurrent, ground overcurrent | Each kind with its own |
| The backup sees the fault | Backup that does not operate at all has no margin to be too short |

Everything else is for the user to tick, and only compares times: a zone with an overcurrent, or anything with a pilot scheme.
"Any" leaves out elements that look in reverse and those that need a channel (pilot schemes and differentials), because backup has
to hold when the channel does not.

Only changes to these ticks are stored, so a new element gets a tick where it should. A pair can also have its own smallest margin.

## How a check is judged

- **Zones**: only where none of the primary's faster zones trips. Zone 2 against Zone 2 therefore counts past the end of Zone 1,
  which is where it matters. If the backup's zone trips where the primary's zone does not reach, it **overreaches**. The details say
  up to which percent of the line each zone trips.
- **Overcurrents**: by themselves, also where a zone trips first, because they are what is left when the zones do not operate.
- **Whole relay**: the first trip of each.
- **The backup sees the fault**: whether any of its elements operates, for every fault that it feeds. This is a note
  rather than a problem, since some backup cannot see to the far end of a line.

A zone also needs a least current, 10 % of its CT rating unless set otherwise. Without it, a zone could trip for a fault that the
relay feeds with only a few amperes.

## Cases of a check

- **Normal:** everything as in the base model, with the fault position that comes out worst.
- **Worst:** the same with the worst outage, out of those not ruled out.
- **Custom:** any conditions and fault the engineer chooses, including load level, taps and several outages.

The worst result comes first in this order: the primary does not operate, neither does, the margin is too short or the zone
overreaches, then the good margins from short to long. A backup that does not operate comes after those, and is never kept as the
worst case for a time: that is what "the backup sees the fault" is for.

Opening a case shows its conditions on the diagram, with its fault, and draws only the two elements of the check: their curves, or
both zones seen from the backup.

### The user's own worst case

The search is not always right about what the worst case is. For each check and type of fault the user can take over:

- **Use as Worst** takes an outage from the list of those tried. A custom case can be used the same way (right-click it).
- **Set the Worst Case...** starts from what is on screen and takes any conditions. Place the fault on the diagram first.

The tree then says "chosen by you". Searches leave it alone, and the row says so if one finds something worse. **Use the Found** goes
back to what the search found.

## Finding the worst case

- Lines, transformers, generators and inverters near the two relays are taken out one at a time, and in every
  combination of two when that is switched on. How many buses away to look is a setting of the search.
- Having nothing out is tried as well. Left out are the branches the two relays are on.
- Also tried, as settings of the search: a fault at the far end of the line after the breaker there has opened, and faults to ground
  through a resistance.
- Faults are tried along the whole line, closer together wherever an element starts or stops operating, since margins jump
  there. The area around the worst point is solved again in smaller steps.
- The details show why a case is bad: how far each zone reaches under those conditions, and how much of the primary's current the
  backup carries. Where other sources feed the rest, zones of the backup reach less far and its overcurrents are slower.
- Ruling out belongs to one pair, with a note, and counts for all its checks. What is ruled out stays listed and can be brought back.
- The search runs in the background on all processor cores and can be stopped.

## When something changes

- Every saved case is calculated again at once, and says what changed since it was accepted.
- A different outage may have become the worst. That takes a new search, so the pair says **Search again** until then.
  It never presents an old worst case as the current one.

## Voltage that a relay remembers

A three-phase fault close to a relay leaves it no voltage to tell the direction from. Real relays use the voltage from
just before the fault, and so does Vale. Without this, forward elements also operated for faults on their own bus.

## Where it is

- `include/vale/protection/pairs.hpp`: finding pairs, the trip matrix, and judging one fault. `include/vale/study/pairs.hpp`:
  what is stored about pairs, their cases, and the search. Neither has Qt in it.
- `src/app/relays_panel.*`: the relays and their pairs, in the main window. `src/app/one_line_scene.*`: their marks on the diagram
  and choosing them for a study.
- `src/app/study_window.*`: the coordination window. `src/app/pair_cases.*`: the study's tree, the outages that were tried, and the
  search in the background. `src/app/coordination_panel.*`: the charts. `src/app/pair_dialog.*`: the trip matrix.
  `src/app/main_window_pairs.cpp`: what connects them.
- `python/vale/_pairs.py`: `study.pairs`, for scripts.

## Not covered yet

- A line that is out and grounded at both ends, next to a line it is coupled to. That can be the worst case for ground
  relays. The solver has to support it first.
- Breaker failure, and bus sections split by open breakers.
