"""Chapter 10: overcurrent elements. Works out pickup, direction, time, and dial by hand, and prints what Vail has next to it."""

from cmath import phase, rect
from math import cos, degrees, radians

import vail

study = vail.sample("6-bus")
relay = study.relays["RG1_SUBA_L1"]
line = study.lines["LINE_2_3_CKT1"]
fault = study.fault(line.point(50), "1LG")
seen = fault.relays[relay]


def polar(z: complex) -> str:
    return f"{abs(z):8.2f} at {degrees(phase(z)):7.2f} deg"


def very_inverse(m: float) -> float:
    return 19.61 / (m**2 - 1) + 0.491


CT = 800 / 5
print("1LG at 50% of line 1, seen by RG1_SUBA_L1")
print(f"  Ia {polar(seen.current.a)} A,  3I0 {polar(seen.current.residual)} A")

for name, amps, pickup, dial in (("67P", seen.current.highest, 5.0, 1.5), ("67N", abs(seen.current.residual), 1.5, 1.2)):
    m = amps / CT / pickup
    seconds = dial * very_inverse(m)
    print(f"\n{name}: {amps:.1f} A = {amps / CT:.3f} A secondary, M = {m:.4f}")
    print(f"  time by hand {seconds:.4f} s, Vail {seen[name].time_sec:.4f} s")
    print(f"  with the breaker {seconds + 0.050:.4f} s, Vail {seen[name].clear_sec:.4f} s")


def torque_angle(i: complex, polarizing: complex, mta: float) -> float:
    """Angle from the polarizing voltage, turned back by the torque angle, to the current. Forward is within 90 degrees."""
    return degrees(phase(i / (polarizing * rect(1, radians(-mta)))))


print("\nDirection (forward within 90 deg)")
v, i = seen.voltage, seen.current
ground = torque_angle(i.residual, -3 * v.zero, 75)
phases = torque_angle(i.a, (v.b - v.c) * 1j, 60)
positive = torque_angle(i.positive, v.positive, 75)
print(f"  67N: -3V0 {polar(-3 * v.zero)} kV, 3I0 is {ground:.1f} deg from the torque line, cos {cos(radians(ground)):.3f}")
print(f"  67N, positive sequence check: {positive:.1f} deg")
print(f"  67P: jVbc {polar((v.b - v.c) * 1j)} kV, Ia is {phases:.1f} deg from the torque line")
other = study.fault(2, "1LG").relays[relay]
behind = torque_angle(other.current.residual, -3 * other.voltage.zero, 75)
print(f"  Fault at bus 2, behind the relay: {behind:.1f} deg, Vail says forward: {other['67N'].direction_ok}")

element = relay.overcurrent["67N"]
amps = abs(seen.current.residual)
dial = 0.5 / very_inverse(amps / element.pickup_amps)
print(f"\nDial of 67N for 0.5 s at {amps:.1f} A: {dial:.4f} by hand, {element.dial_for(amps, 0.5):.4f} from Vail")

print("\nEvery curve at M = 5 and dial 1")
constants = {
    "U1": (0.0104, 0.0226, 0.02), "U2": (5.95, 0.18, 2), "U3": (3.88, 0.0963, 2), "U4": (5.67, 0.0352, 2), "U5": (0.00342, 0.00262, 0.02),
    "IEEE moderately inverse": (0.0515, 0.114, 0.02), "IEEE very inverse": (19.61, 0.491, 2), "IEEE extremely inverse": (28.2, 0.1217, 2),
    "C1": (0.14, 0, 0.02), "C2": (13.5, 0, 1), "C3": (80, 0, 2), "C4": (120, 0, 1), "C5": (0.05, 0, 0.04),
}
trial = study.copy().relays["RG1_SUBA_L1"].overcurrent["67P"]
trial.time_dial = 1.0
for curve, (a, b, p) in constants.items():
    trial.curve = curve
    print(f"  {curve:24}{a / (5**p - 1) + b:9.4f} s by hand {trial.time_at(5 * trial.pickup_amps):9.4f} s from Vail")

trial = study.copy()
ground = trial.relays["RG1_SUBA_L1"].overcurrent["67N"]
print("\n67N with a condition, same fault")
for enabler in ("Z2G", "Z2P"):
    ground.enabled_by = enabler
    now = trial.fault(trial.lines["LINE_2_3_CKT1"].point(50), "1LG").relays["RG1_SUBA_L1"]["67N"]
    print(f"  enabled by {enabler}: " + (f"{now.time_sec:.4f} s" if now.operates else f"held back by {now.held_by}"))
print(f"\nFirst to trip: {seen.fastest}, {seen.time_sec:.3f} s, breaker open at {seen.clear_sec:.3f} s")
