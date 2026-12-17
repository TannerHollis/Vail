"""Figures of chapter 9. Needs the vail module, because three of them plot what it computes."""

from math import cos, exp, log, pi, sin, sqrt

import vail
from kit import AMBER, BLUE, GREEN, INK, LINE, RED, SOFT, TEAL, VIOLET, Figure

# --- Superposition

f = Figure(680, 205)
for x, title in ((0, "During the fault"), (236, "Before the fault"), (472, "Change caused by the fault")):
    f.text(x + 104, 12, title, 12, bold=True)
for x in (222, 458):
    f.text(x, 80, "=" if x == 222 else "+", 20, SOFT, bold=True)
for x, kind in ((0, 0), (236, 1), (472, 2)):
    if kind == 2:
        f.line((x + 25, 80), (x + 25, 150))
        f.text(x + 34, 118, "source\nat zero", 10.5, SOFT, "start")
    else:
        f.line((x + 25, 80), (x + 25, 102))
        f.source(x + 25, 115)
        f.line((x + 25, 128), (x + 25, 150))
        f.text(x + 45, 115, "E", 12, anchor="start", italic=True)
    f.ground(x + 25, 150)
    f.impedance((x + 25, 80), (x + 135, 80), "Z_1", BLUE)
    f.bus(x + 135, 80, 44)
    if kind == 0:
        f.line((x + 135, 92), (x + 172, 92), (x + 172, 150), color=RED)
        f.ground(x + 172, 150, RED)
        f.arrow((x + 172, 100), (x + 172, 132), color=RED)
        f.text(x + 180, 118, "I_f", 12, RED, "start")
        f.text(x + 135, 47, "V = 0", 11.5)
    elif kind == 1:
        f.text(x + 135, 47, "V_{pre}", 11.5)
        f.text(x + 168, 92, "I = 0", 11.5, SOFT)
    else:
        f.line((x + 135, 92), (x + 172, 92), (x + 172, 108), color=RED)
        f.source(x + 172, 121, color=RED)
        f.line((x + 172, 134), (x + 172, 150), color=RED)
        f.ground(x + 172, 150, RED)
        f.text(x + 156, 121, "-V_{pre}", 11.5, RED, "end")
        f.text(x + 135, 47, "-Z_1 I_f", 11.5)
f.text(340, 188, "The middle circuit is the power flow. Only the right one has to be solved for each fault.", 11, SOFT)
f.save("09-superposition")

# --- Connections of the sequence networks

f = Figure(680, 386)
NAMES = {1: ("Positive", "E, Z_1", BLUE), 2: ("Negative", "Z_2", AMBER), 0: ("Zero", "Z_0", GREEN)}


def network(x, y, seq):
    name, what, color = NAMES[seq]
    f.box(x, y, 92, 54, name, what, color)
    return (x + 92, y + 12), (x + 92, y + 42)


def current(x, y, label):
    f.arrow((x, y), (x + 22, y), color=RED)
    f.text(x + 12, y - 9, label, 10.5, RED)


f.text(90, 14, "3LG", 13, bold=True)
t, b = network(14, 34, 1)
f.line(t, (150, t[1])); f.line(b, (150, b[1]))
f.line((150, t[1]), (172, t[1]), (172, t[1])); f.line((150, b[1]), (172, b[1]))
f.impedance((172, t[1]), (172, b[1]), "", RED, body=18)
f.text(184, 61, "Z_f", 11.5, RED, "start")
current(116, t[1], "I_1")
f.text(14, 108, "The other two networks\ncarry nothing.", 10.5, SOFT, "start")

f.text(90, 164, "LL", 13, bold=True)
t, b = network(14, 184, 1)
t2, b2 = network(14, 264, 2)
f.line(t, (178, t[1])); f.impedance((178, t[1]), (178, t2[1]), "", RED)
f.text(188, 236, "Z_f", 11.5, RED, "start")
f.line((178, t2[1]), t2)
f.line(b, (142, b[1]), (142, b2[1]), b2)
current(114, t[1], "I_1")
f.text(14, 340, "I_2 = -I_1 and I_0 = 0", 11, SOFT, "start")

