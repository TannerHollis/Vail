# Distance, differential, and pilot schemes

An overcurrent element knows how much current flows, but not where the fault is. A distance element estimates where. It divides voltage by
current, and the result is proportional to the length of line up to the fault. This chapter explains that division, the shapes that decide
whether a fault is inside a zone, and the schemes that use both ends of a line.

> **In this chapter:** You learn how to do the following:
>
> - Calculate what a phase loop and a ground loop measure, and why the ground loop needs $k_0$.
> - Set reaches in primary and secondary ohms, and test a point against a circle or a quadrilateral.
> - Predict how fault resistance, infeed, and a parallel line move the measured impedance.
> - Follow a pilot scheme, a line differential element, and a fault that clears breaker by breaker.

The chapter uses the relay `RG1_SUBA_L1` of the sample network, which looks from bus 2 into line 1. If you haven't read
[Relays and overcurrent elements](10-relays-and-overcurrent.md), then start there for places, transformers, and directions.

## What a loop measures

A bolted fault makes the voltage at the fault zero. The voltage at the relay is then the drop along the line, which is the line impedance
up to the fault times the current. Divide one by the other, and the current cancels out. Only the impedance is left.

A fault can involve any phases, so a relay does this division for six *loops*. Three of them are between phases, and three are from a phase
to ground.

### Phase loops

Take the phases A and B. The fault is at a fraction $m$ of the line, so each phase has the impedance $m Z_1$ for the difference of their
currents. Everything that both phases have in common, including ground current, cancels in the subtraction. The loop AB measures the
following:

$$Z_{AB} = \frac{V_a - V_b}{I_a - I_b} = m Z_1 \tag{1}$$

The loops BC and CA work the same way. For a three-phase fault, all three loops measure $m Z_1$. For a fault between two phases, only their
own loop does.

### Ground loops {#ground-loops}

In a fault from A to ground, the current returns through the earth and the shield wires. That path has the zero-sequence impedance, which is
about three times larger. To find what the relay has to divide by, write the voltage as the sum of the three sequence drops, with
$Z_2 = Z_1$ for a line:

$$V_a = m \left( Z_1 I_1 + Z_1 I_2 + Z_0 I_0 \right) + R_F I_F$$

Add and subtract $Z_1 I_0$. The first three terms become the phase current, because $I_1 + I_2 + I_0 = I_a$:

$$V_a = m Z_1 \left( I_a + \frac{Z_0 - Z_1}{Z_1} I_0 \right) + R_F I_F$$

The factor of $I_0$ is a property of the line. It's usually written as $3 k_0$, which gives the equation of a ground loop:

$$Z_{AG} = \frac{V_a}{I_a + 3 k_0 I_0}, \qquad k_0 = \frac{Z_0 - Z_1}{3 Z_1} \tag{2}$$

The following figure shows the same circuit. The phase current meets $Z_1$, and its zero-sequence part also meets the extra $Z_0 - Z_1$.

![The circuit from the relay to a fault from phase A to ground, with the line impedance, the extra zero-sequence impedance, and the fault resistance.](figures/11-ground-loop.svg "What a ground loop includes")

In the settings window, the button **k0 from the Line** calculates $k_0$ from the line data. It's a complex number: if $Z_0$ and $Z_1$
have different angles, then $k_0$ has an angle as well.

> **Caution:** Relay manufacturers define this factor in different ways. Some use $Z_0 / Z_1$, and others use separate factors for
> resistance and reactance. Convert the setting of your relay to equation (11.2) before you enter it.

### The parallel line

Lines 1 and 2 run side by side, and their zero-sequence currents couple. The current in line 2 adds a voltage in line 1 that line 1's own
current doesn't explain. A relay that knows the current of the parallel line can include it:

$$Z_{AG} = \frac{V_a}{I_a + 3 k_0 I_0 + 3 k_{0m} I_{0,\text{par}}}, \qquad k_{0m} = \frac{Z_{0m}}{3 Z_1} \tag{3}$$

Vail uses the extra term only if the zone has a parallel line, and only while the relay's own $I_0$ is at least 95% of that of the parallel
line. Without this limit, the relay on the healthy line could trip for a fault on the other one. The following excerpt computes the
loops for both kinds of zone.

```cpp src/protection/protection_engine.cpp
for (std::size_t p = 0; p < 3; ++p) {
    const Complex i_comp = i_pri_a[p] + 3.0 * dz.k0_factor * i0_pri_a
        + 3.0 * dz.k0m_factor * i0_par_pri_a;
    const bool phases = dz.loop_type == DistanceLoopType::Phase21P;
    const bool enough = std::abs(i_pri_a[p]) >= least_amps
        && (!phases || std::abs(i_pri_a[(p + 1) % 3]) >= least_amps);
    op.loops_pri_ohms[p] = !enough                   ? Complex{1e6, 1e6}
                           : phases                  ? ev.z_phase_loops_pri_ohms[p]
                           : std::abs(i_comp) > 1e-3 ? v_pri_v[p] / i_comp
                                                     : Complex{1e6, 1e6};
}
```

An impedance of a million ohms stands for "nothing to measure". It's outside every practical zone.

