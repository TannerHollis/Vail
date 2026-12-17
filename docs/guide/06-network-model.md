# Network model

Power flow and fault studies start from the same data: buses, and the equipment between them. This chapter shows how Vail stores that
data, and how it turns each piece of equipment into a few numbers in a matrix. By the end, you can build the matrices of the sample
network yourself, and get the same fault impedances as Vail to six digits.

> **In this chapter:** You learn how to do the following:
>
> - Write the equations of a network as one matrix equation, and explain each number in it.
> - Find the entries of a line, a transformer, a grounding bank, and a load.
> - Tell from the winding connections where zero-sequence current can flow.
> - Account for mutual coupling between parallel lines, and for an impedance in a transformer neutral.

## The model in memory

One class holds the network. `NetworkModel` has a list for each kind of equipment, and nothing that depends on a study or a window.

```cpp include/vail/core/network.hpp
class NetworkModel {
    // ...
    Real base_mva_{100.0};
    Real frequency_hz_{60.0};

    std::vector<Substation> substations_;
    std::vector<Bus> buses_;
    std::unordered_map<int, std::size_t> bus_id_to_idx_;

    std::vector<TransmissionLine> lines_;
    std::vector<MutualCouplingPair> mutuals_;
    std::vector<Transformer2W> transformers_2w_;
    std::vector<Transformer3W> transformers_3w_;
    std::vector<Generator> generators_;
    std::vector<InverterBasedResource> ibrs_;
    std::vector<Load> loads_;
    std::vector<Shunt> shunts_;
    std::vector<GroundingBank> grounding_banks_;
};
```

Two kinds of numbers identify a bus, and it helps to keep them apart:

- The *bus number* (`id`) is yours. It's what you see in the window, and it can be any whole number from 1 up.
- The *index* is the place of the bus in the list, counted from 0. It's the row and column of the bus in every matrix.

The map `bus_id_to_idx_` leads from one to the other. Equipment refers to buses by number, so renumbering a bus means changing each
reference. `renumber_bus()` does that for the network.

> **Note:** A `NetworkModel` holds plain values, without pointers between objects. Copying it gives an independent network. Vail relies
> on that everywhere: each study changes a copy, and undo keeps old copies.

## From a network to equations

At every bus, the currents into the equipment add up to the current that is injected from outside. The current through a piece of
equipment depends on the voltages at its ends. Together, that gives one equation for each bus, and all of them in one line:

$$\mathbf{I} = \mathbf{Y}\, \mathbf{V} \tag{1}$$

$\mathbf{V}$ is the list of bus voltages, and $\mathbf{I}$ is the list of injected currents. $\mathbf{Y}$ is the *admittance matrix*.
An admittance is the inverse of an impedance, so a large admittance means a strong connection.

Two rules describe the matrix of a network without transformer taps:

- The entry $Y_{ii}$ on the diagonal is the sum of all admittances that touch bus $i$.
- The entry $Y_{ij}$ beside the diagonal is minus the admittance between the buses $i$ and $j$. It's zero if nothing joins them.

## The matrix, piece by piece

You don't have to collect what touches a bus. You can go through the equipment in any order, and let each piece add its own share. This
share is called a *stamp*. The following figure shows the stamp of a line.

![A line between buses 2 and 3, and a 6 by 6 matrix in which it fills the places 2-2, 2-3, 3-2, and 3-3.](figures/06-stamp.svg "A branch touches only the rows and columns of its own buses")

In the code, a *builder* collects the numbers. If several pieces of equipment add to the same place, it adds them up. The following
excerpt is the part for lines, in the matrix for power flow:

```cpp src/compute/sparse_solver.cpp
Complex y_ser{}, y_sh_f{}, y_sh_t{};
NetworkModel::compute_line_pi_params(line, 1, y_ser, y_sh_f, y_sh_t);

builder.add(*i_from, *i_from, y_ser + y_sh_f);
builder.add(*i_to, *i_to, y_ser + y_sh_t);
builder.add(*i_from, *i_to, -y_ser);
builder.add(*i_to, *i_from, -y_ser);
```

