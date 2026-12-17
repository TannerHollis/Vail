"""Chapter 12: how long a conductor and a transformer stand a fault, by hand and with Vail."""
import math

import vail

study = vail.sample("6-bus")
line = study.lines[1]
line.update(conductor_kcmil=336.4, conductor_metal="aluminum", conductor_start_c=75, conductor_limit_c=200)
i2t = 0.0125 * math.log10((200 + 228) / (75 + 228))
one_second = 336_400 * math.sqrt(i2t)
print(f"Conductor: (I/A)^2 t = {i2t:.6f}, {one_second:.0f} A for one second")
print(f"  at 12000 A: hand {(one_second / 12000) ** 2:.3f} s, Vail {line.damage_time(12000):.3f} s")

gsu = study.transformers[1]
gsu.update(self_cooled_mva=100)
rated = 100e3 / (math.sqrt(3) * 138)
most = gsu.damage_points()[-1][0]
print(f"Transformer: rated {rated:.1f} A, largest through fault {most:.0f} A or {most / rated:.2f} times")
print(f"  at 2000 A: hand {2 * (most / 2000) ** 2:.3f} s, Vail {gsu.damage_time(2000):.3f} s")
for amps, seconds in gsu.damage_points():
    print(f"  {amps:7.0f} A  {seconds:7.1f} s")
