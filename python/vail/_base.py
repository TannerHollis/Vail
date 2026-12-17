"""What every kind of equipment, and every list of equipment, can do."""

from __future__ import annotations

import difflib
import fnmatch
import operator
from dataclasses import dataclass
from typing import TYPE_CHECKING, Any, Generic, Iterable, Iterator, Literal, Mapping, TypeVar

from ._core import StudyError
from .table import Table

if TYPE_CHECKING:
    from .equipment import (Bus, CaseStudy, Contingency, DifferentialElements, DistanceZones, GroundingBank, Line, OvercurrentElement,
                            OvercurrentElements, PilotScheme, Relay, RelayDevice, RelayDevices, Transformer, Transformer3)
    from ._pairs import Pair, RuledOut, Terminal
    from .results import Coordination, Coverage, Fault, PowerFlow, StudyResults
    from ._study import Study

T = TypeVar("T", bound="Equipment")
E = TypeVar("E", bound="RelayElement")

FaultType = Literal["3LG", "2LG", "1LG", "LL", "3L", "2LG-BC", "2LG-CA", "2LG-AB", "1LG-A", "1LG-B", "1LG-C", "LL-BC", "LL-CA", "LL-AB",
                    "1OPEN", "2OPEN", "1OPEN-A", "1OPEN-B", "1OPEN-C", "2OPEN-BC", "2OPEN-CA", "2OPEN-AB"]
Method = Literal["newton", "fast decoupled", "dc"]
End = Literal["from", "to", "primary", "secondary", "tertiary", "neutral", "primary neutral", "secondary neutral", "tertiary neutral"]
"""Where a relay can be. "neutral" is the one that the windings of an autotransformer share, or that of a grounding bank."""

Changes = Mapping["Equipment", Mapping[str, float]]
"""Values that differ from the base model: {study.loads[3]: {"p_mw": 55.0}}"""

# Which properties a case can change, and what the model calls them.
_SOURCE = {"p_mw": "mw", "q_mvar": "mvar", "v_set_pu": "voltage"}
_TAPS = {"tap_primary_pu": "tap primary", "tap_secondary_pu": "tap secondary"}
RELAY_PLACES = ("line", "transformer", "transformer3", "grounding_bank")
CHANGEABLE: dict[str, dict[str, str]] = {
    "generator": _SOURCE, "inverter": _SOURCE, "load": {"p_mw": "mw", "q_mvar": "mvar"}, "shunt": {"b_mvar": "mvar"},
    "transformer": _TAPS, "transformer3": {**_TAPS, "tap_tertiary_pu": "tap tertiary"}}

USUAL_PHASES = {"1LG": "1LG-A", "LL": "LL-BC", "2LG": "2LG-BC", "1OPEN": "1OPEN-A", "2OPEN": "2OPEN-BC"}
"""Fault types written without phases, and what they mean."""


def _refuse_unknown(item: Any, name: str) -> None:
    if name not in item._fields:
        close = difflib.get_close_matches(name, item._fields, 1, 0.5)
        raise AttributeError(f"{type(item).__name__} has no property {name!r}." + (f" Did you mean {close[0]!r}?" if close else ""))


class Equipment:
    """One item in a study. Reading or setting a property reads or changes the study itself."""

    __slots__ = ("study", "id")
    kind: str = ""
    _fields: tuple[str, ...] = ()
    _by_hand: tuple[str, ...] = ()
    """Properties that are not stored under their own name."""

    study: Study
    id: int

    def __init__(self, study: Study, id: int) -> None:
        object.__setattr__(self, "study", study)
        object.__setattr__(self, "id", id)

    def __setattr__(self, name: str, value: Any) -> None:
        if name in ("study", "id", "uid"):
            raise StudyError(f"{name} cannot be changed." + (" Use renumber()." if self.kind == "bus" and name == "id" else ""))
        _refuse_unknown(self, name)
        object.__setattr__(self, name, value)

    def _get(self, field: str) -> Any:
        return self.study._core.get(self.kind, self.id, field)

    def _link(self, field: str, kind: str) -> Any:
        number = self._get(field)
        return self.study._item(kind, number) if number else None

    def _set(self, field: str, value: Any) -> None:
        self._set_all({field: value})

    def _set_all(self, fields: dict[str, Any]) -> None:
        self.study._core.set(self.kind, self.id, fields)
        self.study._changed()

    @classmethod
    def _stored(cls, study: Study, name: str, value: Any) -> dict[str, Any]:
        """How one property is stored, for those that are not stored under their own name."""
        return {name: value}

    def values(self) -> dict[str, Any]:
        """Every property and its value."""
        return {name: getattr(self, name) for name in self._fields}

    def update(self, **values: Any) -> None:
        """Set several properties. If one is refused, none is changed."""
        with self.study.edit(f"Change {self}"):
            for name, value in values.items():
                setattr(self, name, value)

    def remove(self) -> None:
        """Delete it, with anything that cannot exist without it, such as the branches on a deleted bus."""
        self.study._core.remove(self.kind, self.id)
        self.study._changed()

    @property
    def uid(self) -> str:
        """What tells it apart from every other item, for as long as it exists. Unlike its number, it never changes and is never used
        again, so it finds the same item in another version of the study."""
        return self._get("uid")

    @property
    def exists(self) -> bool:
        """False once it has been deleted."""
        return self.study._core.has(self.kind, self.id)

    def __eq__(self, other: object) -> bool:
        return isinstance(other, Equipment) and self._key == other._key and self.study is other.study

    def __hash__(self) -> int:
        return hash(self._key)

    @property
    def _key(self) -> tuple[str, int]:
        return self.kind, self.id

    def __str__(self) -> str:
        return getattr(self, "name", "") or f"{self.kind} {self.id}"

    def __repr__(self) -> str:
        if not self.exists:
            return f"<{type(self).__name__} {self.id}, deleted>"
        name = getattr(self, "name", "")
        return f"<{type(self).__name__} {self.id}{f' {name!r}' if name else ''}>"


