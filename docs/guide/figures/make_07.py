import heapq

from kit import AMBER, BLUE, GREEN, INK, LINE, RED, SOFT, TEAL, VIOLET, Figure

LINKS = [(1, 2), (2, 3), (3, 4), (4, 5), (3, 6)]


def graph(links):
    out = {}
    for i, j in links:
        out.setdefault(i, set()).add(j)
        out.setdefault(j, set()).add(i)
    return out


def minimum_degree(net):
    left = {i: set(n) for i, n in net.items()}
    queue = [(len(n), i) for i, n in left.items()]
    heapq.heapify(queue)
    order = []
    while queue:
        d, v = heapq.heappop(queue)
        if v not in left or len(left[v]) != d:
            continue
        joined = left.pop(v)
        for u in joined:
            left[u] = (left[u] | joined) - {u, v}
            heapq.heappush(queue, (len(left[u]), u))
        order.append(v)
    return order


def filled(net, order):
    """Places of the entries that elimination creates, as pairs of unknowns."""
    left, new = {i: set(n) for i, n in net.items()}, set()
    for v in order:
        joined = left.pop(v)
        for u in joined:
            new |= {(u, w) for w in joined if w != u and w not in left[u]}
            left[u] = (left[u] | joined) - {u, v}
    return new


def pattern(f, x, y, cell, net, order, names=True, dot=None, fill=True):
    n, r = len(order), dot or cell * 0.28
    place = {v: i for i, v in enumerate(order)}
    f.add(f'<rect x="{x}" y="{y}" width="{n * cell}" height="{n * cell}" fill="#fff" stroke="{LINE}"/>')
    for i, v in enumerate(order):
        f.circle(x + (i + 0.5) * cell, y + (i + 0.5) * cell, r, BLUE, 0.1, BLUE)
        if names:
            f.text(x + (i + 0.5) * cell, y - 9, str(v), 10.5, SOFT)
            f.text(x - 9, y + (i + 0.5) * cell, str(v), 10.5, SOFT)
        for u in net[v]:
            f.circle(x + (place[u] + 0.5) * cell, y + (i + 0.5) * cell, r, BLUE, 0.1, BLUE)
    for u, v in filled(net, order) if fill else ():
        f.circle(x + (place[u] + 0.5) * cell, y + (place[v] + 0.5) * cell, r, RED, 0.1, RED)


six = graph(LINKS)

# The network and its matrix
f = Figure(660, 220)
at = {1: (40, 80), 2: (120, 80), 3: (200, 80), 4: (280, 80), 5: (360, 80), 6: (200, 160)}
for a, b in LINKS:
    if (a, b) != (2, 3):
        f.line(at[a], at[b], color=SOFT)
f.line((120, 76), (200, 76), color=SOFT)
f.line((120, 84), (200, 84), color=SOFT)
for i, (x, y) in at.items():
    f.circle(x, y, 14, BLUE, 1.5, "#e8f0fe")
    f.text(x, y, str(i), 12, bold=True)
for x, y, name in ((80, 62, "GSU_T1"), (160, 62, "two lines"), (240, 62, "AUTO_T2"), (320, 62, "230 kV line")):
    f.text(x, y, name, 10, SOFT)
f.text(212, 122, "solar tie", 10, SOFT, "start")
f.text(200, 24, "Buses and branches", 12, bold=True)
f.text(537, 12, "Entries of Y that aren't zero", 12, bold=True)
pattern(f, 450, 42, 28, six, [1, 2, 3, 4, 5, 6], fill=False)
f.save("07-pattern")

# Three orders
f = Figure(660, 220)
for x, title, order in ((30, "Bus 3 first: 8 + 16", [3, 1, 2, 4, 5, 6]), (250, "Order 1 to 6: 4 + 16", [1, 2, 3, 4, 5, 6]),
                        (470, "Minimum degree: 0 + 16", [1, 2, 5, 4, 3, 6])):
    f.text(x + 81, 12, title, 12, bold=True)
    pattern(f, x, 42, 27, six, order)
f.save("07-orders")

# A grid of 100 buses
side = 10
grid = {r * side + c: {(r + a) * side + c + d for a, d in ((1, 0), (-1, 0), (0, 1), (0, -1)) if 0 <= r + a < side and 0 <= c + d < side}
        for r in range(side) for c in range(side)}
f = Figure(660, 330)
for x, title, order in ((15, "As numbered", sorted(grid)), (345, "Minimum degree", minimum_degree(grid))):
    new = len(filled(grid, order))
    f.text(x + 150, 10, f"{title}: {new:,} new entries", 12, bold=True)
    pattern(f, x, 24, 3, grid, order, False, 1.25)
f.save("07-grid")

# The two triangles
f = Figure(660, 215)


def triangle(x, lower, color, name):
    pts = (f"M{x} 50 L{x} 150 L{x + 100} 150 Z" if lower else f"M{x} 50 L{x + 100} 50 L{x + 100} 150 Z")
    f.add(f'<rect x="{x}" y="50" width="100" height="100" fill="#fff" stroke="{LINE}"/>')
    f.path(pts, color, 1.3, fill=color, opacity=0.16)
    f.text(x + (32 if lower else 68), 118 if lower else 82, name, 15, color, bold=True)


