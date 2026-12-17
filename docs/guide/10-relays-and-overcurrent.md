# Relays and overcurrent elements

A relay watches the current and voltage at one breaker, and decides whether to open it. This chapter explains how Vail describes relays,
what each element measures, and how it turns a fault current into a trip time. It then follows the two overcurrent elements of one relay
in the sample network, from the primary current to the moment that the breaker is open.

> **In this chapter:** You learn how to do the following:
>
> - Place relays in a network, and say which way they look.
> - Convert between primary amperes, secondary amperes, and multiples of pickup.
> - Calculate the time of any curve, and the time dial for a time that you want.
> - Decide by hand whether a directional element sees a fault as forward.
> - Explain why a relay trips when it does, or why it stays silent.

## Where relays are

A relay acts on one breaker, and that breaker is at one end of something. Vail stores exactly that: a *relay group* has a name, a branch,
and an end of that branch. The branch is a line, a two-winding or three-winding transformer, or a grounding bank. The following figure shows
the possible places.

![A generator, a transformer, and a line, with relays at both ends of the transformer, both ends of the line, and in the transformer neutral. Arrows show the forward direction of each.](figures/10-places.svg "Places for relays, and their forward direction")

Each place has a forward direction, which decides the sign of the current:

- At an end of a line or transformer, the current counts into the branch. Forward is away from the bus.
- In a neutral, the current counts up from ground into the winding. There is only one wire, so there is only one current.

A neutral counts as a place only if its winding is grounded. The two windings of an autotransformer share one neutral, so it's offered once,
and its current is the sum of what both windings send to ground. A grounding bank has its neutral as its only place.

The following excerpt is the description of a relay group in the code. Everything else in this chapter hangs from it.

```cpp include/vail/protection/relay_models.hpp
struct RelayGroup {
    int id{0};
    std::string name;
    Ref branch{Kind::Line, 0};
    End end{End::First};

    // Standard 3-cycle (50 ms at 60 Hz) breaker interrupting time
    Real breaker_interrupt_time_sec{0.050};

    std::vector<OvercurrentElement> oc_elements;
    std::vector<DistanceZone> distance_zones;
    std::vector<DifferentialElement> diff_elements;
    PilotSchemeConfig pilot_scheme{};
    std::vector<RelayDevice> devices; // may be empty: nobody has written down which relays these are
    bool in_service{true};
    // ...
};
```

To add a relay group, follow these steps:

1. On the diagram, right-click a line or transformer next to a bus, and choose **Add Relay Group to** that end. If you right-click the
   middle of the branch, the menu offers every end. For a neutral, right-click the line from the winding to ground.
2. In the dialog, click **Add** for each relay, and then click **OK**.

A square mark appears on the branch, and the **Relays** panel lists the group under **By breaker**. Double-click the mark to open the
group again. The relay group is also the breaker that its relays trip, so the dialog has these parts:

- **Breaker closed** opens or closes the breaker. The mark of an open breaker is hollow.
- **Trip time** is the time that the breaker needs to interrupt the current.
- **Relays** lists the relays with their elements. Add, edit, or remove them, and clear **In service** to take one out.
- **Pilot scheme** sets how the group works with the one at the other end.

To go on with the settings of the elements, select a relay and click **Settings and Pairs**.

### Relays and elements

An *element* is one protective function: an overcurrent curve, a distance zone, or a differential function. A breaker often has two relays,
a primary and a backup, and each of them has many elements. Vail keeps these levels apart:

| Level | In the code | What it holds |
| --- | --- | --- |
| Relay group, or breaker | `RelayGroup` | Place, trip time of the breaker, pilot scheme |
| Relay | `RelayDevice` | Records: role, manufacturer, model, serial number, firmware, settings date, notes |
| Element | `OvercurrentElement` and others | All settings that change a result |

An element belongs to a relay through its name. `A.Z1P` is the element Z1P of relay A, and the list shows it as **Z1P** under **A**. If a
breaker has no recorded relays, then its elements have plain names, as in the sample network. The records change no result, except one:
when you clear **In service** for a relay, all elements whose names start with its name stop working.

