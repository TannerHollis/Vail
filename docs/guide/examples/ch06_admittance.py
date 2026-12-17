"""Chapter 6: build the admittance matrices of the sample network, and compare their inverses with Vail."""

import numpy as np

import vail

study = vail.sample("6-bus")
index = {bus.id: i for i, bus in enumerate(study.buses)}
n = len(index)


def stamp(y, i, j, series, shunt_i=0j, shunt_j=0j):
    """Add a branch between two buses."""
    y[i, i] += series + shunt_i
    y[j, j] += series + shunt_j
    y[i, j] -= series
    y[j, i] -= series


def star_to_mesh(zp, zs, zt):
    """Remove the middle of a T: the series branch, and what is left to ground on each side."""
    total = zp * zs + zs * zt + zt * zp
    return zt / total, zs / total, zp / total


def matrix(sequence: int, sources: bool) -> np.ndarray:
    y = np.zeros((n, n), complex)
    for line in study.lines:
        i, j = index[line.bus_from.id], index[line.bus_to.id]
        if sequence:
            charging = 0.5j * line.b1_pu
            stamp(y, i, j, 1 / complex(line.r1_pu, line.x1_pu), charging, charging)
        else:
            y[i, i] += 0.5j * line.b0_pu
            y[j, j] += 0.5j * line.b0_pu

    if not sequence:  # all lines together, because of the mutual coupling
        lines = list(study.lines)
        z = np.diag([complex(x.r0_pu, x.x0_pu) for x in lines])
        for pair in study.mutuals:
            p, q = lines.index(pair.line1), lines.index(pair.line2)
            z[p, q] = z[q, p] = complex(pair.rm0_pu, pair.xm0_pu)
        ends = np.zeros((n, len(lines)))
        for k, line in enumerate(lines):
            ends[index[line.bus_from.id], k], ends[index[line.bus_to.id], k] = 1, -1
        y += ends @ np.linalg.inv(z) @ ends.T

    for x in study.transformers:
        i, j = index[x.bus_primary.id], index[x.bus_secondary.id]
        if sequence:
            stamp(y, i, j, 1 / complex(x.r1_pu, x.x1_pu))
        elif x.conn_secondary.startswith("delta"):
            y[i, i] += 1 / complex(x.r0_pu, x.x0_pu)
        else:
            half = complex(x.r0_pu, x.x0_pu) / 2
            stamp(y, i, j, *star_to_mesh(half, half, complex(x.r0_tertiary_pu, x.x0_tertiary_pu)))

    for shunt in study.shunts:
        y[index[shunt.bus.id], index[shunt.bus.id]] += 1j * shunt.b_mvar / study.base_mva
    if sources:
        for g in study.generators:
            z1, z2 = complex(g.ra_pu, g.xd_sub_pu), complex(g.r2_pu, g.x2_pu)
            z0 = complex(g.r0_pu + 3 * g.rn_pu, g.x0_pu + 3 * g.xn_pu)
            y[index[g.bus.id], index[g.bus.id]] += 1 / (z0, z1, z2)[sequence]
    return y


y = matrix(1, sources=False)
print("Row of bus 3 for power flow")
for bus in study.buses:
    print(f"  Y[3,{bus.id}] = {y[index[3], index[bus.id]]:10.4f}")

fault = study.fault(study.buses[3], "1LG")
print("\nImpedance that a fault at bus 3 sees, per unit")
for sequence, theirs in ((1, fault.z1_pu), (2, fault.z2_pu), (0, fault.z0_pu)):
    mine = np.linalg.inv(matrix(sequence, sources=True))[index[3], index[3]]
    print(f"  Z{sequence}  by hand {mine:.6f}   Vail {theirs:.6f}")

# An autotransformer with a reactor in its neutral, behind a source
small = vail.new()
high, low = small.buses.add(name="HIGH", base_kv=230, type="Slack"), small.buses.add(name="LOW", base_kv=138)
small.generators.add(high, xd_sub_pu=0.1, x2_pu=0.1, x0_pu=0.05)
auto = small.transformers.add(high, low, x1_pu=0.05, x0_pu=0.045, conn_primary="auto", conn_secondary="auto")
print("\nZ0 on the low side of an autotransformer, per unit")
for xn in (0, 0.02):
    auto.xg_primary_pu = xn
    hand = 0.05 + 0.045 + 3 * xn * (1 - 230 / 138) ** 2
    print(f"  Xn = {xn:.2f}: by hand {hand:.5f}   Vail {small.fault(low, '1LG').z0_pu.imag:.5f}")
