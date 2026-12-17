from cmath import rect
from math import cos, radians, sin

import vail
from kit import AMBER, BLUE, GREEN, INK, RED, SOFT, VIOLET, Figure

study = vail.sample("6-bus")
relay, line = study.relays["RG1_SUBA_L1"], study.lines["LINE_2_3_CKT1"]
Z1 = complex(0.012, 0.08) * 190.44


def plane(f, x, y, size, r, low):
    """A square R-X plane: r is the range of R, low the lowest X, with the same scale both ways."""
    span = r[1] - r[0]
    ticks = [v for v in range(-40, 41, 5) if r[0] <= v <= r[1]]
    ups = [v for v in range(-40, 41, 5) if low <= v <= low + span]
    ax = f.axes(x, y, size, size, r, (low, low + span), "R, primary Ω", "", ticks, ups)
    f.line(ax.at(r[0], 0), ax.at(r[1], 0), color=SOFT, width=1.2)
    f.line(ax.at(0, low), ax.at(0, low + span), color=SOFT, width=1.2)
    f.text(*(lambda p: (p[0] + 6, p[1] + 10))(ax.at(0, low + span)), "X", 11, SOFT, "start")
    return ax


def area(f, ax, points, color, opacity=0.1, width=2.0, dash=""):
    path = "M" + " L".join("%.1f %.1f" % ax.at(z.real, z.imag) for z in points) + " Z"
    f.path(path, color, width, dash, fill=color, opacity=opacity)


def mho(reach, behind=0.0, angle=81.47):
    center = rect((reach - behind) / 2, radians(angle))
    return [center + rect((reach + behind) / 2, radians(a)) for a in range(0, 360, 3)]


def cross(f, at, color=RED):
    x, y = at
    f.line((x - 5, y - 5), (x + 5, y + 5), color=color, width=2.4)
    f.line((x - 5, y + 5), (x + 5, y - 5), color=color, width=2.4)


# The ground loop
f = Figure(670, 250)
f.text(335, 14, "Phase A, from the relay to the fault", 12, bold=True)
f.impedance((80, 70), (250, 70), "m Z_1, for all of I_a")
f.impedance((250, 70), (430, 70), "m (Z_0 − Z_1), for I_0 only")
f.line((430, 70), (500, 70))
f.impedance((500, 70), (500, 180), "R_F")
f.line((80, 180), (500, 180))
f.ground(500, 180)
f.ground(80, 180)
f.dot(80, 70)
f.arrow((80, 168), (80, 82), color=BLUE, width=2)
f.text(70, 125, "V_a", 13, BLUE, "end", bold=True)
f.arrow((95, 92), (150, 92), color=GREEN, width=2)
f.text(122, 107, "I_a", 12, GREEN, bold=True)
f.arrow((300, 92), (355, 92), color=GREEN, width=2)
f.text(328, 107, "I_0", 12, GREEN, bold=True)
f.arrow((520, 92), (520, 106), color=RED, width=2)
f.text(530, 99, "I_F, from both ends", 11.5, RED, "start", bold=True)
f.text(335, 222, "The relay divides V_a by I_a + 3k_0 I_0. Without R_F, the result is m Z_1.", 11.5, SOFT)
f.save("11-ground-loop")

# Mho: the decision
f = Figure(670, 350)
ax = plane(f, 40, 16, 290, (-10, 19), -5)
for reach, color, name in ((12.324, BLUE, "Z1"), (19.256, AMBER, "Z2")):
    area(f, ax, mho(reach), color)
f.line(ax.at(0, 0), ax.at(Z1.real, Z1.imag), width=3.5)
f.text(*ax.at(-3, 6), "Z1", 12, BLUE, bold=True)
f.text(*ax.at(-4.5, 14), "Z2", 12, AMBER, bold=True)
for z, text in ((complex(1.142, 7.613), "50%"), (complex(1.939, 12.933), "85%"), (complex(12.520, 7.586), "50%, 10 Ω")):
    cross(f, ax.at(z.real, z.imag))
    x, y = ax.at(z.real, z.imag)
    f.text(x + 9 if z.real < 10 else x - 7, y if z.real < 10 else y - 14, text, 10.5, RED, "start")
