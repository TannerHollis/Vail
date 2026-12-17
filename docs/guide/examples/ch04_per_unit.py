"""Chapter 4: per unit. Works out each number by hand, and prints what Vail has next to it."""

from math import sqrt

import vail

study = vail.sample("6-bus")
S = study.base_mva


def base_amps(kv: float) -> float:
    return S * 1000 / (sqrt(3) * kv)


def base_ohms(kv: float) -> float:
    return kv**2 / S


print("Bases for 100 MVA")
for kv in (13.8, 138, 230):
    print(f"  {kv:6.1f} kV  {base_amps(kv):9.2f} A  {base_ohms(kv):9.4f} ohm")

line = study.lines["LINE_2_3_CKT1"]
z = complex(line.r1_pu, line.x1_pu)
print(f"\nLine 1: {z:.3f} pu = {z * base_ohms(138):.3f} ohm")

auto = study.transformers["AUTO_T2"]
print(f"\nAutotransformer, {auto.x1_pu} pu")
print(f"  seen from 230 kV: {auto.x1_pu * base_ohms(230):.3f} ohm")
print(f"  seen from 138 kV: {auto.x1_pu * base_ohms(138):.3f} ohm")
print(f"  ratio {base_ohms(230) / base_ohms(138):.4f} = (230/138)^2 = {(230 / 138) ** 2:.4f}")

unit = study.generators["UNIT_1"]
print(f"\nGenerator: {unit.xd_sub_pu} pu on {S:.0f} MVA = {unit.xd_sub_pu * unit.mva_base / S:.2f} pu on {unit.mva_base:.0f} MVA")

flow = study.power_flow()
bus = flow.buses[3]
mva = abs(complex(158.94, 54.636))
amps = mva / S / bus.v_pu * base_amps(138)
print(f"\nLoad at bus 3: {mva:.2f} MVA at {bus.v_pu:.5f} pu = {mva / S / bus.v_pu:.4f} pu = {amps:.1f} A")

fault = study.fault(study.buses[3], "1LG")
print(f"\nFault at bus 3: {fault.amps:.1f} A = {fault.amps / base_amps(138):.3f} pu")
print(f"  fault level: {sqrt(3) * 138 * fault.amps / 1000:.1f} MVA by hand, {fault.mva:.1f} MVA from Vail")
