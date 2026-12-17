# Symmetrical components

Most faults aren't balanced. One phase falls to ground while the other two stay healthy, and the three phases then influence each
other through every line and transformer. Solving for all three phases together is possible, but large and hard to follow. In 1918,
Charles Fortescue showed a way around it: any three phasors are the sum of three balanced sets. Vail solves each set by itself, and
adds the results.

> **In this chapter:** You learn how to do the following:
>
> - Split three phase quantities into positive, negative, and zero sequence, and put them back together.
> - Explain why a balanced network keeps the three sequences apart.
> - Follow a current through a delta-wye transformer.
> - Read the sequence values that Vail shows, and tell what each one says about a fault.

## The three sets

The following figure shows the three sets and their sum.

![Phasor diagrams of the positive, negative, and zero sequence, and of three unbalanced phasors that are their sum.](figures/05-three-sets.svg "Three balanced sets add up to any three phasors")

Each set describes a simple pattern:

- **Positive sequence** (1): three equal phasors, one third of a turn apart, in the order a, b, c. Generators produce this set, and
  it's all that exists in a healthy, balanced system.
- **Negative sequence** (2): three equal phasors, one third of a turn apart, in the order a, c, b. It appears in every unbalanced
  fault, and in no balanced one.
- **Zero sequence** (0): three identical phasors. Their sum isn't zero, so this set needs a path to ground.

## The operator a

The calculation uses a number that turns a phasor by one third of a turn:

$$a = 1\angle 120\degree = -\frac{1}{2} + j\frac{\sqrt{3}}{2}, \qquad a^2 = 1\angle 240\degree, \qquad a^3 = 1, \qquad 1 + a + a^2 = 0 \tag{1}$$

In a positive-sequence set, phase b is $a^2$ times phase a, because it lags by 120°. Phase c is $a$ times phase a. In a
negative-sequence set, the two swap. If you add the three sets in each phase, you get the following equations:

$$\begin{bmatrix} I_a \\ I_b \\ I_c \end{bmatrix} = \begin{bmatrix} 1 & 1 & 1 \\ 1 & a^2 & a \\ 1 & a & a^2 \end{bmatrix}
\begin{bmatrix} I_0 \\ I_1 \\ I_2 \end{bmatrix} \tag{2}$$

To go the other way, invert the matrix. Because $1 + a + a^2 = 0$, the inverse has the same form:

$$\begin{bmatrix} I_0 \\ I_1 \\ I_2 \end{bmatrix} = \frac{1}{3}\, \begin{bmatrix} 1 & 1 & 1 \\ 1 & a & a^2 \\ 1 & a^2 & a \end{bmatrix}
\begin{bmatrix} I_a \\ I_b \\ I_c \end{bmatrix} \tag{3}$$

The same equations hold for voltages. The values $I_0$, $I_1$, and $I_2$ are those of phase a. Phases b and c follow from them by
equation (5.2), so three numbers describe everything.

In Vail, two small types hold the two forms, and each has a function that gives the other:

```cpp include/vail/core/types.hpp
/// Three-phase phasors: Phase A, Phase B, Phase C.
struct PhaseABC {
    Complex a{0.0, 0.0};
    Complex b{0.0, 0.0};
    Complex c{0.0, 0.0};

    [[nodiscard]] Complex residual_3i0() const noexcept {
        return a + b + c;
    }

    [[nodiscard]] Seq012 to_012() const noexcept {
        constexpr Real kOneThird = 1.0 / 3.0;
        return Seq012{
            (a + b + c) * kOneThird,
            (a + kAlpha * b + kAlpha2 * c) * kOneThird,
            (a + kAlpha2 * b + kAlpha * c) * kOneThird
        };
    }
};

inline PhaseABC Seq012::to_abc() const noexcept {
    return PhaseABC{
        v0 + v1 + v2,
        v0 + kAlpha2 * v1 + kAlpha * v2,
        v0 + kAlpha * v1 + kAlpha2 * v2
    };
}
```

The solvers work with `Seq012` from start to finish. They call `to_abc()` at the end, when the window, a script, or a relay needs phase
values.

### Worked example: split the currents of a faulted line {#example-split}

Phase A of bus 3 in the sample network has a fault to ground. At the bus 2 end of `LINE_2_3_CKT1`, the currents that flow into the line
are as follows, in amperes:

