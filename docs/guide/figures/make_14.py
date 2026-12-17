"""Figures of chapter 14."""

from kit import AMBER, BLUE, GREEN, INK, RED, SOFT, TEAL, VIOLET, Figure

# One list of fields, and everything that walks it.
f = Figure(660, 300)
f.box(230, 20, 200, 70, "fields(v, line)", "one v(\"key\", member) for each\nmember, in study_fields.hpp", VIOLET, mono=True)
for x, title, detail, color in ((20, "Writer", "makes the JSON text", BLUE), (178, "Reader", "fills a struct from JSON", BLUE),
                                (336, "Getter and Setter", "attributes in Python", GREEN), (494, "Describer", "name, type, and default", GREEN)):
    f.arrow((330, 90), (x + 73, 138), color=VIOLET)
    f.box(x, 140, 146, 56, title, detail, color)
for x, text, color in ((93, "study file, clipboard,\nC interface", BLUE), (251, "open, paste,\nscripts that commit", BLUE),
                       (409, "line.x1_pu\nline.x1_pu = 0.09", GREEN), (567, "generated classes\nin equipment.py", GREEN)):
    f.arrow((x, 196), (x, 228), color=color)
    for n, row in enumerate(text.split("\n")):
        f.text(x, 248 + 16 * n, row, 11, INK)
f.save("14-fields")

# Records refer to each other by kind and number.
f = Figure(660, 330)
f.box(20, 30, 190, 92, "relay_groups, id 1", "branch: kind 1, id 1\nend: 0\npilot_scheme.remote...: 2", BLUE)
f.box(250, 30, 170, 92, "lines, id 1", "bus_from: 2\nbus_to: 3\nx1_pu: 0.08", GREEN)
f.box(470, 10, 170, 58, "buses, id 2", "base_kv: 138", TEAL)
f.box(470, 88, 170, 58, "buses, id 3", "base_kv: 138", TEAL)
f.arrow((210, 70), (250, 70), color=BLUE)
f.arrow((420, 62), (470, 40), color=GREEN)
f.arrow((420, 92), (470, 116), color=GREEN)
f.box(20, 190, 190, 76, "pairs, id 1", "primary_id: 1\nbackup_id: 4", VIOLET)
f.box(250, 190, 170, 76, "pair_cases, id 1", "pair_id: 1\nline_id: 1, percent: 99", VIOLET)
f.box(470, 190, 170, 76, "mutuals, id 1", "line1_id: 1\nline2_id: 2", GREEN)
f.arrow((115, 190), (115, 122), color=VIOLET)
f.arrow((250, 228), (210, 228), color=VIOLET)
f.arrow((320, 190), (320, 122), color=VIOLET)
f.arrow((490, 190), (405, 122), color=GREEN)
f.text(330, 302, "Every arrow is checked when a file opens. One that leads nowhere stops the file from opening.", 11.5, SOFT)
f.save("14-references")

# Opening.
f = Figure(660, 250)
steps = (("parse", "text to JSON values", "Line 12: expected ':'"), ("format, version", "is it a study, and can\nthis Vail read it?", "not a Vail study file"),
         ("read fields", "missing keys keep\ntheir default", "should be a number"), ("convert", "older versions", "adds a warning"),
         ("check references", "numbers and links", "not in the file"))
for n, (title, detail, problem) in enumerate(steps):
    x = 12 + 130 * n
    f.box(x, 40, 116, 74, title, detail, BLUE, size=11.5)
    if n:
        f.arrow((x - 14, 77), (x, 77), color=BLUE)
    color = AMBER if n == 3 else RED
    f.arrow((x + 58, 114), (x + 58, 150), color=color, dash="4 3")
    f.text(x + 58, 168, problem, 10.5, color)
f.line((12, 190), (648, 190), color=SOFT, width=0.8)
f.text(330, 212, "A red arrow ends the attempt with that message, and the study that is open stays as it is.", 11.5, SOFT)
f.save("14-opening")

# Saving.
f = Figure(660, 190)
f.box(15, 30, 140, 62, "study in memory", "complete text is made first", BLUE)
f.box(215, 30, 150, 62, "temporary file", "north.json.tmp", AMBER)
f.box(435, 30, 140, 62, "north.json", "the study you open", GREEN)
f.arrow((155, 61), (215, 61), color=BLUE, label="write")
f.arrow((365, 61), (435, 61), color=GREEN, label="rename")
f.arrow((290, 92), (290, 128), color=RED, dash="4 3")
f.text(290, 146, "disk full, or no access:", 11, RED)
f.text(290, 162, "delete it, and report", 11, RED)
f.text(505, 128, "The earlier version stays whole", 11, SOFT)
f.text(505, 144, "until the rename.", 11, SOFT)
f.save("14-saving")
