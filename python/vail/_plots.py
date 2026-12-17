"""Ready-made plots of power flows, fault sweeps and relays. They need matplotlib, which is only loaded when one is drawn."""

from __future__ import annotations

import itertools
from typing import TYPE_CHECKING, Any

from ._base import BranchBase, overcurrent_elements
from ._core import StudyError

if TYPE_CHECKING:
    from ._study import Study
    from .results import Fault, FaultPoint, PowerFlow, Sweep

# In this order, neighbors can be told apart with any kind of color vision.
_COLORS = ("#257de0", "#f47230", "#00b894", "#f2a600", "#ee7fac", "#008a17", "#6a4ce2", "#ec4647")
_MARKERS = ("o", "s", "^", "D", "v", "P", "X", "h")  # so that color is never the only difference
_BAD = "#d03b3b"
_TEXT, _MUTED, _GRID, _OTHERS = "#191919", "#666666", "#e4e4e4", "#c4c4c4"
_STYLE = {
    "figure.facecolor": "white", "axes.facecolor": "white", "figure.figsize": (7.4, 4.4), "font.size": 9.5,
    "axes.edgecolor": "#b8b8b8", "axes.labelcolor": _MUTED, "axes.titlesize": 11.5, "axes.titlelocation": "left", "axes.titlepad": 12,
    "axes.spines.top": False, "axes.spines.right": False, "axes.grid": True, "axes.axisbelow": True, "grid.color": _GRID, "grid.linewidth": 0.8,
    "text.color": _TEXT, "xtick.color": _MUTED, "ytick.color": _MUTED, "lines.linewidth": 2, "lines.markersize": 6.5,
    "legend.frameon": False, "legend.labelcolor": _TEXT, "figure.constrained_layout.use": True,
}
_MOST_NAMES = 30  # on an axis

SWEEP_VALUES = {
    "amps": "Fault current, A", "ground_amps": "Ground current, A", "ia": "Phase A current, A", "ib": "Phase B current, A",
    "ic": "Phase C current, A", "i0": "Zero-sequence current, A", "i1": "Positive-sequence current, A", "i2": "Negative-sequence current, A",
    "x_over_r": "X/R ratio",
}


def _pyplot() -> Any:
    try:
        import matplotlib.pyplot as plt
    except ImportError:
        raise StudyError("Plots need matplotlib, which this Python does not have. Install it with: python -m pip install matplotlib") from None
    return plt


def _limit(ax: Any, value: float, text: str, vertical: bool = False) -> None:
    (ax.axvline if vertical else ax.axhline)(value, color=_MUTED, linewidth=1.3, dashes=(6, 4), zorder=1)
    if vertical:
        ax.annotate(text, (value, 1), xycoords=("data", "axes fraction"), xytext=(3, 2), textcoords="offset points", color=_MUTED, fontsize=8.5)
    else:
        ax.annotate(text, (1, value), xycoords=("axes fraction", "data"), xytext=(4, 0), textcoords="offset points", va="center",
                    color=_MUTED, fontsize=8.5)