Most places in the matrix stay empty, because a bus has only a few neighbors. The following figure shows the pattern for the sample
network.

![The 6 by 6 pattern of the sample matrix next to the network as a graph. Every line or transformer in the graph is a pair of entries.](figures/06-pattern.svg "The admittance matrix has the shape of the network")

In a network with 10,000 buses, fewer than one place in a thousand is in use. [Sparse linear solver](07-sparse-solver.md) explains how
Vail takes advantage of that.

## Lines

A line has a series impedance along its length, and capacitance to ground. The *π model* puts half of the capacitance at each end, as in
the following figure.

![The pi model of a line: a series impedance between two buses, and half of the charging susceptance to ground at each end.](figures/06-pi.svg "The π model of a line")

With $y = 1 / (R + jX)$, the stamp of the line is:

$$\begin{bmatrix} I_\text{from} \\ I_\text{to} \end{bmatrix} = \begin{bmatrix} y + jB/2 & -y \\ -y & y + jB/2 \end{bmatrix}
\begin{bmatrix} V_\text{from} \\ V_\text{to} \end{bmatrix} \tag{2}$$

The fields are `r1_pu`, `x1_pu`, and `b1_pu` for positive sequence. The other two sequences have their own set. If the negative-sequence
impedance is zero, Vail uses the positive-sequence one, and the same goes for the charging.

### Worked example: the row of bus 3 {#example-row}

Bus 3 of the sample network has two parallel lines to bus 2, a line to bus 6, a transformer to bus 4, and a capacitor of 25 Mvar. To
find its row in the positive-sequence matrix, follow these steps:

1. Invert the impedance of each line to bus 2:

   $$y = \frac{1}{0.012 + j0.08} = \frac{0.012 - j0.08}{0.012^2 + 0.08^2} = 1.8337 - j12.2249$$

2. Add the two parallel lines. Minus the sum is the entry for bus 2: $Y_{32} = -3.6675 + j24.4499$.
3. Invert the impedance of the line to bus 6, $0.005 + j0.035$. The entry is $Y_{36} = -4 + j28$.
4. Invert the impedance of the transformer, $0.0015 + j0.05$. The entry is $Y_{34} = -0.5995 + j19.9820$.
5. Find the admittances to ground. The charging gives $2 \cdot j0.01 + j0.004 = j0.024$, and the capacitor gives $j25/100 = j0.25$.
6. Add everything for the diagonal:

$$Y_{33} = (3.6675 - j24.4499) + (4 - j28) + (0.5995 - j19.9820) + j0.274 = 8.2669 - j72.1579$$

You can check a row by adding it up. Without the parts to ground, the sum would be zero. Here, it's $j0.274$, which is what goes to
ground.

### Long lines

The π model treats the line as if all of its impedance were in one place. For a line longer than about 150 miles, the spread along the
length starts to matter. If you turn on `use_long_line_correction`, Vail applies the exact solution for a uniform line, with
$\gamma l = \sqrt{Z Y}$:

$$Z' = Z\, \frac{\sinh \gamma l}{\gamma l}, \qquad Y' = Y\, \frac{\tanh(\gamma l / 2)}{\gamma l / 2} \tag{3}$$

The code follows the formula step by step:

```cpp src/core/network.cpp
if (line.use_long_line_correction && std::abs(y_total) > 1e-12) {
    const Complex gamma_l = std::sqrt(z_total * y_total);
    if (std::abs(gamma_l) > 1e-9) {
        const Complex f_z = std::sinh(gamma_l) / gamma_l;
        const Complex half_gl = gamma_l * 0.5;
        const Complex f_y = std::tanh(half_gl) / half_gl;
        z_total *= f_z;
        y_total *= f_y;
    }
}
```

