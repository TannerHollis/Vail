"""Figures of chapter 13, cases and studies."""
from kit import AMBER, BLUE, GREEN, INK, LINE, RED, SOFT, VIOLET, Figure

# --- The base model and the changes --------------------------------------------------------------------------------------
f = Figure(660, 235)
f.box(8, 70, 120, 70, "Base model", "what you draw", BLUE)
f.arrow((128, 105), (168, 105))
f.text(148, 92, "copy", 11, SOFT)
f.group(170, 22, 322, 172, "Changes of the case, in this order", VIOLET)
for i, (title, detail) in enumerate((("1. Scales", "loads, generation"), ("2. Service", "put in, take out"), ("3. Settings", "values and taps"))):
    f.box(180 + i * 103, 70, 97, 70, title, detail, VIOLET)
f.text(331, 168, "only the copy changes", 11, SOFT)
f.arrow((492, 105), (530, 105))
f.box(532, 70, 120, 70, "Solver", "knows no cases", GREEN)
f.arrow((592, 140), (592, 168))
f.text(592, 182, "result", 12, INK, bold=True)
f.arrow((68, 206), (68, 144), color=SOFT, dash="4 3")
f.text(68, 220, "corrections go here, once", 11, SOFT)
f.save("13-base-and-changes")

# --- The flow before and after an outage ---------------------------------------------------------------------------------
f = Figure(670, 235)
for x0, title, rows in ((10, "Both circuits in service", (("55.2 MW", True), ("55.2 MW", True))), (350, "Circuit 1 out", (("", False), ("110.9 MW", True)))):
    a, b = x0 + 92, x0 + 250
    f.text(x0 + 165, 14, title, 12, bold=True)
    f.source(x0 + 18, 115, "")
    f.text(x0 + 22, 88, "UNIT_1", 11)
    f.line((x0 + 31, 115), (a, 115))
    for x, name in ((a, "SUBA_138"), (b, "SUBB_138")):
        f.line((x, 60), (x, 172), width=4)
        f.text(x, 46, name, 11, bold=True)
    for (flow, on), y in zip(rows, (82, 150)):
        f.line((a, y), (b, y), color=INK if on else LINE, width=2, dash="" if on else "6 5")
        if on:
            wide = 4 if flow.startswith("110") else 2.2
            f.arrow((a + 45, y + 14), (b - 45, y + 14), color=RED if wide == 4 else BLUE, width=wide)
            f.text((a + b) / 2, y - 12, flow, 12, RED if wide == 4 else BLUE, bold=True)
        else:
            f.text((a + b) / 2, y - 12, "out of service", 11, SOFT)
    f.arrow((b, 116), (b + 42, 116), color=SOFT, width=2)
    f.text(b + 8, 190, "110 MW short", 11, SOFT)
    f.text(b + 8, 205, "beyond SUBB", 11, SOFT)
    f.text((a + b) / 2 - 20, 226, "angle 2.48°, loading 37%" if x0 == 10 else "angle 5.02°, loading 74%", 11.5, INK)
f.save("13-outage-flow")

# --- Accepting -----------------------------------------------------------------------------------------------------------
f = Figure(660, 215)
f.box(12, 72, 130, 58, "New", "never accepted", SOFT)
f.arrow((142, 101), (236, 101))
f.text(189, 88, "Accept", 11, GREEN)
f.box(238, 72, 150, 58, "Accepted", "numbers are stored", GREEN)
f.arrow((388, 88), (508, 88))
f.text(448, 75, "numbers differ", 11, AMBER)
f.box(510, 72, 140, 58, "Changed", "says what differs", AMBER)
f.arrow((508, 116), (390, 116))
f.text(448, 131, "Accept, or undo", 11, GREEN)
f.arrow((280, 70), (280, 34), (346, 34), (346, 70), color=SOFT)
f.text(313, 20, "model changes, same numbers", 11, SOFT)
f.arrow((77, 132), (77, 172), (313, 172), color=SOFT, dash="4 3")
f.text(322, 172, "made in the dialog: accepted at once", 11, SOFT, "start")
f.line((313, 172), (313, 134), color=SOFT, dash="4 3")
f.head((313, 132), -1.5708, SOFT)
f.save("13-accept")

# --- Threads -------------------------------------------------------------------------------------------------------------
f = Figure(660, 205)
jobs = [(0, 0, 130), (1, 0, 70), (2, 0, 180), (3, 0, 95), (1, 70, 120), (3, 95, 60), (0, 130, 90), (3, 155, 150), (2, 180, 85), (1, 190, 140), (0, 220, 100)]
x0 = 95
for t in range(4):
    f.text(x0 - 12, 47 + t * 36, f"Thread {t + 1}", 11.5, INK, "end")
    f.line((x0, 47 + t * 36), (x0 + 520, 47 + t * 36), color=LINE, width=1)
for i, (t, start, long) in enumerate(jobs):
    f.box(x0 + start * 1.5, 33 + t * 36, long * 1.5 - 3, 28, str(i), "", (BLUE, VIOLET, GREEN, AMBER)[t], size=12)
f.text(x0 + 260, 14, "The number in each bar is the case that the thread took from the counter", 11.5, SOFT)
f.arrow((x0, 182), (x0 + 520, 182), color=SOFT)
f.text(x0 + 260, 195, "time", 11, SOFT)
f.save("13-threads")