The sample network has four relay groups, one at each end of the two parallel lines. This chapter uses `RG1_SUBA_L1`, which is at bus 2
(`SUBA_138`) and looks into line 1 toward bus 3.

## From the fault to the relay

The [fault solver](09-short-circuit.md) gives the current in every branch, in primary amperes and for each phase. A relay sees those
currents through a *current transformer* (CT), and voltages through a *voltage transformer* (VT). Settings are usually in *secondary*
values, which are what the relay receives. The two ratios are as follows:

$$n_\text{CT} = \frac{I_\text{CT, primary}}{I_\text{CT, secondary}}, \qquad n_\text{VT} = \frac{1000 \cdot V_\text{VT, primary}}{V_\text{VT, secondary}} \tag{1}$$

The VT voltages are between phases, with the primary in kilovolts (kV). The elements of `RG1_SUBA_L1` have CTs of 800/5 and VTs of 138 kV to
115 V, so $n_\text{CT} = 160$ and $n_\text{VT} = 1200$.

In Vail, the ratios belong to each element, not to the breaker. Two relays at one breaker can use different CTs, and a breaker with a bushing
CT for one function and a free-standing CT for another is common. In the settings of an element, the button **Use for All at This Breaker**
copies its ratios to the others. If the breaker has recorded relays, then the button is **Use for All in This Relay**.

> **Important:** An element without a CT ratio does nothing. Vail leaves the CT ratio of the first element at a breaker empty instead of
> guessing it, and the settings window says **Still to enter: a CT ratio**. In a script, the relay's `silent` field says "no CT ratio".

> **Limitation:** The transformers are ideal. Vail doesn't model CT saturation, burden, or the transient response of VTs. For a close-in
> fault with a large DC offset, a real CT can deliver much less than the ratio says.

### What an element measures

An overcurrent element compares one number with its pickup. The following table lists the choices under **Measures**, with $I_0$, $I_1$, and
$I_2$ from [Symmetrical components](05-symmetrical-components.md).

| In the window | Script | Quantity | Usual names | Use |
| --- | --- | --- | --- | --- |
| **Highest phase current** | `phase` | Largest size of $I_a$, $I_b$, and $I_c$ | 50P, 51P, 67P | Faults between phases |
| **Ground (3I0)** | `3I0` | Size of $3 I_0 = I_a + I_b + I_c$ | 50N, 51N, 67N | Faults to ground |
| **Negative sequence (3I2)** | `3I2` | Size of $3 I_2$ | 50Q, 51Q, 67Q | Unbalanced faults |
| **Positive sequence (I1)** | `I1` | Size of $I_1$ | none | Balanced faults |

The names are a habit from the numbers of the American standard for device functions: 50 is instantaneous overcurrent, 51 is inverse-time
overcurrent, and 67 is directional overcurrent. Vail doesn't read them for an overcurrent calculation. An element called 67N works as
directional only if its **Direction** is set.

The ground quantity is the most sensitive of the four. Balanced load has no zero-sequence current, so a ground element can pick up far below
load current. A phase element has to stay above the largest load.

In a neutral, an element can only measure 3I0. Vail gives each phase a third of the neutral current, so their sum is the current in the wire.

## How an overcurrent element decides

An overcurrent element has one set of settings for four questions: how much current, for how long, in which direction, and under which
condition.

The central number is the *multiple of pickup*, $M$. It is the measured current divided by the pickup:

$$M = \frac{I_\text{primary}}{n_\text{CT} \cdot I_\text{pickup}} \tag{2}$$

Below $M = 1$, the element does nothing. Above it, the time depends on $M$ only. That is why one family of curves fits relays of any rating.

The following figure shows how this number, the direction, and the condition lead to a time.

![A flow chart from primary current through the CT ratio, the quantity, the multiple of pickup, and the curve, to a time. The instantaneous part, the direction, and the condition join it.](figures/10-chain.svg "From a primary current to the time of one element")

### The curve equation

An induction-disk relay turns faster for more current. Digital relays imitate it with an equation, and the standards IEEE C37.112 and
IEC 60255 give the same form:

$$t = T_D \left( \frac{A}{M^P - 1} + B \right) + C \tag{3}$$

