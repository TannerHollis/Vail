"""A study: the model, editing it, and running power flows and faults on it."""

from __future__ import annotations

import operator
import os
from contextlib import contextmanager
from dataclasses import dataclass
from typing import Any, Iterable, Iterator, Literal

from . import _core, equipment
from ._base import USUAL_PHASES, CaseBase, Collection, Equipment, FaultType, LinePoint, Method
from ._core import StudyError
from .results import (Asked, BranchFault, BranchFlow, BusFault, BusFlow, Coordination, ElementFault, Fault, FaultPoint, Phasors, PowerFlow,
                      RelayFault, RelayPair, Results, SourceFault, Sweep)

# The numbers are the C++ enum values.
_FAULT_TYPES = {"3LG": 0, "3L": 1, "1LG-A": 2, "1LG-B": 3, "1LG-C": 4, "LL-BC": 5, "LL-CA": 6, "LL-AB": 7,
                "2LG-BC": 8, "2LG-CA": 9, "2LG-AB": 10}
_FAULT_TYPES.update({short: _FAULT_TYPES[full] for short, full in USUAL_PHASES.items()})
_METHODS = {"newton": 0, "fast decoupled": 1, "dc": 2}
_BRANCH_ENDS = {"line": ("bus_from", "bus_to"), "transformer": ("bus_primary", "bus_secondary"),
                "transformer3": ("bus_primary", "bus_secondary", "bus_tertiary")}


@dataclass(frozen=True)
class Problem:
    """Something wrong or missing in the study."""

    text: str
    blocks: bool
    """True when the study cannot be solved until it is fixed."""
    equipment: list[Equipment]

    def __str__(self) -> str:
        return self.text