For the 25-mile line of the sample, $ZY = (0.012 + j0.08) \cdot j0.02 \approx -0.0016$, and the correction is less than 0.03%. That's
why it's off by default. If your line data comes from a program that corrects for length, leave it off. Otherwise, the correction counts
twice.

## Two-winding transformers

In per unit, a transformer on its nominal tap is the same as a line without charging. Two things make it different: taps and phase shift.

Picture an ideal transformer at the primary terminal, followed by the leakage impedance. The primary voltage is $t$ times the voltage
behind the ideal transformer, where $t = t_p \angle \theta$. The tap $t_p$ is the size of the ratio, and $\theta$ is the angle by which
the primary leads. The secondary has a tap $t_s$, and $y$ is the admittance of the leakage impedance.

An ideal transformer neither makes nor uses power. So where the voltages change by $t$, the currents change by $1/t^*$. That gives the
following stamp:

$$\mathbf{Y}_T = \begin{bmatrix} \dfrac{y + y_m}{t_p^2} & \dfrac{-y}{t^* t_s} \\ \dfrac{-y}{t\, t_s} & \dfrac{y}{t_s^2} \end{bmatrix} \tag{4}$$

The admittance $y_m$ is the magnetizing branch, `g_mag_pu` and `b_mag_pu`. The code has the same four lines:

```cpp src/core/network.cpp
y_pp = (y_leak + y_mag) / tp2;
y_ss = y_leak / ts2;
y_ps = -y_leak / (std::conj(tap_p) * tap_s);
y_sp = -y_leak / (tap_p * std::conj(tap_s));
```

Look at the two entries beside the diagonal. With a phase shift, they aren't equal, because the angle has opposite signs. A network with
phase shifts has a matrix that isn't symmetric, so the solver can't assume symmetry.

