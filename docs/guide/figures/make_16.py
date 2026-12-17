"""Figures of chapter 16."""

from kit import AMBER, BLUE, GREEN, INK, RED, SOFT, TEAL, VIOLET, Figure

# Layers of the package.
f = Figure(660, 300)
f.box(20, 16, 620, 42, "Your script", "study.lines[\"LINE_2_3_CKT1\"].x1_pu = 0.09", GREEN)
f.box(20, 80, 150, 74, "equipment.py", "one class for each kind,\ngenerated", BLUE, mono=True)
f.box(177, 80, 150, 74, "_\u2060base.py", "handles, collections,\nand methods by hand", BLUE, mono=True)
f.box(334, 80, 150, 74, "_\u2060study.py", "solve, edit, save", BLUE, mono=True)
f.box(491, 80, 149, 74, "results.py, table.py", "what comes back", BLUE, mono=True, size=11.5)
f.box(20, 178, 620, 44, "_\u2060core.pyd", "C++ module on the stable interface of Python: get, set, add, remove, power_flow, faults", VIOLET, mono=True)
f.box(20, 246, 620, 40, "Core library", "the same network, solvers, and relay models as in the window", TEAL)
for y in (58, 154, 222):
    f.arrow((330, y), (330, y + 23), color=SOFT, both=True)
f.save("16-layers")

# A handle.
f = Figure(660, 190)
f.box(20, 20, 150, 60, "line", "study, kind \"line\", id 1", GREEN)
f.box(20, 112, 150, 60, "same", "study, kind \"line\", id 1", GREEN)
f.box(250, 60, 170, 72, "index", "(\"line\", 1) is at\nposition 0", VIOLET)
f.box(490, 20, 150, 152, "", "", TEAL)
f.text(565, 42, "list of lines", 12, bold=True)
for n, name in enumerate(("1 LINE_2_3_CKT1", "2 LINE_2_3_CKT2", "3 LINE_4_5_230", "4 SOLAR_TIE_6_3")):
    f.box(500, 56 + 27 * n, 130, 23, name, "", TEAL, fill="#ffffff", size=10.5)
f.arrow((170, 50), (250, 84), color=GREEN)
f.arrow((170, 142), (250, 108), color=GREEN)
f.arrow((420, 90), (498, 68), color=VIOLET)
f.save("16-handles")

# Two processes.
f = Figure(660, 330)
f.group(14, 14, 270, 302, "Vail window, vail_studio.exe", BLUE)
f.group(376, 14, 270, 302, "Python, started by the window", GREEN)
f.box(34, 50, 230, 56, "Document", "the study, and its undo steps", BLUE)
f.box(34, 130, 230, 56, "ScriptHost", "starts, stops, and answers", BLUE)
f.box(34, 210, 230, 84, "Panels", "Output, Results, diagram,\ncoordination window", BLUE)
f.box(396, 50, 230, 56, "Your script", "vail.study, vail.view", GREEN)
f.box(396, 130, 230, 56, "_\u2060host.py", "runs it, and catches errors", GREEN)
f.box(396, 210, 230, 84, "LiveStudy", "a copy of the study in this process,\nsolved here with _\u2060core", GREEN)
f.arrow((284, 148), (376, 148), color=BLUE)
f.arrow((376, 170), (284, 170), color=GREEN)
f.text(330, 120, "run, stop,", 10.5, BLUE); f.text(330, 135, "answer", 10.5, BLUE)
f.text(330, 190, "output, ask,", 10.5, GREEN); f.text(330, 205, "done", 10.5, GREEN)
f.text(330, 252, "two pipes", 10.5, SOFT); f.text(330, 267, "with JSON", 10.5, SOFT); f.text(330, 282, "messages", 10.5, SOFT)
f.save("16-processes")

# One edit block over time.
f = Figure(660, 300)
for x, name, color in ((110, "Script", GREEN), (330, "LiveStudy", GREEN), (550, "Window", BLUE)):
    f.box(x - 70, 12, 140, 32, name, "", color)
    f.line((x, 44), (x, 290), color=SOFT, width=1, dash="4 4")
rows = ((72, 110, 330, "with study.edit(\"Uprate\")", GREEN), (106, 110, 330, "line.x1_pu *= 0.8", GREEN),
        (140, 110, 330, "end of the block", GREEN), (174, 330, 550, "commit: text, name, revision 7", GREEN),
        (236, 550, 330, "answer: revision 8", BLUE), (268, 330, 110, "next line of the script", GREEN))
for y, a, b, text, color in rows:
    f.arrow((a, y), (b, y), color=color)
    f.text((a + b) / 2, y - 8, text, 10.5, INK)
f.text(560, 196, "check the text", 10.5, BLUE, anchor="start")
f.text(560, 211, "one undo step", 10.5, BLUE, anchor="start")
f.text(340, 92, "keep a copy", 10.5, SOFT, anchor="start")
f.save("16-commit")

# Stop.
f = Figure(660, 150)
f.line((30, 70), (630, 70), color=SOFT)
for x, title, below, color in ((60, "0 ms", "you press Stop", BLUE), (230, "right after", "KeyboardInterrupt\nin the script", GREEN),
                               (540, "1,500 ms", "the window ends\nthe process", RED)):
    f.circle(x, 70, 6, color)
    f.text(x, 52, title, 11.5, color, bold=True)
    for n, row in enumerate(below.split("\n")):
        f.text(x, 94 + 15 * n, row, 11, INK)
f.text(385, 60, "only if the script has not ended", 10.5, AMBER)
f.save("16-stop")