| Phase | Magnitude and angle | Real and imaginary part |
| --- | --- | --- |
| A | $898.3 \angle -86.6\degree$ | $52.78 - j896.72$ |
| B | $114.3 \angle 90.6\degree$ | $-1.20 + j114.27$ |
| C | $116.8 \angle 84.5\degree$ | $11.28 + j116.27$ |

To find the zero sequence, add the three and divide by 3:

$$I_0 = \frac{(52.78 - 1.20 + 11.28) + j(-896.72 + 114.27 + 116.27)}{3} = 20.95 - j222.06 = 223.05 \angle -84.6\degree$$

For the positive sequence, turn phase B by 120° and phase C by 240° before you add them:

$$\begin{aligned}
a\, I_b &= 114.3 \angle 210.6\degree = -98.36 - j58.17 \\
a^2 I_c &= 116.8 \angle 324.5\degree = 95.05 - j67.91 \\
I_1 &= \frac{(52.78 - 98.36 + 95.05) + j(-896.72 - 58.17 - 67.91)}{3} = 16.49 - j340.93 = 341.3 \angle -87.2\degree
\end{aligned}$$

For the negative sequence, turn them the other way round. The result is $I_2 = 334.1 \angle -87.4\degree$.

The three values have nearly the same angle. That is typical of a fault from phase A to ground. Phase A is their plain sum, so it's
large. In phases B and C, they largely cancel.

> **Try it:** In the application, open the sample network, and place a 1LG fault on bus 3. Then change **Show** in the toolbar from
> **Phase A** to the sequence quantities. The numbers on the diagram change to the values that you worked out.

## Why the sequences stay apart

Splitting one set of phasors into three is only useful if each can be solved by itself. For a line whose phases are alike, it can.

Let each phase have a self impedance $Z_s$, and let each pair of phases have a mutual impedance $Z_m$. The voltage drop along the line is:

$$\begin{bmatrix} V_a \\ V_b \\ V_c \end{bmatrix} = \begin{bmatrix} Z_s & Z_m & Z_m \\ Z_m & Z_s & Z_m \\ Z_m & Z_m & Z_s \end{bmatrix}
\begin{bmatrix} I_a \\ I_b \\ I_c \end{bmatrix}$$

Each voltage depends on all three currents. If you replace the phase values by sequence values with equation (5.2), the matrix becomes
diagonal:

$$\begin{aligned}
V_0 &= (Z_s + 2 Z_m)\, I_0 = Z_0 I_0 \\
V_1 &= (Z_s - Z_m)\, I_1 = Z_1 I_1 \\
V_2 &= (Z_s - Z_m)\, I_2 = Z_2 I_2
\end{aligned} \tag{4}$$

You can see why without algebra. In the positive and negative sequence, the three currents add up to zero. The currents in the other
two phases then add up to minus the current in the first, so the coupling subtracts $Z_m$. In the zero sequence, all three currents are the
same, and the coupling adds $2 Z_m$.

> **Key idea:** In a balanced network, the sequences don't influence each other. One large problem with three coupled phases becomes
> three small problems with one phase each. They meet at one place only: the fault, where the balance ends.

### Worked example: self and mutual impedance of a line {#example-line}

`LINE_2_3_CKT1` has $Z_1 = 0.012 + j0.08$ and $Z_0 = 0.036 + j0.24$ per unit. Solve equation (5.4) for the phase values:

$$\begin{aligned}
Z_m &= \frac{Z_0 - Z_1}{3} = \frac{0.024 + j0.16}{3} = 0.008 + j0.0533 \\
Z_s &= \frac{Z_0 + 2 Z_1}{3} = \frac{0.060 + j0.40}{3} = 0.020 + j0.1333
\end{aligned}$$

The zero-sequence impedance is three times the positive-sequence one. That is a common ratio for overhead lines, because the
zero-sequence current returns through the ground and the shield wires.

## Assumptions

The separation rests on two assumptions, and Vail makes both:

- **Every line is balanced.** Real lines are only approximately so, unless they're transposed. Vail has one value for each sequence
  and no coupling between sequences.
- **Every machine, transformer, and load is the same in all three phases.**

> **Limitation:** Vail can't represent an untransposed line exactly, or a single-phase load. Programs that work with the three phases
> directly can.

