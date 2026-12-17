"""Chapter 16: builds a small network from nothing, and checks a fault by hand."""

from math import sqrt

import vail

study = vail.new(base_mva=100)
with study.edit("Build the network"):
    source = study.buses.add(69, name="SOURCE 69")
    plant = study.buses.add(69, name="PLANT 69")
    low = study.buses.add(13.8, name="PLANT 13.8")
    study.generators.add(source, name="UTILITY", mva_base=1000, p_mw=0,
                         xd_sub_pu=0.10, x2_pu=0.10, x0_pu=0.10)
    study.lines.add(source, plant, name="LINE 69", length_miles=5,
                    r1_pu=0.02, x1_pu=0.10, r0_pu=0.06, x0_pu=0.30)
    study.transformers.add(plant, low, name="T1", r1_pu=0.0, x1_pu=0.40, r0_pu=0.0, x0_pu=0.40,
                           conn_primary="delta-lagging", conn_secondary="wye-grounded")
    study.loads.add(low, name="PLANT LOAD", p_mw=12, q_mvar=5)
print(study, "problems:", [str(p) for p in study.check()])

flow = study.power_flow()
print(f"Voltage at {low}: {flow.buses[low].v_pu:.4f} pu, losses {flow.losses_mw:.3f} MW")

z1 = 0.10j + complex(0.02, 0.10) + 0.40j  # source, line, and transformer in series
z0 = 0.40j  # the delta keeps the zero sequence of the line and the source out
base_amps = 100_000 / (sqrt(3) * 13.8)
for type, by_hand in (("3LG", 1 / abs(z1)), ("1LG", 3 / abs(2 * z1 + z0))):
    amps = study.fault(low, type).amps
    print(f"{type} at {low}: {by_hand * base_amps:.1f} A by hand, {amps:.1f} A from Vail")
