# Glossary

This appendix explains the terms and abbreviations of the guide. Each entry links to the chapter that uses it most.

## Fault types

| Abbreviation | Meaning |
| --- | --- |
| 1LG | One phase to ground |
| 2LG | Two phases to ground |
| 3LG | All three phases |
| LL | Two phases, without ground |

## Device numbers

The numbers come from a standard list of protection functions. The following ones appear in Vail:

| Number | Function |
| --- | --- |
| 21 | Distance |
| 50 | Overcurrent without delay |
| 51 | Overcurrent with delay |
| 50BF | Breaker failure |
| 67 | Directional overcurrent; 67P for phases, 67N for ground |
| 85 | Pilot, with a channel to the other end |

## Terms

| Term | Meaning | Chapter |
| --- | --- | --- |
| Admittance matrix | Matrix $\mathbf{Y}$ that gives the currents from the voltages at all buses | [6](06-network-model.md) |
| Autotransformer | Transformer whose two windings share a part, and so share one neutral | [6](06-network-model.md) |
| Backup | Relay that clears a fault if the primary doesn't | [12](12-coordination.md) |
| Bolted fault | Fault without resistance | [9](09-short-circuit.md) |
| Bus | Place where equipment connects; a row of the matrix | [6](06-network-model.md) |
| Case | Saved fault or power flow with its conditions | [13](13-cases-and-studies.md) |
| Contingency | Equipment that is out of service in a study | [13](13-cases-and-studies.md) |
| Coordination time interval (CTI) | Least time between the primary and its backup | [12](12-coordination.md) |
| Coverage | Share of a line for which a relay operates, whatever is out | [12](12-coordination.md) |
| CT, VT | Current transformer, voltage transformer | [10](10-relays-and-overcurrent.md) |
| Export | Copy of one version of a study without its history, to send out | [14](14-study-files.md#history) |
| Factorization | Splitting a matrix into two triangular ones, so that it can be solved quickly | [7](07-sparse-solver.md) |
| Fill-in | New entries that appear in a matrix while it's factored | [7](07-sparse-solver.md) |
| Grounding bank | Transformer whose only purpose is a path for ground current | [6](06-network-model.md) |
| gzip | Widely used format for compressed files; a `.vail` file is one | [14](14-study-files.md#compressed) |
| History | Earlier versions of a study, kept in its file | [14](14-study-files.md#history) |
| IBR | Inverter-based resource, such as a solar or battery plant | [9](09-short-circuit.md) |
| Identity | Permanent mark of an item, which stays when its number or name changes | [14](14-study-files.md#identities) |
| Infeed | Current that joins between a relay and the fault, and shortens the reach of the relay | [18](18-full-walkthrough.md#step-backup) |
| Issued study | One version of a study with its results, as it was sent out | [14](14-study-files.md#issue) |
| Jacobian | Matrix of the derivatives of power by angle and voltage | [8](08-power-flow.md) |
| Margin | Time of the backup minus time of the primary | [12](12-coordination.md) |
| Mho | Distance characteristic in the shape of a circle through the origin | [11](11-distance-and-pilot.md) |
| Mismatch | Power at a bus that the present voltages don't account for | [8](08-power-flow.md) |
| Momentary cessation | Control of an inverter that stops its current while the voltage is low | [9](09-short-circuit.md) |
| Multiple of pickup | Current divided by the pickup setting | [10](10-relays-and-overcurrent.md) |
| Mutual impedance | Coupling between parallel lines, mainly in zero sequence | [6](06-network-model.md#mutual-coupling) |
| One-line diagram | Drawing with one line for the three phases | [3](03-guided-tour.md) |
| Open conductor | Phase of a line that is interrupted without a short circuit | [9](09-short-circuit.md) |
| Pair | A relay and the one that should wait for it | [12](12-coordination.md) |
| Per unit | Value divided by its base | [4](04-per-unit.md) |
| Phasor | Complex number for the size and angle of a sine wave | [5](05-symmetrical-components.md) |
| Pickup | Least current at which an element starts | [10](10-relays-and-overcurrent.md) |
| Pilot scheme | Protection in which the two ends of a line exchange a signal, such as POTT | [11](11-distance-and-pilot.md) |
| Primary, secondary | Before and after the measuring transformers; also the first relay to trip | [10](10-relays-and-overcurrent.md) |
| PV bus, PQ bus | Bus with fixed real power and voltage; bus with fixed real and reactive power | [8](08-power-flow.md) |
| Reach | Impedance up to which a zone operates | [11](11-distance-and-pilot.md) |
| Residual current | $3I_0$, the sum of the three phase currents | [5](05-symmetrical-components.md) |
| Sequence network | Network for positive, negative, or zero sequence | [5](05-symmetrical-components.md) |
| Slack bus | Bus that supplies whatever power is missing | [8](08-power-flow.md) |
| Sparse matrix | Matrix in which most entries are zero | [7](07-sparse-solver.md) |
| Study | A question with its cases, pairs, and accepted results; also the file that holds a model | [13](13-cases-and-studies.md) |
| Subtransient reactance | Reactance of a generator in the first cycles of a fault, $X''_d$ | [9](09-short-circuit.md) |
| Terminal | One end of a line, or one side of a transformer, with its relays | [12](12-coordination.md) |
| Time dial | Factor that moves a time curve up or down | [10](10-relays-and-overcurrent.md) |
| Version | State of a study after one save | [14](14-study-files.md#history) |
| Worst case | The fault and outage that give a check its least favorable result | [12](12-coordination.md) |
| X/R | Ratio that decides how fast the direct current part of a fault decays | [9](09-short-circuit.md) |
| Zone | Distance element with a reach and a delay | [11](11-distance-and-pilot.md) |
