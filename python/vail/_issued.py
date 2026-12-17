"""Issued studies: a version of a model to send out, together with its results."""

from __future__ import annotations

from dataclasses import dataclass
from datetime import datetime
from typing import Any, Iterable, Literal

from ._history import _time
from .table import Table


@dataclass(frozen=True)
class IssuedResult:
    """One result of an issued study, in words."""

    about: Literal["power flow", "pair", "coverage", "load"]
    """"coverage" for how far an element sees along a line, "load" for how close the maximum load comes to it."""
    state: Literal["same", "changed", "worse", "gone", "new"]
    """What became of it. "worse" was good and needs a look now, "gone" can't be solved any more, "new" wasn't in the issued study.
    Always "same" before a check."""
    subject: str
    """The study, the pair of relays, or the relay."""
    item: str
    """The contingency, the check with its type of fault, or the element with its line."""
    conditions: str
    """What is out, and where the fault is."""
    issued: str
    """The result as it was issued. Empty if it is new."""
    now: str
    """The result of the check. Empty if there is none."""
    issued_bad: bool
    """True if the issued result needs a look."""
    now_bad: bool
    notes: tuple[str, ...]
    """What changed, or why there is nothing to compare."""

    def __str__(self) -> str:
        text = f"{self.subject}: {self.item}: {self.issued or self.now}"
        if self.state in ("changed", "worse"):
            text += f" → {self.now}"
        if self.state in ("gone", "new"):
            text += f" ({self.state})"
        return " ".join([text, *self.notes])


def _table(rows: Iterable[IssuedResult], checked: bool) -> Table:
    if checked:
        return Table(["about", "subject", "item", "conditions", "state", "issued", "now", "notes"],
                     [(r.about, r.subject, r.item, r.conditions, r.state, r.issued, r.now, " ".join(r.notes)) for r in rows])
    return Table(["about", "subject", "item", "conditions", "result"], [(r.about, r.subject, r.item, r.conditions, r.issued) for r in rows])


@dataclass(frozen=True)
class Issued:
    """What an issued study holds besides the model, from study.issued."""

    by: str
    """Who issued it, as the name of the user in Windows."""
    at: datetime | None
    """When, with the time zone UTC."""
    vail: str
    """The version of Vail that solved it."""
    intact: bool
    """False if someone changed the study or the results in the file afterwards."""
    results: tuple[IssuedResult, ...]
    """The results as they were issued."""

    def table(self) -> Table:
        """One row for each result."""
        return _table(self.results, False)


class IssuedCheck(tuple[IssuedResult, ...]):
    """The results of an issued study beside those of now, from study.check_issued()."""

    searched: bool
    """True if the worst cases were searched for again."""
    search_again: bool
    """True if the model changed, so that another outage can be the worst one now. Then use search=True."""

    def __new__(cls, results: Iterable[IssuedResult], searched: bool = False, search_again: bool = False) -> IssuedCheck:
        made = super().__new__(cls, results)
        made.searched = searched
        made.search_again = search_again
        return made

    @property
    def same(self) -> bool:
        """True if every result is still the same."""
        return all(r.state == "same" for r in self)

    def changed(self) -> IssuedCheck:
        """Only the results that aren't the same."""
        return IssuedCheck((r for r in self if r.state != "same"), self.searched, self.search_again)

    def table(self) -> Table:
        """One row for each result."""
        return _table(self, True)

    def __str__(self) -> str:
        return "\n".join(str(r) for r in self if r.state != "same") or "All results are the same."


def _results(rows: list[tuple[Any, ...]]) -> tuple[IssuedResult, ...]:
    return tuple(IssuedResult(*row[:-1], tuple(row[-1])) for row in rows)


def _issued(raw: tuple[Any, ...] | None) -> Issued | None:
    if raw is None:
        return None
    by, at, program, intact, rows = raw
    return Issued(by, _time(at), program, intact, _results(rows))


def _check(raw: tuple[Any, ...]) -> IssuedCheck:
    rows, searched, search_again = raw
    return IssuedCheck(_results(rows), searched, search_again)
