"""Chapter 11: distance elements. Works out reaches, loops, decisions, and differential currents by hand, next to what Vail has."""

from cmath import phase, rect
from math import cos, degrees, radians

import vail

study = vail.sample("6-bus")
near, far, parallel = study.relays["RG1_SUBA_L1"], study.relays["RG2_SUBB_L1"], study.relays["RG3_SUBA_L2"]
line = study.lines["LINE_2_3_CKT1"]
Z_BASE = 138**2 / 100


def polar(z: complex) -> str:
    return f"{abs(z):.3f} at {degrees(phase(z)):.2f} deg"


def rect_text(z: complex) -> str:
    return f"{z.real:.3f}{z.imag:+.3f}j"


z1 = complex(line.r1_pu, line.x1_pu) * Z_BASE
z0 = complex(line.r0_pu, line.x0_pu) * Z_BASE
zm = complex(0.018, 0.140) * Z_BASE
to_secondary = (800 / 5) / (138000 / 115)
print(f"Line 1: Z1 = {rect_text(z1)} = {polar(z1)} ohm, k0 = {rect_text((z0 - z1) / (3 * z1))}")
for name, share in (("Z1P", 0.80), ("Z2P", 1.25)):
    reach = share * abs(z1)
    print(f"  {name}: {reach:.3f} ohm primary (Vail {near.zones[name].reach_ohms:.3f}), {reach * to_secondary:.4f} ohm secondary")

k0, k0m = near.zones["Z1G"].k0_factor, zm / (3 * z1)


def ground_loop(fault, with_parallel: bool = True) -> complex:
    here, beside = fault.relays[near], fault.relays[parallel]
    current = here.current.a + 3 * k0 * here.current.zero
    if with_parallel:
        current += 3 * k0m * beside.current.zero
    return 1000 * here.voltage.a / current


fault = study.fault(line.point(50), "1LG")
here = fault.relays[near]
print("\nAG loop, 1LG at 50%")
print(f"  Va {polar(here.voltage.a * 1000)} V, Ia {polar(here.current.a)} A")
print(f"  I0 {polar(here.current.zero)} A, I0 of line 2 {polar(fault.relays[parallel].current.zero)} A")
print(f"  half the line {rect_text(z1 / 2)}, by hand {rect_text(ground_loop(fault))}, Vail {rect_text(here['Z1G'].ohms)}")
pair = study.fault(line.point(30), "LL-AB").relays[near]
by_hand = 1000 * (pair.voltage.a - pair.voltage.b) / (pair.current.a - pair.current.b)
print("AB loop, LL at 30%")
print(f"  Vab {polar(1000 * (pair.voltage.a - pair.voltage.b))} V, Ia - Ib {polar(pair.current.a - pair.current.b)} A")
print(f"  30% of the line {rect_text(0.3 * z1)}, by hand {rect_text(by_hand)}, Vail {rect_text(pair['Z1P'].ohms)}")

print("\nMho decision: distance to the center against the radius")
for percent, ohms in ((50, 0), (85, 0), (50, 10)):
    fault = study.fault(line.point(percent), "1LG", r_ohm=ohms)
    z = ground_loop(fault)
    for name, reach in (("Z1G", 0.8 * abs(z1)), ("Z2G", 1.25 * abs(z1))):
        away = abs(z - rect(reach / 2, radians(81.47)))
        print(f"  {percent}%, {ohms:2} ohm, {name}: {rect_text(z):>14}  {away:6.3f} {'<=' if away <= reach / 2 else '> '} {reach / 2:.3f}"
              f"  Vail operates: {fault.relays[near][name].operates}")

weak = study.fault(line.point(50), "1LG").relays[near]
before, during = 138 / 3**0.5, abs(weak.voltage.a)
print(f"  Memory, 50%: {before:.2f} kV before and {during:.2f} kV during the fault move the Z1G circle back"
      f" {0.5 * 0.15 * 0.8 * abs(z1) * (1 - during / before):.3f} ohm")