class Study:
    """A power system model. Make one with vale.open(), vale.new() or vale.sample()."""

    def __init__(self, core: _core.Study, path: str | None = None) -> None:
        self._core = core
        self._cache: dict[str, Any] = {}
        self._edits = 0
        self.path = path
        """The file it was opened from or last saved to."""
        self.warnings: list[str] = core.warnings()
        """Anything to know about the file it was opened from."""
        self.buses = equipment.Buses(self)
        self.lines = equipment.Lines(self)
        self.transformers = equipment.Transformers(self)
        self.transformers3 = equipment.Transformers3(self)
        self.generators = equipment.Generators(self)
        self.inverters = equipment.Inverters(self)
        self.loads = equipment.Loads(self)
        self.shunts = equipment.Shunts(self)
        self.mutuals = equipment.MutualCouplings(self)
        self.substations = equipment.Substations(self)
        self.relays = equipment.Relays(self)
        self.power_flow_cases = equipment.PowerFlowCases(self)
        self.fault_cases = equipment.FaultCases(self)
        self._collections: dict[str, Collection[Any]] = {
            c._kind: c for c in (self.buses, self.lines, self.transformers, self.transformers3, self.generators, self.inverters,
                                 self.loads, self.shunts, self.mutuals, self.substations, self.relays, self.power_flow_cases,
                                 self.fault_cases)}

    # --- Used by the rest of the package ---

    def _changed(self) -> None:
        self._cache.clear()
        self._edits += 1

    def _item(self, kind: str, id: int) -> Any:
        return self._collections[kind]._type(self, id)

    def _number(self, kind: str, value: Any) -> int:
        """The number of an item given as itself, its number or its name."""
        if value is None:
            return 0
        if isinstance(value, Equipment):
            if value.study is not self:
                raise StudyError(f"{value} belongs to another study.")
            if value.kind != kind:
                raise StudyError(f"{value} is a {value.kind}, not a {kind}.")
            return value.id
        if isinstance(value, str):
            return self._collections[kind][value].id
        try:
            return operator.index(value)
        except TypeError:
            raise StudyError(f"{value!r} is not a {kind}, or the number or name of one.") from None

    def _refs(self, items: Any) -> list[tuple[str, int]]:
        """Outages as (kind, number), given one item or several."""
        out = []
        for item in (items,) if isinstance(items, Equipment) else items:
            if not isinstance(item, Equipment) or item.study is not self:
                raise StudyError(f"{item!r} is not equipment in this study, so it cannot be an outage.")
            out.append(item._key)
        return out

    def _named(self, kind: str) -> dict[str, list[int]]:
        """{name: [numbers]} for one kind."""
        key = "names " + kind
        if key not in self._cache:
            found: dict[str, list[int]] = {}
            if kind != "mutual":
                for id, name in zip(self._core.ids(kind), self._core.column(kind, "name")):
                    found.setdefault(name, []).append(id)
            self._cache[key] = found
        return self._cache[key]

    def _connections(self) -> dict[int, list[tuple[str, int]]]:
        """{bus number: [(kind, number) of what is connected to it]}"""
        if "connections" not in self._cache:
            found: dict[int, list[tuple[str, int]]] = {}
            ends = {**_BRANCH_ENDS, **{kind: ("bus_id",) for kind in ("generator", "inverter", "load", "shunt")}}
            for kind, fields in ends.items():
                ids = self._core.ids(kind)
                for field in fields:
                    for id, bus in zip(ids, self._core.column(kind, field)):
                        found.setdefault(bus, []).append((kind, id))
            self._cache["connections"] = found
        return self._cache["connections"]

    # --- The study itself ---

    @property
    def base_mva(self) -> float:
        """System MVA base. Changing it converts every impedance, so the equipment stays the same."""
        return self._core.system()[0]

    @base_mva.setter
    def base_mva(self, value: float) -> None:
        self._core.set_system(value, self.frequency_hz)
        self._changed()

    @property
    def frequency_hz(self) -> float:
        """System frequency, Hz."""
        return self._core.system()[1]

    @frequency_hz.setter
    def frequency_hz(self, value: float) -> None:
        self._core.set_system(self.base_mva, value)
        self._changed()

    @contextmanager
    def edit(self, name: str = "Edit") -> Iterator[Study]:
        """Make several changes as one. If anything in the block fails, none of them is kept.

        with study.edit("Uprate the tie"):
            line.x1_pu *= 0.8
        """
        before = self._core.copy()
        try:
            yield self
        except BaseException:
            self._core.restore(before)
            self._changed()
            raise

    def copy(self) -> Study:
        """An independent copy, for trying something without changing this study."""
        return Study(self._core.copy())

    def save(self, path: str | os.PathLike[str] | None = None) -> None:
        """Save to a file, or to the file it was opened from. The window opens the same files."""
        target = os.fspath(path) if path is not None else self.path
        if not target:
            raise StudyError("This study has no file yet. Give save() a path.")
        self._core.save(target)
        self.path = target

    def find(self, text: str) -> list[Equipment]:
        """Equipment of any kind whose name contains the text. * and ? match anything."""
        return [item for c in self._collections.values() if not issubclass(c._type, CaseBase) for item in c.find(text)]

    def check(self, what: Literal["power flow", "faults"] = "power flow") -> list[Problem]:
        """Look for missing or doubtful data."""
        if what not in ("power flow", "faults"):
            raise StudyError('what should be "power flow" or "faults".')
        return [Problem(text, blocks, [self._item(*ref) for ref in refs]) for blocks, text, refs in self._core.check(what)]

    def __repr__(self) -> str:
        return f"<Study {os.path.basename(self.path) if self.path else 'not saved'}: {len(self.buses)} buses, {len(self.lines)} lines>"

    # --- Solving ---

    def _names(self, kind: str) -> dict[int, str]:
        return {id: name for name, ids in self._named(kind).items() for id in ids}

    def _conditions(self, load_scale: float, generation_scale: float, outages: Iterable[Equipment], method: str = "newton",
                    flat_start: bool = False, max_iterations: int = 50, tolerance_pu: float = 1e-6, q_limits: bool = True,
                    tap_changers: bool = True) -> tuple[Any, ...]:
        if method not in _METHODS:
            raise StudyError(f"method should be one of {', '.join(map(repr, _METHODS))}.")
        return (load_scale, generation_scale, self._refs(outages), (_METHODS[method], flat_start, max_iterations, tolerance_pu, q_limits, tap_changers))

    def power_flow(self, *, load_scale: float = 1.0, generation_scale: float = 1.0, outages: Iterable[Equipment] = (),
                   method: Method = "newton", flat_start: bool = False, max_iterations: int = 50, tolerance_pu: float = 1e-6,
                   q_limits: bool = True, tap_changers: bool = True) -> PowerFlow:
        """Solve the power flow. The study itself is not changed.

        load_scale and generation_scale multiply every load and every generator's real power.
        outages is the equipment to take out of service for this solution.
        flat_start begins from 1.0 per unit instead of the voltages stored in the study.
        Check .converged on the result before using its numbers.
        """
        conditions = self._conditions(load_scale, generation_scale, outages, method, flat_start, max_iterations, tolerance_pu, q_limits,
                                      tap_changers)
        raw = self._core.power_flow(*conditions)
        names = {kind: self._names(kind) for kind in ("bus", *_BRANCH_ENDS)}
        rated = {kind: dict(zip(self._core.ids(kind), self._core.column(kind, "rate_a_mva"))) for kind in ("line", "transformer")}
        branches: dict[tuple[str, int], BranchFlow] = {}
        for is_transformer, id, start, end, loading in raw["branches"]:
            kind = "transformer" if is_transformer else "line"
            branches[kind, id] = BranchFlow(kind, id, names[kind][id], (start, end), loading if rated[kind][id] > 0.0 else None)
        for id, *ends in raw["transformers3"]:
            branches["transformer3", id] = BranchFlow("transformer3", id, names["transformer3"][id], tuple(ends), None)
        low, high = (dict(zip(self._core.ids("bus"), self._core.column("bus", c))) for c in ("v_min_pu", "v_max_pu"))
        buses = {("bus", id): BusFlow("bus", id, names["bus"][id], *row, low[id], high[id]) for id, *row in raw["buses"]}
        return PowerFlow(*raw["summary"], Results("bus", ("bus",), buses), Results("branch", tuple(_BRANCH_ENDS), branches),
                         _asked=Asked(self, self._edits, conditions))

    def _fault_request(self, at: Any, type: str, r_ohm: float, x_ohm: float) -> tuple[Any, ...]:
        if type not in _FAULT_TYPES:
            raise StudyError(f"There is no fault type {type!r}. Use one of {', '.join(_FAULT_TYPES)}.")
        if isinstance(at, LinePoint):
            line = self._number("line", at.line)
            where = 1 if not at.open_end else 2 if at.percent == 0.0 else 3
            return where, _FAULT_TYPES[type], 0, line, at.percent, r_ohm, x_ohm
        if isinstance(at, Equipment) and at.kind == "line":
            raise StudyError(f"Say where on {at}: use line.point(50) for the middle.")
        return 0, _FAULT_TYPES[type], self._number("bus", at), 0, 50.0, r_ohm, x_ohm

    def _place(self, at: Any) -> Equipment | LinePoint:
        return at if isinstance(at, LinePoint) else self._item("bus", self._number("bus", at))

    def fault(self, at: equipment.Bus | LinePoint | int | str, type: FaultType = "3LG", *, r_ohm: float = 0.0, x_ohm: float = 0.0,
              outages: Iterable[Equipment] = (), from_power_flow: bool = False, load_scale: float = 1.0,
              generation_scale: float = 1.0, inverters: bool = True) -> Fault:
        """Solve one fault, with the voltages and currents it causes everywhere. The study itself is not changed.

        at is a bus, or a point on a line from line.point(50) or line.open_end("from").
        type is "3LG", "2LG", "1LG" or "LL", optionally with the phases, as in "1LG-B" or "LL-CA".
        r_ohm and x_ohm are the fault impedance.
        from_power_flow starts from solved voltages instead of 1.0 per unit everywhere. The scales only matter then.
        inverters set to False leaves out inverter-based sources.
        """
        outages = [outages] if isinstance(outages, Equipment) else list(outages)
        conditions = self._conditions(load_scale, generation_scale, outages)
        request = self._fault_request(at, type, r_ohm, x_ohm)
        raw = self._core.faults(conditions, [request], from_power_flow, inverters, True, True)[0]
        names = {kind: self._names(kind) for kind in ("bus", *_BRANCH_ENDS, "generator", "inverter")}
        branches: dict[tuple[str, int], BranchFault] = {}
        for is_transformer, id, start, end in raw["branches"]:
            kind = "transformer" if is_transformer else "line"
            branches[kind, id] = BranchFault(kind, id, names[kind][id], (Phasors(*start), Phasors(*end)))
        for id, *ends in raw["transformers3"]:
            branches["transformer3", id] = BranchFault("transformer3", id, names["transformer3"][id], tuple(Phasors(*i) for i in ends))
        sources: dict[tuple[str, int], SourceFault] = {}
        for is_inverter, id, current in raw["sources"]:
            kind = "inverter" if is_inverter else "generator"
            sources[kind, id] = SourceFault(kind, id, names[kind][id], Phasors(*current))
        buses = {("bus", id): BusFault("bus", id, names["bus"][id], kv, Phasors(*v)) for id, kv, v in raw["buses"]}
        place = self._place(at)
        return Fault(place, str(place), type, ", ".join(map(str, outages)), *_point(raw["point"]), Results("bus", ("bus",), buses),
                     Results("branch", tuple(_BRANCH_ENDS), branches), Results("source", ("generator", "inverter"), sources),
                     relays=self._relay_results(raw), _asked=Asked(self, self._edits, conditions, request, from_power_flow, inverters))

    def _relay_results(self, raw: dict[str, Any]) -> Results[RelayFault]:
        names = self._names("relay")
        rows: dict[tuple[str, int], RelayFault] = {}
        for id, silent, fastest, time, clear, current, voltage, elements in raw.get("relays", ()):
            rows["relay", id] = RelayFault("relay", id, names[id], silent, fastest, time, clear, Phasors(*current), Phasors(*voltage),
                                           tuple(ElementFault(names[id], *e) for e in elements))
        return Results("relay", ("relay",), rows)

    def sweep(self, at: Iterable[equipment.Bus | LinePoint | int | str], types: Iterable[FaultType] = ("3LG",), *, r_ohm: float = 0.0,
              x_ohm: float = 0.0, outages: Iterable[Equipment | None] = (None,), from_power_flow: bool = False, load_scale: float = 1.0,
              generation_scale: float = 1.0, inverters: bool = True, relays: bool = False) -> Sweep:
        """Solve every combination of place, type and single outage, using all processor cores.

        outages lists equipment to take out one at a time. Include None for everything in service:
            study.sweep(study.buses, ["3LG", "1LG"], outages=[None, *study.lines])
        A line is not faulted while it is itself the outage; that combination is left out.
        relays set to True also works out what every relay does for every fault, for Sweep.relay_table().
        """
        places = [at] if isinstance(at, (Equipment, LinePoint, int, str)) else list(at)
        wanted_types = [types] if isinstance(types, str) else list(types)
        points: list[FaultPoint] = []
        for outage in [outages] if isinstance(outages, Equipment) else outages:
            wanted = [(p, t) for p in places for t in wanted_types if not (isinstance(p, LinePoint) and p.line == outage)]
            conditions = self._conditions(load_scale, generation_scale, () if outage is None else (outage,))
            requests = [self._fault_request(p, t, r_ohm, x_ohm) for p, t in wanted]
            try:
                raw = self._core.faults(conditions, requests, from_power_flow, inverters, False, relays)
            except StudyError as e:
                if outage is None:
                    raise
                raise StudyError(f"With {outage} out: {e}") from None
            for (p, t), request, row in zip(wanted, requests, raw):
                place = self._place(p)
                points.append(FaultPoint(place, str(place), t, "" if outage is None else str(outage), *_point(row["point"]),
                                         relays=self._relay_results(row),
                                         _asked=Asked(self, self._edits, conditions, request, from_power_flow, inverters)))
        return Sweep(points)

    # --- Relays ---

    def check_coordination(self, *, margin_sec: float = 0.3, percents: Iterable[float] = (10, 50, 90),
                           types: Iterable[FaultType] = ("3LG", "1LG"), outages: Iterable[Equipment] = (), inverters: bool = True) -> Coordination:
        """Check every relay on a line against the relays that back it up, using all processor cores. The worst come first.

        Faults are placed at these percents of each line, measured from the relay. A backup is any relay on another line or
        transformer that looks towards the relay's bus. Times are relay times, so margin_sec has to cover the breaker too.
        """
        wanted = [types] if isinstance(types, str) else list(types)
        for type in wanted:
            if type not in _FAULT_TYPES:
                raise StudyError(f"There is no fault type {type!r}. Use one of {', '.join(_FAULT_TYPES)}.")
        outages = (outages,) if isinstance(outages, Equipment) else tuple(outages)
        raw = self._core.pairs(self._conditions(1.0, 1.0, outages), margin_sec, list(percents), [_FAULT_TYPES[t] for t in wanted], inverters)
        return Coordination([
            RelayPair(self._item("relay", primary), self._item("relay", backup), LinePoint(self._item("line", line), percent), type, result,
                      primary_element, primary_sec, backup_element, backup_sec, outages, inverters)
            for primary, backup, line, percent, type, result, primary_element, primary_sec, backup_element, backup_sec in raw], margin_sec)

    def plot_curves(self, elements: Any, fault: Fault | None = None, *, base_kv: float | None = None) -> Any:
        """Plot time-current curves on log-log axes, with the operating times for a fault.

        elements is one or more of relay.overcurrent["51P"], whole relays, and lines or transformers for their damage curves.
        base_kv is the voltage the amps are given at, for relays at different voltages. It starts as that of the first one.
        Returns the matplotlib axes, to change or save.
        """
        from . import _plots

        return _plots.curves(self, elements, fault, base_kv)


def _point(raw: tuple[Any, ...]) -> tuple[Any, ...]:
    base_kv, current, voltage, z0, z1, z2, x_over_r = raw
    return base_kv, Phasors(*current), Phasors(*voltage), z0, z1, z2, x_over_r
