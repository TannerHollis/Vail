"""Shapes for the diagrams of the guide. Each make_NN.py in this folder draws the figures of one chapter:

    from kit import Figure, BLUE, SOFT
    f = Figure(640, 200)
    f.box(20, 20, 140, 50, "Document", "holds the study")
    f.arrow((160, 45), (220, 45), "changed()")
    f.save("document-flow")

Text can hold V_1, V_{ab} and x^2, which become subscripts and superscripts. Names such as GSU_T1 stay as they are.
"""

from __future__ import annotations

import html
import math
import re
from pathlib import Path

INK, SOFT, LINE, PAPER = "#202124", "#5f6368", "#dadce0", "#f8f9fa"
BLUE, GREEN, AMBER, RED, VIOLET, TEAL = "#1a73e8", "#188038", "#e37400", "#d93025", "#7627bb", "#00796b"
TINT = {BLUE: "#e8f0fe", GREEN: "#e6f4ea", AMBER: "#fef3e0", RED: "#fce8e6", VIOLET: "#f3e8fd", TEAL: "#e0f2f1", SOFT: "#f1f3f4", INK: "#ffffff"}
Point = tuple[float, float]


def n(v: float) -> str:
    return f"{v:.2f}".rstrip("0").rstrip(".")


def rich(text: str) -> str:
    """Escaped text with _ and ^ turned into shifted, smaller letters."""
    out, shift = [], 0.0
    for part in re.split(r"((?<![A-Za-z_][A-Za-z0-9'])[_^](?:\{[^}]*\}|[A-Za-z0-9+\-*]))", text):
        if len(part) > 1 and part[0] in "_^" and re.fullmatch(r"[_^](\{[^}]*\}|.)", part):
            down = 0.25 if part[0] == "_" else -0.38
            out.append(f'<tspan dy="{n(down - shift)}em" font-size="75%">{html.escape(part[1:].strip("{}"))}</tspan>')
            shift = down * 0.75  # em is now that of the full-size text
        elif part:
            move = f' dy="{n(-shift)}em"' if shift else ""
            out.append(f"<tspan{move}>{html.escape(part)}</tspan>" if move else html.escape(part))
            shift = 0.0
    return "".join(out)