f.line((222, 10), (222, 376), color=LINE, width=1)
f.text(330, 14, "1LG", 13, bold=True)
ends = [network(246, y, s) for y, s in ((34, 1), (128, 2), (222, 0))]
for (_, low), (high, _) in zip(ends, ends[1:]):
    f.line(low, (358, low[1]), (358, high[1]), high)
f.line(ends[0][0], (404, ends[0][0][1]))
f.impedance((404, ends[0][0][1]), (404, ends[2][1][1]), "", RED)
f.text(414, 155, "3Z_f", 11.5, RED, "start")
f.line((404, ends[2][1][1]), ends[2][1])
current(352, ends[0][0][1], "I_1")
f.text(246, 310, "One loop, so\nI_0 = I_1 = I_2", 11, SOFT, "start")

f.line((446, 10), (446, 376), color=LINE, width=1)
f.text(560, 14, "2LG", 13, bold=True)
ends = [network(466, y, s) for y, s in ((34, 1), (128, 2), (222, 0))]
for k, (high, low) in enumerate(ends):
    if k == 2:
        f.line(high, (598, high[1]))
        f.impedance((598, high[1]), (652, high[1]), "", RED, body=26)
        f.text(625, high[1] - 15, "3Z_f", 11.5, RED)
    else:
        f.line(high, (652, high[1]))
    f.line(low, (592, low[1]))
f.line((652, ends[0][0][1]), (652, ends[2][0][1]))
f.line((592, ends[0][1][1]), (592, ends[2][1][1]))
for k in range(3):
    f.dot(652, ends[k][0][1]); f.dot(592, ends[k][1][1])
for k, s in enumerate("120"):
    if s != "0":
        current(608, ends[k][0][1], f"I_{s}")
f.text(466, 310, "All side by side, so\nI_0 + I_1 + I_2 = 0", 11, SOFT, "start")
f.save("09-connections")

# --- The small network in each sequence

f = Figure(680, 330)
for y, title, color in ((48, "Positive and negative", BLUE), (158, "Zero, wye-grounded to wye-grounded", GREEN), (268, "Zero, delta to wye-grounded", GREEN)):
    f.text(14, y - 38, title, 11.5, color, "start", bold=True)
    zero = y > 60
    f.ground(40, y + 26); f.line((40, y + 26), (40, y))
    f.impedance((40, y), (170, y), "j0.04" if zero else "j0.05", color)
    f.bus(170, y, 34, color=color); f.text(170, y + 28, "HV", 11, SOFT)
    if y > 200:
        f.line((206, y), (206, y + 26)); f.ground(206, y + 26)
        f.impedance((206, y), (330, y), "j0.10", color)
        f.text(187, y - 14, "open", 10, RED)
    else:
        f.impedance((170, y), (330, y), "j0.10", color)
    f.bus(330, y, 34, color=color); f.text(330, y + 28, "LV", 11, SOFT)
    f.impedance((330, y), (490, y), "j0.30" if zero else "j0.10", color)
    f.bus(490, y, 34, color=color); f.text(490, y + 28, "END", 11, SOFT)
    f.fault(496, y - 4)
    f.text(530, y, {48: "Z_1 = Z_2 = j0.25", 158: "Z_0 = j0.44", 268: "Z_0 = j0.40"}[y], 13, anchor="start", bold=True)
f.text(105, 72, "source", 10, SOFT); f.text(250, 72, "T1", 10, SOFT); f.text(410, 72, "L1", 10, SOFT)
f.save("09-small-network")

# --- Currents in the windings of a delta-wye transformer

f = Figure(660, 236)
ys = {"A": 50, "B": 110, "C": 170}
f.text(150, 14, "230 kV side, delta", 12, bold=True); f.text(480, 14, "69 kV side, wye-grounded", 12, bold=True)
for p, y in ys.items():
    on = p != "B"
    f.line((46, y), (290, y), color=RED if on else INK, width=2.2 if on else 1.5)
    f.text(32, y, p, 13, bold=True)