def column(x, name, color=SOFT):
    f.add(f'<rect x="{x}" y="50" width="18" height="100" rx="3" fill="#f1f3f4" stroke="{color}"/>')
    f.text(x + 9, 100, name, 12, INK, bold=True)


f.text(165, 20, "1. Forward: from the top down", 12, bold=True)
triangle(70, True, BLUE, "L"); column(184, "y", AMBER); f.text(219, 100, "=", 15); column(236, "b")
f.arrow((54, 56), (54, 144), color=AMBER)
f.text(497, 20, "2. Backward: from the bottom up", 12, bold=True)
triangle(402, False, GREEN, "U"); column(516, "x", VIOLET); f.text(551, 100, "=", 15); column(568, "y", AMBER)
f.arrow((386, 144), (386, 56), color=VIOLET)
f.arrow((193, 156), (193, 190), (577, 190), (577, 156), label="", color=AMBER, dash="4 3")
f.text(385, 203, "y goes from the first step to the second", 10.5, SOFT)
f.save("07-triangles")

# What solves what
f = Figure(670, 330)
f.text(90, 12, "Study", 12, bold=True); f.text(320, 12, "Matrix", 12, bold=True); f.text(575, 12, "Solver", 12, bold=True)
rows = ((28, "Fault", "simulate_fault()", "Y_1, Y_2, Y_0", "one row for each bus", BLUE),
        (88, "Currents of a fault", "coupled lines", "Z_0 of the lines", "one row for each line", BLUE),
        (148, "Newton-Raphson", "each iteration", "Jacobian", "angles and voltages", GREEN),
        (208, "Fast decoupled", "each iteration", "B' and B''", "angles, then voltages", GREEN),
        (268, "DC power flow", "once", "B", "one row for each bus", GREEN))
for y, study, when, matrix, what, color in rows:
    f.box(10, y, 160, 48, study, when, color)
    f.arrow((170, y + 24), (235, y + 24))
    f.box(237, y, 166, 48, matrix, what, color, "#fff")
    f.arrow((403, y + 24), (450, y + 24), (450, 82 if color == BLUE else 232), (488, 82 if color == BLUE else 232))
f.box(490, 52, 170, 60, "SparseLUSolver", "<Complex>", BLUE)
f.box(490, 202, 170, 60, "SparseLUSolver", "<Real>", GREEN)
f.save("07-users")

# Threads
f = Figure(660, 250)
f.text(160, 12, "in_parallel(): one job at a time", 12, bold=True)
f.text(500, 12, "solve_unit_columns(): equal shares", 12, bold=True)
colors = (BLUE, GREEN, AMBER)


def jobs(x0, plan, scale):
    for t, row in enumerate(plan):
        y = 50 + t * 52
        f.text(x0 - 8, y + 14, f"Thread {t + 1}", 10.5, SOFT, "end")
        x = x0
        for job, length in row:
            f.add(f'<rect x="{x}" y="{y}" width="{length * scale - 3}" height="28" rx="4" fill="{("#e8f0fe", "#e6f4ea", "#fef3e0")[t]}" stroke="{colors[t]}"/>')
            f.text(x + length * scale / 2 - 1.5, y + 14, str(job), 11, bold=True)
            x += length * scale


jobs(75, [[(1, 5), (6, 3)], [(2, 2), (4, 3), (7, 3)], [(3, 3), (5, 2), (8, 2), (9, 2)]], 23)
jobs(410, [[(1, 2), (2, 2), (3, 2)], [(4, 2), (5, 2), (6, 2)], [(7, 2), (8, 2), (9, 2)]], 36)
f.arrow((75, 212), (300, 212), label="")
f.text(187, 226, "time", 10.5, SOFT)
f.arrow((410, 212), (635, 212))
f.text(522, 226, "time", 10.5, SOFT)
f.save("07-threads")

# The batch backend
f = Figure(670, 305)
f.box(220, 8, 230, 46, "execute_batched_faults()", "a list of faults, all with known Z", BLUE)
f.arrow((335, 54), (335, 78))
f.box(220, 80, 230, 46, "Wanted, and is there a GPU?", "with double precision", AMBER)
f.arrow((220, 103), (120, 103), (120, 148), color=GREEN)
f.text(168, 93, "yes", 10.5, GREEN)
f.arrow((450, 103), (550, 103), (550, 148), color=SOFT)
f.text(502, 93, "no", 10.5, SOFT)
f.box(20, 150, 200, 58, "OpenCL kernel", "one work item for each fault,\nin groups of 64", GREEN)
f.box(450, 150, 200, 58, "Processor", "64 faults or more: all cores,\notherwise one", TEAL)
f.arrow((220, 179), (450, 179), label="if any call fails", color=RED, dash="4 3")
f.box(220, 250, 230, 46, "Sequence and phase values", "currents and voltages at the fault", VIOLET)
f.arrow((120, 208), (120, 273), (220, 273))
f.arrow((550, 208), (550, 273), (450, 273))
f.save("07-batch")
