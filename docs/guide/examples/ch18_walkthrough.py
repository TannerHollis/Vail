"""Chapter 18: one relay, checked from the load current to its backup, by hand and with Vail."""

import cmath
import math

import numpy as np

import vail

study = vail.sample("6-bus")
line = study.lines["LINE_2_3_CKT1"]
relay = "RG1_SUBA_L1"
backup = "RG4_SUBB_L2"


def show(name, by_hand, from_vail, unit=""):
    print(f"{name:<38}{by_hand:>12.4f}{from_vail:>12.4f}  {unit}")


def row(fault, name, element):
    """The response of one relay element to a fault."""
    return next(r for r in fault.relay_table() if r["relay"] == name and r["element"] == element)


def very_inverse(multiple, dial):
    return dial * (19.61 / (multiple**2 - 1) + 0.491)


# Step 1: bases at 138 kV
z_base = 138**2 / 100
i_base = 100e3 / (math.sqrt(3) * 138)
print(f"Bases: {z_base:.2f} ohm, {i_base:.2f} A")
print(f"\n{'':<38}{'by hand':>12}{'Vail':>12}")

# Step 2: the network as a matrix, without load and without inverters
links = [(2, 1, 0.002 + 0.065j), (4, 3, 0.0015 + 0.05j), (2, 3, 0.012 + 0.08j), (2, 3, 0.012 + 0.08j),
         (4, 5, 0.008 + 0.06j), (6, 3, 0.005 + 0.035j)]
y1 = np.zeros((6, 6), complex)
for a, b, z in links:
    for i, j, sign in ((a, a, 1), (b, b, 1), (a, b, -1), (b, a, -1)):
        y1[i - 1, j - 1] += sign / z
for a, b, charging in ((2, 3, 0.02), (2, 3, 0.02), (4, 5, 0.04), (6, 3, 0.008)):
    y1[a - 1, a - 1] += 0.5j * charging
    y1[b - 1, b - 1] += 0.5j * charging
g1, g5 = study.generators["UNIT_1"], study.generators["NORTH_GEN"]
y1[0, 0] += 1 / complex(g1.ra_pu, g1.xd_sub_pu)
y1[4, 4] += 1 / complex(g5.ra_pu, g5.xd_sub_pu)
y1[2, 2] += 0.25j  # the capacitor, 25 Mvar
z1 = np.linalg.inv(y1)

m, zl = 0.30, 0.012 + 0.08j
z22, z23, z33 = z1[1, 1], z1[1, 2], z1[2, 2]
zff = (1 - m) ** 2 * z22 + m**2 * z33 + 2 * m * (1 - m) * z23 + m * (1 - m) * zl
fault = study.fault(line.point(30), "3LG", inverters=False)
full = study.fault(line.point(30), "3LG")
print(f"  Z22 = {z22:.6f}, Z23 = {z23:.6f}, Z33 = {z33:.6f}")
show("Impedance at the fault, R", zff.real, fault.z1_pu.real, "pu")
show("Impedance at the fault, X", zff.imag, fault.z1_pu.imag, "pu")
show("Three-phase fault current", i_base / abs(zff), fault.amps, "A")
print(f"  With the inverter: {full.amps:.1f} A")

# Step 3: what the relay sees
z2f = (1 - m) * z22 + m * z23
v2 = 1 - z2f / zff
i_relay = v2 / (m * zl)
p, z = row(fault, relay, "67P"), row(fault, relay, "Z1P")
print(f"  Voltage at bus 2 = {abs(v2):.5f} pu")
show("Current at the relay", abs(i_relay) * i_base, p["amps"], "A")
show("Impedance at the relay", abs(v2 / i_relay) * z_base, z["ohms"], "ohm")
show("Angle of it", math.degrees(cmath.phase(v2 / i_relay)), z["ohms_angle_deg"], "deg")
multiple = abs(i_relay) * i_base / 800
show("67P, multiple of pickup", multiple, p["multiple"])
show("67P, time", very_inverse(multiple, 1.5), p["time_sec"], "s")
p = row(full, relay, "67P")
print(f"  With the inverter: {p['amps']:.1f} A, {p['time_sec']:.3f} s, {row(full, relay, 'Z1P')['ohms']:.4f} ohm")

# Step 4: the backup at the far end of the parallel line
close_in = study.fault(line.point(10), "3LG", inverters=False)
print("\nFault at 10% of the line, what operates")
for name in (relay, backup):
    for r in close_in.relay_table():
        if r["relay"] == name and r["element"] in ("Z1P", "Z2P", "67P"):
            ohms = f"{r['ohms']:8.2f} ohm" if r["ohms"] else f"{r['amps']:8.1f} A  "
            print(f"  {name:<12} {r['element']:<4} {ohms}  {r['time_sec']:.3f} s")
m = 0.10
zff = (1 - m) ** 2 * z22 + m**2 * z33 + 2 * m * (1 - m) * z23 + m * (1 - m) * zl
v2 = 1 - ((1 - m) * z22 + m * z23) / zff
v3 = 1 - ((1 - m) * z23 + m * z33) / zff
i_backup = (v3 - v2) / zl
print(f"  By hand: V2 = {abs(v2):.5f}, V3 = {abs(v3):.5f}, backup measures {abs(v3 / i_backup) * z_base:.2f} ohm, {abs(i_backup) * i_base:.1f} A")

for percent in (1, 4, 6, 7, 10, 20):
    zone = study.fault(line.point(percent), "3LG").relays[backup]["Z2P"]
    print(f"  Fault at {percent:>2}%: the backup measures {abs(zone.ohms):.2f} ohm, zone 2 {'operates' if zone.operates else 'does not operate'}")

# Step 5: load
flow = study.power_flow()
mva = abs(flow.branches[line].ends_mva[0])
load_amps = mva / flow.buses[2].v_pu * i_base / 100
print(f"\nLoad in the line: {mva:.1f} MVA, {load_amps:.0f} A, pickup 800 A is {800 / load_amps:.1f} times that")

# Step 6: a smaller time dial for the ground element of the backup
pair = study.pairs[relay, backup]
element = study.relays[backup].overcurrent["67N"]
last = line.open_end("to")
before = study.fault(last, "1LG")
t1, t2 = (row(before, name, "67N")["time_sec"] for name in (relay, backup))
print(f"\n1LG at the far end, breaker there open: {t1:.3f} s and {t2:.3f} s, margin {t2 - t1:.3f} s")
print(f"Smallest dial for 0.300 s: 1.2 * ({t1:.3f} + 0.300) / {t2:.3f} = {1.2 * (t1 + 0.3) / t2:.3f}")
for dial in (0.6, 0.8):
    element.time_dial = dial
    after = study.fault(last, "1LG")
    slower = row(after, backup, "67N")["time_sec"]
    worst = [r for r in pair.find_worst() if r.check == ("67N", "67N") and r.type.startswith("1LG") and not r.outages]
    print(f"Dial {dial}: by hand {dial / 1.2 * t2:.3f} s, Vail {slower:.3f} s, worst margin with nothing out {worst[0].margin_sec:.3f} s, {worst[0].result}")
