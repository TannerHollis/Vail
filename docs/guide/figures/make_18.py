"""Needs the vail module: the values of the plots come from it."""

import vail
from kit import AMBER, BLUE, GREEN, RED, SOFT, TEAL, VIOLET, Figure

f = Figure(680, 96)
for i, (title, detail, color) in enumerate((("1. Load", "Is the pickup\nhigh enough?", GREEN), ("2. Fault", "How much\ncurrent?", BLUE),
                                            ("3. Relay", "What does it\nmeasure?", TEAL), ("4. Time", "When does\nit trip?", TEAL),
                                            ("5. Backup", "Who helps if\nit fails?", VIOLET), ("6. Change", "Is a new\nsetting safe?", AMBER))):
    x = 8 + 113 * i
    f.box(x, 12, 94, 70, title, detail, color)
    if i < 5:
        f.arrow((x + 94, 47), (x + 111, 47))
f.save("18-steps")

study = vail.sample("6-bus")
line = study.lines["LINE_2_3_CKT1"]

f = Figure(640, 320)
ax = f.axes(60, 20, 540, 245, (0, 20), (0, 32), "Place of the fault on line 1, percent from SUBA", "Ohms at RG4", [0, 5, 10, 15, 20], [0, 10, 20, 30])
measured = [(p, abs(study.fault(line.point(p), "3LG").relays["RG4_SUBB_L2"]["Z2P"].ohms)) for p in [0.5 * k for k in range(1, 41)]]
ax.plot(measured, BLUE, 2.5)
ax.plot([(0, 19.256), (20, 19.256)], RED, 1.6, "6 4")
ax.plot([(p, 15.406 * (1 + p / 100)) for p in (0, 20)], SOFT, 1.6, "3 3")
x, y = ax.at(19.6, 19.256)
f.text(x, y - 10, "zone 2 reach, 19.26 ohms", 11, RED, "end")
x, y = ax.at(19.6, 17)
f.text(x, y + 18, "line impedance alone", 11, SOFT, "end")
x, y = ax.at(13, 24)
f.text(x - 8, y - 14, "what RG4 measures", 11, BLUE, "end")
x, y = ax.at(6.9, 19.256)
f.dot(x, y, RED, 4)
f.save("18-backup-reach")

f = Figure(640, 360)
ax = f.axes(60, 20, 540, 285, (200, 5000), (0.1, 20), "Residual current 3I0 in each relay, amperes", "Seconds", [200, 500, 1000, 2000, 5000],
            [0.1, 0.2, 0.5, 1, 2, 5, 10, 20], True, True)


def curve(dial: float) -> list[tuple[float, float]]:
    amps = [260 * (5000 / 260) ** (k / 120) for k in range(121)]
    return [(a, dial * (19.61 / ((a / 240) ** 2 - 1) + 0.491)) for a in amps]


ax.plot(curve(1.2), SOFT, 2.2)
ax.plot(curve(0.8), BLUE, 2.2)
ax.plot(curve(0.6), RED, 2.2, "6 4")
fault = study.fault(line.open_end("to"), "1LG")
near, far = fault.relays["RG1_SUBA_L1"]["67N"], fault.relays["RG4_SUBB_L2"]["67N"]
x, y = ax.at(near.amps, near.time_sec)
f.dot(x, y, GREEN, 5)
f.text(x + 10, y - 8, f"RG1: {near.amps:.0f} A, {near.time_sec:.3f} s", 11, GREEN, "start")
f.text(ax.x + 14, ax.at(200, 0.62)[1], f"RG4: {far.amps:.0f} A", 11, SOFT, "start")
for i, (dial, color) in enumerate(((1.2, SOFT), (0.8, BLUE), (0.6, RED))):
    seconds = far.time_sec * dial / 1.2
    f.dot(*ax.at(far.amps, seconds), color, 5)
    f.text(ax.x + 14, ax.at(200, 0.62)[1] + 17 * (i + 1), f"dial {dial}: {seconds:.3f} s", 11, color, "start")
x, y = ax.at(far.amps, 0.1)
f.line((x, y), (x, ax.at(far.amps, 1.84)[1]), color=SOFT, width=1, dash="3 3")
f.save("18-dial")