In the settings of a ground zone, choose the line under **Parallel line**. The list has the lines that are
[coupled](06-network-model.md#mutual-coupling) with the one of the relay, and Vail calculates $k_{0m}$ from all sections between the two.
A zone can take the current of one line, so choose the one with the strongest
coupling if there are several. If you change the coupling later, the factor stays, as it would in the relay. To take the new one, click **k0m from the Coupling**. In a
script, the two settings are `zone.parallel_line` and `zone.k0m_factor`. The ground zones of the sample network have both.

### Worked example: two loops by hand {#example-loops}

Line 1 has $Z_1 = 0.012 + j0.080$ and $Z_0 = 0.036 + j0.240$ per unit. The base impedance at 138 kV and 100 MVA is 190.44 Ω, so
$Z_1 = 2.285 + j15.235$ Ω, or 15.406 Ω at 81.47°. Since $Z_0 = 3 Z_1$, the factor $k_0$ is $2/3$. The sample stores 0.667.

**Loop AG.** A single-line-to-ground (1LG) fault is at 50% of the line. The relay has the following values:

- $V_a$ is 26,121 V at −4.73°.
- $I_a$ is 1,963.8 A at −86.33°.
- $I_0$ is 682.7 A at −86.11°. In the parallel line, it's 36.7 A at −85.10°.

With $3 k_0 = 2.001$ and $3 k_{0m} = Z_{0m} / Z_1 = 1.745$ at 1.2°, all terms have almost the same angle. Their sizes add up as follows:

$$I_\text{loop} \approx 1963.8 + 2.001 \cdot 682.7 + 1.745 \cdot 36.7 = 3393.9\ \text{A}$$

The angle of the sum is −86.20°. The division gives the impedance:

$$Z_{AG} = \frac{26121 \angle -4.73°}{3393.9 \angle -86.20°} = 7.697 \angle 81.47°\ \Omega$$

Half of the line is 7.703 Ω. The gap of 0.07% comes from the line charging: it carries a little current that the division doesn't account
for. With the charging set to zero, the two values agree.

**Loop AB.** A line-to-line fault between A and B is at 30% of the line:

$$Z_{AB} = \frac{18506 \angle 23.82°}{4006.1 \angle -57.65°} = 4.619 \angle 81.47°\ \Omega$$

Here, 30% of the line is $0.3 \cdot 15.406 = 4.622$ Ω.

## Zones and their reach

A *zone* is an area on the plane of resistance $R$ and reactance $X$, together with a delay. If the impedance of a loop is inside, then the
zone picks up. The following table shows how zones are commonly set.

| Zone | Usual reach | Usual delay | Purpose |
| --- | --- | --- | --- |
| Zone 1 | 80% to 90% of the line | None | Trips at once for faults that are certainly on this line |
| Zone 2 | At least 120% of the line | 0.3 s to 0.5 s | Covers the rest of the line, and backs up the next bus |
| Zone 3 | Beyond the next line, or behind | 1 s or more | Remote backup, or a block in a pilot scheme |

Zone 1 stops short of the far bus because measurements have errors. A relay can't tell the end of this line from the start of the next one.
Zone 2 goes past the bus for the same reason, and its delay gives the relays beyond the bus time to trip first. The delay doesn't depend on
how far inside the zone the fault is.

### Primary and secondary ohms

A relay divides secondary volts by secondary amperes. Its ohms differ from those of the line by the ratios of the current transformer (CT)
and the voltage transformer (VT):

$$Z_\text{secondary} = Z_\text{primary} \cdot \frac{n_\text{CT}}{n_\text{VT}} \tag{4}$$

In **Ohms are**, you choose the kind that you enter. When you change the choice, Vail converts all ohms of the zone, and the zone itself
stays the same. In a script, call `zone.convert_ohms("secondary")`. Charts are always in primary ohms.

### Worked example: reaches in both kinds of ohms {#example-reach}

The zones of `RG1_SUBA_L1` reach 80% and 125% of line 1. The CTs are 800/5 and the VTs are 138 kV to 115 V, so the factor in equation
(11.4) is $160 / 1200 = 0.13333$. The results are as follows:

| Zones | Primary | Secondary |
| --- | --- | --- |
| Z1P, Z1G | $0.80 \cdot 15.406 = 12.325$ Ω | $12.325 \cdot 0.13333 = 1.643$ Ω |
| Z2P, Z2G | $1.25 \cdot 15.406 = 19.257$ Ω | $19.257 \cdot 0.13333 = 2.568$ Ω |

The sample stores 12.324 Ω and 19.256 Ω, because it starts from a line impedance that is rounded to 15.405 Ω.

## The shape of a zone

The measured impedance is rarely exactly on the line. Fault resistance, load, and measuring errors move it, so a zone needs some width.
Vail has two shapes, which you choose under **Shape**: **Circle (mho)** and **Quadrilateral**.

### The mho circle

The *mho* circle passes through the origin, and its diameter is the reach along the line angle. The name is "ohm" spelled backward, for the
unit of admittance. The circle is directional by itself, because points behind the relay are outside.

A relay decides by comparing two phasors. If the angle between $Z$ and $Z_R - Z$ is less than 90°, then $Z$ is inside, because an
angle in a semicircle is a right angle. Vail uses the equivalent test with the distance to the center:

$$\left| Z - \frac{Z_R + Z_O}{2} \right| \le \frac{\left| Z_R - Z_O \right|}{2} \tag{5}$$

$Z_R$ is the reach point. $Z_O$ is the other end of the diameter, which is the origin unless **Reach behind** is set.

The following figure shows both forms.

![At the left, the circles of Z1 and Z2 with the line and three faults. At the right, the triangle of Z, the reach point, and the rest.](figures/11-mho.svg "The zones of `RG1_SUBA_L1` with three 1LG faults, and the mho test")

The following excerpt ends with this test. Before it, the code moves the origin for polarization, which is the next topic.

```cpp src/protection/protection_engine.cpp
        if (reverse_offset_ohms == 0.0 && memory_polarization_factor > 0.0
            && direction == DirectionMode::Forward) {
            const Real vf_mag = std::abs(v_loop_fault);
            const Real vm_mag = std::abs(v_loop_mem);
            if (vm_mag > vf_mag && vf_mag > 1e-6) {
                const Real expansion = std::min(0.35 * reach_ohms,
                    memory_polarization_factor * 0.15 * reach_ohms * ((vm_mag - vf_mag) / vm_mag));
                z_origin = -unit_line * expansion;
            }
        }
        // ...
        const Complex z_center = (z_reach + z_origin) * 0.5;
        const Real radius = std::abs(z_reach - z_origin) * 0.5;
        return std::abs(z_app_ohms - z_center) <= (radius + 1e-9);
```

### Polarization

A close-in fault leaves little voltage, and a relay can't find a direction from a voltage of zero. Real relays therefore compare with a
voltage that survives: that of the healthy phases, or the memory of the voltage before the fault. A side effect is that the circle grows
backward when the voltage is low, and gets wider with it. The circle then covers more fault resistance.

Vail imitates the growth. The origin moves back by a part of the reach that depends on how far the voltage has dropped, up to 35% of the
reach:

$$Z_O = -0.15\, c\, Z_R \cdot \frac{V_\text{before} - V_\text{fault}}{V_\text{before}} \tag{6}$$

The factor $c$ is `memory_polarization_factor`, which is 0.5 unless a script changes it. For the 1LG fault at 50% of line 1, the voltage
drops from 79.67 kV to 26.12 kV, and the Z1G circle moves back by 0.62 Ω. A point behind the relay is still refused.

> **Limitation:** This growth is an approximation. In a real relay, it depends on the impedance of the source behind the relay and on the
> polarizing method. The charts show the circle without it, so a fault slightly outside the drawn circle can still operate the zone.

### The quadrilateral

A quadrilateral has separate limits for reactance and for resistance. This suits short lines, where a circle is too
narrow for much fault resistance. The following figure shows its edges with the names of their fields.

![A quadrilateral zone with five numbered edges and the line through it.](figures/11-quad.svg "The edges of a forward quadrilateral zone")

The decision compares the point with each edge in turn, as the following excerpt shows.

```cpp src/protection/protection_engine.cpp
    if (direction == DirectionMode::Forward) {
        // Directional check: torque projection along line angle must be >= -reverse_offset_ohms
        const Real proj = (z_app_ohms * std::conj(unit_line)).real();
        if (proj < -reverse_offset_ohms - edge) return false;

        // Top reactance blinder with optional tilt angle: X <= reach_ohms + R * tan(tilt)
        const Real x_max = reach_ohms + r_val * std::tan(quad_tilt_deg * kDegToRad);
        if (x_val > x_max || x_val < -reverse_offset_ohms - edge) return false;
        if (r_val > quad_r_right_ohms || r_val < -quad_r_left_ohms) return false;
        return true;
    }
```

> **Important:** The **Reach** of a quadrilateral is measured on the $X$ axis, not along the line. For line 1, 80% is
> $0.8 \cdot 15.235 = 12.19$ Ω of reactance, and not 12.32 Ω. The sides are vertical, not parallel to the line. Some relays define these
> edges differently, so compare the drawings in their manual.

### Direction and least current

Before a zone compares an impedance with its shape, Vail checks two more things:

- **Direction.** The positive-sequence current has to be within 90° of the positive-sequence voltage, turned back by the angle of the
  zone. If **Direction** is **Both**, then Vail skips this check. A bolted three-phase fault at the relay leaves no voltage. Below 0.5% of the
  voltage before the fault, Vail takes that earlier voltage, as a relay with memory does.
- **Current.** Each phase of the loop needs at least the **Least current**, a percentage of the CT primary that starts at 10%. It also
  needs 35% of the highest phase current. The second rule keeps the loops of healthy phases quiet.

The zone then tries its three loops in order, and picks up for the first loop that is inside. The result keeps the impedance and the name
of that loop. If no loop is inside, it keeps the loop with the smallest impedance.

A bolted fault at the relay measures zero ohms, and rounding makes that a tiny number with any sign. Zero is on the edge of every directional
zone, so the variable `edge` in the code allows one millionth of the reach, and the direction check decides. A 3LG fault at bus 2 shows it.
The zones of `RG1_SUBA_L1` and `RG3_SUBA_L2` look into the lines, away from the bus, and stay quiet. The relays at the far ends see the fault
in zone 2. A zone that looks back from bus 2 operates.

> **Limitation:** With **Direction** set to **Forward, into the branch**, the same check stops a zone for faults behind the relay, even if
> **Reach behind** would include them. The field is locked for such a zone while it is 0. If a zone has to see in both directions, then
> choose **Both** and set a reach behind. A quadrilateral with **Both** reaches as far behind as ahead.

### Worked example: inside or outside {#example-mho}

Three 1LG faults are on line 1. The center of Z1G is at half its reach, 6.162 Ω at 81.47°, or $0.914 + j6.094$. The center of Z2G is at
9.628 Ω, or $1.428 + j9.522$. For the bolted fault at 50%, the calculation for Z1G is as follows:

$$\left| (1.142 + j7.613) - (0.914 + j6.094) \right| = \sqrt{0.228^2 + 1.519^2} = 1.536 \le 6.162$$

The following table has the results for all three faults.

| Fault | Measured, Ω | To center of Z1G | To center of Z2G | Result |
| --- | --- | --- | --- | --- |
| 50%, bolted | $1.142 + j7.613$ | 1.536, inside | 1.931, inside | Z1G trips at once |
| 85%, bolted | $1.939 + j12.933$ | 6.915, outside | 3.449, inside | Z2G trips in 0.3 s |
| 50%, 10 Ω | $12.520 + j7.586$ | 11.702, outside | 11.260, outside | Neither operates |

The margins are larger than the growth from polarization, so the plain circle gives the right answer here. The last row shows why this
relay also has a ground overcurrent element.

## What moves the impedance

A distance relay assumes that only line is between it and the fault, and that its own current is the only one. Where one of these
assumptions fails, the measurement moves.

### Fault resistance

The current in the fault comes from both ends of the line, but the relay divides by its own current only. With a fault resistance $R_F$,
the ground loop measures the following:

$$Z_{AG} = m Z_1 + R_F \frac{I_F}{I_\text{loop}} \tag{7}$$

The far end therefore changes how large the resistance looks. In the third row of the previous table, $I_F$ is 3,378.9 A and
$I_\text{loop}$ is 2,969.6 A. The 10 Ω look like $10 \cdot 3378.9 / 2969.6 = 11.38$ Ω. If load shifts the angle between the two currents,
then the resistance also gets a reactive part, and the fault looks closer or farther than it is.

The following figure moves two resistive faults along the line. The path bends to the right, because the share from the far end grows.

![The R-X plane with zones Z1G and Z2G, and the paths of 1LG faults with 5 and 10 ohms along line 1.](figures/11-trajectory.svg "The path of the measured impedance as a fault moves along line 1")

On the **Reach** page of the coordination window, a button in the toolbar shows this path for the fault that you look at. In a script, call
`zone.trajectory(fault)`. Vail solves the same fault at 1%, at every 5%, and at 99% of the line. The following excerpt collects the points.

```cpp src/study/trajectory.cpp
        const Complex ohms = op == ev->element_ops.end() ? Complex{1e6, 1e6}
            : op->loops_pri_ohms[index];
        if (std::abs(ohms) > 1e5) {
            broken = true;
            return;
        }
        // more than a right angle in one step
        if (!broken && (ohms * std::conj(out.back().back().ohms)).real() < 0.0) broken = true;
        if (broken) out.emplace_back();
        broken = false;
        out.back().push_back({from_first_bus ? step.percent : 100.0 - step.percent, ohms});
```

The path has a gap where the relay has too little current. It also breaks where the relay's current turns around, because the impedance
goes through infinity there.

### Infeed

When a fault is beyond the next bus, other sources feed it too. The relay sees the voltage drop that their current causes, but not the
current itself. With $I_R$ at the relay and $I_B$ in the section beyond the bus, the relay measures the following:

$$Z = Z_{L1} + \frac{I_B}{I_R} Z_F \tag{8}$$

The impedance beyond the bus looks larger than it is, so the zone reaches less far. This is called *underreach*. If current leaves at the
bus instead, then the ratio is less than 1, and the zone *overreaches*.

> **Tip:** Set Zone 2 without infeed, so that it never reaches too far. Then check it with infeed to learn what it really covers.
> [Coordination](12-coordination.md) explains how Vail looks for such cases.

The following figure shows the currents of the next example.

![A relay, line 1, the bus SUBB with infeed, and a fault on the next line.](figures/11-infeed.svg "A three-phase fault at 50% of the solar tie, seen from SUBA")

### Worked example: infeed {#example-infeed}

A three-phase fault is at 50% of the line from bus 3 to the solar plant. The impedance from bus 3 to the fault is 3.37 Ω. The relay at SUBA
has 803.5 A, and 3,217.8 A flow from bus 3 to the fault. The calculation is as follows:

$$\frac{I_B}{I_R} = \frac{3217.8}{803.5} = 4.005, \qquad Z \approx 15.41 + 4.005 \cdot 3.37 = 28.9\ \Omega$$

With the angles, the result is 28.89 Ω, and Vail has 28.83 Ω. The difference is the line charging again. The true impedance to the fault is
18.77 Ω, which is within the 19.26 Ω reach of Z2P. The zone doesn't see the fault, because the infeed moves it to 28.8 Ω.

### Mutual coupling

The parallel line matters most for a ground fault near the far bus, where both lines carry similar zero-sequence currents in the same
direction. For a bolted 1LG fault at bus 3, the relay at SUBA measures the following:

| Calculation | Measured | Share of the line |
| --- | --- | --- |
| Without the term for line 2 | 19.82 Ω | 129% |
| With the term | 15.38 Ω | 99.8% |

Without compensation, the fault looks 29% farther away, and Z2G with its reach of 125% misses it. Ground zones near parallel lines
therefore need either $k_{0m}$ or a longer Zone 2. If the parallel line is out of service and grounded at both ends, then the effect
reverses, and the zone overreaches.

## Keep load out of the zones

Load is an impedance too. It's mostly resistive, so it's near the $R$ axis, and it gets closer to the origin as the load grows. A long
Zone 2 or Zone 3 can reach it. At an angle $\varphi$, a circle with the reach $Z_R$ at the angle $\theta$ extends this far:

$$Z(\varphi) = Z_R \cos(\theta - \varphi) \tag{9}$$

For Z2P and a load angle of 30°, that is $19.257 \cdot \cos(51.47°) = 12.00$ Ω. At 138 kV, this impedance is a load of about
$138^2 / 12.00 \approx 1590$ MVA. A longer line needs a larger circle, and its limit comes down to ordinary loads.

**Block load with** offers two ways to cut the load out of a zone:

- **Blinders** are two parallel lines. **Right blinder** and **Left blinder** say where they cross the $R$ axis, and 0 leaves that side
  open. With a **Blinder angle** of 0, they are parallel to the reach.
- **Load area** is everything at or above the impedance in **Load above**, within the angle in **Load angle up to** from the $R$ axis, on
  both sides.

> **Limitation:** Vail applies the block to every loop and every type of fault. Many relays look at the positive-sequence impedance instead,
> and release the block for unbalanced faults. For a ground fault with resistance, Vail can therefore block a zone that the real relay
> wouldn't.

The following figure shows both ways for the same circle.

![The same circle twice. At the left, two slanted blinders cut off its sides. At the right, a cone cuts out the load area.](figures/11-load.svg "The two ways to block load in a zone")

A zone checks this first. The following excerpt refuses a blocked impedance, whatever the shape says.

```cpp src/protection/protection_engine.cpp
    if (load_encroachment_enabled && load_blocking == LoadBlocking::Blinders) {
        const auto [right, left] = inside_blinders(z_app_ohms);
        if (right < 0.0 || left < 0.0) return false;
    } else if (load_encroachment_enabled) {
        const Real z_mag = std::abs(z_app_ohms);
        const Real z_ang = std::abs(angle_deg(z_app_ohms));
        // Load cone is near 0 deg or 180 deg with |Z| >= min_load_impedance_ohms
        if (z_mag >= min_load_impedance_ohms &&
            (z_ang <= max_load_angle_deg || z_ang >= (180.0 - max_load_angle_deg))) {
            return false;
        }
    }
```

On the **Reach** page, the blocked parts are hatched, as in the following picture. The button **Use in All Zones** copies the settings to
the other zones of the relay, and converts the ohms if needed.

![The Reach page with two circles, slanted blinders, a load area, the line, and two faults.](images/11-reach-page.png "The **Reach** page with blinders on Zone 2 and a load area on Zone 1. The load of the line is at the right.")

## Pilot schemes

Zone 1 at both ends covers the middle 60% of a line at once. A fault in the last 20% at either end trips one relay immediately, and the other
after the Zone 2 delay. A *pilot scheme* removes that delay. The relays tell each other what they see, over fiber, radio, or the line itself.

If both ends see the fault in the forward direction, then it's between them. All schemes build on this fact. The following table describes
the choices under **Scheme** in the **Relay Group** dialog.

| Scheme | Who sends | When this end trips |
| --- | --- | --- |
| **Permissive, underreaching (PUTT)** | Zone 1 sends permission | Zone 2 or 67 picks up, and permission arrives |
| **Permissive, overreaching (POTT)** | Zone 1, Zone 2, or 67 sends permission | Zone 2 or 67 picks up, and permission arrives |
| **Blocking (DCB)** | A reverse element, Zone 3, or Zone 4 sends a block | Zone 2 or 67 picks up, and no block arrives |
| **Unblocking (DCUB)** | Like POTT | Like POTT |

A permissive scheme is secure: without a signal, it doesn't trip. A blocking scheme is dependable: if the channel fails, it still trips,
sometimes for a fault outside the line. The following figure follows the POTT scheme on line 2 of the sample network.

![Both relays of line 2 send permission to each other. One trips by the scheme after 16 ms, and the other by Zone 1 at once.](figures/11-pott.svg "POTT for a 1LG fault at 85% of line 2")

### The role of an element {#pilot-role}

Each element has a role in the scheme. In the settings of an element, it is the row **In the scheme**, which appears when the breaker has a scheme. In a
script, it is `pilot_role`. The following table shows what each role does.

| Role | Sees | Sends | Trips with the scheme |
|---|---|---|---|
| **Underreaching** | Only this line | Permission in PUTT, POTT, and DCUB | No, because it trips by itself |
| **Overreaching** | Past the far end | Permission in POTT and DCUB | Yes |
| **Blocking** | Faults behind the relay | A block in DCB | No |
| **Nothing** | Anything | Nothing | No |

At first, the role is **Automatic**, and the row shows what that comes to. The following code decides it for a zone:

```cpp include/vail/protection/relay_models.hpp
[[nodiscard]] inline PilotRole role_in_scheme(const DistanceZone& z) noexcept {
    if (z.pilot_role != PilotRole::Automatic) return z.pilot_role;
    if (z.direction == DirectionMode::Reverse) return PilotRole::Blocking;
    return z.zone_number == 1 ? PilotRole::Underreaching
         : z.zone_number == 2 ? PilotRole::Overreaching : PilotRole::None;
}
```

An overcurrent element that looks in reverse blocks. Any other has no role, because how far it sees depends on the system. The engine then needs only a few
lines to find out what a relay sends:

```cpp src/protection/protection_engine.cpp
const PilotRole role = role_of(rg, op.element_id);
switch (rg.pilot_scheme.scheme_type) {
    case PilotSchemeType::StepDistanceAndOC: break;
    case PilotSchemeType::PUTT: ev.asserts_permissive_tx |= role == PilotRole::Underreaching; break;
    case PilotSchemeType::POTT:
    case PilotSchemeType::DCUB:
        ev.asserts_permissive_tx |= role == PilotRole::Underreaching || role == PilotRole::Overreaching;
        break;
    case PilotSchemeType::DCB: ev.asserts_blocking_tx |= role == PilotRole::Blocking; break;
}
```

> **Important:** To use a directional overcurrent element such as 67N in a scheme, set its role to **Overreaching**. Vail doesn't do that by itself.
> Earlier versions read the role from the name of the element. When Vail opens an older file, it keeps the roles that the names gave.

### Times

A permissive trip comes after the **Channel delay**, which starts at 0.016 s. A DCB trip comes after **Wait for block**, which starts at
0.025 s and gives a block time to arrive. In results, these trips are called `PUTT_TRIP`, `POTT_TRIP`, and `DCB_UNBLOCKED_TRIP`.

For the 1LG fault at 85% of line 2, the relay at SUBB is close and trips by Z1G at 0 s. The relay at SUBA sees the fault in Z2G and has
permission, so it trips at 0.016 s. On line 1, which has no scheme, the same fault takes 0.3 s at SUBA.

If the breaker at the other end is open, then no relay there can see the fault. With *echo*, the open end returns the permission that it
receives. Vail does this for the permissive schemes, unless a script clears `relay.pilot.pott_echo_enabled`.

> **Limitation:** Vail models the logic of a scheme, not its channel. The following points differ from real schemes:
>
> - DCUB gives the same results as POTT, and its trips are called `POTT_TRIP`. The loss of the channel isn't modeled.
> - The echo takes one channel delay, not two.
> - A DCB scheme without a relay in **Other end** trips as if no block arrived.
> - There is no logic for current reversal or for a weak source.

### Trip equations {#trip-equation}

A script can give a breaker a trip equation, as `relay.pilot.custom_trip_equation`. An example is `Z1P OR Z1G OR (Z2G AND RX_PERM)`. The
following rules apply:

- The name of an element is true while the element picks up. `RX_PERM` and `RX_BLK` are the signals from the other end.
- `AND`, `OR`, and `NOT` connect them, with parentheses where needed. The signs `&`, `|`, and `!` mean the same.
- If the equation is true, then `SELOGIC_TRIP` operates after the channel delay.

The equation adds a trip and replaces none. If only the equation should decide, then clear **Trips the breaker** for the elements in it.

> **Caution:** A name that doesn't exist counts as false, without a message. Check an equation with a fault that should make it true.

## Differential elements

A differential element adds the currents at both ends of a line. Both count into the line, so they cancel for a load or an external fault.
For a fault inside, they add up. This needs no voltage and no reach. Vail uses the phase with the largest difference, and divides each
current by its own CT ratio.

Across a two-winding transformer, the currents don't cancel by themselves. The windings change their size, turn them, and can keep zero
sequence on one side. Vail corrects this as a transformer relay does: it takes out the zero sequence on both sides, turns the far currents by
the shift of the windings, and scales them with the ratio of the voltages. The positive and the negative sequence turn in opposite
directions. The CT ratio of the far end then has no effect, because the tap settings of a real relay make up for it.

A transformer with three windings needs a relay at each side. Vail corrects the currents of both far sides in the same way and adds them.
Their sum is then the far current of the methods that follow. Set the two relays as `remote_relay` and `second_remote_relay`.

If an element has nothing to compare, then it doesn't operate, and `silent` in the result of the fault says why. For example, the relay at
the other end is out of service.

Real currents never cancel exactly, so the element needs a restraint. Vail has two methods:

- **Alpha plane.** For an external fault, the ratio of the far current to the near current is close to −1. The element restrains in an area
  around −1, and trips everywhere else.
- **Percentage.** The difference has to exceed a share of the average current. Above a breakpoint, a second slope applies.

Both methods also need a difference above the pickup. The following figure shows the area of the alpha plane with two faults.

![The complex plane of the current ratio, with a restraint area around minus one. An external fault is inside, and an internal fault is outside.](figures/11-alpha.svg "The alpha plane for line 1")

The following excerpt decides with the ratio.

```cpp src/protection/protection_engine.cpp
const Complex ratio = i_rem / i_loc;
const Real r_mag = std::abs(ratio);
const Real r_ang = std::abs(angle_deg(ratio)); // 180 deg = external through fault
const Real half_sector = df.alpha_restraint_angle_deg * 0.5; // to each side of 180 deg
const bool inside_restraint =
    (r_mag >= (1.0 / df.alpha_restraint_ratio) && r_mag <= df.alpha_restraint_ratio) &&
    (r_ang >= (180.0 - half_sector));
op.picked_up = !inside_restraint;
```

The angle setting is the width of the part that restrains. With the starting value of 195°, it reaches 97.5° to each side of −1.

> **Limitation:** The window doesn't show differential elements. Add them in a script with `relay.differential.add`. The following points
> limit where you can use them:
>
> - Every other end needs a relay that is set and in service. Without it, there is nothing to compare, and the element doesn't operate.
> - A fault on a ground-grounded transformer can look smaller than it is, because the zero sequence is taken out.

### Worked example: line differential {#example-differential}

Both ends of line 1 get an element 87L with a pickup of 1 A secondary and CTs of 800/5. For two 1LG faults, phase A has the following
secondary currents:

| Fault | SUBA end | SUBB end | Difference | Ratio | Trips |
| --- | --- | --- | --- | --- | --- |
| 50% of the line | 12.27 A | 11.98 A | 24.25 A | 0.976 at 0.3° | Yes |
| Bus 3, outside | 5.61 A | 5.57 A | 0.04 A | 0.993 at −180.0° | No |

For the external fault, the difference is below the pickup, and the ratio is in the restraint area. What remains is the charging current of
the line.

## Relays near inverters

Solar and battery plants limit their fault current to slightly more than their rating. For a three-phase fault at 50% of the solar tie, a
relay at the plant's end measures 376.5 A. That is 1.2 times the rated 313.8 A of the 75 MVA plant. An overcurrent element with a pickup of
800 A has 0.47 times its pickup, and never operates.

A distance element works better there, because voltage and current fall together, and their ratio still gives the distance. Check that the
plant's current is above the **Least current** of each zone. [Short circuit](09-short-circuit.md) explains how Vail models these sources.

## Stepped events {#stepped-events}

One fault solution shows the first moment only. When the first breaker opens, the currents change, and the other relays measure something
else. A *stepped event* follows the fault until it's cleared. It repeats the following steps, at most eight
times:

1. Solve the fault in the present state of the network.
2. Evaluate all relays, and find the earliest time at which a breaker is open. An element that was already timing needs only the rest of its
   time. One that has dropped out starts again.
3. Open this breaker, and every other one that opens within 2 ms. A relay that has tripped by then stays tripped, even if the fault changes. At a
   transformer, only the breaker of the relay's own side opens, but a differential element opens all sides.
4. Stop if both ends of the faulted line are open, if the fault current is below 1 A, or if no relay trips.

The following excerpt finds the next trip of one relay. The map `progress` holds the share of its time that each element has behind it. The
share also works when the current changes, because the same share of the new time remains.

```cpp src/protection/protection_engine.cpp
for (const auto& op : evals[i].element_ops) {
    if (!op.picked_up || !op.relay_operate_time_sec) continue;
    const auto before = state.progress.find(op.element_id);
    const Real done = before == state.progress.end() ? 0.0 : before->second;
    still[op.element_id] = done; // an element that dropped out starts again
    const Real at = now + std::max(0.0, 1.0 - done) * *op.relay_operate_time_sec;
    if (at < next[i].trips) next[i] = {at, op.element_id};
}
```

For the 1LG fault at 85% of line 1, the event has two steps:

1. With all breakers closed, the relay at SUBB trips by Z1G at 0 s, and its breaker is open at 0.05 s. The relay at SUBA needs 0.3 s.
2. With the breaker at SUBB open, the relay at SUBA still sees the fault in Z2G. Its timer has been running since 0 s, so it trips at 0.3 s,
   and its breaker is open at 0.35 s.

The following figure shows the same event as a timeline.

![A timeline with the two breakers and the two network solutions, from 0 to 0.35 seconds.](figures/11-stepped.svg "How the fault at 85% of line 1 is cleared")

On line 2, the POTT scheme lets both ends trip in the first step. The fault is cleared at 0.066 s instead of 0.35 s.

> **Limitation:** Stepped events are available in the C++ library and the C interface, and `vail_cli` prints two of them for the sample
> network. The window and the Python package don't offer them. Vail stores settings for breaker failure protection, such as
> `breaker_failure_enabled`, but no calculation uses them.

## Check the numbers yourself

The following command runs the examples of this chapter. It works out each result from voltages and currents, and prints it next to the
value that Vail has.

```powershell
python docs/guide/examples/ch11_distance.py
```

The output is as follows:

<!-- output: ch11_distance.py -->
```output
Line 1: Z1 = 2.285+15.235j = 15.406 at 81.47 deg ohm, k0 = 0.667+0.000j
  Z1P: 12.325 ohm primary (Vail 12.324), 1.6433 ohm secondary
  Z2P: 19.257 ohm primary (Vail 19.256), 2.5676 ohm secondary

AG loop, 1LG at 50%
  Va 26121.399 at -4.73 deg V, Ia 1963.844 at -86.33 deg A
  I0 682.681 at -86.11 deg A, I0 of line 2 36.728 at -85.10 deg A
  half the line 1.143+7.618j, by hand 1.142+7.613j, Vail 1.142+7.613j
AB loop, LL at 30%
  Vab 18506.147 at 23.82 deg V, Ia - Ib 4006.076 at -57.65 deg A
  30% of the line 0.686+4.571j, by hand 0.685+4.568j, Vail 0.685+4.568j

Mho decision: distance to the center against the radius
  50%,  0 ohm, Z1G:   1.142+7.613j   1.536 <= 6.162  Vail operates: True
  50%,  0 ohm, Z2G:   1.142+7.613j   1.931 <= 9.629  Vail operates: True
  85%,  0 ohm, Z1G:  1.939+12.933j   6.915 >  6.162  Vail operates: False
  85%,  0 ohm, Z2G:  1.939+12.933j   3.449 <= 9.629  Vail operates: True
  50%, 10 ohm, Z1G:  12.520+7.586j  11.702 >  6.162  Vail operates: False
  50%, 10 ohm, Z2G:  12.520+7.586j  11.260 >  9.629  Vail operates: False
  Memory, 50%: 79.67 kV before and 26.12 kV during the fault move the Z1G circle back 0.621 ohm

10 ohm at 50%: If 3378.948 at -61.69 deg A, loop current 2969.628 at -61.56 deg A
  10 ohm looks like 11.378-0.027j, total 12.521+7.591j, Vail 12.520+7.586j

Mutual coupling, 1LG at bus 3
  without k0m 19.824 at 82.05 deg, with it 15.376 at 81.47 deg, line 15.406 at 81.47 deg ohm

Infeed, 3LG at 50% of the solar tie
  relay 803.5 A, into the tie at bus 3 3217.8 A, ratio 4.005 at 0.33 deg
  true 18.772 at 81.54 deg, by hand 28.886 at 81.81 deg, Vail 28.826 at 81.81 deg ohm

Relay at the inverter, 3LG at 50% of the solar tie
  limit 1.2 x 313.8 = 376.5 A by hand, 376.5 A from Vail, 0.47 times an 800 A pickup

Zone 2 toward a load at 30 deg: 12.00 ohm, which is 1588 MVA at 138 kV

1LG at 85% of line 1, breaker by breaker
  all closed : RG1_SUBA_L1 Z2G 0.300 s, RG2_SUBB_L1 Z1G 0.000 s
  SUBB opened: RG1_SUBA_L1 Z2G 0.300 s
Same place on line 2, with POTT: RG3_SUBA_L2 POTT_TRIP 0.016 s, RG4_SUBB_L2 Z1G 0.000 s

Differential, phase A of line 1
  1LG at 50%    12.27 A and 11.98 A, difference 24.25 A, ratio 0.976 at 0.33 deg, trips: True
  1LG at bus 3  5.61 A and 5.57 A, difference 0.04 A, ratio 0.993 at -179.98 deg, trips: False
```

## Where to find it in the code

The following table lists the files for this chapter.

| File | What it holds |
| --- | --- |
| `include/vail/protection/relay_models.hpp` | Settings of zones, differential elements, and pilot schemes |
| `src/protection/protection_engine.cpp` | All calculations of this chapter |
| `include/vail/protection/stepped_event.hpp` | Results of relays and of stepped events |
| `src/study/trajectory.cpp` | The path of the impedance as a fault moves |
| `src/edit/relay_edit.cpp` | $k_0$ from line data, and conversion of ohms |
| `src/app/reach_plot.cpp` | The **Reach** page |
| `src/app/breaker_dialog.cpp` | The **Relay Group** dialog with the pilot scheme |
| `tests/test_protection.cpp` | Tests of zones, schemes, and stepped events |

## What to remember

- A phase loop divides the difference of two voltages by that of two currents. A ground loop adds $3 k_0 I_0$ to the phase current.
- Zone 1 stays short of the far bus and trips at once. Zone 2 goes past it and waits.
- Fault resistance moves the impedance to the right, and infeed moves it farther away. Both make a zone see less.
- Every element has a role in a pilot scheme. Zones 1 and 2 get theirs automatically, and an overcurrent element needs one from you.
- A stepped event solves the network again after each breaker opens.

Next, [Coordination](12-coordination.md) puts relays in pairs and checks that the right one trips first.
