"""Chapter 15: two decisions of the diagram, worked by hand: the lane of a parallel line, and the direction of a fault arrow."""

import cmath
import json
import tempfile
from math import cos, degrees, radians
from pathlib import Path

import vail

study = vail.sample("6-bus")
study._core.place_missing()  # the window does this when it opens a study: every branch gets its place on the bars
with tempfile.TemporaryDirectory() as folder:
    file = Path(folder, "sample.json")
    study.save(file)
    saved = json.loads(file.read_text(encoding="utf-8"))
bus = {b["id"]: b for b in saved["buses"]}
first, second = saved["lines"][:2]


def ends(line: dict) -> tuple[tuple[float, float], tuple[float, float]]:
    """Where a line meets its two bars. Both are upright here."""
    a, b, drawn = bus[line["bus_from"]], bus[line["bus_to"]], line["graphic"]
    return (a["pos_x"], a["pos_y"] + drawn["from_offset"]), (b["pos_x"], b["pos_y"] + drawn["to_offset"])


print("Parallel lines: ends from the study file")
for line in (first, second):
    print(f"  {line['name']}  {ends(line)[0]} to {ends(line)[1]}")
(xa, _), (xb, _) = ends(first)
middle = round((xa + xb) / 2 / 10) * 10
print(f"  middle run of CKT1 in lane 0: x = {middle}")
for lane in (0, 1, 2):
    apart = 10 * lane
    beside = 200 if apart < 5 else 20 if apart <= 15 else 0
    print(f"  CKT2 in lane {lane}: x = {middle + apart}, cost {lane} + {beside} = {lane + beside}")

fault = study.fault(study.lines["LINE_2_3_CKT1"].point(20), "3LG")
into = fault.current.positive
print(f"\nFault current {abs(into):.0f} A at {degrees(cmath.phase(into)):.1f} degrees")
print("  current leaving a bus       amps    angle  cosine  arrow")
for name in ("LINE_2_3_CKT1", "LINE_2_3_CKT2"):
    branch = fault.branches[name]
    for at, current in ((2, branch.start.positive), (3, branch.end.positive)):
        turn = degrees(cmath.phase(current)) - degrees(cmath.phase(into))
        way = "away from the bus" if cos(radians(turn)) > 0.1 else "toward the bus"
        print(f"  {name} at bus {at}  {abs(current):6.0f}  {degrees(cmath.phase(current)):6.1f}  {cos(radians(turn)):6.3f}  {way}")