f.arrow((60, 50), (112, 50), color=RED, width=2.2); f.text(92, 37, "483.1 A", 11, RED)
f.arrow((112, 170), (60, 170), color=RED, width=2.2); f.text(92, 185, "483.1 A", 11, RED)
f.text(92, 97, "0 A", 11, SOFT)
f.impedance((170, 50), (170, 110)); f.impedance((215, 110), (215, 170))
f.impedance((280, 50), (280, 170), color=RED)
f.dot(170, 50); f.dot(170, 110); f.dot(215, 110); f.dot(215, 170); f.dot(280, 50, RED); f.dot(280, 170, RED)
f.line((330, 30), (330, 195), color=SOFT, width=1, dash="4 4")
for p, y in ys.items():
    on = p == "A"
    f.impedance((385, y), (600, y), color=RED if on else INK)
    f.text(614, y, p.lower(), 13, bold=True)
f.line((385, 50), (385, 200), color=RED, width=2.2); f.line((385, 110), (385, 110)); f.ground(385, 200, RED)
f.arrow((540, 50), (590, 50), color=RED, width=2.2); f.text(560, 37, "2,789.1 A", 11, RED)
f.arrow((385, 196), (385, 182), color=RED); f.text(396, 196, "2,789.1 A up the neutral", 11, RED, "start")
f.text(330, 226, "Turns: 230 / (69 / √3) = 5.774, and 2,789.1 / 5.774 = 483.1", 11, SOFT)
f.save("09-delta-currents")

# --- What simulate_fault does

f = Figure(680, 452)
f.box(20, 12, 300, 44, "Copy the network, place the fault", "add a bus if the fault is on a line")
f.box(20, 80, 300, 44, "Build Y_1, Y_2, Y_0 and factorize them", "build_shortcircuit_ybus, SparseLUSolver")
f.box(20, 148, 300, 44, "Solve for one column of Z_1, Z_2, Z_0", "1 pu into the faulted bus, nothing elsewhere")
f.box(20, 216, 300, 44, "Fault currents in each sequence", "solve_fault_currents", VIOLET)
f.box(20, 284, 300, 44, "Voltages at every bus, each sequence", "before the fault, minus column times current", VIOLET)
f.box(20, 388, 300, 50, "Currents in branches, sources, and neutrals", "compute_branch_contributions")
for y in (56, 124, 192, 260):
    f.arrow((170, y), (170, y + 24))
f.arrow((170, 328), (170, 388)); f.text(180, 358, "no inverters, or their currents have settled", 10.5, SOFT, "start")
f.box(440, 250, 220, 56, "Currents of the inverters", "from the voltage at their own bus", AMBER)
f.arrow((320, 306), (380, 306), (380, 278), (440, 278))
f.box(440, 148, 220, 44, "Shift in voltage from these", "two more solves", AMBER)
f.arrow((550, 250), (550, 192)); f.arrow((440, 170), (380, 170), (380, 238), (320, 238))
f.text(550, 326, "at most 200 passes", 10.5, SOFT)
f.box(440, 12, 220, 112, "Inputs", "network\nplace, type, and impedance\nflat or power flow voltages\ninverters on or off", SOFT)
f.arrow((440, 34), (320, 34))
f.save("09-solver-flow")

# --- The sample network, reduced to bus 3

f = Figure(680, 396)


def chain(y, parts, color):
    """Impedances in a row from ground at the left, between buses."""
    f.ground(26, y + 22); f.line((26, y + 22), (26, y))
    x = 26
    for label, width, bus in parts:
        f.impedance((x, y), (x + width, y), label, color)
        x += width
        if bus:
            f.bus(x, y, 30, color=color); f.text(x, y + 26, bus, 10.5, SOFT)


f.text(14, 12, "Positive sequence", 12.5, BLUE, "start", bold=True)
chain(58, (("0.002+j0.12", 110, "1"), ("0.002+j0.065", 110, "2"), ("0.006+j0.04", 110, "")), BLUE)
f.bus(356, 58, 46, "3", RED)
for x1, x2, label, bus in ((356, 456, "0.0015+j0.05", "4"), (456, 556, "0.008+j0.06", "5"), (556, 646, "0.0015+j0.1", "")):
    f.impedance((x1, 58), (x2, 58), label, BLUE)
    if bus:
        f.bus(x2, 58, 30, color=BLUE); f.text(x2, 84, bus, 10.5, SOFT)