class BusBase(Equipment):
    __slots__ = ()

    @property
    def equipment(self) -> list[Equipment]:
        """Everything connected to this bus: branches, sources, loads, shunts and grounding banks."""
        return [self.study._item(kind, id) for kind, id in self.study._connections().get(self.id, ())]

    @property
    def lines(self) -> list[Line]:
        """The lines connected to this bus."""
        return [e for e in self.equipment if e.kind == "line"]  # type: ignore[misc]

    @property
    def neighbors(self) -> list[Bus]:
        """The buses one branch away, whether or not the branch is in service."""
        found: dict[int, Any] = {}
        for item in self.equipment:
            for name in ("bus_from", "bus_to", "bus_primary", "bus_secondary", "bus_tertiary"):
                if name in item._fields:
                    bus = getattr(item, name)
                    if bus.id != self.id:
                        found[bus.id] = bus
        return list(found.values())

    def renumber(self, number: int) -> None:
        """Give the bus another number. Everything connected to it follows."""
        self.study._core.set("bus", self.id, {"id": number})
        object.__setattr__(self, "id", operator.index(number))
        self.study._changed()

    def move_to(self, x: float, y: float) -> None:
        """Place the bus on the diagram. y increases downwards."""
        self._set_all({"pos_x": x, "pos_y": y, "has_pos": True})


@dataclass(frozen=True)
class LinePoint:
    """A place to put a fault on a line. Made by Line.point() and Line.open_end()."""

    line: Line
    percent: float
    open_end: bool = False

    def __str__(self) -> str:
        return f"{self.line}, {self.percent:g}%" + (", breaker open" if self.open_end else "")


class BranchBase(Equipment):
    __slots__ = ()

    @property
    def relays(self) -> list[Relay]:
        """The relays on this line or transformer."""
        return [r for r in self.study.relays if r.branch == self]

    def _damage(self) -> tuple[list[tuple[float, float]], float, float | None]:
        found = self.study._core.damage(self.id, self.kind == "transformer")
        if found is None:
            needed = "self_cooled_mva" if self.kind == "transformer" else "conductor_kcmil, conductor_start_c and conductor_limit_c"
            raise StudyError(f"{self} has no damage curve yet. Set its {needed}.")
        return found

    def damage_points(self) -> list[tuple[float, float]]:
        """How long it withstands current, as (amps, seconds). Amps are at the voltage of the line, or of the primary bus of a transformer.

        Transformers follow the IEEE C57.109 curve for liquid-immersed units, conductors ICEA P-32-382.
        Above 5 MVA the largest current through a transformer is taken from faults at both sides, so it depends on the network.
        """
        return self._damage()[0]

    def damage_time(self, amps: float) -> float | None:
        """Seconds it withstands this current, or None if the curve does not reach down to it. Amps as in damage_points()."""
        time = self.study._core.damage_time(self.id, self.kind == "transformer", amps)
        if time is None:
            self._damage()  # for its message if the data is missing
        return time


class LineBase(BranchBase):
    __slots__ = ()

    def point(self, percent: float) -> LinePoint:
        """A point along the line, in percent of its length from bus_from."""
        if not 0.0 < percent < 100.0:
            raise StudyError("A point along a line is between 0 and 100 percent. Put the fault on the bus for its ends, "
                             "or use open_end() for a fault just past an open breaker.")
        return LinePoint(self, float(percent))  # type: ignore[arg-type]

    def points(self, percents: Iterable[float]) -> list[LinePoint]:
        """Several points along the line, such as line.points(range(5, 100, 5))."""
        return [self.point(p) for p in percents]

    def open_end(self, end: Literal["from", "to"]) -> LinePoint:
        """The line side of the breaker at one end, with that breaker open."""
        if end not in ("from", "to"):
            raise StudyError('end should be "from" or "to".')
        return LinePoint(self, 0.0 if end == "from" else 100.0, True)  # type: ignore[arg-type]


