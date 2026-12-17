"""Coordination pairs: two relays that have to work together, and the cases that show whether they do."""

from __future__ import annotations

from typing import TYPE_CHECKING, Any, Iterable, Iterator, Literal, NamedTuple

from ._base import RELAY_PLACES, Changes, End, Equipment, FaultType, LinePoint, RelayBase
from ._core import StudyError
from .results import Coordination, Coverage, CoverageResult, LoadResult, PairResult
from .table import Table

if TYPE_CHECKING:
    from .equipment import Bus, PairCase, Relay
    from ._study import Study

PairKind = Literal["time", "blocking"]
PairFault = Literal["3LG", "LL", "2LG", "1LG"]

ANY = "*"
"""Any element of a relay: whichever trips first."""
WHOLE_RELAY = (ANY, ANY)
"""The check of everything in one relay against everything in the other."""
BACKUP_SEES = ("", ANY)
"""The check that the backup operates at all, for every fault on the primary's line."""


_FAULTS: tuple[PairFault, ...] = ("3LG", "LL", "2LG", "1LG")


def _switches(types: Iterable[str]) -> tuple[bool, ...]:
    chosen = [types] if isinstance(types, str) else list(types)
    for name in chosen:
        if name not in _FAULTS:
            raise StudyError(f"{name!r} is not one of {', '.join(_FAULTS)}.")
    return tuple(name in chosen for name in _FAULTS)


class Check(NamedTuple):
    """One tick of a trip matrix."""

    primary: str
    """Element of the primary, or "*" for any."""
    backup: str
    """Element of the backup, or "*" for any."""
    name: str
    """Such as "Zone 1 / Zone 2, ground"."""


class RuledOut(NamedTuple):
    """An outage that does not count for a pair, or for how far a relay sees."""

    outages: tuple[Equipment, ...]
    note: str


