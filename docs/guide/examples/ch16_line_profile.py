"""Chapter 16: faults along a line, with what the relay at its start measures."""

import vail

study = vail.sample("6-bus")
line = study.lines["LINE_2_3_CKT1"]
relay = study.relays["RG1_SUBA_L1"]

sweep = study.sweep(line.points(range(10, 100, 20)), types=["3LG", "1LG"], relays=True)

print("  %  type  fault A  relay A  3I0 A  first trip")
for point in sorted(sweep, key=lambda p: (p.type, p.percent)):
    seen = point.relays[relay]
    trip = f"{seen.fastest} {seen.time_sec:.3f} s" if seen.operates else "none"
    ground = abs(seen.current.residual)
    print(f"{point.percent:3.0f}  {point.type[:3]}  {point.amps:8.0f}",
          f" {seen.current.highest:7.0f}  {ground:5.0f}  {trip}")

worst = sweep.highest
print(f"\nHighest: {worst.amps:.0f} A, {worst.type} at {worst.percent:.0f}% of {line}")