class CaseBase(Equipment):
    """What cases, studies and contingencies have in common."""

    __slots__ = ()
    _by_hand = ("at", "outages", "restored", "changes", "pair", "terminals")

    @property
    def outages(self) -> list[Equipment]:
        """Equipment taken out of service."""
        return [self.study._item(kind, id) for kind, id in self._get("outages")]

    @outages.setter
    def outages(self, value: Iterable[Equipment]) -> None:
        self._set("outages", self.study._refs(value))

    @property
    def restored(self) -> list[Equipment]:
        """Equipment put in service, although it is out of service in the base model."""
        return [self.study._item(kind, id) for kind, id in self._get("restored")]

    @restored.setter
    def restored(self, value: Iterable[Equipment]) -> None:
        self._set("restored", self.study._refs(value))

    @property
    def changes(self) -> dict[Equipment, dict[str, float]]:
        """Values that differ from the base model, such as {study.loads[3]: {"p_mw": 55.0}}. Set all of them at once.

        Generators and inverters can change p_mw, q_mvar and v_set_pu, loads p_mw and q_mvar, shunts b_mvar,
        and transformers their taps. The scales do not apply to these values.
        """
        found: dict[Equipment, dict[str, float]] = {}
        for s in self._get("settings"):
            kind, id = s["on"]
            name = next(n for n, what in CHANGEABLE[kind].items() if what == s["what"])
            found.setdefault(self.study._item(kind, id), {})[name] = s["value"]
        return found

    @changes.setter
    def changes(self, value: Changes) -> None:
        self._set("settings", self.study._settings(value))

    @classmethod
    def _stored(cls, study: Study, name: str, value: Any) -> dict[str, Any]:
        if name in ("outages", "restored"):
            return {name: study._refs(value)}
        if name == "changes":
            return {"settings": study._settings(value)}
        if name == "pair":
            from ._pairs import Pair

            if not isinstance(value, Pair) or value.study is not study:
                raise StudyError(f"{value!r} is not a coordination pair of this study.")
            return {"pair_id": value._set(), "custom": True}
        if name == "terminals":
            from ._pairs import stored_terminals

            return {name: stored_terminals(study, value)}
        if name == "at":
            return _stored_place(study, value)
        if name == "type":
            return {name: USUAL_PHASES.get(value, value)}
        return {name: value}

    def _conditions(self) -> dict[str, Any]:
        return {name: value for name, value in self.values().items() if name != "name"}


class PowerFlowCaseBase(CaseBase):
    __slots__ = ()

    def run(self) -> PowerFlow:
        """Solve it."""
        return self.study.power_flow(**self._conditions())


class FaultPlace(CaseBase):
    """Where a fault is and its type."""

    __slots__ = ()

    @property
    def at(self) -> Bus | LinePoint:
        """What is faulted: a bus, or a point on a line."""
        where = self._get("where")
        if where == "bus":
            return self.study._item("bus", self._get("bus_id"))
        line = self.study._item("line", self._get("line_id"))
        if where == "line":
            return LinePoint(line, self._get("percent"))
        return line.open_end("from" if where == "from end open" else "to")

    @at.setter
    def at(self, value: Bus | LinePoint | int | str) -> None:
        self._set_all(_stored_place(self.study, value))

    @property
    def type(self) -> FaultType:
        """Type of fault, with its phases. "1OPEN" and "2OPEN" need a point on a line, and turn from_power_flow on."""
        return self._get("type")

    @type.setter
    def type(self, value: FaultType) -> None:
        self._set("type", USUAL_PHASES.get(value, value))


class FaultCaseBase(FaultPlace):
    __slots__ = ()

    def run(self) -> Fault:
        """Solve it, with the voltages and currents it causes everywhere."""
        return self.study.fault(**self._conditions())


class CaseStudyBase(CaseBase):
    __slots__ = ()

    @property
    def terminals(self) -> list[Terminal]:
        """The terminals a coordination study shows the pairs of.

        Set it to lines, transformers, relays or (line, "from"). A line or transformer stands for all of its ends. Its neutrals
        only count where they have a relay.
        """
        from ._pairs import Terminal

        out = []
        for t in self._get("terminals"):
            names = {stored: name for stored, name, _ in self.study._core.ends(t["branch"])}
            out.append(Terminal(self.study._item(*t["branch"]), names.get(t["end"], t["end"])))  # type: ignore[arg-type]
        return out

    @terminals.setter
    def terminals(self, value: Iterable[Any]) -> None:
        self._set_all(self._stored(self.study, "terminals", value))

    @property
    def pairs(self) -> list[Pair]:
        """The pairs of a coordination study: those that are on, with a relay at one of its terminals."""
        from ._pairs import Pair

        return [Pair(self.study, key) for _, _, keys in self.study._core.terminal_pairs(self.id) for key in keys]

    @property
    def contingencies(self) -> list[Contingency]:
        """The contingencies of a power flow study, in order."""
        return [c for c in self.study.contingencies if c.case_study == self]

    def __getitem__(self, name: str) -> Contingency:
        """The contingency with this name."""
        return _by_name(self, self.contingencies, name)

    def add(self, name: str, *, outages: Iterable[Equipment] = (), restored: Iterable[Equipment] = (), changes: Changes | None = None,
            load_scale: float = 1.0, generation_scale: float = 1.0, notes: str = "") -> Contingency:
        """Add a contingency. With only a name it is the base model as it is.

        outages is taken out of service, restored is put in service, and changes gives equipment other values:
            peak.add("Tie out", outages=[tie], changes={study.loads[3]: {"p_mw": 55}})
        """
        return self.study.contingencies.add(self, name, outages=outages, restored=restored, changes=changes or {}, load_scale=load_scale,  # type: ignore[arg-type]
                                            generation_scale=generation_scale, notes=notes)

    def add_outages(self, equipment: Iterable[Equipment], start: Contingency | None = None) -> list[Contingency]:
        """Add one contingency for each piece of equipment, with that one out of service.

        They start from the first contingency or the one given, with its changes. Equipment that is out of
        service already is left out.
        """
        start = start or next(iter(self.contingencies), None)
        if start is None:
            raise StudyError(f"{self} has no contingency to start from. Add one first.")
        if start.case_study != self:
            raise StudyError(f"{start} is in another study.")
        made = self.study._core.add_outages(start.id, self.study._refs(equipment))
        self.study._changed()
        return [self.study._item("contingency", id) for id in made]

    def results(self) -> StudyResults | Coordination:
        """Solve everything in this study with the model as it is now, and compare with the accepted results."""
        if self._get("type") == "coordination":
            return self.study.pairs.results(self.pairs)
        return self.study._study_results(self.id, 0)

    def accept(self) -> None:
        """Solve everything, and keep the results as the ones that later changes are compared with."""
        if self._get("type") == "coordination":
            self.study.pairs.accept(self.pairs)
        else:
            self.study._study_results(self.id, 0, keep=True)

    def duplicate(self) -> CaseStudy:
        """Copy the study with everything in it."""
        return _duplicate(self)


