"""Chapter 16: an edit block keeps all of its changes, or none."""

import vail

study = vail.sample("6-bus")
line = study.lines[1]
try:
    with study.edit("Upgrade the line"):
        line.rate_a_mva = 250
        line.x1_pu = 0.06
        study.buses.add(-138, name="SUBA_138B")
except vail.StudyError as error:
    print(f"Refused: {error}")
print(f"After the block: {line.rate_a_mva:g} MVA, {line.x1_pu} pu, {len(study.buses)} buses")

mistakes = (lambda: setattr(line, "lenght_miles", 30),
            lambda: study.buses["SUBA"],
            lambda: setattr(line, "x1_pu", "high"))
for attempt in mistakes:
    try:
        attempt()
    except (AttributeError, vail.StudyError, TypeError) as error:
        print(f"{type(error).__name__}: {error}")

copy = study.copy()
copy.lines[1].remove()
print(f"The copy has {len(copy.lines)} lines, the study {len(study.lines)}")
print("The handle of the removed line:", repr(copy.lines.get(1)))
