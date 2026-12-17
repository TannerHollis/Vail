# Coordination

A relay that trips at the right moment is only half of protection. The other relays around it have to stay quiet long enough to let it finish, and one of them has to act if it fails. Coordination is the work of showing that this holds for every fault that matters, with the network in every state that matters.

This chapter explains the idea from the start, and then follows what Vail does: which relays it pairs, what it compares, which faults it tries, and how it picks the one case that it shows you.

> **In this chapter:** You learn how to do the following:
>
> - Explain primary, backup, and the time that has to lie between them.
> - Tell which relay pairs and which element pairs Vail finds, and change them.
> - Read every result of a check, such as **No trip** or **Not seen**.
> - Follow the search for the worst case, and decide what to rule out, accept, or choose yourself.
> - Work out a margin, a coverage percentage, and a conductor damage time by hand.

The chapter uses the two kinds of elements of the previous chapters: overcurrent elements, from [Relays and overcurrent](10-relays-and-overcurrent.md), and distance zones, from [Distance and pilot protection](11-distance-and-pilot.md). Faults have the names 3LG (three phases to ground), 2LG (two phases to ground), 1LG (one phase to ground), and LL (phase to phase).

## Primary and backup

Every fault has a relay that should clear it first. That relay is the **primary**. A relay farther from the fault that also sees it, and clears it if the primary or its breaker fails, is the **backup**. The same relay is primary for faults on its own line and backup for faults on the next one.

A backup opens more of the network than the primary does. If it trips for a fault that the primary could have cleared, more lines and more customers lose supply than necessary. That is why the backup has to wait.

The following figure shows one pair of the 6-bus sample. RG1_SUBA_L1 stands at the SUBA end of circuit 1. RG4_SUBB_L2 stands at the SUBB end of circuit 2 and looks toward SUBA, so it sees through SUBA into circuit 1.

![One pair of the 6-bus sample. The primary is at SUBA on circuit 1, the backup at SUBB on circuit 2.](figures/12-pair.svg "RG1 is the primary for a fault on circuit 1, and RG4 is a backup behind it.")

Two requirements pull against each other:

- **Selectivity.** The backup must be slower than the primary, or must not see the fault at all.
- **Sensitivity.** The backup must see the fault in the first place, or there is no backup.

### The coordination time interval {#interval}

The **margin** of a pair is the time between the two relays for one fault:

$$ \Delta t = t_\text{backup} - t_\text{primary} \tag{1} $$

In Vail both are relay times: the moments at which each relay gives its trip. The breaker is not part of either of them.

The smallest margin that you accept is the **coordination time interval** (CTI). It has to cover what happens between the trip of the primary and the moment that the backup drops out. The following equation lists the parts:

$$ \text{CTI} = t_\text{breaker} + t_\text{reset} + t_\text{safety} \tag{2} $$

The first part is the time that the primary's breaker needs to interrupt the current. The second is the time that the backup's element takes to reset after the current stops, which for an electromechanical disk includes its overtravel. The last covers errors of current transformers, settings, and the fault data.

![The coordination interval on a time axis. The breaker takes 0.05 s of the 0.3 s margin.](figures/12-interval.svg "The margin is between relay times, so it has to have room for the breaker.")

The setting for the CTI is **Margin** in the **Relays** panel, 0.3 s at first. Each pair can have its own in **Smallest margin**. With the sample's breakers of 0.05 s, 0.25 s remain for reset and safety.

> **Important:** Vail never adds the breaker time to the margin for you. If a breaker takes longer, raise the margin yourself.

## How Vail finds relay pairs {#relay-pairs}

You don't enter pairs. Vail works them out from the network and from where the relays stand. A relay has a bus at its own end of the branch, and it *looks at* the bus at the far end.

The rule is short: a backup is a relay on another branch that looks at the bus where the primary stands. Whatever that relay sees beyond the bus includes the primary's line.

In the sample, RG1 stands at SUBA. Two other relays are on circuit 2. RG4 stands at SUBB and looks at SUBA, so it is a backup. RG3 stands at SUBA and looks at SUBB, so it isn't. The following table lists all four pairs that Vail finds.

| Primary | Stands at | Backup | Stands at | Looks at |
|---|---|---|---|---|
| RG1_SUBA_L1 | SUBA_138 | RG4_SUBB_L2 | SUBB_138 | SUBA_138 |
| RG2_SUBB_L1 | SUBB_138 | RG3_SUBA_L2 | SUBA_138 | SUBB_138 |
| RG3_SUBA_L2 | SUBA_138 | RG2_SUBB_L1 | SUBB_138 | SUBA_138 |
| RG4_SUBB_L2 | SUBB_138 | RG1_SUBA_L1 | SUBA_138 | SUBB_138 |

### Transformers in between

A transformer without a relay on its far side has no backup to offer there, so the next relay behind it has to act. Vail looks through such transformers, from one to the next, until it meets a side with a relay. The following code is the heart of the search. `looking_at` lists the relays by the bus that they look at.

```cpp src/protection/pairs.cpp
for (const int bus : looked_through(net, protected_sides, *primary.relay, primary.at.bus)) {
    const auto there = looking_at.find(bus);
    if (there == looking_at.end()) continue;
    for (const std::size_t b : there->second) {
        // ...
        if (is_neutral(placed[b].relay->end) && bus != primary.at.bus) continue;
        if (!same_branch(*placed[b].relay, *primary.relay)) backups.insert(placed[b].relay->id);
    }
}
```

`looked_through` returns the primary's bus and every bus behind a transformer that it may look through. The last condition leaves out relays on the primary's own branch: a relay at the same breaker, or at the other end of the line, is not a backup of this kind.

A relay in the neutral of a transformer is never a primary. It backs up only relays at the transformer's own bus.

### Time pairs and blocking pairs

The pairs above compare times, so the program calls them *time pairs*. There is one more kind, the *blocking pair*, for directional comparison blocking. In that scheme, a relay has to see every fault behind it that the relay at the other end of the same line overreaches to. It is a matter of sensitivity and not of time, so its margin is a ratio: how much more sensitive the blocking element is. [Distance and pilot protection](11-distance-and-pilot.md) explains the scheme.

