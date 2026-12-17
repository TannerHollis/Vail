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
    from ._pairs import Pair
    from .equipment import Bus, Contingency, Line, PairCase, Relay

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
        load, generation, outages, (method, flat_start, iterations, tolerance, q_limits, taps), restored, settings = self.conditions
        kinds = ("bus", "line", "transformer", "transformer3", "generator", "inverter", "load", "shunt", "grounding_bank")
        whats = ("mw", "mvar", "voltage", "tap primary", "tap secondary", "tap tertiary")

        def stored(ref: tuple[str, int]) -> dict[str, int]:
            return {"kind": kinds.index(ref[0]), "id": ref[1]}

        case = {"load_scale": load, "generation_scale": generation, "outages": [stored(r) for r in outages], "restored": [stored(r) for r in restored],
                "settings": [{"on": stored(s["on"]), "what": whats.index(s["what"]), "value": s["value"]} for s in settings]}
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
    warnings: tuple[str, ...] = ()
    """What to look at before relying on the numbers, such as a swing bus beyond its Mvar limits."""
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
    inverters_settled: bool
    """False when the inverter currents and the voltages did not agree in the end, so the currents are only approximate."""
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
    """True if it trips."""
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
    picks_up: bool
    """True if it sees the fault, also when it is not one that trips."""
    held_by: str
    """The element that enables it, if that keeps it from picking up now, or nothing."""
    silent: str
    """Why it measures nothing, such as a differential element without a relay at the other end, or nothing."""

    def __repr__(self) -> str:
        what = f"silent, {self.silent}" if self.silent else f"held back by {self.held_by}" if self.held_by else "picks up" if self.picks_up and not self.operates else _when(self.time_sec)
        return f"<ElementFault {self.relay} {self.element}: {what}>"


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
    current: Phasors
    """Current into the branch, primary amps. Each element measures it through its own CT."""
    voltage: Phasors
    """Voltage to ground at its bus, primary kV."""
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
        raise StudyError(f"{self.name} has no result for an element called {element!r}. It may be missing, not in use, or without a CT ratio.")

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


@dataclass(frozen=True)
class NeutralFault:
    """The neutral of a transformer winding or grounding bank during a fault."""

    kind: str
    id: int
    name: str
    end: str
    """Which neutral: "primary neutral", "secondary neutral", "tertiary neutral", or "neutral" where there is only one."""
    current: complex
    """Current up from ground, amps."""

    @property
    def amps(self) -> float:
        """Size of that current."""
        return abs(self.current)