class ContingencyBase(CaseBase):
    __slots__ = ()

    def run(self) -> PowerFlow:
        """Solve the power flow under this contingency, the way its study says."""
        setup = {name: self.case_study._get(name) for name in ("method", "flat_start", "max_iterations", "tolerance_pu", "q_limits", "tap_changers")}  # type: ignore[attr-defined]
        return self.study.power_flow(**self._changed_from_base(), **setup)

    def results(self) -> StudyResults:
        """Solve only this contingency of the study, and compare with the accepted results."""
        return self.study._study_results(0, self.id)

    def accept(self) -> None:
        """Solve it, and keep its results as the ones that later changes are compared with."""
        self.study._study_results(0, self.id, keep=True)

    def duplicate(self) -> Contingency:
        """Copy it within the study."""
        return _duplicate(self)

    def _changed_from_base(self) -> dict[str, Any]:
        return {name: getattr(self, name) for name in ("load_scale", "generation_scale", "outages", "restored", "changes")}


class PairCaseBase(FaultPlace):
    __slots__ = ()

    @property
    def pair(self) -> Pair:
        """The coordination pair it belongs to."""
        for pair in self.study.pairs:
            if self.id in pair._row()[7]:
                return pair
        raise StudyError(f"{self!r} is not in the study any more.")

    @property
    def check(self) -> tuple[str, str]:
        """What it checks, as in Pair.matrix: (element of the primary, element of the backup), with "*" for any element."""
        return self._get("check_primary"), self._get("check_backup")

    def __setattr__(self, name: str, value: Any) -> None:
        if name == "check":  # stored as two fields, so not one of those that are listed
            object.__setattr__(self, name, value)
        else:
            super().__setattr__(name, value)

    @check.setter
    def check(self, value: tuple[str, str]) -> None:
        self.pair._need_check(value)
        self._set_all({"check_primary": value[0], "check_backup": value[1]})

    @property
    def custom(self) -> bool:
        """True for a case that you added, False for the worst case of a check."""
        return self._get("custom")

    @property
    def fixed(self) -> bool:
        """True for a worst case that you chose yourself with pair.choose_worst(). A search leaves it alone."""
        return self._get("fixed")

    def _set_all(self, fields: dict[str, Any]) -> None:
        if "notes" not in fields and not self.custom:
            raise StudyError("A worst case cannot be changed. Rule the outage out, use pair.choose_worst(), or add a case of your own with pair.add_case().")
        super()._set_all(fields)

    def remove(self) -> None:
        """Delete it. A worst case that you chose makes place for the one that was found, which stays until it is ruled out."""
        if self.custom:
            super().remove()
        elif self.fixed:
            self.study._core.release_worst(self.id)
            self.study._changed()
        else:
            raise StudyError("This worst case was found, so it cannot be deleted. Use pair.rule_out() if it cannot happen.")

    def run(self) -> Fault:
        """Solve it, with the voltages and currents it causes everywhere."""
        names = ("at", "type", "r_ohm", "x_ohm", "from_power_flow", "inverters", "load_scale", "generation_scale", "outages", "restored", "changes")
        return self.study.fault(**{name: getattr(self, name) for name in names})


def _by_name(owner: Any, items: list[Any], name: str) -> Any:
    for item in items:
        if item.name == name:
            return item
    raise StudyError(f"{owner} has no {name!r}. It has: {', '.join(i.name for i in items) or 'nothing yet'}.")


def _duplicate(item: Any) -> Any:
    made = item.study._core.duplicate(item.kind, item.id)
    item.study._changed()
    return item.study._item(item.kind, made)


def _stored_place(study: Study, at: Any) -> dict[str, Any]:
    if isinstance(at, LinePoint):
        where = "line" if not at.open_end else "from end open" if at.percent == 0.0 else "to end open"
        return {"where": where, "line_id": study._number("line", at.line), "percent": at.percent, "bus_id": 0}
    if isinstance(at, Equipment) and at.kind == "line":
        raise StudyError(f"Say where on {at}: use line.point(50) for the middle.")
    return {"where": "bus", "bus_id": study._number("bus", at), "line_id": 0}