class Pair:
    """Two relays that have to work together. Vail finds most pairs by itself; see study.pairs.

    In a "time" pair the backup has to wait until the primary has cleared the fault. In a "blocking" pair the primary looks
    in reverse, and has to see every fault behind it that the backup at the other end of the line sees past it.
    """

    __slots__ = ("study", "_key")
    study: Study

    def __init__(self, study: Study, key: tuple[int, int, str]) -> None:
        self.study = study
        self._key = key

    @property
    def primary(self) -> Relay:
        """The relay that has to operate first."""
        return self.study._item("relay", self._key[0])

    @property
    def backup(self) -> Relay:
        """The relay that has to wait."""
        return self.study._item("relay", self._key[1])

    @property
    def kind(self) -> PairKind:
        """What is checked: "time" between the two, or whether "blocking" works."""
        return self._key[2]  # type: ignore[return-value]

    @property
    def found(self) -> bool:
        """True when Vail finds this pair by itself."""
        return self._row()[1]

    @property
    def on(self) -> bool:
        """False leaves the pair out of studies."""
        return self._row()[2]

    @on.setter
    def on(self, value: bool) -> None:
        self._set(on=value)

    @property
    def min_margin_sec(self) -> float | None:
        """Smallest margin for this pair alone, seconds. None uses study.pairs.min_margin_sec."""
        return self._row()[3]

    @min_margin_sec.setter
    def min_margin_sec(self, value: float | None) -> None:
        self._set(min_margin_sec=value)

    @property
    def notes(self) -> str:
        """Notes."""
        return self._row()[4]

    @notes.setter
    def notes(self, value: str) -> None:
        self._set(notes=value)

    @property
    def searched(self) -> bool:
        """True once find_worst() has been run. Results say when it has to be run again."""
        return self._row()[5]

    @property
    def elements(self) -> tuple[list[str], list[str]]:
        """The rows and columns of the trip matrix: the elements of the primary, and those of the backup."""
        primary, backup, _ = self.study._core.matrix(self._key)
        return primary, backup

    @property
    def matrix(self) -> set[tuple[str, str]]:
        """The ticks of the trip matrix: (element of the primary, element of the backup). Each is a check of its own.

        "*" is any element of a relay, so ("*", "*") compares the first trip of each. ("", "*") checks that the backup sees
        the faults. Vail ticks these two, zones 1 and 2, 2 and 2, 2 and 3, and overcurrents, phase with phase and ground with
        ground. Others, such as ("Z2G", "67N"), are yours to tick. Set the whole matrix at once, or one tick with tick().
        """
        return {check for check, _ in self.study._core.matrix(self._key)[2]}

    @property
    def checks(self) -> list[Check]:
        """The ticks of the trip matrix in order, with names."""
        return [Check(*check, name) for check, name in self.study._core.matrix(self._key)[2]]

    def _need_check(self, check: tuple[str, str]) -> None:
        primary, backup, _ = self.study._core.matrix(self._key)
        if self.kind == "time":
            if tuple(check) == BACKUP_SEES:
                return
            primary, backup = [*primary, ANY], [*backup, ANY]
        if len(check) != 2 or check[0] not in primary or check[1] not in backup:
            raise StudyError(f"The trip matrix has no cell {', '.join(map(str, check))}.")

    @matrix.setter
    def matrix(self, value: Iterable[tuple[str, str]]) -> None:
        self._set(matrix=sorted(value))

    def tick(self, primary: str, backup: str, on: bool = True) -> None:
        """Tick one cell of the trip matrix, or clear it."""
        now = self.matrix
        (now.add if on else now.discard)((primary, backup))
        if not on:
            self._need_check((primary, backup))
        self.matrix = now

    # --- Cases ---

    @property
    def cases(self) -> list[PairCase]:
        """Its stored cases: the worst ones that were found, then your own."""
        return sorted((self.study._item("pair_case", id) for id in self._row()[7]), key=lambda c: c.custom)

    @property
    def worst(self) -> dict[tuple[str, str], dict[str, PairCase]]:
        """The worst case of each check and type of fault: pair.worst["Z1P", "Z2P"]["3LG"]."""
        found: dict[tuple[str, str], dict[str, PairCase]] = {(c.primary, c.backup): {} for c in self.checks}
        for case in self.cases:
            if not case.custom and case.check in found:
                found[case.check][case.type.split("-")[0]] = case
        return found

    def __getitem__(self, name: str) -> PairCase:
        """Your own case with this name."""
        own = [c for c in self.cases if c.custom]
        for c in own:
            if c.name == name:
                return c
        raise StudyError(f"{self} has no case {name!r}. It has: {', '.join(c.name for c in own) or 'none of your own yet'}.")

    def add_case(self, name: str, at: Bus | LinePoint | int | str, type: FaultType = "3LG", *, check: tuple[str, str] = WHOLE_RELAY, r_ohm: float = 0.0, x_ohm: float = 0.0,
                 outages: Iterable[Equipment] = (), restored: Iterable[Equipment] = (), changes: Changes | None = None, load_scale: float = 1.0,
                 generation_scale: float = 1.0, from_power_flow: bool = False, inverters: bool = True, notes: str = "") -> PairCase:
        """Add a case of your own: any conditions and any fault, for one check. The other arguments are as in study.fault()."""
        self._need_check(check)
        with self.study.edit(f"Add {name} to {self}"):
            case = self.study.pair_cases.add(self, name, at, type=type, r_ohm=r_ohm, x_ohm=x_ohm, outages=outages, restored=restored,
                                             changes=changes or {}, load_scale=load_scale, generation_scale=generation_scale,
                                             from_power_flow=from_power_flow, inverters=inverters, notes=notes)
            if tuple(check) != WHOLE_RELAY:
                case.check = check
            return case

    def choose_worst(self, check: tuple[str, str], at: Bus | LinePoint | int | str, type: FaultType = "3LG", *, name: str = "Chosen", **conditions: Any) -> PairCase:
        """Say yourself what the worst case of a check is for a type of fault, in place of the one that is found.

        The other arguments are as in add_case(). Searches leave it alone. Delete it with remove() to go back.
        """
        with self.study.edit(f"Choose the worst case of {self}"):
            free, number = name, 1
            while any(c.custom and c.name == free for c in self.cases):
                number += 1
                free = f"{name} {number}"
            case = self.add_case(free, at, type, check=check, **conditions)
            made = self.study._core.choose_worst(case.id)
            self.study._changed()
        return self.study._item("pair_case", made)

    def results(self) -> Coordination:
        """Work out how the two do now, in the worst cases and in your own. Run find_worst() first."""
        return self.study.pairs.results([self])

    def accept(self) -> None:
        """Keep the results of its cases as the ones that later changes are compared with."""
        self.study.pairs.accept([self])

    # --- Worst cases ---

    def find_worst(self, *, buses_out: int | None = None, two_out: bool | None = None, far_end_open: bool | None = None,
                   ground_r_ohm: float | None = None, fault_types: Iterable[PairFault] | None = None, from_power_flow: bool | None = None) -> Coordination:
        """Try nearby outages for this pair and keep the worst for each check and type of fault. See study.pairs.find_worst()."""
        return self.study.pairs.find_worst([self], buses_out=buses_out, two_out=two_out, far_end_open=far_end_open, ground_r_ohm=ground_r_ohm,
                                           fault_types=fault_types, from_power_flow=from_power_flow)

    @property
    def unsolved(self) -> int:
        """How many outages the last find_worst() passed over, because their power flow has no solution. Those ruled out do not count."""
        return self._row()[8]

    @property
    def ruled_out(self) -> list[RuledOut]:
        """Outages that do not count for this pair."""
        return [RuledOut(tuple(self.study._item(kind, id) for kind, id in refs), note) for refs, note in self._row()[6]]

    def rule_out(self, outages: Equipment | Iterable[Equipment], note: str = "") -> None:
        """Say that an outage cannot happen, or does not count for this pair. The next worst one takes its place.

        Equipment given together is one outage of all of it. If anything has changed since the last find_worst(), run it again.
        """
        self.study._core.rule_out(self._key, self.study._refs(outages), note)
        self.study._changed()

    def bring_back(self, outages: Equipment | Iterable[Equipment]) -> None:
        """Let an outage count again that was ruled out."""
        self.study._core.rule_out(self._key, self.study._refs(outages), None)
        self.study._changed()

    def remove(self) -> None:
        """Delete everything stored about the pair, with its cases. One that Vail finds stays, as it was found."""
        self.study._core.remove_pair(self._key)
        self.study._changed()

    @property
    def exists(self) -> bool:
        """False once it is no longer a pair."""
        return self._key in self.study.pairs._rows()

    def _row(self) -> tuple[Any, ...]:
        row = self.study.pairs._rows().get(self._key)
        if row is None:
            raise StudyError("These two relays are not a coordination pair any more.")
        return row

    def _set(self, **values: Any) -> int:
        number = self.study._core.set_pair(self._key, values)
        self.study._changed()
        return number

    def __eq__(self, other: object) -> bool:
        return isinstance(other, Pair) and self._key == other._key and self.study is other.study

    def __hash__(self) -> int:
        return hash(self._key)

    def __str__(self) -> str:
        return f"{self.primary}, then {self.backup}" if self.kind == "time" else f"{self.primary} blocks {self.backup}"

    def __repr__(self) -> str:
        return f"<Pair {self}{'' if self.exists else ', deleted'}>"