def voltages(flow: PowerFlow) -> Any:
    buses = [b for b in flow.buses if b.v_pu > 0.0]
    if not buses:
        raise StudyError("No bus has voltage, so there is nothing to plot.")
    plt = _pyplot()
    bad = [not b.v_min_pu <= b.v_pu <= b.v_max_pu for b in buses]
    with plt.rc_context(_STYLE):
        figure, ax = plt.subplots()
        figure.set_label("Voltages")  # names the tab in the window
        low, high = [b.v_min_pu for b in buses], [b.v_max_pu for b in buses]
        for limits, name in ((low, "Low limit"), (high, "High limit")):
            if len(set(low)) == len(set(high)) == 1:
                _limit(ax, limits[0], f"{name} {limits[0]:g}")
            else:  # each bus has its own
                ax.hlines(limits, [i - 0.45 for i in range(len(buses))], [i + 0.45 for i in range(len(buses))], color=_MUTED, linewidth=1.3,
                          zorder=1, label="Limits" if name == "Low limit" else None)
        size = 46 if len(buses) <= 200 else 14
        for wanted, color, marker, label in ((False, _COLORS[0], "o", "Within limits"), (True, _BAD, "D", "Outside limits")):
            at = [i for i, b in enumerate(bad) if b == wanted]
            if at:
                ax.scatter(at, [buses[i].v_pu for i in at], s=size, color=color, marker=marker, edgecolor="white", linewidth=0.8, zorder=3,
                           label=label)
        if len(ax.get_legend_handles_labels()[0]) > 1:
            ax.figure.legend(loc="outside lower left", ncols=3)
        if len(buses) <= _MOST_NAMES:
            many = len(buses) > 6
            ax.set_xticks(range(len(buses)), [b.name or str(b.id) for b in buses], rotation=45 if many else 0, ha="right" if many else "center")
            ax.grid(axis="x", visible=False)
        else:
            # There is no room to name every bus, so name the worst.
            ax.set_xticks([])
            ax.set_xlabel(f"{len(buses)} buses, in the order of the study")
            beyond = {i: max(b.v_min_pu - b.v_pu, b.v_pu - b.v_max_pu) for i, b in enumerate(buses) if bad[i]}
            for i in sorted(beyond, key=lambda i: beyond[i], reverse=True)[:8]:
                ax.annotate(buses[i].name or str(buses[i].id), (i, buses[i].v_pu), xytext=(5, 4), textcoords="offset points", fontsize=8)
        ax.set_ylabel("Voltage, per unit")
        ax.set_title(f"Bus voltages. {f'{sum(bad)} of {len(buses)} outside limits' if any(bad) else f'All {len(buses)} within limits'}")
        ax.margins(y=0.14)
    return ax


def loading(flow: PowerFlow, most: int = 25) -> Any:
    plt = _pyplot()
    rated = [b for b in flow.branches if b.loading_pct is not None]
    if not rated:
        raise StudyError("No line or transformer has a rating, so there is no loading to plot.")
    chosen = sorted(rated, key=lambda b: b.loading_pct or 0.0, reverse=True)[:most]
    with plt.rc_context(_STYLE):
        figure, ax = plt.subplots(figsize=(7.4, max(2.4, 1.2 + 0.27 * len(chosen))))
        figure.set_label("Loading")
        values = [b.loading_pct or 0.0 for b in chosen]
        bars = ax.barh(range(len(chosen)), values, height=0.62, color=[_BAD if v > 100.0 else _COLORS[0] for v in values])
        ax.bar_label(bars, [f"{v:.0f}" for v in values], padding=4, color=_TEXT, fontsize=8.5)
        _limit(ax, 100.0, "Rating 100 %", vertical=True)
        ax.set_yticks(range(len(chosen)), [b.name or f"{b.kind} {b.id}" for b in chosen])
        ax.invert_yaxis()
        ax.grid(axis="y", visible=False)
        ax.set_xlim(0, max(110.0, 1.08 * max(values)))
        ax.set_xlabel("Loading, percent of normal rating")
        over = sum((b.loading_pct or 0.0) > 100.0 for b in rated)
        which = f"The {len(chosen)} most loaded of {len(rated)} lines and transformers" if len(chosen) < len(rated) else "Line and transformer loading"
        ax.set_title(f"{which}. {f'{over} over rating' if over else 'None over rating'}", pad=18)
    return ax


