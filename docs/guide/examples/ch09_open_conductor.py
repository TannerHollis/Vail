"""Chapter 9: open conductors in the middle of line 1, by hand and from Vail."""

from math import sqrt

import vail

study = vail.sample("6-bus")
line = study.lines["LINE_2_3_CKT1"]
IBASE = 100e3 / (sqrt(3) * 138)

# The current in the middle of the line before: what enters at bus 2, less the charging of the first half.
flow = study.power_flow()
volts = flow.buses[2].voltage
power = flow.branches[line].ends_mva[0] / 100
before = (power / volts).conjugate() - volts * 1j * line.b1_pu / 2
print(f"Before: {abs(before) * IBASE:.1f} A in each phase")

print("\nOpen        by hand     Vail   3I0 by hand     Vail")
for type in ("1OPEN-A", "2OPEN-BC"):
    fault = study.fault(line.point(50), type, inverters=False)
    z1, z2, z0 = fault.z1_pu, fault.z2_pu, fault.z0_pu
    if type[0] == "1":
        z = z0 * z1 + z1 * z2 + z2 * z0
        i0 = -before * z1 * z2 / z
        a = complex(-0.5, sqrt(3) / 2)
        v = before * z1 * z0 * z2 / z  # across the opening, the same in every sequence
        i1, i2 = before - v / z1, -v / z2
        largest = max(abs(i0 + a**2 * i1 + a * i2), abs(i0 + a * i1 + a**2 * i2))
    else:
        i0 = before * z1 / (z0 + z1 + z2)
        largest = 3 * abs(i0)
    ground = 3 * abs(i0) * IBASE
    print(f"{type:10} {largest * IBASE:7.1f} A {fault.amps:6.1f} A {ground:11.1f} A {abs(fault.current.residual):6.1f} A")

print("\nWith the inverter, and what line 2 takes over")
for type in ("1OPEN-A", "2OPEN-BC"):
    fault = study.fault(line.point(50), type)
    other = fault.branches[study.lines["LINE_2_3_CKT2"]].start
    amps = "  ".join(f"{p.upper()} {abs(getattr(other, p)):5.1f}" for p in "abc")
    print(f"{type:10} {fault.amps:6.1f} A   line 2: {amps}  3I0 {abs(other.residual):5.1f}")