In this equation, the letters have the following meaning:

- $T_D$ is the *time dial*. It multiplies the whole standard curve.
- $A$ sets how much of the time depends on current.
- $P$ sets how steep the curve is.
- $B$ is the time that remains, for each unit of time dial, when the current is very large.
- $C$ is a fixed time, which only the equation of your own can have.

Near pickup, $M^P - 1$ is close to zero and the time grows without limit. The following table lists the constants of every curve that
Vail offers. The script names are those of `element.curve`.

| In the window | Script | $A$ | $B$ | $P$ |
| --- | --- | --- | --- | --- |
| **US moderately inverse (U1)** | `U1` | 0.0104 | 0.0226 | 0.02 |
| **US inverse (U2)** | `U2` | 5.95 | 0.18 | 2 |
| **US very inverse (U3)** | `U3` | 3.88 | 0.0963 | 2 |
| **US extremely inverse (U4)** | `U4` | 5.67 | 0.0352 | 2 |
| **US short-time inverse (U5)** | `U5` | 0.00342 | 0.00262 | 0.02 |
| **IEEE moderately inverse** | the same words | 0.0515 | 0.114 | 0.02 |
| **IEEE very inverse** | the same words | 19.61 | 0.491 | 2 |
| **IEEE extremely inverse** | the same words | 28.2 | 0.1217 | 2 |
| **IEC standard inverse (C1)** | `C1` | 0.14 | 0 | 0.02 |
| **IEC very inverse (C2)** | `C2` | 13.5 | 0 | 1 |
| **IEC extremely inverse (C3)** | `C3` | 80 | 0 | 2 |
| **IEC long-time inverse (C4)** | `C4` | 120 | 0 | 1 |
| **IEC short-time inverse (C5)** | `C5` | 0.05 | 0 | 0.04 |
| **CO2 short-time inverse** | `CO2` | 0.16758 | 0.11858 | 0.02 |
| **CO8 inverse** | `CO8` | 5.95 | 0.18 | 2 |
| **CO9 very inverse** | `CO9` | 3.88 | 0.0963 | 2 |
| **Fast fuse (approximate)** | `fast fuse` | 6 | 0.01 | 2.1 |
| **Slow fuse (approximate)** | `slow fuse` | 14 | 0.02 | 2.05 |

Three more choices don't have fixed constants:

- **Definite time**: the same time for any current above pickup. The time dial field becomes **Delay**, in seconds.
- **Own equation**: you enter $A$, $B$, $P$, and $C$.
- **Table of points**: you enter pairs of a multiple and a time. Between two points, Vail draws a straight line on a chart with two
  logarithmic axes. Outside the table, it keeps the time of the nearest point. The time dial has no effect.

> **Caution:** The US and IEEE families share names but not scales. At $M = 5$ and time dial 1, **US very inverse (U3)** takes 0.258 s and
> **IEEE very inverse** takes 1.308 s. In the sample network, the elements use **IEEE very inverse**. Choose the family that the
> manual of your relay prints, or the time dials don't mean the same thing.

The following figure compares six of the curves. A steep curve suits a place where the fault current changes much with distance, or where a
fuse is downstream. A flat curve gives more predictable times where the current changes with what is in service.

![Six time-current curves on logarithmic axes at time dial 1, from 1 to 100 times pickup.](figures/10-curves.svg "Curves at time dial 1")

In the code, one function holds all of this. It's short enough to check against the standards.

```cpp src/protection/protection_engine.cpp
std::optional<Real> OvercurrentElement::compute_curve_time_sec(Real multiple_m) const noexcept {
    if (!enabled || multiple_m < 1.001) {
        return std::nullopt;
    }
    // ...
    switch (curve) {
        case TCCCurveType::DefiniteTime:
            return std::max(min_definite_time_sec, time_dial);
        // ...
        case TCCCurveType::IEEE_VeryInverse_U2:
            A = 19.610; B = 0.4910; P = 2.0000; break;
        // ...
    }
    if (use_eq) {
        const Real denom = std::pow(multiple_m, P) - 1.0;
        if (denom <= 1e-12) return std::nullopt;
        const Real t = time_dial * ((A / denom) + B) + C;
        return std::max(min_definite_time_sec, t);
    }
    // ...
}
```