The angle $\theta$ is the shift of the winding connections plus the value in `phase_shift_deg`. Negative sequence uses $-\theta$, for the
reason that [symmetrical components](05-symmetrical-components.md#through-a-delta-wye-transformer) explains. In power flow, only the
entered value counts. The 30° of a delta-wye transformer turn the voltages of a whole region by the same angle, and that has no effect on
any flow. Vail leaves them out.

> **Limitation:** The leakage impedance stays the same when the tap or the angle changes. Real tap changers and phase shifters come with
> a table of impedances for their range.

### Zero sequence and winding connections {#zero-sequence}

In zero sequence, the winding connections decide whether there is a path at all. The following figure shows the main cases.

![Four zero-sequence circuits: a through path, a path from the primary to ground, an open circuit, and a T with a path to ground in the middle.](figures/06-zero-sequence.svg "Zero-sequence circuits of two-winding transformers. $Z_{gp}$ and $Z_{gs}$ are the impedances in the neutrals.")

The following table lists every combination that Vail distinguishes. *Grounded* means a grounded wye or an autotransformer winding.

| Primary | Secondary | Zero-sequence circuit |
| --- | --- | --- |
| Grounded | Grounded | Passes through from one side to the other |
| Grounded | Grounded, with buried delta | Passes through, with a path to ground in the middle |
| Grounded | Delta | Path from the primary to ground, secondary open |
| Grounded | Ungrounded wye, with buried delta | Path from the primary to ground, through the delta as well |
| Grounded | Ungrounded wye | Open |
| Delta | Grounded | Path from the secondary to ground, primary open |
| Ungrounded wye or delta | Ungrounded wye or delta | Open |

A winding can carry zero-sequence current only if another winding carries the opposite ampere-turns. A delta can, because the current
circulates in it. A second grounded winding can too, if the network on its side gives the current a way to flow.

### Buried delta

Many autotransformers have a third winding in delta that isn't connected to anything, to give zero-sequence current a path. `AUTO_T2` in
the sample has one. If you set `has_buried_tertiary_delta`, Vail splits the zero-sequence impedance into two equal arms. It puts the
impedance of the delta between their joint and ground. The joint isn't a bus, so Vail eliminates it with a star-to-mesh conversion:

$$\begin{aligned}
\Delta &= Z_p Z_s + Z_s Z_t + Z_t Z_p \\
y_{ps} &= \frac{Z_t}{\Delta}, \qquad y_{p0} = \frac{Z_s}{\Delta}, \qquad y_{s0} = \frac{Z_p}{\Delta}
\end{aligned} \tag{5}$$

The result is a circuit like the π model of a line, with $y_{ps}$ between the buses and the other two to ground.

> **Important:** The field `x0_tertiary_pu` is the middle leg of the T, from the joint to ground. Test reports give impedances between
> pairs of windings instead. If you have those, enter a three-winding transformer. Its dialog converts them for you.

## An impedance in the neutral

A resistor or reactor between a neutral and ground limits the ground fault current. For a grounded wye winding, it adds $3 Z_g$ in
series with the winding, as equation (5.5) shows. The fields are `rg_primary_pu`, `xg_primary_pu`, and the same two for the secondary.

An autotransformer is different. Its two windings share one neutral, so the current of both sides goes through the same impedance, and
the voltage across it lifts both. The impedance then isn't in series with either winding.

Vail starts with the stamp $\mathbf{Y}$ of the transformer with its neutral solidly grounded. Let $c_i$ convert one per unit of current
at terminal $i$ to the base of the winding on which $Z_n$ is given. With base voltages $V_i$, that is $c_i = V_n / V_i$. The neutral
rises by $e$, and each winding sees its terminal voltage minus $c_i e$:

$$e = 3 Z_n\, \mathbf{c}^T \mathbf{I}, \qquad \mathbf{I} = \mathbf{Y} (\mathbf{V} - \mathbf{c}\, e) \tag{6}$$

Solve the two equations for $\mathbf{I}$, and you get a corrected stamp:

$$\mathbf{Y}' = \mathbf{Y} - \frac{3 Z_n}{1 + 3 Z_n\, \mathbf{c}^T \mathbf{Y} \mathbf{c}}\, (\mathbf{Y} \mathbf{c})(\mathbf{c}^T \mathbf{Y}) \tag{7}$$

The function `lift_neutral()` is this formula. It works for two and three windings, with or without a buried delta, because it starts
from a finished stamp. In the following excerpt, `column` is $\mathbf{Y}\mathbf{c}$, `row` is $\mathbf{c}^T\mathbf{Y}$, and `both` is
$\mathbf{c}^T\mathbf{Y}\mathbf{c}$:

```cpp src/core/network.cpp
const Complex factor = 3.0 * zn / (1.0 + 3.0 * zn * both);
for (std::size_t i = 0; i < N; ++i) {
    for (std::size_t j = 0; j < N; ++j) y[i][j] -= factor * column[i] * row[j];
}
```

### Worked example: a reactor in the neutral of an autotransformer {#example-neutral}

A 230/138 kV autotransformer without a delta has $X_0 = 0.045$ per unit, and a reactor of $X_n = 0.02$ per unit on the 230 kV base. To
find its zero-sequence impedance, follow these steps:

1. Find the shares: $c_1 = 230/230 = 1$ for the high side, and $c_2 = 230/138 = 1.6667$ for the low side.
2. Multiply the stamp of a series admittance $y$ by them. The result is $(1 - 1.6667)\, y = -0.6667\, y$ on the high side, and
   $0.6667\, y$ on the low side.
3. Find $\mathbf{c}^T \mathbf{Y} \mathbf{c} = (1 - 1.6667)^2\, y = 0.4444\, y$.
4. Put both into equation (6.7). What remains is again a series branch, with the following impedance:

$$Z_0' = Z_0 + 3 Z_n \left(1 - \frac{V_H}{V_L}\right)^2 = j0.045 + 3 \cdot j0.02 \cdot 0.4444 = j0.07167$$

Adding $3 Z_n$ in series, as for a wye winding, would give $j0.105$. That is 47% too high.

The formula shows something else. If the two voltages were equal, the correction would be zero. The current would come in on one side, go
out on the other, and never reach the neutral.

## Three-winding transformers

A three-winding transformer is a star of three impedances around a point that isn't a bus. Factories measure impedances between two
windings at a time, with the third one open. The dialog takes these three values and converts them:

$$Z_p = \frac{Z_{ps} + Z_{pt} - Z_{st}}{2}, \qquad Z_s = \frac{Z_{ps} + Z_{st} - Z_{pt}}{2}, \qquad Z_t = \frac{Z_{pt} + Z_{st} - Z_{ps}}{2} \tag{8}$$

One of the three can come out slightly negative. That is normal. The star is a mathematical equivalent, and no leg of it exists in the
tank.

Vail doesn't add the star point to the matrix. It eliminates it, as the following figure shows.

![A star of three impedances on the left, and the equivalent triangle of admittances between the three buses on the right.](figures/06-star.svg "The star point disappears before the matrix is built")

With the leg admittances $y_i = 1/Z_i$ and their sum $y_\Sigma$, the stamp before taps is:

$$Y_{ii} = y_i - \frac{y_i^2}{y_\Sigma}, \qquad Y_{ij} = -\frac{y_i y_j}{y_\Sigma} \tag{9}$$

Zero sequence uses the same formula, and the winding connection decides how each leg ends:

- A grounded wye or an autotransformer winding joins its bus to the star point.
- A delta joins the star point to ground. Its leg counts in $y_\Sigma$, but its bus gets no entry.
- An ungrounded wye is left out.

> **Limitation:** Three-winding transformers don't have a magnetizing branch or an additional phase shift. Their taps are fixed. Only
> two-winding transformers can change taps during a power flow.

## Mutual coupling {#mutual-coupling}

Two lines on the same towers or the same right-of-way share their magnetic field. In positive and negative sequence, the three currents
of a line add up to zero, and little of their field reaches the neighbor. In zero sequence, the three currents add, and the effect is
large. The following figure shows the two parallel lines of the sample network.

![Two parallel lines between the same buses, with a zero-sequence mutual impedance between them.](figures/06-mutual.svg "Zero-sequence coupling of `LINE_2_3_CKT1` and `LINE_2_3_CKT2`")

The voltage along each line depends on the current in both:

$$\begin{bmatrix} V_1 \\ V_2 \end{bmatrix} = \begin{bmatrix} Z_{01} & Z_{m0} \\ Z_{m0} & Z_{02} \end{bmatrix} \begin{bmatrix} I_1 \\ I_2 \end{bmatrix} \tag{10}$$

Coupled lines can't be stamped one by one. Vail does the following instead:

1. It sorts the lines into groups that are coupled with each other, directly or through other lines. Most lines are alone in their group.
2. It writes the impedance matrix of each group, with the lines on the diagonal and the couplings beside it.
3. It inverts this small matrix.
4. It stamps the result. The entry for the lines $p$ and $q$ adds to the buses of both.

With $\mathbf{A}$ as the matrix that says where each line starts (+1) and ends (−1), steps 3 and 4 are:

$$\mathbf{Y}_0 = \mathbf{A}\, \mathbf{Z}_\text{group}^{-1}\, \mathbf{A}^T \tag{11}$$

### Worked example: two parallel lines with coupling {#example-mutual}

Both lines have $Z_0 = 0.036 + j0.24$, and the coupling is $Z_{m0} = 0.018 + j0.14$ per unit. Equal lines carry equal currents, so each
has a voltage of $(Z_0 + Z_{m0})\, I$. The two in parallel have the following impedance:

$$Z_\text{parallel} = \frac{Z_0 + Z_{m0}}{2} = \frac{0.054 + j0.38}{2} = 0.027 + j0.19$$

Without the coupling, it would be $0.018 + j0.12$. The coupling makes the zero-sequence path between the substations 58% longer. If you
leave it out, ground fault currents through these lines come out too high, and ground relays see faults in the wrong place.

### Lines that run together for a part of the way {#coupled-sections}

Two lines often share a right-of-way for a part of their length only. A coupling therefore has a section on each line: `from_pct_1` and
`to_pct_1` on the first, and `from_pct_2` and `to_pct_2` on the second, in percent from the first bus of the line. The impedance
`rm0_pu`, `xm0_pu` is that of the whole section, not per mile. Two lines can have several sections, each with its own impedance. A line can
also be coupled with any number of other lines, even along the same stretch. Each pair then has sections of its own.

Without a fault on the line, the place of a section makes no difference. The same current flows along the whole line, so the section adds
the same voltage wherever it is, and equation (6.10) needs only the sum. The place matters for a fault on a coupled line, where the
current is different on the two sides. [The virtual bus](09-short-circuit.md#virtual-bus) shows how Vail divides a section there.

The sign of the impedance says how the lines run. It's positive if both count from the same side, and negative if the first bus of one
line is next to the last bus of the other. To enter a coupling in the window, see [Mutual coupling in the window](15-desktop-app.md#coupling-editor).

The impedance between two lines is always smaller than what they have themselves. For a section with the shares $s_1$ and $s_2$ of the
two lines, Vail compares them as follows:

$$k = \frac{|Z_{m0}|}{\sqrt{s_1 |Z_{01}| \cdot s_2 |Z_{02}|}} \tag{12}$$

For the sample network, $k$ is $0.141 / 0.243 = 0.58$. A value of 1 or more isn't possible, and **Check Model** reports it. The check also
reports a section without an impedance, one that ends before it starts, and two sections that overlap.

## Equipment at one bus

Generators, loads, shunts, and grounding banks connect a bus to ground, so they add to one diagonal entry only. The following table
shows which matrix each one is part of.

| Equipment | Power flow | Fault, positive and negative | Fault, zero |
| --- | --- | --- | --- |
| Shunt | Admittance | Admittance | Admittance if it's a grounded wye |
| Load | Not in the matrix: it's a power | Admittance, only with `include_in_short_circuit` | Same, if it's a grounded wye |
| Generator | Not in the matrix: it's a power | $1 / (r + jx)$ | $1 / (z_0 + 3 z_n)$ if it's grounded |
| Inverter | Not in the matrix: it's a power | Not in the matrix: it's a current | Open |
| Grounding bank | Nothing | Nothing | $1 / (z_0 + 3 z_n)$ |

A load that takes part in fault studies becomes a fixed admittance of $(P - jQ) / (S_\text{base} V^2)$. $V$ is the voltage in the bus
data, but at least 0.5 per unit.

A *grounding bank* is a zigzag or a small wye-delta transformer that gives an ungrounded system a source of ground current. In a balanced
system, it does nothing except magnetize, so it exists in zero sequence only. Its impedances are per phase, and the neutral impedance
counts three times.

## One network, several matrices

Vail builds a matrix for each purpose. The following table shows how they differ.

| Matrix | Function | What is special |
| --- | --- | --- |
| Power flow | `build_powerflow_ybus()` | Positive sequence, no generators or loads, entered phase shifts only |
| Fault, positive | `build_shortcircuit_ybus()` with sequence 1 | With generators |
| Fault, negative | `build_shortcircuit_ybus()` with sequence 2 | With generators, phase shifts reversed |
| Fault, zero | `build_shortcircuit_ybus()` with sequence 0 | Winding connections, neutrals, mutual coupling, grounding banks |

A part of the network can have no path to ground in zero sequence. An example is a 13.8 kV bus on the delta side of a transformer, with
no grounded source. Its rows would add up to zero, and the matrix couldn't be solved. To prevent that, Vail adds a tiny admittance of
$-j10^{-11}$ to each diagonal entry of the fault matrices. The impedance to ground is then so large that a ground fault there draws
practically no current.

## Switching and checks {#switching}

Equipment with `in_service` set to false is left out of every matrix. Lines and transformers also have breakers:

- **A line** has one at each end, with a state for each pole. If the breaker is open at either end, the line is left out.
- **A transformer** has one at each side: `breaker_primary_closed`, `breaker_secondary_closed`, and `breaker_tertiary_closed`. In the dialog, they
  are under **Breakers**. An open side carries nothing, and the rest stays energized.

An open side of a transformer still matters in zero sequence. A grounded wye winding with a closed delta is a ground source, whether the other side
is connected or not. Vail gets the admittance of what remains by eliminating the open side from the matrix of the transformer, the same
elimination as in the [sparse solver](07-sparse-solver.md#factorization). The diagram shows a gap at the open side.

> **Limitation:** The breaker of a line is open or closed as a whole. The study file has a state for each pole, and the check before a study stops if
> the three differ. To study an open phase, see [Open conductors](09-short-circuit.md#open-conductors).

Before a study runs, Vail looks for data that can't be right. Examples are a line between buses with different base voltages, equipment
without an impedance, no swing bus, or a bus that isn't connected. In a script, call `check()` to get the same list:

```python
import vail

study = vail.sample("6-bus")
study.lines["LINE_4_5_230"].in_service = False
for problem in study.check("power flow"):
    print(problem.text)
```

With the line out of service, bus 5 is cut off, and the script prints the following line:

```output
Not connected to the swing bus: 5 NORTH_230.
```

## Where to find it in the code

The following table lists the files behind this chapter.

| File | What it holds |
| --- | --- |
| `include/vail/core/network.hpp` | Every kind of equipment with all its fields, and the `NetworkModel` class |
| `src/core/network.cpp` | Adding, removing, and renumbering, and the stamps of lines and transformers |
| `src/compute/sparse_solver.cpp` | `NetworkAdmittanceBuilder`, which puts the stamps together, with mutual coupling |
| `src/edit/study_edit.cpp` | `check()` and `check_fault_data()`, and changing the power base |
| `include/vail/core/benchmarks.hpp` | The sample networks |
| `tests/test_transformers.cpp` | Checks of neutrals, shifts, and grounding banks against formulas |

## Check the numbers yourself

The script for this chapter builds the three matrices of the sample network from the data alone, in about 60 lines of Python. It inverts
them, and compares the impedance at bus 3 with the one that Vail reports for a fault there. To run it, use the following command:

```powershell
python docs/guide/examples/ch06_admittance.py
```

The output is as follows:

<!-- output: ch06_admittance.py -->
```output
Row of bus 3 for power flow
  Y[3,1] = 0.0000+0.0000j
  Y[3,2] = -3.6675+24.4499j
  Y[3,3] = 8.2669-72.1579j
  Y[3,4] = -0.5995+19.9820j
  Y[3,5] = 0.0000+0.0000j
  Y[3,6] = -4.0000+28.0000j

Impedance that a fault at bus 3 sees, per unit
  Z1  by hand 0.005634+0.112369j   Vail 0.005634+0.112369j
  Z2  by hand 0.004704+0.112373j   Vail 0.004704+0.112373j
  Z0  by hand 0.005025+0.074871j   Vail 0.005025+0.074871j

Z0 on the low side of an autotransformer, per unit
  Xn = 0.00: by hand 0.09500   Vail 0.09500
  Xn = 0.02: by hand 0.12167   Vail 0.12167
```

The script and Vail share no code for this calculation. To understand the model in full, read the script next to this chapter. Each part
of it matches one section.

## What to remember

- A network is a matrix equation, $\mathbf{I} = \mathbf{Y}\mathbf{V}$. Each piece of equipment adds a stamp of a few numbers.
- Taps and phase shifts change the stamp of a transformer, and phase shifts make the matrix asymmetric.
- Winding connections and neutrals decide the zero-sequence network. Check them first when a ground fault current looks wrong.
- Coupled lines have to be stamped together.

Next, [sparse linear solver](07-sparse-solver.md) shows how Vail solves $\mathbf{I} = \mathbf{Y}\mathbf{V}$ when the network has
thousands of buses.
