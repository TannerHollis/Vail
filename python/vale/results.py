"""Results of power flow and fault studies.

Results are a record of one solution. Changing the study afterwards does not change them.
"""

from __future__ import annotations

import cmath
import math
from dataclasses import dataclass, field
from typing import TYPE_CHECKING, Any, Generic, Iterator, Literal, TypeVar

from ._base import Equipment, LinePoint
from ._core import StudyError
from .table import Table

if TYPE_CHECKING:
    from ._study import Study

R = TypeVar("R")
_A = cmath.rect(1.0, math.radians(120.0))


class Phasors:
    """A three-phase quantity, kept as its zero, positive and negative sequence parts."""

    __slots__ = ("zero", "positive", "negative")

    def __init__(self, zero: complex, positive: complex, negative: complex) -> None:
        self.zero = zero
        self.positive = positive
        self.negative = negative

    @property
    def a(self) -> complex:
        """Phase A."""
        return self.zero + self.positive + self.negative

    @property
    def b(self) -> complex:
        """Phase B."""
        return self.zero + _A * _A * self.positive + _A * self.negative

    @property
    def c(self) -> complex:
        """Phase C."""
        return self.zero + _A * self.positive + _A * _A * self.negative

    @property
    def residual(self) -> complex:
        """The sum of the three phases. For a current, this is the ground current."""
        return 3.0 * self.zero

    @property
    def highest(self) -> float:
        """Size of the largest phase."""
        return max(abs(self.a), abs(self.b), abs(self.c))

    @property
    def lowest(self) -> float:
        """Size of the smallest phase."""
        return min(abs(self.a), abs(self.b), abs(self.c))

    def __mul__(self, factor: complex) -> Phasors:
        return Phasors(self.zero * factor, self.positive * factor, self.negative * factor)

    __rmul__ = __mul__

    def __add__(self, other: Phasors) -> Phasors:
        return Phasors(self.zero + other.zero, self.positive + other.positive, self.negative + other.negative)

    def __neg__(self) -> Phasors:
        return self * -1.0

    def __repr__(self) -> str:
        return f"<Phasors A {polar(self.a)}, B {polar(self.b)}, C {polar(self.c)}>"


def angle(value: complex) -> float:
    """Angle of a phasor, degrees."""
    return math.degrees(cmath.phase(value))


def polar(value: complex) -> str:
    """A phasor as text, such as 1.02∠-30.0°."""
    return f"{abs(value):.4g}∠{angle(value) if value else 0.0:.1f}°"


class Results(Generic[R]):
    """Results for each item, looked up by the item, or by its number or name where those are clear."""

    __slots__ = ("_what", "_rows", "_kinds")

    def __init__(self, what: str, kinds: tuple[str, ...], rows: dict[tuple[str, int], R]) -> None:
        self._what = what
        self._kinds = kinds
        self._rows = rows

    def __getitem__(self, item: Equipment | int | str) -> R:
        if isinstance(item, Equipment):
            if item.kind not in self._kinds:
                raise StudyError(f"{item} is a {item.kind}. These are {self._what} results.")
            if item._key in self._rows:
                return self._rows[item._key]
            raise StudyError(f"There is no result for {item}. It was out of service, or not in the study, when this was solved.")
        by_name = isinstance(item, str)
        found = [row for (_, id), row in self._rows.items() if (row.name if by_name else id) == item]  # type: ignore[attr-defined]
        if len(found) == 1:
            return found[0]
        if found:
            raise StudyError(f"{len(found)} {self._what} results match {item!r}. Use the equipment itself, such as study.lines[{item!r}].")
        raise StudyError(f"There is no {self._what} result for {item!r}.")

    def __contains__(self, item: object) -> bool:
        return isinstance(item, Equipment) and item._key in self._rows

    def __iter__(self) -> Iterator[R]:
        return iter(self._rows.values())

    def __len__(self) -> int:
        return len(self._rows)

    def __repr__(self) -> str:
        return f"<{len(self)} {self._what} results>"


# --- Power flow ---------------------------------------------------------------


@dataclass(frozen=True)
class BusFlow:
    """A bus in a solved power flow."""

    kind: str
    id: int
    name: str
    v_pu: float
    """Voltage, per unit."""
    angle_deg: float
    """Voltage angle, degrees."""
    kv: float
    """Line-to-line voltage, kV."""
    generation_mw: float
    """Real power generated at the bus, MW."""
    generation_mvar: float
    """Reactive power generated at the bus, Mvar."""
    load_mw: float
    """Real power used at the bus, MW."""
    load_mvar: float
    """Reactive power used at the bus, Mvar."""
    v_min_pu: float
    """Lowest acceptable voltage, per unit."""
    v_max_pu: float
    """Highest acceptable voltage, per unit."""

    @property
    def voltage(self) -> complex:
        """Voltage phasor, per unit."""
        return cmath.rect(self.v_pu, math.radians(self.angle_deg))