def sweep(points: Sweep, x: str | None, y: str) -> Any:
    if y not in SWEEP_VALUES:
        raise StudyError(f"y should be one of {', '.join(SWEEP_VALUES)}.")
    if not len(points):
        raise StudyError("This sweep has no faults to plot.")
    along = all(p.percent is not None for p in points)
    x = x or ("percent" if along else "place")
    if x not in ("percent", "place"):
        raise StudyError('x should be "percent" or "place".')
    if x == "percent" and not along:
        raise StudyError('Some of these faults are not on a line, so they have no percent. Use x="place".')

    def line_of(p: FaultPoint) -> str:
        return str(p.at.line)  # type: ignore[union-attr]

    values = dict(zip(map(id, points), points.table()[y]))
    lines = {line_of(p) for p in points} if x == "percent" else set()
    types = {p.type for p in points}
    outages = {p.outage for p in points}
    series: dict[tuple[str, str, str], list[FaultPoint]] = {}
    for p in points:
        series.setdefault((line_of(p) if len(lines) > 1 else "", p.type, p.outage), []).append(p)

    def name(key: tuple[str, str, str]) -> str:
        line, type, outage = key
        parts = [line] if line else []
        if len(types) > 1:
            parts.append(type)
        if len(outages) > 1:
            parts.append(f"{outage} out" if outage else "All in service")
        return ", ".join(parts) or type

    # With many curves, color only those that matter and leave the rest as a gray background.
    colored = list(series)
    if len(colored) > len(_COLORS):
        top = max(series, key=lambda k: max(values[id(p)] for p in series[k]))
        bottom = min(series, key=lambda k: min(values[id(p)] for p in series[k]))
        normal = [k for k in series if not k[2]][:3] if len(outages) > 1 else []
        colored = list(dict.fromkeys([*normal, top, bottom]))
    others = [k for k in series if k not in colored]

    plt = _pyplot()
    with plt.rc_context(_STYLE):
        what = SWEEP_VALUES[y]
        subject = what.split(",")[0]
        if x == "percent":
            _, ax = plt.subplots()
            for i, key in enumerate([*others, *colored]):
                row = sorted(series[key], key=lambda p: p.percent or 0.0)
                at = [p.percent for p in row], [values[id(p)] for p in row]
                if key in others:
                    ax.plot(*at, color=_OTHERS, linewidth=1, label=f"{len(others)} others" if i == 0 else None)
                else:
                    n = colored.index(key)
                    ax.plot(*at, color=_COLORS[n], marker=_MARKERS[n], markeredgecolor="white", markeredgewidth=1, label=name(key), zorder=3)
            ax.set_xlabel("Distance along the line, percent" + (f" from {points[0].at.line.bus_from}" if len(lines) == 1 else ""))  # type: ignore[union-attr]
            ax.set_ylabel(what)
            title = f"{subject} along {next(iter(lines))}" if len(lines) == 1 else f"{subject} along {len(lines)} lines"
        else:
            highest: dict[str, float] = {}
            for p in points:
                highest[p.place] = max(highest.get(p.place, 0.0), values[id(p)])
            places = sorted(highest, key=lambda place: highest[place], reverse=True)
            shown = places[:_MOST_NAMES]
            row_of = {place: i for i, place in enumerate(shown)}
            _, ax = plt.subplots(figsize=(7.4, max(2.6, 1.4 + 0.27 * len(shown))))
            for i, key in enumerate([*others, *colored]):
                found = [p for p in series[key] if p.place in row_of]
                at = [values[id(p)] for p in found], [row_of[p.place] for p in found]
                if key in others:
                    ax.plot(*at, linestyle="", marker="|", color=_OTHERS, label=f"{len(others)} others" if i == 0 else None)
                else:
                    n = colored.index(key)
                    ax.plot(*at, linestyle="", marker=_MARKERS[n], color=_COLORS[n], markeredgecolor="white", markeredgewidth=1, markersize=8,
                            label=name(key), zorder=3)
            ax.set_yticks(range(len(shown)), shown)
            ax.invert_yaxis()
            ax.set_xlabel(what)
            title = f"{subject} at {len(places)} places" if len(shown) == len(places) else f"{subject}, the {len(shown)} highest of {len(places)} places"
        if len(series) > 1:
            ax.legend(loc="upper left", bbox_to_anchor=(1.01, 1.0), borderaxespad=0)
        elif not len(types) > 1:
            title += f", {next(iter(types))}"
        ax.set_title(title)
        ax.figure.set_label(title)
        low, high = min(values.values()), max(values.values())
        if high >= 1000.0:
            (ax.yaxis if x == "percent" else ax.xaxis).set_major_formatter("{x:,.0f}")
        if x == "percent" and low < 0.6 * high:  # otherwise starting at zero would flatten the curve
            ax.set_ylim(bottom=0)
    return ax


