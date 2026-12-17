"""Chapter 12: one relay pair of the sample for one fault, by hand and with Vail."""
import math

import vail

study = vail.sample("6-bus")
line1 = study.lines[1]
amps_base = 100e3 / (math.sqrt(3) * 138)

# By hand, per unit. The fault is phase A to ground at the SUBB end of circuit 1, with the breaker there open.
z1_unit = 0.002 + 0.12j + 0.002 + 0.065j                            # UNIT_1 and GSU_T1
z1_north = 0.0015 + 0.10j + 0.008 + 0.06j + 0.0015 + 0.05j          # NORTH_GEN, LINE_4_5_230, AUTO_T2
z1_line = 0.012 + 0.08j
parallel = lambda a, b: a * b / (a + b)
z1 = z1_line + parallel(z1_unit, z1_north + z1_line)

z0_gsu = 0.002 + 0.065j
arm = 0.00075 + 0.0225j                                             # half the leakage of AUTO_T2
z0_subb = arm + parallel(0.003 + 0.12j, arm + 0.024 + 0.18j + 0.04j)
z0_line, z0_mutual = 0.036 + 0.24j, 0.018 + 0.14j
share = (z0_gsu + z0_mutual) / (z0_gsu + z0_subb + z0_line)         # equation (12.5)
z0 = z0_gsu * (1 - share) + z0_line - z0_mutual * share
primary = 3 / abs(2 * z1 + z0) * amps_base
backup = primary * abs(share)
trip = lambda amps: 1.2 * (19.61 / ((amps / 240) ** 2 - 1) + 0.491)  # 67N: pickup 240 A, dial 1.2

fault = study.fault(line1.open_end("to"), "1LG", inverters=False)
full = study.fault(line1.open_end("to"), "1LG")


def both(f):
    p, b = f.relays["RG1_SUBA_L1"]["67N"], f.relays["RG4_SUBB_L2"]["67N"]
    return p.amps, b.amps, p.multiple, b.multiple, p.time_sec, b.time_sec, b.time_sec - p.time_sec


hand = primary, backup, primary / 240, backup / 240, trip(primary), trip(backup), trip(backup) - trip(primary)
names = ("primary 3I0, A", "backup 3I0, A", "primary multiple", "backup multiple", "primary time, s", "backup time, s", "margin, s")
print(f"Z1 {z1:.4f}  Z0 {z0:.4f}  share {abs(share):.3f}")
print(f"{'':18}{'hand':>9}{'Vail, no inverter':>19}{'Vail':>9}")
for name, *row in zip(names, hand, both(fault), both(full)):
    digits = 1 if name.endswith("A") else 3
    print(f"{name:18}{row[0]:9.{digits}f}{row[1]:19.{digits}f}{row[2]:9.{digits}f}")
