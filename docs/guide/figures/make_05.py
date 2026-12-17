import cmath
import math

from kit import AMBER, BLUE, GREEN, INK, LINE, RED, SOFT, VIOLET, Figure

COLORS = {"a": RED, "b": BLUE, "c": GREEN}
turn = cmath.rect(1, 2 * math.pi / 3)


def star(f, x, y, values, scale, names="abc", r=62, width=2.2):
    f.circle(x, y, r, LINE, 1)
    for name, z in zip(names, values):
        if abs(z) * scale < 3:
            continue
        tip = (x + z.real * scale, y - z.imag * scale)
        f.line((x, y), (x + (tip[0] - x) * 0.93, y + (tip[1] - y) * 0.93), color=COLORS[name], width=width)
        f.head(tip, math.atan2(tip[1] - y, tip[0] - x), COLORS[name])
        out = 11 / max(abs(z) * scale, 1)
        f.text(tip[0] + (tip[0] - x) * out, tip[1] + (tip[1] - y) * out, name, 11, COLORS[name], bold=True)


f = Figure(660, 210)
for x, title, note, values in ((80, "Positive sequence", "turns a, b, c", (1, turn**2, turn)), (245, "Negative sequence", "turns a, c, b", (1, turn, turn**2)),
                               (410, "Zero sequence", "all together", (1,)), ):
    f.text(x, 14, title, 12, bold=True)
    if len(values) == 1:
        f.circle(x, 108, 62, LINE, 1)
        for dy, name in ((-9, "a"), (0, "b"), (9, "c")):
            f.arrow((x, 108 + dy), (x + 52, 108 + dy), color=COLORS[name], width=2.2)
            f.text(x + 60, 108 + dy, name, 10, COLORS[name], bold=True)
    else:
        star(f, x, 108, [v * cmath.rect(1, math.pi / 2) for v in values], 52)
    f.text(x, 188, note, 11, SOFT)
for x, sign in ((162, "+"), (327, "+"), (492, "=")):
    f.text(x, 108, sign, 22, SOFT)
f.text(575, 14, "Any three phasors", 12, bold=True)
i0, i1, i2 = cmath.rect(0.35, 0.4), cmath.rect(0.75, 1.5), cmath.rect(0.3, 2.4)
star(f, 575, 108, (i0 + i1 + i2, i0 + turn**2 * i1 + turn * i2, i0 + turn * i1 + turn**2 * i2), 52)
f.text(575, 188, "for example, fault currents", 11, SOFT)
f.save("05-three-sets")

# Positive and negative sequence through a delta-wye transformer
f = Figure(660, 265)
for x, title, angle, color in ((165, "Positive sequence", 30, BLUE), (495, "Negative sequence", -30, VIOLET)):
    f.text(x, 14, title, 12.5, bold=True)
    cx, cy, r = x, 150, 95
    f.circle(cx, cy, r, LINE, 1)
    start = 0.0
    f.arrow((cx, cy), (cx + r, cy), color=GREEN, width=2.4)
    f.text(cx + r - 4, cy + (14 if angle > 0 else -13), "13.8 kV side (delta)", 11, GREEN)
    end = math.radians(angle)
    f.arrow((cx, cy), (cx + r * math.cos(end), cy - r * math.sin(end)), color=color, width=2.4)
    f.text(cx + r * math.cos(end) - 12, cy - (r * math.sin(end) + 16 * (1 if angle > 0 else -1)), "138 kV side (wye)", 11, color)
    k = 46
    sweep = 0 if angle > 0 else 1
    f.path(f"M{cx + k} {cy} A{k} {k} 0 0 {sweep} {cx + k * math.cos(end):.1f} {cy - k * math.sin(end):.1f}", SOFT, 1.4)
    f.text(cx + 72, cy - (19 if angle > 0 else -19), "30°", 11.5, SOFT)
    f.text(cx, 258, "leads by 30°" if angle > 0 else "lags by 30°", 11.5, SOFT)
f.save("05-delta-wye")

# A ground fault on the wye side puts current in two phases on the delta side
f = Figure(660, 250)
f.text(130, 14, "Delta side: current in a and b only", 12, bold=True)
f.text(490, 14, "Wye side: current in phase A only", 12, bold=True)
ys = {"a": 60, "b": 130, "c": 200}
for name, y in ys.items():
    live = name != "c"
    f.line((30, y), (200, y), color=COLORS[name] if live else LINE, width=2.2)
    f.text(18, y, name, 12, COLORS[name], bold=True)
for (n1, n2), wind in ((("a", "b"), 0), (("b", "c"), 1), (("c", "a"), 2)):
    x = 225 + 34 * wind
    live = wind == 0
    top, bottom = sorted((ys[n1], ys[n2]))
    color = INK if live else LINE
    f.line((200, top), (x, top), color=color, width=1.8 if live else 1.2)
    f.line((200, bottom), (x, bottom), color=color, width=1.8 if live else 1.2)
    m = (top + bottom) / 2
    f.line((x, top), (x, m - 18), color=color, width=1.8 if live else 1.2)
    f.line((x, m + 18), (x, bottom), color=color, width=1.8 if live else 1.2)
    f.path(f"M{x} {m - 18} " + "c10 0 10 9 0 9 " * 4, color, 1.8 if live else 1.2)
f.arrow((70, 48), (140, 48), color=RED)
f.arrow((140, 142), (70, 142), color=BLUE)
for i, (name, y) in enumerate(ys.items()):
    live = name == "a"
    color = COLORS[name] if live else LINE
    f.line((360, y), (385, y), color=INK if live else LINE, width=1.8)
    f.path(f"M385 {y} " + "c0 -10 9 -10 9 0 " * 4, INK if live else LINE, 1.8)
    f.line((421, y), (620, y), color=color, width=2.2)
    f.text(636, y, name.upper(), 12, COLORS[name], bold=True)
f.line((360, 60), (360, 218), color=INK, width=1.8)
f.ground(360, 218)
f.arrow((450, 48), (520, 48), color=RED)
f.fault(600, 60)
f.line((600, 60), (600, 218), color=RED, width=1.8, dash="4 3")
f.ground(600, 218, RED)
f.arrow((590, 236), (375, 236), label="returns through ground and the neutral", color=SOFT)
f.save("05-ground-fault-delta")
