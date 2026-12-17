"""Chapter 5: symmetrical components, on the currents of a ground fault at bus 3."""

import cmath

import vail

a = cmath.rect(1, 2 * cmath.pi / 3)  # one third of a turn


def polar(z: complex) -> str:
    return f"{abs(z):9.2f} at {cmath.phase(z) * 180 / cmath.pi:7.2f} deg"


def sequences(ia: complex, ib: complex, ic: complex) -> tuple[complex, complex, complex]:
    return (ia + ib + ic) / 3, (ia + a * ib + a**2 * ic) / 3, (ia + a**2 * ib + a * ic) / 3


def phases(i0: complex, i1: complex, i2: complex) -> tuple[complex, complex, complex]:
    return i0 + i1 + i2, i0 + a**2 * i1 + a * i2, i0 + a * i1 + a**2 * i2


study = vail.sample("6-bus")
fault = study.fault(study.buses[3], "1LG")

line = fault.branches[study.lines[1]].start
hand = sequences(line.a, line.b, line.c)
print("Line 1 at bus 2, amperes")
for name, mine, theirs in zip(("I0", "I1", "I2"), hand, (line.zero, line.positive, line.negative)):
    print(f"  {name}  by hand {polar(mine)}   Vail {polar(theirs)}")
print(f"  residual 3I0 = {abs(line.a + line.b + line.c):.2f} A")

unit = fault.branches[study.transformers["GSU_T1"]]
high, low = unit.start, unit.end
turn = cmath.rect(138 / 13.8, -cmath.pi / 6)  # the 138 kV side leads by 30 degrees
i1 = -high.positive * turn
i2 = -high.negative * turn.conjugate()
print("\nStep-up transformer, 13.8 kV side, amperes")
for name, mine, theirs in zip(("Ia", "Ib", "Ic"), phases(0, i1, i2), (low.a, low.b, low.c)):
    print(f"  {name}  by hand {polar(mine)}   Vail {polar(theirs)}")

data = study.lines[1]
z1, z0 = complex(data.r1_pu, data.x1_pu), complex(data.r0_pu, data.x0_pu)
print(f"\nLine 1: self {(z0 + 2 * z1) / 3:.4f} pu, mutual between phases {(z0 - z1) / 3:.4f} pu")