@dataclass(frozen=True)
class BranchFlow:
    """A line or transformer in a solved power flow. Power is counted into the branch, as MW + j Mvar."""

    kind: str
    id: int
    name: str
    ends_mva: tuple[complex, ...]
    """Power into each end: from and to, or primary, secondary and tertiary."""
    loading_pct: float | None
    """Percent of the normal rating, or None where there is no rating."""

    @property
    def mw(self) -> float:
        """Real power into the first end, MW."""
        return self.ends_mva[0].real

    @property
    def mvar(self) -> float:
        """Reactive power into the first end, Mvar."""
        return self.ends_mva[0].imag

    @property
    def mva(self) -> float:
        """Apparent power into the first end, MVA."""
        return abs(self.ends_mva[0])

    @property
    def losses_mw(self) -> float:
        """Real power lost in the branch, MW."""
        return sum(self.ends_mva).real


@dataclass(frozen=True)
class Asked:
    """What a result was solved for, so that the window can show it."""

    study: Study
    edits: int
    """How many changes the study had seen."""
    conditions: tuple[Any, ...]
    fault: tuple[Any, ...] | None = None
    from_power_flow: bool = False
    inverters: bool = True

    def as_case(self) -> dict[str, Any]:
        """The same request as a case in a study file."""
        load, generation, outages, (method, flat_start, iterations, tolerance, q_limits, taps) = self.conditions
        kinds = ("bus", "line", "transformer", "transformer3", "generator", "inverter", "load", "shunt")
        case = {"load_scale": load, "generation_scale": generation, "outages": [{"kind": kinds.index(k), "id": i} for k, i in outages]}
        if self.fault is None:
            case.update(method=method, flat_start=flat_start, max_iterations=iterations, tolerance_pu=tolerance, q_limits=q_limits,
                        tap_changers=taps)
            return {"power_flow_cases": [case]}
        where, type, bus, line, percent, r_ohm, x_ohm = self.fault
        case.update(where=where, type=type, bus_id=bus, line_id=line, percent=percent, r_ohm=r_ohm, x_ohm=x_ohm,
                    from_power_flow=self.from_power_flow, inverters=self.inverters)
        return {"fault_cases": [case]}


@dataclass(frozen=True, repr=False)
class PowerFlow:
    """A power flow solution."""

    converged: bool
    """False means no solution was found. The other numbers are then only the last attempt."""
    iterations: int
    """Iterations it took."""
    tap_changes: int
    """Adjustments made by automatic tap changers."""
    mismatch_mw: float
    """Largest real power error left at any bus, MW."""
    mismatch_mvar: float
    """Largest reactive power error left at any bus, Mvar."""
    generation_mw: float
    """Total generation, MW."""
    generation_mvar: float
    """Total reactive generation, Mvar."""
    load_mw: float
    """Total load, MW."""
    load_mvar: float
    """Total reactive load, Mvar."""
    losses_mw: float
    """Total real power losses, MW."""
    buses: Results[BusFlow]
    """Voltage, generation and load at each bus."""
    branches: Results[BranchFlow]
    """Flow in each line and transformer."""
    _asked: Asked | None = field(default=None, compare=False, kw_only=True)

    def bus_table(self) -> Table:
        """One row per bus."""
        names = ("id", "name", "v_pu", "angle_deg", "kv", "generation_mw", "generation_mvar", "load_mw", "load_mvar")
        return Table(names, ([getattr(b, n) for n in names] for b in self.buses))

    def branch_table(self) -> Table:
        """One row per line and transformer."""
        names = ("kind", "id", "name", "mw", "mvar", "mva", "loading_pct", "losses_mw")
        return Table(names, ([getattr(b, n) for n in names] for b in self.branches))

    def plot(self, what: Literal["voltages", "loading"] = "voltages") -> Any:
        """Plot the bus voltages against their limits, or the most loaded lines and transformers.

        Returns the matplotlib axes, to change or save: flow.plot().figure.savefig("voltages.png")
        """
        from . import _plots

        if what not in ("voltages", "loading"):
            raise StudyError('what should be "voltages" or "loading".')
        if not self.converged:
            raise StudyError("This power flow has no solution to plot.")
        return _plots.voltages(self) if what == "voltages" else _plots.loading(self)

    def __repr__(self) -> str:
        if not self.converged:
            return f"<PowerFlow: not converged after {self.iterations} iterations>"
        return f"<PowerFlow: converged, load {self.load_mw:.1f} MW, losses {self.losses_mw:.2f} MW>"


# --- Faults -------------------------------------------------------------------