class RelayBase(Equipment):
    __slots__ = ()
    _by_hand = ("branch", "end")

    @property
    def branch(self) -> Line | Transformer | Transformer3 | GroundingBank:
        """The line, transformer or grounding bank it protects."""
        return self.study._item(*self._get("branch"))

    @branch.setter
    def branch(self, value: Line | Transformer | Transformer3 | GroundingBank | str) -> None:
        self._set_all(self._stored(self.study, "branch", value))

    def _place(self) -> tuple[str, int | None]:
        stored = self._get("end")
        for end, name, bus in self.study._core.ends(self._get("branch")):
            if end == stored:
                return name, bus
        return stored, None  # the winding is not grounded any more

    @property
    def end(self) -> End:
        """The end it is at: "from" or "to" of a line, "primary", "secondary" or "tertiary" of a transformer. It looks into the branch.

        Or a neutral: "primary neutral" and so on where that winding is grounded, and "neutral" for an autotransformer or grounding
        bank. There it measures the current that comes up from ground, as 3I0, and forward is out of the winding."""
        return self._place()[0]  # type: ignore[return-value]

    @end.setter
    def end(self, value: End) -> None:
        self._set_all(self._stored(self.study, "end", value))

    @property
    def bus(self) -> Bus:
        """The bus it is at. For a neutral, the bus of its winding."""
        bus = self._place()[1]
        if bus is None:
            raise StudyError(f"The winding that {self} is in the neutral of is not grounded any more.")
        return self.study._item("bus", bus)

    @property
    def devices(self) -> RelayDevices:
        """The relays at this breaker, if they are recorded: relay.devices["A"]. The first one added is the one that the elements
        already there are in, so their names get its own in front: "Z1P" becomes "A.Z1P"."""
        from .equipment import RelayDevices

        return RelayDevices(self)  # type: ignore[arg-type]

    @property
    def overcurrent(self) -> OvercurrentElements:
        """Its overcurrent elements: relay.overcurrent["51P"]."""
        from .equipment import OvercurrentElements

        return OvercurrentElements(self)  # type: ignore[arg-type]

    @property
    def zones(self) -> DistanceZones:
        """Its distance zones: relay.zones["Z1P"]."""
        from .equipment import DistanceZones

        return DistanceZones(self)  # type: ignore[arg-type]

    @property
    def differential(self) -> DifferentialElements:
        """Its differential elements: relay.differential["87L"]."""
        from .equipment import DifferentialElements

        return DifferentialElements(self)  # type: ignore[arg-type]

    @property
    def pilot(self) -> PilotScheme:
        """How it works together with the relay at the other end."""
        from .equipment import PilotScheme

        return PilotScheme(self)  # type: ignore[arg-type]

    def set_ratios(self, *, ct_primary_amps: float | None = None, ct_secondary_amps: float | None = None,
                   vt_primary_kv_ll: float | None = None, vt_secondary_v_ll: float | None = None) -> None:
        """Give all its elements the same CT and VT ratio. Each has its own: relay.overcurrent["51P"].ct_primary_amps."""
        ratios = {name: value for name, value in (("ct_primary_amps", ct_primary_amps), ("ct_secondary_amps", ct_secondary_amps),
                                                  ("vt_primary_kv_ll", vt_primary_kv_ll), ("vt_secondary_v_ll", vt_secondary_v_ll)) if value is not None}
        with self.study.edit(f"Change Ratios of {self}"):
            for where in ("oc_elements", "distance_zones", "diff_elements"):
                self._set(where, [{**element, **ratios} for element in self._get(where)])

    def coverage(self) -> Coverage:
        """How far each zone and overcurrent element sees, with the worst outage for each line.

        On the line that the relay protects, the worst is the least it covers. On every line that leaves the far end, it is the
        farthest it reaches. Run find_coverage() first. If the line has a maximum load, .load says how close that comes.
        """
        from ._pairs import coverage

        return coverage(self.study, [self.id])

    def find_coverage(self) -> Coverage:
        """Try nearby outages for how far it sees, and keep the worst ones. Returns all of them, the worst first.

        What to try is set for all searches: study.pairs.buses_out, two_out and fault_types.
        """
        from ._pairs import find_coverage

        return find_coverage(self.study, [self.id])

    @property
    def ruled_out(self) -> list[RuledOut]:
        """Outages that do not count for how far it sees."""
        from ._pairs import RuledOut

        return [RuledOut(tuple(self.study._item(kind, id) for kind, id in refs), note) for refs, note in self.study._core.rule_out_coverage(self.id)]

    def rule_out(self, outages: Equipment | Iterable[Equipment], note: str = "") -> None:
        """Say that an outage does not count for how far this relay sees. The next worst one takes its place.

        Equipment given together is one outage of all of it. If anything has changed since the last find_coverage(), run it again.
        """
        self.study._core.rule_out_coverage(self.id, self.study._refs(outages), note)
        self.study._changed()

    def bring_back(self, outages: Equipment | Iterable[Equipment]) -> None:
        """Let an outage count again that was ruled out."""
        self.study._core.rule_out_coverage(self.id, self.study._refs(outages), None)
        self.study._changed()

    def plot_reach(self, fault: Fault | None = None, *, blinders: bool = False, trajectory: bool = False) -> Any:
        """Plot its distance zones on the R-X plane in primary ohms, with what it sees of a fault. Returns the matplotlib axes.

        With blinders, zones that are blocked for load are drawn whole, with their blinders or load area.
        With trajectory, a faint line shows what it measures while the fault moves along its line, marked every 10 %."""
        from . import _plots

        return _plots.reach(self, fault, blinders, trajectory)

    @classmethod
    def _stored(cls, study: Study, name: str, value: Any) -> dict[str, Any]:
        if name == "branch":
            if isinstance(value, str):
                places = (study.lines, study.transformers, study.transformers3, study.grounding_banks)
                found: list[Any] = [item for items in places if (item := items.get(value)) is not None]  # type: ignore[attr-defined]
                if len(found) != 1:
                    raise StudyError(f"There is {'more than one' if found else 'no'} line, transformer or grounding bank called {value!r}.")
                value = found[0]
            if not isinstance(value, Equipment) or value.kind not in RELAY_PLACES or value.study is not study:
                raise StudyError("branch should be a line, transformer or grounding bank of this study, such as study.lines[1].")
            return {"branch": value._key}
        return {name: value}