The function returns nothing, rather than a very long time, when the element doesn't operate. A curve starts at 1.001 times pickup, because
the equation has no value at exactly 1.

> **Limitation:** Vail calculates the time for a constant current. It doesn't model the reset of a disk or of a digital timer, and it
> doesn't add up the progress of a disk while the current changes. The fuse curves are rough. For a real fuse, use **Table of points**.

### Shortest time and instantaneous

Two settings limit the time at high current. **Shortest time** is a floor: the curve never operates faster than that. **Instantaneous**
adds a second pickup with a delay of its own. If the current is above both pickups, the element takes the smaller of the two times:

$$t_\text{element} = \min\left( \max(t_\text{curve}, t_\text{shortest}),\ t_\text{instantaneous} \right) \tag{4}$$

The floor applies to the curve only, not to the instantaneous part. The following function combines the two.

```cpp src/protection/coordination.cpp
std::optional<Real> operate_time_sec(const OvercurrentElement& element, Real secondary_amps) {
    if (!element.enabled) return std::nullopt;
    std::optional<Real> t;
    if (element.pickup_sec_amps > 0.0) {
        t = element.compute_curve_time_sec(secondary_amps / element.pickup_sec_amps);
    }
    if (element.inst_enabled && element.inst_pickup_sec_amps > 0.0
        && secondary_amps >= element.inst_pickup_sec_amps) {
        t = t ? std::min(*t, element.inst_delay_sec) : element.inst_delay_sec;
    }
    return t;
}
```

An element can also have an instantaneous pickup and no curve. Leave its **Pickup** at 0, and the first part of the function is skipped. The
following figure shows the 67N element of the next example, with an instantaneous pickup added to show the step.

![The curve of element 67N against primary amperes, with a step down to 0.02 seconds at 4,000 amperes. A dot marks 2,048 amperes and 0.917 seconds.](figures/10-composite.svg "Element 67N of `RG1_SUBA_L1`, with an instantaneous pickup of 25 A secondary added")

### Worked example: times of 67P and 67N {#example-times}

A single-line-to-ground (1LG) fault is at 50% of line 1, without fault resistance. The fault solver gives the sequence currents that flow from
SUBA into the line. All three have nearly the same angle, so you can add their sizes:

$$I_a = I_0 + I_1 + I_2 \approx 682.7 + 647.1 + 634.1 = 1963.9\ \text{A}, \qquad 3 I_0 = 3 \cdot 682.7 = 2048.0\ \text{A}$$

Vail adds them as complex numbers and gets 1,963.8 A. The element 67P measures the highest phase current. It has a pickup of 5 A
secondary, a time dial of 1.5, and the curve **IEEE very inverse**. To find its time, follow these steps:

1. Convert to secondary: $1963.8 / 160 = 12.274$ A.
2. Divide by the pickup: $M = 12.274 / 5 = 2.4548$.
3. Put $M$ in the equation:

$$t_\text{67P} = 1.5 \left( \frac{19.61}{2.4548^2 - 1} + 0.491 \right) = 1.5 \cdot (3.9016 + 0.491) = 6.589\ \text{s}$$

The element 67N measures 3I0. Its pickup is 1.5 A and its time dial is 1.2:

$$M = \frac{2048.0}{160 \cdot 1.5} = 8.5335$$

$$t_\text{67N} = 1.2 \left( \frac{19.61}{8.5335^2 - 1} + 0.491 \right) = 1.2 \cdot (0.2730 + 0.491) = 0.917\ \text{s}$$

The two currents are almost equal, but the ground element is seven times faster. Its pickup is 240 A primary, and that of the phase
element is 800 A. This is the usual reason for separate ground elements.

### Find a time dial {#time-dial}

Coordination works the other way around. You know the current and the time that you want, and you need the dial. Without $C$, equation
(10.3) is proportional to $T_D$, so you can divide:

$$T_D = \frac{t_\text{wanted}}{A / (M^P - 1) + B} \tag{5}$$

