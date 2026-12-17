"""Figures of chapter 15: the desktop application."""

from kit import AMBER, BLUE, GREEN, INK, LINE, PAPER, RED, SOFT, TEAL, VIOLET, Figure


def sequence(name, actors, steps, width=680, notes=None):
    """A sequence diagram: actors are (title, detail, color); steps are (from, to, text) or (actor, None, text) for work of its own."""
    top, gap = 62, 33
    height = top + gap * len(steps) + 26
    f = Figure(width, height)
    pitch = (width - 20) / len(actors)
    at = [10 + pitch * (i + 0.5) for i in range(len(actors))]
    for x, (title, detail, color) in zip(at, actors):
        f.line((x, 50), (x, height - 8), color=LINE, dash="4 4")
        f.box(x - pitch / 2 + 5, 6, pitch - 10, 44, title, detail, color=color, size=12)
    y = top + 16
    for number, (a, b, text) in enumerate(steps, 1):
        if b is None:
            f.circle(at[a], y - 2, 4, INK, fill=INK)
            side = -1 if a == len(actors) - 1 else 1
            f.text(at[a] + side * 10, y - 2, f"{number}. {text}", 10.5, INK, "start" if side > 0 else "end")
        else:
            f.arrow((at[a], y), (at[b], y), color=BLUE if b > a else VIOLET)
            f.text((at[a] + at[b]) / 2, y - 9, f"{number}. {text}", 10.5, INK)
        y += gap
    f.save(name)


def owners():
    f = Figure(680, 372)
    f.box(30, 20, 160, 62, "OneLineScene", "diagram: drag, place,\nrotate, delete", color=BLUE)
    f.box(30, 152, 160, 62, "Panels", "Inspector, Studies, Relays,\ncoordination charts", color=BLUE)
    f.box(30, 284, 160, 62, "ScriptHost", "commit from a\nPython script", color=BLUE)
    f.box(262, 138, 150, 90, "MainWindow", "receives signals,\ncopies and edits\nthe study", color=VIOLET)
    f.box(500, 96, 170, 174, color=GREEN)
    f.text(585, 116, "Document", 12.5, bold=True)
    f.text(585, 136, "the only owner of the study", 10.5, SOFT)
    f.box(514, 152, 142, 34, "current Study", color=TEAL, fill=PAPER, size=11)
    f.box(514, 192, 142, 34, "undo stack", color=TEAL, fill=PAPER, size=11)
    f.box(514, 232, 142, 28, "path, revision", color=TEAL, fill=PAPER, size=11)
    f.arrow((190, 184), (262, 184), label="signal")
    f.arrow((190, 315), (337, 315), (337, 228), label="request")
    f.arrow((412, 184), (500, 184), label="commit()")
    f.arrow((190, 51), (560, 51), (560, 96), label="commit(), for changes made on the diagram")
    f.line((610, 270), (610, 362), (12, 362), (12, 51), color=GREEN, width=1.5)
    f.arrow((12, 183), (30, 183), color=GREEN)
    f.arrow((12, 51), (30, 51), color=GREEN)
    f.arrow((400, 362), (400, 228), color=GREEN)
    f.text(420, 350, "changed(kind)", 10.5, GREEN, "start")
    f.save("15-owners")


def undo():
    f = Figure(660, 232)
    names = [("Study A", "as opened"), ("Study B", "bus 3 moved"), ("Study C", "line 1 x changed"), ("Study D", "relay pickup")]
    for i, (name, text) in enumerate(names):
        x = 12 + i * 164
        f.box(x, 140, 132, 48, name, text, color=GREEN if i == 2 else BLUE)
    for i, (text, kind) in enumerate([("Move", "Drawing"), ("Edit Properties", "Network"), ("Change Pickup", "Relays")]):
        x = 34 + i * 164
        f.box(x + 20, 34, 144, 44, text, f"Change::{kind}", color=AMBER, size=11.5)
        f.arrow((x + 56, 78), (x + 56, 108), (x + 44, 140), width=1.2)
        f.arrow((x + 128, 78), (x + 128, 108), (x + 146, 140), width=1.2)
        f.text(x + 50, 98, "before", 10, SOFT, "end")
        f.text(x + 134, 98, "after", 10, SOFT, "start")
    f.text(12, 18, "Commands on the undo stack", 11, SOFT, "start", bold=True)
    f.text(406, 210, "↑ the current study after one undo", 11, GREEN, bold=True)
    f.save("15-undo")


