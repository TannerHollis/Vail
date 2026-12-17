"""Chapter 7: the sparse linear solver. Orders, factors, and solves by hand, and compares the result with a fault in Vail."""

from collections import defaultdict

import vail

AT = 3  # the faulted bus


def minimum_degree(neighbors: dict[int, set[int]]) -> list[int]:
    """The order that Vail takes: always the unknown with the fewest neighbors left, and the lowest number first."""
    left = {i: set(others) for i, others in neighbors.items()}
    order = []
    while left:
        v = min(left, key=lambda i: (len(left[i]), i))
        joined = left.pop(v)
        for u in joined:
            left[u] = (left[u] | joined) - {u, v}
        order.append(v)
    return order


def count(neighbors: dict[int, set[int]], order: list[int]) -> tuple[int, int, int]:
    """Entries of L and U together, multiplications to factor, and multiplications for one solution."""
    left = {i: set(others) for i, others in neighbors.items()}
    entries = work = 0
    for v in order:
        joined = left.pop(v)
        for u in joined:
            left[u] = (left[u] | joined) - {u, v}
        entries += 1 + 2 * len(joined)
        work += len(joined) ** 2
    return entries, work, entries - len(order)


def neighbors_of(matrix: dict[tuple[int, int], complex]) -> dict[int, set[int]]:
    out: dict[int, set[int]] = defaultdict(set)
    for i, j in matrix:
        out[i].update({j} - {i})
    return dict(out)


# --- The matrix of three unknowns ---
u22, u23, u33 = 3 - 1 / 4, 0 - 1 / 4, 2 - 1 / 4
l32 = u23 / u22
last = u33 - l32 * u23
y = [-1, 5 - 1 / 4, 0]
y[2] = 5 - 1 / 4 - l32 * y[1]
x3 = y[2] / last
x2 = (y[1] - u23 * x3) / u22
x1 = (y[0] + x2 + x3) / 4
print("Three unknowns, in the order 1, 2, 3")
print(f"  pivots 4, {u22:.4f}, {last:.4f}   solution {x1:.4f}, {x2:.4f}, {x3:.4f}")
print(f"In the order 2, 3, 1\n  pivots 3, 2, {4 - 1 / 3 - 1 / 2:.4f}   no fill-in")

# --- Positive-sequence admittances of the sample network ---
study = vail.sample("6-bus")
Y: dict[tuple[int, int], complex] = defaultdict(complex)
for line in study.lines:
    i, j = line.bus_from.id, line.bus_to.id
    series, half = 1 / complex(line.r1_pu, line.x1_pu), 0.5j * line.b1_pu
    Y[i, i] += series + half
    Y[j, j] += series + half
    Y[i, j] -= series
    Y[j, i] -= series
for t in study.transformers:
    i, j = t.bus_primary.id, t.bus_secondary.id
    series = 1 / complex(t.r1_pu, t.x1_pu)
    Y[i, i] += series
    Y[j, j] += series
    Y[i, j] -= series  # the 30 degrees of a delta don't change what a fault sees
    Y[j, i] -= series
for g in study.generators:
    Y[g.bus.id, g.bus.id] += 1 / complex(g.ra_pu, g.xd_sub_pu)
for s in study.shunts:
    Y[s.bus.id, s.bus.id] += complex(s.g_mw, s.b_mvar) / study.base_mva

links = neighbors_of(Y)
order = minimum_degree(links)
print(f"\nSix buses: {len(Y)} entries of 36. Order {order}")
for name, tried in (("1 to 6", [1, 2, 3, 4, 5, 6]), ("worst first", [3, 1, 2, 4, 5, 6]), ("minimum degree", order)):
    print(f"  {name:15} {count(links, tried)[0]:2} entries in L and U")

# --- Factor in that order. No entry is ever created, so only the diagonal changes. ---
pivot = {i: Y[i, i] for i in order}
b = {i: 1.0 + 0j if i == AT else 0j for i in order}
print("Pivots")
for at, v in enumerate(order):
    print(f"  bus {v}: {pivot[v]:.4f}")
    for u in order[at + 1:]:
        if (u, v) in Y:
            factor = Y[u, v] / pivot[v]
            pivot[u] -= factor * Y[v, u]
            b[u] -= factor * b[v]

# --- Back substitution: column AT of the inverse ---
z: dict[int, complex] = {}
for v in reversed(order):
    z[v] = (b[v] - sum(Y[v, u] * z[u] for u in z if (v, u) in Y)) / pivot[v]

fault = study.fault(study.buses[AT], "3LG", inverters=False)
print(f"Column {AT} of Z, and the voltage with a fault at bus {AT}")
print("  bus  Z by hand           |V| by hand  |V| in Vail")
for i in sorted(z):
    shown = abs(fault.buses[i].voltage.positive)
    print(f"  {i}    {z[i]:.6f}  {abs(1 - z[i] / z[AT]):.5f}      {shown:.5f}")
print(f"Z1 at bus {AT} in Vail: {fault.z1_pu:.6f}")

# --- Larger networks ---
print("\nNetwork          order            entries of L and U   factor    solve")


def report(name: str, net: dict[int, set[int]]) -> None:
    for how, tried in (("as numbered", sorted(net)), ("minimum degree", minimum_degree(net))):
        entries, work, solve = count(net, tried)
        print(f"{name:15}  {how:15} {entries:8,} of {len(net) ** 2:9,} {work:9,} {solve:8,}")
        name = ""


ieee = vail.sample("14-bus")
bus14: dict[int, set[int]] = defaultdict(set)
for i, j in [(x.bus_from.id, x.bus_to.id) for x in ieee.lines] + [(x.bus_primary.id, x.bus_secondary.id) for x in ieee.transformers]:
    bus14[i].add(j)
    bus14[j].add(i)
report("14 buses", bus14)
side = 30
grid = {r * side + c: {(r + a) * side + c + d for a, d in ((1, 0), (-1, 0), (0, 1), (0, -1)) if 0 <= r + a < side and 0 <= c + d < side}
        for r in range(side) for c in range(side)}
report("Grid of 900", grid)
