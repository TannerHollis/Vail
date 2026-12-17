from math import cos, radians, sin

from kit import AMBER, BLUE, GREEN, INK, RED, SOFT, TEAL, VIOLET, Figure

# Where relays can be
f = Figure(670, 235)
f.line((50, 80), (190, 80))
f.source(37, 80)
f.bus(110, 80, 60, "13.8 kV")
f.transformer(208, 80, "GSU_T1", r=13)
f.line((229, 80), (560, 80))
f.bus(300, 80, 60, "SUBA")
f.bus(560, 80, 60, "SUBB")
for x, name in ((140, "1"), (262, "2"), (326, "3"), (534, "4")):
    f.breaker(x, 80, size=12)
    f.text(x, 60, name, 11, BLUE, bold=True)
f.arrow((318, 100), (362, 100), color=GREEN, width=2)
f.text(340, 115, "forward", 10.5, GREEN)
f.arrow((542, 100), (498, 100), color=GREEN, width=2)
f.text(520, 115, "forward", 10.5, GREEN)
f.arrow((132, 100), (172, 100), color=GREEN, width=2)
f.arrow((270, 100), (238, 100), color=GREEN, width=2)
f.line((216, 93), (216, 150))
f.breaker(216, 125, VIOLET, 12)
f.text(203, 125, "5", 11, VIOLET, bold=True)
f.arrow((232, 146), (232, 112), color=GREEN, width=2)
f.text(240, 135, "3I_0 up", 10.5, GREEN, "start")
f.ground(216, 150)
f.text(430, 62, "line", 11, SOFT)
for x, text in ((20, "1 and 2: at the ends of a transformer"), (250, "3 and 4: at the ends of a line"), (440, "5: in a grounded neutral")):
    f.text(x, 190, text, 11, INK, "start")
f.text(20, 212, "At an end, forward is into the branch. In a neutral, forward is up from ground.", 11, SOFT, "start")
f.save("10-places")

# How an element gets its time
f = Figure(670, 250)
row = [("Primary\ncurrent", "from the fault", SOFT), ("CT ratio", "to secondary A", BLUE), ("Quantity", "highest phase,\n3I_0, 3I_2, or I_1", BLUE),
       ("Multiple", "M = I / pickup", BLUE), ("Curve", "t = TD·(A/(M^P−1)+B)", BLUE)]
xs, w = [10, 122, 234, 356, 478], [92, 92, 102, 102, 180]
for (title, detail, color), x, width in zip(row, xs, w):
    f.box(x, 18, width, 62, title, detail, color)
for i in range(4):
    f.arrow((xs[i] + w[i] + 2, 49), (xs[i + 1] - 2, 49))
f.box(478, 112, 180, 46, "Shortest time", "never less than this", BLUE)
f.arrow((568, 82), (568, 110))
f.box(234, 112, 224, 46, "Instantaneous", "its delay, above its own pickup", AMBER)
f.arrow((285, 82), (285, 110))
f.box(356, 190, 302, 44, "The smaller of the two times", "", GREEN)
f.arrow((568, 160), (568, 188))
f.arrow((407, 160), (407, 188))
f.box(10, 112, 204, 46, "Direction", "voltage and current, forward or not", VIOLET)
f.box(10, 190, 204, 44, "Condition", "the element in Enabled by picks up", VIOLET)
f.line((216, 135), (225, 135), (225, 212), color=SOFT)
f.arrow((216, 212), (354, 212), label="both must agree")
f.save("10-chain")

# Curves
CURVES = [("C1", 0.14, 0, 0.02, TEAL), ("C3", 80, 0, 2, GREEN), ("IEEE moderately inverse", 0.0515, 0.114, 0.02, AMBER),
          ("IEEE very inverse", 19.61, 0.491, 2, BLUE), ("IEEE extremely inverse", 28.2, 0.1217, 2, VIOLET), ("U3", 3.88, 0.0963, 2, RED)]


def seconds(a, b, p, m, dial=1.0):
    return dial * (a / (m**p - 1) + b)


