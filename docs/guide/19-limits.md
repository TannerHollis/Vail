# Limits and assumptions

Every study program simplifies the real system. You can trust a result when you know which simplifications are behind it. This chapter collects them in one place, says how much each one matters, and
describes how the results in this guide were checked.

> **In this chapter:** You learn the following:
>
> - What the models assume.
> - Where Vail gives a value that you need to confirm.
> - What Vail can't do.
> - What has been checked, and what hasn't.

## Read this first {#read-first}

The following cases matter most, because the result looks normal and can still mislead you.

| Case | What happens | What to do |
| --- | --- | --- |
| Three-phase fault without resistance close to an inverter | The inverter has no voltage to follow. What it does then depends on its controls, and Vail holds the angle from before the fault unless you choose something else. | Ask the manufacturer, and compare the three choices. See [When the fault leaves no voltage to follow](09-short-circuit.md#not-settled). |
| Transformer that regulates the voltage | The tap can reach the end of its range, and the voltage is still outside the deadband | Check the controlled voltage |
| Relay near a current transformer that saturates | The relay gets the perfect current | Check the transformer separately |
| Parallel lines that share only part of their route | Vail spreads the mutual impedance over the whole line | Split the lines at the place where the shared part ends |
| Swing bus beyond the Mvar limits of its sources | The voltage stays at the set point, and a warning appears | Add Mvar support, or lower the set point |

## What the models assume {#models}

### Network

- **The network is balanced apart from the fault.** Each line has one positive-sequence and one zero-sequence impedance, as if its conductors changed places along the route. An untransposed line differs by a few
  percent between phases.
- **Loads are balanced.** There are no single-phase loads, and no four-wire distribution lines.
- **The frequency is constant.** All impedances are those at the system frequency.
- **The leakage impedance of a transformer stays the same** when its tap or phase shift changes. Real transformers come with a table for this.
- **Three-winding transformers** have no magnetizing branch and no extra phase shift. Their taps are fixed.

### Power flow

- The solution is a *steady state*. It says nothing about what happens on the way there, or whether the system stays stable.
- A phase-shifting transformer has a fixed angle. Vail doesn't change it to hold a flow of MW.
- An area has no controlled exchange with its neighbors. One slack bus balances everything.

### Short circuit

- The current is the symmetrical part at the first moment of the fault. Generators are a constant voltage behind the subtransient reactance. Breaker duty adds the direct current part by formula.
- Motors contribute only if you model them as generators.
- An inverter is a current source that depends on voltage, and not a detailed control model. Its limit applies to the current of each phase.

### Protection

- Current and voltage transformers are ideal.
- An overcurrent element sees a constant current. The disk of an old relay has no inertia and no reset time.
- Elements follow general formulas from standards and textbooks. The algorithm of a particular manufacturer can differ, above all for directional decisions and for faults that change from one phase to another.
- Breaker failure settings are stored with a relay, and no study uses them.

## What Vail can't do {#missing}

The following table lists studies and functions that you might expect from similar programs.

| Not in Vail | What it means for you |
| --- | --- |
| Transient stability and power swings | Out-of-step blocking can't be checked |
| Electromagnetic transients | No switching surges, and no exact waveforms |
| Harmonics | No filter or resonance studies |
| Arc flash | No incident energy and no boundaries. Use a program that follows IEEE 1584, with fault currents and clearing times from Vail. |
| Files of ASPEN OneLiner | Enter the data, or bring it over as PSS/E data. See [Study files](14-study-files.md). |
| Breaker duty in the application | The function exists in the C++ core. From Python, use the formulas in [Short circuit](09-short-circuit.md). |
| A broken conductor that touches the ground | The opening and the ground fault can only be solved one at a time |
| Optimal power flow, unit commitment, state estimation | No economic studies |
| A library of real relay models | You enter each element with its formula and settings |
| Proof of who changed what | The [history](14-study-files.md#history) is a record with the user names of Windows, and anyone can edit the file. An [issued study](14-study-files.md#issue) has a checksum, which finds mistakes and not fraud |

Individual chapters mention smaller gaps in yellow boxes with the title *Limitation*.

## What has been checked {#checked}

The numbers in this guide come from three kinds of checks:

1. **Formulas by hand.** Each worked example calculates a value step by step, and a script compares it with Vail.
2. **A second calculation.** Several scripts build the matrices again with `numpy`, from the data of the equipment, and never use the solver of Vail. Chapter 18 does this for a complete line fault.
3. **Automatic tests.** Every change to the code runs against tests for the solvers, the relays, the files, and the window. They include the IEEE 14-bus test system. [Build, test, and extend](17-build-test-extend.md) describes them.

The following things haven't been checked:

- Vail hasn't been compared with a commercial short circuit program on a large real network.
- The import of PSS/E data hasn't been compared with files from PSS/E itself, and the layout of the sequence data is confirmed only in part.
- Relay behavior hasn't been compared with event records of real relays.
- The standards in [Sources](F-sources.md) haven't been used to certify anything. Vail uses formulas from them.

> **Important:** Before a result decides a setting or a rating in a real system, calculate it a second way. A second program is best. A hand calculation like those in this guide finds gross errors, such as a wrong base or a
> missing ground path.

## Questions to ask about any result {#questions}

The following questions catch most mistakes, in Vail and in any other program:

1. **Is the model right?** Compare the fault current at a few buses with values that your company already has. One wrong transformer connection changes every ground fault nearby.
2. **Which sources were in service?** A maximum study has all of them, and a minimum study as few as are realistic.
3. **Which voltage was there before the fault?** 1.0 per unit everywhere, or the power flow?
4. **Does the result have the right size?** At a bus, a fault current is about $I_\text{base}$ divided by the per-unit impedance. If that doesn't fit, look for the reason.
5. **What changes if one thing is different?** Take one line out. If the result jumps, you depend on that line.

## What to remember

- The table at the start of this chapter lists the cases where a normal-looking number can mislead you.
- Vail describes a balanced network, in steady state, with ideal measuring transformers.
- Agreement between a hand calculation and Vail proves the arithmetic. It doesn't prove that your data describe the real system.

This was the last chapter. The appendixes hold [formulas](A-formulas.md), [terms](E-glossary.md), and the [sources](F-sources.md) behind the methods.