def lanes():
    f = Figure(680, 262)
    panels = [(0, "Lane 0: cost 200", RED, 640), (1, "Lane 1: cost 21", AMBER, 650), (2, "Lane 2: cost 2", GREEN, 660)]
    for i, title, color, x in panels:
        left = 8 + i * 226
        f.add(f'<rect x="{left}" y="6" width="212" height="248" rx="6" fill="{PAPER}" stroke="{LINE}"/>')
        f.text(left + 106, 24, title, 12.5, color, bold=True)
        # The middle of the picture is stretched: 1 unit is 2 points across, 1.6 points up and down.
        px = lambda u: left + 106 + (u - 645) * 2.0
        py = lambda u: 52 + (u - 165) * 1.3
        a, b = left + 22, left + 190
        f.line((a, py(222)), (a, py(290)), color=INK, width=4.5)
        f.line((b, py(168)), (b, py(222)), color=INK, width=4.5)
        f.text(a - 6, py(210), "2 SUBA_138", 10, SOFT, "start")
        f.text(b - 8, py(233), "3 SUBB_138", 10, SOFT)
        f.line((a, py(240)), (px(640), py(240)), (px(640), py(180)), (b, py(180)), color=BLUE, width=2)
        f.line((a, py(260)), (px(x), py(260)), (px(x), py(200)), (b, py(200)), color=color, width=2, dash="" if i == 2 else "6 3")
        f.text(a + 8, py(240) - 8, "CKT1", 10, BLUE, "start")
        f.text(a + 8, py(260) + 10, "CKT2", 10, color, "start")
        f.text(left + 106, 242, ["on top of each other", "only 10 units apart", "20 units apart"][i], 10.5, SOFT)
    f.save("15-lanes")


def threads():
    f = Figure(680, 330)
    f.group(8, 8, 448, 312, "Vail process")
    f.group(474, 8, 198, 312, "Python processes")
    f.box(24, 38, 180, 180, "UI thread", "event loop, all widgets,\nDocument, drawing\n\none fault, one power flow,\nFault Levels at All Buses,\nthe Times page", color=BLUE)
    f.box(286, 38, 156, 68, "StudyRunner thread", "all studies and checks,\n150 ms after a change", color=VIOLET)
    f.box(286, 134, 156, 68, "SearchRunner thread", "Find Worst Cases,\ncan be stopped", color=VIOLET)
    f.arrow((204, 58), (286, 58), label="Study", size=10)
    f.arrow((286, 90), (204, 90), color=GREEN)
    f.text(245, 101, "done()", 10, GREEN)
    f.arrow((204, 154), (286, 154), label="Study", size=10)
    f.arrow((286, 186), (204, 186), color=GREEN)
    f.text(245, 197, "done()", 10, GREEN)
    f.box(24, 244, 418, 60, "Worker threads, one per processor core", "used by both runners inside the calculations", color=TEAL)
    f.arrow((364, 202), (364, 244), dash="4 3")
    f.arrow((442, 72), (449, 72), (449, 223), (410, 223), (410, 244), dash="4 3")
    f.box(488, 60, 170, 74, "ScriptHost's Python", "runs your script,\ntalks JSON over a pipe", color=AMBER)
    f.box(488, 170, 170, 74, "AssistHost's Python", "completion and checks,\ntalks JSON over a pipe", color=AMBER)
    f.save("15-threads")


owners()
undo()
lanes()
threads()
sequence("15-edit", [("You", "", SOFT), ("OneLineScene", "", BLUE), ("EquipmentDialog", "", BLUE), ("Document", "", GREEN), ("MainWindow", "and panels", VIOLET)], [
    (0, 1, "double-click a line"),
    (1, None, "copies the study: the draft"),
    (1, 2, "edit(draft, line)"),
    (0, 2, "type 0.1, then OK"),
    (2, None, "writes the fields into the draft"),
    (2, 1, "true: changed"),
    (1, 3, "commit(“Edit Properties”, draft)"),
    (3, None, "pushes a command, revision + 1"),
    (3, 1, "changed(Network)"),
    (1, None, "drops results, rebuilds every item"),
    (3, 4, "changed(Network)"),
    (4, None, "solves the fault and studies again"),
])
sequence("15-fault", [("You", "", SOFT), ("OneLineScene", "", BLUE), ("MainWindow", "", VIOLET), ("FaultPanel", "", BLUE), ("vail_core", "no Qt", GREEN)], [
    (0, 1, "F, then click a line"),
    (1, None, "finds the line and 20 % along it"),
    (1, 2, "fault_requested"),
    (2, 3, "set_location()"),
    (2, 3, "fault(): type, R, X"),
    (2, 4, "study::run(network, fault)"),
    (4, 2, "FaultResult, or a problem"),
    (2, 3, "show_result()"),
    (2, 1, "set_fault()"),
    (1, None, "writes amps and arrows"),
    (2, None, "update_shown(): relay times, charts"),
])