class Pairs:
    """The coordination pairs of a study. Vail finds them from the network and the relays in service:

        for pair in study.pairs.of(study.relays["SUBA 21"]):
            print(pair, pair.results().problems)
    """

    __slots__ = ("study",)

    def __init__(self, study: Study) -> None:
        self.study = study

    def _rows(self) -> dict[tuple[int, int, str], tuple[Any, ...]]:
        if "pairs" not in self.study._cache:
            self.study._cache["pairs"] = {row[0]: row for row in self.study._core.pairs()}
        return self.study._cache["pairs"]

    def _key(self, primary: Any, backup: Any, kind: str) -> tuple[int, int, str]:
        return self.study._number("relay", primary), self.study._number("relay", backup), kind

    def __len__(self) -> int:
        return len(self._rows())

    def __iter__(self) -> Iterator[Pair]:
        return iter([Pair(self.study, key) for key in self._rows()])

    def get(self, primary: Relay | int | str, backup: Relay | int | str, kind: PairKind = "time") -> Pair | None:
        """The pair of these two relays, or None."""
        key = self._key(primary, backup, kind)
        return Pair(self.study, key) if key in self._rows() else None

    def __getitem__(self, relays: tuple[Any, ...]) -> Pair:
        """The pair of two relays, the one that operates first coming first: study.pairs["SUBA 21", "NORTH 21"]."""
        if not isinstance(relays, tuple) or len(relays) not in (2, 3):
            raise StudyError("Name two relays, the one that operates first coming first: study.pairs[primary, backup].")
        pair = self.get(*relays)
        if pair is None:
            raise StudyError(f"{relays[0]} and {relays[1]} are not a {relays[2] if len(relays) == 3 else 'time'} pair. Add one with study.pairs.add().")
        return pair

    def of(self, relay: Relay | int | str) -> list[Pair]:
        """The pairs of one relay, whichever of the two it is."""
        number = self.study._number("relay", relay)
        return [p for p in self if number in p._key[:2]]

    def add(self, primary: Relay | int | str, backup: Relay | int | str, kind: PairKind = "time", *,
            matrix: Iterable[tuple[str, str]] | None = None, min_margin_sec: float | None = None, notes: str = "") -> Pair:
        """Add a pair that Vail does not find. matrix lists the elements that have to coordinate; see Pair.matrix."""
        pair = Pair(self.study, self._key(primary, backup, kind))
        values: dict[str, Any] = {"added": True, "min_margin_sec": min_margin_sec, "notes": notes}
        if matrix is not None:
            values["matrix"] = sorted(matrix)
        pair._set(**values)
        return pair

    @property
    def min_margin_sec(self) -> float:
        """Smallest margin for every pair without one of its own, seconds."""
        return self.study._core.coordination()["min_margin_sec"]

    @min_margin_sec.setter
    def min_margin_sec(self, value: float) -> None:
        self._setup(min_margin_sec=value)

    @property
    def buses_out(self) -> int:
        """How far from a pair find_worst() takes equipment out, in buses."""
        return self.study._core.coordination()["buses_out"]

    @buses_out.setter
    def buses_out(self, value: int) -> None:
        self._setup(buses_out=value)

    @property
    def two_out(self) -> bool:
        """True when find_worst() also takes out two at a time."""
        return self.study._core.coordination()["two_out"]

    @two_out.setter
    def two_out(self, value: bool) -> None:
        self._setup(two_out=value)

    @property
    def far_end_open(self) -> bool:
        """True when find_worst() also tries a fault at the far end of the line with that breaker already open."""
        return self.study._core.coordination()["far_end_open"]

    @far_end_open.setter
    def far_end_open(self, value: bool) -> None:
        self._setup(far_end_open=value)

    @property
    def ground_r_ohm(self) -> float:
        """Fault resistance that find_worst() also tries in faults to ground, ohms. 0 tries none."""
        return self.study._core.coordination()["ground_r_ohm"]

    @ground_r_ohm.setter
    def ground_r_ohm(self, value: float) -> None:
        self._setup(ground_r_ohm=value)

    @property
    def fault_types(self) -> tuple[PairFault, ...]:
        """The types of fault that pairs are searched with and report. Cases of your own can have any type.

            study.pairs.fault_types = ["3LG", "1LG"]
        """
        return tuple(name for name, on in zip(_FAULTS, self.study._core.coordination()["fault_types"]) if on)

    @fault_types.setter
    def fault_types(self, value: Iterable[PairFault]) -> None:
        self._setup(fault_types=_switches(value))

    @property
    def from_power_flow(self) -> bool:
        """True when find_worst() starts its faults from a power flow solved with each outage, not from 1.0 per unit everywhere."""
        return self.study._core.coordination()["from_power_flow"]

    @from_power_flow.setter
    def from_power_flow(self, value: bool) -> None:
        self._setup(from_power_flow=value)

    @property
    def check_load(self) -> bool:
        """True when relay.coverage() also looks at the maximum load of lines that have one: line.max_load_mva."""
        return self.study._core.coordination()["check_load"]

    @check_load.setter
    def check_load(self, value: bool) -> None:
        self._setup(check_load=value)

    def _setup(self, **values: Any) -> None:
        self.study._core.coordination(values)
        self.study._changed()

    def _keys(self, pairs: Iterable[Pair] | None) -> list[tuple[int, int, str]]:
        chosen = [p for p in self if p.on] if pairs is None else [pairs] if isinstance(pairs, Pair) else list(pairs)
        for p in chosen:
            if not isinstance(p, Pair) or p.study is not self.study:
                raise StudyError(f"{p!r} is not a pair of this study.")
        return [p._key for p in chosen]

    def results(self, pairs: Iterable[Pair] | None = None) -> Coordination:
        """Work out how pairs do now, or every pair that is on, in their worst cases and in your own.

        Run find_worst() first: search_again lists the pairs whose worst cases are not known.
        """
        return self._evaluate(self._keys(pairs), False)

    def accept(self, pairs: Iterable[Pair] | None = None) -> None:
        """Keep the results of the cases as the ones that later changes are compared with."""
        self._evaluate(self._keys(pairs), True)
        self.study._changed()

    def _evaluate(self, keys: list[tuple[int, int, str]], keep: bool) -> Coordination:
        rows: list[PairResult] = []
        again: list[Pair] = []
        unchecked: dict[Pair, str] = {}
        for key, problem, to_search, results in self.study._core.evaluate_pairs(keys, keep):
            pair = Pair(self.study, key)
            if problem:
                unchecked[pair] = problem
            if to_search:
                again.append(pair)
            rows += [self._result(pair, row) for row in results]
        return Coordination(rows, again, unchecked)

    def find_worst(self, pairs: Iterable[Pair] | None = None, *, buses_out: int | None = None, two_out: bool | None = None,
                   far_end_open: bool | None = None, ground_r_ohm: float | None = None,
                   fault_types: Iterable[PairFault] | None = None, from_power_flow: bool | None = None) -> Coordination:
        """Try the outages near pairs, or near every pair that is on, using all processor cores.

        The worst outage for each check and type of fault is kept with the pair, unless it is ruled out or you chose another
        worst case. Returns every outage that was tried, the worst first. What to try is kept for the next search too.
        from_power_flow solves the power flow with each outage and starts the faults from its voltages. Outages whose power flow
        has no solution are passed over, and listed in .unsolved of the result.
        """
        wanted = {"buses_out": buses_out, "two_out": two_out, "far_end_open": far_end_open, "ground_r_ohm": ground_r_ohm,
                  "fault_types": None if fault_types is None else _switches(fault_types), "from_power_flow": from_power_flow}
        setup = {name: value for name, value in wanted.items() if value is not None}
        if setup:
            self._setup(**setup)
        rows: list[PairResult] = []
        unchecked: dict[Pair, str] = {}
        unsolved: dict[Pair, list[tuple[Equipment, ...]]] = {}
        for key, problem, tried, passed_over in self.study._core.find_worst(self._keys(pairs)):
            pair = Pair(self.study, key)
            if passed_over:
                unsolved[pair] = _outages(self.study, passed_over)
            if problem:
                unchecked[pair] = problem
            rows += [self._result(pair, row) for row in tried]
        self.study._changed()
        return Coordination(rows, [], unchecked, unsolved)

    def _result(self, pair: Pair, row: tuple[Any, ...]) -> PairResult:
        (case, problem, check, refs, where, number, percent, r_ohm, type, result, primary, primary_sec, backup, backup_sec, margin,
         primary_reach, backup_reach, share, changes, from_power_flow) = row
        item = self.study._item
        at = item("bus", number) if where == "bus" else LinePoint(item("line", number), percent) if where == "line" else item("line", number).open_end(
            "from" if where == "from end open" else "to")
        return PairResult(pair, check, item("pair_case", case) if case else None, at, type, tuple(item(kind, id) for kind, id in refs), result or "no solution", problem,
                          primary, primary_sec, backup, backup_sec, margin, primary_reach, backup_reach, share, r_ohm, tuple(changes), from_power_flow)

    def table(self) -> Table:
        """A row for each pair."""
        return Table(("primary", "backup", "kind", "on", "found", "min_margin_sec", "searched", "notes"),
                     [(str(p.primary), str(p.backup), p.kind, p.on, p.found, p.min_margin_sec, p.searched, p.notes) for p in self])

    def __repr__(self) -> str:
        return f"<Pairs: {len(self)}>"


