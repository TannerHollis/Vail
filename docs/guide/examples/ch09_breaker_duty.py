"""Chapter 9: the duty of a breaker at bus 3, with the formulas of breaker_duty.cpp."""

from math import exp, pi, sqrt

import vail

study = vail.sample("6-bus")
f = study.frequency_hz
rated_ka, parting_cycles = 40.0, 2.0

three = study.fault(3, "3LG", from_power_flow=True)
one = study.fault(3, "1LG", from_power_flow=True)
sym = max(three.amps, one.amps) / 1000
xr = max(1.0, three.x_over_r)
tau = xr / (2 * pi * f)
print(f"3LG {three.amps / 1000:.3f} kA, 1LG {one.amps / 1000:.3f} kA, X/R {xr:.2f}, time constant {1000 * tau:.1f} ms")


def asymmetry(seconds: float, tau: float) -> float:
    return sqrt(1 + 2 * exp(-2 * seconds / tau))


half_cycle = asymmetry(0.5 / f, tau)
print(f"After half a cycle: factor {half_cycle:.3f}, {sym * half_cycle:.2f} kA")

part = parting_cycles / f
actual, standard = asymmetry(part, tau), asymmetry(part, 17 / (2 * pi * f))
factor = max(1.0, actual / standard)
print(f"At {parting_cycles:.0f} cycles: {actual:.4f} / {standard:.4f} = {factor:.4f}, {sym * factor:.2f} kA, {100 * sym * factor / rated_ka:.1f}% of {rated_ka:.0f} kA")
