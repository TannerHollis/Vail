from math import cos, radians, sin

from kit import AMBER, BLUE, GREEN, INK, RED, SOFT, TEAL, VIOLET, Figure

# Kinds of buses
f = Figure(660, 178)
for x, name, where, known, found, color in ((10, "Swing", "bus 1", "V = 1.02, θ = 0", "P and Q", VIOLET), (230, "Regulated (PV)", "buses 5 and 6", "P and V", "Q and θ", GREEN),
                                            (450, "Load (PQ)", "buses 2, 3, and 4", "P and Q", "V and θ", BLUE)):
    f.box(x, 8, 200, 46, name, where, color)
    f.box(x, 66, 200, 46, known, "you give these", color, "#fff")
    f.arrow((x + 100, 112), (x + 100, 126))
    f.box(x, 127, 200, 46, found, "the solution gives these", color, "#fff")
f.save("08-buses")

# Two buses
f = Figure(660, 130)
f.source(60, 60)
f.line((73, 60), (110, 60))
f.bus(110, 60, 70, "SOURCE")
f.impedance((110, 60), (430, 60), "0.01 + j0.10")
f.bus(430, 60, 70, "END")
f.arrow((430, 60), (520, 60), color=BLUE)
f.text(530, 60, "100 MW, 50 Mvar", 12, BLUE, "start", bold=True)
f.text(110, 113, "V_1 = 1.00 ∠ 0°", 12); f.text(430, 113, "V_2 = ?  ∠ ?", 12, RED, bold=True)
f.save("08-two-buses")

# Newton's method on one unknown: 10 sin(d) = 8
f = Figure(660, 300)
a = f.axes(60, 14, 570, 240, (0, 1.2), (0, 10.5), "Angle, radians", "Power, per unit", [0, 0.2, 0.4, 0.6, 0.8, 1.0, 1.2], [0, 2, 4, 6, 8, 10])
a.plot([(d / 100, 10 * sin(d / 100)) for d in range(0, 121)], BLUE, 2.4)
a.plot([(0, 8), (1.2, 8)], GREEN, 1.8)
f.text(*(v + o for v, o in zip(a.at(0.04, 8), (0, -10))), "wanted: 8", 11, GREEN, "start", bold=True)
d = 0.0
for k, color in ((0, RED), (1, AMBER)):
    p, slope = 10 * sin(d), 10 * cos(d)
    nxt = d + (8 - p) / slope
    f.line(a.at(d, p), a.at(nxt, 8), color=color, width=1.8)
    f.line(a.at(nxt, 8), a.at(nxt, 10 * sin(nxt)), color=SOFT, dash="3 3", width=1.2)
    f.dot(*a.at(d, p), color=color, r=4)
    d = nxt
f.dot(*a.at(d, 10 * sin(d)), color=GREEN, r=4)
f.text(a.at(0.36, 4.4)[0] - 8, a.at(0.36, 4.4)[1], "first step", 11, RED, "end", bold=True)
f.text(a.at(0.81, 6.75)[0] + 8, a.at(0.81, 6.75)[1] + 4, "start of the second step", 11, AMBER, "start", bold=True)
f.text(a.at(0.53, 4.35)[0] + 10, a.at(0.53, 4.35)[1], "real curve", 11, BLUE, "start", bold=True)
f.save("08-newton")

# The loops
f = Figure(670, 440)
f.box(220, 6, 230, 40, "Start voltages and bus types", "", SOFT)
f.arrow((335, 46), (335, 74))
f.group(40, 58, 590, 372, "Tap loop, at most 40 rounds", VIOLET)
f.box(220, 76, 230, 40, "Build Y for the taps", "", VIOLET)
f.arrow((335, 116), (335, 142))
f.group(60, 126, 550, 212, "50 iterations a round", BLUE)
f.box(200, 144, 270, 40, "Power at each bus, from the voltages", "", BLUE)
f.arrow((335, 184), (335, 200))
f.box(200, 201, 270, 40, "Mismatch small enough?", "", GREEN)
f.arrow((470, 221), (490, 221), label="")
f.box(492, 199, 106, 44, "Solve, then", "correct θ and V", BLUE)
f.text(481, 209, "no", 10.5, SOFT)
f.arrow((545, 199), (545, 164), (470, 164))
f.arrow((335, 241), (335, 267))
f.text(343, 254, "yes", 10.5, SOFT, "start")
f.box(200, 268, 270, 44, "Every source within its limits?", "", AMBER)
f.arrow((200, 290), (130, 290), (130, 164), (200, 164), color=AMBER)
f.text(128, 304, "no: hold or release", 10.5, SOFT)
f.arrow((335, 312), (335, 354))
f.text(343, 327, "yes", 10.5, SOFT, "start")
f.box(200, 355, 270, 44, "Every controlled voltage in its band?", "", VIOLET)
f.arrow((200, 377), (50, 377), (50, 96), (220, 96), color=VIOLET)
f.text(128, 366, "no: one step each", 10.5, SOFT)
f.arrow((335, 399), (335, 416), (500, 416))
f.text(345, 407, "yes", 10.5, SOFT, "start")
f.text(506, 416, "Flows and losses", 12.5, INK, "start", bold=True)
f.save("08-loops")