### Change the pairs

To leave out a pair, clear its check mark in the **Relays** panel. To add one that Vail didn't find, choose the **+** button above the list of pairs. Vail stores only what differs from what it finds by itself, so a pair that you never touched takes no space in the study file.

## Element pairs and the trip matrix {#trip-matrix}

A relay has several elements, and each can be the one that trips. Comparing only the two relays as wholes hides a lot: a zone 1 that trips at once makes every overcurrent problem behind it invisible. So Vail checks a pair several times, once for each pair of elements that should coordinate.

The **trip matrix** holds this choice. Each row is an element of the primary, each column an element of the backup, and each tick is a check of its own.

![The trip matrix of the pair RG1 and RG4, with the ticks that Vail sets.](images/12-matrix.png "The trip matrix. Each tick makes one check."){small}

Vail sets the usual ticks. The following table explains them.

| Check | What it compares | In the sample |
|---|---|---|
| **Whole relay** | The first trip of the primary, of any element, with the first trip of the backup. | Any, Any |
| Zone 1 / Zone 2 | Zone 1 of the primary with zone 2 of the backup, phase and ground apart. | Z1P, Z2P and Z1G, Z2G |
| Zone 2 / Zone 2, Zone 2 / Zone 3 | Zone 2 of the primary with the delayed zones behind it. | Z2P, Z2P and Z2G, Z2G |
| **Phase overcurrent** | Every pair of phase overcurrent elements. | 67P, 67P |
| **Ground overcurrent** | Every pair of ground overcurrent elements. | 67N, 67N |
| **Backup sees the fault** | Whether the backup trips at all. | the check box under the matrix |

The code that decides about a tick reads much like the table:

```cpp src/protection/pairs.cpp
bool ticked_at_first(PairKind kind, const MatrixElement& primary, const MatrixElement& backup) {
    if (kind == PairKind::Blocking) return primary.reverse && backup.overreaches;
    if (primary.reverse || backup.reverse || primary.sees != backup.sees) return false;
    if (primary.overcurrent && backup.overcurrent) return true;
    return (primary.zone == 1 && backup.zone == 2) ||
           (primary.zone == 2 && (backup.zone == 2 || backup.zone == 3));
}
```

`sees` is what an element responds to: phases, ground, negative sequence, or everything. Only elements that see the same are compared. Elements that look in reverse are left out, because they don't trip for a fault in front of them.

A few rules apply to all checks of a time pair:

- Only elements that are in use and that trip appear in the matrix.
- **Whole relay** leaves out trips that need a channel, such as `POTT_TRIP` (permissive overreaching transfer trip). Coordination has to hold when communication is lost.
- Each check is tested only with faults that its elements can see. Phase elements get no 1LG faults, ground elements get only 1LG and 2LG, and negative-sequence elements get everything except 3LG.

To compare any other two elements, such as a zone and an overcurrent element, tick the cell yourself. **Back to Automatic** returns to the usual ticks.

## What a check can say {#results}

For each fault, Vail solves the network, evaluates both relays, and turns the two operations into one result. The following code is the main part of that decision. `p` and `b` are the operations of the primary and the backup, or nothing if that element doesn't trip. `zone` is true if the primary's element is a zone, and `any` if it is the whole relay.

```cpp src/protection/pairs.cpp
if (p && b) {
    r.margin = *r.backup_sec - *r.primary_sec;
    r.verdict = *r.margin < min_margin_sec - 1e-9 ? PairVerdict::Short : PairVerdict::Good;
} else if (b && zone) {
    // Beyond the zone. ...
    r.verdict = PairVerdict::Overreach;
} else if (b) {
    r.verdict = PairVerdict::PrimarySilent;
} else if (p) {
    r.verdict = back.feeds ? PairVerdict::BackupSilent : PairVerdict::NotInvolved;
} else if (any) {
    r.verdict = front.feeds ? PairVerdict::BothSilent : PairVerdict::NotInvolved;
}
```

The margin of equation (12.1) appears only when both trip. The other branches are about a relay that stays silent. `feeds` tells whether positive-sequence current flows through that relay toward the fault. A backup that carries no current toward the fault has nothing to clear, so its silence says nothing about its settings.

The following table explains every result, from worst to best. The middle column is what you see in the tree of the **Study** panel.

| Result | In the tree | What it means |
|---|---|---|
| Primary does not operate | **No trip** | The backup trips and the primary doesn't. |
| Neither relay operates | **No trip** | Current feeds the fault through the primary, and no relay of the pair trips. |
| Margin too short | the margin, in red | Both trip, and the margin is below the smallest margin. It can be negative. |
| The backup's zone reaches past the primary's | the margin, or **Overreach** | The backup's zone sees a place that the primary's zone doesn't reach, before another zone of the primary has had its time. |
| The backup does not see the fault | **Not seen** | Current flows through the backup toward the fault, and none of its elements trips. |
| Good | the margin | Both trip, with enough time in between. |
| Backup does not operate | **-** | The primary trips and the backup's element stays silent, so nothing can go wrong in this check. |
| Not involved | **-** | The fault tells nothing about this check. |

> **Key idea:** A silent backup is good news for selectivity and bad news for backup protection. That is why these are two checks. The time checks treat a silent backup as harmless, and only **Backup sees the fault** reports it.

Vail shows **Not seen** as something to know and not as a problem. On parallel lines like those of the sample, most of the fault current comes from elsewhere, and a backup relay rarely sees the whole line.

### When a zone isn't compared

Zone 2 of the primary also sees everything that zone 1 sees, 0.3 s later. Comparing that time with the backup would report a problem that can't happen, because zone 1 has already tripped. So a check of one zone passes over the places where a faster zone of the same relay trips. The check of the faster zone covers those places.

## Worked example: one pair, one fault {#example-pair}

This example checks the ground overcurrent elements of the pair in the first figure. The fault is phase A to ground at the far end of circuit 1, after the breaker at SUBB has opened. All of the fault current then flows through RG1. Part of it comes through circuit 2, where RG4 measures it.

### The settings and the zero-sequence loop

