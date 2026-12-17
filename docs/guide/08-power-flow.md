# Power flow

A power flow answers the question that comes before every other one: with these loads and these generators, what are the voltages, and
what does each line carry? This chapter derives the equations and solves a two-bus network by hand. It then follows the code through
limits, tap changers, and results, and checks the answer for the sample network with a calculator.

> **In this chapter:** You learn how to do the following:
>
> - Say what is known and what is unknown at each kind of bus.
> - Derive the Jacobian, and do two Newton iterations by hand.
> - Choose among the three methods that Vail offers.
> - Predict what Mvar limits, taps, and phase shifts do to a result.
> - Check a solved network, and find out why another one has no solution.

## The question {#question}

If you knew the current that each load draws, the network equation $\mathbf{I} = \mathbf{Y}\mathbf{V}$ would give you the voltages in one
step. But a load is known by its power, and the current depends on the voltage that you look for. That dependence makes the problem
nonlinear, and you need a method that comes closer step by step.

Each bus has four quantities: the voltage magnitude $V$, the voltage angle $\theta$, the real power $P$, and the reactive power $Q$. $P$
and $Q$ are the powers that enter the network at the bus, so generation counts as positive and load as negative. Two of the four are
given, and two are unknown. Which two depends on the type of the bus, as the following figure shows.

![Three columns. A swing bus has V and angle given, a regulated bus P and V, and a load bus P and Q. The other two quantities are results.](figures/08-buses.svg "The three types of buses, with the buses of the sample network")

The following table explains why each type exists. The names are the ones in the bus dialog.

| Type | What it stands for | In the sample |
| --- | --- | --- |
| **Swing (slack)** | A source that covers whatever is left over. Losses are unknown before the solution, so one source can't have a fixed output. Its angle is the reference for all others. | Bus 1 |
| **Regulated (PV)** | A bus whose source holds the voltage by adjusting its Mvar. | Buses 5, 6 |
| **Load (PQ)** | A bus without voltage control, with or without a load. | Buses 2, 3, 4 |

A network needs exactly one swing bus. Vail checks that before it solves.

The generators and inverters at a bus add up: their MW, their Mvar, and their Mvar limits. A power flow treats both in the same way. The
current limit of an inverter matters only in a [short circuit](09-short-circuit.md). At a load bus, a source delivers the Mvar that you
entered, and its voltage set point has no effect.

If several sources at one bus have different set points, Vail uses only one of them: that of the last inverter, or that of the last generator
if there is no inverter. A warning names the sources and the voltage that counts. Give all sources at a bus the same set point.

A bus of type **Regulated (PV)** needs a source in service. Without one, nothing can hold its voltage, so Vail solves it as a load bus. The
check before the study tells you: "Bus 6 regulates voltage but has no source in service." With `PV_BESS_1` out, bus 6 of the sample drops
from 1.0 to 0.97344 per unit. In a script, `power_flow()` doesn't show the message.

## The mismatch equations {#mismatch}

The power that enters the network at bus $i$ is the voltage times the conjugate of the current:

$$S_i = P_i + jQ_i = V_i \angle\theta_i \cdot \left(\sum_j Y_{ij}\, V_j \angle\theta_j\right)^* \tag{1}$$

Split $Y_{ij} = G_{ij} + jB_{ij}$ into its real and imaginary part, and write $\theta_{ij} = \theta_i - \theta_j$. The two parts of the
power are then as follows:

$$\begin{aligned} P_i &= V_i \sum_j V_j \left(G_{ij}\cos\theta_{ij} + B_{ij}\sin\theta_{ij}\right) \\ Q_i &= V_i \sum_j V_j \left(G_{ij}\sin\theta_{ij} - B_{ij}\cos\theta_{ij}\right) \end{aligned} \tag{2}$$

Vail computes equation (8.1) directly with complex numbers. It passes only over the entries of $\mathbf{Y}$ that aren't zero:

```cpp src/powerflow/power_flow_solver.cpp
for (std::size_t i = 0; i < n; ++i) {
    Complex i_inj{0.0, 0.0};
    for (int k = ybus.row_ptr[i]; k < ybus.row_ptr[i + 1]; ++k) {
        const auto j = static_cast<std::size_t>(ybus.col_idx[static_cast<std::size_t>(k)]);
        i_inj += ybus.values[static_cast<std::size_t>(k)] * v_phasor[j];
    }
    const Complex s_inj = v_phasor[i] * std::conj(i_inj);
    p_calc[i] = s_inj.real();
    q_calc[i] = s_inj.imag();
}
```

For a guess of the voltages, this gives the power that the network would need. The *mismatch* is what you want minus what the guess gives:

$$\Delta P_i = P_{gen,i} - P_{load,i} - P_i, \qquad \Delta Q_i = Q_{gen,i} - Q_{load,i} - Q_i \tag{3}$$

