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
    from .equipment import Bus, Line
    from .study import Study

T = TypeVar("T", bound="Equipment")


class Equipment:
    """One item in a study. Reading or setting a property reads or changes the study itself."""

    __slots__ = ("study", "id")
    kind: str = ""
    _fields: tuple[str, ...] = ()

    study: Study
    id: int

    def __init__(self, study: Study, id: int) -> None:
        object.__setattr__(self, "study", study)
        object.__setattr__(self, "id", id)

    def __setattr__(self, name: str, value: Any) -> None:
        if name in ("study", "id"):
            raise StudyError(f"{name} cannot be changed." + (" Use renumber()." if self.kind == "bus" and name == "id" else ""))
        if name not in self._fields:
            close = difflib.get_close_matches(name, self._fields, 1, 0.5)
            raise AttributeError(f"{type(self).__name__} has no property {name!r}." + (f" Did you mean {close[0]!r}?" if close else ""))
        object.__setattr__(self, name, value)

    def _get(self, field: str) -> Any:
        return self.study._core.get(self.kind, self.id, field)

    def _link(self, field: str, kind: str) -> Any:
        number = self._get(field)
        return self.study._item(kind, number) if number else None

    def _set(self, field: str, value: Any) -> None:
        self.study._core.set(self.kind, self.id, field, value)
        self.study._changed()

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
        self.study._core.set("bus", self.id, "id", number)
        object.__setattr__(self, "id", operator.index(number))
        self.study._changed()

    def move_to(self, x: float, y: float) -> None:
        """Place the bus on the diagram. y increases downwards."""
        with self.study.edit(f"Move {self}"):
            self._set("pos_x", x)
            self._set("pos_y", y)
            self._set("has_pos", True)


@dataclass(frozen=True)
class LinePoint:
    """A place to put a fault on a line. Made by Line.point() and Line.open_end()."""

    line: Line
    percent: float
    open_end: bool = False

    def __str__(self) -> str:
        return f"{self.line}, {self.percent:g}%" + (", breaker open" if self.open_end else "")


class LineBase(Equipment):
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
            given[name] = value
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
