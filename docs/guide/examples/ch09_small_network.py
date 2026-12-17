"""Chapter 9: a source, a transformer, and a line, solved by hand one sequence at a time."""

from cmath import phase, rect
from math import degrees, radians, sqrt

import vail

A = rect(1, radians(120))
IBASE = {230: 100e3 / (sqrt(3) * 230), 69: 100e3 / (sqrt(3) * 69)}


def build(primary: str) -> vail.Study:
    """230 kV source, transformer to 69 kV, and a 69 kV line to a bus called END."""
    study = vail.new()
    hv = study.buses.add(230, name="HV")
    lv = study.buses.add(69, name="LV")
    end = study.buses.add(69, name="END")
    study.generators.add(hv, name="SOURCE", xd_sub_pu=0.05, x2_pu=0.05, x0_pu=0.04)
    study.transformers.add(hv, lv, name="T1", r1_pu=0, x1_pu=0.10, r0_pu=0, x0_pu=0.10,
                           conn_primary=primary, conn_secondary="wye-grounded")
    study.lines.add(lv, end, name="L1", r1_pu=0, x1_pu=0.10, r2_pu=0, x2_pu=0.10, r0_pu=0, x0_pu=0.30)
    return study


def phases(i0: complex, i1: complex, i2: complex) -> list[complex]:
    return [i0 + i1 + i2, i0 + A**2 * i1 + A * i2, i0 + A * i1 + A**2 * i2]


def by_hand(e: complex, z1: complex, z2: complex, z0: complex) -> dict[str, tuple[complex, complex, complex]]:
    """Sequence currents (zero, positive, negative) of each bolted fault."""
    one = e / (z0 + z1 + z2)
    two = e / (z1 + z2 * z0 / (z2 + z0))
    return {"3LG": (0, e / z1, 0), "LL": (0, e / (z1 + z2), -e / (z1 + z2)), "1LG": (one, one, one),
            "2LG": (-two * z2 / (z2 + z0), two, -two * z0 / (z2 + z0))}


def polar(i: complex) -> str:
    return f"{abs(i):6.1f} A at {degrees(phase(i)):6.1f}" if abs(i) > 1e-6 else "   0.0 A           "


for primary, z0, shift in (("wye-grounded", 0.44j, 0), ("delta-leading", 0.40j, -30)):
    study = build(primary)
    print(f"{primary} to wye-grounded: Z1 = Z2 = j0.25, Z0 = {z0:.2f}")
    for type, i in by_hand(rect(1, radians(shift)), 0.25j, 0.25j, z0).items():
        fault = study.fault("END", type)
        hand = max(map(abs, phases(*i)))
        print(f"  {type}: {hand:.4f} pu = {hand * IBASE[69]:6.1f} A by hand, {fault.amps:6.1f} A from Vail")

# The current on the delta side for the 1LG fault: each sequence turns its own way, and there is no zero sequence.
i = by_hand(rect(1, radians(-30)), 0.25j, 0.25j, 0.40j)["1LG"]
hand = [x * IBASE[230] for x in phases(0, i[1] * rect(1, radians(30)), i[2] * rect(1, radians(-30)))]
fault = study.fault("END", "1LG")
seen = fault.branches["T1"].start
print("\n1LG at END, current into the delta")
for name, h, v in zip("ABC", hand, (seen.a, seen.b, seen.c)):
    print(f"  {name}: {polar(h)} by hand, {polar(v)} from Vail")
print(f"Neutral of T1: {fault.neutrals[0].amps:.1f} A, ground current of the fault: {fault.ground_amps:.1f} A")

rf = 5 / (69**2 / 100)
hand = 3 / abs(0.90j + 3 * rf)
print(f"\nWith 5 ohm: Rf = {rf:.5f} pu, {hand * IBASE[69]:.1f} A by hand, {study.fault('END', '1LG', r_ohm=5).amps:.1f} A from Vail")
