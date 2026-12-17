"""Figures of chapter 12, coordination."""
import math

from kit import AMBER, BLUE, GREEN, INK, LINE, RED, SOFT, TEAL, VIOLET, Figure

# --- The pair of the sample ----------------------------------------------------------------------------------------------
f = Figure(660, 250)
L, R = 190, 490
f.source(62, 120, "")
f.text(62, 92, "UNIT_1", 11)
f.line((75, 120), (101, 120))
f.transformer(115, 120, "")
f.text(118, 92, "GSU_T1", 11)
f.line((132, 120), (L, 120))
f.line((R, 120), (565, 120))
f.source(580, 120, "")
f.text(580, 92, "230 kV side", 11)
for x, name in ((L, "SUBA_138"), (R, "SUBB_138")):
    f.line((x, 45), (x, 195), width=4)
    f.text(x, 30, name, 12, bold=True)
f.line((L, 75), (R, 75), width=2)
f.line((L, 165), (R, 165), width=2)
f.text(410, 93, "LINE_2_3_CKT1", 11, SOFT)
f.text(340, 184, "LINE_2_3_CKT2", 11, SOFT)
for x, y, name, dy, color in ((L + 22, 75, "RG1_SUBA_L1", -17, BLUE), (R - 22, 75, "RG2_SUBB_L1", -17, SOFT),
                              (L + 22, 165, "RG3_SUBA_L2", 20, SOFT), (R - 22, 165, "RG4_SUBB_L2", 20, AMBER)):
    f.breaker(x, y, color=color)
    f.text(x + (12 if x < 340 else -12), y + dy, name, 11, color, "start" if x < 340 else "end", bold=color != SOFT)
f.fault(340, 75, "")
f.arrow((225, 90), (320, 90), color=BLUE, width=2)
f.text(272, 104, "primary", 11, BLUE)
f.arrow((450, 150), (235, 150), color=AMBER, width=2)
f.text(345, 138, "backup", 11, AMBER)
f.text(330, 226, "If RG1 or its breaker fails, RG4 at the far end of the parallel line stops the current that reaches the fault through SUBA.", 11, SOFT)
f.save("12-pair")

# --- The coordination time interval --------------------------------------------------------------------------------------
f = Figure(660, 205)
x0, scale, top = 130, 1000, 46
def bar(a, b, y, text, color, light=False):
    f.box(x0 + a * scale, y, (b - a) * scale, 30, "", "", color)
    f.text(x0 + (a + b) / 2 * scale, y + 15, text, 11, color)
bar(0.0, 0.10, top, "primary relay", BLUE)
bar(0.10, 0.15, top, "", GREEN)
bar(0.15, 0.40, top, "what is left for everything else", SOFT)
bar(0.0, 0.40, top + 62, "backup relay", AMBER)
f.text(x0 - 12, top + 15, "Primary side", 11.5, INK, "end")
f.text(x0 - 12, top + 77, "Backup side", 11.5, INK, "end")
f.arrow((x0 + 125, 26), (x0 + 125, top - 2), color=GREEN)
f.text(x0 + 125, 15, "breaker, 0.05 s", 11, GREEN)
for x in (0.10, 0.40):
    f.line((x0 + x * scale, top + 32), (x0 + x * scale, 178), color=SOFT, dash="4 3")
f.arrow((x0 + 101, 168), (x0 + 399, 168), color=RED, both=True)
f.text(x0 + 250, 184, "margin between the relay times, 0.3 s", 11.5, RED, bold=True)
f.line((x0, top - 6), (x0, 150), color=INK)
f.text(x0, 163, "fault", 11, SOFT)
f.save("12-interval")

# --- Where faults are tried ----------------------------------------------------------------------------------------------
f = Figure(660, 300)
xa, xb = 110, 600
def at(p):
    return xa + (xb - xa) * p / 100
rows = ((48, "1. Eleven places"), (118, "2. Edges of zones"), (188, "3. Far breaker open"), (258, "4. Around the worst"))
for y, name in rows:
    f.line((at(0), y), (at(100), y), width=2)
    f.line((at(0), y - 14), (at(0), y + 14), width=4)
    f.line((at(100), y - 14), (at(100), y + 14), width=4)
    f.text(8, y - 24, name, 11.5, INK, "start", bold=True)