@dataclass(frozen=True, repr=False)
class Fault(FaultPoint):
    """A fault, with the voltages and currents it causes in the whole study."""

    buses: Results[BusFault]
    """Voltage at each bus."""
    branches: Results[BranchFault]
    """Current in each line and transformer."""
    sources: Results[SourceFault]
    """Generators and inverters. Empty when the fault starts from a power flow."""
    neutrals: list[NeutralFault]
    """Current in each grounded neutral of the transformers and grounding banks."""

    def bus_table(self) -> Table:
        """Voltages to ground at every bus, per unit."""
        return Table(("id", "name", "base_kv", "va_pu", "vb_pu", "vc_pu", "v0_pu", "v1_pu", "v2_pu"),
                     ((b.id, b.name, b.base_kv, *_sizes(b.voltage)) for b in self.buses))

    def branch_table(self) -> Table:
        """Currents into each end of every line and transformer, amps."""
        return Table(("kind", "id", "name", "end", "ia", "ib", "ic", "i0", "i1", "i2"),
                     ((b.kind, b.id, b.name, label, *_sizes(i)) for b in self.branches
                      for label, i in zip(("from", "to") if b.kind == "line" else ("primary", "secondary", "tertiary"), b.ends)))

    def neutral_table(self) -> Table:
        """Current in each grounded neutral, amps."""
        return Table(("kind", "id", "name", "end", "amps", "angle_deg"), ((n.kind, n.id, n.name, n.end, n.amps, angle(n.current)) for n in self.neutrals))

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
class PairResult:
    """How one check of a coordination pair comes out in one fault."""

    pair: Pair
    check: tuple[str, str]
    """The check, as in Pair.matrix."""
    case: PairCase | None
    """The case it is of, or None for an outage that find_worst() tried."""
    at: Bus | LinePoint
    """Where the fault is. Without a case, it is the worst place along the primary's line."""
    type: str
    """Type of fault, with its phases."""
    outages: tuple[Equipment, ...]
    """Equipment out of service."""
    result: Literal["primary does not operate", "neither operates", "too short", "good", "backup does not operate", "not involved", "backup overreaches", "backup does not see it",
                    "no solution"]
    """How they work together. "not involved" means that this fault says nothing about the check. "backup overreaches" is for
    zones: the backup's sees past the primary's, and no other zone of the primary is fast enough. "backup does not see it" is
    for the check that it does."""
    problem: str
    """Why there is no solution, or empty."""
    primary_element: str
    """The element of the primary that operates first, or nothing."""
    primary_sec: float | None
    """Operating time of the primary, seconds, or None."""
    backup_element: str
    """The element of the backup that leaves the least time, or nothing."""
    backup_sec: float | None
    """Operating time of the backup, seconds, or None."""
    _margin: float | None
    primary_reach: float | None
    """How far along the line the primary's zone trips, percent from the primary. None for other elements, and for cases."""
    backup_reach: float | None
    """The same for the backup's zone, or where the backup stops seeing faults."""
    share: float | None
    """The backup's current as part of the primary's. The less, the more infeed between them. None if their voltages differ."""
    r_ohm: float
    """Fault resistance, ohms."""
    changes: tuple[str, ...]
    """What is different from the accepted result, in words."""
    from_power_flow: bool = False
    """True if the fault starts from solved voltages instead of 1.0 per unit everywhere."""

    @property
    def margin_sec(self) -> float | None:
        """How much later the backup operates, seconds. None if one of them does not, or if the pair is a blocking one."""
        return self._margin if self.pair.kind == "time" and self.check[0] else None

    @property
    def sensitivity(self) -> float | None:
        """For a blocking pair: how far the primary is above its pickup, compared with the backup. Less than 1 is a problem.
        For the check that the backup sees the fault: how far it is above its own pickup."""
        return self._margin if self.pair.kind == "blocking" or not self.check[0] else None

    @property
    def good(self) -> bool:
        """False when this needs attention: too little margin, a primary that does not operate, or no solution."""
        return self.result in ("good", "backup does not operate", "not involved", "backup does not see it")

    def fault(self) -> Fault:
        """Solve this fault, to look at it or show it on the diagram."""
        if self.case is not None:
            return self.case.run()
        return self.pair.study.fault(self.at, self.type, r_ohm=self.r_ohm, outages=self.outages, from_power_flow=self.from_power_flow)  # type: ignore[arg-type]

    def __repr__(self) -> str:
        margin = f", margin {self.margin_sec:.3f} s" if self.margin_sec is not None else ""
        out = f", {', '.join(map(str, self.outages))} out" if self.outages else ""
        check = {("*", "*"): "", ("", "*"): ", backup sees it"}.get(self.check, f", {self.check[0]} / {self.check[1]}")
        return f"<PairResult {self.pair}{check}, {self.type} at {self.at}{out}: {self.result}{margin}>"