f = Figure(670, 360)
ax = f.axes(58, 14, 400, 300, (1, 100), (0.05, 100), "Multiple of pickup, M", "Seconds", [1, 2, 5, 10, 20, 50, 100], [0.05, 0.1, 0.2, 0.5, 1, 2, 5, 10, 20, 50, 100], True, True)
ms = [1.02 * (100 / 1.02) ** (i / 300) for i in range(301)]
for i, (name, a, b, p, color) in enumerate(CURVES):
    ax.plot([(m, seconds(a, b, p, m)) for m in ms], color)
    f.line((478, 40 + 24 * i), (502, 40 + 24 * i), color=color, width=2.5)
    f.text(510, 40 + 24 * i, name, 11, INK, "start")
f.text(478, 200, "All at time dial 1.\n\nThe IEC curves, C1 and C3,\ngo to zero for large currents.\nThe IEEE and US curves level off\nat time dial × B.", 10.5, SOFT, "start")
f.save("10-curves")

# One element, all its settings together
f = Figure(670, 330)
ax = f.axes(58, 14, 590, 264, (200, 10000), (0.01, 100), "Primary amperes", "Seconds", [200, 500, 1000, 2000, 5000, 10000], [0.01, 0.1, 1, 10, 100], True, True)
t = lambda amps: seconds(19.61, 0.491, 2, amps / 240, 1.2)
at = [240 * 1.002 * (4000 / 240.48) ** (i / 300) for i in range(301)]
ax.plot([(x, t(x)) for x in at], BLUE, 2.4)
ax.plot([(x, t(x)) for x in [4000 * (2.5) ** (i / 60) for i in range(61)]], BLUE, 1.4, "5 4")
ax.plot([(4000, t(4000)), (4000, 0.02), (9990, 0.02)], AMBER, 2.4)
x, _ = ax.at(240, 1)
f.line((x, 14), (x, 278), color=SOFT, width=1, dash="4 4")
f.text(x + 6, 262, "pickup: 1.5 A × 160 = 240 A", 10.5, SOFT, "start")
px, py = ax.at(2048.04, 0.91685)
f.line((px, py), (px, 278), color=RED, width=1, dash="3 3")
f.dot(px, py, RED, 4.5)
f.text(px + 8, py - 12, "2,048 A: 0.917 s", 11, RED, "start", bold=True)
sx, sy = ax.at(4000, 0.1)
f.text(sx + 8, sy, "instantaneous:\n25 A × 160 = 4,000 A", 10.5, AMBER, "start")
f.text(*ax.at(430, 26), "curve at time dial 1.2", 10.5, BLUE, "start")
f.save("10-composite")

# Direction, with the phasors of the worked example
f = Figure(670, 300)


def panel(cx, cy, r, title, polarizing, name, mta, current, label, scale_v, scale_i):
    line = polarizing - mta
    edge = lambda a, k=1.0: (cx + k * r * cos(radians(a)), cy - k * r * sin(radians(a)))
    a, b = edge(line + 90), edge(line - 90)
    f.path(f"M{a[0]:.1f} {a[1]:.1f} A{r} {r} 0 0 1 {b[0]:.1f} {b[1]:.1f} Z", "none", 0, fill="#e6f4ea")
    f.circle(cx, cy, r, SOFT, 1, dash="3 4")
    f.line(a, b, color=GREEN, width=1.5)
    f.line((cx, cy), edge(line), color=GREEN, width=1.5, dash="6 4")
    f.text(*edge(line, 1.13), "torque line", 10.5, GREEN)
    f.arrow((cx, cy), edge(polarizing, scale_v), color=BLUE, width=2.4)
    x, y = edge(polarizing, scale_v)
    f.text(x + 6, y - 12, name, 11.5, BLUE, "start", bold=True)
    f.arrow((cx, cy), edge(current, scale_i), color=RED, width=2.4)
    x, y = edge(current, scale_i)
    f.text(x - 8, y + 4, label, 11.5, RED, "end", bold=True)
    f.text(cx, 16, title, 12, INK, bold=True)
    f.text(*edge(line + 140, 0.62), "reverse", 10.5, SOFT)
    f.text(*edge(line + 38, 0.72), "forward", 10.5, GREEN)


panel(165, 155, 112, "67N: 3I_0 against −3V_0, torque angle 75°", 2.18, "−3V_0", 75, -86.11, "3I_0", 0.66, 0.82)
panel(500, 155, 112, "67P: I_a against j V_{bc}, torque angle 60°", 0.05, "j V_{bc}", 60, -86.33, "I_a", 0.66, 0.82)
f.save("10-direction")