f.text(500, 14, "Two ways to write the same test", 12, bold=True)
cx, cy, r = 500, 160, 108
tip = (cx + r * cos(radians(81.47)), cy - r * sin(radians(81.47)))
base = (cx - r * cos(radians(81.47)), cy + r * sin(radians(81.47)))
f.circle(cx, cy, r, BLUE, 2, "#e8f0fe", opacity=0.6)
f.line(base, tip, color=INK, width=1.5)
p = (cx + 52, cy - 28)
f.arrow(base, p, color=RED, width=2)
f.arrow(p, tip, color=GREEN, width=2)
f.line((cx, cy), p, color=SOFT, width=1.2, dash="4 3")
f.dot(cx, cy, INK, 3.5)
f.text(cx - 8, cy, "Z_C", 12, INK, "end")
f.text(tip[0], tip[1] - 12, "Z_R", 12, INK, bold=True)
f.text(base[0], base[1] + 14, "relay", 11, SOFT)
f.text(cx + 34, cy + 52, "Z", 13, RED, "start", bold=True)
f.text(cx + 48, cy - 62, "Z_R − Z", 11, GREEN, "start", bold=True)
f.text(500, 310, "Inside: the angle between Z and Z_R − Z is under 90°,\nand Z is closer to Z_C than the radius.", 11, SOFT)
f.save("11-mho")

# Quadrilateral
f = Figure(670, 330)
ax = plane(f, 60, 16, 270, (-10, 20), -8)
trial = study.copy()
zone = trial.relays["RG1_SUBA_L1"].zones["Z1G"]
for key, value in {"shape": "quadrilateral", "quad_r_right_ohms": 14, "quad_r_left_ohms": 6, "quad_tilt_deg": -5}.items():
    setattr(zone, key, value)
area(f, ax, zone.outline(), BLUE)
f.line(ax.at(0, 0), ax.at(Z1.real, Z1.imag), width=3.5)
for a, b, number in (((2.5, 12.1), (4, 14.2), "1"), ((14, 6), (16, 6), "2"), ((-6, 7), (-8, 7), "3"), ((-3, 0.45), (-4.5, -3), "4"), ((9, 0), (10.5, -3.5), "5")):
    f.line(ax.at(*a), ax.at(*b), color=SOFT, width=1)
    x, y = ax.at(*b)
    f.circle(x, y, 9, BLUE, 1.3, "#fff")
    f.text(x, y, number, 11, BLUE, bold=True)
for i, (number, title, text) in enumerate((("1", "Top: Reach and Tilt of the top", "X ≤ reach + R tan(tilt). The reach is on the X axis."), ("2", "R, right", "R ≤ right. The line is vertical."),
                                   ("3", "R, left", "R ≥ −left. The line is vertical."), ("4", "Directional line", "At a right angle to the Angle of the zone."), ("5", "Bottom", "X ≥ −Reach behind, which is 0 here."))):
    f.circle(372, 40 + i * 62, 10, BLUE, 1.3, "#fff")
    f.text(372, 40 + i * 62, number, 11, BLUE, bold=True)
    f.text(392, 34 + i * 62, title, 12, INK, "start", bold=True)
    f.text(392, 51 + i * 62, text, 10.5, SOFT, "start")
f.save("11-quad")

# Load encroachment
f = Figure(670, 320)
for x, how in ((40, "blinders"), (375, "area")):
    ax = plane(f, x, 30, 250, (-14, 16), -6)
    trial = study.copy()
    zone = trial.relays["RG1_SUBA_L1"].zones["Z2P"]
    zone.load_encroachment_enabled, zone.load_blocking = True, how
    if how == "blinders":
        zone.blinder_right_ohms, zone.blinder_left_ohms = 6, 5
    else:
        zone.min_load_impedance_ohms, zone.max_load_angle_deg = 8, 40
    area(f, ax, zone.outline(whole=True), AMBER, 0.03, 1.2, "4 3")
    area(f, ax, zone.outline(), AMBER, 0.2)
    for limit in zone.load_limits():
        shown = [(a + (b - a) * i / 400) for a, b in zip(limit, limit[1:]) for i in range(401)]
        ax.plot([(z.real, z.imag) for z in shown], VIOLET, 1.6, "8 3 2 3")
    f.line(ax.at(0, 0), ax.at(Z1.real, Z1.imag), width=3.5)
    f.text(x + 125, 14, "Blinders: 6 Ω right, 5 Ω left" if how == "blinders" else "Load area: above 8 Ω, up to 40°", 12, bold=True)