f.line((646, 58), (646, 80)); f.ground(646, 80)
f.line((356, 70), (374, 70), (374, 84)); f.impedance((374, 84), (374, 128), "-j4, the capacitor", BLUE, body=24); f.ground(374, 128)
for x, t in ((81, "UNIT_1"), (191, "GSU_T1"), (301, "both lines"), (406, "AUTO_T2"), (506, "LINE_4_5_230"), (601, "NORTH_GEN")):
    f.text(x, 28, t, 10, SOFT)

f.text(14, 168, "Zero sequence", 12.5, GREEN, "start", bold=True)
y = 222
f.ground(136, y + 22); f.line((136, y + 22), (136, y))
f.impedance((136, y), (246, y), "0.002+j0.065", GREEN); f.bus(246, y, 30, color=GREEN); f.text(246, y + 26, "2", 10.5, SOFT)
f.impedance((246, y), (356, y), "0.027+j0.19", GREEN)
f.bus(356, y, 46, "3", RED)
f.impedance((356, y), (464, y), "0.00075+j0.0225", GREEN); f.dot(464, y, GREEN)
f.impedance((464, y), (552, y), "", GREEN); f.text(508, y + 18, "0.00075+j0.0225", 10.5, GREEN)
f.bus(552, y, 30, color=GREEN); f.text(552, y - 24, "4", 10.5, SOFT)
f.impedance((552, y), (646, y), "0.024+j0.22", GREEN); f.line((646, y), (646, y + 22)); f.ground(646, y + 22)
f.line((464, y), (464, y + 26)); f.impedance((464, y + 26), (464, y + 82), "0.003+j0.12, buried delta", GREEN, body=30); f.ground(464, y + 82)
f.line((356, y + 14), (374, y + 14), (374, y + 26)); f.impedance((374, y + 26), (374, y + 82), "-j4", GREEN, body=24, below=True); f.ground(374, y + 82)
for x, t in ((191, "GSU_T1, its delta"), (301, "both, coupled"), (606, "line and NORTH_GEN")):
    f.text(x, y - 34, t, 10, SOFT)
f.box(20, 336, 200, 46, "By hand", "Z_1 = 0.00557 + j0.11165", BLUE)
f.box(240, 336, 200, 46, "By hand", "Z_2 = 0.00466 + j0.11165", AMBER)
f.box(460, 336, 200, 46, "By hand", "Z_0 = 0.00501 + j0.07474", GREEN)
f.save("09-reduction")

# --- A fault along a line

f = Figure(680, 250)
f.text(14, 12, "The study", 12, anchor="start", bold=True)
f.text(14, 132, "What the solver works on", 12, anchor="start", bold=True)
for y in (50, 176):
    f.bus(80, y + 16, 66); f.bus(600, y + 16, 66)
    f.text(50, y + 16, "2", 12); f.text(630, y + 16, "3", 12)
f.impedance((80, 50), (600, 50), "line 1: Z", BLUE)
f.impedance((80, 84), (600, 84), "line 2", INK, below=True)
f.arrow((386, 54), (386, 80), both=True); f.text(394, 67, "Z_m", 11, SOFT, "start")
f.fault(288, 48)
f.impedance((80, 176), (288, 176), "line 1: αZ", BLUE); f.impedance((288, 176), (600, 176), "SEG2: (1-α)Z", BLUE)
f.bus(288, 176, 30, color=RED); f.text(288, 153, "virtual bus 990001", 11, RED)
f.line((288, 190), (288, 196), color=RED)
f.impedance((80, 222), (600, 222), "line 2", INK, below=True)
f.arrow((184, 184), (184, 218), both=True); f.text(192, 201, "αZ_m", 11, SOFT, "start")
f.arrow((444, 184), (444, 218), both=True); f.text(452, 201, "(1-α)Z_m", 11, SOFT, "start")
f.save("09-line-split")

# --- Currents in the sample network

study = vail.sample("6-bus")
fault = study.fault(3, "1LG")
i = {name: fault.branches[name] for name in ("LINE_2_3_CKT1", "LINE_4_5_230", "SOLAR_TIE_6_3", "GSU_T1", "AUTO_T2")}


def amps(p):
    return f"{abs(p.a):,.0f} A\n{abs(p.residual):,.0f} A"