class RelayPart:
    """Some of the settings of a relay. Reading or setting a property reads or changes the study itself."""

    __slots__ = ("relay",)
    _where = ""
    _fields: tuple[str, ...] = ()

    relay: Relay

    def __init__(self, relay: Relay) -> None:
        object.__setattr__(self, "relay", relay)

    def __setattr__(self, name: str, value: Any) -> None:
        if name == "relay":
            raise StudyError("relay cannot be changed.")
        _refuse_unknown(self, name)
        object.__setattr__(self, name, value)

    @property
    def _key(self) -> tuple[Any, ...]:
        return self.relay._key, self._where

    def _read(self) -> dict[str, Any]:
        return self.relay._get(self._where)

    def _get(self, field: str) -> Any:
        return self._read()[field]

    def _link(self, field: str, kind: str) -> Any:
        number = self._get(field)
        return self.relay.study._item(kind, number) if number > 0 else None

    def _number(self, kind: str, value: Any) -> int:
        return -1 if value is None else self.relay.study._number(kind, value)

    def _set(self, field: str, value: Any) -> None:
        self.relay._set(self._where, {field: value})

    def values(self) -> dict[str, Any]:
        """Every property and its value."""
        return {name: getattr(self, name) for name in self._fields}

    def update(self, **values: Any) -> None:
        """Set several properties. If one is refused, none is changed."""
        with self.relay.study.edit(f"Change {self}"):
            for name, value in values.items():
                setattr(self, name, value)

    def __eq__(self, other: object) -> bool:
        return isinstance(other, RelayPart) and self._key == other._key and self.relay.study is other.relay.study

    def __hash__(self) -> int:
        return hash(self._key)

    def __str__(self) -> str:
        return f"{self.relay} pilot scheme"

    def __repr__(self) -> str:
        return f"<{type(self).__name__} of {self.relay}>"


class RelayElement(RelayPart):
    """One element of a relay, known by its name."""

    __slots__ = ("_name",)
    _name: str

    def __init__(self, relay: Relay, name: str) -> None:
        super().__init__(relay)
        object.__setattr__(self, "_name", name)

    @property
    def _key(self) -> tuple[Any, ...]:
        return self.relay._key, self._where, self._name

    def _read(self) -> dict[str, Any]:
        for element in self.relay._get(self._where):
            if element["id"] == self._name:
                return element
        raise StudyError(f"{self.relay} has no element called {self._name!r} any more.")

    def _set(self, field: str, value: Any) -> None:
        self._read()  # for its message if the element is gone
        if field == "enabled_by":
            value = _enabler(self.relay, value)
        self.relay._set(self._where, [{**e, field: value} if e["id"] == self._name else e for e in self.relay._get(self._where)])

    @property
    def name(self) -> str:
        """Its name within the relay. Setting it also changes it where the relay and its pairs use it. Pilot schemes look for Z1, Z2, Z3 and 67 in the names of elements."""
        return self._name

    @name.setter
    def name(self, value: str) -> None:
        self._read()
        if not isinstance(value, str):
            raise StudyError("name should be text.")
        self.relay.study._core.rename_element(self.relay.id, self._name, value)
        object.__setattr__(self, "_name", value)
        self.relay.study._changed()

    @property
    def device(self) -> RelayDevice | None:
        """Which of the relays at the breaker it is in, or None if that is not recorded."""
        start = self._name.split(".", 1)[0]
        return self.relay.devices.get(start) if "." in self._name else None

    def move_to(self, device: RelayDevice | str) -> None:
        """Put it in another relay at the same breaker, which changes its name. What enabled it, or was enabled by it, no longer does."""
        self._read()
        if isinstance(device, RelayElement) and device.relay != self.relay:
            raise StudyError(f"{device} is at another breaker.")
        name = self.relay.study._core.move_element(self.relay.id, self._name, device.name if isinstance(device, RelayElement) else device)
        object.__setattr__(self, "_name", name)
        self.relay.study._changed()

    @property
    def exists(self) -> bool:
        """False once it has been deleted."""
        return self.relay.exists and any(e["id"] == self._name for e in self.relay._get(self._where))

    def remove(self) -> None:
        """Delete it from the relay. Elements that it enabled work without a condition from then on."""
        self._read()
        self.relay.study._core.remove_element(self.relay.id, self._name)
        self.relay.study._changed()

    def __str__(self) -> str:
        return f"{self.relay} {self._name}"

    def __repr__(self) -> str:
        return f"<{type(self).__name__} {self._name!r} of {self.relay}>" if self.exists else f"<{type(self).__name__} {self._name!r}, deleted>"


class DeviceBase(RelayElement):
    __slots__ = ()

    @property
    def name(self) -> str:
        """Its name at this breaker, with letters, digits and underscores. Setting it also changes the names of its elements."""
        return self._name

    @name.setter
    def name(self, value: str) -> None:
        self._read()
        if not isinstance(value, str):
            raise StudyError("name should be text.")
        self.relay.study._core.rename_device(self.relay.id, self._name, value)
        object.__setattr__(self, "_name", value)
        self.relay.study._changed()

    @property
    def elements(self) -> list[RelayElement]:
        """Its overcurrent elements, zones and differential elements."""
        return [e for part in (self.relay.overcurrent, self.relay.zones, self.relay.differential) for e in part if e.name.startswith(self._name + ".")]

    @property
    def device(self) -> RelayDevice | None:
        return self  # type: ignore[return-value]

    def move_to(self, device: Any) -> None:
        raise StudyError("A relay stays at its breaker. Move its elements instead.")

    def remove(self) -> None:
        """Delete it with its elements."""
        self._read()
        self.relay.study._core.remove_device(self.relay.id, self._name)
        self.relay.study._changed()