# Convergence, as study.power_flow(max_iterations=k, flat_start=True) reports the mismatch in MW
newton = [160, 6.3319, 1.7976e-2, 1.63e-7]
fast = [160, 11.577, 0.40793, 1.7847e-2, 8.2204e-4, 3.9262e-5]
f = Figure(660, 300)
f.text(12, 134, "Largest mismatch, MW or Mvar", 11, SOFT, turn=-90)
a = f.axes(70, 14, 560, 240, (1, 6), (1e-7, 1000), "Iteration", "", [1, 2, 3, 4, 5, 6], [1e-6, 1e-4, 1e-2, 1, 100], logy=True)
a.plot([(1, 1e-4), (6, 1e-4)], RED, 1.4, "5 4")
f.text(a.at(1.06, 1e-4)[0], a.at(1, 1e-4)[1] - 9, "tolerance", 11, RED, "start", bold=True)
for points, color in ((newton, BLUE), (fast, AMBER)):
    a.plot([(i + 1, v) for i, v in enumerate(points)], color, 2.4)
    for i, v in enumerate(points):
        f.dot(*a.at(i + 1, v), color=color, r=4)
f.text(a.at(3.25, 1e-3)[0] - 14, a.at(3, 4e-4)[1], "Newton-Raphson", 11.5, BLUE, "end", bold=True)
f.text(a.at(4, 1.8e-2)[0] + 12, a.at(4, 3.5e-2)[1], "fast decoupled", 11.5, AMBER, "start", bold=True)
f.save("08-convergence")

# ZIP loads
f = Figure(660, 290)
a = f.axes(60, 14, 570, 230, (0.7, 1.1), (0.4, 1.2), "Voltage, per unit", "Share of the entered power", [0.7, 0.8, 0.9, 1.0, 1.1], [0.4, 0.6, 0.8, 1.0, 1.2])
vs = [0.7 + 0.01 * i for i in range(41)]
for g, color, dash in ((lambda v: 1, SOFT, ""), (lambda v: v, GREEN, ""), (lambda v: v * v, AMBER, ""), (lambda v: 0.2 * v * v + 0.3 * v + 0.5, BLUE, "7 4")):
    a.plot([(v, g(v)) for v in vs], color, 2.4, dash)
for v, y, text, color in ((0.71, 1.035, "constant power", SOFT), (0.71, 0.925, "bus 3: 20% Z, 30% I, 50% P", BLUE), (0.79, 0.745, "constant current", GREEN), (0.83, 0.62, "constant impedance", AMBER)):
    f.text(*a.at(v, y), text, 11, color, "start", bold=True)
f.save("08-zip")

# A tap, and a star
f = Figure(660, 190)
f.text(150, 12, "Two windings", 12, bold=True)
f.bus(30, 75, 60, "primary"); f.line((30, 75), (70, 75)); f.transformer(88, 75); f.line((106, 75), (130, 75))
f.text(88, 48, "t∠φ : 1", 11.5, VIOLET, bold=True)
f.impedance((130, 75), (270, 75), "y_{leak}"); f.bus(270, 75, 60, "secondary")
f.text(150, 140, "The transformer is an ideal one,\nwith its leakage on the secondary side.", 10.5, SOFT)
f.line((322, 10), (322, 180), color="#dadce0")
f.text(490, 12, "Three windings", 12, bold=True)
f.bus(350, 70, 50, "primary"); f.impedance((350, 70), (490, 70), "z_P"); f.impedance((490, 70), (630, 70), "z_S"); f.bus(630, 70, 50, "secondary")
f.impedance((490, 70), (490, 150), "z_T"); f.bus(490, 150, 60, flat=True)
f.text(530, 150, "tertiary", 11, INK, "start")
f.dot(490, 70, RED, 5); f.text(490, 40, "star point", 11, RED, bold=True)
f.save("08-transformers")

# The tap changer at work
volts = [0.99053, 0.99172, 0.99291, 0.99411, 0.99530]
f = Figure(660, 270)
f.text(14, 119, "Voltage at bus 3, per unit", 11, SOFT, turn=-90)
a = f.axes(70, 14, 560, 210, (0.5, 5.5), (0.988, 1.007), "Round of the tap loop", "", [1, 2, 3, 4, 5], [0.99, 0.995, 1.0, 1.005])
(x0, y0), (x1, y1) = a.at(0.5, 1.005), a.at(5.5, 0.995)
f.add(f'<rect x="{x0}" y="{y0}" width="{x1 - x0}" height="{y1 - y0}" fill="{GREEN}" fill-opacity="0.12"/>')
f.text(*a.at(0.6, 1.0035), "inside the deadband", 11, GREEN, "start", bold=True)
a.plot([(i + 1, v) for i, v in enumerate(volts)], BLUE, 2)
for i, v in enumerate(volts):
    f.dot(*a.at(i + 1, v), color=BLUE, r=4.5)
    f.text(a.at(i + 1, v)[0], a.at(i + 1, v)[1] + 15, f"tap {1 - i * 0.00625:.5f}", 10, SOFT)