f.save("11-load")

# Trajectories
f = Figure(670, 340)
ax = plane(f, 40, 14, 290, (-8, 32), -6)
for reach, color in ((12.324, BLUE), (19.256, AMBER)):
    area(f, ax, mho(reach), color, 0.08, 1.6)
f.line(ax.at(0, 0), ax.at(Z1.real, Z1.imag), width=3.5)
for ohms, color in ((5, GREEN), (10, RED)):
    fault = study.fault(line.point(50), "1LG", r_ohm=ohms)
    for piece in relay.zones["Z2G"]._trajectory(fault):
        ax.plot([(z.real, z.imag) for _, z in piece], color, 2.2)
        for percent, z in piece:
            if percent % 10 == 0 and ax.xs[0] <= z.real <= ax.xs[1] and z.imag <= ax.ys[1]:
                f.dot(*ax.at(z.real, z.imag), color, 2.8)
                if percent in ((10, 50, 80, 90) if ohms == 10 else (10, 50, 80)):
                    x, y = ax.at(z.real, z.imag)
                    if ohms == 10:
                        f.text(x + 7, y + (0 if percent == 10 else 9), f"{percent:.0f}%", 10, color, "start")
                    else:
                        f.text(x - 6, y - 5, f"{percent:.0f}%", 10, color, "end")
f.text(500, 20, "1LG faults along line 1, seen from SUBA", 12, bold=True)
for i, (color, text) in enumerate(((INK, "line 1, and a fault without resistance"), (GREEN, "5 Ω at the fault"), (RED, "10 Ω at the fault"), (BLUE, "Z1G"), (AMBER, "Z2G"))):
    f.line((372, 52 + 24 * i), (396, 52 + 24 * i), color=color, width=3)
    f.text(406, 52 + 24 * i, text, 11, INK, "start")
f.text(372, 190, "A dot marks every 10% of the line.\nThe farther the fault is from this relay,\nthe larger the share of the fault current that\ncomes from the other end, and the larger\nthe same resistance looks.", 11, SOFT, "start")
f.save("11-trajectory")

# Infeed
f = Figure(670, 220)
f.line((60, 90), (590, 90))
f.source(45, 90)
f.bus(100, 90, 60, "SUBA")
f.bus(360, 90, 110, "SUBB")
f.breaker(122, 90, size=12)
f.text(122, 116, "RG1", 11, BLUE, bold=True)
f.impedance((130, 90), (350, 90), "Z_{L1} = 15.41 Ω")
f.impedance((370, 90), (530, 90), "Z_F = 3.37 Ω")
f.fault(530, 90)
f.arrow((142, 110), (190, 110), color=GREEN, width=2)
f.text(200, 110, "803 A", 11.5, GREEN, "start", bold=True)
f.arrow((400, 110), (448, 110), color=RED, width=2)
f.text(458, 110, "3,218 A", 11.5, RED, "start", bold=True)
f.arrow((300, 160), (350, 132), color=AMBER, width=2)
f.text(290, 168, "from line 2 and the\n230 kV system: 2,414 A", 11, AMBER, "end")
f.text(335, 206, "The relay divides by its own 803 A, but 3,218 A makes the voltage drop in Z_F. So Z_F looks four times as large.", 11, SOFT)
f.save("11-infeed")

# POTT
f = Figure(670, 300)
for x, name, title in ((20, "RG3_SUBA_L2", "Fault at 85% of the line"), (450, "RG4_SUBB_L2", "Fault at 15% of the line")):
    f.group(x, 10, 200, 280, name)
    f.text(x + 100, 44, title, 10.5, SOFT)
f.box(40, 60, 160, 44, "Z2G picks up", "at 0 s", AMBER)
f.box(470, 60, 160, 44, "Z1G and Z2G pick up", "at 0 s", BLUE)
f.arrow((468, 82), (202, 160), color=GREEN, width=2)
f.arrow((202, 82), (468, 160), color=GREEN, width=2)
f.text(335, 52, "Permission to trip", 11.5, GREEN, bold=True)
f.text(335, 69, "channel delay 16 ms", 10.5, SOFT)
for x in (40, 470):
    f.box(x, 140, 160, 44, "POTT_TRIP", "Z2 or 67 here, and permission", GREEN)
    f.arrow((x + 80, 106), (x + 80, 138))
    f.arrow((x + 80, 186), (x + 80, 216))