f = Figure(680, 300)
f.bus(70, 90, 70, "1"); f.bus(190, 90, 90, "2"); f.bus(390, 90, 110, color=RED); f.text(378, 28, "3", 11); f.bus(520, 90, 80, "4"); f.bus(640, 90, 70, "5")
f.source(30, 90); f.line((43, 90), (70, 90))
f.line((70, 90), (112, 90)); f.transformer(130, 90); f.line((148, 90), (190, 90))
f.line((190, 70), (390, 70)); f.line((190, 110), (390, 110))
f.line((390, 90), (437, 90)); f.transformer(455, 90); f.line((473, 90), (520, 90)); f.line((520, 90), (640, 90))
f.line((390, 130), (390, 142), color=RED, width=4.5); f.line((390, 138), (420, 138), (420, 218)); f.bus(420, 220, 70, flat=True); f.text(466, 220, "6", 11)
f.line((420, 220), (420, 248)); f.source(420, 261, "")
f.text(440, 261, "inverter", 10.5, SOFT, "start"); f.text(30, 113, "UNIT_1", 10, SOFT); f.text(640, 136, "NORTH_GEN", 10, SOFT)


def flow(x1, x2, y, p, up=True):
    f.arrow((x1, y), (x2, y), color=RED, width=2)
    f.text((x1 + x2) / 2, y - 27 if up else y + 14, amps(p), 10.5)


flow(82, 108, 90, i["GSU_T1"].end * -1.0, False); flow(152, 182, 90, i["GSU_T1"].start * -1.0, False)
flow(202, 240, 70, i["LINE_2_3_CKT1"].start); flow(340, 380, 70, i["LINE_2_3_CKT1"].end)
flow(202, 240, 110, i["LINE_2_3_CKT1"].start, False); flow(340, 380, 110, i["LINE_2_3_CKT1"].end, False)
flow(432, 402, 90, i["AUTO_T2"].end, False); flow(510, 478, 90, i["AUTO_T2"].start, False); flow(628, 590, 90, i["LINE_4_5_230"].end, False)
f.arrow((420, 206), (420, 168), color=RED, width=2); f.text(430, 182, amps(i["SOLAR_TIE_6_3"].start), 10.5, anchor="start")
f.fault(392, 34); f.text(404, 14, f"{fault.amps:,.1f} A", 12.5, RED, "start", bold=True)
f.text(20, 204, "Upper number: phase A.\nLower number: 3I_0.\nArrows point the way phase A flows to the fault.", 11, SOFT, "start")
f.save("09-currents")

# --- Along line 1

line = study.lines["LINE_2_3_CKT1"]
percents = [0.5, *range(2, 100, 2), 99.5]
f = Figure(680, 290)
for x, title in ((58, "Total fault current"), (402, "Phase A into each end, 1LG")):
    f.text(x + 125, 12, title, 12, bold=True)
left = f.axes(58, 28, 250, 200, (0, 100), (2500, 5000), "percent of line 1, from bus 2", "amps", [0, 25, 50, 75, 100], [2500, 3000, 3500, 4000, 4500, 5000])
right = f.axes(402, 28, 250, 200, (0, 100), (0, 5000), "percent of line 1, from bus 2", "amps", [0, 25, 50, 75, 100], [0, 1000, 2000, 3000, 4000, 5000])
for k, (type, color) in enumerate((("3LG", BLUE), ("LL", TEAL), ("2LG", AMBER), ("1LG", RED))):
    faults = [study.fault(line.point(p), type, inverters=False) for p in percents]
    left.plot([(p, q.amps) for p, q in zip(percents, faults)], color)
    f.line((80 + 60 * k, 276), (98 + 60 * k, 276), color=color, width=2.5); f.text(102 + 60 * k, 276, type, 10.5, SOFT, "start")
    if type == "1LG":
        right.plot([(p, abs(q.branches[line].start.a)) for p, q in zip(percents, faults)], VIOLET)
        right.plot([(p, abs(q.branches[line].end.a)) for p, q in zip(percents, faults)], GREEN)
f.line((430, 276), (448, 276), color=VIOLET, width=2.5); f.text(452, 276, "at bus 2", 10.5, SOFT, "start")
f.line((530, 276), (548, 276), color=GREEN, width=2.5); f.text(552, 276, "at bus 3", 10.5, SOFT, "start")
f.save("09-sweep")

