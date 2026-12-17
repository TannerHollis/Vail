# Formulas

This appendix repeats the most important formulas, with a link to the chapter that derives each one. The numbers in parentheses are those of the chapters.

## Per unit

[Per unit](04-per-unit.md) derives the following formulas. Powers are in MVA, and voltages in kV between phases.

| Quantity | Formula | Number |
| --- | --- | --- |
| Base current, in amperes | $I_\text{base} = 1000\, S_\text{base} / (\sqrt{3}\, V_\text{base})$ | (4.1) |
| Base impedance, in ohms | $Z_\text{base} = V_\text{base}^2 / S_\text{base}$ | (4.2) |
| Change of base | $Z_\text{new} = Z_\text{old} \cdot (S_\text{new}/S_\text{old}) \cdot (V_\text{old}/V_\text{new})^2$ | (4.3) |

## Symmetrical components

[Symmetrical components](05-symmetrical-components.md) uses $a = 1\angle 120\degree$:

$$\begin{bmatrix} I_0 \\ I_1 \\ I_2 \end{bmatrix} = \frac{1}{3} \begin{bmatrix} 1 & 1 & 1 \\ 1 & a & a^2 \\ 1 & a^2 & a \end{bmatrix} \begin{bmatrix} I_a \\ I_b \\ I_c \end{bmatrix}, \qquad \begin{bmatrix} I_a \\ I_b \\ I_c \end{bmatrix} = \begin{bmatrix} 1 & 1 & 1 \\ 1 & a^2 & a \\ 1 & a & a^2 \end{bmatrix} \begin{bmatrix} I_0 \\ I_1 \\ I_2 \end{bmatrix}$$

The residual current is $3I_0 = I_a + I_b + I_c$. An impedance $Z_n$ in a neutral counts three times in the zero-sequence network:

$$Z_0 = Z_\text{equipment} + 3 Z_n$$

## Network equations

[Network model](06-network-model.md) builds the admittance matrix. For a line with series admittance $y$ and half of its charging $y_c$ at each end:

$$\begin{bmatrix} I_\text{from} \\ I_\text{to} \end{bmatrix} = \begin{bmatrix} y + y_c & -y \\ -y & y + y_c \end{bmatrix} \begin{bmatrix} V_\text{from} \\ V_\text{to} \end{bmatrix}$$

The star of a three-winding transformer follows from its three measured impedances:

$$Z_p = \frac{Z_{ps} + Z_{pt} - Z_{st}}{2}, \qquad Z_s = \frac{Z_{ps} + Z_{st} - Z_{pt}}{2}, \qquad Z_t = \frac{Z_{pt} + Z_{st} - Z_{ps}}{2}$$

## Power flow

[Power flow](08-power-flow.md) solves the following equations for every bus, where $\theta_{ij} = \theta_i - \theta_j$:

$$\begin{aligned} P_i &= V_i \sum_j V_j \left(G_{ij}\cos\theta_{ij} + B_{ij}\sin\theta_{ij}\right) \\ Q_i &= V_i \sum_j V_j \left(G_{ij}\sin\theta_{ij} - B_{ij}\cos\theta_{ij}\right) \end{aligned}$$

Each step of Newton's method solves a linear system for the corrections:

$$\begin{bmatrix} \mathbf{H} & \mathbf{N} \\ \mathbf{M} & \mathbf{L} \end{bmatrix} \begin{bmatrix} \Delta\theta \\ \Delta V / V \end{bmatrix} = \begin{bmatrix} \Delta P \\ \Delta Q \end{bmatrix}$$

## Short circuit

[Short circuit](09-short-circuit.md) derives the following currents. $E$ is the voltage before the fault, $Z_f$ the impedance of the fault, and $Z_g = Z_0 + 3Z_f$.

| Fault | Sequence currents | Number |
| --- | --- | --- |
| 3LG | $I_1 = E/(Z_1 + Z_f)$ | (9.5) |
| 1LG | $I_0 = I_1 = I_2 = E/(Z_0 + Z_1 + Z_2 + 3Z_f)$, and $I_a = 3I_0$ | (9.6) |
| LL | $I_1 = -I_2 = E/(Z_1 + Z_2 + Z_f)$ | (9.7) |
| 2LG | $I_1 = E/(Z_1 + Z_2 Z_g/(Z_2 + Z_g))$ | (9.8) |
| One conductor open | $I_0 = -Z_1 Z_2 I_L/(Z_0 Z_1 + Z_1 Z_2 + Z_2 Z_0)$, with the load current $I_L$ | (9.15) |
| Two conductors open | $I_0 = I_1 = I_2 = Z_1 I_L/(Z_0 + Z_1 + Z_2)$ | (9.16) |

The impedance at a place $m$ along a line between buses $i$ and $j$ is as follows:

$$Z_{ff} = (1-m)^2 Z_{ii} + m^2 Z_{jj} + 2m(1-m) Z_{ij} + m(1-m)\, z_\ell$$

The direct current part decays with the time constant $\tau$, and raises the effective value by the factor $S(t)$:

$$\tau = \frac{X/R}{2\pi f}, \qquad S(t) = \sqrt{1 + 2 e^{-2t/\tau}}$$

## Overcurrent

[Relays and overcurrent](10-relays-and-overcurrent.md) uses the multiple of pickup, $M$, and the following equation for time:

$$M = \frac{I_\text{primary}}{n_\text{CT} \cdot I_\text{pickup}}, \qquad t = T_D \left( \frac{A}{M^P - 1} + B \right)$$

The following constants belong to the most common curves:

| Curve | $A$ | $B$ | $P$ |
| --- | ---: | ---: | ---: |
| IEEE moderately inverse | 0.0515 | 0.1140 | 0.02 |
| IEEE very inverse | 19.61 | 0.491 | 2 |
| IEEE extremely inverse | 28.2 | 0.1217 | 2 |
| IEC standard inverse | 0.14 | 0 | 0.02 |
| IEC very inverse | 13.5 | 0 | 1 |
| IEC extremely inverse | 80 | 0 | 2 |

## Distance

[Distance and pilot](11-distance-and-pilot.md) derives what each loop of a distance relay measures:

$$Z_{AB} = \frac{V_a - V_b}{I_a - I_b}, \qquad Z_{AG} = \frac{V_a}{I_a + k_0 \cdot 3I_0}, \qquad k_0 = \frac{Z_0 - Z_1}{3 Z_1}$$

With current that enters between the relay and the fault, the relay measures too much. If $I_1$ flows through the relay, $I_\text{in}$ enters at the next bus, and the fault is at the share $p$ of the next line, the relay sees the following
impedance:

$$Z_\text{seen} = Z_\ell + p\, Z_\text{next}\, \frac{I_1 + I_\text{in}}{I_1}$$

## Coordination

[Coordination](12-coordination.md) requires that the margin is at least the coordination time interval:

$$\Delta t = t_\text{backup} - t_\text{primary} \ge \text{CTI}, \qquad \text{CTI} = t_\text{breaker} + t_\text{reset} + t_\text{safety}$$

The impedance of a load, seen from the line, is as follows, with the voltage in per unit:

$$Z_\text{load} = \frac{\text{kV}^2 \cdot V}{\text{MVA}}$$