Vail doesn't repeat the constants for this. It evaluates the curve at dial 1 and dial 2, and draws a straight line through the two times.
That also works for an equation of your own with a fixed time $C$. If the line doesn't rise, as for a table of points, then there is no answer.

```cpp src/protection/coordination.cpp
    e.min_definite_time_sec = 0.0;
    e.time_dial = 1.0;
    const auto one = e.compute_curve_time_sec(multiple);
    e.time_dial = 2.0;
    const auto two = e.compute_curve_time_sec(multiple);
    if (!one || !two || !(*two > *one)) return std::nullopt;
    const Real dial = 1.0 + (seconds - *one) / (*two - *one); // every curve with a dial is linear in it
    return dial > 0.0 ? std::optional(dial) : std::nullopt;
```

In a script, call `element.dial_for(amps, seconds)` with primary amperes. It returns the dial without setting it.

In the window, you enter the dial in the settings of the element. The following picture shows them for 67P. The section for the transformers is
farther down.

![The settings of element 67P, with sections for the condition, the curve, and instantaneous and direction.](images/10-settings-67p.png "Settings of 67P. Below the title, the window shows the pickup in primary amperes."){small}

### Worked example: a time dial for half a second {#example-dial}

The 67N element should take 0.5 s for the fault of the previous example. At $M = 8.5335$, the part in parentheses is $0.2730 + 0.491 = 0.7640$.
The dial follows from equation (10.5):

$$T_D = \frac{0.5}{0.7640} = 0.654$$

No dial above zero gives a time of zero, and at very high currents the time can't fall below $0.491\, T_D$. If you need a faster trip for
close-in faults, then add an instantaneous pickup.

## Direction

A line between two sources carries fault current in either direction. `RG1_SUBA_L1` should trip for a fault on line 1, but not for one on the
generator side of bus 2, even though the current may be as large. The size of the current can't tell the two apart. Its angle can.

An angle needs a reference. A directional element compares the current with a voltage, the *polarizing* voltage, whose angle stays
about the same wherever the fault is. If the fault is forward, then the current lags the reference by the angle of the impedance, between
60° and 90° on a transmission line. If the fault is behind the relay, the same current flows the other way, and its angle differs by 180°.

### The torque test

The *torque angle* $\theta$ turns the reference to where a forward current is expected. The element calls the fault forward if the current
is within 90° of that line. Written with complex numbers, the test is as follows:

$$T = \operatorname{Re}\left( I_\text{op} \cdot \left( V_\text{pol}\, e^{-j\theta} \right)^* \right) \ge 0 \tag{6}$$

The name comes from induction-cup relays, where $T$ was the actual torque on the cup. It's largest when the current lies exactly on the torque
line, and zero at right angles to it. The following table shows what Vail uses for $I_\text{op}$ and $V_\text{pol}$.

| Element measures | $I_\text{op}$ | $V_\text{pol}$ |
| --- | --- | --- |
| Highest phase current, I1 | Current of the phase with the most current | For phase A, $j(V_b - V_c)$, and in turn for B and C |
| 3I0 | $3 I_0$ | $-3 V_0$ |
| 3I2 | $3 I_2$ | $-3 V_2$ |

Each choice has a reason:

- **Phase elements.** A fault from A to ground pulls down $V_a$, so $V_a$ is a poor reference. The voltage between the other two phases
  stays. It is at a right angle to $V_a$, so this method is called *quadrature* polarization. The factor $j$ turns it back.
- **Ground and negative-sequence elements.** A fault is the source of zero and negative sequence. Those currents flow from the fault through
  the network to ground behind the relay. That path gives $V_0 = -Z_{0,\text{behind}} I_0$, which is why the sign is negative.

The following figure draws the test for the fault of the first example, with the angles that Vail calculates.

![Two phasor diagrams. In each, the current lies near the torque line, well inside the forward half.](figures/10-direction.svg "The direction test for a 1LG fault at 50% of line 1")

The code follows equation (10.6) closely. It ignores the sign of the torque angle, so 75 and −75 mean the same.

