"""Chapter 12: how far a zone reaches, by hand and with Vail."""
import vail

study = vail.sample("6-bus")
line1, line2, pv = study.lines[1], study.lines[2], study.inverters[1]
line_ohms = abs(complex(line1.r1_pu, line1.x1_pu)) * 138**2 / 100
print(f"The line has {line_ohms:.3f} ohms")
print(f"Zone 1 by hand covers {100 * 12.324 / line_ohms:.1f}% of the line")
print(f"Zone 2 without infeed reaches {100 * (19.25625 / line_ohms - 1):.1f}% into the next one")

# With infeed from SUBB_138. Reactances only: per unit, the fault at p of circuit 2 from SUBB_138.
x, x_unit, x_north = 0.08, 0.185, 0.21
p = 0.25
for step in range(1, 5):
    i1 = 1 / (1.25 * x + x_unit * (1 + 1.25 / (1 - p)))  # equation (12.9)
    infeed = (1 - 0.25 * x * i1) / x_north
    p = 0.25 * i1 / (i1 + infeed)
    print(f"  step {step}: I1 {i1:.4f}  infeed {infeed:.4f}  reach {100 * p:.2f}%")
print(f"Zone 2 with infeed, by hand: {100 * p:.1f}%, infeed factor {(i1 + infeed) / i1:.2f}")

found = study.find_coverage("RG1_SUBA_L1")
for row in found:
    if row.outages == (pv,) and row.element in ("Z1P", "Z2P") and row.line in (line1, line2):
        print(f"Vail, PV_BESS_1 out: {row.element} covers {row.percent:.1f}% of {row.line.name}")
print("Vail, the worst of all outages:")
for row in study.relays["RG1_SUBA_L1"].coverage():
    if row.element in ("Z1P", "Z2P", "Z2G") and row.own:
        out = row.outages[0].name if row.outages else "nothing"
        print(f"  {row.element} covers {row.percent:.1f}% with {out} out: {row.result}")