class Coordination:
    """How coordination pairs do: a result for each pair and fault."""

    def __init__(self, results: list[PairResult], search_again: list[Pair], unchecked: dict[Pair, str],
                 unsolved: dict[Pair, list[tuple[Equipment, ...]]] | None = None) -> None:
        self.results = results
        self.search_again = search_again
        """Pairs to run find_worst() for: never searched, or something changed since."""
        self.unchecked = unchecked
        """Pairs that could not be checked, and why. They have no results."""
        self.unsolved = unsolved or {}
        """From find_worst() with from_power_flow: outages that were passed over, because their power flow has no solution."""

    @property
    def problems(self) -> list[PairResult]:
        """Those that need attention: too little margin, or a primary that does not operate."""
        return [r for r in self.results if not r.good]

    @property
    def changed(self) -> list[PairResult]:
        """Those that differ from the accepted results."""
        return [r for r in self.results if r.changes]

    def __len__(self) -> int:
        return len(self.results)

    def __iter__(self) -> Iterator[PairResult]:
        return iter(self.results)

    def __getitem__(self, i: int) -> PairResult:
        return self.results[i]

    def table(self) -> Table:
        """One row per pair, check and fault."""
        return Table(("result", "check", "primary", "primary_element", "primary_sec", "backup", "backup_element", "backup_sec", "margin_sec", "sensitivity",
                      "case", "outages", "at", "type", "changes"),
                     ((r.result, {("*", "*"): "whole relay", ("", "*"): "backup sees it"}.get(r.check, " / ".join(r.check)), str(r.pair.primary), r.primary_element, r.primary_sec, str(r.pair.backup), r.backup_element, r.backup_sec, r.margin_sec,
                       r.sensitivity, r.case.name if r.case is not None else "", ", ".join(map(str, r.outages)), str(r.at), r.type, " ".join(r.changes))
                      for r in self.results))

    def __repr__(self) -> str:
        again = f", {len(self.search_again)} pairs to search" if self.search_again else ""
        unchecked = f", {len(self.unchecked)} pairs not checked" if self.unchecked else ""
        return f"<Coordination: {len(self)} checks, {len(self.problems)} problems{unchecked}{again}>"


# --- Coverage ---


@dataclass(frozen=True, repr=False)
class CoverageResult:
    """How far one element of a relay sees along one line."""

    relay: Relay
    element: str
    """Name of the zone or overcurrent element."""
    instantaneous: bool
    """True for the instantaneous part of an overcurrent element."""
    line: Line
    """The line it looks along."""
    own: bool
    """True for the line that the relay protects, False for one that leaves its far end."""
    percent: float
    """How far it sees along the line, percent from the end towards the relay."""
    result: Literal["good", "does not cover its line", "sees nothing", "reaches past its line", "sees all of the next line"]
    """What that means. "reaches past its line" is for zone 1 and others without a delay."""
    good: bool
    """False when this needs attention. An overcurrent element need not cover its line, so that is good too."""
    type: str
    """The type of fault that gives this reach, with its phases."""
    at: LinePoint
    """Where the reach ends."""
    outages: tuple[Equipment, ...]
    """Equipment out of service."""
    from_power_flow: bool = False
    """True if the faults start from solved voltages instead of 1.0 per unit everywhere."""

    def fault(self) -> Fault:
        """Solve the fault where the reach ends, to look at it or show it on the diagram."""
        return self.relay.study.fault(self.at, self.type, outages=self.outages, from_power_flow=self.from_power_flow)  # type: ignore[arg-type]

    def __repr__(self) -> str:
        out = f", {', '.join(map(str, self.outages))} out" if self.outages else ""
        return f"<CoverageResult {self.relay} {self.element}{' instantaneous' if self.instantaneous else ''}: {self.percent:.0f}% of {self.line}{out}, {self.result}>"


@dataclass(frozen=True)
class LoadResult:
    """How close the maximum load of a line comes to an element."""

    relay: Relay
    element: str
    """Name of the zone or overcurrent element."""
    percent: float | None
    """The load that it picks up at, percent of the maximum load. None if load never gets near it."""
    max_load_amps: float
    """The maximum load, primary amperes."""
    good: bool
    """False when it picks up at the maximum load or less."""