def _enabler(relay: Relay, value: Any) -> Any:
    """The name of the element that should enable another."""
    if isinstance(value, RelayElement):
        if value.relay != relay:
            raise StudyError(f"{value} is at another breaker. An element can only be enabled by one of the same relay.")
        return value.name
    return "" if value is None else value


class OvercurrentBase(RelayElement):
    __slots__ = ()

    @property
    def pickup_amps(self) -> float:
        """Pickup in primary amps."""
        return self._get("pickup_sec_amps") * self._get("ct_primary_amps") / self._get("ct_secondary_amps")

    def time_at(self, amps: float) -> float | None:
        """Operating time in seconds for a current in primary amps, or None if it does not operate. Ignores direction."""
        return self.relay.study._core.curve_time(self.relay.id, self._name, amps)

    def dial_for(self, amps: float, seconds: float) -> float | None:
        """The time dial that gives this time at a current in primary amps, or None if no dial does. Does not set it."""
        return self.relay.study._core.curve_dial(self.relay.id, self._name, amps, seconds)

    def curve_points(self, to_amps: float = 100_000.0) -> list[tuple[float, float]]:
        """The whole curve as (primary amps, seconds), from a vertical line at pickup."""
        return self.relay.study._core.curve_points(self.relay.id, self._name, to_amps)


def overcurrent_elements(study: Any, items: Any) -> list[Any]:
    """The elements meant by overcurrent elements, relays and lists of them. A relay stands for those in use that trip."""
    chosen: list[Any] = []
    for item in [items] if isinstance(items, (Equipment, RelayElement)) else items:
        if isinstance(item, (list, tuple, set, Collection, Elements)):
            chosen += overcurrent_elements(study, item)
            continue
        owner = item.relay if isinstance(item, RelayElement) else item
        if not isinstance(owner, RelayBase) or isinstance(item, RelayElement) and not isinstance(item, OvercurrentBase):
            raise StudyError(f"{item} has no time-current curve. Give overcurrent elements, such as relay.overcurrent[\"51P\"], or relays.")
        if owner.study is not study:
            raise StudyError(f"{item} belongs to another study.")
        chosen += [e for e in item.overcurrent if e.enabled and e.trips and (e.device is None or e.device.in_service)] if isinstance(item, RelayBase) else [item]
    return list(dict.fromkeys(chosen))


class DistanceZoneBase(RelayElement):
    __slots__ = ()

    def outline(self, *, whole: bool = False) -> list[complex]:
        """Corners of the zone on the R-X plane, in primary ohms. Without what is blocked for load, unless you ask for the whole zone."""
        return self.relay.study._core.zone_outline(self.relay.id, self._name, whole)

    def trajectory(self, fault: Fault) -> list[tuple[float, complex]]:
        """What it measures while this fault moves along its line: (percent of the line, primary ohms), from 1 % to 99 %.

        Percents count from the relay, or from the near end of a line beyond. It follows the loop that the zone measures for the
        fault itself. Places where the relay has less current than the zone needs are left out. Empty if the zone measures nothing."""
        return [point for piece in self._trajectory(fault) for point in piece]

    def _trajectory(self, fault: Fault) -> list[list[tuple[float, complex]]]:
        study, asked = self.relay.study, fault._asked
        if asked is None or asked.study is not study or asked.fault is None:
            raise StudyError("The fault should come from fault() of the same study.")
        loop = next((e.loop for e in fault.relays[self.relay].elements if e.element == self._name and e.ohms is not None), "")
        return study._core.trajectory(asked.conditions, asked.fault, asked.from_power_flow, asked.inverters, self.relay.id, self._name, loop)

    def load_limits(self) -> list[list[complex]]:
        """Its blinders, or the edges of its load area, as lines on the R-X plane in primary ohms. Empty if nothing blocks load."""
        return self.relay.study._core.load_limits(self.relay.id, self._name)

    def convert_ohms(self, to: Literal["primary", "secondary"]) -> None:
        """Give its ohms in primary or secondary values. The zone itself stays the same."""
        if to not in ("primary", "secondary"):
            raise StudyError('to should be "primary" or "secondary".')
        self.relay.study._core.convert_zone(self.relay.id, self._name, to == "primary")
        self.relay.study._changed()


class DifferentialBase(RelayElement):
    __slots__ = ()


