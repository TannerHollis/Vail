"""Ready-made plots of power flows and fault sweeps. They need matplotlib, which is only loaded when one is drawn."""

from __future__ import annotations

from typing import TYPE_CHECKING, Any

from ._core import StudyError

if TYPE_CHECKING:
    from .results import FaultPoint, PowerFlow, Sweep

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