# --- Inverters

f = Figure(680, 290)
f.text(165, 12, "Reactive current of PV_BESS_1", 12, bold=True); f.text(527, 12, "Fault current after each pass", 12, bold=True)
a = f.axes(58, 28, 230, 200, (0, 1), (0, 1.4), "voltage in that sequence, per unit", "current, per unit of its rating", [0, 0.2, 0.4, 0.6, 0.8, 1], [0, 0.4, 0.8, 1.2])
a.plot([(0, 1.2), (0.3, 1.2), (0.9, 0), (1, 0)], BLUE, 2.5); a.plot([(0, 0), (0.3, 0.6), (1, 0.6)], AMBER, 2.5)
f.text(*a.at(0.62, 0.95), "I_1, from V_1", 11, BLUE, "start"); f.text(*a.at(0.68, 0.69), "I_2, from V_2", 11, AMBER, "start")
b = f.axes(412, 28, 240, 200, (1, 40), (3200, 4800), "pass", "amps", [1, 10, 20, 30, 40], [3200, 3600, 4000, 4400, 4800])
BASE = 100e3 / (sqrt(3) * 138)
z1, z2, z0, tie = 0.00557 + 0.11165j, 0.00466 + 0.11165j, 0.00501 + 0.07474j, 0.005 + 0.035j
for ground, held, color in ((False, False, SOFT), (True, False, RED), (False, True, BLUE)):
    j1 = j2 = 0j
    points = []
    for n in range(1, 41):
        i1 = (1 + z1 * j1 + z2 * j2) / (z0 + z1 + z2) if ground else (1 + z1 * j1) / z1
        points.append((n, (3 if ground else 1) * abs(i1) * BASE))
        v1 = 1 + (z1 + tie) * j1 - z1 * i1
        v2 = (z2 + tie) * j2 - z2 * i1 if ground else 0j
        j1 = -1j * min(2 * max(0.9 - abs(v1), 0), 1.2) * 0.75 * (1 if held else v1 / abs(v1))
        j2 = 1j * min(2 * abs(v2), 0.6) * 0.75 * v2 / abs(v2) if v2 else 0j
    if color is SOFT:
        for p, q in list(zip(points, points[1:]))[::2]:
            f.line(b.at(*p), b.at(*q), color=SOFT, width=1.3)
    else:
        b.plot(points, color, 2)
f.text(*b.at(30, 4680), "1LG", 11.5, RED, bold=True); f.text(*b.at(27, 4200), "3LG, angle held", 11.5, BLUE, bold=True)
f.text(*b.at(21, 3270), "3LG without a held angle", 10.5, SOFT)
f.save("09-inverter")

# --- Direct current after a fault starts

f = Figure(680, 280)
f.text(200, 12, "Current with the most offset, X/R = 20", 12, bold=True); f.text(540, 12, "Factor against time", 12, bold=True)
a = f.axes(56, 28, 320, 200, (0, 6), (-1.5, 3), "cycles after the fault starts", "times the peak, without offset", [0, 1, 2, 3, 4, 5, 6], [-1, 0, 1, 2])
ts = [k / 60 for k in range(361)]
a.plot([(t, exp(-2 * pi * t / 20)) for t in ts], AMBER, 1.8, "5 4")
a.plot([(t, exp(-2 * pi * t / 20) - cos(2 * pi * t)) for t in ts], BLUE)
f.text(*a.at(2.2, 2.35), "offset decays with X/(2πfR)", 11, AMBER, "start")
b = f.axes(440, 28, 215, 200, (0, 6), (1, 1.8), "cycles after the fault starts", "factor", [0, 1, 2, 3, 4, 5, 6], [1, 1.2, 1.4, 1.6, 1.8])
for xr, color in ((40, RED), (20, BLUE), (8, GREEN)):
    b.plot([(t, sqrt(1 + 2 * exp(-4 * pi * t / xr))) for t in ts], color)
f.text(*b.at(2.7, 1.45), "X/R = 40", 10.5, RED, "start"); f.text(*b.at(3.5, 1.19), "20", 10.5, BLUE, "start"); f.text(*b.at(1.1, 1.06), "8", 10.5, GREEN, "start")
f.save("09-offset")
