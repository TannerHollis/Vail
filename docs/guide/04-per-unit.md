# Per unit

Vail stores and solves every impedance, voltage, current, and power in *per unit*: as a fraction of a base value. This chapter
explains why, shows the four formulas that the program uses, and works through the numbers for the sample network. The rest of the
guide builds on it.

> **In this chapter:** You learn how to do the following:
>
> - Find the base current and base impedance of any part of a network.
> - Convert between per unit, amperes, ohms, and megavolt-amperes (MVA).
> - Change an impedance from the base on a nameplate to the base of the study.
> - Explain why a transformer disappears from a per-unit diagram.

## Why per unit

A network with several voltage levels is awkward to calculate in ohms. The same transformer has one impedance in ohms when you look
at it from the high side, and another when you look at it from the low side. Each time that a calculation crosses a transformer, you
have to convert.

In per unit, you divide each quantity by a base value that belongs to its voltage level. If the base voltages on the two sides of a
transformer have the same ratio as its windings, then the impedance has the same per-unit value on both sides. The following figure
shows the difference for the autotransformer in the sample network.

![A transformer impedance drawn twice in ohms, once for each side, and once in per unit as a single impedance between two buses.](figures/04-referring.svg "The autotransformer `AUTO_T2`. Its impedance is 26.45 Ω or 9.522 Ω, depending on the side, but always 0.05 per unit.")

Per unit has a second advantage: typical values are similar for equipment of any size. A healthy bus voltage is close to 1.0. A power
transformer has an impedance near 0.1 on its own rating, whether it carries 10 MVA or 500 MVA. Wrong data stands out.

## The base values

You choose two base values, and the other two follow from them:

- $S_\text{base}$ is the three-phase power base, in MVA. One value applies to the whole study. In Vail, it's the `base_mva` field of the
  study, and it's 100 MVA unless you change it.
- $V_\text{base}$ is the line-to-line voltage base, in kilovolts (kV). Each bus has its own, in the `base_kv` field.

The base current, in amperes, and the base impedance, in ohms, are as follows:

$$I_\text{base} = \frac{1000 \cdot S_\text{base}}{\sqrt{3} \cdot V_\text{base}} \tag{1}$$

$$Z_\text{base} = \frac{V_\text{base}^2}{S_\text{base}} \tag{2}$$

The factor 1000 converts MVA divided by kV to amperes. The $\sqrt{3}$ appears because $S_\text{base}$ counts three phases and
$V_\text{base}$ is measured between two of them. It cancels in equation (4.2).

The following figure shows the base values in the three voltage zones of the sample network. A new zone starts at each transformer.

![A one-line diagram with zones at 13.8, 138, and 230 kilovolts, and the base voltage, current, and impedance of each.](figures/04-zones.svg "Base values in the sample network, for 100 MVA")

In the code, these formulas are the first two functions of `units.hpp`. Everything that shows amperes or ohms calls them.

```cpp include/vail/core/units.hpp
[[nodiscard]] inline Real base_current_amps(Real base_mva, Real base_kv_ll) noexcept {
    if (base_kv_ll <= 0.0) return 0.0;
    return (base_mva * 1000.0) / (kSqrt3 * base_kv_ll);
}

[[nodiscard]] inline Real base_impedance_ohms(Real base_mva, Real base_kv_ll) noexcept {
    if (base_mva <= 0.0) return 0.0;
    return (base_kv_ll * base_kv_ll) / base_mva;
}
```

### Worked example: base values at 138 kV {#example-bases}

For 100 MVA and 138 kV, equations (4.1) and (4.2) give the following values:

$$I_\text{base} = \frac{1000 \cdot 100}{\sqrt{3} \cdot 138} = 418.37\ \text{A}, \qquad Z_\text{base} = \frac{138^2}{100} = 190.44\ \Omega$$

Line `LINE_2_3_CKT1` has a positive-sequence impedance of $0.012 + j0.08$ per unit. In ohms, that is:

$$(0.012 + j0.08) \cdot 190.44 = 2.285 + j15.235\ \Omega$$

The line is 25 miles long, so its reactance is about 0.61 Ω per mile. That is a normal value for an overhead line at this voltage,
and this kind of check is worth making on any data that you enter.

## Convert between per unit and real values

The following table lists the conversions. The subscript *pu* marks a value in per unit.

| Quantity | To per unit | Back to real values |
| --- | --- | --- |
| Voltage between phases | $V / V_\text{base}$ | $V_\text{pu} \cdot V_\text{base}$ |
| Voltage to ground | $\sqrt{3}\, V / V_\text{base}$ | $V_\text{pu} \cdot V_\text{base} / \sqrt{3}$ |
| Current | $I / I_\text{base}$ | $I_\text{pu} \cdot I_\text{base}$ |
| Impedance | $Z / Z_\text{base}$ | $Z_\text{pu} \cdot Z_\text{base}$ |
| Admittance | $Y \cdot Z_\text{base}$ | $Y_\text{pu} / Z_\text{base}$ |
| Power | $S / S_\text{base}$ | $S_\text{pu} \cdot S_\text{base}$ |

In per unit, the laws lose their factors of three. Power is $S = V I^*$ instead of $\sqrt{3}\, V I^*$, where the star means the complex
conjugate. Ohm's law stays $V = Z I$. A three-phase problem then looks like a single-phase one.