def curves(study: Study, elements: Any, fault: Fault | None, base_kv: float | None) -> Any:
    items = list(elements) if isinstance(elements, (list, tuple, set)) else [elements]
    branches = [b for b in items if isinstance(b, BranchBase)]
    if any(b.study is not study for b in branches):
        raise StudyError("This line or transformer belongs to another study.")
    chosen = overcurrent_elements(study, [i for i in items if not isinstance(i, BranchBase)])
    if not chosen and not branches:
        raise StudyError("There are no curves to plot.")
    if len(chosen) > len(_COLORS):
        raise StudyError(f"A plot of {len(chosen)} curves cannot be read. Choose up to {len(_COLORS)}.")
    damage = [(b, *b._damage()) for b in branches]
    base = base_kv or (chosen[0].relay.bus.base_kv if chosen else damage[0][2])
    drawn = []
    for e in chosen:
        scale = e.relay.bus.base_kv / base  # the same power is fewer amps at a higher voltage
        points = [(amps * scale, seconds) for amps, seconds in e.curve_points(1e6)]
        if not points:
            raise StudyError(f"{e} has no curve yet. Set its pickup_sec_amps.")
        seen = None
        if fault is not None and e.relay in fault.relays:
            seen = next((r for r in fault.relays[e.relay].elements if r.element == e.name and r.kind == "overcurrent"), None)
        drawn.append((e, points, seen, scale))

    plt = _pyplot()
    with plt.rc_context(_STYLE):
        _, ax = plt.subplots(figsize=(7.4, 7.0))
        starts = [points[0][0] for _, points, _, _ in drawn] or [points[0][0] * kv / base for _, points, kv, _ in damage]
        currents = [seen.amps * scale for _, _, seen, scale in drawn if seen is not None and seen.amps]
        ax.set(xscale="log", yscale="log", ylim=(0.01, 1000.0), xlim=(0.5 * min([*starts, *(a for a in currents if a > 0.1 * min(starts))]),
                                                                       max(20.0 * max(starts), 1.5 * max(currents, default=0.0))))
        handles = []
        for n, (e, points, seen, scale) in enumerate(drawn):
            # Relays with the same settings have the same curve. They share the line in turns, so that each can be seen.
            same = [i for i, other in enumerate(drawn) if other[1] == points]
            turn, turns = same.index(n), len(same)
            dashes: Any = (6 * (turns - turn), (6, 6 * (turns - 1))) if turns > 1 else "-"
            time = None if seen is None else seen.time_sec
            said = "" if fault is None or seen is None else f"  {time:.3f} s" if time is not None else \
                "  does not operate" if seen.direction_ok else "  fault is behind it"
            ax.plot(*zip(*points), color=_COLORS[n], label=f"{e}{said}", linestyle=dashes, dash_capstyle="butt", zorder=3)
            handles.append(plt.Line2D([], [], color=_COLORS[n], label=f"{e}{said}"))
            if time is not None:
                ax.plot([seen.amps * scale], [time], linestyle="", marker=_MARKERS[n], markersize=8, color=_COLORS[n], markeredgecolor="white",  # type: ignore[union-attr, operator]
                        markeredgewidth=1.2, zorder=4)
        for style, (b, points, kv, shift) in zip(itertools.cycle(("-", (0, (6, 2)), (0, (2, 1.5)))), damage):
            amps = _branch_amps(b, kv, fault)
            time = None if amps is None else b.damage_time(amps)
            label = f"{b} damage" + ("" if fault is None else "  not reached" if time is None else f"  {time:.3f} s")
            ax.plot([a * kv / base for a, _ in points], [t for _, t in points], color=_TEXT, linewidth=2.4, linestyle=style, zorder=2)
            handles.append(plt.Line2D([], [], color=_TEXT, linewidth=2.4, linestyle=style, label=label))
            if shift:
                ax.plot([a * shift * kv / base for a, _ in points], [t for _, t in points], color=_TEXT, linewidth=1, linestyle=":", zorder=2)
                handles.append(plt.Line2D([], [], color=_TEXT, linewidth=1, linestyle=":", label="  ground fault seen from the delta side"))
            if time is not None:
                ax.plot([amps * kv / base], [time], linestyle="", marker="s", markersize=8, color=_TEXT, markeredgecolor="white", zorder=4)  # type: ignore[operator]
            low, high = ax.get_xlim()
            # A conductor's curve goes on to currents no system has. One second is far enough.
            far = max(a for a, t in points if t >= 1.0) * kv / base
            ax.set_xlim(min(low, 0.5 * points[0][0] * (shift or 1.0) * kv / base), max(high, 1.5 * far))
        ax.grid(which="minor", linewidth=0.4)
        for axis in (ax.xaxis, ax.yaxis):
            axis.set_major_formatter("{x:,g}")
        ax.set_xlabel(f"Primary amps at {base:g} kV")
        ax.set_ylabel("Seconds")
        ax.legend(handles=handles, loc="upper right", frameon=True, facecolor="white", edgecolor=_GRID, framealpha=0.95)
        ax.set_title("Time-current curves" + (f", {fault.type} at {fault.place}" if fault is not None else ""))
        ax.figure.set_label("Curves")
    return ax