@dataclass(frozen=True, repr=False)
class FaultPoint:
    """The current and voltage at a fault."""

    at: Equipment | LinePoint
    """The bus or the point on a line that is faulted."""
    place: str
    """The same place, as text."""
    type: str
    """Type of fault, with its phases."""
    outage: str
    """What was out of service for this fault, or nothing."""
    base_kv: float
    """Nominal line-to-line voltage at the fault, kV."""
    current: Phasors
    """Current into the fault, amps."""
    voltage: Phasors
    """Voltage to ground at the fault, per unit."""
    z0_pu: complex
    """Zero-sequence impedance seen from the fault, per unit on the system MVA base."""
    z1_pu: complex
    """Positive-sequence impedance seen from the fault, per unit on the system MVA base."""
    z2_pu: complex
    """Negative-sequence impedance seen from the fault, per unit on the system MVA base."""
    x_over_r: float
    """X/R ratio at the fault."""
    _asked: Asked | None = field(default=None, compare=False, kw_only=True)

    @property
    def amps(self) -> float:
        """Largest phase current into the fault, amps."""
        return self.current.highest

    @property
    def ground_amps(self) -> float:
        """Current into the ground at the fault, amps."""
        return abs(self.current.residual)

    @property
    def mva(self) -> float:
        """Fault level, MVA: the largest phase current at nominal voltage."""
        return math.sqrt(3.0) * self.base_kv * self.amps / 1000.0

    @property
    def percent(self) -> float | None:
        """Position along the line, percent from bus_from, or None for a bus."""
        return self.at.percent if isinstance(self.at, LinePoint) else None

    def __repr__(self) -> str:
        out = f", {self.outage} out" if self.outage else ""
        return f"<{type(self).__name__} {self.type} at {self.place}{out}: {self.amps:.0f} A>"


@dataclass(frozen=True)
class BusFault:
    """A bus during a fault."""

    kind: str
    id: int
    name: str
    base_kv: float
    """Nominal line-to-line voltage, kV."""
    voltage: Phasors
    """Voltage to ground, per unit."""

    @property
    def voltage_kv(self) -> Phasors:
        """Voltage to ground, kV."""
        return self.voltage * (self.base_kv / math.sqrt(3.0))


@dataclass(frozen=True)
class BranchFault:
    """A line or transformer during a fault. Currents are in amps, counted from each bus into the branch."""

    kind: str
    id: int
    name: str
    ends: tuple[Phasors, ...]
    """Current into each end: from and to, or primary, secondary and tertiary."""

    @property
    def start(self) -> Phasors:
        """Current into the first end: from, or primary."""
        return self.ends[0]

    @property
    def end(self) -> Phasors:
        """Current into the second end: to, or secondary."""
        return self.ends[1]


@dataclass(frozen=True)
class SourceFault:
    """A generator or inverter during a fault."""

    kind: str
    id: int
    name: str
    current: Phasors
    """Current out of the source, amps."""


@dataclass(frozen=True, repr=False)
class Fault(FaultPoint):
    """A fault, with the voltages and currents it causes in the whole study."""

    buses: Results[BusFault]
    """Voltage at each bus."""
    branches: Results[BranchFault]
    """Current in each line and transformer."""
    sources: Results[SourceFault]
    """Generators and inverters. Empty when the fault starts from a power flow."""

    def bus_table(self) -> Table:
        """Voltages to ground at every bus, per unit."""
        return Table(("id", "name", "base_kv", "va_pu", "vb_pu", "vc_pu", "v0_pu", "v1_pu", "v2_pu"),
                     ((b.id, b.name, b.base_kv, *_sizes(b.voltage)) for b in self.buses))

    def branch_table(self) -> Table:
        """Currents into each end of every line and transformer, amps."""
        return Table(("kind", "id", "name", "end", "ia", "ib", "ic", "i0", "i1", "i2"),
                     ((b.kind, b.id, b.name, label, *_sizes(i)) for b in self.branches
                      for label, i in zip(("from", "to") if b.kind == "line" else ("primary", "secondary", "tertiary"), b.ends)))


def _sizes(p: Phasors) -> tuple[float, ...]:
    return tuple(map(abs, (p.a, p.b, p.c, p.zero, p.positive, p.negative)))


class Sweep:
    """Many faults. Holds what happens at each fault, not in the rest of the study."""

    def __init__(self, points: list[FaultPoint]) -> None:
        self.points = points

    def __len__(self) -> int:
        return len(self.points)

    def __iter__(self) -> Iterator[FaultPoint]:
        return iter(self.points)

    def __getitem__(self, i: int) -> FaultPoint:
        return self.points[i]

    @property
    def highest(self) -> FaultPoint:
        """The fault with the most current."""
        return max(self.points, key=lambda p: p.amps)

    @property
    def lowest(self) -> FaultPoint:
        """The fault with the least current."""
        return min(self.points, key=lambda p: p.amps)

    def table(self) -> Table:
        """One row per fault."""
        return Table(("place", "percent", "type", "outage", "base_kv", "amps", "ground_amps", "ia", "ib", "ic", "i0", "i1", "i2", "x_over_r"),
                     ((p.place, p.percent, p.type, p.outage, p.base_kv, p.amps, p.ground_amps, *_sizes(p.current), p.x_over_r)
                      for p in self.points))

    def plot(self, x: Literal["percent", "place"] | None = None,
             y: Literal["amps", "ground_amps", "ia", "ib", "ic", "i0", "i1", "i2", "x_over_r"] = "amps") -> Any:
        """Plot the faults: along the line if they are all on lines, or else one row for each place.

        Returns the matplotlib axes, to change or save.
        """
        from . import _plots

        return _plots.sweep(self, x, y)

    def __repr__(self) -> str:
        return f"<Sweep: {len(self)} faults>"