One exception to the separation between lines does matter, and Vail includes it: zero-sequence currents in parallel lines induce voltages
in each other. [Mutual coupling](06-network-model.md#mutual-coupling) shows how it enters the network.

## Sequence impedances of equipment

Each kind of equipment has its own impedance in each sequence. The following table shows what Vail uses in fault studies.

| Equipment | Positive | Negative | Zero |
| --- | --- | --- | --- |
| Generator | `ra_pu`, `xd_sub_pu`, with a voltage behind it | `r2_pu`, `x2_pu` | `r0_pu`, `x0_pu`, plus three times the neutral impedance |
| Line | `r1_pu`, `x1_pu`, `b1_pu` | `r2_pu`, `x2_pu`, `b2_pu`; those of positive sequence where they're zero | `r0_pu`, `x0_pu`, `b0_pu` |
| Transformer | `r1_pu`, `x1_pu` | Same | `r0_pu`, `x0_pu`, if the windings give a path |
| Grounding bank | Open | Open | `r0_pu`, `x0_pu`, plus three times the neutral impedance |
| Shunt | `g_mw`, `b_mvar` | Same | Same if it's a grounded wye, otherwise open |
| Load, if included | From its MW and Mvar | Same | Same if it's a grounded wye, otherwise open |
| Inverter | A controlled current source | A controlled current source | Open |

Two patterns are worth remembering. Equipment that stands still has the same impedance in positive and negative sequence, because it
can't tell in which order the phases come. A rotating machine can tell, so its values differ. Zero sequence depends on the grounding
more than on the equipment.

### Why a neutral impedance counts three times

The three zero-sequence currents are equal, and they all return through the neutral. An impedance $Z_n$ between the neutral and ground
therefore carries $3 I_0$, and the voltage across it is $3 I_0 Z_n$. The circuit for zero sequence shows one phase with the current $I_0$.
To get the same voltage there, use an impedance of $3 Z_n$:

$$Z_0 = Z_\text{equipment} + 3 Z_n \tag{5}$$

You see this factor in many places in the code, for example in the generator:

```cpp include/vail/core/network.hpp
[[nodiscard]] Complex z0_fault_pu() const noexcept {
    if (!grounded) return {1e9, 1e9};
    return {r0_pu + 3.0 * rn_pu, x0_pu + 3.0 * xn_pu};
}
```

> **Important:** Enter the actual impedance between the neutral and ground. Don't multiply it by 3 yourself.

## Through a delta-wye transformer

A delta-wye transformer turns the voltages and currents. In the North American standard, the high side leads the low side by 30° in
positive sequence. In negative sequence, the order of the phases is reversed, so the high side lags by 30°. The following figure shows both.

![Two phasor diagrams. In positive sequence the 138 kV side leads the 13.8 kV side by 30 degrees, and in negative sequence it lags by 30 degrees.](figures/05-delta-wye.svg "The step-up transformer `GSU_T1` turns the two sequences in opposite directions")

Zero sequence is different. Equal currents in the three phases can circulate inside a delta, but they can't leave it. So zero-sequence
current stops at a delta winding, and the line currents on that side have no zero sequence.

The following figure shows the result for a fault to ground on the wye side. Current flows in one phase on the wye side, and in two
phases on the delta side.

![A phase A to ground fault on the wye side of a transformer. One winding carries current, and on the delta side the current comes in on phase a and goes back on phase b.](figures/05-ground-fault-delta.svg "A ground fault on the wye side looks like a phase-to-phase fault from the delta side. Which two phases carry current depends on how the delta is connected.")

### Worked example: from the wye side to the delta side {#example-delta}

For the same fault at bus 3, the currents from `GSU_T1` into bus 2 are $I_1 = 682.7 \angle -87.2\degree$ and
$I_2 = 668.2 \angle -87.4\degree$ amperes, and there is zero-sequence current as well. To find the currents on the 13.8 kV side, follow these
steps:

1. Multiply by the voltage ratio, $138 / 13.8 = 10$. The currents are now $6827$ A and $6682$ A.
2. Turn the positive sequence back by 30°: $I_1 = 6827 \angle -117.2\degree$.
3. Turn the negative sequence forward by 30°: $I_2 = 6682 \angle -57.4\degree$.
4. Set $I_0 = 0$, because the delta blocks it.
5. Add them for each phase with equation (5.2).

For phase A, the two parts are 59.8° apart, so they add up to $11{,}707$ A. In phase C, they're almost opposite, and 146 A remains. Phase B carries
$11{,}691$ A in the other direction. That is the pattern in the figure: the current goes out on one phase and comes back on another.

The small current in phase C isn't an error. The two networks differ a little, for example because of the inverter at bus 6, so $I_1$ and
$I_2$ aren't exactly equal.

In Vail, the turn comes from the winding connections. A transformer stores a connection for each winding, and the following function gives the
angle of each one relative to a wye winding:

```cpp src/core/network.cpp
Real NetworkModel::winding_shift_deg(WindingConnection connection) noexcept {
    if (connection == WindingConnection::DeltaLagging) return -30.0;
    if (connection == WindingConnection::DeltaLeading) return 30.0;
    return 0.0;
}
```

The sample transformer has a grounded wye on the 138 kV side and a lagging delta on the 13.8 kV side. Its shift is $0 - (-30) = 30$
degrees: the primary leads. If you also enter a value in the `phase_shift_deg` field, Vail adds it to that angle.

> **Caution:** Don't enter 30° in `phase_shift_deg` for an ordinary delta-wye transformer. The winding connections already cause that
> shift, and the entered angle comes on top.

## What each sequence tells you

Engineers use sequence values because each one is a clear sign of something. The following table shows what to look for.

| You see | It means |
| --- | --- |
| Only positive sequence | A balanced condition: load, or a fault of all three phases |
| Positive and negative, no zero | A fault between phases that doesn't touch ground, or a ground fault on the other side of a delta |
| All three | A fault to ground, with a path for ground current to this place |
| Zero sequence without a fault on this side | A grounded transformer or a coupled line near the fault |

Relays build on the same signs. A ground overcurrent relay measures the *residual current* $3 I_0 = I_a + I_b + I_c$, which is close to
zero in a healthy system. It can be set far below the load current. [Relays and overcurrent elements](10-relays-and-overcurrent.md)
continues from here.

> **Note:** Programs and relays show either $I_0$ or $3 I_0$. In the window, Vail shows $3 I_0$ and labels it **3 x Zero**. In a script,
> `zero` is $I_0$ and `residual` is $3 I_0$.

## Where to find it in the code

The following table lists the files behind this chapter.

| File | What it holds |
| --- | --- |
| `include/vail/core/types.hpp` | The operator $a$, `Seq012`, `PhaseABC`, and conversions of 3 by 3 matrices |
| `include/vail/core/network.hpp` | The sequence data of every kind of equipment |
| `src/core/network.cpp` | Phase shift and zero-sequence behavior of transformers |
| `src/shortcircuit/short_circuit_solver.cpp` | The place where the sequences meet: the fault |

## Check the numbers yourself

The following command repeats the examples of this chapter:

```powershell
python docs/guide/examples/ch05_sequences.py
```

The output is as follows:

<!-- output: ch05_sequences.py -->
```output
Line 1 at bus 2, amperes
  I0  by hand    223.05 at  -84.61 deg   Vail    223.05 at  -84.61 deg
  I1  by hand    341.33 at  -87.23 deg   Vail    341.33 at  -87.23 deg
  I2  by hand    334.08 at  -87.37 deg   Vail    334.08 at  -87.37 deg
  residual 3I0 = 669.14 A

Step-up transformer, 13.8 kV side, amperes
  Ia  by hand  11706.82 at  -87.65 deg   Vail  11706.82 at  -87.65 deg
  Ib  by hand  11690.46 at   93.06 deg   Vail  11690.46 at   93.06 deg
  Ic  by hand    146.01 at    9.13 deg   Vail    146.01 at    9.13 deg

Line 1: self 0.0200+0.1333j pu, mutual between phases 0.0080+0.0533j pu
```

## What to remember

- Any three phasors are the sum of a positive, a negative, and a zero-sequence set. Equations (5.2) and (5.3) convert.
- In a balanced network, each sequence is a separate circuit with its own impedances.
- Zero sequence needs a path to ground. Grounding, wye and delta windings, and neutral impedances decide where it flows.
- A delta-wye transformer turns positive and negative sequence by 30° in opposite directions, and blocks zero sequence.

Next, [the network model](06-network-model.md) turns every piece of equipment into numbers in a matrix, one matrix for each sequence.