def relay_numbers(study: Study, relays: Relay | Iterable[Relay] | None) -> list[int]:
    if relays is None:
        return [relay.id for relay in study.relays]
    return [study._number("relay", relay) for relay in ([relays] if isinstance(relays, (Equipment, int, str)) else relays)]


def coverage(study: Study, relays: list[int]) -> Coverage:
    results: list[CoverageResult] = []
    load: list[LoadResult] = []
    again: list[Relay] = []
    unchecked: dict[Relay, str] = {}
    for number, problem, to_search, rows, loads in study._core.evaluate_coverage(relays):
        relay: Relay = study._item("relay", number)
        if problem:
            unchecked[relay] = problem
        if to_search:
            again.append(relay)
        results += [_reach(relay, row) for row in rows]
        load += [LoadResult(relay, *row) for row in loads]
    return Coverage(results, load, again, unchecked)


def find_coverage(study: Study, relays: list[int]) -> Coverage:
    results: list[CoverageResult] = []
    unchecked: dict[Relay, str] = {}
    unsolved: dict[Relay, list[tuple[Equipment, ...]]] = {}
    for number, problem, rows, passed_over in study._core.find_coverage(relays):
        relay: Relay = study._item("relay", number)
        if passed_over:
            unsolved[relay] = _outages(study, passed_over)
        if problem:
            unchecked[relay] = problem
        results += [_reach(relay, row) for row in rows]
    study._changed()
    return Coverage(results, [], [], unchecked, unsolved)