Both 67N elements measure $3I_0$ and use the IEEE very inverse curve, with a pickup of 240 A and a time dial of 1.2:

$$ t = 1.2 \left( \frac{19.61}{M^2 - 1} + 0.491 \right), \quad M = \frac{3I_0}{240\ \text{A}} \tag{3} $$

The two circuits share a route, so a zero-sequence current in one induces a voltage in the other. The sample has a mutual impedance of 0.018 + j0.14 per unit for them. The following figure shows the zero-sequence network with reactances only.

![The zero-sequence network for a fault at the open end of circuit 1. Circuit 2 and the mutual coupling form a loop.](figures/12-zero-sequence.svg "Zero-sequence current returns through GSU_T1 and, by way of circuit 2, through AUTO_T2.")

Call the current in circuit 1 $I_1$, toward the fault, and the current in circuit 2 $I_2$, toward SUBA. Write the voltage from SUBA to SUBB in two ways, once through ground and once along circuit 2. With $Z_G$ for GSU_T1, $Z_S$ for everything behind SUBB, $Z_0$ for a line, and $Z_M$ for the coupling, the result is as follows:

$$ -Z_G (I_1 - I_2) + Z_S I_2 = Z_M I_1 - Z_0 I_2 \tag{4} $$

Solve for the share of the backup:

$$ \frac{I_2}{I_1} = \frac{Z_G + Z_M}{Z_G + Z_S + Z_0} = \frac{0.065 + 0.14}{0.065 + 0.103 + 0.24} = 0.502 \tag{5} $$

Without the coupling, the share would be 0.065 / 0.408 = 0.159. The coupling triples it. The zero-sequence impedance at the fault follows from the same two currents:

$$ Z_{0,\text{total}} = Z_G (1 - 0.502) + Z_0 - 0.502\, Z_M = 0.032 + 0.240 - 0.070 = 0.202 \tag{6} $$

### The currents, the times, and the margin

In the positive sequence, UNIT_1 and GSU_T1 are behind SUBA with 0.12 + 0.065 = 0.185. The other path has 0.05 + 0.06 + 0.10 = 0.21 behind SUBB, and 0.08 for circuit 2. The two paths are in parallel, and circuit 1 follows:

$$ Z_1 = 0.08 + \frac{0.185 \times 0.29}{0.185 + 0.29} = 0.193 $$

The negative sequence has the same impedance. With the resistances included, the sum of all three is 0.0627 + j0.5880, which has a magnitude of 0.5914. One per unit is 418.37 A at 138 kV, so the two relays measure the following:

$$ 3I_{0,\text{primary}} = \frac{3}{0.5914} \times 418.37 = 2122\ \text{A}, \quad 3I_{0,\text{backup}} = 0.502 \times 2122 = 1066\ \text{A} \tag{7} $$

Equation (12.3) turns them into times:

- The primary has $M$ = 2122.4 / 240 = 8.84, and trips after 1.2 × (19.61 / 77.2 + 0.491) = 0.894 s.
- The backup has $M$ = 1065.9 / 240 = 4.44, and trips after 1.2 × (19.61 / 18.7 + 0.491) = 1.846 s.

Equation (12.1) gives a margin of 1.846 − 0.894 = 0.952 s. That is above 0.3 s, so the check is good for this fault. The following output compares each number with Vail, first without the inverter and then with it.

<!-- output: ch12_pair.py -->
```output
Z1 0.0170+0.1930j  Z0 0.0287+0.2020j  share 0.502
                       hand  Vail, no inverter     Vail
primary 3I0, A       2122.4             2103.6   2144.5
backup 3I0, A        1065.9             1049.6   1070.0
primary multiple      8.843              8.765    8.935
backup multiple       4.441              4.373    4.458
primary time, s       0.894              0.900    0.888
backup time, s        1.846              1.887    1.836
margin, s             0.952              0.988    0.948
```

The first two columns differ by one to two percent. Vail keeps the loads, the capacitor, and the line charging of the sample in the network, and the calculation by hand leaves them out. The last column has the inverter at SOLAR_138 as well. It raises both currents by about 2%, so both relays are faster and the margin is 0.04 s shorter than without it.

> **Try it:** Set the time dial of RG4's 67N to 0.6. Equation (12.3) halves the backup's time to 0.918 s in the full model, and the margin falls to 0.030 s. The check turns red.

## The search for the worst case {#search}

One fault proves little. The margin changes along the line, with the type of fault, and with the equipment that is out of service. A table of all combinations would be too long to read. Instead, Vail solves them all and keeps one case for each check and type of fault: the worst one. The following figure shows the order.

![The search: for each outage, each fault type, and each place, every check is judged. The worst place of each outage is kept, outages are sorted, and the first that is not ruled out is the worst case.](figures/12-search.svg "From many outages to one worst case.")

To start the search, choose **Find Worst Cases** in the coordination window, which opens with <kbd>F7</kbd>. The search runs on all processor cores while you keep working, and **Stop** ends it.

### Outages {#outages}

An outage changes both how much current flows and how it divides, and it often has the strongest influence of all. Vail tries the network with nothing out, and then with each item near the primary out of service. The following settings above the tree decide what it tries.

| Setting | What it does | At first |
|---|---|---|
| **Within 1 bus** | Takes out the equipment that touches the buses at the ends of the primary's branch, or a bus that is one branch farther out. | 1 |
| **Two at a time** | Also tries every two of them together. | off |
| **Far breaker open** | Also puts a fault at the far end of the line with the breaker there open. | on |
| **Bolted faults only** | With a number instead, also tries faults to ground through that resistance. | bolted |
| **Start from the power flow** | Solves the power flow with each outage, and starts the faults from its voltages. | off |
| **3LG**, **LL**, **2LG**, **1LG** | The types of fault to try. | all on |

Lines, transformers, generators, and inverters count as outages. The branches of the pair itself don't, because without them the pair has nothing to do. For $n$ items, the search tries $1 + n$ states, or $1 + n + n(n-1)/2$ with **Two at a time**.

