# Sources

This appendix lists the papers, standards, and books behind the methods in Vail. Use it to check this guide against the originals, or to go deeper. The bibliographic details were checked against catalogs in December 2026.

> **Note:** Standards are revised. Before you quote one, look up which edition is current. The formulas in Vail come from the general literature, and Vail isn't certified to any of these standards.

## Where to start

If you want only a few sources, take these:

1. Grainger and Stevenson, for per unit, the admittance matrix, power flow, and faults.
2. Blackburn and Domin, for everything about relays.
3. Anderson, when a ground fault or a transformer connection puzzles you.

## Books

| Book | What it helps with | Chapters |
| --- | --- | --- |
| J. J. Grainger and W. D. Stevenson, *Power System Analysis*, McGraw-Hill, 1994 | The whole of network analysis, with many exercises | 4 to 9 |
| P. M. Anderson, *Analysis of Faulted Power Systems*, Wiley-IEEE Press, 1995 | Sequence networks of every kind of equipment, and unusual faults | 5, 6, 9 |
| J. L. Blackburn and T. J. Domin, *Protective Relaying: Principles and Applications*, 4th edition, CRC Press, 2014 | Relays, coordination, and the thinking behind settings | 5, 10 to 12 |
| T. A. Davis, *Direct Methods for Sparse Linear Systems*, SIAM, 2006 | How to factor large sparse matrices, with short programs | 7 |

## Papers

| Paper | Why it matters | Chapters |
| --- | --- | --- |
| C. L. Fortescue, "Method of Symmetrical Co-Ordinates Applied to the Solution of Polyphase Networks," *Transactions of the AIEE*, vol. 37, part II, pp. 1027–1140, 1918. [Scanned copy](https://zenodo.org/records/1557391) | The origin of symmetrical components | 5 |
| W. F. Tinney and J. W. Walker, "Direct Solutions of Sparse Network Equations by Optimally Ordered Triangular Factorization," *Proceedings of the IEEE*, vol. 55, no. 11, pp. 1801–1809, 1967 | Why the order of elimination decides the speed | 7 |
| W. F. Tinney and C. E. Hart, "Power Flow Solution by Newton's Method," *IEEE Transactions on Power Apparatus and Systems*, vol. PAS-86, no. 11, pp. 1449–1460, 1967 | The method of the power flow solver | 8 |
| E. O. Schweitzer and J. Roberts, "Distance Relay Element Design," 1992, revised 1993. [Manufacturer's copy](https://cdn.selinc.com/assets/Literature/Publications/Technical%20Papers/6010_DistanceRelay_Web.pdf) | How a digital relay turns voltages and currents into a zone | 11 |
| J. Roberts and A. Guzmán, "Directional Element Design and Evaluation," revised 2006 | Which quantities tell forward from reverse | 10, 11 |

## Standards and guides

| Document | Subject | Chapters |
| --- | --- | --- |
| IEEE C37.112-2018 | Inverse-time characteristics equations for overcurrent relays. The constants of the IEEE curves come from here. | 10 |
| IEC 60255-151 | The IEC curves for overcurrent relays | 10 |
| IEEE C37.113 | Guide for protective relay applications to transmission lines. A 2025 edition replaces the one from 2015. | 10 to 12 |
| IEEE C37.010-2016 | Application guide for high-voltage circuit breakers: X/R and the direct current part | 9 |
| IEEE C57.109-2018 | How long a transformer withstands a fault that passes through it | 12 |
| ICEA P-32-382 | Short circuit characteristics of insulated cables | 12 |
| IEEE 2800-2022 | Inverter-based resources connected to transmission systems | 9 |
| IEEE C37.111 and IEC 60255-24 | COMTRADE, the file format for recorded waveforms | 14 |
| NERC PRC-023 | Transmission relay loadability: relays must not limit the load of a line | 12 |
| NERC PRC-027 | Coordination of protection systems for performance during faults | 12 |

The NERC standards are free to read at [nerc.com](https://www.nerc.com). IEEE, IEC, and ICEA sell theirs, and many libraries have access.

## File formats

The manuals of PSS/E are sold with the program. Vail's reader follows open-source programs that read the same files:

| Source | What it helped with | Chapters |
| --- | --- | --- |
| MATPOWER, [psse_parse.m](https://github.com/MATPOWER/matpower/blob/master/lib/psse_parse.m) and [psse_convert_xfmr.m](https://github.com/MATPOWER/matpower/blob/master/lib/psse_convert_xfmr.m) | Sections of raw data, and the units of transformers | 14 |
| [PowerFlowData.jl](https://github.com/nickrobinson251/PowerFlowData.jl) | The fields of each record in raw data, by version | 14 |
| [surge-io](https://docs.rs/crate/surge-io/0.1.3/source/src/psse/seq_impl.rs) | The records of sequence data | 14 |

## Test systems

The IEEE 14-bus system in **File > Open Sample** is a public test case that the literature uses widely, so you can compare its power flow with published values. The 6-bus system was made for Vail. Its data are realistic, and they
don't describe a real place.

The tests of the power flow also use the IEEE systems with 39, 118, and 300 buses. The data are those of
[MATPOWER](https://matpower.org), taken from the [DCOPF](https://github.com/abodh/DCOPF) repository. They have no data for faults.
