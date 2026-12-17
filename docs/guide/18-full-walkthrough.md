# A complete study, step by step

This chapter takes one relay through a complete check, from the load that it must ignore to the backup that helps when it fails. You do each step by hand
first, and then compare with Vail. Each step uses something from an earlier chapter, so the chapter is also a review.

> **In this chapter:** You learn how to do the following:
>
> - Calculate a fault on a line from three entries of an impedance matrix.
> - Predict what a relay measures, and when it trips.
> - Find a gap in the backup protection, and explain it.
> - Choose a new setting by hand, and prove it with a search.

## The task

The relay is `RG1_SUBA_L1` in the sample network. It protects `LINE_2_3_CKT1` from its end at bus 2, SUBA. Its backup is `RG4_SUBB_L2`, at the far end of the parallel
line. If `RG1_SUBA_L1` or its breaker fails, `RG4_SUBB_L2` has to stop the current that comes through the second line. The following figure shows the questions, in order.

![Six steps: load, fault, relay, time, backup, and change.](figures/18-steps.svg "The steps of this chapter")

You need the following settings, which are the same for all four relays:

| Element | Setting | In primary values |
| --- | --- | --- |
| Zone 1 | 80% of the line, no delay | 12.32 Ω |
| Zone 2 | 125% of the line, 0.30 s | 19.26 Ω |
| `67P` | 5 A secondary, dial 1.5, very inverse | 800 A |
| `67N` | 1.5 A secondary, dial 1.2, very inverse | 240 A |

The current transformers have a ratio of 160, so 5 A secondary is $5 \cdot 160 = 800$ A primary.

