"""Draws the figures of chapter 17. Run it from any folder."""

from kit import AMBER, BLUE, GREEN, RED, SOFT, TEAL, VIOLET, Figure

# What is built, and what uses what
f = Figure(660, 330)
tops = [("vail_studio", "the window", BLUE), ("vail_cli", "a demonstration", AMBER), ("vail_python", "_\u2060core.pyd", GREEN),
        ("vail_c_api", "C functions", VIOLET)]
for i, (name, detail, color) in enumerate(tops):
    x = 20 + 160 * i
    f.box(x, 92 if i else 20, 140, 50, name, detail, color)
    f.arrow((x + 70, 142), (x + 70, 198), above=0)
f.box(20, 92, 140, 50, "vail_app", "panels, dialogs, diagram", BLUE)
f.arrow((90, 70), (90, 92))
f.box(20, 200, 620, 50, "vail_core", "network, solvers, protection, studies, files, editing. No Qt, and no Python.", TEAL)
f.text(330, 278, "Tests", 12.5, bold=True)
f.text(330, 298, "vail_tests uses vail_core and vail_c_api.  vail_app_tests uses vail_app.", 11.5, SOFT)
f.text(330, 316, "test_vail.py uses the Python package.", 11.5, SOFT)
f.save("17-targets")

# One line in the list of fields
f = Figure(660, 300)
f.box(20, 110, 150, 70, "Struct member", "network.hpp\nReal sag_limit_c", TEAL, mono=False)
f.box(225, 110, 170, 70, "One line in fields()", "study_fields.hpp", AMBER)
f.arrow((170, 145), (225, 145))
for y, name, detail, color in ((20, "Study file", "read, write, and check", BLUE), (90, "Python: get and set", "with type and range", GREEN),
                               (160, "equipment.py", "after the generator runs", GREEN), (230, "Unknown fields", "recognized as known", BLUE)):
    f.box(460, y, 180, 50, name, detail, color)
    f.arrow((395, 145), (460, y + 25))
f.box(20, 230, 375, 50, "By hand: dialog, limits, MVA base, solver", "nothing in the compiler reminds you", RED, dash="5 4")
f.save("17-field")

# Network of the grounding bank test, and its zero-sequence circuit
f = Figure(660, 320)
f.circle(50, 70, 16, BLUE)
f.text(50, 74, "G", 12, bold=True)
f.line((66, 70), (100, 70))
f.line((100, 45), (100, 95), width=4)
f.line((100, 70), (150, 70))
f.circle(163, 70, 13, VIOLET)
f.circle(181, 70, 13, VIOLET)
f.text(172, 46, "T1", 11)
f.text(172, 100, "wye-g / delta", 10.5, SOFT)
f.line((194, 70), (260, 70))
f.line((260, 45), (260, 95), width=4)
f.text(260, 37, "DELTA_69", 11)
f.line((260, 70), (480, 70))
f.text(370, 60, "L1", 11)
f.line((480, 45), (480, 95), width=4)
f.text(480, 37, "FAR_69", 11)
f.arrow((540, 40), (486, 66), color=RED)
f.text(548, 38, "1LG", 12, RED, anchor="start", bold=True)
f.line((260, 85), (300, 85), (300, 108))
f.box(265, 108, 70, 28, "ZZ", "", TEAL)
f.line((300, 136), (300, 150))
f.line((286, 150), (314, 150))
f.line((291, 155), (309, 155))
f.line((296, 160), (304, 160))
f.text(40, 200, "Zero sequence, per unit on 100 MVA", 12, anchor="start", bold=True)
f.line((260, 235), (480, 235))
f.box(320, 222, 100, 26, "j0.30", "", BLUE)
f.line((260, 235), (260, 300), (480, 300))
f.box(205, 252, 110, 34, "0.15 + j0.20", "", TEAL)
f.text(196, 273, "bank, with 3 × 0.05", 11, SOFT, anchor="end")
f.dot(480, 235)
f.dot(480, 300)
f.text(492, 271, "Z_0 = 0.15 + j0.50", 12, anchor="start")
f.text(370, 316, "reference", 10.5, SOFT)
f.save("17-bank")

# What a new kind of equipment touches
f = Figure(660, 350)
rows = [("Model", "network.hpp: struct, list, add\nequipment_ref.hpp: Kind", TEAL), ("File", "study_fields.hpp, study_json.cpp", AMBER),
        ("Solvers", "sparse_solver.cpp, short_circuit_solver.cpp", RED), ("Editing", "study_edit.cpp: exists, remove, copy,\npaste, MVA base; diagram.cpp", TEAL),
        ("Relays and cases", "coordination.cpp, run.cpp,\nsearch_common.cpp", VIOLET), ("Python", "core_module.cpp, generate_equipment.py,\n_\u2060study.py, _\u2060live.py, _\u2060base.py, results.py", GREEN),
        ("Window", "tool, drawing, dialog, sketch, icon,\nproperties, model tree", BLUE), ("Tests", "test_transformers.cpp, test_app.cpp,\ntest_vail.py", AMBER)]
for i, (name, detail, color) in enumerate(rows):
    x, y = 20 + 325 * (i % 2), 15 + 82 * (i // 2)
    f.box(x, y, 295, 66, f"{i + 1}. {name}", detail, color)
f.save("17-kind")