### Worked example: the current of a load {#example-load}

The power flow of the sample network gives 0.99053 per unit at bus 3, where `LOAD_SUBB_138` takes $158.94 + j54.636$ MVA. To find its
current, follow these steps:

1. Find the size of the power: $\sqrt{158.94^2 + 54.636^2} = 168.07$ MVA.
2. Convert it to per unit: $168.07 / 100 = 1.6807$.
3. Divide by the voltage: $1.6807 / 0.99053 = 1.6968$ per unit.
4. Multiply by the base current at 138 kV: $1.6968 \cdot 418.37 = 709.9$ A.

The data says 160 MW and 55 Mvar for this load. It takes a little less, because part of it depends on the voltage.
[Power flow](08-power-flow.md) explains how.

### Worked example: a fault level in MVA {#example-fault-level}

A single-line-to-ground fault at bus 3 draws 4,574.4 A. In per unit, that is $4574.4 / 418.37 = 10.934$. Utilities often quote the *fault
level*, which is the same number on the power base:

$$S_\text{fault} = \sqrt{3} \cdot 138\ \text{kV} \cdot 4.5744\ \text{kA} = 1093.4\ \text{MVA} = 10.934 \cdot S_\text{base}$$

So with a base of 100 MVA, you can read the fault level in MVA from the per-unit current: move the decimal point two places.

## Change the base

Manufacturers give the impedance of a machine or transformer on its own rating. To use it in a study, convert it to the base of the
study. The impedance in ohms doesn't change, so the following equation comes from writing equation (4.2) twice:

$$Z_\text{new} = Z_\text{old} \cdot \frac{S_\text{new}}{S_\text{old}} \cdot \left(\frac{V_\text{old}}{V_\text{new}}\right)^2 \tag{3}$$

> **Important:** Vail stores all impedances on the base of the study, including those of generators and transformers. The `mva_base`
> field of a generator or transformer records the base of its nameplate. It doesn't change any result.

In the application, the **Properties** dialogs convert for you. You type the value from the nameplate and its base, and the dialog
multiplies by $S_\text{base} / S_\text{nameplate}$ before it stores the value. The dialog assumes that the nameplate voltage is the base
voltage of the bus. If they differ, apply the voltage part of equation (4.3) yourself.

In a script, you set the stored value, so convert it first. For example, the following code enters a transformer with 10.5% impedance on
its rating of 60 MVA:

```python
import vail

study = vail.sample("6-bus")
transformer = study.transformers["GSU_T1"]
transformer.mva_base = 60                                  # for the record
transformer.x1_pu = 0.105 * study.base_mva / 60            # 0.175 on 100 MVA
```

### Worked example: a generator on two bases {#example-generator}

Generator `UNIT_1` has a subtransient reactance of 0.12 per unit in the study, and its nameplate base is 150 MVA. What does its nameplate
say?

Solve equation (4.3) for the old value, with the same voltage on both sides:

$$X''_d = 0.12 \cdot \frac{150}{100} = 0.18\ \text{per unit on 150 MVA}$$

The machine looks like a lower impedance on the smaller base. That makes sense: a 150 MVA machine can feed more fault current than a
100 MVA machine of the same design.

## Transformers and base voltages

Per unit hides a transformer only if the base voltages follow its turns ratio. In practice, a transformer often runs on a tap that
doesn't match. Vail handles the difference with *off-nominal taps*: the fields `tap_primary_pu` and `tap_secondary_pu` hold the ratio
between the voltage of the tap and the base voltage of the bus. A value of 1.0 means that the two match.
[Network model](06-network-model.md) shows how a tap enters the equations.

> **Caution:** The two buses of a line must have the same base voltage. Per-unit impedances of a line that joins a 138 kV bus and a 132 kV
> bus have no clear meaning.

## Check the numbers yourself

The following command runs every calculation in this chapter next to the values that Vail holds. Each chapter with worked examples has a
script like this one in `docs/guide/examples/`. [About this guide](01-about-this-guide.md#run-the-examples) explains how to run them.

```powershell
python docs/guide/examples/ch04_per_unit.py
```

The output is as follows:

<!-- output: ch04_per_unit.py -->
```output
Bases for 100 MVA
    13.8 kV    4183.70 A     1.9044 ohm
   138.0 kV     418.37 A   190.4400 ohm
   230.0 kV     251.02 A   529.0000 ohm

Line 1: 0.012+0.080j pu = 2.285+15.235j ohm

Autotransformer, 0.05 pu
  seen from 230 kV: 26.450 ohm
  seen from 138 kV: 9.522 ohm
  ratio 2.7778 = (230/138)^2 = 2.7778

Generator: 0.12 pu on 100 MVA = 0.18 pu on 150 MVA

Load at bus 3: 168.07 MVA at 0.99053 pu = 1.6968 pu = 709.9 A

Fault at bus 3: 4574.4 A = 10.934 pu
  fault level: 1093.4 MVA by hand, 1093.4 MVA from Vail
```

## What to remember

- The study has one power base, and each bus has a voltage base. Current and impedance bases follow from those two.
- Vail stores per-unit values on the base of the study. The dialogs convert nameplate values, and scripts don't.
- With a base of 100 MVA, a fault current of 10.9 per unit is a fault level of about 1,090 MVA.

Next, [symmetrical components](05-symmetrical-components.md) turns a three-phase network into three simple ones.