class Elements(Generic[E]):
    """Elements of one relay, by name."""

    __slots__ = ("relay",)
    _type: type[E]
    _links: dict[str, tuple[str, str]] = {}

    def __init__(self, relay: Relay) -> None:
        self.relay = relay

    def _names(self) -> list[str]:
        return [e["id"] for e in self.relay._get(self._type._where)]

    def _add(self, name: str, values: dict[str, Any]) -> E:
        study, where = self.relay.study, self._type._where
        if where == "devices":
            with study.edit(f"Add {name} to {self.relay}"):
                study._core.add_device(self.relay.id, name)
                study._changed()
                made = self._type(self.relay, name)
                for key, value in values.items():
                    if value is not None:
                        setattr(made, key, value)
            return made
        element = {**study._core.blank_element(self.relay.id, where), "id": name}
        for key, value in values.items():
            if value is None:
                continue
            if key in self._links:
                key, kind = self._links[key]
                value = study._number(kind, value)
            element[key] = _enabler(self.relay, value) if key == "enabled_by" else value
        self.relay._set(where, [*self.relay._get(where), element])
        return self._type(self.relay, name)

    def get(self, name: str) -> E | None:
        """The element with this name, or None."""
        return self._type(self.relay, name) if name in self._names() else None

    def __getitem__(self, name: str) -> E:
        element = self.get(name)
        if element is None:
            raise StudyError(f"{self.relay} has no {self._type.__name__} {name!r}. It has: {', '.join(self._names()) or 'none'}.")
        return element

    def __contains__(self, name: object) -> bool:
        return name in self._names()

    def __iter__(self) -> Iterator[E]:
        return iter([self._type(self.relay, name) for name in self._names()])

    def __len__(self) -> int:
        return len(self._names())

    def __repr__(self) -> str:
        return f"<{type(self).__name__} of {self.relay}: {', '.join(self._names()) or 'none'}>"


class Collection(Generic[T]):
    """All equipment of one kind. Look items up by number or name: study.buses[3], study.lines["NORTH TIE"]."""

    __slots__ = ("study",)
    _type: type[T]
    _links: dict[str, tuple[str, str]] = {}

    def __init__(self, study: Study) -> None:
        self.study = study

    @property
    def _kind(self) -> str:
        return self._type.kind

    def _add(self, values: dict[str, Any]) -> T:
        given = {}
        for name, value in values.items():
            if value is None:
                continue
            if name in self._links:
                name, kind = self._links[name]
                value = self.study._number(kind, value)
            for key, part in self._type._stored(self.study, name, value).items():
                given[key] = {**given[key], **part} if isinstance(part, dict) and key in given else part
        number = self.study._core.add(self._kind, given)
        self.study._changed()
        return self._type(self.study, number)

    def _raw(self, name: str) -> list[Any]:
        """One property of every item, with linked items as their numbers."""
        if name == "id":
            return self.study._core.ids(self._kind)
        if name not in self._type._fields:
            close = difflib.get_close_matches(name, self._type._fields, 1, 0.5)
            raise StudyError(f"{self._type.__name__} has no property {name!r}." + (f" Did you mean {close[0]!r}?" if close else ""))
        if name in self._type._by_hand:
            return [getattr(item, name) for item in self]
        return self.study._core.column(self._kind, self._links[name][0] if name in self._links else name)

    def __len__(self) -> int:
        return len(self.study._core.ids(self._kind))

    def __iter__(self) -> Iterator[T]:
        return iter([self._type(self.study, id) for id in self.study._core.ids(self._kind)])

    def __contains__(self, key: object) -> bool:
        if isinstance(key, Equipment):
            return key.study is self.study and key.kind == self._kind and key.exists
        return isinstance(key, (int, str)) and self.get(key) is not None

    def get(self, key: int | str) -> T | None:
        """The item with this number or name, or None."""
        if isinstance(key, str):
            found = self.study._named(self._kind).get(key, [])
            if len(found) > 1:
                raise StudyError(f"{len(found)} of them are named {key!r}. Use a number: {', '.join(map(str, found))}.")
            return self._type(self.study, found[0]) if found else None
        number = operator.index(key)
        return self._type(self.study, number) if self.study._core.has(self._kind, number) else None

    def __getitem__(self, key: int | str) -> T:
        item = self.get(key)
        if item is None:
            close = difflib.get_close_matches(key, self.study._named(self._kind), 1) if isinstance(key, str) else []
            raise StudyError(f"There is no {self._type.__name__} {key!r} in this study." + (f" Did you mean {close[0]!r}?" if close else ""))
        return item

    def find(self, text: str) -> list[T]:
        """Items whose name contains the text, ignoring case. * and ? match anything, as in "SUB_?_138*"."""
        pattern = text.lower() if any(c in text for c in "*?") else f"*{_literal(text.lower())}*"
        return [self._type(self.study, id) for name, ids in self.study._named(self._kind).items()
                if fnmatch.fnmatchcase(name.lower(), pattern) for id in ids]

    def where(self, **conditions: Any) -> list[T]:
        """Items whose properties have these values, such as study.buses.where(base_kv=138, area=1)."""
        keep = [True] * len(self)
        for name, wanted in conditions.items():
            if name in self._links and wanted is not None:
                wanted = self.study._number(self._links[name][1], wanted)
            column = self._raw(name)
            keep = [k and (value or None if wanted is None else value) == wanted for k, value in zip(keep, column)]
        return [self._type(self.study, id) for id, k in zip(self.study._core.ids(self._kind), keep) if k]

    def values(self, name: str) -> list[Any]:
        """One property of every item, in order. Much faster than a loop."""
        column = self._raw(name)
        if name in self._links:
            return [self.study._item(self._links[name][1], number) if number else None for number in column]
        return column

    def table(self, *names: str) -> Table:
        """The items as a table, with every property or just the ones named."""
        chosen = names or ("id", *(f for f in self._type._fields if f != "graphic"))
        return Table(chosen, zip(*(self._raw(name) for name in chosen)))

    def __repr__(self) -> str:
        return f"<{type(self).__name__}: {len(self)}>"


def _literal(text: str) -> str:
    return text.replace("[", "[[]")