```cpp src/protection/protection_engine.cpp
    const Complex v_ref = v_pol * phasor_deg(1.0, -mta_deg);
    const Real torque = (i_op * std::conj(v_ref)).real();
    const bool seq_dir_ok = (oc.direction == DirectionMode::Forward) ? (torque >= 0.0) : (torque < 0.0);

    const bool unbalanced = oc.quantity == OCQuantity::NeutralResidual3I0
                         || oc.quantity == OCQuantity::NegativeSeq3I2;
    // ...
    if (unbalanced && std::abs(i_sec_012.v2) > 1e-4 && std::abs(v_sec_012.v2) > 1e-4) {
        return seq_dir_ok && agrees(-v_sec_012.v2, i_sec_012.v2);
    }
    const Complex v1 = with_memory(v_sec_012.v1, v_memory_sec_abc.to_012().v1);
    if (std::abs(i_sec_012.v1) > 1e-4 && std::abs(v1) > 1e-4) {
        return seq_dir_ok && agrees(v1, i_sec_012.v1);
    }
    return seq_dir_ok;
```

The second half is a second opinion, and both have to agree. It protects ground elements on parallel lines. The zero-sequence coupling between
two lines can drive a current through a healthy line that looks like a forward fault at both of its ends. The second opinion comes from
another sequence:

- **Elements that measure 3I0 or 3I2** use the negative sequence. It hardly couples between lines, and a balanced load has none of it, so load
  can't decide the direction of a ground fault.
- **Phase elements** use the positive sequence, which every fault has.

Two special cases remain:

- A bolted three-phase fault at the relay leaves no voltage. Below 0.5% of the voltage before the fault, an element takes that earlier voltage, as a relay with memory does.
- If the polarizing voltage or the current is still zero, then a forward element counts the direction as right, and a reverse element doesn't.

With 100 Ω at 90% of line 1 and the sample's power flow, `RG2_SUBB_L1` measures 600 A of 3I0 on its 240 A pickup. The load flows the other
way, and 67N still sees a forward fault. It operates in 5.07 s.

### Compare with the current in a neutral {#neutral-current}

Near a strong ground source, $V_0$ can be too small for a real relay to measure. The current in a transformer neutral is a second reference.
It comes up from ground and goes on to the fault, so it is in phase with $3 I_0$ in a branch that leads there. No torque angle is needed.

To use it, follow these steps:

1. Add a relay in the neutral of the transformer or grounding bank.
2. Select the directional element that measures **Ground (3I0)**.
3. Set **Compares with** to **Current in** that relay.

While the neutral carries less than 5% of the current in the element, the element compares with the voltage. The second opinion still applies.

> **Caution:** Choose a neutral whose current always comes *up* during a ground fault. That holds for a delta-wye transformer. The current in
> the neutral of an autotransformer can turn around, depending on the side of the fault.

In a script, set `element.polarization` to `"dual"` and `element.polarizing_relay` to the relay in the neutral. Scripts have two more
choices for elements that don't measure 3I0: `V0` compares the zero-sequence current and voltage, and `V2` the negative-sequence ones.

### Worked example: is the fault forward? {#example-direction}

For the same fault at 50% of line 1, the relay at SUBA has the following values:

- $-3V_0 = 26.73$ kV at 2.18°
- $3I_0 = 2048.0$ A at −86.11°

The torque angle of 67N is 75°. To test the direction, follow these steps:

1. Turn the reference: $2.18° - 75° = -72.82°$. That is the torque line.
2. Find the angle from the torque line to the current: $-86.11° - (-72.82°) = -13.3°$.
3. Compare with 90°: $13.3° < 90°$, so the fault is forward. The cosine is 0.973, close to the maximum.

The positive-sequence test gives −10.5°, so it agrees. For 67P, the reference $jV_{bc}$ is at 0.05°, the torque angle is 60°, and $I_a$ is at
−86.33°. The difference is −26.4°, which is also forward.

If the same kind of fault is at bus 2, behind the relay, then the angle for 67N becomes 171.2°. The current flows out of the line toward the bus,
and the element doesn't operate.

## Conditions between elements

Every overcurrent element and distance zone has two settings that connect it to the others at its relay:

