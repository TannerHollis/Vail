"""Chapter 9: a 1LG fault in the middle of line 1, and the current that its first end carries."""

from cmath import phase, rect
from math import degrees, radians, sqrt

import vail

study = vail.sample("6-bus")
line = study.lines["LINE_2_3_CKT1"]
IBASE = 100e3 / (sqrt(3) * 138)
A = rect(1, radians(120))


def par(*z: complex) -> complex:
    return 1 / sum(1 / x for x in z)


# In each sequence: the impedance to ground behind bus 2, behind bus 3, of the two lines together, and of line 1.
capacitor = 1 / 0.25j
arm = (0.0015 + 0.045j) / 2
networks = {
    "Z0": (0.002 + 0.065j, par(capacitor, arm + par(0.003 + 0.12j, arm + 0.024 + 0.22j)), 0.027 + 0.19j, 0.036 + 0.24j),
    "Z1": (0.004 + 0.185j, par(capacitor, 0.011 + 0.21j), 0.006 + 0.04j, 0.012 + 0.08j),
    "Z2": (0.002 + 0.185j, par(capacitor, 0.0095 + 0.21j), 0.006 + 0.04j, 0.012 + 0.08j),
}
alpha, beta = 0.5, 0.5
fault = study.fault(line.point(100 * alpha), "1LG", inverters=False)

thevenin, share = {}, {}
for name, (a, b, pair, own) in networks.items():
    total = a + b + pair
    z22, z33, z23 = a * (b + pair) / total, b * (a + pair) / total, a * b / total
    thevenin[name] = beta**2 * z22 + 2 * alpha * beta * z23 + alpha**2 * z33 + alpha * beta * own
    share[name] = beta + (alpha * b - beta * a) / total / 2
print("At 50% of line 1      by hand              Vail         share of bus 2")
for name, seen in (("Z1", fault.z1_pu), ("Z2", fault.z2_pu), ("Z0", fault.z0_pu)):
    z, s = thevenin[name], share[name]
    print(f"  {name}     {z.real:.5f}+j{z.imag:.5f}   {seen.real:.5f}+j{seen.imag:.5f}   {s.real:.4f}{s.imag:+.4f}j")

i = IBASE / sum(thevenin.values())
print(f"\nFault current: {3 * abs(i):.1f} A by hand, {fault.amps:.1f} A from Vail")

i0, i1, i2 = (i * share[name] for name in ("Z0", "Z1", "Z2"))
hand = {"I0": i0, "I1": i1, "I2": i2, "A": i0 + i1 + i2, "B": i0 + A**2 * i1 + A * i2, "C": i0 + A * i1 + A**2 * i2, "3I0": 3 * i0}
end = fault.branches[line].start
vail_ = {"I0": end.zero, "I1": end.positive, "I2": end.negative, "A": end.a, "B": end.b, "C": end.c, "3I0": end.residual}
print("\nInto line 1 at bus 2       by hand                  Vail")
for name in hand:
    h, v = hand[name], vail_[name]
    print(f"  {name:4}         {abs(h):7.1f} A at {degrees(phase(h)):6.1f}    {abs(v):7.1f} A at {degrees(phase(v)):6.1f}")
other = fault.branches[line].end
print(f"Phase A from both ends: {abs(end.a + other.a):.1f} A")

print("\n1LG on line 1                    amps   Z1 (pu)            Z0 (pu)")
for place in (line.point(50), line.point(99.9), line.open_end("to"), line.open_end("from")):
    f = study.fault(place, "1LG", inverters=False)
    print(f"  {str(place)[15:]:28} {f.amps:7.1f}   {f.z1_pu:.4f}   {f.z0_pu:.4f}")
