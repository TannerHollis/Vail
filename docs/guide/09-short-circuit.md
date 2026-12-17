# Short circuit

A fault study answers one question: how much current flows, and where, when phases touch each other or the ground? Relay settings start from this answer. This chapter derives the method from circuit theory, shows the code that carries it out, and follows
several faults by hand, from the impedances in the study to the amperes on the screen.

You need two ideas from earlier chapters. [Symmetrical components](05-symmetrical-components.md) turns three unbalanced phases into
three balanced sequences: positive, negative, and zero. The [network model](06-network-model.md) turns equipment into one admittance
matrix (Y-bus) for each sequence.

> **In this chapter:** You learn how to do the following:
>
> - Reduce a network to one source and three impedances at the place of a fault.
> - Derive the current of each type of fault, with or without fault resistance.
> - Work out the currents in lines, transformers, generators, and neutrals.
> - Explain how Vail places a fault along a line, and how it treats inverters.
> - Judge where a result is exact, and where it isn't.

## What you can ask for

A fault has a place, a type, and an impedance. The following table lists the types. The abbreviations are the ones that Vail shows.

| Type | Name | Phases |
| --- | --- | --- |
| `3LG` | Three-phase fault | A, B, and C |
| `2LG` | Two-phase-to-ground fault | B-C, C-A, or A-B |
| `1LG` | Single-line-to-ground fault | A, B, or C |
| `LL` | Phase-to-phase fault | B-C, C-A, or A-B |
| `1OPEN`, `2OPEN` | One or two open conductors, see [Open conductors](#open-conductors) | The open ones |

The place is a bus, a point between the ends of a line, or the end of a line with the breaker there open. In the application, you pick
the fault tool, click the diagram, and set the rest in the **Fault** tab of the inspector, as the following figure shows.

![The Fault tab for a three-phase fault at 30 percent of line 1, with a result of 3,811 amperes and a table of phase and sequence currents and voltages.](images/09-fault-panel.png "The **Fault** tab. It shows the largest phase current, the three impedances at the fault, and the current and voltage in each phase and sequence."){small}

In a script, one call does the same:

```python
import vail

study = vail.sample("6-bus")
fault = study.fault(study.lines["LINE_2_3_CKT1"].point(30), "3LG")
print(fault.amps, fault.z1_pu, fault.x_over_r)       # 3811 A, the impedance, 18.9
```

## Two circuits instead of one {#superposition}

A fault changes a network that was already carrying load. You could solve the whole faulted network from the start, with every source
in it. *Superposition* offers a shorter way. The network is linear, so you can split the faulted circuit into two circuits and add
their voltages and currents.

![Three circuits. The faulted circuit equals the circuit before the fault plus a circuit where the source is zero and a source of minus the prefault voltage sits at the fault.](figures/09-superposition.svg "Superposition. A source of $-V_{pre}$ at the fault cancels the voltage that was there before.")

The first circuit is the network before the fault. Its voltages come from a power flow, or from an assumption. The second circuit
has all sources set to zero, and one source at the fault that cancels the voltage there. It contains everything that the fault
changes. It has only one source, so the rest of the network looks like a single impedance from there.

That impedance is the *Thevenin impedance* $Z_1$. With a voltage $V_\text{pre}$ before the fault and an impedance $Z_f$ in the fault, the
current of a three-phase fault is as follows:

$$I_f = \frac{V_\text{pre}}{Z_1 + Z_f} \tag{1}$$

The fault pulls $I_f$ out of one bus, and every other voltage drops in proportion:

$$V_i = V_{\text{pre},i} - Z_{1,if}\, I_f \tag{2}$$

Here, $Z_{1,if}$ is the *transfer impedance* between bus $i$ and the faulted bus $f$: the voltage at bus $i$ when one per unit of
current enters at bus $f$. Equations (9.1) and (9.2) are the whole fault solver in one sequence. The rest of the chapter extends them to
three sequences and to the equipment that doesn't behave like an impedance.

### Where the prefault voltage comes from {#prefault}

The Thevenin impedance doesn't depend on the prefault voltage, but the current does. Vail offers two choices, under **Starts from** in the
**Fault** tab:

- **1.0 pu everywhere** is a *flat* profile. Every bus has exactly 1.0 per unit (pu), and no current flows before the fault. The result
  depends only on impedances, so two people with the same data get the same number.
- **From power flow** takes the solved voltages. Branch currents then include the load current, which matters for the reach of distance
  relays. The [power flow](08-power-flow.md) must converge first. In a script, set `from_power_flow=True`.

The difference at the fault is small when voltages are near 1.0. The power flow of the sample network gives 0.99053 at bus 3. Without
inverters, a 1LG fault there draws 4,183.6 A from a flat profile, and $4183.6 \cdot 0.99053 = 4144.0$ A from the power flow. Vail gives
the same 4,144.0 A.

> **Note:** A flat profile ignores transformer taps and the charging of lines when it sets the voltage, although both are in the
> impedances. That is an assumption of the method, and not a rounding error.

Vail also turns the angle of the prefault voltages. The Y-bus of a fault contains the 30° shift of each delta-wye transformer, so a flat
profile must have it too. The function `pre_fault_voltages()` starts from the bus with the highest base voltage in each connected part of
the network, at 0°, and walks outward. Each transformer adds its shift. In the sample network, bus 1 is at -30° and all other buses are
at 0°. Without this step, the transformer would see a voltage difference, and so a current, where there is none.

## The three sequence networks {#sequence-networks}

A balanced network has no coupling between sequences. You can solve each sequence by itself, with its own impedances, and the only place
where the three meet is the fault. The following table lists what each piece of equipment puts into each network. *Open* means that the
equipment isn't there at all.

| Equipment | Positive | Negative | Zero |
| --- | --- | --- | --- |
| Generator | $R_a + jX''_d$ to ground | $R_2 + jX_2$ to ground | $R_0 + jX_0 + 3Z_n$ to ground, or open if ungrounded |
| Line | $Z_1$ and charging | $Z_2$ and charging | $Z_0$, charging, and mutual coupling |
| Transformer | Leakage impedance, with phase shift | The same, with the opposite shift | Depends on the winding connections |
| Grounding bank | Open | Open | $Z_0 + 3Z_n$ to ground |
| Capacitor or reactor | Its admittance | The same | The same if grounded, or else open |
| Load | Open by default | Open by default | Open by default |
| Inverter | A current, see [Inverters](#inverters) | A current | Open |

Three points in this table deserve attention:

- **The generator voltage is missing.** Equation (9.2) adds the prefault voltage later, so in all three networks a generator is only an
  impedance to ground. Vail uses the subtransient reactance $X''_d$. The transient and synchronous reactances in the study have no effect
  on faults.
- **Loads are left out** unless `include_in_short_circuit` is set. A load that is included becomes a constant impedance. With prefault
  voltages from a power flow, the load current is still in the first circuit of the superposition. The load then acts like a constant
  current that the fault doesn't change.
- **The zero-sequence network has another shape.** A delta winding or an ungrounded wye interrupts it, and a grounded wye with a delta is
  a path to ground. The [network model](06-network-model.md) chapter shows each case.

The function that builds these matrices is `build_shortcircuit_ybus()`. The following excerpt adds the generators:

```cpp src/compute/sparse_solver.cpp
for (const auto& gen : net.generators()) {
    if (!gen.in_service) continue;
    auto idx = net.bus_index(gen.bus_id);
    // ...
    Complex z_gen{};
    if (seq == 1) z_gen = gen.z1_fault_pu();
    else if (seq == 2) z_gen = gen.z2_fault_pu();
    else {
        if (!gen.grounded) continue;
        z_gen = gen.z0_fault_pu();
    }
    if (std::abs(z_gen) < 1e-12) z_gen = {0.0, 1e-6};
    builder.add(*idx, *idx, Complex{1.0, 0.0} / z_gen);
}
```

An admittance to ground adds to one diagonal entry. The last `if` replaces an impedance of zero by a tiny reactance, so that the division
works.

A part of the zero-sequence network can have no path to ground at all, for example behind a delta winding. Its matrix would then be
singular. Vail adds $-j10^{-11}$ to every diagonal entry, which is a reactance of $10^{11}$ per unit to ground. A ground fault in such a
system draws practically no current, and the **Fault** tab shows `open` for Z0.

## One column instead of an inverse {#z-column}

Equation (9.2) needs the transfer impedances to the faulted bus. They are one column of the matrix $\mathbf{Z} = \mathbf{Y}^{-1}$, which
is called Z-bus. Textbooks often invert the Y-bus to get it. That is a waste: the inverse of a sparse matrix is full. For 5,000 buses, it
has 25 million entries, and one fault needs 5,000 of them.

Vail solves for the one column that it needs. The following figure shows where this step belongs in `simulate_fault()`, the function that
solves one fault.

![A flow chart: copy the network, build and factorize three matrices, solve for a column, find the fault currents, find the voltages, and find the branch currents. A loop on the right handles inverters.](figures/09-solver-flow.svg "What `simulate_fault()` does. The loop on the right runs only if the study has inverters.")

To get one column, use its meaning. Column $f$ of $\mathbf{Z}$ holds the voltages when one per unit of current enters at bus $f$ and
nothing enters elsewhere. So put 1 in position $f$ of a vector of zeros, $\mathbf{e}_f$, and solve:

$$\mathbf{Y}\, \mathbf{z}_f = \mathbf{e}_f \tag{3}$$

The solver factorizes each matrix once and then does one forward and one backward pass. [Sparse solver](07-sparse-solver.md) explains both.

In `simulate_fault()`, this is the whole step:

```cpp src/shortcircuit/short_circuit_solver.cpp
compute::SparseLUSolver<Complex> lu1, lu2, lu0;
if (!lu1.factorize(y1) || !lu2.factorize(y2) || !lu0.factorize(y0)) {
    return res;
}

// Extract column f_idx of Z1, Z2, Z0
std::vector<Complex> e_f(n, Complex{0.0, 0.0});
e_f[f_idx] = {1.0, 0.0};
const std::vector<Complex> z1_col_f = lu1.solve(e_f);
const std::vector<Complex> z2_col_f = lu2.solve(e_f);
const std::vector<Complex> z0_col_f = lu0.solve(e_f);

const Complex z1_th = z1_col_f[f_idx];
const Complex z2_th = z2_col_f[f_idx];
const Complex z0_th = z0_col_f[f_idx];
```

Entry $f$ of each column is the Thevenin impedance of that sequence. These three numbers are Z1, Z2, and Z0 in the **Fault** tab. The other
entries wait until the fault current is known.

## Fault types {#fault-types}

At the fault, the network is three separate Thevenin circuits. Their voltages at the fault are as follows, where $E$ is the prefault
voltage and all currents flow out of the network into the fault:

$$V_1 = E - Z_1 I_1, \qquad V_2 = -Z_2 I_2, \qquad V_0 = -Z_0 I_0 \tag{4}$$

That makes three equations with six unknowns. The fault itself supplies the other three, because it fixes some phase voltages and
currents. To find the current for any type of fault, write what the fault forces on the phases, translate it into sequences, and solve it
together with equation (9.4).

The translation uses the operator $a = 1\angle 120°$. As a reminder, phase A is $I_a = I_0 + I_1 + I_2$, phase B is
$I_b = I_0 + a^2 I_1 + a I_2$, and phase C is $I_c = I_0 + a I_1 + a^2 I_2$.

### Three-phase fault

Each phase has the same impedance $Z_f$ to a common point, so everything stays balanced. Only the positive sequence carries current:

$$I_1 = \frac{E}{Z_1 + Z_f}, \qquad I_2 = I_0 = 0 \tag{5}$$

The sum of the three currents is zero, so it makes no difference whether the common point touches the ground. The code has separate types
for the two cases, `LLLG` and `LLL`, and gives both the same result.

### Single-line-to-ground fault

Phase A touches the ground through $Z_f$. The other phases carry no fault current:

$$I_b = I_c = 0, \qquad V_a = Z_f I_a$$

With $I_b = I_c = 0$, each sequence current is one third of $I_a$, so $I_0 = I_1 = I_2$. The voltage condition becomes
$V_0 + V_1 + V_2 = 3 Z_f I_0$. Insert equation (9.4):

$$I_0 = I_1 = I_2 = \frac{E}{Z_0 + Z_1 + Z_2 + 3 Z_f}, \qquad I_a = 3 I_0 \tag{6}$$

Equal currents and voltages that add up describe a series circuit. The three sequence networks are in series, with $3 Z_f$ in the same
loop.

### Phase-to-phase fault

Phases B and C touch through $Z_f$. No current goes to ground:

$$I_a = 0, \qquad I_c = -I_b, \qquad V_b - V_c = Z_f I_b$$

The currents add up to zero, so $I_0 = 0$, and then $I_a = 0$ gives $I_2 = -I_1$. Both $V_b - V_c$ and $I_b$ contain the factor
$a^2 - a$, which cancels. What remains is $V_1 - V_2 = Z_f I_1$, and therefore:

$$I_1 = -I_2 = \frac{E}{Z_1 + Z_2 + Z_f}, \qquad I_b = (a^2 - a) I_1 = -j\sqrt{3}\, I_1 \tag{7}$$

If $Z_1 = Z_2$ and the fault has no impedance, the current is $\sqrt{3}/2 = 0.866$ times that of a three-phase fault.

### Two-phase-to-ground fault

Phases B and C touch each other, and the point where they meet has an impedance $Z_f$ to ground:

$$I_a = 0, \qquad V_b = V_c = Z_f (I_b + I_c)$$

Because $I_a = 0$, the three sequence currents add up to zero, and $I_b + I_c = 3 I_0$. Because $V_b = V_c$, the voltages $V_1$ and $V_2$
are equal, and $V_0 = V_1 + 3 Z_f I_0$. Three branches with a common voltage and currents that add up to zero are in parallel. With
$Z_g = Z_0 + 3 Z_f$:

$$I_1 = \frac{E}{Z_1 + \dfrac{Z_2 Z_g}{Z_2 + Z_g}}, \qquad I_2 = -I_1 \frac{Z_g}{Z_2 + Z_g}, \qquad I_0 = -I_1 \frac{Z_2}{Z_2 + Z_g} \tag{8}$$

The last two formulas are current dividers.

### The four circuits side by side

The following figure shows the same results as connections of the three networks. In each box, the upper terminal is the fault, and the
lower one is the reference of that sequence.

![Four circuits. 3LG uses the positive network alone, LL joins positive and negative, 1LG puts all three in series, and 2LG puts all three in parallel.](figures/09-connections.svg "How the sequence networks connect for each type of fault")

The meaning of the fault impedance depends on the type. In the application, you enter R and X under **Impedance** in ohms, and Vail divides
them by the base impedance at the fault. The following table shows where that impedance sits.

| Type | Where the impedance is | In the sequence circuit |
| --- | --- | --- |
| 3LG | In each phase | $Z_f$ |
| LL | Between the two phases | $Z_f$ |
| 1LG | From the phase to ground | $3 Z_f$ |
| 2LG | From the joined phases to ground. The phases themselves touch directly. | $3 Z_f$, in the zero-sequence branch |

> **Key idea:** A 1LG fault draws more current than a three-phase fault when $Z_0$ is smaller than $Z_1$. Near a grounded wye-delta
> transformer, that is common. In the sample network, the 1LG fault is the largest one at bus 3.

### Other phases {#rotation}

Equations (9.6) to (9.8) treat phase A as the odd one out: the only faulted phase, or the only healthy one. For other phases, Vail computes as if the odd phase were phase A, and then turns the result back.

Seen from phase B, the positive sequence is $a^2$ times its value in phase A, the negative sequence is $a$ times, and the zero sequence is
the same. From phase C, the factors change places. The following table lists all cases.

| Odd phase | Faults | `rot1`, for positive | `rot2`, for negative |
| --- | --- | --- | --- |
| A | 1LG-A, LL-BC, 2LG-BC | 1 | 1 |
| B | 1LG-B, LL-CA, 2LG-CA | $a^2$ | $a$ |
| C | 1LG-C, LL-AB, 2LG-AB | $a$ | $a^2$ |

To go back, multiply by the other factor, because $1/a^2 = a$. The solver does it like this:

```cpp src/shortcircuit/short_circuit_solver.cpp
e1 *= rot1;
e2 *= rot2;
Seq012 i{};
switch (type) {
    case FaultType::LG_A: case FaultType::LG_B: case FaultType::LG_C:
        i.v0 = i.v1 = i.v2 = ratio(e1 + e2, z0 + z1 + z2 + 3.0 * zf);
        break;
    case FaultType::LL_BC: case FaultType::LL_CA: case FaultType::LL_AB:
        i.v1 = ratio(e1 - e2, z1 + z2 + zf);
        i.v2 = -i.v1;
        break;
    case FaultType::LLG_BC: case FaultType::LLG_CA: case FaultType::LLG_AB: {
        const Complex zg = z0 + 3.0 * zf;
        const Complex v = ratio(e1 * z2 * zg + e2 * z1 * zg, z2 * zg + z1 * zg + z1 * z2);
        i.v1 = ratio(e1 - v, z1);
        i.v2 = ratio(e2 - v, z2);
        i.v0 = -i.v1 - i.v2;
        break;
    }
    default:
        i.v1 = ratio(e1, z1 + zf);
        i.v2 = ratio(e2, z2 + zf);
        break;
}
i.v1 *= rot2;
i.v2 *= rot1;
```

Compare it with the equations. The second voltage, `e2`, is zero unless inverters inject negative sequence. With `e2` at zero, each case
is the formula from this section. The 2LG case finds `v`, the common voltage of the three branches, first, which gives the same currents as
equation (9.8). The function `ratio()` is a division that returns zero instead of infinity when the denominator is zero.

## A network that you can solve by hand {#small-network}

Before the sample network, try a smaller one. A 230 kV source feeds a transformer to 69 kV, and then a line to a bus called END. All
resistances are zero, so every impedance is a plain number times $j$. The following table lists the data, on 100 MVA.

| Equipment | $X_1 = X_2$ | $X_0$ |
| --- | --- | --- |
| Source at 230 kV, grounded | 0.05 | 0.04 |
| Transformer T1, 230/69 kV | 0.10 | 0.10 |
| Line L1, 69 kV | 0.10 | 0.30 |

The following function builds it. The only thing that changes between the two examples is the connection of the primary winding.

```python docs/guide/examples/ch09_small_network.py
def build(primary: str) -> vail.Study:
    """230 kV source, transformer to 69 kV, and a 69 kV line to a bus called END."""
    study = vail.new()
    hv = study.buses.add(230, name="HV")
    lv = study.buses.add(69, name="LV")
    end = study.buses.add(69, name="END")
    study.generators.add(hv, name="SOURCE", xd_sub_pu=0.05, x2_pu=0.05, x0_pu=0.04)
    study.transformers.add(hv, lv, name="T1", r1_pu=0, x1_pu=0.10, r0_pu=0, x0_pu=0.10,
                           conn_primary=primary, conn_secondary="wye-grounded")
    study.lines.add(lv, end, name="L1", r1_pu=0, x1_pu=0.10, r2_pu=0, x2_pu=0.10, r0_pu=0, x0_pu=0.30)
    return study
```

The network is radial, so each Thevenin impedance is a sum. The following figure shows the sequence networks.

![Three rows of impedances. The positive-sequence network adds up to j0.25. The zero-sequence network adds up to j0.44 through a wye-wye transformer, and to j0.40 with a delta primary, where the source is cut off.](figures/09-small-network.svg "The sequence networks of the small network, seen from END")

### Worked example: both windings grounded {#example-wye}

With a grounded wye on both sides, zero sequence passes through the transformer. The impedances at END are as follows:

$$Z_1 = Z_2 = j(0.05 + 0.10 + 0.10) = j0.25, \qquad Z_0 = j(0.04 + 0.10 + 0.30) = j0.44$$

The base current at 69 kV is $100{,}000 / (\sqrt{3} \cdot 69) = 836.74$ A. Use the equations of the previous section, with $E = 1$:

1. 3LG, equation (9.5): $1 / 0.25 = 4.0000$ per unit, or 3,347.0 A.
2. LL, equation (9.7): $\sqrt{3} / (0.25 + 0.25) = 3.4641$ per unit, or 2,898.6 A.
3. 1LG, equation (9.6): $3 / (0.44 + 0.25 + 0.25) = 3.1915$ per unit, or 2,670.4 A.
4. 2LG, equation (9.8): The parallel part is $0.25 \cdot 0.44 / 0.69 = 0.15942$, so $I_1 = 1 / 0.40942 = 2.44248$. The dividers give
   $I_2 = -2.44248 \cdot 0.44 / 0.69 = -1.55752$ and $I_0 = -2.44248 \cdot 0.25 / 0.69 = -0.88496$, all times $-j$.

To get phase B of the 2LG fault, add the three sequences with their angles. The parts along the two axes are
$-0.88496 - 0.5 \cdot (2.44248 - 1.55752) = -1.32744$ and $0.86603 \cdot (2.44248 + 1.55752) = 3.46410$. The size is
$\sqrt{1.32744^2 + 3.46410^2} = 3.7097$ per unit, or 3,104.1 A.

### Worked example: a delta on the source side {#example-delta-wye}

Change the primary winding to a delta. The positive and negative sequences don't notice, except for an angle. In zero sequence, the delta
cuts the source off, and the transformer itself becomes the ground source:

$$Z_0 = j(0.10 + 0.30) = j0.40$$

The 3LG and LL currents stay the same. The 1LG current *rises*, to $3 / 0.90 = 3.3333$ per unit, or 2,789.1 A, although the source can't
contribute any ground current. The path to ground through the transformer is shorter than the path through the source.

With 5 Ω in the fault, $Z_f = 5 / 47.61 = 0.10502$ per unit. It enters three times, at a right angle to the reactances:

$$I_a = \frac{3}{|0.31506 + j0.90|} = \frac{3}{0.95355} = 3.1461\ \text{per unit} = 2632.5\ \text{A}$$

Five ohms cost only 6% of the current. Resistance and reactance add like the sides of a right triangle, so a small resistance hardly
counts.

## From sequences back to phases {#phase-results}

After the fault currents, every other result takes two steps: voltages at all buses, and then currents in all equipment.

### Voltages

Equation (9.2) applies in each sequence, with the column that the solver kept:

$$V_{1,i} = V_{\text{pre},i} - Z_{1,if} I_1, \qquad V_{2,i} = -Z_{2,if} I_2, \qquad V_{0,i} = -Z_{0,if} I_0 \tag{9}$$

The sums of these three give the phase voltages at every bus. Vail measures voltages to ground, in per unit of $V_\text{base} / \sqrt{3}$.
During a 1LG fault in a system without a ground source, a healthy phase reaches 1.73 per unit. That is a real effect and not an error: the
whole system shifts until the faulted phase sits at ground potential.

### Currents at both ends of a branch {#branch-currents}

A line has two ends, and the currents at the two ends differ: charging takes a little, and a fault on the line takes a lot. For each end,
Vail uses the same pi circuit as the Y-bus. With a series admittance $y$ and a charging admittance $y_c$ at each end, the current from bus
$i$ into a line to bus $j$ is as follows:

$$I_{ij} = (V_i - V_j)\, y + V_i\, y_c \tag{10}$$

Positive current always flows out of the bus and into the equipment. For current that passes through a line, the values at the two
ends are therefore nearly opposite. The zero-sequence currents of coupled lines need one more step, because the voltage across one line
depends on the current in the other. Vail solves one set of equations for all lines together, with the mutual impedances off the diagonal.

Transformers use the four entries of their Y-bus stamp instead:

```cpp src/shortcircuit/short_circuit_solver.cpp
br.i_from_012_pu.v1 = y1_pp * bp.v_012_pu.v1 + y1_ps * bs.v_012_pu.v1;
br.i_from_012_pu.v2 = y2_pp * bp.v_012_pu.v2 + y2_ps * bs.v_012_pu.v2;
br.i_from_012_pu.v0 = y0_pp * bp.v_012_pu.v0 + y0_ps * bs.v_012_pu.v0;

br.i_to_012_pu.v1 = y1_sp * bp.v_012_pu.v1 + y1_ss * bs.v_012_pu.v1;
br.i_to_012_pu.v2 = y2_sp * bp.v_012_pu.v2 + y2_ss * bs.v_012_pu.v2;
br.i_to_012_pu.v0 = y0_sp * bp.v_012_pu.v0 + y0_ss * bs.v_012_pu.v0;
```

With a flat profile, Vail subtracts the prefault voltage before it computes currents. No current flows before the fault, so only the
*change* in voltage drives any. With voltages from a power flow, it keeps the whole voltage, and the results include the load current.

### Ground current

The sum of the three phase currents is $3 I_0$, because the other two sequences cancel. This sum is the *residual* or *ground current*: what
a ground relay measures. A script reads it as `residual` at the end of a branch, and as `ground_amps` at the fault.

### Through a delta-wye transformer {#delta-wye}

A delta-wye transformer changes the pattern of a fault, not only its size. The positive sequence turns 30° one way, the negative sequence
turns 30° the other way, and zero sequence doesn't get through at all. So you can't scale the phase currents of one side to get those of
the other. You have to go through the sequences.

Take the 1LG fault on phase A at END, with the delta primary. The stamps in the matrices carry the shift, so Vail needs no special case
here. By hand, take these steps:

1. The prefault voltage on the 69 kV side is at -30°, because the high side leads. With a reactance of 0.90, each sequence current in the
   line is $1\angle{-30°} / j0.90 = 1.1111\angle{-120°}$ per unit.
2. On the 230 kV side, the positive sequence leads by 30°: $I_1 = 1.1111\angle{-90°}$.
3. The negative sequence lags by 30°: $I_2 = 1.1111\angle{-150°}$. There is no $I_0$.
4. Phase A is the sum: $1.1111\,(1\angle{-90°} + 1\angle{-150°}) = 1.9245\angle{-120°}$.
5. Phase B is $a^2 I_1 + a I_2 = 1.1111\,(1\angle 150° + 1\angle{-30°}) = 0$.
6. Phase C is $a I_1 + a^2 I_2 = 1.1111\,(1\angle 30° + 1\angle 90°) = 1.9245\angle 60°$.

At 230 kV, the base current is 251.02 A, so phases A and C carry $1.9245 \cdot 251.02 = 483.1$ A in opposite directions. A ground fault on
the wye side looks like a phase-to-phase fault on the delta side. The following figure shows why: the faulted phase belongs to the delta
winding between phases A and C.

![The windings of the transformer. The fault current of 2,789.1 amperes in phase a of the wye side is balanced by 483.1 amperes in the delta winding between phases A and C.](figures/09-delta-currents.svg "Currents in T1 during the 1LG fault at END. Each phase of the wye shares a core leg with one winding of the delta.")

> **Important:** Relays on the delta side measure no ground current for this fault. Their phase elements have to see it, and they get only
> 58% of the per-unit current at the fault. [Relays and overcurrent](10-relays-and-overcurrent.md) covers these elements.

### Generators and neutrals {#neutrals}

With a flat profile, the current that a generator supplies follows from the change in voltage at its bus: $-\Delta V / Z$ in each
sequence. Vail reports it as the current out of the source.

> **Limitation:** If the fault starts from a power flow, the list of sources in the result is empty, because Vail doesn't separate the load
> current from the fault current of a generator. Use the branch currents next to the generator instead.

The current in a neutral follows from Kirchhoff's current law. What enters a wye winding through the phases must leave through the neutral.
Vail reports the current *up* from ground, which is the sum of the three phase currents with the opposite sign.

An autotransformer has one
neutral for two windings, so the currents of both sides add, in amperes:

```cpp src/protection/coordination.cpp
Complex up{};
for (const std::size_t i : windings_on(net, branch, end)) {
    // What goes in by the phases goes down to ground
    if (into[i]) up -= into[i]->a + into[i]->b + into[i]->c;
}
return PhaseABC{up / 3.0, up / 3.0, up / 3.0};
```

The function returns three equal thirds, so that a relay in a neutral can sum three phases like any other relay. In T1, the neutral
carries all 2,789.1 A of the ground fault.

To check these numbers yourself, set up Python as described in [About this guide](01-about-this-guide.md). The following command runs all
the calculations for the small network:

```powershell
python docs/guide/examples/ch09_small_network.py
```

The output is as follows:

<!-- output: ch09_small_network.py -->
```output
wye-grounded to wye-grounded: Z1 = Z2 = j0.25, Z0 = 0.00+0.44j
  3LG: 4.0000 pu = 3347.0 A by hand, 3347.0 A from Vail
  LL: 3.4641 pu = 2898.6 A by hand, 2898.6 A from Vail
  1LG: 3.1915 pu = 2670.4 A by hand, 2670.4 A from Vail
  2LG: 3.7097 pu = 3104.1 A by hand, 3104.1 A from Vail
delta-leading to wye-grounded: Z1 = Z2 = j0.25, Z0 = 0.00+0.40j
  3LG: 4.0000 pu = 3347.0 A by hand, 3347.0 A from Vail
  LL: 3.4641 pu = 2898.6 A by hand, 2898.6 A from Vail
  1LG: 3.3333 pu = 2789.1 A by hand, 2789.1 A from Vail
  2LG: 3.7471 pu = 3135.4 A by hand, 3135.4 A from Vail

1LG at END, current into the delta
  A:  483.1 A at -120.0 by hand,  483.1 A at -120.0 from Vail
  B:    0.0 A            by hand,    0.0 A            from Vail
  C:  483.1 A at   60.0 by hand,  483.1 A at   60.0 from Vail
Neutral of T1: 2789.1 A, ground current of the fault: 2789.1 A

With 5 ohm: Rf = 0.10502 pu, 2632.5 A by hand, 2632.5 A from Vail
```

## The sample network, by hand {#sample-network}

Bus 3 of the 6-bus sample has generators on two sides, two coupled lines, an autotransformer with a buried delta, a capacitor, and an
inverter. It's still small enough to reduce with a calculator. This section ignores the inverter. The next one adds it.

![The positive-sequence and zero-sequence networks of the sample, with the impedance of each piece and the result at bus 3.](figures/09-reduction.svg "The sample network as seen from bus 3, without the charging of the lines. The line to bus 6 ends at the inverter and carries no current here.")

### Worked example: reduce the three networks {#example-reduction}

For the positive sequence, bus 3 has three paths to ground. Add up each path:

- To the left: $(0.002 + j0.12) + (0.002 + j0.065) + (0.006 + j0.04) = 0.010 + j0.225$. The last part is two equal lines in parallel.
- To the right: $(0.0015 + j0.05) + (0.008 + j0.06) + (0.0015 + j0.10) = 0.011 + j0.210$.
- The capacitor: 25 Mvar on 100 MVA is an admittance of $j0.25$, or an impedance of $-j4$.

Three impedances in parallel give the result:

$$Z_1 = \frac{1}{\dfrac{1}{0.010 + j0.225} + \dfrac{1}{0.011 + j0.210} + j0.25} = 0.00557 + j0.11165$$

Without the capacitor, the reactances alone would give $0.225 \cdot 0.210 / 0.435 = 0.1086$. The capacitor raises the impedance, because
its current cancels part of the current in the reactances. The negative sequence has the same reactances. The sample has no
negative-sequence resistance for the generators, so $Z_2 = 0.00466 + j0.11165$.

The zero sequence takes more care. Follow the current from bus 3 to ground on each side:

- To the left, two coupled lines lead to bus 2. Both carry the same current, so each sees its own impedance plus the mutual one:
  $\frac{1}{2}\left[(0.036 + j0.24) + (0.018 + j0.14)\right] = 0.027 + j0.19$. The delta of `GSU_T1` cuts off the generator, and the
  transformer is a path to ground: $0.002 + j0.065$. The sum is $0.029 + j0.255$.
- To the right, `AUTO_T2` is a star. Each arm has half of its $Z_0$, or $0.00075 + j0.0225$. From the center of the star, the buried delta
  leads to ground through $0.003 + j0.12$. The other arm leads to the 230 kV line and the neutral of `NORTH_GEN`, which makes
  $0.02475 + j0.2425$. These two in parallel, plus the first arm, give $0.00480 + j0.10288$.
- The capacitor is grounded, so it's here too: $-j4$.

The three in parallel give $Z_0 = 0.00501 + j0.07474$, which is smaller than $Z_1$.

### Worked example: 3LG and 1LG at bus 3 {#example-bus3}

With these impedances, the two faults take one line each. The base current at 138 kV is 418.37 A.

$$I_\text{3LG} = \frac{1}{|0.00557 + j0.11165|} = 8.9457\ \text{per unit} = 3742.6\ \text{A}$$

$$I_\text{1LG} = \frac{3}{|0.01524 + j0.29804|} = 10.0528\ \text{per unit} = 4205.8\ \text{A}$$

Vail gives 3,718.5 A and 4,183.6 A without the inverter. The hand values are about 0.6% higher, and the cause is known: the hand
calculation leaves out the charging of the lines. Charging is a small capacitor at each bus. Like the capacitor bank, it raises the
impedance a little. The script at the end of the next section prints the impedances side by side.

## Inverters {#inverters}

A solar plant, a wind turbine, or a battery connects to the grid through power electronics. During a fault, it doesn't behave like a voltage
behind an impedance. Its controls decide what current flows, and they keep it close to the rated current to protect the transistors. So an
inverter contributes little current, at an angle that the controls choose.

### The model

Vail follows the idea of IEEE 2800, a standard for how inverter plants support the grid. The inverter measures the positive-sequence and
the negative-sequence voltage at its bus and answers with reactive current in each. In per unit of its own rating, the currents are as
follows:

$$I_{q1} = K_1 (0.9 - |V_1|), \quad \text{between 0 and } I_\text{max} \tag{11}$$

$$I_{q2} = K_2 |V_2|, \quad \text{at most half of } I_\text{max} \tag{12}$$

The positive-sequence current lags the voltage $V_1$ by 90°, which pushes the voltage up. The negative-sequence current leads $V_2$ by 90°,
which pushes the unbalance down. When $V_1$ is above 0.9 per unit, the inverter adds no positive-sequence current. In the **Inverter**
dialog, the fields **Current limit**, **Positive-sequence gain**, and **Negative-sequence gain** on the **Fault Response** tab set
$I_\text{max}$, $K_1$, and $K_2$. In the sample, they are 1.2, 2, and 2.

The prefault choice matters here too. With a flat profile, nothing flows before the fault, so the inverter supplies only the reactive
currents. With voltages from a power flow, it also wants to keep its real power going. The solved
voltages already contain its normal output, so Vail injects only the change. An inverter in a part of the network that has lost every
generator has no voltage to follow, and Vail leaves it out.

### The limit applies to each phase {#phase-limit}

Transistors carry the current of a phase, not of a sequence. So Vail adds up what the controls want, calculates the three phase currents, and
compares the largest with $I_\text{max}$. If it's too high, the controls give something up. The setting **Gives reactive current priority**
decides what:

- **On.** The reactive currents of both sequences come first, and the real current gets the room that's left. This is the starting value.
- **Off.** The real current comes first. Both reactive currents then shrink by the same factor.

For a 2LG fault at bus 3 of the sample, equations (9.11) and (9.12) alone ask for 1.52 times the rating in one phase. The limit brings it
down to 1.20.

### Currents that depend on voltages {#ibr-loop}

Here is a circle. The current of the inverter depends on the voltage, and the voltage depends on the current. Vail solves it by
repetition:

1. Solve the fault without the inverter.
2. From the voltages, find the current of each inverter with equations (9.11) and (9.12).
3. Solve the networks for the voltage that these currents add at every bus: $\Delta V_1$ and $\Delta V_2$.
4. Solve the fault again, with $E_1 = V_\text{pre} + \Delta V_1$ and $E_2 = \Delta V_2$ at the fault.
5. Repeat from step 2 until the added voltages change by less than $10^{-9}$ at every bus, or until 200 passes are done.

The matrices don't change, so each pass costs only two more solves.

This is also why `solve_fault_currents()` accepts a negative-sequence
voltage `e2`. The following excerpt holds steps 2 and 3:

```cpp src/shortcircuit/short_circuit_solver.cpp
// Incremental reactive current boost during voltage sag (< 0.90 pu)
const Real iq1_wanted =
    std::clamp(ibr.k_v1 * std::max(0.0, 0.90 - v1_mag), 0.0, ibr.i_max_pu) * mva_scale;
const Real iq2_wanted = ibr.inject_negative_sequence
    ? (std::clamp(ibr.k_v2 * v2_mag, 0.0, 0.5 * ibr.i_max_pu) * mva_scale)
    : 0.0;
// ...
// I1 = (Ip1 - j*Iq1) aligned with terminal positive-sequence voltage phasor
const auto c12 = limited({ip1_wanted, iq1_wanted, iq2_wanted}, v1_unit, v2_unit, i_max_sys,
                         ibr.reactive_priority);
const Complex i1 = Complex{c12.active, -c12.reactive} * v1_unit;
// Negative sequence reactive current opposes V2
const Complex i2 = Complex{0.0, c12.negative} * v2_unit;
// ...
const auto next_dv1 = lu1.solve(i1_ibr_inj);
const auto next_dv2 = lu2.solve(i2_ibr_inj);
```

The factor `mva_scale` converts from the rating of the inverter to the base of the study. The variables `v1_unit` and `v2_unit` are the
voltages with their size taken out, so they carry only the angle.

### Worked example: 1LG at bus 3 with the inverter {#example-inverter}

The inverter sits at bus 6, behind a line of $Z_t = 0.005 + j0.035$ per unit. Its rating is 75 MVA, so 1 per unit of its current is 0.75 on the
base of the study. No other source is at bus 6, so the impedance between the fault and bus 6 equals the impedance at the fault. For currents
$J_1$ and $J_2$ from the inverter, the voltages and the fault current are as follows:

$$E_1 = 1 + Z_1 J_1, \qquad E_2 = Z_2 J_2, \qquad I_1 = \frac{E_1 + E_2}{Z_0 + Z_1 + Z_2}$$

$$V_{1,6} = 1 + (Z_1 + Z_t) J_1 - Z_1 I_1, \qquad V_{2,6} = (Z_2 + Z_t) J_2 - Z_2 I_1$$

The first two passes go like this:

1. Without any inverter current, $|I_1| = 10.0528 / 3 = 3.3509$. The voltages at bus 6 are $|V_1| = 0.6254$ and $|V_2| = 0.3745$, and the
   fault current is 4,205.8 A.
2. Equation (9.11) gives $2 \cdot (0.9 - 0.6254) = 0.5492$ of the rating, or $|J_1| = 0.4119$. Equation (9.12) gives
   $2 \cdot 0.3745 = 0.749$, which is above the cap of 0.6, so $|J_2| = 0.6 \cdot 0.75 = 0.45$.
3. Solving again with these currents gives 4,610.6 A. The inverter raised the voltage, so the next pass asks for less from it.

After a few passes, nothing changes. The hand calculation settles near 4,596 A, and Vail settles at 4,574.4 A. The gap of 0.5% is the line
charging again. The inverter adds 391 A to the fault, or 9%, although its rated current is only 314 A. Its current is close in phase with
the rest, and it also raises the voltage that drives the other sources.

The following command prints these numbers, and a balance of the currents that the next heading explains:

```powershell
python docs/guide/examples/ch09_bus_fault.py
```

The output is as follows:

<!-- output: ch09_bus_fault.py -->
```output
At bus 3            by hand              Vail
  Z1     0.00557+j0.11165   0.00563+j0.11237
  Z2     0.00466+j0.11165   0.00470+j0.11237
  Z0     0.00501+j0.07474   0.00503+j0.07487

Without the inverter
  3LG: 8.9457 pu = 3742.6 A by hand, 3718.5 A from Vail
  1LG: 10.0528 pu = 4205.8 A by hand, 4183.6 A from Vail

1LG with the inverter
  pass   V1 at bus 6  V2 at bus 6    I1      I2     fault
   1       0.6254       0.3745    0.0000  0.0000  4205.8 A
   2       0.6498       0.3445    0.4119  0.4500  4610.6 A
   3       0.6459       0.3430    0.3754  0.4500  4593.5 A
   4       0.6465       0.3432    0.3811  0.4500  4596.2 A
   5       0.6464       0.3432    0.3802  0.4500  4595.7 A
  Vail    0.6460       0.3436    0.3810  0.4500  4574.4 A

Ground current of the fault: 4574.4 A
  GSU_T1, primary neutral: 1338.3 A
  AUTO_T2, neutral: 2673.1 A
  NORTH_GEN: 660.8 A, capacitor: 85.8 A, line charging: 8.9 A
  All together, as phasors: 4574.4 A
Sum of the currents out of bus 3, phase A: 0.0000 A
```

### Check the result with Kirchhoff {#kcl}

A good habit is to check a fault with Kirchhoff's current law, because it doesn't depend on the method. All currents out of bus 3 must
add up to zero: the fault, two lines, the line to bus 6, the autotransformer, and the capacitor. In the script, the sum is 0.0000 A.

The same law holds for the ground. The fault pushes 4,574.4 A into it, and that current must come back up somewhere. Most returns through the
neutrals of `GSU_T1` and `AUTO_T2`, and some through the neutral of `NORTH_GEN`. The current of the grounded capacitor and of the line
charging has the opposite sign and takes a little away. The following figure shows the same fault on the one-line diagram.

![The sample network with the phase A and ground currents of a fault at bus 3 at each line end and transformer side.](figures/09-currents.svg "The 1LG fault at bus 3, with the inverter. Amperes on the two sides of a transformer belong to different voltages.")

Look at the 13.8 kV side of `GSU_T1`. Phase A carries 11,707 A there, and the ground current is zero, because the winding is a delta. The
inverter supplies 348 A in phase A, and no ground current either.

### When the fault leaves no voltage to follow {#not-settled}

One kind of fault has nothing to settle on. If a three-phase fault without resistance cuts the inverter off from every generator, then the
voltage at the inverter comes only from its own current.

At bus 3, the voltage at bus 6 is then $Z_t$ times the inverter current. The impedance has an angle of 81.9°, and the model wants a lag of
90°. An inverter that followed this voltage would turn its current by another −8.1° in each pass, and never stop.

A real inverter finds the angle of the grid with a control loop, the *phase-locked loop* (PLL). When the voltage collapses, many controls hold
the last angle. Vail does the same:

- It takes the voltage that the generators alone would leave at the inverter, as a share of the voltage before the fault.
- From 10% on, the inverter follows the voltage as described earlier.
- At 0%, it holds the angle of the voltage before the fault. In between, Vail blends the two, so that the result doesn't jump.

This is the setting **Keeps the angle of before the fault**. Controls of other makers do something else, so each inverter has a choice on the
**Fault Response** tab. The following table shows what it does to the 3LG fault at bus 3.

| The inverter | `low_voltage_mode` | Below a low voltage | 3LG at bus 3 |
| --- | --- | --- | --- |
| **Keeps the angle of before the fault** | `"hold angle"` | Holds the angle, as in the list | 4,094.6 A |
| **Follows the voltage that is left** | `"follow voltage"` | Follows its own voltage in any case | 3,822.9 A, and it doesn't settle |
| **Stops its current** | `"cease"` | Supplies nothing below the voltage in **Stops below** | 3,718.5 A |

The last one is called *momentary cessation*. To decide, Vail takes the voltage that the generators alone would leave. Otherwise, two
inverters could start and stop each other forever. The 1LG fault at bus 3 leaves enough voltage, so it gives 4,574.4 A with every choice.

The following figure shows the fault current after each pass, with and without this rule.

![Two plots. The left one shows the inverter currents against voltage, with their limits. The right one shows that a 1LG fault settles within a few passes, and a 3LG fault with a held angle at once. Without the held angle, the 3LG fault goes up and down with every pass.](figures/09-inverter.svg "Left: equations (9.11) and (9.12) with the data of the sample. Right: both faults at bus 3, calculated as in the worked example. The dashed curve shows what would happen without a held angle.")

With the held angle, the 3LG fault at bus 3 gives 4,094.6 A. The inverter adds its full 376.5 A at 90° behind the voltage from before the fault,
which is almost in phase with the rest. Without the inverter, the result is 3,718.5 A.

In a weak network, a pass can also overshoot. Vail then takes smaller steps. If the loop still hasn't settled after 200 passes, the **Fault**
tab says that the currents are only approximate. In a script, `fault.inverters_settled` is false.

> **Important:** Ask the manufacturer what the controls do during a close fault. Until you know, compare the choices. The held angle, which is
> the one at first, gives a high result, and **Stops its current** gives a low one.

## Faults along a line {#line-faults}

The solver has no separate method for faults between the two ends of a line. It adds a bus there, and then everything in this chapter applies.

### The virtual bus {#virtual-bus}

For a fault at a fraction $\alpha$ of the line, the function `apply_sliding_or_line_end_topology()` changes a copy of the network. It adds a
*virtual bus*, shortens the line to the first part, and adds a second line for the rest.

![Line 1 with a fault in the middle, and the same line split into two parts at a virtual bus. The mutual impedance to line 2 is split too.](figures/09-line-split.svg "A line with a fault at a fraction α of its length, before and after the split")

Each part gets its share of the impedance and the charging, in all three sequences. A mutual coupling is divided by how much of the
[coupled section](06-network-model.md#coupled-sections) lies on each side of the fault. If the lines are coupled along their whole length,
then that is the same ratio. If the section ends before the fault, all of it goes to the first part. The following excerpt shows both
steps:

```cpp src/shortcircuit/short_circuit_solver.cpp
// Segment 1: bus_from -> virtual_bus_id (fraction alpha)
TransmissionLine seg1 = orig_line;
seg1.bus_to = virtual_bus_id;
// ...
seg1.r1_pu = orig_line.r1_pu * alpha;
seg1.x1_pu = orig_line.x1_pu * alpha;
seg1.b1_pu = orig_line.b1_pu * alpha;
// ...
if (mut2.line1_id == orig_line.id) mut2.line1_id = seg2_id;
if (mut2.line2_id == orig_line.id) mut2.line2_id = seg2_id;

mut.rm0_pu *= before;
mut.xm0_pu *= before;
mut2.rm0_pu *= 1.0 - before;
mut2.xm0_pu *= 1.0 - before;
```

The fraction stays between 0.1% and 99.9%, because a part without length would have no impedance. For a fault at the very end, place it on
the bus. The prefault voltage of the virtual bus is a straight mix of the voltages at the two ends.

After the solution, the solver joins the two parts again. The result for the line has the current at its first end from the first part, and
at its second end from the second part. A relay at either end then measures the current of its own terminal.

### A formula for any point {#sliding-formula}

Without the charging, you can write the Thevenin impedance at a point directly. Let $\beta = 1 - \alpha$, and let one per unit of current
enter the line at that point. Split it into two steps. First, a share $\beta$ goes along the line to the first end and a share $\alpha$ to
the second end. Second, these two shares enter the rest of the network at the two buses, where the impedances $Z_{ii}$, $Z_{ij}$, and
$Z_{jj}$ of the whole network apply. The voltage along the line in the first step adds the last term:

$$Z(\alpha) = \beta^2 Z_{ii} + 2\alpha\beta Z_{ij} + \alpha^2 Z_{jj} + \alpha\beta Z_L \tag{13}$$

At $\alpha = 0$, the formula gives $Z_{ii}$, and at $\alpha = 1$ it gives $Z_{jj}$. In between, the last term makes the impedance bulge, so
the fault current sags toward the middle of the line.

The formula also holds for a line that is coupled along its whole length, as long as the coupling is in the bus impedances. Over the two
parts of the faulted line, the shares $\beta$ and $\alpha$ point in opposite directions, and their effects on the parallel line cancel. They
don't cancel if only a section is coupled. For a fault on a coupled line, Vail therefore always adds the virtual bus.

### Worked example: 1LG in the middle of line 1 {#example-line-fault}

Line 1 and line 2 join buses 2 and 3. Call the impedance to ground behind bus 2 $Z_A$, behind bus 3 $Z_B$, and that of the two lines
in parallel $Z_P$. These values come from the [reduction at bus 3](#example-reduction). The capacitor belongs to $Z_B$.

| Impedance | Positive sequence | Zero sequence |
| --- | --- | --- |
| $Z_A$ | $0.004 + j0.185$ | $0.002 + j0.065$ |
| $Z_B$ | $0.01225 + j0.22160$ | $0.00505 + j0.10559$ |
| $Z_P$ | $0.006 + j0.04$ | $0.027 + j0.19$ |
| $Z_L$, line 1 alone | $0.012 + j0.08$ | $0.036 + j0.24$ |

To find the current, take these steps:

1. Find the bus impedances. With $\Sigma = Z_A + Z_B + Z_P$, they are $Z_{22} = Z_A (Z_B + Z_P)/\Sigma$, $Z_{33} = Z_B (Z_A + Z_P)/\Sigma$,
   and $Z_{23} = Z_A Z_B / \Sigma$.
2. Use equation (9.13) with $\alpha = \beta = 0.5$. The results are $Z_1 = 0.00676 + j0.12092$, $Z_2 = 0.00582 + j0.12093$, and
   $Z_0 = 0.01070 + j0.10151$.
3. Use equation (9.6): $I_0 = I_1 = I_2 = 1 / |0.02328 + j0.34336| = 2.9057$ per unit. Three times this is 8.7171 per unit, or 3,647.0 A.

Vail gives 3,630.8 A. The 0.4% between them is the charging.

### Worked example: the current at one end of that line {#example-line-end}

A relay at bus 2 sees only part of the fault current. How much?

Half of it comes from each end, by the share $\beta = 0.5$. In addition, a current $x$ circulates from bus 2 to bus 3 through both lines, because
the two sides aren't equally strong. Line 1 takes half of $x$, because the two lines are equal. Kirchhoff's voltage law around the loop
gives the following share of the fault current:

$$x = \frac{\alpha Z_B - \beta Z_A}{Z_A + Z_B + Z_P}, \qquad \frac{I_\text{bus 2}}{I_f} = \beta + \frac{x}{2} \tag{14}$$

In numbers:

1. Positive sequence: $x = 0.5 \cdot (Z_B - Z_A) / (Z_A + Z_B + Z_P) = 0.0413 - j0.0072$, so bus 2 supplies about 0.5207 of $I_1$.
2. Zero sequence: the same formula gives $x = 0.0562 + j0.0011$, so bus 2 supplies about 0.5281 of $I_0$.
3. Each sequence current in the fault is $3647.0 / 3 = 1215.7$ A. At bus 2, that leaves $I_1 = I_2 = 633.0$ A and $I_0 = 642.0$ A.
4. In phase A, the three add up to 1,907.9 A. In phases B and C, $I_1$ and $I_2$ together give -633 A, and $I_0$ adds 642 A. About 10 A
   remain.
5. The ground current is $3 I_0 = 1926.0$ A, a little more than phase A.

The healthy phases carry current although nothing is wrong with them, because the sequences split differently. Where the split differs
more, that current is larger.

The following command prints the hand values next to those of Vail:

```powershell
python docs/guide/examples/ch09_line_fault.py
```

The output is as follows:

<!-- output: ch09_line_fault.py -->
```output
At 50% of line 1      by hand              Vail         share of bus 2
  Z1     0.00676+j0.12092   0.00682+j0.12163   0.5207-0.0036j
  Z2     0.00582+j0.12093   0.00587+j0.12164   0.5207-0.0039j
  Z0     0.01070+j0.10151   0.01072+j0.10162   0.5281+0.0005j

Fault current: 3647.0 A by hand, 3630.8 A from Vail

Into line 1 at bus 2       by hand                  Vail
  I0             642.0 A at  -86.1      639.8 A at  -86.1
  I1             633.0 A at  -86.5      632.4 A at  -86.5
  I2             633.0 A at  -86.6      632.4 A at  -86.6
  A             1907.9 A at  -86.4     1904.5 A at  -86.4
  B               10.8 A at  -57.1        9.4 A at  -52.1
  C               10.1 A at  -54.9        8.8 A at  -49.5
  3I0           1926.0 A at  -86.1     1919.4 A at  -86.1
Phase A from both ends: 3637.3 A

1LG on line 1                    amps   Z1 (pu)            Z0 (pu)
  50%                           3630.8   0.0068+0.1216j   0.0107+0.1016j
  99.9%                         4180.7   0.0056+0.1124j   0.0051+0.0750j
  100%, breaker open            2100.6   0.0171+0.1956j   0.0288+0.2030j
  0%, breaker open              2070.3   0.0191+0.2018j   0.0290+0.1990j
```

The two ends together supply 3,637.3 A, while the fault draws 3,630.8 A. The small difference is the charging of the line. The last table in
the output belongs to the next section.

### With a breaker open {#open-end}

Suppose that the breaker at one end of the line trips first. The fault then sits at the end of a dead-end line, and only the other end feeds it.
Relays see this state when one end clears before the other, so it's a useful case in coordination.

Vail models it without splitting the line. It adds a virtual bus and moves the open end of the line there. The fault is on that bus, so all
current flows through the whole line. The result marks the open end as having no current. The parallel line is still coupled to the faulted
one in zero sequence.

The table at the end of the output shows the effect for line 1. With a fault at 99.9%, next to bus 3, the 1LG current is 4,180.7 A. With
the breaker at bus 3 open, it drops to 2,100.6 A. In a script, `line.open_end("to")` is this place, and `line.open_end("from")` is the other
end. In the **Fault** tab, choose it under **Place**.

### Along the whole line

The following figure shows faults at many points of line 1, without the inverter. The sag between the two ends is equation (9.13). The
currents into the two ends cross where the two sides are equally strong.

![Two plots along line 1. The total current of four fault types is lowest near the middle. The current from bus 2 falls and the current from bus 3 rises as the fault moves toward bus 3.](figures/09-sweep.svg "Fault current by position on line 1, from Vail")

### Outages {#outages}

Equipment that is out of service doesn't get into the Y-bus. A fault case can also take equipment out for its own solution, without changing
the study. In a script, pass `outages=[...]`. With line 2 out, the 1LG fault at bus 3 drops from 4,574.4 A to 4,296.6 A.

A line breaker is open or closed as a whole. If it's open at either end, the whole line is out, with its charging. To study a fault on a line
with one end open, use the fault place described in [With a breaker open](#open-end).

A transformer has a breaker at each side. With one side open, the transformer stays energized from the other side, with its magnetizing branch and
its path to ground. For a fault at such a transformer, see [Network model](06-network-model.md#switching).

## Open conductors {#open-conductors}

A broken jumper, or a breaker with one pole that doesn't close, leaves a line with one or two conductors open. Nothing is shorted. The load keeps
flowing in the other phases, and the unbalance drives negative-sequence and ground current through the network. Ground relays can trip on it.

In the **Fault** tab, choose **One conductor open** or **Two conductors open** under **Type**, for a place on a line. The panel then shows the
current that still flows through the line. In a script, the types are `"1OPEN-A"` and `"2OPEN-BC"`:

```python
fault = study.fault(line.point(50), "1OPEN-A")
print(fault.amps, fault.current.residual)            # 228.6 A in phase B, and 3I0
```

### One impedance across the opening

A short circuit connects a bus to ground. An opening sits *in* the line, between two virtual buses. So the Thevenin impedance is the one between
these two buses, through the rest of the network, and not the one to ground.

The other difference is the source. With a flat profile, nothing flows before, and an opening changes nothing. The calculation therefore always
starts from the power flow. It keeps the loads as impedances, because they share the changed current. If $I_L$ is the current that the line
carried before, then opening all three conductors would put $E = Z_1 I_L$ across the opening.

With one conductor open, phase A has no current, and phases B and C have no voltage across the opening. The voltage across it is then the same in
each sequence, as the voltage of a 2LG fault is. With two conductors open, the current is the same in each sequence, as in a 1LG fault:

$$\text{One open:} \quad I_0 = -\frac{Z_1 Z_2}{Z_0 Z_1 + Z_1 Z_2 + Z_2 Z_0}\, I_L \tag{15}$$

$$\text{Two open:} \quad I_0 = I_1 = I_2 = \frac{Z_1}{Z_0 + Z_1 + Z_2}\, I_L \tag{16}$$

### Worked example: conductors open in line 1 {#example-open}

How much ground current flows when a conductor of line 1 opens in the middle? Take these steps:

1. The power flow gives 233.7 A in each phase of line 1.
2. Vail gives the impedances across the opening. They are close to $Z_1 = Z_2 = j0.145$ and $Z_0 = j0.175$.
3. With one conductor open, equation (9.15) gives $0.145 / (0.145 + 2 \cdot 0.175) = 0.293$ of the load in $I_0$. Three times this is 205 A.
4. With two open, equation (9.16) gives $0.145 / 0.465 = 0.312$ of the load in each sequence. Three times this is 219 A, which is also the current
   in the one closed phase.

The following command does the same with the exact impedances:

```powershell
python docs/guide/examples/ch09_open_conductor.py
```

The output is as follows:

<!-- output: ch09_open_conductor.py -->
```output
Before: 233.7 A in each phase

Open        by hand     Vail   3I0 by hand     Vail
1OPEN-A      228.1 A  228.1 A       204.9 A  204.9 A
2OPEN-BC     218.3 A  218.3 A       218.3 A  218.3 A

With the inverter, and what line 2 takes over
1OPEN-A     228.6 A   line 2: A 417.0  B 239.7  C 243.4  3I0 152.7
2OPEN-BC    218.6 A   line 2: A 250.4  B 420.0  C 418.9  3I0 163.4
```

The ground current is nearly as large as the load. The relay 67N at SUBA picks up at 240 A, so it stays just below its pickup here. More
load would change that. Line 2 takes over part of phase A, and it carries ground current too.

> **Note:** Openings along a line differ little, because only the charging depends on the place. An opening is at one place. For a conductor that
> breaks and falls to the ground, solve the opening and the ground fault one at a time.

## Many faults {#many-faults}

Studies rarely need one fault. Vail has three ways to calculate many:

- **All buses.** To list the 3LG, 2LG, 1LG, and LL current, the X/R ratio, and the fault level at every bus, press **F6**, or
  choose **Study > Fault Levels at All Buses**. The list always uses a flat profile and includes the inverters. To see one of the
  faults on the diagram, double-click a number.
- **A sweep in a script.** The method `study.sweep()` combines places, types, and single outages, and uses all processor cores.
- **Batches in the core.** The C++ function `run_fault_sweep()` solves simple faults in one batch, on a graphics processor (GPU) if
  there is one.

The following script finds the largest and the smallest fault on line 1, with everything in service and with each line out:

```python
import vail

study = vail.sample("6-bus")
line = study.lines["LINE_2_3_CKT1"]
sweep = study.sweep(line.points(range(5, 100, 5)), ["3LG", "1LG"], outages=[None, *study.lines])
print(sweep.highest, sweep.lowest)
sweep.table().to_csv("line1.csv")
```

Each fault in a Python sweep goes through the same `simulate_fault()` as a single one, so the numbers are identical. The threads share the
network and never write to it, which is why they need no locking. To save memory, a sweep keeps what happens at the fault and leaves out
all other buses and branches.

The batch function works differently. It solves for all columns of the three Z-bus matrices once. After that, each bus fault is only equations
(9.5) to (9.8), with numbers from a table. A point on an uncoupled line uses equation (9.13), with an approximate term for the charging. The
[sparse solver](07-sparse-solver.md) chapter describes the GPU part. Line ends with an open breaker, outages, and coupled lines go
through `simulate_fault()`.

The batch formulas can't contain inverters, because the current of an inverter depends on its voltage during the fault. If an inverter is
in service and `include_ibr_contributions` is on, every fault goes through `simulate_fault()`, on all processor cores. The result is the
same as for a single fault, and the GPU has nothing to do.

## Faults at the same time, and one after another {#several-faults}

The C++ function `simulate_simultaneous_faults()` handles several faults at once, for example phase A to ground on one line and phase B
to ground on another. The connections of the sequence networks don't work here, because two faults can have different odd phases. Vail
solves them in phases instead:

1. It finds the columns of the Z-bus for all faulted places in each sequence.
2. For each pair of places, it turns the three transfer impedances into a 3 × 3 matrix in phases A, B, and C.
3. It adds the impedance of each fault between the phases that it joins, and $10^8$ per unit where there's no connection.
4. It solves for the three phase currents at every place together, and converts them back to sequences for the voltages.

> **Limitation:** Only code that calls the C++ core can use this function, and it leaves out inverters.

A *stepped event* is different. Relays trip, breakers open, and the fault current changes after each step. For the fault solver, each step is
an ordinary fault on a changed network: breakers open, and `simulate_fault()` runs again. Each of these solutions
is a steady state, without any transient between them. [Distance and pilot protection](11-distance-and-pilot.md) describes how Vail chooses
the steps.

## Strength, X/R, and breaker duty {#breaker-duty}

### Fault level and X/R {#xr}

The *fault level* in MVA is the fault current on the voltage base, $\sqrt{3}\, V_\text{base} I_f$. It tells you how strong a bus is. With a
base of 100 MVA, it's 100 times the per-unit current. [Per unit](04-per-unit.md#example-fault-level) works through an example.

The *X/R ratio* is $X_1 / R_1$ of the positive-sequence Thevenin impedance. At bus 3, it's $0.11237 / 0.005634 = 19.94$. Vail shows
this ratio for every type of fault, also for ground faults, where the zero-sequence impedance would change it. If the resistance is zero, the
solver reports 999, and the **Fault** tab shows `no resistance`.

### Why X/R matters {#offset}

So far, all currents were steady sine waves. Right after a fault starts, there's more. The current in an inductance can't jump, so
a direct current appears that bridges the gap between the old current and the new one. It decays with the following time constant:

$$\tau = \frac{L}{R} = \frac{X/R}{2\pi f} \tag{17}$$

In the worst case, the direct current starts at the peak of the sine wave. The effective value of both together, divided by that of the
sine wave alone, is the *asymmetry factor*:

$$S(t) = \sqrt{1 + 2 e^{-2t/\tau}} \tag{18}$$

The 2 in front of the exponential comes from the peak, which is $\sqrt{2}$ times the effective value, squared. The following figure shows the
current and the factor.

![Left: a fault current with a decaying direct current, so that the first peak is almost twice the normal one. Right: the asymmetry factor against time for three X/R ratios.](figures/09-offset.svg "A high X/R ratio means a slow decay, so more of the offset is left when the breaker opens.")

### What Vail calculates

A breaker must survive two moments. At the first peak, it has to stay closed or close against the magnetic forces. Later, when its contacts
part, it has to interrupt what flows then. The function `evaluate_breaker_duty()` follows the method of IEEE C37.010, the application guide for
high-voltage breakers, in a simple form:

1. Solve a 3LG and a 1LG fault at the bus, and take the larger current $I_\text{sym}$.
2. Take X/R from the 3LG fault, but at least 1.
3. Find the *momentary* duty with equation (9.18) at half a cycle.
4. Find the factor when the contacts part, and divide it by the factor for X/R = 17. The code treats this ratio as the one that breaker
   ratings cover, so a network with a lower one needs no correction. The result is the *interrupting* duty.
5. Compare the interrupting duty with the rating.

The following excerpt is step 4:

```cpp src/shortcircuit/breaker_duty.cpp
const Real t_part_sec = std::max(1.0, brk.contact_parting_cycles) / freq;
const Real tau_std_sec = 17.0 / omega;
const Real s_act = std::sqrt(1.0 + 2.0 * std::exp(-2.0 * t_part_sec / tau_sec));
const Real s_std = std::sqrt(1.0 + 2.0 * std::exp(-2.0 * t_part_sec / tau_std_sec));
r.interrupting_asym_factor = std::max(1.0, s_act / s_std);
```

> **Limitation:** Breaker duty isn't in the application or the Python module. It's a function of the C++ core, and the demonstration program
> `vail_cli` prints it for three breakers of the sample network. It treats the whole fault current of the bus as the duty of one breaker, and
> it doesn't model the decay of the current of nearby generators.

### Worked example: a 40 kA breaker at bus 3 {#example-duty}

The breaker parts its contacts after 2 cycles. The program starts from the power flow, where the 1LG fault is the larger one, with 4.537 kA.

1. The time constant is $19.94 / (2\pi \cdot 60) = 52.9$ ms.
2. Half a cycle is 8.33 ms. The factor is $\sqrt{1 + 2 e^{-0.315}} = 1.568$, so the momentary duty is $4.537 \cdot 1.568 = 7.12$ kA.
3. Two cycles are 33.3 ms. The factor is $\sqrt{1 + 2 e^{-1.260}} = 1.2519$.
4. For X/R = 17, the time constant is 45.1 ms, and the factor is $\sqrt{1 + 2 e^{-1.478}} = 1.2067$.
5. The ratio is $1.2519 / 1.2067 = 1.0375$. The interrupting duty is $4.537 \cdot 1.0375 = 4.71$ kA, or 11.8% of the rating.

The following script does the same from the results of two faults:

```powershell
python docs/guide/examples/ch09_breaker_duty.py
```

The output is as follows:

<!-- output: ch09_breaker_duty.py -->
```output
3LG 4.061 kA, 1LG 4.537 kA, X/R 19.94, time constant 52.9 ms
After half a cycle: factor 1.568, 7.12 kA
At 2 cycles: 1.2519 / 1.2067 = 1.0375, 4.71 kA, 11.8% of 40 kA
```

The program `vail_cli` prints the same values for `CB_SUBB_138`: 4.54 kA symmetrical, 7.12 kA momentary, and 4.71 kA interrupting, which is
11.8% of 40 kA.

## How the tests check the solver {#tests}

A fault solver can be wrong in ways that look plausible. Many of its tests check results against laws and formulas that don't depend on the
code. The following table lists the main checks.

| Check | What it shows | Tolerance |
| --- | --- | --- |
| Kirchhoff's current law at every bus, in every sequence, for ten fault types at every bus of four networks | Currents and voltages belong together | $10^{-6}$ pu |
| The sample network without inverter and capacitor, against a separate calculation | Phase shifts and the far side of a delta-wye transformer | 0.1 A, $10^{-4}$ pu |
| Two coupled lines, where $Z_0 = (Z_\text{self} + Z_m)/2$ | Mutual coupling | $10^{-6}$ pu |
| The sample network with a real bus at each end of a coupled section, for 180 faults | Lines that are coupled for a part of the way | $10^{-6}$ pu |
| Three types of fault by two methods, with a second fault through $10^7$ per unit | Sequence method against phase method | $10^{-5}$ pu |
| One and two open conductors in a loop with two sources, against formulas, and Kirchhoff's law in a network | Openings in series with a line | $10^{-6}$ pu, and $5 \cdot 10^{-4}$ pu for the charging |
| Neutral impedances and grounding banks against formulas | Zero-sequence paths | $10^{-8}$ to $10^{-9}$ pu |
| 1,000 faults on the processor and on the GPU, where there is one | Both programs agree | $10^{-11}$ pu |

The first check runs with a fault resistance of 0.01 per unit. Kirchhoff's law holds after every pass, so this check can't notice a loop that
hasn't settled. Another test solves four types of bolted fault at every bus of the sample, with both priorities, and checks that the inverter
settles and stays below its limit in every phase.

## Where to find it in the code

The following table lists the files behind this chapter.

| File | What it holds |
| --- | --- |
| `include/vail/shortcircuit/short_circuit_solver.hpp` | Types of fault, places, options, and the structure of a result |
| `src/shortcircuit/short_circuit_solver.cpp` | The solver: places, prefault voltages, fault types, inverters, branch currents, sweeps |
| `src/compute/sparse_solver.cpp` | `build_shortcircuit_ybus()` and the factorization |
| `src/core/network.cpp` | Stamps of lines and transformers in each sequence |
| `src/compute/gpu_backend.cpp` | The batch formulas, for the processor and the GPU |
| `src/shortcircuit/breaker_duty.cpp` | Breaker duty |
| `src/protection/coordination.cpp` | `current_at()`: the current at any place where a relay can be, with neutrals |
| `src/study/run.cpp` | Checks before a fault, and faults in saved cases |
| `tests/test_shortcircuit.cpp`, `tests/test_transformers.cpp`, `tests/test_open_conductors.cpp` | Checks against laws and formulas |

## What to remember

- A fault is a change to the network. Find one impedance per sequence at the fault, connect them as the type of fault demands, and spread the
  result with one column of each Z-bus.
- 1LG puts the sequence networks in series, 2LG in parallel, and LL joins the positive and negative ones. Only ground faults use the zero
  sequence.
- A delta-wye transformer blocks zero sequence and changes which phases carry current. Grounded wye windings with a delta are ground sources.
- A point on a line is a bus that Vail adds. Coupling, charging, and the currents at both ends follow without special formulas.
- An open conductor is a change in series with the line. Its current comes from the load, so it needs the power flow.
- Inverters add a limited current that depends on the voltage. Be careful with three-phase faults without resistance next to them.

Next, [relays and overcurrent](10-relays-and-overcurrent.md) uses these currents to decide when a breaker trips.
