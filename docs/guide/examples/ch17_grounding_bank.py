"""Chapter 17: the grounding bank, by hand and from Vail, as in the C++ test."""

import vail

study = vail.new(base_mva=100)
with study.edit("Build the network"):
    source = study.buses.add(138, name="SOURCE")
    delta = study.buses.add(69, name="DELTA_69")
    far = study.buses.add(69, name="FAR_69")
    study.generators.add(source, name="G", xd_sub_pu=0.10, x2_pu=0.10, x0_pu=0.05)
    study.transformers.add(source, delta, name="T1", x1_pu=0.10, x0_pu=0.10,
                           conn_primary="wye-grounded", conn_secondary="delta-lagging")
    study.lines.add(delta, far, name="L1", x1_pu=0.10, x0_pu=0.30)

before = study.fault(far, "1LG")
print(f"Without a bank: {before.amps:.1f} A")

bank = study.grounding_banks.add(delta, name="ZZ", x0_pu=0.20, rn_pu=0.05)
after = study.fault(far, "1LG")

z1 = 0.10j + 0.10j + 0.10j       # generator, transformer, and line
z0 = (0.20j + 3 * 0.05) + 0.30j  # bank with three times its neutral, and line
by_hand = abs(3 / (2 * z1 + z0)) * 100_000 / (3**0.5 * 69)
print(f"Z0 by hand {z0:.2f}, from Vail {after.z0_pu:.2f}")
print(f"With the bank: {by_hand:.1f} A by hand, {after.amps:.1f} A from Vail")