class Coverage:
    """How far relays see: a result for each element and line."""

    def __init__(self, results: list[CoverageResult], load: list[LoadResult], search_again: list[Relay], unchecked: dict[Relay, str],
                 unsolved: dict[Relay, list[tuple[Equipment, ...]]] | None = None) -> None:
        self.results = results
        self.load = load
        """How close the maximum load comes, for lines that have one."""
        self.search_again = search_again
        """Relays to run find_coverage() for: never searched, or something changed since."""
        self.unchecked = unchecked
        """Relays that could not be checked, and why. They have no results."""
        self.unsolved = unsolved or {}
        """From find_coverage() with study.pairs.from_power_flow: outages that were passed over, because their power flow has no solution."""

    @property
    def problems(self) -> list[CoverageResult | LoadResult]:
        """Those that need attention."""
        return [r for r in (*self.results, *self.load) if not r.good]

    def __len__(self) -> int:
        return len(self.results)

    def __iter__(self) -> Iterator[CoverageResult]:
        return iter(self.results)

    def __getitem__(self, i: int) -> CoverageResult:
        return self.results[i]

    def table(self) -> Table:
        """One row per relay, element and line."""
        return Table(("relay", "element", "instantaneous", "line", "own", "percent", "result", "good", "type", "outages"),
                     ((str(r.relay), r.element, r.instantaneous, str(r.line), r.own, r.percent, r.result, r.good, r.type, ", ".join(map(str, r.outages))) for r in self.results))

    def load_table(self) -> Table:
        """One row per relay and element that measures phases and trips."""
        return Table(("relay", "element", "percent", "max_load_amps", "good"), ((str(r.relay), r.element, r.percent, r.max_load_amps, r.good) for r in self.load))

    def __repr__(self) -> str:
        again = f", {len(self.search_again)} relays to search" if self.search_again else ""
        unchecked = f", {len(self.unchecked)} relays not checked" if self.unchecked else ""
        return f"<Coverage: {len(self)} results, {len(self.problems)} problems{unchecked}{again}>"


# --- Studies ---


@dataclass(frozen=True)
class StudyFlowResult:
    """The power flow under one contingency of a power flow study. Numbers are None when there is no solution."""

    contingency: Contingency
    problem: str
    """Why there is no solution, or empty."""
    changes: tuple[str, ...]
    """What is different from the accepted result, in words."""
    loss_mw: float | None
    lowest_pu: float | None
    lowest_bus: Bus | None
    highest_pu: float | None
    highest_bus: Bus | None
    loading_pct: float | None
    """Highest loading of any branch with a rating."""
    loaded: Equipment | None
    """The branch with that loading."""
    low: int
    """Number of buses below their lowest acceptable voltage."""
    high: int
    """Number of buses above their highest acceptable voltage."""
    overloaded: int
    """Number of branches above their rating."""
    swing_over: bool
    """True when the sources at the swing bus would have to give more or less Mvar than their limits allow."""

    @property
    def good(self) -> bool:
        """True when it is solved with every voltage and loading within limits."""
        return not (self.problem or self.low or self.high or self.overloaded or self.swing_over)


class StudyResults(tuple):
    """The results of a power flow study, in order: one for each contingency."""

    __slots__ = ()

    if TYPE_CHECKING:
        def __iter__(self) -> Iterator[Any]: ...

    @property
    def problems(self) -> list[Any]:
        """Those that are not good."""
        return [r for r in self if not r.good]

    @property
    def changed(self) -> list[Any]:
        """Those that differ from the accepted results."""
        return [r for r in self if r.changes]

    def table(self) -> Table:
        """A row for each result."""
        return Table(("contingency", "loss_mw", "lowest_pu", "lowest_bus", "highest_pu", "highest_bus", "loading_pct", "loaded", "good", "changes"),
                     [(r.contingency.name, r.loss_mw, r.lowest_pu, r.lowest_bus and r.lowest_bus.name, r.highest_pu, r.highest_bus and r.highest_bus.name,
                       r.loading_pct, r.loaded and str(r.loaded), r.good, " ".join(r.changes)) for r in self])

    def __repr__(self) -> str:
        return f"<StudyResults: {len(self)}, {len(self.problems)} with problems, {len(self.changed)} changed>"