f.save("08-taps")

# Result of the sample network
f = Figure(670, 270)
TOP = 10
xs = {1: 40, 2: 170, 3: 370, 4: 500, 5: 630}
for i, v, ang, kv in ((1, "1.0200", "0.00°", "13.8 kV"), (2, "1.0040", "-4.00°", "138 kV"), (3, "0.9905", "-6.48°", "138 kV"), (4, "0.9881", "-6.78°", "230 kV"), (5, "1.0100", "-4.16°", "230 kV")):
    f.bus(xs[i], 95, 80, f"{v}\n{ang}", BLUE if kv == "138 kV" else AMBER if kv == "230 kV" else GREEN)
    f.text(xs[i], TOP, f"Bus {i}", 11, bold=True)
f.line((40, 95), (86, 95), color=GREEN); f.transformer(104, 95); f.line((122, 95), (170, 95), color=BLUE)
f.line((170, 75), (370, 75), color=BLUE); f.line((170, 115), (370, 115), color=BLUE)
f.line((370, 95), (417, 95), color=BLUE); f.transformer(435, 95); f.line((453, 95), (500, 95), color=AMBER)
f.line((500, 95), (630, 95), color=AMBER)
f.line((370, 125), (350, 125), (350, 215), color=BLUE)
f.bus(350, 215, 70, "", BLUE, flat=True)
f.text(300, 206, "Bus 6", 11, INK, "end", bold=True); f.text(300, 221, "1.0000, -5.32°", 11, INK, "end")
for x, y, text, color in ((104, 122, "110.7 MW →", INK), (270, 64, "55.2 MW →", INK), (270, 126, "55.2 MW →", INK), (435, 122, "10.6 MW →", INK), (565, 84, "← 80.0 MW", INK)):
    f.text(x, y, text, 10.5, color)
f.text(342, 170, "60.0 MW ↑", 10.5, INK, "end")
f.arrow((370, 132), (405, 132), (405, 160), color=BLUE); f.text(405, 172, "158.9 + j54.6", 10.5, BLUE)
f.arrow((500, 125), (520, 125), (520, 160), color=AMBER); f.text(520, 172, "90.0 + j30.0", 10.5, AMBER)
f.arrow((630, 125), (610, 125), (610, 160), color=AMBER); f.text(610, 172, "70.0 + j20.0", 10.5, AMBER)
f.source(40, 160); f.line((40, 135), (40, 147)); f.text(40, 186, "110.7 + j25.6", 10.5, GREEN)
f.source(650, 222); f.line((630, 135), (650, 135), (650, 209), color=AMBER); f.text(630, 222, "150.0 + j45.8", 10.5, AMBER, "end")
f.source(350, 244, r=11); f.line((350, 217), (350, 233)); f.text(370, 246, "60.0 + j18.7", 10.5, BLUE, "start")
f.save("08-result")

# Voltage against load: study.power_flow(load_scale=k).buses[3].v_pu
curve = [(0.8, 0.9953), (0.9, 0.9931), (1.0, 0.9905), (1.1, 0.9877), (1.2, 0.9842), (1.3, 0.9753), (1.4, 0.9655), (1.5, 0.9547), (1.6, 0.9427), (1.7, 0.9294), (1.8, 0.9141),
         (1.9, 0.8731), (2.0, 0.82), (2.02, 0.8069), (2.04, 0.7925), (2.06, 0.7761), (2.08, 0.7571), (2.1, 0.7334), (2.11, 0.7183), (2.12, 0.6984)]
f = Figure(660, 290)
a = f.axes(60, 14, 570, 230, (0.8, 2.3), (0.65, 1.05), "Load, times the entered value", "Voltage at bus 3, per unit", [0.8, 1.0, 1.2, 1.4, 1.6, 1.8, 2.0, 2.2], [0.7, 0.8, 0.9, 1.0])
a.plot(curve, BLUE, 2.4)
for at, text, dx, dy, anchor in (((1.17, 0.9853), "the inverter reaches 35 Mvar", 0, 22, "middle"), ((1.8, 0.9141), "NORTH_GEN reaches 150 Mvar", -12, 10, "end"), ((2.12, 0.6984), "last solution, at 2.12", -12, 2, "end")):
    f.dot(*a.at(*at), color=RED, r=4.5)
    f.text(a.at(*at)[0] + dx, a.at(*at)[1] + dy, text, 11, RED, anchor, bold=True)
f.save("08-voltage")