for p in (1, 10, 20, 30, 40, 50, 60, 70, 80, 90, 99):
    f.dot(at(p), 48, BLUE, 4)
    if p not in (1, 99):
        f.text(at(p), 66, f"{p}%", 10, SOFT)
f.text(at(1) + 8, 66, "1%", 10, SOFT)
f.text(at(99) - 10, 66, "99%", 10, SOFT)
for p in (80, 90):
    f.dot(at(p), 118, BLUE, 4)
for p in (85, 82.5, 81.25, 80.625):
    f.dot(at(p), 118, VIOLET, 3)
f.text(at(80), 136, "80%", 10, SOFT)
f.text(at(90), 136, "90%", 10, SOFT)
f.text(at(78), 118 - 18, "Zone 1 ends between two places, so halve the gap until it is under 0.7%", 11, VIOLET, "end")
f.line((at(100) - 22, 188 - 5), (at(100) - 12, 188 - 14), width=2)
f.line((at(100) - 22, 188), (at(100) - 12, 188), color="#ffffff", width=4)
f.dot(at(100) - 24, 188, RED, 4)
f.text(at(100) - 36, 188 - 18, "fault on the line side of the open breaker", 11, RED, "end")
worst = 40
for d in (-6, -3, 3, 6):
    f.dot(at(worst + d), 258, BLUE, 4)
for d in (-2, -1, 1, 2):
    f.dot(at(worst + d), 258, GREEN, 2.6)
f.dot(at(worst), 258, RED, 4)
f.text(at(worst), 238, "two steps of 3% and two of 1% to either side", 11, GREEN)
f.text(at(0), 286, "end of the primary relay", 10.5, SOFT, "start")
f.text(at(100), 286, "far end", 10.5, SOFT, "end")
f.save("12-places")

# --- The search as a whole -----------------------------------------------------------------------------------------------
f = Figure(660, 250)
f.box(8, 30, 138, 62, "Outages", "nothing, then each item near", BLUE)
f.box(176, 30, 138, 62, "Fault types", "3LG, LL, 2LG, 1LG", BLUE)
f.box(344, 30, 138, 62, "Places", "line, edges, end open", BLUE)
f.box(512, 30, 140, 62, "Judge", "every check of the pair", VIOLET)
for x in (146, 314, 482):
    f.arrow((x, 61), (x + 30, 61))
f.arrow((582, 92), (582, 138))
f.box(432, 140, 220, 62, "Keep the worst place", "for this outage, check, and type", VIOLET)
f.arrow((432, 171), (402, 171))
f.box(222, 140, 180, 62, "Sort the outages", "worst first", GREEN)
f.arrow((222, 171), (192, 171))
f.box(8, 140, 184, 62, "Worst case", "first outage not ruled out", RED)
f.text(330, 226, "The list on screen keeps every outage tried. The study file keeps only the worst case of each check and type.", 11, SOFT)
f.save("12-search")

# --- Zero-sequence loop of the worked example ----------------------------------------------------------------------------
f = Figure(660, 290)
f.text(330, 14, "Zero sequence, reactances in per unit", 12, bold=True)
lx, rx = 170, 480
f.dot(lx, 70); f.dot(rx, 185); f.dot(lx, 185)
f.line((lx, 70), (lx, 185), width=3)
f.text(lx - 12, 62, "SUBA_138", 11.5, INK, "end", bold=True)
f.text(rx + 12, 172, "SUBB_138", 11.5, INK, "start", bold=True)
f.impedance((lx, 70), (rx, 70), "Circuit 1: 0.24", BLUE)
f.fault(rx + 2, 70, "")
f.text(rx + 20, 70, "breaker open, fault", 11, RED, "start")
f.impedance((lx, 185), (rx, 185), "Circuit 2: 0.24", AMBER, below=True)
f.impedance((lx, 185), (lx, 255), "", INK)
f.text(lx - 18, 220, "GSU_T1 0.065", 11, INK, "end")
f.ground(lx, 255)
f.impedance((rx, 185), (rx, 255), "", INK)
f.text(rx + 18, 220, "AUTO_T2 and beyond 0.103", 11, INK, "start")
f.ground(rx, 255)
f.arrow((205, 50), (262, 50), color=BLUE, width=2)
f.text(232, 37, "I_1", 12, BLUE)
f.arrow((445, 168), (388, 168), color=AMBER, width=2)
f.text(416, 156, "I_2", 12, AMBER)
f.arrow((325, 90), (325, 164), color=VIOLET, both=True, dash="4 3")
f.text(336, 128, "mutual 0.14", 11.5, VIOLET, "start")
f.save("12-zero-sequence")

