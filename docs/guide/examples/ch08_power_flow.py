"""Chapter 8: power flow. Newton's method by hand on two buses, then checks of the sample network."""

from math import cos, degrees, radians, sin

import vail

# --- Two buses ---
two = vail.new()
source, end = two.buses.add(138.0, name="SOURCE", type="Slack"), two.buses.add(138.0, name="END")
two.generators.add(source)
two.lines.add(source, end, r1_pu=0.01, x1_pu=0.10)
two.loads.add(end, p_mw=100, q_mvar=50)

y = 1 / (0.01 + 0.10j)
G, B = y.real, y.imag  # of Y22; those of Y21 are -G and -B
v, t = 1.0, 0.0
print("Two buses: mismatch, correction, and result of each iteration")
print("       dP       dQ     dtheta     dV/V        V    angle   V, angle in Vail")
for k in range(1, 4):
    p = v * v * G + v * (-G * cos(t) - B * sin(t))
    q = -v * v * B + v * (-G * sin(t) + B * cos(t))
    dp, dq = -1.0 - p, -0.5 - q
    h, n, m, l = -q - v * v * B, p + v * v * G, p - v * v * G, q - v * v * B
    det = h * l - n * m
    dt, dv = (dp * l - n * dq) / det, (h * dq - m * dp) / det
    t, v = t + dt, v * (1 + dv)
    seen = two.power_flow(max_iterations=k).buses[end]
    print(f"  {k} {dp:8.5f} {dq:8.5f} {dt:9.6f} {dv:9.6f}  {v:.5f} {degrees(t):7.3f}   {seen.v_pu:.5f} {seen.angle_deg:7.3f}")

# --- The sample network ---
study = vail.sample("6-bus")
flow = study.power_flow()
v2, v3 = flow.buses[2].voltage, flow.buses[3].voltage

scale = 0.2 * abs(v3) ** 2 + 0.3 * abs(v3) + 0.5
print(f"\nLoad at bus 3: factor {scale:.5f}, {160 * scale:.2f} + {55 * scale:.3f}j MVA by hand, "
      f"{flow.buses[3].load_mw:.2f} + {flow.buses[3].load_mvar:.3f}j in Vail")

current = (v2 - v3) / (0.012 + 0.08j) + v2 * 0.01j
power = 100 * v2 * current.conjugate()
branch = flow.branches["LINE_2_3_CKT1"]
print(f"Line 1: I = {abs(current):.5f} pu, {power:.3f} MVA by hand, {branch.ends_mva[0]:.3f} in Vail")
print(f"  loading {abs(power) / 1.5:.2f}% by hand, {branch.loading_pct:.2f}% in Vail")
print(f"  losses {100 * abs(v2 - v3) ** 2 * (1 / (0.012 + 0.08j)).real:.4f} MW by hand, {branch.losses_mw:.4f} in Vail")

print("Power that leaves bus 3, MVA")
total = 0j
for name in ("LINE_2_3_CKT1", "LINE_2_3_CKT2", "AUTO_T2", "SOLAR_TIE_6_3"):
    out = flow.branches[name].ends_mva[1]  # bus 3 is the second end of each
    total += out
    print(f"  {name:14} {out.real:9.3f} {out.imag:+9.3f}j")
for name, out in (("capacitor", -25j * abs(v3) ** 2), ("load", complex(160, 55) * scale)):
    total += out
    print(f"  {name:14} {out.real:9.3f} {out.imag:+9.3f}j")
print(f"  {'sum':14} {total.real + 0.0:9.3f} {total.imag:+9.3f}j")

# --- Methods ---
print("\nMethod          iterations  V at bus 3    angle   swing MW   line 1 MW")
for method in ("newton", "fast decoupled", "dc"):
    f = study.power_flow(method=method)
    b = f.buses[3]
    print(f"{method:15} {f.iterations:6}     {b.v_pu:.5f}   {b.angle_deg:7.3f}   {f.buses[1].generation_mw:7.2f}   {f.branches['LINE_2_3_CKT1'].mw:7.2f}")
dc = study.power_flow(method="dc")
across = radians(dc.buses[2].angle_deg - dc.buses[3].angle_deg)
print(f"Line 1 with DC formulas: {100 * across / 0.08:.2f} MW")

# --- Limits and taps ---
study.inverters[1].q_max_mvar = 10
limited = study.power_flow()
print(f"\nInverter with at most 10 Mvar: {limited.buses[6].generation_mvar:.2f} Mvar, {limited.buses[6].v_pu:.5f} pu "
      f"(without the limit {flow.buses[6].generation_mvar:.2f} Mvar, {flow.buses[6].v_pu:.5f} pu)")

study = vail.sample("6-bus")
auto = study.transformers["AUTO_T2"]
print("Tap of AUTO_T2 and the voltage at bus 3")
taps = [1 - step * 0.00625 for step in range(5)]
print("  " + "  ".join(f"{tap:.5f}" for tap in taps))
print("  " + "  ".join(f"{study.power_flow(changes={auto: {'tap_primary_pu': tap}}).buses[3].v_pu:.5f}" for tap in taps))
auto.update(ultc_enabled=True, controlled_bus=study.buses[3], v_target_pu=1.0, v_deadband_pu=0.005)
tapped = study.power_flow()
print(f"  automatic: {tapped.tap_changes} adjustments, {tapped.buses[3].v_pu:.5f} pu, {tapped.iterations} iterations")

# --- A phase shifter next to an ordinary transformer ---
study = vail.sample("6-bus")
auto = study.transformers["AUTO_T2"]
twin = study.transformers.add(4, 3, name="TWIN", r1_pu=auto.r1_pu, x1_pu=auto.x1_pu)
before = study.power_flow().branches
twin.phase_shift_deg = 2
after = study.power_flow().branches
print(f"\nPhase shift of 2 degrees on one of two transformers: about {100 * radians(2) / 0.1:.1f} MW around the loop by hand")
for name in ("AUTO_T2", "TWIN"):
    print(f"  {name:8} {before[name].mw:7.2f} MW before, {after[name].mw:7.2f} MW after, {after[name].mw - before[name].mw:+.2f}")
