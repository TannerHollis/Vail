"""A study: the model, editing it, and running power flows and faults on it."""

from __future__ import annotations

import operator
import os
from contextlib import contextmanager
from dataclasses import dataclass
from typing import Any, Iterable, Iterator, Literal

from . import _core, _pairs, equipment
from ._base import (CHANGEABLE, USUAL_PHASES, CaseBase, Changes, Collection, DistanceZoneBase, Equipment, FaultType, LinePoint, Method, OvercurrentBase,
                    RelayBase, RelayElement)
from ._core import StudyError
from ._history import Version
from ._issued import Issued, IssuedCheck, _check, _issued
from ._pairs import Pairs
from .results import (Asked, BranchFault, BranchFlow, BusFault, BusFlow, Coordination, Coverage, ElementFault, Fault, FaultPoint, NeutralFault, Phasors, PowerFlow,
                      RelayFault, Results, SourceFault, StudyFlowResult, StudyResults, Sweep)
from .table import Table

# The numbers are the C++ enum values.
_FAULT_TYPES = {"3LG": 0, "3L": 1, "1LG-A": 2, "1LG-B": 3, "1LG-C": 4, "LL-BC": 5, "LL-CA": 6, "LL-AB": 7,
                "2LG-BC": 8, "2LG-CA": 9, "2LG-AB": 10,
                "1OPEN-A": 11, "1OPEN-B": 12, "1OPEN-C": 13, "2OPEN-BC": 14, "2OPEN-CA": 15, "2OPEN-AB": 16}
_FAULT_TYPES.update({short: _FAULT_TYPES[full] for short, full in USUAL_PHASES.items()})
_METHODS = {"newton": 0, "fast decoupled": 1, "dc": 2}
_BRANCH_ENDS = {"line": ("bus_from", "bus_to"), "transformer": ("bus_primary", "bus_secondary"),
                "transformer3": ("bus_primary", "bus_secondary", "bus_tertiary")}