class Figure:
    def __init__(self, width: float, height: float) -> None:
        self.width, self.height = width, height
        self.parts: list[str] = []
        self.heads: set[str] = set()

    # --- Basics

    def add(self, markup: str) -> None:
        self.parts.append(markup)

    def text(self, x: float, y: float, text: str, size: float = 12, color: str = INK, anchor: str = "middle", bold: bool = False,
             italic: bool = False, mono: bool = False, turn: float = 0) -> None:
        """Lines are separated by newlines; y is the middle of the first one."""
        style = (' font-weight="600"' if bold else "") + (' font-style="italic"' if italic else "")
        family = ' style="font-family:Consolas,monospace"' if mono else ""
        turned = f' transform="rotate({n(turn)} {n(x)} {n(y)})"' if turn else ""
        for i, line in enumerate(text.split("\n")):
            self.add(f'<text x="{n(x)}" y="{n(y + i * size * 1.32 + size * 0.35)}" font-size="{n(size)}" fill="{color}" '
                     f'text-anchor="{anchor}"{style}{family}{turned}>{rich(line)}</text>')

    def line(self, *points: Point, color: str = INK, width: float = 1.5, dash: str = "") -> None:
        d = "M" + " L".join(f"{n(x)} {n(y)}" for x, y in points)
        self.path(d, color, width, dash)

    def path(self, d: str, color: str = INK, width: float = 1.5, dash: str = "", fill: str = "none", opacity: float = 1) -> None:
        dashed = f' stroke-dasharray="{dash}"' if dash else ""
        shade = f' fill-opacity="{n(opacity)}"' if opacity < 1 else ""
        self.add(f'<path d="{d}" fill="{fill}"{shade} stroke="{color}" stroke-width="{n(width)}" stroke-linejoin="round"{dashed}/>')

    def head(self, at: Point, toward: float, color: str = INK, size: float = 8) -> None:
        """An arrowhead with its tip at a point; toward is an angle in radians."""
        x, y = at
        left, right = toward + math.pi - 0.42, toward + math.pi + 0.42
        self.add(f'<path d="M{n(x)} {n(y)} L{n(x + size * math.cos(left))} {n(y + size * math.sin(left))} '
                 f'L{n(x + size * math.cos(right))} {n(y + size * math.sin(right))} Z" fill="{color}"/>')

    def arrow(self, *points: Point, label: str = "", color: str = SOFT, width: float = 1.5, dash: str = "", both: bool = False,
              above: float = 10, size: float = 10.5) -> None:
        """A line with an arrowhead at its last point. The label goes above the middle of the longest part."""
        def angle(a: Point, b: Point) -> float:
            return math.atan2(b[1] - a[1], b[0] - a[0])

        def back(a: Point, b: Point) -> Point:
            return b[0] - 5 * math.cos(angle(a, b)), b[1] - 5 * math.sin(angle(a, b))

        shown = list(points)
        shown[-1] = back(points[-2], points[-1])
        if both:
            shown[0] = back(points[1], points[0])
        self.line(*shown, color=color, width=width, dash=dash)
        self.head(points[-1], angle(points[-2], points[-1]), color)
        if both:
            self.head(points[0], angle(points[1], points[0]), color)
        if label:
            a, b = max(zip(points, points[1:]), key=lambda s: math.dist(*s))
            x, y = (a[0] + b[0]) / 2, (a[1] + b[1]) / 2
            if abs(b[0] - a[0]) < abs(b[1] - a[1]):
                self.text(x + 7, y - (label.count("\n") * size * 0.66), label, size, SOFT, "start")
            else:
                self.text(x, y - above - label.count("\n") * size * 1.32, label, size, SOFT)

    def box(self, x: float, y: float, w: float, h: float, title: str = "", detail: str = "", color: str = BLUE, fill: str | None = None,
            size: float = 12.5, dash: str = "", mono: bool = False) -> None:
        """A rounded box with a title and, under it, smaller lines."""
        dashed = f' stroke-dasharray="{dash}"' if dash else ""
        self.add(f'<rect x="{n(x)}" y="{n(y)}" width="{n(w)}" height="{n(h)}" rx="6" fill="{fill or TINT.get(color, "#fff")}" '
                 f'stroke="{color}" stroke-width="1.3"{dashed}/>')
        lines = detail.split("\n") if detail else []
        titles = title.split("\n") if title else []
        small = size - 2.2
        total = len(titles) * size * 1.32 + len(lines) * small * 1.35
        top = y + h / 2 - total / 2 + size * 0.66
        if titles:
            self.text(x + w / 2, top, title, size, INK, bold=True, mono=mono)
        if lines:
            at = top + len(titles) * size * 1.32 - (size - small) * 0.6
            for i, line in enumerate(lines):
                self.text(x + w / 2, at + i * small * 1.35, line, small, SOFT)

    def group(self, x: float, y: float, w: float, h: float, title: str, color: str = SOFT) -> None:
        """A dashed frame around other shapes, with its title at the top left."""
        self.add(f'<rect x="{n(x)}" y="{n(y)}" width="{n(w)}" height="{n(h)}" rx="9" fill="none" stroke="{color}" stroke-width="1.1" stroke-dasharray="5 4"/>')
        self.text(x + 11, y + 14, title, 10.5, color, "start", bold=True)

    def dot(self, x: float, y: float, color: str = INK, r: float = 3) -> None:
        self.add(f'<circle cx="{n(x)}" cy="{n(y)}" r="{n(r)}" fill="{color}"/>')

    def circle(self, x: float, y: float, r: float, color: str = INK, width: float = 1.5, fill: str = "none", dash: str = "", opacity: float = 1) -> None:
        dashed = f' stroke-dasharray="{dash}"' if dash else ""
        self.add(f'<circle cx="{n(x)}" cy="{n(y)}" r="{n(r)}" fill="{fill}" fill-opacity="{n(opacity)}" stroke="{color}" stroke-width="{n(width)}"{dashed}/>')

    # --- Power system symbols

    def bus(self, x: float, y: float, length: float = 60, label: str = "", color: str = INK, flat: bool = False) -> None:
        """A bar centered on a point; upright unless flat."""
        half = length / 2
        ends = ((x - half, y), (x + half, y)) if flat else ((x, y - half), (x, y + half))
        self.line(*ends, color=color, width=4.5)
        if label:
            self.text(*((x, y - 14) if flat else (x, y - half - 11 - label.count("\n") * 14)), label, 11, INK)

    def impedance(self, a: Point, b: Point, label: str = "", color: str = INK, below: bool = False, body: float = 34) -> None:
        """A rectangle in the middle of a level or upright wire."""
        (x1, y1), (x2, y2) = a, b
        mx, my = (x1 + x2) / 2, (y1 + y2) / 2
        if abs(x2 - x1) >= abs(y2 - y1):
            self.line(a, (mx - body / 2, my), color=color)
            self.line((mx + body / 2, my), b, color=color)
            self.add(f'<rect x="{n(mx - body / 2)}" y="{n(my - 6)}" width="{n(body)}" height="12" fill="#fff" stroke="{color}" stroke-width="1.5"/>')
            if label:
                self.text(mx, my + (18 if below else -16 - 15 * label.count("\n")), label, 11.5, color)
        else:
            self.line(a, (mx, my - body / 2), color=color)
            self.line((mx, my + body / 2), b, color=color)
            self.add(f'<rect x="{n(mx - 6)}" y="{n(my - body / 2)}" width="12" height="{n(body)}" fill="#fff" stroke="{color}" stroke-width="1.5"/>')
            if label:
                self.text(mx + (-12 if below else 12), my - 7 * label.count("\n"), label, 11.5, color, "end" if below else "start")

    def source(self, x: float, y: float, label: str = "", color: str = INK, r: float = 13) -> None:
        self.circle(x, y, r, color, fill="#fff")
        s = r * 0.55
        self.path(f"M{n(x - s)} {n(y)} q{n(s / 2)} {n(-s)} {n(s)} 0 q{n(s / 2)} {n(s)} {n(s)} 0", color, 1.4)
        if label:
            self.text(x, y + r + 12, label, 11, INK)

    def current_source(self, x: float, y: float, label: str = "", color: str = INK, up: bool = True, r: float = 13) -> None:
        self.circle(x, y, r, color, fill="#fff")
        tip, tail = (y - r * 0.6, y + r * 0.6) if up else (y + r * 0.6, y - r * 0.6)
        self.line((x, tail), (x, tip + (3 if up else -3)), color=color)
        self.head((x, tip), -math.pi / 2 if up else math.pi / 2, color, 7)
        if label:
            self.text(x + r + 6, y, label, 11, INK, "start")

    def transformer(self, x: float, y: float, label: str = "", color: str = INK, r: float = 11, upright: bool = False) -> None:
        """Two circles that overlap, centered on a point. Wires meet it 1.65 r from the middle."""
        d = r * 0.65
        for s in (-d, d):
            self.circle(x if upright else x + s, y + s if upright else y, r, color)
        if label:
            self.text(x, y - r - 11, label, 11, INK)

    def ground(self, x: float, y: float, color: str = INK) -> None:
        for i, half in enumerate((9, 6, 3)):
            self.line((x - half, y + i * 4), (x + half, y + i * 4), color=color, width=1.5)

    def fault(self, x: float, y: float, label: str = "", color: str = RED) -> None:
        """A bolt with its tip at a point."""
        self.path(f"M{n(x)} {n(y)} l4 -13 l-5 1 l6 -14 l5 0 l-4 9 l5 -1 l-11 18 z", color, 0.5, fill=color)
        if label:
            self.text(x + 14, y - 20, label, 11, color, "start", bold=True)

    def breaker(self, x: float, y: float, color: str = BLUE, size: float = 9, closed: bool = True) -> None:
        self.add(f'<rect x="{n(x - size / 2)}" y="{n(y - size / 2)}" width="{n(size)}" height="{n(size)}" fill="{color if closed else "#fff"}" stroke="{color}" stroke-width="1.5"/>')

    # --- Plots

    def axes(self, x: float, y: float, w: float, h: float, xs: tuple[float, float], ys: tuple[float, float], xlabel: str = "", ylabel: str = "",
             xticks: list[float] | None = None, yticks: list[float] | None = None, logx: bool = False, logy: bool = False) -> "Axes":
        return Axes(self, x, y, w, h, xs, ys, xlabel, ylabel, xticks or [], yticks or [], logx, logy)

    def save(self, name: str) -> None:
        body = "\n".join(self.parts)
        svg = f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 {n(self.width)} {n(self.height)}" width="{n(self.width)}" font-family="Segoe UI, sans-serif">\n{body}\n</svg>\n'
        (Path(__file__).parent / f"{name}.svg").write_text(svg, encoding="utf-8")


