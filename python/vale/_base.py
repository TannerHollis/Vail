"""What every kind of equipment, and every list of equipment, can do."""

from __future__ import annotations

import difflib
import fnmatch
import operator
from dataclasses import dataclass
from typing import TYPE_CHECKING, Any, Generic, Iterable, Iterator, Literal, TypeVar

from ._core import StudyError
from .table import Table

if TYPE_CHECKING:
    from .equipment import Bus, DifferentialElements, DistanceZones, Line, OvercurrentElements, PilotScheme, Relay, Transformer
    from .results import Fault, PowerFlow
    from ._study import Study

T = TypeVar("T", bound="Equipment")
E = TypeVar("E", bound="RelayElement")

FaultType = Literal["3LG", "2LG", "1LG", "LL", "3L", "2LG-BC", "2LG-CA", "2LG-AB", "1LG-A", "1LG-B", "1LG-C", "LL-BC", "LL-CA", "LL-AB"]
Method = Literal["newton", "fast decoupled", "dc"]
End = Literal["from", "to", "primary", "secondary"]

USUAL_PHASES = {"1LG": "1LG-A", "LL": "LL-BC", "2LG": "2LG-BC"}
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
        if name in ("study", "id"):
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
        """Everything connected to this bus: branches, sources, loads and shunts."""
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
    """What power flow and fault cases have in common."""

    __slots__ = ()
    _by_hand = ("at", "outages")

    @property
    def outages(self) -> list[Equipment]:
        """Equipment out of service in this case."""
        return [self.study._item(kind, id) for kind, id in self._get("outages")]

    @outages.setter
    def outages(self, value: Iterable[Equipment]) -> None:
        self._set("outages", self.study._refs(value))

    @classmethod
    def _stored(cls, study: Study, name: str, value: Any) -> dict[str, Any]:
        if name == "outages":
            return {name: study._refs(value)}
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


class FaultCaseBase(CaseBase):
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
        """Type of fault, with its phases."""
        return self._get("type")

    @type.setter
    def type(self, value: FaultType) -> None:
        self._set("type", USUAL_PHASES.get(value, value))

    def run(self) -> Fault:
        """Solve it, with the voltages and currents it causes everywhere."""
        return self.study.fault(**self._conditions())


def _stored_place(study: Study, at: Any) -> dict[str, Any]:
    if isinstance(at, LinePoint):
        where = "line" if not at.open_end else "from end open" if at.percent == 0.0 else "to end open"
        return {"where": where, "line_id": study._number("line", at.line), "percent": at.percent, "bus_id": 0}
    if isinstance(at, Equipment) and at.kind == "line":
        raise StudyError(f"Say where on {at}: use line.point(50) for the middle.")
    return {"where": "bus", "bus_id": study._number("bus", at), "line_id": 0}


class RelayBase(Equipment):
    __slots__ = ()
    _by_hand = ("branch", "end", "ct_primary_amps", "ct_secondary_amps", "vt_primary_kv_ll", "vt_secondary_v_ll")

    @property
    def branch(self) -> Line | Transformer:
        """The line or transformer it protects."""
        return self.study._item("transformer" if self._get("is_transformer") else "line", self._get("branch_id"))

    @branch.setter
    def branch(self, value: Line | Transformer | str) -> None:
        self._set_all(self._stored(self.study, "branch", value))

    @property
    def end(self) -> End:
        """The end it is at: "from" or "to" of a line, "primary" or "secondary" of a transformer. It looks into the branch."""
        names: tuple[End, End] = ("primary", "secondary") if self._get("is_transformer") else ("from", "to")
        return names[0] if self._get("at_from_terminal") else names[1]

    @end.setter
    def end(self, value: End) -> None:
        self._set_all(self._stored(self.study, "end", value))

    @property
    def bus(self) -> Bus:
        """The bus it is at."""
        return getattr(self.branch, f"bus_{self.end}")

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

    def plot_reach(self, fault: Fault | None = None) -> Any:
        """Plot its distance zones on the R-X plane in primary ohms, with what it sees of a fault. Returns the matplotlib axes."""
        from . import _plots

        return _plots.reach(self, fault)

    @classmethod
    def _stored(cls, study: Study, name: str, value: Any) -> dict[str, Any]:
        if name == "branch":
            if isinstance(value, str):
                found = [item for items in (study.lines, study.transformers) if (item := items.get(value)) is not None]
                if len(found) != 1:
                    raise StudyError(f"There is {'more than one' if found else 'no'} line or transformer called {value!r}.")
                value = found[0]
            if not isinstance(value, Equipment) or value.kind not in ("line", "transformer"):
                raise StudyError("branch should be a line or a two-winding transformer, such as study.lines[1].")
            return {"branch_id": study._number(value.kind, value), "is_transformer": value.kind == "transformer"}
        if name == "end":
            if value not in ("from", "to", "primary", "secondary"):
                raise StudyError('end should be "from" or "to" for a line, "primary" or "secondary" for a transformer.')
            return {"at_from_terminal": value in ("from", "primary")}
        return {"transformers": {name: value}} if name in cls._by_hand else {name: value}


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
        self.relay._set(self._where, [{**e, field: value} if e["id"] == self._name else e for e in self.relay._get(self._where)])

    @property
    def name(self) -> str:
        """Its name within the relay. Pilot schemes look for Z1, Z2, Z3 and 67 in the names of elements."""
        return self._name

    @name.setter
    def name(self, value: str) -> None:
        self._set("id", value)
        object.__setattr__(self, "_name", value)

    @property
    def exists(self) -> bool:
        """False once it has been deleted."""
        return self.relay.exists and any(e["id"] == self._name for e in self.relay._get(self._where))

    def remove(self) -> None:
        """Delete it from the relay."""
        self._read()
        self.relay._set(self._where, [e for e in self.relay._get(self._where) if e["id"] != self._name])

    def __str__(self) -> str:
        return f"{self.relay} {self._name}"

    def __repr__(self) -> str:
        return f"<{type(self).__name__} {self._name!r} of {self.relay}>" if self.exists else f"<{type(self).__name__} {self._name!r}, deleted>"


class OvercurrentBase(RelayElement):
    __slots__ = ()

    @property
    def pickup_amps(self) -> float:
        """Pickup in primary amps."""
        return self._get("pickup_sec_amps") * self.relay.ct_primary_amps / self.relay.ct_secondary_amps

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
    """The elements meant by overcurrent elements, relays and lists of them. A relay stands for those that are in use."""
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
        chosen += [e for e in item.overcurrent if e.enabled] if isinstance(item, RelayBase) else [item]
    return list(dict.fromkeys(chosen))


class DistanceZoneBase(RelayElement):
    __slots__ = ()

    def outline(self) -> list[complex]:
        """Corners of the zone on the R-X plane, in primary ohms."""
        return self.relay.study._core.zone_outline(self.relay.id, self._name)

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
        element = {**study._core.blank_element(self.relay.id, where), "id": name}
        for key, value in values.items():
            if value is None:
                continue
            if key in self._links:
                key, kind = self._links[key]
                value = study._number(kind, value)
            element[key] = value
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
