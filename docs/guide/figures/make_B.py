"""Draws the figure of appendix B. Run it from any folder."""

from kit import AMBER, BLUE, GREEN, TEAL, VIOLET, Figure

f = Figure(660, 250)
f.box(20, 95, 120, 56, "Study", "vail.study, vail.open()", BLUE)
f.box(215, 20, 130, 56, "Collection", "study.lines", TEAL)
f.box(425, 20, 215, 56, "Equipment", 'study.lines["LINE_2_3_CKT1"]', TEAL)
f.box(215, 95, 130, 56, "Relay", "study.relays[1]", VIOLET)
f.box(425, 95, 215, 56, "Element", 'relay.overcurrent["67N"]', VIOLET)
f.box(215, 170, 130, 56, "Result", "study.fault(line.point(50))", GREEN)
f.box(425, 170, 215, 56, "Table", "fault.bus_table(), sweep.table()", AMBER)
for y in (48, 123, 198):
    f.arrow((140, 123), (215, y))
    f.arrow((345, y), (425, y))
f.save("B-objects")