def times(items: list[Any], along: list[Any], fault: Fault) -> Any:
    if len(items) > len(_COLORS):
        raise StudyError(f"A plot of {len(items)} relays cannot be read. Choose up to {len(_COLORS)}.")
    sizes = [abs(complex(line.r1_pu, line.x1_pu)) for line, _, _ in along]
    total = sum(sizes)
    shares = [max(size / total if total else 1.0, 0.2) for size in sizes]  # so that a short line after a long one can be read
    starts = [100.0 * s / sum(shares) for s in itertools.accumulate(shares, initial=0.0)]

    def place(n: int, percent: float) -> float:
        return starts[n] + (starts[n + 1] - starts[n]) * percent / 100.0

    plt = _pyplot()
    with plt.rc_context(_STYLE):
        _, ax = plt.subplots()
        slowest = [0.0]
        for i, item in enumerate(items):
            at: list[float] = []
            seconds: list[float] = []
            for n, (_, _, places) in enumerate(along):
                for percent, trips in places:
                    at.append(place(n, percent))
                    seconds.append(float("nan") if trips[i] is None else trips[i][0])
                at.append(starts[n + 1])  # a break between lines
                seconds.append(float("nan"))
            found = [s for s in seconds if s == s]
            slowest += [s for s in found if s <= 1000.0] or found[:1] and [min(found)]
            ax.plot(at, seconds, color=_COLORS[i], linestyle=("-", (0, (6, 2)), (0, (2, 1.5)))[i % 3], zorder=3,
                    label=str(item) if found else f"{item}  does not trip")
        # A logarithmic scale has no zero, and zone 1 trips in no time. So it is linear below 0.01 s.
        ax.set_yscale("symlog", linthresh=0.01, linscale=0.45, subs=range(2, 10))
        ax.set(xlim=(0, 100), ylim=(-0.002, max(2.0 * max(slowest), 1.0)))
        ax.yaxis.set_major_formatter("{x:,g}")
        ax.grid(which="minor", axis="y", linewidth=0.4)
        ticks = [(place(n, p), f"{p}%") for n in range(len(along)) for p in ((20, 40, 60, 80) if len(along) < 4 else (50,))]
        ax.set_xticks([x for x, _ in ticks], [text for _, text in ticks])
        ends = [line.bus_from if from_first else line.bus_to for line, from_first, _ in along]
        ends.append(along[-1][0].bus_to if along[-1][1] else along[-1][0].bus_from)
        for x, bus in zip(starts, ends):
            ax.axvline(x, color=_MUTED, linewidth=1, zorder=1)
            ax.annotate(str(bus), (x, 0), xycoords=("data", "axes fraction"), xytext=(0, -24), textcoords="offset points", ha="center", va="top", fontsize=8.5)
        asked = fault._asked
        for n, (line, from_first, _) in enumerate(along):
            if asked is not None and asked.fault[0] == 1 and asked.fault[3] == line.id:
                x = place(n, asked.fault[4] if from_first else 100.0 - asked.fault[4])
                ax.axvline(x, color=_BAD, linewidth=1.2, dashes=(5, 4), zorder=2)
        ax.set_xlabel(", then ".join(str(line) for line, _, _ in along), labelpad=18)
        ax.set_ylabel("Relay time, seconds")
        ax.legend(loc="upper left", bbox_to_anchor=(1.01, 1.0), borderaxespad=0)
        ax.set_title(f"Trip time by distance, {fault.type}")
        ax.figure.set_label("Time by distance")
    return ax


def _branch_amps(branch: Any, kv: float, fault: Fault | None) -> float | None:
    """The largest phase current in it, at the voltage of its damage curve."""
    if fault is None or branch not in fault.branches:
        return None
    first, second = (branch.bus_from, branch.bus_to) if branch.kind == "line" else (branch.bus_primary, branch.bus_secondary)
    return max(abs(amps) * bus.base_kv / kv for end, bus in zip(fault.branches[branch].ends, (first, second)) if end is not None
               for amps in (end.a, end.b, end.c))