def _is_open(type: str) -> bool:
    return "OPEN" in type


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
    """A power system model. Make one with vail.open(), vail.new() or vail.sample()."""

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
        self.grounding_banks = equipment.GroundingBanks(self)
        self.mutuals = equipment.MutualCouplings(self)
        self.substations = equipment.Substations(self)
        self.relays = equipment.Relays(self)
        self.power_flow_cases = equipment.PowerFlowCases(self)
        self.fault_cases = equipment.FaultCases(self)
        self.case_studies = equipment.CaseStudies(self)
        """Coordination and power flow studies."""
        self.contingencies = equipment.Contingencies(self)
        """The contingencies of every power flow study. Those of one are in case_study.contingencies."""
        self.pairs = Pairs(self)
        """Relays that have to work together, two at a time."""
        self.pair_cases = equipment.PairCases(self)
        """The cases of every pair. Those of one are in pair.cases."""
        self._collections: dict[str, Collection[Any]] = {
            c._kind: c for c in (self.buses, self.lines, self.transformers, self.transformers3, self.generators, self.inverters,
                                 self.loads, self.shunts, self.grounding_banks, self.mutuals, self.substations, self.relays, self.power_flow_cases,
                                 self.fault_cases, self.case_studies, self.contingencies, self.pair_cases)}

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
        """Equipment as (kind, number), given one item or several."""
        out = []
        for item in (items,) if isinstance(items, Equipment) else items:
            if not isinstance(item, Equipment) or item.study is not self:
                raise StudyError(f"{item!r} is not equipment in this study, so it cannot be an outage.")
            out.append(item._key)
        return out

    def _settings(self, changes: Changes) -> list[dict[str, Any]]:
        """Values that differ from the base model, as they are stored."""
        out = []
        for item, values in dict(changes).items():
            if not isinstance(item, Equipment) or item.study is not self:
                raise StudyError(f"{item!r} is not equipment in this study, so its values cannot be changed.")
            allowed = CHANGEABLE.get(item.kind, {})
            for name, value in dict(values).items():
                if name not in allowed:
                    raise StudyError(f"A contingency cannot change {name} of {item}." + (f" It can change {', '.join(allowed)}." if allowed else ""))
                out.append({"on": item._key, "what": allowed[name], "value": value})
        return out

    def _study_results(self, study: int, contingency: int, keep: bool = False) -> StudyResults:
        out: list[StudyFlowResult] = []
        for id, problem, n, changes, low, high, overloaded, swing_over in self._core.results(study, contingency, keep):
            n = n if n is not None and n["converged"] else None
            loaded = n and n["loaded"][1] and self._item(*n["loaded"])
            out.append(StudyFlowResult(self._item("contingency", id), problem, tuple(changes), n and n["loss_mw"], n and n["lowest_pu"],
                                       n and self._item("bus", n["lowest_bus"]), n and n["highest_pu"], n and self._item("bus", n["highest_bus"]),
                                       n["loading_pct"] if n and loaded else None, loaded or None, low, high, overloaded, swing_over))
        if keep:
            self._changed()
        return StudyResults(out)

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
            ends = {**_BRANCH_ENDS, **{kind: ("bus_id",) for kind in ("generator", "inverter", "load", "shunt", "grounding_bank")}}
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

    def save(self, path: str | os.PathLike[str] | None = None, name: str = "") -> None:
        """Save to a file, or to the file it was opened from. The window opens the same files.

        Each save adds a version to the history in the file, unless nothing changed. The version can get a name, such as "As sent out".
        """
        target = os.fspath(path) if path is not None else self.path
        if not target:
            raise StudyError("This study has no file yet. Give save() a path.")
        self._core.save(target, name)
        self.path = target

    def history(self) -> tuple[Version, ...]:
        """The versions in the file, as it was opened or last saved here. The newest comes first."""
        return tuple(Version._from(self._core, row) for row in self._core.history())

    def export(self, path: str | os.PathLike[str]) -> None:
        """Write the saved version to another file without its history, to send it out."""
        self._core.export(os.fspath(path))

    def issue(self, path: str | os.PathLike[str]) -> tuple[str, ...]:
        """Write the saved version to another file together with the results of its studies, to send it out.

        Returns reasons to look at it again, such as pairs without worst cases. An issued study is never replaced, so a correction needs
        another name.
        """
        return tuple(self._core.issue(os.fspath(path)))

    @property
    def issued(self) -> Issued | None:
        """The results that came with the file, or None if it isn't an issued study."""
        return _issued(self._core.issued())

    def check_issued(self, model: Study | str | os.PathLike[str] | None = None, search: bool = False) -> IssuedCheck:
        """Solve the cases of an issued study again, and compare the results with the issued ones.

        With another model, such as the one of today, this tells whether the study still holds there. The equipment and the relay settings
        are then those of that model. search=True also searches for the worst cases again, which takes longer.
        """
        other = None if model is None else model._core if isinstance(model, Study) else _core.Study("file", os.fspath(model))
        return _check(self._core.check_issued(other, search))

    def clear_history(self) -> None:
        """Remove the earlier versions with the next save. The history then says who cleared it, and how many versions it had."""
        self._core.clear_history()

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
                    tap_changers: bool = True, restored: Iterable[Equipment] = (), changes: Changes | None = None) -> tuple[Any, ...]:
        if method not in _METHODS:
            raise StudyError(f"method should be one of {', '.join(map(repr, _METHODS))}.")
        return (load_scale, generation_scale, self._refs(outages), (_METHODS[method], flat_start, max_iterations, tolerance_pu, q_limits, tap_changers),
                self._refs(restored), self._settings(changes or {}))

    def power_flow(self, *, load_scale: float = 1.0, generation_scale: float = 1.0, outages: Iterable[Equipment] = (),
                   restored: Iterable[Equipment] = (), changes: Changes | None = None, method: Method = "newton", flat_start: bool = False, max_iterations: int = 50, tolerance_pu: float = 1e-6,
                   q_limits: bool = True, tap_changers: bool = True) -> PowerFlow:
        """Solve the power flow. The study itself is not changed.

        load_scale and generation_scale multiply every load and every generator's real power.
        outages is the equipment to take out of service for this solution, restored is equipment to put in service.
        changes gives equipment other values for this solution, such as {study.loads[3]: {"p_mw": 55}}.
        flat_start begins from 1.0 per unit instead of the voltages stored in the study.
        Check .converged on the result before using its numbers.
        """
        conditions = self._conditions(load_scale, generation_scale, outages, method, flat_start, max_iterations, tolerance_pu, q_limits,
                                      tap_changers, restored, changes)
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
        return PowerFlow(*raw["summary"], Results("bus", ("bus",), buses), Results("branch", tuple(_BRANCH_ENDS), branches), tuple(raw["warnings"]),
                         _asked=Asked(self, self._edits, conditions))

    def _fault_request(self, at: Any, type: str, r_ohm: float, x_ohm: float) -> tuple[Any, ...]:
        if type not in _FAULT_TYPES:
            raise StudyError(f"There is no fault type {type!r}. Use one of {', '.join(_FAULT_TYPES)}.")
        if isinstance(at, LinePoint):
            line = self._number("line", at.line)
            where = (4 if _is_open(type) else 1) if not at.open_end else 2 if at.percent == 0.0 else 3
            if _is_open(type) and where != 4:
                raise StudyError("Open conductors need a point on a line, such as line.point(50).")
            return where, _FAULT_TYPES[type], 0, line, at.percent, r_ohm, x_ohm
        if isinstance(at, Equipment) and at.kind == "line":
            raise StudyError(f"Say where on {at}: use line.point(50) for the middle.")
        if _is_open(type):
            raise StudyError("Open conductors need a point on a line, such as line.point(50).")
        return 0, _FAULT_TYPES[type], self._number("bus", at), 0, 50.0, r_ohm, x_ohm

    def _place(self, at: Any) -> Equipment | LinePoint:
        return at if isinstance(at, LinePoint) else self._item("bus", self._number("bus", at))

    def fault(self, at: equipment.Bus | LinePoint | int | str, type: FaultType = "3LG", *, r_ohm: float = 0.0, x_ohm: float = 0.0,
              outages: Iterable[Equipment] = (), restored: Iterable[Equipment] = (), changes: Changes | None = None,
              from_power_flow: bool = False, load_scale: float = 1.0, generation_scale: float = 1.0, inverters: bool = True) -> Fault:
        """Solve one fault, with the voltages and currents it causes everywhere. The study itself is not changed.

        at is a bus, or a point on a line from line.point(50) or line.open_end("from").
        type is "3LG", "2LG", "1LG" or "LL", optionally with the phases, as in "1LG-B" or "LL-CA". On a line it can also be "1OPEN"
        or "2OPEN": one or two conductors open. These always start from the power flow, because they change the current that the
        line carries, and have no fault impedance. The currents of the fault are then those that still flow through the line at
        the opening.
        r_ohm and x_ohm are the fault impedance.
        outages, restored and changes are as in power_flow().
        from_power_flow starts from solved voltages instead of 1.0 per unit everywhere. The scales only matter then.
        inverters set to False leaves out inverter-based sources.
        """
        from_power_flow = from_power_flow or _is_open(type)
        outages = [outages] if isinstance(outages, Equipment) else list(outages)
        conditions = self._conditions(load_scale, generation_scale, outages, restored=restored, changes=changes)
        request = self._fault_request(at, type, r_ohm, x_ohm)
        raw = self._core.faults(conditions, [request], from_power_flow, inverters, True, True)[0]
        names = {kind: self._names(kind) for kind in ("bus", *_BRANCH_ENDS, "generator", "inverter", "grounding_bank")}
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
        neutrals = [NeutralFault(kind, id, names[kind][id], end, amps) for (kind, id), end, amps in raw["neutrals"]]
        place = self._place(at)
        return Fault(place, str(place), type, ", ".join(map(str, outages)), *_point(raw["point"]), Results("bus", ("bus",), buses),
                     Results("branch", tuple(_BRANCH_ENDS), branches), Results("source", ("generator", "inverter"), sources), neutrals,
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
        For "1OPEN" and "2OPEN" set from_power_flow to True.
        relays set to True also works out what every relay does for every fault, for Sweep.relay_table().
        """
        places = [at] if isinstance(at, (Equipment, LinePoint, int, str)) else list(at)
        wanted_types = [types] if isinstance(types, str) else list(types)
        if not from_power_flow and any(map(_is_open, wanted_types)):
            raise StudyError("Open conductors change the current that a line carries. Set from_power_flow=True, which then counts for every type.")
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

    def coverage(self, relays: equipment.Relay | Iterable[equipment.Relay] | None = None) -> Coverage:
        """How far the elements of some relays see, or of all. See relay.coverage()."""
        return _pairs.coverage(self, _pairs.relay_numbers(self, relays))

    def find_coverage(self, relays: equipment.Relay | Iterable[equipment.Relay] | None = None) -> Coverage:
        """Try nearby outages for how far some relays see, or all, on all processor cores. See relay.find_coverage()."""
        return _pairs.find_coverage(self, _pairs.relay_numbers(self, relays))

    def check_coordination(self) -> Coordination:
        """Check every coordination pair that is on, in its worst cases and in your own.

        The same as study.pairs.results(). Run study.pairs.find_worst() first. study.pairs also lets you choose what is checked.
        """
        return self.pairs.results()

    def plot_curves(self, elements: Any, fault: Fault | None = None, *, base_kv: float | None = None) -> Any:
        """Plot time-current curves on log-log axes, with the operating times for a fault.

        elements is one or more of relay.overcurrent["51P"], whole relays, and lines or transformers for their damage curves.
        base_kv is the voltage the amps are given at, for relays at different voltages. It starts as that of the first one.
        Returns the matplotlib axes, to change or save.
        """
        from . import _plots

        return _plots.curves(self, elements, fault, base_kv)

    def trip_times(self, elements: Any, fault: Fault, *, lines: Any = None) -> Table:
        """When relays trip, by where this fault is on its line: seconds for each, or None where it does not trip.

        elements is one or more relays, for their first trip, or zones and overcurrent elements such as relay.zones["Z2P"].
        lines is where to move the fault, instead of its own line: lines that follow each other, in that order. Percents count in
        the direction of the path, and from the start of the line if there is only one. Places are closer together where
        something starts or stops tripping. These are relay times, without the breaker.
        """
        items, times = self._trip_times(elements, fault, lines)
        return Table(["line", "percent", *map(str, items)],
                     ([str(line), percent, *(None if trip is None else trip[0] for trip in trips)] for line, _, places in times for percent, trips in places))

    def plot_times(self, elements: Any, fault: Fault, *, lines: Any = None) -> Any:
        """Plot trip_times(): time against distance, with one line for each relay or element. Returns the matplotlib axes."""
        from . import _plots

        return _plots.times(*self._trip_times(elements, fault, lines), fault)

    def _trip_times(self, elements: Any, fault: Fault, lines: Any) -> tuple[list[Any], list[tuple[Any, bool, list[tuple[float, list[Any]]]]]]:
        asked = fault._asked
        if asked is None or asked.study is not self or asked.fault is None:
            raise StudyError("The fault should come from fault() of the same study.")
        items = list(dict.fromkeys([elements] if isinstance(elements, (Equipment, RelayElement)) else elements))
        for item in items:
            if not isinstance(item, (RelayBase, OvercurrentBase, DistanceZoneBase)):
                raise StudyError(f"{item} has no trip time. Give relays, zones or overcurrent elements.")
            if (item if isinstance(item, RelayBase) else item.relay).study is not self:
                raise StudyError(f"{item} belongs to another study.")
        if not items:
            raise StudyError("There is nothing to time. Give relays, zones or overcurrent elements.")
        wanted = [(item.id, "") if isinstance(item, RelayBase) else (item.relay.id, item.name) for item in items]
        path = [] if lines is None else [lines] if isinstance(lines, (Equipment, int, str)) else list(lines)
        raw = self._core.trip_times(asked.conditions, asked.fault, asked.from_power_flow, asked.inverters, wanted, [self._number("line", line) for line in path])
        if any(not places for _, _, places in raw):
            raise StudyError("This fault cannot be solved on this line.")
        return items, [(self.lines[number], from_first, places) for number, from_first, places in raw]


def _point(raw: tuple[Any, ...]) -> tuple[Any, ...]:
    base_kv, current, voltage, z0, z1, z2, x_over_r, settled = raw
    return base_kv, Phasors(*current), Phasors(*voltage), z0, z1, z2, x_over_r, settled
