# Coordination studies

For a complete explanation with examples, see the [guide](guide/README.md).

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
3. **Find the worst cases.** Vail tries nearby outages for every check and ranks them. The engineer rules out those that cannot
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
        3LG             0.31 s    T1 out, close in
        LL              0.33 s    T1 out
        2LG ...  1LG ...
      Zone 1 / Zone 2, phase
        3LG ...  LL ...  2LG ...
      Ground overcurrent
        2LG ...  1LG ...
        "Both units off, 1LG at 40%"  0.38 s
      Backup sees the fault
        ...
  Terminal SUBB, Line 2-3
    ...
```

- A **pair** is two relays. A **check** is two of their elements, and a tick in the trip matrix. A check has only the types
  of fault that test its elements. A phase zone, for example, has no 1LG.
- A **terminal** is one end of a line, one side of a transformer with two or three windings, or a grounded neutral, with every relay
  group at it. The windings of an autotransformer share one neutral, so they share one terminal there. A grounding bank has only its
  neutral.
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

A **blocking** pair is a relay with reverse elements and the one at the other end of its line. Vail does not add these by
itself: use New Pair. It is about sensitivity, so it has no margin in seconds. It shows how far the reverse element is above its
pickup, compared with the forward one.

A transformer without a relay of its own on the far side is looked through.

A relay in a neutral measures 3I0 from ground up into the winding. Vail finds it by itself only as backup for relays on other
branches at its bus, with faults to ground. Use New Pair for anything else.

Only what the engineer decided is stored: pairs turned off or added by hand, changed ticks, and cases. The rest is found
again from the model, so a new line brings its pairs along.

## The trip matrix

A grid of checkboxes: the elements of the primary down the side, those of the backup across the top. **Each tick is a check of
its own**, with a worst case of its own for each type of fault. The row and column "Any" stand for whichever element of that relay trips first.

| Vail ticks | Because |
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
  Only zones of the same relay count, where a breaker has several: each relay has to coordinate without help from the other.
- **Overcurrents**: by themselves, also where a zone trips first, because they are what is left when the zones do not operate.
- **Whole relay**: the first trip of each breaker, of all the relays there that are in service.
- **The backup sees the fault**: whether any of its elements operates, for every fault that it feeds. This is a note
  rather than a problem, since some backup cannot see to the far end of a line.

A zone also needs a least current, 10 % of its CT rating unless set otherwise. Without it, a zone could trip for a fault that the
relay feeds with only a few amperes.

## Cases of a check

- **Worst:** one for each type of fault, with the outage and the fault position that come out worst. Having nothing out counts as
  one of the outages. Those that are ruled out do not count.
- **Custom:** any conditions and fault the engineer chooses, including load level, taps and several outages.

Only these are reported. How the base model does shows in the list of outages that were tried, as "Nothing". Until a pair has been
searched it says "not searched".

### Several relays at a breaker

Pairs are between breakers, because it is the breaker that opens. The checks are between elements, so a breaker with relays A and B
has checks for each: "A Zone 1 / B Zone 2, phase" compares zone 1 of the primary's relay A with zone 2 of the backup's relay B.
Use the trip matrix to leave out those that do not matter.

To see whether the backup relay alone coordinates, take the other one out of service in its dialog. Worst cases are then out of date,
since other elements decide, and have to be searched again. Changing the records of a relay, or its name, does not do that.

### Types of fault

3LG, LL, 2LG and 1LG can each be switched off next to the search settings, for every pair. One that is off is not searched, not
shown, and does not count in any result. Its worst cases are kept, so it comes back as it was. If it was never searched, or something has
changed since, the pairs say **Search again**. At least one type stays on. Custom cases show whatever their type is.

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

## How far a relay sees

Under every terminal, after its pairs, **coverage** says how far each element of the relay there sees by itself. It takes no second
relay. Relays have this for every forward zone and overcurrent element, and the instantaneous part of an overcurrent element has rows
of its own.

| Line | What is reported | Needs attention |
|---|---|---|
| The one the relay protects | the least that the element covers | a zone with a delay that misses any of it, or an element without a delay that sees all of it |
| Each one out of the far station | the farthest that the element reaches, whether there is a relay on it or not | an element without a delay that reaches into it at all |

An overcurrent element that covers only part of its line is pointed out, but does not count as a problem. The same goes for an
element that sees past the end of the next line. "Without a delay" is zone 1 and anything faster than 0.1 s.

- Reach is measured from the end of the line towards the relay, up to the first point that the element misses. On a line parallel to
  its own, the far end is next to the relay, and what it sees there is not reach.
- The search is the same one as for pairs: **Find Worst Cases** tries the outages near the relay with the types of fault that are on.
  Faults are bolted. An outage that leaves no source behind the relay is passed over, because it has nothing to clear then.
- **Rule Out** works here too. It is kept apart from what is ruled out for pairs.
- Selecting a row puts the fault where the reach ends on the diagram, with the outage it belongs to.
- A transformer's relay is only checked for the lines at the other side.

Coverage does not replace the check of a pair. Zone 2 may reach far into the next line and still be in order, if the relay there is
fast enough. That is what the pair checks.

### Maximum load

A line can have a maximum load: MVA at rated voltage, the largest angle of the current, and the lowest voltage with that current. Vail
then shows at what part of that load each phase zone and phase overcurrent element picks up. 100 % or less is a problem. It counts load
in both directions, the blinders or load area of a zone, its least current, and elements that enable others. Elements that do not trip are
left out. The Reach page shows the load as a shaded area.

This is optional twice over: lines without a maximum are not checked, and **Check maximum load** turns it off for the study file.

## When something changes

- Every saved case is calculated again at once, and says what changed since it was accepted.
- A different outage may have become the worst. That takes a new search, so the pair says **Search again** until then.
  It never presents an old worst case as the current one.

## Voltage that a relay remembers

A three-phase fault close to a relay leaves it no voltage to tell the direction from. Real relays use the voltage from
just before the fault, and so does Vail. Without this, forward elements also operated for faults on their own bus.

## Where it is

- `include/vail/study/coverage.hpp`: how far relays see, and load. `src/study/search_common.*`: what that search shares with pairs.
- `include/vail/protection/pairs.hpp`: finding pairs, the trip matrix, and judging one fault. `include/vail/study/pairs.hpp`:
  what is stored about pairs, their cases, and the search. Neither has Qt in it.
- `src/app/relays_panel.*`: the relays and their pairs, in the main window. `src/app/one_line_scene.*`: their marks on the diagram
  and choosing them for a study.
- `src/app/study_window.*`: the coordination window. `src/app/pair_cases.*`: the study's tree, the outages that were tried, and the
  search in the background. `src/app/coordination_panel.*`: the charts. `src/app/pair_dialog.*`: the trip matrix.
  `src/app/main_window_pairs.cpp`: what connects them.
- `python/vail/_pairs.py`: `study.pairs`, for scripts.

## Not covered yet

- A line that is out and grounded at both ends, next to a line it is coupled to. That can be the worst case for ground
  relays. The solver has to support it first.
- Breaker failure, and bus sections split by open breakers.