def reach(relay: Any, fault: Fault | None, blinders: bool = False, trajectory: bool = False) -> Any:
    zones = [(z, z.outline(whole=blinders)) for z in relay.zones if z.enabled and (z.device is None or z.device.in_service)]
    zones = [(z, outline) for z, outline in zones if outline]
    if not zones:
        raise StudyError(f"{relay} has no distance zones with a reach.")
    if trajectory and fault is None:
        raise StudyError("A trajectory needs a fault on a line.")
    plt = _pyplot()
    with plt.rc_context(_STYLE):
        _, ax = plt.subplots(figsize=(8.2, 6.4))
        for (z, outline), color in zip(zones, itertools.cycle(_COLORS)):
            closed = [*outline, outline[0]]
            # Phase and ground zones often have the same shape, so one shows through the gaps of the other.
            ax.plot([p.real for p in closed], [p.imag for p in closed], color=color, linestyle=(0, (4, 3)) if z.loop_type == "ground" else "-",
                    label=f"{z.name}, {z.delay_sec:g} s", zorder=4 if z.loop_type == "ground" else 3)
            limits = z.load_limits() if blinders else []
            if limits:
                trips = z.outline()
                ax.fill([p.real for p in trips], [p.imag for p in trips], color=color, alpha=0.12, linewidth=0)
            for line in limits:  # as an artist, because they go on without end and should not stretch the axes
                ax.add_artist(plt.Line2D([p.real for p in line], [p.imag for p in line], color=color, linewidth=1.1, linestyle="-."))
        branch = relay.branch
        if branch.kind == "line":
            end = complex(branch.r1_pu, branch.x1_pu) * relay.bus.base_kv ** 2 / relay.study.base_mva
            ax.plot([0, end.real], [0, end.imag], color=_TEXT, linewidth=2.2, zorder=5, label=str(branch))
        loops: dict[complex, list[str]] = {}
        if fault is not None and relay in fault.relays:
            points = [p for _, outline in zones for p in outline]
            room = 3.0 * max(abs(p) for p in points)
            for e in fault.relays[relay].elements:
                if e.ohms is not None and abs(e.ohms) <= room:
                    names = loops.setdefault(complex(round(e.ohms.real, 3), round(e.ohms.imag, 3)), [])
                    if e.loop not in names:
                        names.append(e.loop)
        for z1, names in loops.items():
            ax.plot([z1.real], [z1.imag], linestyle="", marker="X", markersize=9, color=_BAD, markeredgecolor="white", zorder=6)
            ax.annotate(", ".join(names), (z1.real, z1.imag), xytext=(8, -3), textcoords="offset points", zorder=6)
        drawn: list[list[tuple[float, complex]]] = []
        for z, _ in zones if trajectory else ():
            for piece in z._trajectory(fault):
                if any(len(piece) == len(d) and all(abs(p[1] - q[1]) < 1e-3 * (1 + abs(q[1])) for p, q in zip(piece, d)) for d in drawn):
                    continue  # phase and ground loops measure the same for a 3LG
                drawn.append(piece)
                ax.add_artist(plt.Line2D([p.real for _, p in piece], [p.imag for _, p in piece], color=_BAD, linewidth=1.2, alpha=0.6, zorder=5.5))
                for percent, p in piece:
                    if percent % 10 == 0:
                        ax.add_artist(plt.Line2D([p.real], [p.imag], linestyle="", marker=".", markersize=6, color=_BAD, zorder=5.6))
                        ax.annotate(f"{percent:.0f}%", (p.real, p.imag), xytext=(-6, 0), textcoords="offset points", ha="right", va="center",
                                    fontsize=7, annotation_clip=True, zorder=5.6)
        ax.axhline(0, color="#b8b8b8", linewidth=1)
        ax.axvline(0, color="#b8b8b8", linewidth=1)
        ax.set_aspect("equal", adjustable="datalim")
        ax.set_xlabel("R, primary ohms")
        ax.set_ylabel("X, primary ohms")
        ax.legend(loc="upper left", bbox_to_anchor=(1.01, 1.0))
        seen = f", {fault.type} at {fault.place}" if fault is not None else ""
        ax.set_title(f"Reach of {relay}{seen}" + ("" if loops or fault is None else ": out of reach"))
        ax.figure.set_label(f"Reach of {relay}")
    return ax
