"""Chapter 17: tries the numbers of a curve with the "equation" curve before it goes into the code."""

import vail

study = vail.sample("6-bus")
element = study.relays["RG1_SUBA_L1"].overcurrent["67P"]
A, B, P = 28.2, 0.1217, 2.0
with study.edit("Try a curve"):
    element.time_dial = 2.0
    element.curve = "IEEE extremely inverse"
    built_in = [element.time_at(m * element.pickup_amps) for m in (2, 5, 10)]
    element.curve = "equation"
    element.custom_a, element.custom_b, element.custom_p = A, B, P
    own = [element.time_at(m * element.pickup_amps) for m in (2, 5, 10)]

print("  M   by hand  equation  built in")
for m, e, b in zip((2, 5, 10), own, built_in):
    print(f"{m:3}  {2.0 * (A / (m**P - 1) + B):8.4f}  {e:8.4f}  {b:8.4f}")