# --- Infeed --------------------------------------------------------------------------------------------------------------
f = Figure(660, 235)
xa, xb, xf = 120, 350, 420
f.source(45, 95, "")
f.line((58, 95), (xa, 95))
f.text(45, 66, "behind SUBA", 11)
for x, name in ((xa, "SUBA_138"), (xb, "SUBB_138")):
    f.line((x, 55), (x, 135), width=4)
    f.text(x, 42, name, 12, bold=True)
f.line((xa, 95), (xb, 95), width=2)
f.line((xb, 95), (600, 95), width=2)
f.breaker(xa + 20, 95, color=BLUE)
f.text(xa + 24, 76, "RG1", 11.5, BLUE, "start", bold=True)
f.fault(xf, 95, "")
f.source(xb, 190, "")
f.line((xb, 135), (xb, 177))
f.text(xb - 22, 190, "230 kV side and solar", 11, INK, "end")
f.arrow((175, 110), (270, 110), color=BLUE, width=2, label="")
f.text(222, 124, "I_1", 12, BLUE)
f.arrow((xb + 12, 168), (xb + 12, 132), color=AMBER, width=2)
f.text(xb + 22, 152, "I_{in}", 12, AMBER, "start")
f.arrow((xb + 10, 78), (xf - 10, 78), color=VIOLET, width=2)
f.text(xb + 35, 62, "I_1 + I_{in}", 12, VIOLET)
f.text(235, 150, "voltage drop Z I_1", 11, SOFT)
f.text(xf + 12, 118, "voltage drop p Z (I_1 + I_{in})", 11, SOFT, "start")
f.text(525, 80, "circuit 2", 11, SOFT)
f.save("12-infeed")

# --- Time against distance -----------------------------------------------------------------------------------------------
f = Figure(670, 290)
normal1 = [(1, 0.659), (5, 0.669), (10, 0.685), (15, 0.702), (20, 0.721), (25, 0.744), (30, 0.769), (40, 0.832), (50, 0.917), (55, 0.972),
           (60, 1.038), (65, 1.12), (70, 1.223), (74, 1.327), (80, 1.537), (90, 2.181), (99, 3.736)]
normal4 = [(1, 11.316), (5, 17.921), (10, 42.254), (12.5, 93.974), (13.75, 208.23), (14.375, 489.7)]
gsu1 = [(1, 2.665), (5, 2.82), (10, 3.039), (15, 3.294), (20, 3.595), (25, 3.955), (30, 4.392), (40, 5.625), (50, 7.764), (55, 9.537),
        (60, 12.279), (65, 17.022), (70, 27.003), (74, 48.572), (77, 111.87), (78, 192.0), (79, 644.7)]
gsu4 = [(1, 2.643), (5, 2.796), (10, 3.012), (15, 3.263), (20, 3.558), (25, 3.911), (30, 4.34), (40, 5.546), (50, 7.628), (55, 9.344),
        (60, 11.983), (65, 16.502), (70, 25.841), (74, 45.269), (77, 97.0), (78, 153.1), (79, 353.7), (79.5, 1014.0)]
ticks = [0.5, 1, 2, 5, 10, 20, 50, 100, 500]
for x, title, a, b in ((58, "Everything in service", normal1, normal4), (392, "GSU_T1 out", gsu1, gsu4)):
    ax = f.axes(x, 36, 262, 190, (0, 100), (0.5, 500), "fault on circuit 1, % from SUBA", "seconds" if x < 100 else "", [0, 20, 40, 60, 80, 100], ticks, logy=True)
    ax.plot(b, AMBER, 2.4, "6 4" if x > 100 else "")
    ax.plot(a, BLUE, 2)
    f.text(x + 131, 18, title, 12, bold=True)