For RG1 and RG4, the buses at the ends are SUBA and SUBB, and those one branch farther out are GEN1, SUBB_230, and SOLAR_138. That gives six items: both transformers, LINE_4_5_230, SOLAR_TIE_6_3, UNIT_1, and PV_BESS_1. With nothing out, there are seven states. NORTH_GEN is two branches away, so it stays in service.

### Fault types

The search uses one set of phases for each type: 3LG, LL between B and C, 2LG on B and C, and 1LG on A. In a network with three equal phases, the other choices give the same currents in other phases.

### Places along the line {#places}

Margins don't change smoothly along a line. Where a zone ends, the time of a relay jumps from 0 to 0.3 s. A search in equal steps can step over the worst point, so Vail places faults in four ways, as the following figure shows.

![Four ways to place faults: eleven fixed places, halving at the edges of zones, the far end with its breaker open, and fine steps around the worst place.](figures/12-places.svg "Where faults go on the primary's line.")

1. Eleven places: at 1% from the primary, at every 10%, and at 99%.
2. Between two places where any element changes its answer, Vail halves the gap until it is at most 0.7% of the line. That finds the edge of a zone.
3. If **Far breaker open** is on, one fault on the line side of the open breaker at the far end.
4. Around the worst place, two steps of 3% to either side, and then two of 1%. This is done for the three worst outages of each check and type.

The following code is the second step. `at` solves one fault and returns a text with the state of every element. If the texts of two places are the same, the search assumes that no zone ends between them.

```cpp src/study/pairs.cpp
between = [&](Real low, const std::string& a, Real high, const std::string& b) {
    if (a == b || high - low <= kEdge) return;
    const Real middle = (low + high) / 2.0;
    const std::string m = at(middle);
    between(low, a, middle, m);
    between(middle, m, high, b);
};
```

If the primary protects a transformer, the faults are on the buses behind it, one at each.

### Which result is worse {#worse}