def _reach(relay: Relay, row: tuple[Any, ...]) -> CoverageResult:
    element, instantaneous, line, own, percent, result, good, type, point, refs, from_power_flow = row
    item = relay.study._item
    return CoverageResult(relay, element, instantaneous, item("line", line), own, percent, result, good, type, LinePoint(item("line", line), point),
                          tuple(item(kind, id) for kind, id in refs), from_power_flow)


def _outages(study: Study, rows: list[Any]) -> list[tuple[Equipment, ...]]:
    return [tuple(study._item(kind, id) for kind, id in refs) for refs in rows]


class Terminal(NamedTuple):
    """One end of a line or transformer, or a neutral, with every relay at it."""

    branch: Equipment
    end: End

    @property
    def bus(self) -> Bus:
        """The bus it is at. For a neutral, the bus of its winding."""
        study = self.branch.study
        return next(study._item("bus", bus) for _, name, bus in study._core.ends(self.branch._key) if name == self.end)

    def __str__(self) -> str:
        if self.end.endswith("neutral"):
            return f"{self.branch}, {self.end}"
        return f"{self.branch} at {self.bus}"


def stored_terminals(study: Study, items: Any) -> list[dict[str, Any]]:
    """Terminals as they are stored. A line or transformer stands for all of its ends, a relay for the one it is at."""
    out: list[dict[str, Any]] = []
    single = isinstance(items, (Equipment, Terminal)) or isinstance(items, tuple) and len(items) == 2 and isinstance(items[1], str)
    for item in (items,) if single else items:
        if isinstance(item, RelayBase):
            branch, ends = item.branch, (item.end,)
        elif isinstance(item, tuple) and len(item) == 2:
            branch, ends = item[0], (item[1],)
        else:
            branch, ends = item, ()
        kind = getattr(branch, "kind", "")
        if kind not in RELAY_PLACES or branch.study is not study:
            raise StudyError(f"{item!r} is not a line, transformer, relay or (line, end) of this study.")
        stored = {name: end for end, name, _ in study._core.ends(branch._key)}
        if not ends:  # a neutral only where there is something to see
            used = {relay.end for relay in study.relays if relay.branch == branch}
            ends = tuple(name for name in stored if not name.endswith("neutral") or name in used)
        for end in ends:
            if end not in stored:
                raise StudyError(f"{branch} has no end {end!r}. It has {', '.join(map(repr, stored))}.")
            at = {"branch": branch._key, "end": stored[end]}
            if at not in out:
                out.append(at)
    return out