fault = study.fault(line.point(50), "1LG", r_ohm=10)
here = fault.relays[near]
measured_by = here.current.a + 3 * k0 * here.current.zero + 3 * k0m * fault.relays[parallel].current.zero
extra = 10 * fault.current.a / measured_by
print(f"\n10 ohm at 50%: If {polar(fault.current.a)} A, loop current {polar(measured_by)} A")
print(f"  10 ohm looks like {rect_text(extra)}, total {rect_text(z1 / 2 + extra)}, Vail {rect_text(here['Z1G'].ohms)}")

fault = study.fault("SUBB_138", "1LG")
print("\nMutual coupling, 1LG at bus 3")
print(f"  without k0m {polar(ground_loop(fault, False))}, with it {polar(ground_loop(fault))}, line {polar(z1)} ohm")

tie = study.lines["SOLAR_TIE_6_3"]
fault = study.fault(tie.point(50), "3LG")
here, beyond = fault.relays[near], fault.branches[tie].end
z_tie = complex(tie.r1_pu, tie.x1_pu) * Z_BASE / 2
share = beyond.a / here.current.a
print("\nInfeed, 3LG at 50% of the solar tie")
print(f"  relay {abs(here.current.a):.1f} A, into the tie at bus 3 {abs(beyond.a):.1f} A, ratio {polar(share)}")
print(f"  true {polar(z1 + z_tie)}, by hand {polar(z1 + share * z_tie)}, Vail {polar(here['Z2P'].ohms)} ohm")

reach = 1.25 * abs(z1)
chord = reach * cos(radians(81.47 - 30))
solar = study.copy()
relay = solar.relays.add("SOLAR_TIE_6_3", "from", name="SOLAR")
relay.overcurrent.add("51P", ct_primary_amps=800, pickup_sec_amps=5)
seen = solar.fault(solar.lines["SOLAR_TIE_6_3"].point(50), "3LG").relays[relay]
rated = 75000 / (3**0.5 * 138)
print("\nRelay at the inverter, 3LG at 50% of the solar tie")
print(f"  limit 1.2 x {rated:.1f} = {1.2 * rated:.1f} A by hand, {seen.current.highest:.1f} A from Vail, {seen['51P'].multiple:.2f} times an 800 A pickup")

print(f"\nZone 2 toward a load at 30 deg: {chord:.2f} ohm, which is {138**2 / chord:.0f} MVA at 138 kV")

open_far = study.copy()
open_far.lines["LINE_2_3_CKT1"].breaker_to_closed = (False, False, False)
print("\n1LG at 85% of line 1, breaker by breaker")
for text, model in (("all closed ", study), ("SUBB opened", open_far)):
    result = model.fault(model.lines["LINE_2_3_CKT1"].point(85), "1LG")
    says = [f"{r.name} {r.fastest} {r.time_sec:.3f} s" for r in result.relays if r.name.endswith("L1") and r.operates]
    print(f"  {text}: {', '.join(says)}")
pilot = study.fault(study.lines["LINE_2_3_CKT2"].point(85), "1LG")
print("Same place on line 2, with POTT: " + ", ".join(f"{r.name} {r.fastest} {r.time_sec:.3f} s" for r in pilot.relays if r.name.endswith("L2")))

print("\nDifferential, phase A of line 1")
trial = study.copy()
ends = [trial.relays["RG1_SUBA_L1"], trial.relays["RG2_SUBB_L1"]]
for end, other in (ends, ends[::-1]):
    end.differential.add("87L", ct_primary_amps=800, pickup_diff_sec_amps=1, remote_relay=other)
for text, at in (("1LG at 50%", trial.lines["LINE_2_3_CKT1"].point(50)), ("1LG at bus 3", 3)):
    result = trial.fault(at, "1LG")
    a, b = (result.relays[end].current.a / 160 for end in ends)
    print(f"  {text:13} {abs(a):.2f} A and {abs(b):.2f} A, difference {abs(a + b):.2f} A, ratio {polar(b / a)}, trips: {result.relays[ends[0]]['87L'].operates}")