- **Enabled by** names one other element. This one operates only while that one picks up. The usual name is *torque control*.
- **Trips the breaker** can be cleared. The element then has a pickup and a direction but no time. It's useful to enable others, to send a pilot signal, or in
  a [trip equation](11-distance-and-pilot.md#trip-equation).

Two examples are common. A *fault detector* 50P enables the distance zones, so that a blown VT fuse can't trip them on load. Or a Zone 2
enables a 51 element, which then sees only what the zone sees.

Vail first works out what each element measures by itself, and then applies the conditions. The following excerpt follows a chain of conditions to its
end: A needs B, B needs C, and C has to pick up.

```cpp src/protection/protection_engine.cpp
    // An element that is not there or not in use has not picked up.
    // Neither have elements that wait for each other.
    const auto works = [&](const std::string& id) {
        const std::string* at = &id;
        for (std::size_t steps = 0; steps <= rules.size(); ++steps) {
            const auto seen = measured.find(*at);
            const auto rule = rules.find(*at);
            if (seen == measured.end() || !seen->second || rule == rules.end()) return false;
            if (rule->second.enabled_by->empty()) return true;
            at = rule->second.enabled_by;
        }
        return false;
    };
```

The rules that follow from this code are worth knowing:

- Pickup counts, not the trip. The delay of the enabling element adds nothing.
- The whole element counts, not the phase. Any phase or loop of one enables the other.
- Both elements have to be in the same relay. The dialog offers only those.
- If the enabling element is out of use or not finished, then the enabled one never operates.

In the **Relays** panel, an element that sees the fault but isn't enabled says **held back**. One that doesn't trip by itself says **picks up**.

> **Try it:** In a script, set `relay.overcurrent["67N"].enabled_by = "Z2G"` and solve the fault again. The time stays 0.917 s, because the
> ground zone Z2G sees this fault. With `"Z2P"`, the phase zone doesn't, and the element is held back.

## The time of the relay

Each element that sees the fault has a time. The relay trips with the first one, and the fault is cleared when the breaker has interrupted the current:

$$t_\text{relay} = \min_{\text{elements}} t_\text{element}, \qquad t_\text{clear} = t_\text{relay} + t_\text{breaker} \tag{7}$$

The breaker time is the field **Trip time** of the **Relay Group** dialog. It starts at 0.05 s, which is three cycles at 60 Hz. Zones, differential elements, and pilot
schemes compete in the same comparison. The following loop is all there is to it.

```cpp src/protection/protection_engine.cpp
        // Identify fastest operating element in this RelayGroup
        for (const auto& op : ev.element_ops) {
            if (op.picked_up && op.relay_operate_time_sec
                && *op.relay_operate_time_sec < ev.fastest_relay_time_sec) {
                ev.will_trip = true;
                ev.fastest_element_id = op.element_id;
                ev.fastest_relay_time_sec = *op.relay_operate_time_sec;
                ev.fastest_breaker_clear_time_sec = *op.breaker_clear_time_sec;
            }
        }
```

For the 1LG fault at 50% of line 1, four elements of `RG1_SUBA_L1` operate. Each of them alone would open this breaker:

| Element | Relay time | Breaker open |
| --- | --- | --- |
| Z1G, instantaneous | 0.000 s | 0.050 s |
| Z2G, delayed | 0.300 s | 0.350 s |
| 67N | 0.917 s | 0.967 s |
| 67P | 6.589 s | 6.639 s |

The relay trips in Zone 1, at once. The overcurrent elements are there for when the zones fail to see the fault, for example because of
its resistance. [Distance, differential, and pilot schemes](11-distance-and-pilot.md) explains the zones.

> **Note:** All times in charts, pairs, and lists are relay times, without the breaker. Only the clearing time includes it. This evaluation is for one state of the network,
> with all breakers as they are at the start of the fault. [Stepped events](11-distance-and-pilot.md#stepped-events) continue from there.

### Why a relay stays silent

If an element doesn't operate and you expected it to, then go through the following list in order. It's the order in which the code checks.

1. Is the relay group in service, and is its branch? A fault on the line side of an open breaker also silences the relay there.
2. Is the element in use, and is its recorded relay in service?
3. Does the element have a CT ratio and a VT ratio? It needs both, even if it measures current only.
4. Is the direction right? A script shows it as `direction_ok`.
5. Is the current above pickup? A script shows `multiple`.
6. Does the element that enables it pick up? A script names it in `held_by`.

## Check the numbers yourself

The following command runs every calculation in this chapter. The constants of the curves in the script are typed in separately, so the comparison
checks the table in this chapter as well.

```shell
python docs/guide/examples/ch10_overcurrent.py
```

The output is as follows:

<!-- output: ch10_overcurrent.py -->
```output
1LG at 50% of line 1, seen by RG1_SUBA_L1
  Ia  1963.84 at  -86.33 deg A,  3I0  2048.04 at  -86.11 deg A

67P: 1963.8 A = 12.274 A secondary, M = 2.4548
  time by hand 6.5890 s, Vail 6.5890 s
  with the breaker 6.6390 s, Vail 6.6390 s

67N: 2048.0 A = 12.800 A secondary, M = 8.5335
  time by hand 0.9168 s, Vail 0.9168 s
  with the breaker 0.9668 s, Vail 0.9668 s

Direction (forward within 90 deg)
  67N: -3V0    26.73 at    2.18 deg kV, 3I0 is -13.3 deg from the torque line, cos 0.973
  67N, positive sequence check: -10.5 deg
  67P: jVbc   136.41 at    0.05 deg kV, Ia is -26.4 deg from the torque line
  Fault at bus 2, behind the relay: 171.2 deg, Vail says forward: False

Dial of 67N for 0.5 s at 2048.0 A: 0.6544 by hand, 0.6544 from Vail

Every curve at M = 5 and dial 1
  U1                         0.3405 s by hand    0.3405 s from Vail
  U2                         0.4279 s by hand    0.4279 s from Vail
  U3                         0.2580 s by hand    0.2580 s from Vail
  U4                         0.2714 s by hand    0.2714 s from Vail
  U5                         0.1072 s by hand    0.1072 s from Vail
  IEEE moderately inverse    1.6883 s by hand    1.6883 s from Vail
  IEEE very inverse          1.3081 s by hand    1.3081 s from Vail
  IEEE extremely inverse     1.2967 s by hand    1.2967 s from Vail
  C1                         4.2797 s by hand    4.2797 s from Vail
  C2                         3.3750 s by hand    3.3750 s from Vail
  C3                         3.3333 s by hand    3.3333 s from Vail
  C4                        30.0000 s by hand   30.0000 s from Vail
  C5                         0.7519 s by hand    0.7519 s from Vail

67N with a condition, same fault
  enabled by Z2G: 0.9168 s
  enabled by Z2P: held back by Z2P

First to trip: Z1G, 0.000 s, breaker open at 0.050 s
```

## Where to find it in the code

The following table lists the files for this chapter.

| File | What it holds |
| --- | --- |
| `include/vail/protection/relay_models.hpp` | Relay groups, recorded relays, elements, and their settings |
| `src/protection/protection_engine.cpp` | Curves, direction, conditions, and what each relay does for a fault |
| `src/protection/coordination.cpp` | Places and currents of relays, curve with instantaneous, time dial for a time |
| `src/edit/relay_edit.cpp` | Starting values of new elements, names, and checks of settings |
| `src/app/relays_panel.cpp` | The **Relays** panel and the settings window |
| `src/app/curve_plot.cpp` | The chart of time-current curves |
| `tests/test_protection.cpp`, `tests/test_transformers.cpp` | Tests of curves, and of relays at transformers and in neutrals |

## What to remember

- A relay group is at one end of a branch and looks into it. Its elements hold all the settings, including their own CT and VT ratios.
- Divide the primary current by the CT ratio and the pickup to get $M$. The curve and the time dial turn $M$ into a time.
- A directional element compares the current with a voltage turned by the torque angle. Within 90°, the fault is forward.
- The relay time is that of its fastest element, and the breaker adds its own.

Next, [distance, differential, and pilot schemes](11-distance-and-pilot.md) adds the elements that know where the fault is.