To keep the worst, Vail has to order results. The kind comes first, in the order of the table in [What a check can say](#results). Only two kinds share a place: a margin that is too short, and a zone that reaches past the primary's. The function `worse` in `src/protection/pairs.cpp` holds this order.

Among equal kinds, the smaller margin is worse. Margins are rounded to a microsecond first, so that the last digit of a calculation doesn't decide between two equal margins.

Zones often give the same margin everywhere, such as 0.3 s for zone 2 behind zone 1. Then Vail prefers the outage where the backup's zone comes closest to the end of the primary's zone. That is the case in which a small error in a setting hurts first.

The last two kinds never become a worst case. If a check has nothing else, the tree shows **-**.

### Faults that the search uses

At first, all faults of the search start from 1.0 per unit voltage everywhere, without the load flow before the fault. Inverters take part with their current limits. [Short circuit](09-short-circuit.md) describes how the faults are solved.

With **Start from the power flow**, the load before the fault counts too. Relays measure it together with the fault current, and distance elements see it in their impedance. Vail solves the power flow again for each outage, because the load takes other paths then. In a script, use `find_worst(from_power_flow=True)`.

Some outages have no power flow, above all those that cut a part of the network off from the swing bus. The search can't say anything about them, and it doesn't hide that. The list of outages shows them with **No solution**, and the pair counts them in `pair.unsolved`. If such an outage can't happen, rule it out. Otherwise, search once more without the power flow.

> **Note:** For RG1 and RG4, the outages of GSU_T1, AUTO_T2, LINE_4_5_230, and SOLAR_TIE_6_3 have no solution, because each of them cuts the network in two. A flat profile covers them. Use both settings if the load matters.

## Read the worst cases {#read}

The **Study** panel lists the terminals of the study. Under each are its pairs, the checks of a pair, and the worst case for each type of fault. The following picture is from a study of circuit 1 in the sample.

![The checks of a pair with their worst cases, the details of the selected case, and the list of outages that were tried.](images/12-checks.png "Checks, details, and outages. Red is a problem, and blue is new or worth knowing."){small}

The middle part describes the selected case: the outage, the place, the element and time of each relay, and whether it is new. For zones it adds how far each zone trips along the line. If the backup carries less than 95% of the primary's current, it says how much, and that other sources feed the rest.

The list at the bottom holds every outage that was tried, the worst first. If you select a row, the fault appears on the diagram of the main window, with that outage applied. This shows you the currents behind the number.

### What "No trip" can mean {#no-trip}

With GSU_T1 out of service, the whole relay has **No trip** in this study. It looks alarming, so follow it to the end.

Without GSU_T1, SUBA has no source of its own. All current comes from SUBB and arrives at the fault by two ways: directly along circuit 1, and around through circuit 2 and SUBA. For a fault 99% of the way to SUBB, the direct way is 1% of a line and the way around is 199%. RG1 and RG4 are on the way around, where only 13 A and 17 A remain. Neither can trip.

RG2 at SUBB sees nearly all of the current and trips at once. After its breaker opens, the way around is the only one left, and both relays see about 1260 A. RG1 clears the fault in 0.3 s. The last part of the following output shows both moments. The two lists before it belong to the next paragraphs and to [Rule out an outage](#rule-out).

<!-- output: ch12_worst_cases.py -->
```output
161 results, the worst of each outage
67N against 67N, 1LG, worst first:
  1LG-A   79.375%             GSU_T1        -4680.042 s  too short
  1LG-A   100%, breaker open  nothing          0.948 s  good
  1LG-A   100%, breaker open  SOLAR_TIE_6_3    0.987 s  good
  1LG-A   100%, breaker open  PV_BESS_1        0.988 s  good
  1LG-A   100%, breaker open  LINE_4_5_230     1.818 s  good
  1LG-A   100%, breaker open  UNIT_1           2.408 s  good
  1LG-A   1%                  AUTO_T2                -  backup does not operate
Without GSU_T1 out and without UNIT_1 out:
  any 2LG-BC  1%                  nothing          0.300 s  good
  67N 2LG-BC  100%, breaker open  nothing          1.010 s  good
  67N 1LG-A   100%, breaker open  nothing          0.948 s  good
  any 3LG     1%                  nothing          0.300 s  good
  any LL-BC   1%                  nothing          0.300 s  good
  any 1LG-A   100%, breaker open  nothing          1.536 s  good
1LG at 99% of circuit 1 with GSU_T1 out:
  both breakers closed
    RG1_SUBA_L1  3I0     13 A  no trip
    RG4_SUBB_L2  3I0     17 A  no trip
    RG2_SUBB_L1  3I0   2663 A  Z1G in 0.000 s
  SUBB breaker open
    RG1_SUBA_L1  3I0   1258 A  Z2G in 0.300 s
    RG4_SUBB_L2  3I0   1261 A  67N in 1.474 s
```

This is *sequential clearing*, and it is normal on parallel lines. Vail reports the first moment as it is: with all breakers closed, neither relay of the pair trips. It doesn't know that RG2 changes the situation. You judge that, accept the case, and write a note.

The first list has another strange number, a margin of −4680 s for the ground overcurrent elements. It comes from the same outage, at 79% of the line. Both relays carry nearly the same current there, a hair above pickup, where their curves are almost vertical. The following figure shows why such a margin says little.

![Trip times of the two 67N elements against the place of the fault. With everything in service the backup is far above the primary. With GSU_T1 out the curves lie on top of each other.](figures/12-time-distance.svg "The 67N elements for 1LG faults along circuit 1.")

With everything in service, the curves are far apart. With the transformer out, they lie on top of each other, because the same current passes first RG4 and then RG1. Two equal curves with equal current can't coordinate. In this network, the zones clear the fault long before, so you can accept the case. If you rely on the overcurrent elements, for example when a voltage transformer fails, you need a lower time dial at RG1 or a higher one at RG4.

## Rule out, accept, or choose {#decide}

The search doesn't know which outages are possible in your network, and it can't judge what is acceptable. The following table compares the ways to tell it.

| Button | What it does | When to use it |
|---|---|---|
| **Rule Out...** | Takes an outage out of the contest for this pair, with a note. The next worst takes its place. | The outage can't happen, or the pair doesn't have to cover it. |
| **Bring Back** | Lets a ruled-out outage count again. | The reason is gone. |
| **Accept** | Keeps the result as the one that later results are compared with. | You looked at the case and know why it is as it is. |
| **Use as Worst** | Makes the selected outage the case of this check and type, whatever the search finds. | You want to keep another case than the worst. |

**Accept All** accepts every case of the study at once.

### Rule out an outage {#rule-out}

Ruling out belongs to one pair and counts for all its checks. The outage stays in the list with your note, so a reader sees that you considered it. You can't rule out the state with nothing out of service.

The second list in the previous output shows the effect. It marks the checks of the whole relay with `any`. With GSU_T1 and UNIT_1 both ruled out as an example, **Whole relay** has a worst margin of 0.300 s instead of **No trip**. The ground overcurrent elements have 0.948 s, which is the case of the [worked example](#example-pair).

> **Caution:** A generator that is out of service is an ordinary state. Rule out an outage because it can't occur, and not because its result is bad.

### Choose a case yourself

**Use as Worst** marks the case as chosen by you, and accepts it at the same time. Later searches leave it alone. **Use the Found** goes back to the result of the search.

To keep a case beside the worst one, right-click a check and choose **New Case...**. A case of your own can have any conditions and any fault, including a fault resistance and voltages from the power flow. The search never changes or deletes it.

### What an accepted result does {#accepted}

Accepting stores the result itself: the kind, the two elements, their times, and the margin. From then on, Vail solves each kept case again after every change of the model and compares. If anything differs, the case is marked **Changed**, and the details say what it was accepted with and what it has. A margin has to move by more than 0.001 s before that counts.

If a search finds that another outage has become the worst of a check, the accepted result and the notes are removed. They belonged to another case, so this one is marked **New**.

## When a result is out of date {#out-of-date}

There are two different questions after a change, and Vail treats them apart:

- **What is the result of this case?** Solving one fault takes little work, so Vail does it again at once. The numbers on screen are always those of the present model.
- **Is this still the worst case?** Only another search can tell. Until then, the pair says **search again**.

To know when the second question is open, the search leaves a fingerprint of everything that it depended on:

```cpp src/study/pairs.cpp
std::string signature_with(const edit::Study& study, const PairSettings& pair,
                           const std::string& network) {
    const auto& setup = study.cases.coordination;
    std::string text = network + std::to_string(margin_of(study.cases, pair)) + kSearchVersion;
    text += std::to_string(setup.buses_out) + (setup.two_out ? "two" : "one")
          + (setup.far_end_open ? "open" : "closed") + std::to_string(setup.ground_r_ohm);
    for (const auto& cell : matrix_of(study, pair)) text += cell.primary + "/" + cell.backup + ";";
    return hash_of(text + relays_text(study, {pair.primary_id, pair.backup_id}));
}
```

The text holds the electrical network, the smallest margin, the settings of the search, the ticks of the matrix, and the settings of both relays with any relay that they exchange signals with. Names, positions on the diagram, starting voltages, and the maximum load of lines are cleared first, because they change no fault. A hash shortens the text to a few characters for the study file. If the hash of the model differs from the stored one, the pair needs a search.

Turning on a type of fault that wasn't searched also makes the pair say **search again**.

The constant `kSearchVersion` changes when a new version of Vail calculates something differently. A study from an older version then says
**search again** as well.

The list of outages isn't saved. After you open a study file, the worst cases are there with their results solved anew, and the list returns with the next search.

## Coverage: how far each element sees {#coverage}

The checks of a pair say nothing about a zone 2 that misses the last tenth of its own line. **Coverage** answers that, for one relay at a time. It looks at every forward zone and every forward overcurrent element, and lists the instantaneous part of an overcurrent element by itself.

For each element, Vail reports two kinds of rows:

- For the line that the relay protects, the *least* that the element covers under any outage.
- For each line beyond, the *farthest* that the element reaches under any outage.

The following figure shows both for RG1 of the sample, each with its worst outage.

![Coverage of RG1. Z1P covers 80.2% of its line, Z2P 91.6%, Z2G 93.3%, and 67N 79.4%.](figures/12-coverage.svg "Coverage of RG1. Green is in order, red is a problem, and amber is worth knowing.")

What counts as a problem depends on the element. Vail says *no delay* for zone 1 and for anything faster than 0.1 s, because that leaves no time for the breakers beyond the line. The following table gives the rules.

| Element | On its own line | On a line beyond |
|---|---|---|
| No delay | A problem if it covers all of the line. | A problem if it reaches into it at all. |
| Zone with a delay | A problem if it covers less than all. | Never a problem by itself. |
| Overcurrent with a delay | Less than all is worth knowing. | Never a problem by itself. |

### How the reach is measured

Vail moves a bolted fault along the line from the end near the relay, through 13 places from 1% to 99%. The reach is up to the first place that the element misses, and halving finds it to within 0.25%. An element that sees all places covers 100%.

```cpp src/study/coverage.cpp
Real low = kPercents[count - 1], high = kPercents[count];
while (high - low > kEdge) {
    const Real middle = (low + high) / 2.0;
    (at(middle, e) ? low : high) = middle;
}
out[e] = low;
```

What an element sees after a gap doesn't count. The far end of circuit 2 is next to RG1 itself, so RG1 can see faults there again, and that has nothing to do with how far it reaches.

The search uses the same outages as the pairs, with two differences. It leaves out states in which no generator or inverter remains behind the relay, because the relay then has nothing to clear. And it has its own list of what you ruled out.

> **Limitation:** Coverage uses bolted faults only. A fault resistance that you enter for pairs doesn't apply here.

### Worked example: coverage of zone 1 and zone 2 {#example-coverage}

**Zone 1.** Circuit 1 has 0.012 + j0.08 per unit. With the base of 190.44 Ω, its magnitude is 0.08089 × 190.44 = 15.406 Ω. Z1P reaches 12.324 Ω at the angle of the line. For a bolted fault on its own line, a distance element measures the impedance up to the fault, whatever the sources do. The coverage is as follows:

$$ \frac{12.324}{15.406} = 80.0\% $$

Vail reports 80.2%, because it stops halving when the gap is under 0.25%, and the line charging in the model changes the measured impedance a little.

**Zone 2 without infeed.** Z2P reaches 19.256 Ω, which is 1.25 lines. If nothing else fed the fault, it would see 25% of circuit 2.

**Zone 2 with infeed.** At SUBB, current from the 230 kV side joins the current from RG1, as the following figure shows.

![A fault on circuit 2 at a fraction p from SUBB. Current from SUBB adds to the current of RG1, and raises the voltage that RG1 measures.](figures/12-infeed.svg "Infeed makes a fault look farther away.")

The relay divides its voltage by its own current $I_1$, but the voltage contains the drop of both currents on circuit 2. It measures the following:

$$ Z_\text{seen} = Z + p Z\, \frac{I_1 + I_\text{in}}{I_1} \tag{8} $$

At the edge of zone 2, this equals $1.25\, Z$. So the voltage at SUBA is $1.25\, X I_1$ there, and the voltage at SUBB is $0.25\, X I_1$. With $X$ = 0.08 for a line, $X_A$ = 0.185 behind SUBA, and $X_B$ = 0.21 behind SUBB, the two currents follow:

$$ I_1 = \frac{1}{1.25 X + X_A \left( 1 + \frac{1.25}{1 - p} \right)}, \quad I_\text{in} = \frac{1 - 0.25\, X I_1}{X_B} \tag{9} $$

The term with $1 - p$ is the current that flows from SUBA directly into the other end of circuit 2. Equation (12.8) then gives $p = 0.25\, I_1 / (I_1 + I_\text{in})$. Start with $p$ = 0.25 and repeat:

- With $p$ = 0.25, $I_1$ = 1.685 and $I_\text{in}$ = 4.601, so $p$ = 0.0670.
- With $p$ = 0.0670, $I_1$ = 1.877 and $I_\text{in}$ = 4.583, so $p$ = 0.0726.
- One more step gives 0.0725, and it stays there.

The infeed is 2.45 times the relay's own current, so the reach shrinks by the factor 3.45, from 25% to 7.2%. Vail finds 7.7% with the inverter out of service, as the following output shows. The small difference comes from the resistances and the loads, which the hand calculation leaves out.

<!-- output: ch12_coverage.py -->
```output
The line has 15.406 ohms
Zone 1 by hand covers 80.0% of the line
Zone 2 without infeed reaches 25.0% into the next one
  step 1: I1 1.6854  infeed 4.6014  reach 6.70%
  step 2: I1 1.8767  infeed 4.5832  reach 7.26%
  step 3: I1 1.8714  infeed 4.5837  reach 7.25%
  step 4: I1 1.8715  infeed 4.5837  reach 7.25%
Zone 2 with infeed, by hand: 7.2%, infeed factor 3.45
Vail, PV_BESS_1 out: Z1P covers 80.2% of LINE_2_3_CKT1
Vail, PV_BESS_1 out: Z1P covers 0.0% of LINE_2_3_CKT2
Vail, PV_BESS_1 out: Z2P covers 100.0% of LINE_2_3_CKT1
Vail, PV_BESS_1 out: Z2P covers 7.7% of LINE_2_3_CKT2
Vail, the worst of all outages:
  Z1P covers 80.2% with nothing out: good
  Z2P covers 91.6% with GSU_T1 out: does not cover its line
  Z2G covers 93.3% with GSU_T1 out: does not cover its line
```

The last lines of the output have a surprise. Zone 2 is set to 125% of the line, yet Z2P covers only 91.6% with GSU_T1 out. The impedance is right, but the current is not enough. As in [What "No trip" can mean](#no-trip), the current through RG1 goes to zero as the fault approaches SUBB. It falls below the least current of the zone, 10% of 800 A, before the fault reaches the end of the line.

> **Key idea:** Outages with strong infeed shorten the reach beyond the line, and outages without a local source shorten it on the line itself. One setting has to survive both, so one fault isn't enough to prove it.

### Maximum load {#load}

A zone with a long reach can see heavy load as a distant fault. To check that, give a line its **Maximum load**: the MVA that the relays have to let through, the largest angle of the current, and the lowest voltage that goes with it. The impedance of that load is as follows, with $V$ in per unit of the rated voltage:

$$ Z_\text{load} = \frac{(\text{kV})^2 \cdot V}{\text{MVA}} \tag{10} $$

For example, 200 MVA at 0.9 per unit on a 138 kV line is 19 044 × 0.9 / 200 = 85.7 Ω. Vail takes the current as that of the MVA at rated voltage, so a lower voltage makes the impedance smaller and the check stricter.

For each phase zone and phase overcurrent element that trips, Vail raises the load until the element picks up, and reports that load in percent of the maximum. At 100% or less, the element trips for load, and that is a problem. The check covers load in both directions, 17 angles between the limits, the blinders of the zone, its least current, and elements that enable it.

Lines without a maximum load aren't checked. The sample has none entered. **Check maximum load** turns the check off for the whole study file.

## The pages of the coordination window {#pages}

The right side of the coordination window draws what the numbers mean. All four pages follow the selected case.

### Curves {#curves}

**Curves** plots time against current on logarithmic axes. Each curve belongs to one overcurrent element, and the dashed line marks the current that its relay measures. The strip under the chart has the times and the margin.

Currents at different voltages aren't comparable. The voltage selector chooses a level, and Vail refers all currents to it. You can drag a selected curve to change its pickup or time dial, and the margins follow.

In the following picture, both relays have the same settings, so the curves coincide. The margin of 1.010 s is entirely due to the different currents. A margin on a curve chart holds only for the currents that are marked.

![The two 67N curves with the currents of both relays marked.](images/12-curves.png "The same curve twice, with different currents. RG1 measures 2.1 kA, and RG4 1.0 kA.")

### Reach {#reach-page}

**Reach** draws the zones in the impedance plane, with the line and the impedance that the relay measures for the fault.

For a pair, the zones of the primary are drawn from the end of the backup's line, so both appear in one picture as seen from the backup. The fault itself can look farther away than it is, because of infeed. The text under the chart says so. Other buttons add the load area, the blinders, and the path of the measured impedance as the fault moves along the line.

The following picture shows zone 1 of RG1 and zone 2 of RG4.

![Zone 1 of RG1 and zone 2 of RG4 in one diagram, seen from RG4.](images/12-reach.png "Zone 1 of the primary begins where the backup's line ends.")

### Times {#times-page}

**Times** plots the time of each element against the place of the fault. The picture starts with the line of the backup and continues with the line of the primary, so you see the whole path.

![Trip times along circuits 1 and 2, with the area of too short a margin in red.](images/12-times.png "First trips of RG4, the primary, and RG1, the backup, with LINE_4_5_230 out. The red area has too little time.")

In this picture, RG4 is the primary for faults on circuit 2, and RG1 is the backup. Near SUBA, at the right edge, RG4 trips after 0.3 s and zone 1 of RG1 trips at once. With LINE_4_5_230 out, little infeed is left at SUBB. The red area marks where the margin is too short, and the text below gives the least time between the two.

Vail solves the fault at 1%, at every 5%, and at 99%, and then halves the gaps where something changes, down to 0.2%. In addition to a check, the page can show **Every relay that trips**, up to eight, or all elements of one relay. The time axis is logarithmic but has a zero at the bottom, so that zone 1 has a place.

### This Fault {#this-fault}

**This Fault** lists everything that operates for the fault on screen, the fastest first. Open it if you want to know what happens, and not how two elements compare.

![The list of all elements that operate for one fault.](images/12-this-fault.png "Every element that operates, with the relay time and the time at which the breaker is open."){small}

**Relay time** is the time used in margins. **Breaker open** adds the breaker time of the relay. All times are for the moment of the fault, with all breakers still closed.

## Damage curves {#damage}

Relays have one more duty: they have to clear a fault before equipment is damaged. A damage curve gives the time that equipment withstands a current. If a relay curve is below and to the left of it, the relay is fast enough. You add damage curves of lines and transformers to **Curves** with the **+** button, after you enter a conductor size or a self-cooled rating.

### Conductors {#conductor}

A fault heats a conductor so fast that almost no heat escapes. All the energy $I^2 R t$ goes into raising the temperature. Because the resistance itself rises with temperature, the integral gives a logarithm. Vail uses the formulas of ICEA P-32-382 (Insulated Cable Engineers Association), with the area $A$ in circular mils and the temperatures in °C:

$$ \begin{aligned} \left( \frac{I}{A} \right)^2 t &= 0.0125 \log_{10} \frac{T_2 + 228}{T_1 + 228} \quad \text{(aluminum)} \\ \left( \frac{I}{A} \right)^2 t &= 0.0297 \log_{10} \frac{T_2 + 234}{T_1 + 234} \quad \text{(copper)} \end{aligned} \tag{11} $$

$T_1$ is the temperature before the fault, and $T_2$ the highest that you allow. The right side is constant for a conductor, so $I^2 t$ is constant, and the curve is a straight line on logarithmic axes. The code is as short as the formula:

```cpp src/protection/damage.cpp
const Real i2t = (copper ? 0.0297 : 0.0125) * std::log10((limit_c + zero_c) / (start_c + zero_c));
const Real one_second = kcmil * 1000.0 * per_phase * std::sqrt(i2t);
return {{one_second / std::sqrt(10.0), 10.0}, {one_second * 10.0, 0.01}};
```

The two points are the ends of the line: 10 s and 0.01 s. Vail draws nothing above 10 s, because over longer times the heat that escapes counts. For a bundle, the areas of the conductors in a phase add up.

### Transformers {#transformer}

For a transformer, Vail follows IEEE C57.109, the guide for how long transformers withstand through faults. The curve has two parts:

- **Thermal.** A fixed curve in multiples of the rated current of the self-cooled rating. It passes through 2 times for 1800 s, 3 times for 300 s, 4.75 times for 60 s, 6.3 times for 30 s, 11.3 times for 10 s, and 25 times for 2 s.
- **Mechanical.** The forces on the windings grow with the square of the current, and repeated faults wear the insulation. For large currents, the limit is 2 s at the largest through-fault current $I_\text{max}$.

The mechanical part is another line of constant $I^2 t$:

$$ t = 2\ \text{s} \times \left( \frac{I_\text{max}}{I} \right)^2 \tag{12} $$

Where it begins depends on the size of the transformer and on the check box **Through faults are frequent, so mechanical damage counts**, as the following table shows.

| Self-cooled rating | Faults are frequent | Faults are rare |
|---|---|---|
| Up to 0.5 MVA | thermal part only | thermal part only |
| 0.5 to 5 MVA | from 70% of $I_\text{max}$ | thermal part only |
| 5 to 30 MVA | from 50% of $I_\text{max}$ | thermal part only |
| Above 30 MVA | from 50% of $I_\text{max}$ | from 50% of $I_\text{max}$ |

The largest current is the rated current divided by the transformer's impedance in per unit of its own rating. Above 5 MVA, Vail also solves a 3LG fault on either side and takes the smaller limit, because the system adds impedance of its own.

For a delta-wye transformer with a grounded wye, a 1LG fault on the wye side shows only $1/\sqrt{3}$ as much current on the delta side, in per unit. The winding carries its full current all the same. Vail draws the curve a second time for such faults, dashed and shifted by that factor, for relays on the delta side.

> **Limitation:** Damage curves exist for lines and two-winding transformers. A three-winding transformer has none.

### Worked example: a conductor and a transformer {#example-damage}

**The conductor.** Circuit 1 gets a 336.4 kcmil aluminum conductor that starts at 75 °C and may reach 200 °C. Equation (12.11) gives the constant:

$$ 0.0125 \log_{10} \frac{200 + 228}{75 + 228} = 0.0125 \times 0.1500 = 0.001875 $$

The current for one second is 336 400 × √0.001875 = 14 567 A. At 12 000 A, the conductor withstands the fault for (14 567 / 12 000)² = 1.474 s.

Phase currents in the sample stay below 5 kA on this line, so the conductor has a wide margin. The check matters for small taps near strong sources.

**The transformer.** GSU_T1 gets a self-cooled rating of 100 MVA, which is 418.4 A at 138 kV. Its impedance of 0.065 per unit allows 15.4 times that. The system allows less: the largest through fault is 2261 A, or 5.40 times the rated current. The transformer is above 30 MVA, so the mechanical part starts at half of that, 1130 A. At 2000 A, equation (12.12) gives 2 × (2261 / 2000)² = 2.556 s.

The following figure shows both curves with the 67P element of RG1.

![Damage curves of the conductor and of GSU_T1, with the 67P curve of RG1.](figures/12-damage.svg "A relay protects equipment whose damage curve is above and to the right of its own curve.")

The curve of 67P stays below that of the conductor up to about 16 kA. The transformer is different: above 1130 A, its limit drops to 8 s and less, while 67P needs more time. RG1 looks into the line and not into the transformer, so this isn't its task. A relay on the transformer needs a lower pickup or a shorter time. The output of the script is as follows.

<!-- output: ch12_damage.py -->
```output
Conductor: (I/A)^2 t = 0.001875, 14567 A for one second
  at 12000 A: hand 1.474 s, Vail 1.474 s
Transformer: rated 418.4 A, largest through fault 2261 A or 5.40 times
  at 2000 A: hand 2.556 s, Vail 2.556 s
      837 A   1800.0 s
     1130 A    476.3 s
     1130 A      8.0 s
     1255 A      6.5 s
     1987 A      2.6 s
     2261 A      2.0 s
```

## Check the numbers yourself {#check}

The four scripts of this chapter print the numbers above. Run them from the repository folder, as in the following example:

```powershell
python docs/guide/examples/ch12_pair.py
python docs/guide/examples/ch12_worst_cases.py
python docs/guide/examples/ch12_coverage.py
python docs/guide/examples/ch12_damage.py
```

The same search is available to your own scripts. The following lines find, rule out, list, and accept from Python:

```python
pair = study.pairs["RG1_SUBA_L1", "RG4_SUBB_L2"]
pair.find_worst(buses_out=1, far_end_open=True)
pair.rule_out([study.transformers["GSU_T1"]], note="Covered by the breaker at SUBB")
for result in pair.results().problems:
    print(result.check, result.type, result.at, result.result)
pair.accept()
```

`find_worst` returns every outage that it tried, and `results` returns the worst cases and your own. [Python](16-python.md) has the rest.

## What isn't covered {#limits}

The search for worst cases doesn't include the following:

- A breaker that fails to open, and the breaker-failure relay that then acts.
- A bus that is split, with its lines divided over two sections.
- A parallel line that is out of service and grounded at both ends, which changes the zero-sequence current of its neighbor.
- Outages of loads, shunts, and grounding banks. If one matters, add a case of your own.

## Where to find it in the code {#code}

The following table lists the files of this chapter.

| File | What it holds |
|---|---|
| `src/protection/pairs.cpp` | finding pairs, the trip matrix, and judging one fault |
| `src/study/pairs.cpp` | the search, the stored worst cases, ruling out, and the fingerprint |
| `src/study/search_common.cpp` | which outages are near, and what the fingerprint contains |
| `src/study/coverage.cpp` | coverage and maximum load |
| `src/study/trip_times.cpp` | times along a path of lines |
| `src/protection/damage.cpp` | damage curves |
| `src/protection/coordination.cpp` | curves, outlines of zones, and where a relay stands |
| `src/app/pair_cases.cpp` | the **Study** panel of the coordination window |
| `src/app/coordination_panel.cpp` | the four pages with charts |

## What to remember

- A backup looks at the bus where the primary stands. The margin is the difference of the relay times, and it has to have room for the breaker.
- The search tries outages, fault types, and places, with more places where an element changes its answer. It keeps one worst case for each check and type.
- **No trip** on parallel lines is often sequential clearing. Look at the currents before you change a setting.
- Accepted results are compared after every change. **search again** means that another case may have become the worst.
- Coverage depends on infeed and on the least current as much as on the reach setting.

Next, [Cases and studies](13-cases-and-studies.md) shows how Vail stores outages and changes, and how it applies them to the network before it solves.