At 138 kV, the bases are $Z_\text{base} = 138^2/100 = 190.44\ \Omega$ and $I_\text{base} = 100\,000/(\sqrt{3} \cdot 138) = 418.37$ A.
[Per unit](04-per-unit.md#example-bases) explains both.

## Step 1: check the load

A relay must not trip for load. The power flow gives 55.9 MVA into the line at bus 2, where the voltage is 1.004 per unit. So the current is as follows:

$$I = \frac{0.559}{1.004} \cdot 418.37 = 233\ \text{A} \tag{1}$$

The pickup of 800 A is 3.4 times that. If the second line goes out, its load moves to this one. Twice 233 A is 466 A, still well below pickup.

## Step 2: calculate the fault {#step-fault}

The fault is a three-phase one, 30% of the way along the line. Building the matrix again with a bus at that place works, and it's what Vail does. By hand there is a shorter way, which
uses only the impedance matrix of the healthy network.

A current that you inject at a place $m$ along a line reaches the two ends in the shares $1-m$ and $m$. From that follows the impedance at the fault:

$$Z_{ff} = (1-m)^2 Z_{22} + m^2 Z_{33} + 2m(1-m) Z_{23} + m(1-m)\, z_\ell \tag{2}$$

$Z_{22}$, $Z_{33}$, and $Z_{23}$ are entries of the positive-sequence impedance matrix, and $z_\ell$ is the impedance of the line. At $m = 0$ the formula gives $Z_{22}$, and at $m = 1$ it gives $Z_{33}$, as
it should.

### Worked example: the fault current {#example-fault}

The matrix of the sample network, with its generators and the capacitor but without loads and inverter, has the following entries:

$$\begin{aligned} Z_{22} &= 0.004540 + j0.109037 \\ Z_{23} &= 0.002533 + j0.092465 \\ Z_{33} &= 0.005634 + j0.112369 \end{aligned}$$

With $m = 0.3$ and $z_\ell = 0.012 + j0.08$, equation (18.2) becomes the following sum:

$$Z_{ff} = 0.49\, Z_{22} + 0.09\, Z_{33} + 0.42\, Z_{23} + 0.21\, z_\ell = 0.00632 + j0.11918$$

Its size is 0.11934 per unit. The voltage before the fault is 1 per unit, so the current is as follows:

$$I_f = \frac{418.37}{0.11934} = 3506\ \text{A}$$

Vail gives 3,504 A without the inverter. The difference of 1 A is line charging: equation (18.2) keeps all of it at the ends of the line, and Vail divides it between the two pieces. If you build the matrix with the seventh
bus and divide the charging, you get 3,504.49 A, the same value as Vail.

### Add the inverter

With the inverter at bus 6, Vail gives 3,811 A, about 9% more. You can't get this from the impedance matrix alone. An inverter holds its current within a limit, and its current depends on the voltage, so Vail repeats
the solution until both agree. [Short circuit](09-short-circuit.md) describes the method.

## Step 3: find what the relay sees {#step-relay}

The relay doesn't measure the fault current. It measures the current in its own line end, and the voltage at its own bus.

### Worked example: voltage, current, and impedance {#example-relay}

The voltage at bus 2 falls in proportion to the impedance between bus 2 and the fault:

$$\begin{aligned} Z_{2f} &= (1-m) Z_{22} + m Z_{23} = 0.00394 + j0.10407 \\ V_2 &= 1 - \frac{Z_{2f}}{Z_{ff}}, \qquad |V_2| = 0.1282 \end{aligned}$$

This voltage drives the current through 30% of the line:

$$I_2 = \frac{0.1282}{0.3 \cdot 0.08090} \cdot 418.37 = 2210\ \text{A}$$

The relay divides its voltage by its current. What remains is the impedance of the line up to the fault:

$$Z_\text{relay} = 0.3 \cdot 0.08090 \cdot 190.44 = 4.62\ \Omega \ \angle\ 81.5\degree$$

Vail gives 2,213 A and 4.619 Ω at 81.47°.

### Why distance protection works

Now look at the effect of the inverter. The current rises from 2,213 A to 2,314 A, and the impedance stays at 4.62 Ω. That is the strength of distance protection: the result depends on where the fault is, and
hardly on how strong the sources are.

## Step 4: find when it trips {#step-time}

The impedance of 4.62 Ω is inside zone 1, with its reach of 12.32 Ω. So the relay trips without delay. The breaker needs 0.05 seconds more, and then the current from this end is gone.

If the distance elements were blocked, the overcurrent element would have to do it.

### Worked example: time of the overcurrent element {#example-time}

The current is $M = 2209.7/800 = 2.762$ times pickup. The IEEE very inverse curve has the constants $A = 19.61$, $B = 0.491$, and $P = 2$:

$$t = 1.5 \left( \frac{19.61}{2.762^2 - 1} + 0.491 \right) = 1.5 \cdot (2.958 + 0.491) = 5.17\ \text{s}$$

Vail gives 5.16 seconds, because its current is 3 A higher. With the inverter, 2,314 A give 4.73 seconds. A difference of 5% in current makes 9% in time: the curve is steep near pickup.

## Step 5: check the backup {#step-backup}

Suppose that the fault is near bus 2, and the breaker there fails to open. The relay `RG4_SUBB_L2` sits at bus 3 and looks through the second line toward bus 2. Its zone 2 reaches 19.26 Ω. The second line
takes 15.41 Ω of that, so you might expect it to see the first quarter of line 1. It doesn't.

The reason is *infeed*. The generator `UNIT_1` also feeds the fault, through bus 2. Its current raises the voltage at bus 2, but it doesn't pass through the backup. So the backup measures too much:

$$Z_\text{backup} = z_\ell + \frac{V_2}{I_\text{backup}} \tag{3}$$

### Worked example: what the backup measures {#example-backup}

For a fault at 10% of line 1, the same formulas as in step 3 give $|V_2| = 0.0527$ and $|V_3| = 0.1674$. The current of the backup is as follows:

$$I_\text{backup} = \frac{V_3 - V_2}{z_\ell}, \qquad |I_\text{backup}| \cdot 418.37 = 593\ \text{A}$$

It measures $V_3 / I_\text{backup}$, which is 22.5 Ω. That is outside zone 2. The 593 A are also below the pickup of 800 A, so `67P` doesn't help either. Vail agrees: no element of `RG4_SUBB_L2` operates.

### The gap

With the inverter, the value is 21.3 Ω, and the result is the same. The following figure shows the whole picture.

![The impedance that the backup measures rises steeply with the distance of the fault, and crosses the zone 2 reach at about 7 percent.](figures/18-backup-reach.svg "What `RG4_SUBB_L2` measures for a three-phase fault on line 1, with both generators in service")

The backup covers only the first 7% of line 1, not 25%.

> **Key idea:** A backup that looks past another bus sees less than its setting says, because of the current that enters on the way. Compare its reach with a calculated fault, never with the length of the line alone.

An engineer has several ways to close this gap: a third zone with a longer reach and delay, or breaker failure protection at bus 2, which opens the other breakers there. Each has its own side effects.
[Coordination](12-coordination.md) describes how Vail searches for such gaps by itself.

## Step 6: change a setting, and prove it {#step-change}

The ground elements have time to spare. For a ground fault at the far end of line 1, with the breaker there already open, `67N` of the primary operates in 0.888 s. The backup needs 1.836 s. The margin is 0.948 s, and 0.300 s is
required. How far can you lower the time dial of the backup?

### Worked example: the smallest time dial {#example-dial}

The time of the curve is proportional to its dial. So the smallest dial that keeps the margin is as follows:

$$T_D = 1.2 \cdot \frac{0.888 + 0.300}{1.836} = 0.776$$

Round it up to 0.8. The backup then operates in $1.836 \cdot 0.8 / 1.2 = 1.224$ s, with a margin of 0.336 s. A dial of 0.6 would give 0.918 s, and a margin of only 0.030 s.

### Compare, and search

The following figure shows both choices.

![Time curves of the ground element for three dials. The dots for the backup are at 1.836, 1.224, and 0.918 seconds, and the primary is at 0.888 seconds.](figures/18-dial.svg "`67N` with three time dials. Each relay has its own current, so each dot is on its own place of the curve.")

One fault proves nothing about the others. So the last step is a search. Vail tries faults along the line, with the far breaker closed and open, and returns the worst. With everything in service, the worst margin of this check is 0.336 s for a dial of
0.8. The fault that you chose by hand was the worst one.

> **Important:** The search also tries outages, and some of those give other results. [Coordination](12-coordination.md) shows the case with `GSU_T1` out of service, where the primary sees so little ground current that it takes longer than the
> backup. A real study has to decide about each of them.

## Run all of it

The following script does every step of this chapter. It builds the matrix from the data of the lines, uses the formulas from the text, and asks Vail for the same values:

```powershell
python docs/guide/examples/ch18_walkthrough.py
```

It prints the following:

<!-- output: ch18_walkthrough.py -->
```output
Bases: 190.44 ohm, 418.37 A

                                           by hand        Vail
  Z22 = 0.004540+0.109037j, Z23 = 0.002533+0.092465j, Z33 = 0.005634+0.112369j
Impedance at the fault, R                   0.0063      0.0063  pu
Impedance at the fault, X                   0.1192      0.1192  pu
Three-phase fault current                3505.5794   3504.4853  A
  With the inverter: 3811.3 A
  Voltage at bus 2 = 0.12818 pu
Current at the relay                     2209.6792   2212.9870  A
Impedance at the relay                      4.6217      4.6194  ohm
Angle of it                                81.4692     81.4701  deg
67P, multiple of pickup                     2.7621      2.7662  
67P, time                                   5.1737      5.1584  s
  With the inverter: 2314.0 A, 4.730 s, 4.6195 ohm

Fault at 10% of the line, what operates
  RG1_SUBA_L1  Z1P      1.54 ohm  0.000 s
  RG1_SUBA_L1  Z2P      1.54 ohm  0.300 s
  RG1_SUBA_L1  67P    2731.0 A    3.498 s
  By hand: V2 = 0.05273, V3 = 0.16742, backup measures 22.48 ohm, 593.3 A
  Fault at  1%: the backup measures 15.87 ohm, zone 2 operates
  Fault at  4%: the backup measures 17.53 ohm, zone 2 operates
  Fault at  6%: the backup measures 18.71 ohm, zone 2 operates
  Fault at  7%: the backup measures 19.33 ohm, zone 2 does not operate
  Fault at 10%: the backup measures 21.32 ohm, zone 2 does not operate
  Fault at 20%: the backup measures 29.90 ohm, zone 2 does not operate

Load in the line: 55.9 MVA, 233 A, pickup 800 A is 3.4 times that

1LG at the far end, breaker there open: 0.888 s and 1.836 s, margin 0.948 s
Smallest dial for 0.300 s: 1.2 * (0.888 + 0.300) / 1.836 = 0.776
Dial 0.6: by hand 0.918 s, Vail 0.918 s, worst margin with nothing out 0.030 s, too short
Dial 0.8: by hand 1.224 s, Vail 1.224 s, worst margin with nothing out 0.336 s, good
```

The lines at the top are calculated without the inverter, so that the two columns compare the same network.

## Do it in the application

To repeat the study with the mouse, follow these steps:

1. Open the sample, and press **F5**. Read the flow at bus 2.
2. Press **F**, and click `LINE_2_3_CKT1`. Set **Distance** to 30%, and choose **3LG**.
3. Click the **Relays** tab, and compare the times of `RG1_SUBA_L1` with step 4.
4. Set **Distance** to 10%. In the list, `RG4_SUBB_L2` has no time.
5. Press **F7**, choose **Reach**, and select `RG4_SUBB_L2`. The cross is outside of the larger circle.
6. In the **Relays** panel, double-click `67N` of `RG4_SUBB_L2`, and change its time dial to 0.8.
7. In the coordination window, start a study for the line, and click **Find Worst Cases**.
8. In the main window, press **Ctrl+Z** to take the change back.

To keep the study and send it to someone, continue as follows:

1. Press **Ctrl+S**, and save the study as a `.vail` file.
2. Click **File > Issue Study...** Vail [writes the results along with the study](14-study-files.md#issue). It first lists what isn't ready, such as results that nobody
   accepted.

## What to remember

- Three entries of the impedance matrix and the line impedance give every fault on that line.
- A relay sees its own bus and its own line end, nothing else. Work those out first.
- Distance elements barely notice how strong a source is. Overcurrent elements do.
- Infeed shortens the reach of a backup.
- Calculate a setting for one fault, then search for a worse one.

Next, [Limits and assumptions](19-limits.md) lists what stands between these numbers and a real system.
