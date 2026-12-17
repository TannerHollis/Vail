"""Chapter 9: faults at bus 3 of the sample network, from a hand reduction of the three sequence networks."""

from math import sqrt

import vail

study = vail.sample("6-bus")
IBASE = 100e3 / (sqrt(3) * 138)


def par(*z: complex) -> complex:
    return 1 / sum(1 / x for x in z)


def show(z: complex) -> str:
    return f"{z.real:.5f}+j{z.imag:.5f}"


# Positive and negative sequence: two paths to a generator, and the capacitor. Line charging is left out.
capacitor = 1 / 0.25j
z1 = par(0.002 + 0.12j + 0.002 + 0.065j + (0.012 + 0.08j) / 2, 0.0015 + 0.10j + 0.008 + 0.06j + 0.0015 + 0.05j, capacitor)
z2 = par(0.12j + 0.002 + 0.065j + (0.012 + 0.08j) / 2, 0.10j + 0.008 + 0.06j + 0.0015 + 0.05j, capacitor)

# Zero sequence: the delta of GSU_T1 and the buried delta of AUTO_T2 are paths to ground.
left = 0.002 + 0.065j + ((0.036 + 0.24j) + (0.018 + 0.14j)) / 2
arm = (0.0015 + 0.045j) / 2
right = arm + par(0.003 + 0.12j, arm + 0.024 + 0.18j + 0.04j)
z0 = par(left, right, capacitor)

plain = study.fault(3, "3LG", inverters=False)
print("At bus 3            by hand              Vail")
for name, hand, seen in (("Z1", z1, plain.z1_pu), ("Z2", z2, plain.z2_pu), ("Z0", z0, plain.z0_pu)):
    print(f"  {name}     {show(hand)}   {show(seen)}")

print("\nWithout the inverter")
for type, hand in (("3LG", 1 / abs(z1)), ("1LG", 3 / abs(z0 + z1 + z2))):
    print(f"  {type}: {hand:.4f} pu = {hand * IBASE:.1f} A by hand, {study.fault(3, type, inverters=False).amps:.1f} A from Vail")

# The inverter at bus 6, behind line SOLAR_TIE_6_3. It looks at its voltage, and the voltage depends on its current.
tie, rating, limit = 0.005 + 0.035j, 0.75, 1.2
print("\n1LG with the inverter\n  pass   V1 at bus 6  V2 at bus 6    I1      I2     fault")
j1 = j2 = 0j
for n in range(1, 6):
    i = (1 + z1 * j1 + z2 * j2) / (z0 + z1 + z2)
    v1 = 1 + (z1 + tie) * j1 - z1 * i
    v2 = (z2 + tie) * j2 - z2 * i
    s1 = min(2 * max(0.9 - abs(v1), 0), limit) * rating
    s2 = min(2 * abs(v2), limit / 2) * rating
    print(f"   {n}       {abs(v1):.4f}       {abs(v2):.4f}    {abs(j1):.4f}  {abs(j2):.4f}  {3 * abs(i) * IBASE:.1f} A")
    j1, j2 = -1j * s1 * v1 / abs(v1), 1j * s2 * v2 / abs(v2)
fault = study.fault(3, "1LG")
b6, source = fault.buses[6].voltage, fault.sources["PV_BESS_1"].current
print(f"  Vail    {abs(b6.positive):.4f}       {abs(b6.negative):.4f}    {abs(source.positive) / IBASE:.4f}  "
      f"{abs(source.negative) / IBASE:.4f}  {fault.amps:.1f} A")

# Where the ground current comes back up, and Kirchhoff's current law at the faulted bus.
print("\nGround current of the fault:", f"{fault.ground_amps:.1f} A")
up = sum((n.current for n in fault.neutrals), 0j)
for n in fault.neutrals:
    print(f"  {n.name}, {n.end}: {n.amps:.1f} A")
north = fault.sources["NORTH_GEN"].current.residual
cap = -fault.buses[3].voltage.residual * 0.25j * IBASE
charging = 0j  # half of the zero-sequence charging of each line at each of its ends
for line in study.lines:
    for bus in (line.bus_from, line.bus_to):
        amps = study.base_mva * 1000 / (sqrt(3) * bus.base_kv)
        charging -= fault.buses[bus].voltage.residual * 0.5j * line.b0_pu * amps
print(f"  NORTH_GEN: {abs(north):.1f} A, capacitor: {abs(cap):.1f} A, line charging: {abs(charging):.1f} A")
print(f"  All together, as phasors: {abs(up + north + cap + charging):.1f} A")
into = [fault.branches[study.lines[1]].end, fault.branches[study.lines[2]].end, fault.branches["SOLAR_TIE_6_3"].end, fault.branches["AUTO_T2"].end]
v = fault.buses[3].voltage
missing = fault.current.a + sum(i.a for i in into) + 0.25j * (v.a - 1) * IBASE
print(f"Sum of the currents out of bus 3, phase A: {abs(missing):.4f} A")