f.box(40, 218, 160, 56, "Trips in 0.016 s", "by POTT_TRIP", RED)
f.box(470, 218, 160, 56, "Trips in 0 s", "Z1G is faster than the scheme", RED)
f.save("11-pott")

# Alpha plane
f = Figure(670, 330)
cx, cy, u = 190, 165, 21


def sector(inner, outer, half):
    a, b = radians(180 - half), radians(180 + half)
    q = lambda r, t: f"{cx + r * cos(t):.1f} {cy - r * sin(t):.1f}"
    return f"M{q(outer, a)} A{outer} {outer} 0 {int(half > 90)} 0 {q(outer, b)} L{q(inner, b)} A{inner} {inner} 0 {int(half > 90)} 1 {q(inner, a)} Z"


f.path(sector(u / 6, 6 * u, 97.5), AMBER, 1.8, fill="#fef3e0")
f.line((20, cy), (360, cy), color=SOFT, width=1)
f.line((cx, 15), (cx, 315), color=SOFT, width=1)
f.text(340, cy + 13, "real part", 10.5, SOFT)
f.text(cx + 6, 22, "imaginary part", 10.5, SOFT, "start")
f.text(118, 105, "restrains", 12, AMBER, bold=True)
f.text(275, 105, "trips", 12, GREEN, bold=True)
f.dot(cx - 0.993 * u, cy, BLUE, 5)
f.dot(cx + 0.976 * u, cy, RED, 5)
for r, name in ((1, "1"), (6, "6")):
    f.line((cx + r * u, cy - 4), (cx + r * u, cy + 4), color=SOFT, width=1)
    f.text(cx + r * u, cy + 13, name, 10, SOFT)
f.text(400, 60, "Ratio of the far current to the near current", 12, INK, "start", bold=True)
f.dot(408, 92, BLUE, 5)
f.text(422, 92, "1LG at bus 3, outside the line: 0.993 at −180°", 11, INK, "start")
f.dot(408, 118, RED, 5)
f.text(422, 118, "1LG at 50% of the line: 0.976 at 0.3°", 11, INK, "start")
f.text(400, 160, "The area goes from a ratio of 1/6 to 6, and 97.5°\nto each side of 180°, with the starting settings.", 11, SOFT, "start")
f.save("11-alpha")

# Stepped event
f = Figure(670, 250)
x = lambda t: 110 + 1250 * t
f.line((110, 205), (640, 205), color=SOFT, width=1.2)
for t in (0, 0.05, 0.1, 0.2, 0.3, 0.35):
    f.line((x(t), 201), (x(t), 209), color=SOFT, width=1)
    f.text(x(t), 220, f"{t:g}", 10, SOFT)
f.text(375, 238, "Seconds after the fault starts", 11, SOFT)
for y, name in ((50, "SUBB end"), (110, "SUBA end"), (165, "Network")):
    f.text(100, y, name, 11, INK, "end", bold=True)


def bar(y, a, b, text, color, fill):
    f.add(f'<rect x="{x(a):.1f}" y="{y - 13}" width="{x(b) - x(a):.1f}" height="26" rx="3" fill="{fill}" stroke="{color}"/>')
    f.text((x(a) + x(b)) / 2, y, text, 10.5, INK)


bar(50, 0, 0.05, "breaker", RED, "#fce8e6")
f.text(x(0) + 2, 24, "Z1G trips at 0", 10.5, BLUE, "start")
f.text(x(0.05) + 8, 50, "open", 10.5, SOFT, "start")
bar(110, 0, 0.3, "Z2G waits 0.3 s, counted from the start of the fault", AMBER, "#fef3e0")
bar(110, 0.3, 0.35, "breaker", RED, "#fce8e6")
bar(165, 0, 0.05, "fault 1", SOFT, "#f1f3f4")
bar(165, 0.05, 0.35, "fault 2: solved again with the breaker at SUBB open", SOFT, "#f1f3f4")
f.line((x(0.05), 30), (x(0.05), 200), color=SOFT, width=1, dash="4 4")
f.line((x(0.35), 30), (x(0.35), 200), color=SOFT, width=1, dash="4 4")
f.text(x(0.35), 22, "cleared", 10.5, GREEN, bold=True)
f.save("11-stepped")