The voltages are right when all mismatches are zero. Each unknown has one equation. A regulated bus has an unknown angle and gives the
equation $\Delta P = 0$. A load bus has an unknown angle and an unknown magnitude, and gives both equations. The swing bus has no unknown
voltage and gives none. So the sample network has five angles and three magnitudes as unknowns, and eight equations.

> **Key idea:** A power flow is a search for the voltages at which the mismatch at every bus is zero. The mismatch also tells you how good
> a result is, whatever method found it.

## Newton's method {#newton}

Start with one unknown. A lossless line with a reactance of 0.10 per unit and 1.0 per unit at both ends carries $10\sin\theta$. You want
the angle at which it carries 8 per unit. Guess an angle, draw the tangent of the curve there, and go along the tangent to the wanted
power. The angle that you reach is the next guess, as the following figure shows.

![The curve 10 sin theta and a horizontal line at 8. A tangent from the origin reaches the line at 0.8, and a second tangent from there ends almost on the crossing.](figures/08-newton.svg "Two steps of Newton's method. The second step ends close to the solution.")

The first step ends at 0.800 radians, and the second at 0.918. The exact answer is 0.927. A tangent is a good copy of the curve close to
the point where it touches. So each step starts closer, and is also more precise than the step before. Near the solution, the number of
correct digits roughly doubles each time.

### The Jacobian {#jacobian}

With many unknowns, the slope becomes a matrix of slopes: how much each power changes with each angle and each magnitude. This matrix is
the *Jacobian*. One iteration solves the following equations for the corrections:

$$\begin{bmatrix} \mathbf{H} & \mathbf{N} \\ \mathbf{M} & \mathbf{L} \end{bmatrix} \begin{bmatrix} \Delta\theta \\ \Delta V / V \end{bmatrix} = \begin{bmatrix} \Delta P \\ \Delta Q \end{bmatrix} \tag{4}$$

The second unknown is the *relative* change $\Delta V/V$. For that reason, the slopes for the voltage are multiplied by $V$, and the four
blocks become similar to each other. Differentiate equation (8.2) with respect to the angle and the magnitude of another bus $j$. Only one
term of the sum contains them:

$$\begin{aligned} H_{ij} &= \frac{\partial P_i}{\partial \theta_j} = V_i V_j \left(G_{ij}\sin\theta_{ij} - B_{ij}\cos\theta_{ij}\right) = L_{ij} \\ N_{ij} &= V_j\frac{\partial P_i}{\partial V_j} = V_i V_j \left(G_{ij}\cos\theta_{ij} + B_{ij}\sin\theta_{ij}\right) = -M_{ij} \end{aligned} \tag{5}$$

For the bus itself, every term of the sum contains $\theta_i$ and $V_i$. The sums that appear are those of equation (8.2) again, except
for the term $j = i$. So you can write the result with $P_i$ and $Q_i$:

$$\begin{aligned} H_{ii} &= -Q_i - V_i^2 B_{ii}, \qquad N_{ii} = P_i + V_i^2 G_{ii} \\ M_{ii} &= P_i - V_i^2 G_{ii}, \qquad L_{ii} = Q_i - V_i^2 B_{ii} \end{aligned} \tag{6}$$

The code has both equations almost word for word. The following excerpt computes the slopes between two buses first, and then those of the
bus itself:

```cpp src/powerflow/power_flow_solver.cpp
const Real hij = vi * vj * (gij * s_dt - bij * c_dt);
const Real nij = vi * vj * (gij * c_dt + bij * s_dt);
// ...
const Real hii = -q_calc[i] - vi * vi * bii;
const Real nii_net = p_calc[i] + vi * vi * gii;
const Real mii = p_calc[i] - vi * vi * gii;
const Real lii_net = q_calc[i] - vi * vi * bii;
```

An entry exists only where $\mathbf{Y}$ has one, so the Jacobian is as sparse as the network. The real version of the
[sparse solver](07-sparse-solver.md) factors it in each iteration, because the slopes change with the voltages.

### Worked example: two buses by hand {#example-two-buses}

A line with an impedance of 0.01 + j0.10 per unit feeds a load of 100 MW and 50 Mvar, on a base of 100 MVA. The following figure shows
the network.

![A source with 1.00 per unit at 0 degrees, a line of 0.01 plus j0.10, and a load of 100 MW and 50 Mvar at a bus with unknown voltage.](figures/08-two-buses.svg "One unknown angle and one unknown magnitude")

1. The admittance of the line is $1/(0.01 + j0.10) = 0.9901 - j9.9010$. So $G_{22} = 0.9901$ and $B_{22} = -9.9010$.
2. Start with $V_2 = 1 \angle 0°$. Both ends have the same voltage, so no power flows, and $P_2 = Q_2 = 0$. The mismatches are the load:
   $\Delta P = -1.0$ and $\Delta Q = -0.5$.