f.text(150, 176, "RG1 67N", 11.5, BLUE, bold=True)
f.text(120, 70, "RG4 67N", 11.5, AMBER, "start", bold=True)
f.text(500, 190, "RG1 and RG4 67N", 11.5, INK, bold=True)
f.text(500, 205, "almost the same current", 11, SOFT)
f.save("12-time-distance")

# --- Coverage ------------------------------------------------------------------------------------------------------------
f = Figure(660, 215)
x0, w = 120, 235
xm = x0 + w
rows = (("Z1P", 80.2, 0, GREEN, GREEN), ("Z2P", 91.6, 19.2, RED, GREEN), ("Z2G", 93.3, 2.5, RED, GREEN), ("67N", 79.4, 85.8, AMBER, GREEN))
f.text(x0 + w / 2, 14, "Circuit 1, its own line: the least", 11.5, INK, bold=True)
f.text(xm + w / 2, 14, "Circuit 2, the line beyond: the most", 11.5, INK, bold=True)
for i, (name, own, beyond, color, color2) in enumerate(rows):
    y = 34 + i * 40
    f.text(x0 - 12, y + 12, name, 12, INK, "end", bold=True)
    f.path(f"M{x0} {y}h{w}v24h{-w}z", LINE, 1, fill="#f3f5f8")
    f.path(f"M{xm} {y}h{w}v24h{-w}z", LINE, 1, fill="#f3f5f8")
    f.path(f"M{x0} {y}h{w * own / 100:.1f}v24h{-w * own / 100:.1f}z", color, 1, fill=color, opacity=0.75)
    if beyond:
        f.path(f"M{xm} {y}h{w * beyond / 100:.1f}v24h{-w * beyond / 100:.1f}z", TEAL, 1, fill=TEAL, opacity=0.55)
    f.text(x0 + 8, y + 12, f"{own}%", 11, "#ffffff", "start", bold=True)
    f.text(xm + (w - 8 if beyond < 50 else w * beyond / 100 - 8), y + 12, f"{beyond}%", 11, INK, "end")
f.line((x0, 26), (x0, 190), width=3)
f.line((xm, 26), (xm, 190), width=3)
f.line((xm + w, 26), (xm + w, 190), width=3)
f.text(x0, 203, "SUBA_138", 11)
f.text(xm, 203, "SUBB_138", 11)
f.text(xm + w, 203, "SUBA_138", 11)
f.save("12-coverage")

# --- Damage --------------------------------------------------------------------------------------------------------------
f = Figure(660, 330)
ax = f.axes(62, 14, 560, 262, (300, 30000), (0.01, 2000), "amperes at 138 kV", "seconds", [300, 500, 1000, 2000, 5000, 10000, 30000],
            [0.01, 0.1, 1, 10, 100, 1000], logx=True, logy=True)
curve = [(800 * m, 1.5 * (19.61 / (m * m - 1) + 0.491)) for m in [1.005 * 1.05**k for k in range(0, 74)] if 800 * m < 30000]
ax.plot(curve, BLUE, 2)
ax.plot([(14566.6 / math.sqrt(10), 10), (30000, (14566.6 / 30000) ** 2)], INK, 2.4)
ax.plot([(836.7, 1800), (1130.5, 476.3), (1130.5, 8), (2260.9, 2)], RED, 2.4)
x, y = ax.at(12000, 1.4735)
f.dot(x, y, INK, 4)
f.text(x + 10, y - 8, "12 000 A, 1.47 s", 11, INK, "start")
x, y = ax.at(4606, 10)
f.text(x - 4, y - 12, "336.4 kcmil aluminum", 11.5, INK, "start", bold=True)
x, y = ax.at(1130, 60)
f.text(x - 10, y + 40, "GSU_T1", 11.5, RED, "end", bold=True)
f.text(x - 10, y + 55, "100 MVA self-cooled", 11, RED, "end")
x, y = ax.at(6000, 0.79)
f.text(x, y + 16, "RG1 67P", 11.5, BLUE, bold=True)
f.save("12-damage")