class Axes:
    """A plotting area: at() turns values into places on the figure."""

    def __init__(self, f: Figure, x: float, y: float, w: float, h: float, xs: tuple[float, float], ys: tuple[float, float], xlabel: str, ylabel: str,
                 xticks: list[float], yticks: list[float], logx: bool, logy: bool) -> None:
        self.f, self.x, self.y, self.w, self.h, self.xs, self.ys, self.logx, self.logy = f, x, y, w, h, xs, ys, logx, logy
        f.add(f'<rect x="{n(x)}" y="{n(y)}" width="{n(w)}" height="{n(h)}" fill="#fff" stroke="{LINE}"/>')
        for v in xticks:
            px = self.at(v, ys[0])[0]
            f.line((px, y), (px, y + h), color="#eceff1", width=1)
            f.text(px, y + h + 11, f"{v:g}", 10, SOFT)
        for v in yticks:
            py = self.at(xs[0], v)[1]
            f.line((x, py), (x + w, py), color="#eceff1", width=1)
            f.text(x - 6, py, f"{v:g}", 10, SOFT, "end")
        if xlabel:
            f.text(x + w / 2, y + h + 28, xlabel, 11, SOFT)
        if ylabel:
            f.text(x - 36, y + h / 2, ylabel, 11, SOFT, turn=-90)

    def at(self, vx: float, vy: float) -> Point:
        def place(v: float, lo: float, hi: float, log: bool) -> float:
            return (math.log(v / lo) / math.log(hi / lo)) if log else (v - lo) / (hi - lo)

        return self.x + self.w * place(vx, *self.xs, self.logx), self.y + self.h * (1 - place(vy, *self.ys, self.logy))

    def plot(self, points: list[Point], color: str = BLUE, width: float = 2, dash: str = "") -> None:
        """A curve, cut at the edges of the area."""
        def inside(p: Point) -> bool:
            return min(self.xs) <= p[0] <= max(self.xs) and min(self.ys) <= p[1] <= max(self.ys)

        run: list[Point] = []
        for p in points:
            if inside(p):
                run.append(self.at(*p))
            elif run:
                if len(run) > 1:
                    self.f.line(*run, color=color, width=width, dash=dash)
                run = []
        if len(run) > 1:
            self.f.line(*run, color=color, width=width, dash=dash)