3. Equation (8.6) gives $H = L = 9.9010$, $N = 0.9901$, and $M = -0.9901$.
4. Solve the two equations. The determinant is $HL - NM = 99.0099$. The corrections are
   $\Delta\theta = (\Delta P\,L - N\,\Delta Q)/99.0099 = -0.0950$ radians and $\Delta V/V = (H\,\Delta Q - M\,\Delta P)/99.0099 = -0.0600$.
5. The next guess is $V_2 = 0.9400$ at $-0.0950$ radians, or $-5.443°$.
6. Put the guess into equation (8.2). It gives $P_2 = -0.93447$ and $Q_2 = -0.42817$. The mismatches have dropped to $-0.06553$ and
   $-0.07183$.
7. Equation (8.6) gives $H = 9.1767$, $N = -0.0596$, $M = -1.8093$, and $L = 8.3203$. The corrections are $-0.00721$ radians and
   $-0.01020$.
8. The second guess is $V_2 = 0.9400 \cdot (1 - 0.0102) = 0.9304$ at $-5.856°$. The third one is 0.9303 at $-5.861°$. With it, the
   mismatch is below the tolerance.

Vail gives the same voltage after each iteration. The [script at the end of this chapter](#check) prints both.

## The loop in Vail {#loop}

The following figure shows the whole calculation for the two methods that iterate. The inner loop searches for the voltages. The outer
loop moves taps.

![A flow chart. Start voltages lead to the tap loop, which builds Y. Inside, iterations compute powers, test the mismatch, and solve. When the mismatch is small enough, the Mvar limits are checked, and then the controlled voltages.](figures/08-loops.svg "Two loops: iterations inside, tap changes outside")

The following excerpt tests the mismatch. The iteration that finds it small enough still counts. So a result with four iterations has
solved equation (8.4) three times.

```cpp src/powerflow/power_flow_solver.cpp
result.max_p_mismatch_mw = max_dp * s_base;
result.max_q_mismatch_mvar = max_dq * s_base;

if (std::max(max_dp, max_dq) <= options.tolerance_pu) {
    const Limits limits = options.enforce_q_limits ? check_limits(q_calc) : Limits::Settled;
    if (limits == Limits::Changed) {
        iter = 0; // another network to solve. It ends, because the number of returns is limited
        continue;
    }
    result.converged = limits == Limits::Settled;
    break;
}
```

The section [Mvar limits of sources](#limits) explains the check in the middle.

Far from the solution, a tangent can point to a useless place. So Vail limits each correction:

```cpp src/powerflow/power_flow_solver.cpp
for (std::size_t r = 0; r < np; ++r) {
    v_ang_rad[p_buses[r]] += std::clamp(dx[r], -0.35, 0.35);
}
for (std::size_t r = 0; r < nq; ++r) {
    const std::size_t i = q_buses[r];
    const Real dv_over_v = std::clamp(dx[np + r], -0.20, 0.20);
    v_mag[i] = std::clamp(v_mag[i] * (1.0 + dv_over_v), 0.4, 1.5);
}
```

One step can change an angle by at most 0.35 radians, which is 20°, and a magnitude by at most 20%. The magnitudes also stay between 0.4
and 1.5 per unit.

### Where the search starts {#start}

Vail starts at the voltages that are stored with the buses. You find them in the bus dialog on the **Voltage** tab, under **Where the
power flow starts**. The swing bus and regulated buses start at the set point of their source.

For a *flat start*, select **Start from 1.0 pu everywhere**. Load buses then start at 1.0 per unit, buses with voltage control start at
their set points, and all angles except that of the swing bus start at 0. A start close to the solution saves an iteration or two.

### The settings {#settings}

The following picture shows the settings in the dialog of a power flow case.

![The top of the case dialog: name, load 115%, generation 100%, method, most iterations, tolerance, and three check boxes.](images/08-case-dialog.png "Settings of a power flow case")

The following table explains them, with the matching argument of `study.power_flow()`.

| Setting | Argument in scripts | What it does |
| --- | --- | --- |
| **Load** | `load_scale` | Multiplies the MW and Mvar of all loads. Default: `1` |
| **Generation** | `generation_scale` | Multiplies the MW of all sources. Default: `1` |
| **Method** | `method` | See [Three methods](#methods). Default: `"newton"` |
| **Most iterations** | `max_iterations` | The limit for each round, which ends when a tap moves or a source reaches or leaves a limit. Default: `50` |
| **Tolerance** | `tolerance_pu` | The largest mismatch allowed. Default: `1e-6` |
| **Keep generators within their Mvar limits** | `q_limits` | See [Mvar limits of sources](#limits). Default: `True` |
| **Let transformers change taps** | `tap_changers` | See [Transformers that change their tap](#taps). Default: `True` |
| **Start from 1.0 pu everywhere** | `flat_start` | See [Where the search starts](#start). Default: `False` |

A case also holds outages and changed numbers. Vail applies them to a copy of the network: first the two factors, then what is in or out
of service, and then the changed numbers. So a load that the case sets to 100 MW has 100 MW, whatever the factor is.
[Cases and studies](13-cases-and-studies.md) describes cases in full.

## Three methods {#methods}

Vail offers three methods. The following table compares them on the sample network.

| Method | Idea | Iterations | Voltage at bus 3 |
| --- | --- | --- | --- |
| **Newton-Raphson** | The full Jacobian, computed again each time | 4 | 0.99053 ∠ −6.479° |
| **Fast decoupled** | Two smaller matrices with approximate slopes | 6 | 0.99053 ∠ −6.479° |
| **DC (MW only)** | One linear solution for the angles | 1 | 1.00000 ∠ −6.618° |

### Fast decoupled {#fast-decoupled}

In a transmission network, resistances are small, and so are the angles across a line. Real power then depends mostly on angles, and
reactive power mostly on magnitudes. The fast decoupled method ignores the blocks $\mathbf{N}$ and $\mathbf{M}$. It replaces the other two
by constants:

$$\mathbf{B}'\,\Delta\theta = \frac{\Delta P}{V}, \qquad \mathbf{B}''\,\Delta V = \frac{\Delta Q}{V} \tag{7}$$

In Vail, both matrices are the negative imaginary part of $\mathbf{Y}$. $\mathbf{B}'$ has the rows and columns of the buses with an
unknown angle, and $\mathbf{B}''$ those with an unknown magnitude. Each iteration corrects the angles first, computes the powers again,
and then corrects the magnitudes.

The slopes are approximate, but the mismatch is exact. So the method needs more steps, and it ends at the same solution. The following
figure compares the two methods on the sample network, from a flat start.

![Mismatch on a logarithmic scale against the iteration. Newton-Raphson falls below the tolerance at iteration 4, and fast decoupled at iteration 6.](figures/08-convergence.svg "Newton's curve bends down, because each step is more precise than the last")

> **Limitation:** Vail builds and factors both matrices again in each iteration, although they change only when a bus changes its type or a
> tap moves. So the method doesn't save the time that its name suggests. It also fails on the IEEE networks with 39, 118, and 300 buses at
> the default settings, while Newton-Raphson solves them. Use it as a second opinion on small networks.

### DC power flow {#dc}

For planning, a rough answer for the MW flows is often enough. The direct current (DC) power flow makes three assumptions: all magnitudes
are 1.0 per unit, branches have no resistance, and $\sin\theta_{ij}$ equals $\theta_{ij}$. What remains is one set of linear equations:

$$P_i = \sum_j \frac{\theta_i - \theta_j}{x_{ij}} \tag{8}$$

The name comes from the similarity to a network of resistors, with angles in place of voltages. In the sample network, the angle between
buses 2 and 3 is 2.521°, or 0.0440 radians. Each line between them has a reactance of 0.08, so it carries 0.0440 / 0.08 = 0.550 per unit,
or 55.0 MW. Newton-Raphson gives 55.2 MW.

> **Caution:** Use only the angles of a DC result, and compute MW with equation (8.8). Vail computes the branch flows of every method with
> the exact formulas, resistance included. With the DC angles, line 1 then shows 53.95 MW instead of 55.00, and the powers at a bus don't
> add up. The Mvar and the losses of a DC result have no meaning.

A three-winding transformer enters the matrix through the reactances of its star. Vail eliminates the star point, as it does for the exact
method.

## Loads that change with voltage {#zip}

A heater draws less power when the voltage drops. A motor with a fixed mechanical load draws about the same. The *ZIP model* mixes three
kinds: constant impedance (Z), constant current (I), and constant power (P). With the shares $z$, $i$, and $p$, which add up to 1, the load
is:

$$P_{load} = P_0\left(z V^2 + i V + p\right), \qquad Q_{load} = Q_0\left(z V^2 + i V + p\right) \tag{9}$$

$P_0$ and $Q_0$ are the values that you enter. They apply at 1.0 per unit. The following figure shows the three kinds, and the mixture of
the load at bus 3.

![Share of the entered power against voltage, from 0.7 to 1.1 per unit. Constant power is level, constant current rises in a straight line, and constant impedance rises most steeply.](figures/08-zip.svg "At 1.0 per unit, all loads draw what you entered")

The load `LOAD_SUBB_138` has 160 MW and 55 Mvar, with 20% constant impedance, 30% constant current, and 50% constant power. At the
solution, bus 3 has 0.99053 per unit. So the factor is $0.2 \cdot 0.98115 + 0.3 \cdot 0.99053 + 0.5 = 0.99339$, and the load draws
158.94 MW and 54.64 Mvar.

Because the load depends on $V$, its slope belongs in the Jacobian. Vail adds $P_0\,(2zV^2 + iV)$ to $N_{ii}$, and the same with $Q_0$ to
$L_{ii}$.

The shares apply to MW and Mvar alike. If a bus has several loads, Vail adds up the three kinds of each, with separate sums for MW and
Mvar. So a load can have Mvar without MW, and loads with different shares can meet at one bus.

Shunts aren't loads. A capacitor is an admittance on the diagonal of $\mathbf{Y}$, so its output follows $V^2$. The 25 Mvar capacitor at
bus 3 delivers $25 \cdot 0.98115 = 24.53$ Mvar.

## Mvar limits of sources {#limits}

A generator can hold its voltage only while it has reactive power to give. With **Keep generators within their Mvar limits**, Vail tests
each regulated bus when the mismatch is small enough. It waits for that, because the voltages on the way to a solution can ask for far too
many Mvar. Vail compares what the source would need with the sum of the limits at the bus:

```cpp src/powerflow/power_flow_solver.cpp
const Real q = q_calc[i] + specs[i].q_load.at(v_mag[i]);
const Real over = std::max(q - specs[i].q_max_pu, specs[i].q_min_pu - q);
if (over > 1e-6) beyond.emplace_back(q > specs[i].q_max_pu ? over : -over, i);
```

Beyond a limit, the bus becomes a load bus. Its source delivers the Mvar of the limit, and the voltage becomes an unknown. The Jacobian
grows by one row and one column, and the iterations start to count again.

In the sample network, the inverter at bus 6 holds 1.0 per unit with 18.66 Mvar. If you reduce its highest Mvar to 10, it delivers
10.00 Mvar, and the voltage at bus 6 drops to 0.99224 per unit.

A bus can also come back. Suppose that its source is held at the upper limit, and the voltage ends up *above* the set point. Then the source
has more than it needs, and Vail makes the bus a regulated one again. At the lower limit, the same holds for a voltage below the set point.

Sources near each other share the work. If all of them change at once, they can overshoot, return, and overshoot again without end. So after
the first return, only the source that is farthest off changes in each round. If the limits still don't settle, then Vail reports that the
case has no solution. A result that converged has every source within its limits, or at the one that explains its voltage.

The swing bus is different. It has to keep its voltage, because it is the reference for all others. If its sources give more or less Mvar than
their limits allow, then Vail doesn't change the solution, and warns you. The warning is in the list below the diagram, in the results of a
power flow study, and in `flow.warnings` in a script. To fix it, add Mvar support or lower the set point.

> **Try it:** Solve the sample network with a load of 10%. The inverter at bus 6 holds 1.0 per unit with −18.4 Mvar, which is well within its
> limits. Then set its lowest Mvar to −10. It holds that value, and the voltage at bus 6 rises above 1.0 per unit.

## Transformers: taps and phase shifts {#transformers}

[Network model](06-network-model.md) derives how a transformer enters $\mathbf{Y}$. This section shows what it does to a power flow. The
following figure recalls the two models.

![Left: an ideal transformer with ratio t at angle phi to 1, followed by the leakage admittance. Right: three impedances that meet at a star point.](figures/08-transformers.svg "Two windings with a ratio, and three windings with a star point")

Two rules describe most of what you see:

- **A tap moves voltage and Mvar.** A lower primary tap raises the voltage on the secondary side.
- **A phase shift moves MW.** It acts only where the transformer is part of a loop. Elsewhere, it turns all voltages behind it by the same
  angle, and no flow changes.

A power flow leaves out the 30° of a delta-wye connection. Only the value in **Extra phase shift** counts.

### Worked example: push power around a loop {#example-phase-shift}

Add a second transformer beside `AUTO_T2`, with the same impedance of 0.0015 + j0.05. Each of them carries 5.28 MW from bus 3 to bus 4.
Then give the second one a phase shift of 2°.

1. The two transformers form a loop with a reactance of $0.05 + 0.05 = 0.10$ per unit.
2. The shift acts like an angle of $2° = 0.0349$ radians in this loop. It drives $0.0349 / 0.10 = 0.349$ per unit, or 34.9 MW, around it.
3. In Vail, the second transformer then carries 39.41 MW from bus 3 to bus 4, which is 34.13 MW more. The first one carries 28.85 MW the
   other way, which is a change of 34.13 MW too. The estimate is 2% too high, because it assumes that both voltages are 1.0 per unit.

The sum of the two stays the same. A phase shifter doesn't create power. It chooses the path.

### Transformers that change their tap {#taps}

A two-winding transformer can hold a voltage by itself. On the **Taps** tab of its dialog, select **Adjusts its tap automatically**. Then
set the **Controlled bus**, the **Target voltage**, the **Deadband**, and the **Tap range**. After each solution, Vail looks at the
controlled voltage:

```cpp src/powerflow/power_flow_solver.cpp
const Real err = v_ctrl - xfmr.v_target_pu;
if (std::abs(err) > xfmr.v_deadband_pu) {
    // ...
    const int way = ((err > 0.0) != on_primary_side(net, xfmr, ctrl_id)) ? 1 : -1;
    // Turning around means that one step is larger than the deadband.
    if (!tap_direction.emplace(xfmr.id, way).second && tap_direction[xfmr.id] != way) continue;
    const Real step = way * xfmr.tap_step_pu;
    const Real new_tap = std::clamp(xfmr.tap_primary_pu + step, xfmr.tap_min_pu, xfmr.tap_max_pu);
```

If the voltage is outside the deadband, the primary tap moves by one step, and Vail solves again from the voltages that it has. The
*deadband* is the distance from the target on each side. It should be wide enough for a step to end inside. If a step jumps over it, the tap
stays where it is and doesn't go back and forth.

The controlled bus can be on either side. A lower primary tap raises the voltage on the secondary side, and lowers it on the primary side. If
the bus isn't at the transformer itself, Vail counts the branches to it from each side, without passing through this transformer. The closer
side decides.

As an example, let `AUTO_T2` hold bus 3 at 1.0 per unit with a deadband of 0.005 and steps of 0.00625. The following figure shows the
rounds.

![The voltage at bus 3 rises from 0.9905 to 0.9953 in five rounds while the tap goes from 1.0 to 0.975. The last point is inside the deadband.](figures/08-taps.svg "Four steps bring the voltage into the deadband")

Each step raises bus 3 by about 0.0012 per unit. The result reports 4 tap changes and 16 iterations, which is the sum over all rounds.
The tap in your study stays as you entered it, because Vail solves a copy of the network.

> **Limitation:** The loop stops after 40 rounds. Vail solves the network after every move, also after the last one. A tap that reaches the end
> of its range leaves the voltage outside the deadband, and no message tells you. Check the controlled voltage when a study has automatic
> taps.

> **Try it:** Set the **Primary tap** to 0.975 yourself, and leave the automatic adjustment off. You get the same voltages, and none of the
> preceding limitations apply.

### Three windings and the star point {#star-point}

A three-winding transformer has a star point that isn't a bus. Vail removes it from the equations before it builds $\mathbf{Y}$, so the
power flow doesn't contain its voltage. After the solution, Vail multiplies the $3 \times 3$ matrix of the transformer by the three
voltages. That gives the current and the power into each winding. The three powers add up to the losses.

If you need the star-point voltage, take the average of the bus voltages behind their taps, weighted with the admittances of the legs:

$$V_{star} = \frac{y_P V_P/t_P + y_S V_S/t_S + y_T V_T/t_T}{y_P + y_S + y_T} \tag{10}$$

> **Limitation:** Three-winding transformers have fixed taps and no extra phase shift. Results show the power of each winding, but no
> loading, because Vail doesn't store a rating for them.

## Parts without a swing bus {#islands}

A part of the network that isn't connected to the rest is called an *island*. An island without a swing bus has no reference angle, and
nothing in it can cover the difference between generation and load. Its equations have no single solution. Vail finds that out before it
builds any matrix. It starts at the swing bus, walks over all branches in service, and lists the buses that it doesn't reach.

For example, take `SOLAR_TIE_6_3` out of service. The study then stops with the following message:

```text
Not connected to the swing bus: 6 SOLAR_138.
```

> **Limitation:** A power flow can't study two islands at once, because Vail allows exactly one swing bus. A disconnected bus always stops
> the study. The bus type for an isolated bus doesn't change that. To study the rest alone, delete the part that is cut off.

A line leaves the power flow if pole A is open at one of its ends, even if the other end is still connected. The charging of such a line
isn't in the result.

## Flows, loading, and losses {#flows}

When the voltages are known, everything else is arithmetic. A line is the pi circuit from [Network model](06-network-model.md). The
current at each end is the current through the series admittance plus that of the charging at that end:

```cpp src/powerflow/power_flow_solver.cpp
const Complex i_ft = (vf - vt) * y_ser + vf * y_sh_f;
const Complex i_tf = (vt - vf) * y_ser + vt * y_sh_t;
const Complex s_ft = vf * std::conj(i_ft) * s_base;
const Complex s_tf = vt * std::conj(i_tf) * s_base;
const Complex s_loss = s_ft + s_tf;
```

Both powers point *into* the branch. A positive number means that power leaves the bus. Their sum is what the branch keeps: the losses in
MW, and the reactive power in Mvar. The Mvar can be negative, because the charging of a line produces reactive power.

The loading of a branch is the apparent power at one end, divided by the rating, in percent.

> **Note:** The two ends of a branch have different MVA. A single power flow uses the *first* end: the from bus of a line, or the primary of
> a transformer. A [power flow study](13-cases-and-studies.md) uses the larger of the two. For `GSU_T1`, the first gives 62.13% and the
> second 63.12%.

The total losses are the sum over lines and transformers. In the sample network, the sources deliver 320.70 MW, the loads draw 318.94 MW,
and 1.76 MW are lost. If you enter a conductance for a shunt, it draws power too, but isn't counted as a loss.

The following figure shows the solved sample network.

![One-line diagram with voltages, angles, sources, loads, and MW on each branch of the sample network.](figures/08-result.svg "The solution of the sample network. Arrows show the direction of real power, and the numbers at sources and loads are MW + j Mvar.")

Real power runs from higher to lower angles. Bus 1 has the highest angle, and its power goes through bus 2 to bus 3. Bus 5 is ahead of
bus 4, so power comes in from the north as well. All of it meets at buses 3 and 4, where the large loads are.

## Check a result by hand {#check-by-hand}

You don't need to trust a solver. Two checks with a calculator show whether a solution is right.

### Worked example: the flow on line 1 {#example-flow}

`LINE_2_3_CKT1` has an impedance of 0.012 + j0.08 per unit and a charging of 0.02, half of it at each end. Vail gives
$V_2 = 1.00398 \angle -4.0006°$ and $V_3 = 0.99053 \angle -6.4794°$.

1. In rectangular form, $V_2 = 1.00154 - j0.07004$ and $V_3 = 0.98420 - j0.11178$. The difference is $0.01733 + j0.04173$.
2. The series admittance is $1/(0.012 + j0.08) = 1.8337 - j12.2249$. The current through it is $0.54196 - j0.13535$.
3. The charging at bus 2 takes $j0.01 \cdot V_2 = 0.00070 + j0.01002$. The sum is $I = 0.54266 - j0.12534$, with a size of 0.55695.
4. The power into the line is $V_2 I^* = 0.55227 + j0.08752$. On the base of 100 MVA, that is 55.23 MW and 8.75 Mvar.
5. The size of the power is 55.92 MVA. With a rating of 150 MVA, the loading is 37.28%.
6. The losses are the squared voltage difference times the series conductance: $(0.01733^2 + 0.04173^2) \cdot 1.8337 = 0.00374$, or
   0.374 MW. Vail agrees.

### Worked example: the mismatch at bus 3 {#example-mismatch}

Bus 3 has four branches, a capacitor, and a load. Add up everything that leaves the bus. If the solution is right, the sum is zero. The
following table lists the six parts.

| What leaves bus 3 | MW | Mvar |
| --- | ---: | ---: |
| `LINE_2_3_CKT1` | −54.853 | −8.245 |
| `LINE_2_3_CKT2` | −54.853 | −8.245 |
| `AUTO_T2` | 10.565 | 4.451 |
| `SOLAR_TIE_6_3` | −59.802 | −18.069 |
| Capacitor, $-25 \cdot 0.99053^2$ | 0 | −24.529 |
| Load, $(160 + j55) \cdot 0.99339$ | 158.942 | 54.636 |
| **Sum** | −0.001 | −0.001 |

The last digits are rounding. The script computes the same sum without rounding and gets 0.000.

## When there is no solution {#no-solution}

Sometimes the search ends without a result. The application then shows a message, such as "No solution was found after 50 iterations. The
largest mismatch was 1192.9 MW and 673.1 Mvar. Check for loads that are too large for the network, or wrong impedances." These numbers
belong to the sample network with three times its load. In a script, look at `converged`, `mismatch_mw`, and `mismatch_mvar`.

> **Important:** A result that didn't converge is the last guess of a search that failed. Its voltages and flows mean nothing. Test
> `flow.converged` in a script before you use a number.

A missing solution can have two reasons. Either the network has none, or the search missed it. The following figure shows how the first
one comes about. It repeats the power flow of the sample network with more and more load, and the same generation.

![The voltage at bus 3 falls slowly up to 1.8 times the load, then steeply, and the curve ends at 2.12 times the load with 0.70 per unit.](figures/08-voltage.svg "Voltage at bus 3 against the load. Each time a source reaches its Mvar limit, the curve becomes steeper.")

At 2.12 times the load, the curve points almost straight down. Beyond that, the search finds no voltages that satisfy the equations. In a
real network, this is *voltage collapse*. Close to the limit, the Jacobian is almost singular, and the search needs more iterations: 4 at
the entered load, 7 at twice the load, and 9 at 2.12 times.

The following table lists what to try.

| What you see | Likely cause | What to do |
| --- | --- | --- |
| Large mismatch in MW and Mvar | Too much load for the network | Reduce **Load**. If 50% converges, go up in steps and watch the lowest voltage. |
| Failure after you entered equipment | An impedance or a base that is wrong by a factor | Compare with the impedances of similar equipment. See [Per unit](04-per-unit.md). |
| Failure only with limits on | Too little reactive power | Clear the check box for the limits, solve, and see which source exceeds its range. |
| Failure from stored voltages | A bad start | Select **Start from 1.0 pu everywhere**. |
| Small mismatch, above the tolerance | A slow search | Raise **Most iterations**, or try the other method. |

> **Limitation:** Vail doesn't show which bus has the largest mismatch. It reports only the two largest values.

## Check the numbers yourself {#check}

The script `examples/ch08_power_flow.py` does the calculations of this chapter by hand and with Vail. Its core is the iteration for two
buses, with equations (8.2) and (8.6):

```python examples/ch08_power_flow.py
p = v * v * G + v * (-G * cos(t) - B * sin(t))
q = -v * v * B + v * (-G * sin(t) + B * cos(t))
dp, dq = -1.0 - p, -0.5 - q
h, n, m, l = -q - v * v * B, p + v * v * G, p - v * v * G, q - v * v * B
det = h * l - n * m
dt, dv = (dp * l - n * dq) / det, (h * dq - m * dp) / det
t, v = t + dt, v * (1 + dv)
seen = two.power_flow(max_iterations=k).buses[end]
```

The last line stops Vail after `k` iterations, so you can compare each guess. The script prints the following:

<!-- output: ch08_power_flow.py -->
```output
Two buses: mismatch, correction, and result of each iteration
       dP       dQ     dtheta     dV/V        V    angle   V, angle in Vail
  1 -1.00000 -0.50000 -0.095000 -0.060000  0.94000  -5.443   0.94000  -5.443
  2 -0.06553 -0.07183 -0.007207 -0.010201  0.93041  -5.856   0.93041  -5.856
  3 -0.00081 -0.00101 -0.000092 -0.000147  0.93028  -5.861   0.93028  -5.861

Load at bus 3: factor 0.99339, 158.94 + 54.636j MVA by hand, 158.94 + 54.636j in Vail
Line 1: I = 0.55695 pu, 55.227+8.752j MVA by hand, 55.227+8.752j in Vail
  loading 37.28% by hand, 37.28% in Vail
  losses 0.3744 MW by hand, 0.3744 in Vail
Power that leaves bus 3, MVA
  LINE_2_3_CKT1    -54.853    -8.245j
  LINE_2_3_CKT2    -54.853    -8.245j
  AUTO_T2           10.565    +4.451j
  SOLAR_TIE_6_3    -59.802   -18.069j
  capacitor          0.000   -24.529j
  load             158.942   +54.636j
  sum                0.000    +0.000j

Method          iterations  V at bus 3    angle   swing MW   line 1 MW
newton               4     0.99053    -6.479    110.70     55.23
fast decoupled       6     0.99053    -6.479    110.70     55.23
dc                   1     1.00000    -6.618    109.92     53.95
Line 1 with DC formulas: 55.00 MW

Inverter with at most 10 Mvar: 10.00 Mvar, 0.99224 pu (without the limit 18.66 Mvar, 1.00000 pu)
Tap of AUTO_T2 and the voltage at bus 3
  1.00000  0.99375  0.98750  0.98125  0.97500
  0.99053  0.99172  0.99291  0.99411  0.99530
  automatic: 4 adjustments, 0.99530 pu, 16 iterations

Phase shift of 2 degrees on one of two transformers: about 34.9 MW around the loop by hand
  AUTO_T2    -5.28 MW before,   28.85 MW after, +34.13
  TWIN       -5.28 MW before,  -39.41 MW after, -34.13
```

The tests of the program go further. They solve a standard 14-bus network and compare every voltage with the published solution.
The magnitudes agree within 0.002 per unit, and the angles within 0.03°.

They also solve the IEEE networks with 39, 118, and 300 buses, with and without Mvar limits, and from both starts. The test doesn't use the
solver to judge the result. It puts the voltages into the equations of every branch, written a second time, and requires the following:

- At every bus, the power into the network matches the loads and sources within 0.00001 MW and Mvar.
- Every source holds its voltage within its limits, or is at the limit that explains why it doesn't.
- Both starts lead to the same voltages.

For the 39-bus network, MATPOWER has published a precise solution. Without limits, Vail agrees with it within 0.0000001 per unit.

## Where to find it in the code

The following table lists the files of this chapter. Headers (`.hpp`) are in `include/vail/`, and sources (`.cpp`) are in `src/`. Tests are in
`tests/`, at the top of the repository.

| File | What it holds |
| --- | --- |
| `powerflow/power_flow_solver.hpp` | Methods, options, and results |
| `powerflow/power_flow_solver.cpp` | Everything from the bus types to the flows, in `PowerFlowSolver::solve()` |
| `compute/sparse_solver.cpp` | `build_powerflow_ybus()`, and the solver for each iteration |
| `core/network.cpp` | The models of lines and transformers |
| `study/run.cpp` | Applies a case to a copy of the network, checks it, and solves it |
| `edit/study_edit.cpp` | The checks, with the search for buses that aren't connected |
| `study/results.cpp` | Numbers for power flow studies, with the loading at the larger end |
| `tests/test_powerflow.cpp` | The 14-bus network, a comparison of methods, and loads |
| `tests/test_ieee_cases.cpp` | The networks with 39, 118, and 300 buses, with their own equations |

## What to remember

- Every bus has four quantities. Two are given, and the type of the bus says which.
- Newton's method follows the tangent of the equations. Near the solution, it converges very fast.
- The mismatch is the judge. If it is zero at every bus, the voltages are right.
- A source that reaches its Mvar limit stops holding its voltage.
- Taps move voltage and Mvar. Phase shifts move MW, and only in loops.
- If the search fails, reduce the load first. The network may have no solution.

Next, [Short circuit](09-short-circuit.md) places a fault on the network and calculates what each relay sees.
