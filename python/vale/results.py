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
    from .equipment import Relay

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
    relays: Results[RelayFault] = field(default_factory=lambda: Results("relay", ("relay",), {}), compare=False, kw_only=True)
    """What each relay measures and does. A sweep has this only with relays=True."""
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


def _when(time: float | None) -> str:
    return "does not operate" if time is None else f"operates in {time:.3f} s"


@dataclass(frozen=True, repr=False)
class ElementFault:
    """One element of a relay during a fault."""

    relay: str
    """Name of the relay."""
    element: str
    """Name of the element, or what the pilot scheme calls its trip."""
    kind: Literal["overcurrent", "distance", "differential", "pilot"]
    """What kind of element it is."""
    operates: bool
    """True if it operates."""
    direction_ok: bool
    """False when the fault is on the side it does not look at."""
    loop: str
    """The phase or loop it measures most on, such as "A", "3I0" or "BC"."""
    amps: float | None
    """Current it measures, primary amps. None for distance zones."""
    multiple: float | None
    """The same current as a multiple of its pickup."""
    ohms: complex | None
    """Impedance a distance zone sees, primary ohms, or None if there is too little current to tell."""
    time_sec: float | None
    """Operating time of the relay, seconds, or None if it does not operate."""
    clear_sec: float | None
    """Time until its breaker has opened, seconds."""

    def __repr__(self) -> str:
        return f"<ElementFault {self.relay} {self.element}: {_when(self.time_sec)}>"


@dataclass(frozen=True, repr=False)
class RelayFault:
    """A relay during a fault, with all breakers still closed."""

    kind: str
    id: int
    name: str
    silent: str
    """Why it measures nothing, such as "no CT ratio", or nothing."""
    fastest: str
    """Name of the element that operates first, or nothing."""
    time_sec: float | None
    """Operating time of the relay, seconds, or None if it does not operate."""
    clear_sec: float | None
    """Time until its breaker has opened, seconds."""
    current_sec: Phasors
    """Current it measures, secondary amps, counted into the branch."""
    voltage_sec: Phasors
    """Voltage to ground it measures, secondary volts."""
    elements: tuple[ElementFault, ...]
    """Each of its elements that is in use."""

    @property
    def operates(self) -> bool:
        """True if any element operates."""
        return self.time_sec is not None

    def __getitem__(self, element: str) -> ElementFault:
        for e in self.elements:
            if e.element == element:
                return e
        raise StudyError(f"{self.name} has no result for an element called {element!r}.")

    def __repr__(self) -> str:
        return f"<RelayFault {self.name}: {self.silent or ' '.join(filter(None, (self.fastest, _when(self.time_sec))))}>"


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


    def relay_table(self) -> Table:
        """Every relay element that operates, fastest first."""
        return _relay_table((), [((), self)])


def _relay_table(first: tuple[str, ...], faults: list[tuple[tuple[Any, ...], FaultPoint]]) -> Table:
    rows = []
    for about, fault in faults:
        operating = sorted((e for r in fault.relays for e in r.elements if e.time_sec is not None), key=lambda e: e.time_sec or 0.0)
        rows += [(*about, e.relay, e.element, e.kind, e.loop, e.amps, e.multiple, None if e.ohms is None else abs(e.ohms),
                  None if e.ohms is None else angle(e.ohms), e.time_sec, e.clear_sec) for e in operating]
    return Table((*first, "relay", "element", "kind", "loop", "amps", "multiple", "ohms", "ohms_angle_deg", "time_sec", "clear_sec"), rows)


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

    def relay_table(self) -> Table:
        """Every relay element that operates, for every fault. Needs a sweep with relays=True."""
        if self.points and not any(len(p.relays) for p in self.points):
            raise StudyError("This sweep did not look at relays, or the study has none. Use study.sweep(..., relays=True).")
        return _relay_table(("place", "percent", "type", "outage"), [((p.place, p.percent, p.type, p.outage), p) for p in self.points])

    def plot(self, x: Literal["percent", "place"] | None = None,
             y: Literal["amps", "ground_amps", "ia", "ib", "ic", "i0", "i1", "i2", "x_over_r"] = "amps") -> Any:
        """Plot the faults: along the line if they are all on lines, or else one row for each place.

        Returns the matplotlib axes, to change or save.
        """
        from . import _plots

        return _plots.sweep(self, x, y)

    def __repr__(self) -> str:
        return f"<Sweep: {len(self)} faults>"


# --- Coordination -------------------------------------------------------------


@dataclass(frozen=True, repr=False)
class RelayPair:
    """A relay and one that backs it up, for one fault."""

    primary: Relay
    """The relay on the faulted line."""
    backup: Relay
    """The relay that should operate if the primary does not."""
    at: LinePoint
    """Where the fault is."""
    type: str
    """Type of fault, with its phases."""
    result: Literal["too short", "primary does not operate", "backup does not operate", "good", "backup not involved"]
    """How they work together. "backup not involved" means that the backup carries no current towards this fault."""
    primary_element: str
    """The element of the primary that operates first, or nothing."""
    primary_sec: float | None
    """Operating time of the primary, seconds, or None."""
    backup_element: str
    """The element of the backup that operates first, or nothing."""
    backup_sec: float | None
    """Operating time of the backup, seconds, or None."""
    _outages: tuple[Equipment, ...]
    _inverters: bool

    @property
    def margin_sec(self) -> float | None:
        """How much later the backup operates, seconds, or None if one of them does not."""
        return None if self.primary_sec is None or self.backup_sec is None else self.backup_sec - self.primary_sec

    def fault(self) -> Fault:
        """Solve this fault, to look at it or show it on the diagram."""
        return self.primary.study.fault(self.at, self.type, outages=self._outages, inverters=self._inverters)  # type: ignore[arg-type]

    def __repr__(self) -> str:
        margin = "" if self.margin_sec is None else f", margin {self.margin_sec:.3f} s"
        return f"<RelayPair {self.backup} behind {self.primary}, {self.type} at {self.at}: {self.result}{margin}>"


class Coordination:
    """A check of relays against those that back them up. The worst come first."""

    def __init__(self, pairs: list[RelayPair], margin_sec: float) -> None:
        self.pairs = pairs
        self.required_sec = margin_sec
        """The margin that was asked for, seconds."""

    @property
    def problems(self) -> list[RelayPair]:
        """The pairs that need attention: too little margin, or a relay that does not operate."""
        return [p for p in self.pairs if p.result not in ("good", "backup not involved")]

    def __len__(self) -> int:
        return len(self.pairs)

    def __iter__(self) -> Iterator[RelayPair]:
        return iter(self.pairs)

    def __getitem__(self, i: int) -> RelayPair:
        return self.pairs[i]

    def table(self) -> Table:
        """One row per pair and fault."""
        return Table(("result", "primary", "primary_element", "primary_sec", "backup", "backup_element", "backup_sec", "margin_sec", "line",
                      "percent", "type"),
                     ((p.result, str(p.primary), p.primary_element, p.primary_sec, str(p.backup), p.backup_element, p.backup_sec, p.margin_sec,
                       str(p.at.line), p.at.percent, p.type) for p in self.pairs))

    def __repr__(self) -> str:
        return f"<Coordination: {len(self)} checks, {len(self.problems)} problems>"
