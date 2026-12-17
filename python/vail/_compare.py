"""What differs between two versions of a study."""

from __future__ import annotations

import os
from dataclasses import dataclass
from typing import Any, Iterable, Literal

from . import _core
from ._study import Study
from .table import Table


@dataclass(frozen=True)
class FieldChange:
    """One value that differs."""

    field: str
    """What it is, as the dialogs call it, such as "X1"."""
    before: str
    """The value in the first study with its unit. Empty if it had none."""
    after: str
    """The value in the second study."""
    about: Literal["model", "drawing", "results"]
    """"drawing" for a place on the diagram, "results" for what follows from the rest, such as accepted numbers."""
    name: str
    """The name of the value in the file, such as "x1_pu"."""

    def __str__(self) -> str:
        return f"{self.field}: {self.before or 'nothing'} → {self.after or 'nothing'}"


@dataclass(frozen=True)
class Change:
    """An item that was added, deleted, or changed."""

    what: Literal["added", "deleted", "changed"]
    kind: str
    """Such as "Line" or "Distance zone"."""
    name: str
    within: str
    """The relay group or study that it belongs to, or an empty text."""
    number: int
    """Its number in the second study, or in the first one if it was deleted. For a part of a relay group, that of the group."""
    uid: str
    """Its identity, which is the same in both studies. Empty for what belongs to the whole study."""
    about: Literal["model", "drawing", "results"]
    """"model" if any of the values is."""
    fields: tuple[FieldChange, ...]
    """The values that differ. For something new or deleted, those that differ from a blank one."""

    def __str__(self) -> str:
        title = f"{self.kind} {self.name}" + (f" in {self.within}" if self.within else "")
        return f"{title} {self.what}" if self.what != "changed" else f"{title}: " + ", ".join(map(str, self.fields))


class Comparison(tuple[Change, ...]):
    """The differences between two studies: one Change for each item. Empty if they are the same."""

    other_base: bool
    """True if the studies have different bases. Values in per unit are then on the base of the first one."""
    by_number: bool
    """True if some items were matched by their number, because a file is older than identities. If two such files were changed
    separately, the same number can be something else in each."""

    def __new__(cls, changes: Iterable[Change], other_base: bool = False, by_number: bool = False) -> Comparison:
        made = super().__new__(cls, changes)
        made.other_base = other_base
        made.by_number = by_number
        return made

    def about(self, what: Literal["model", "drawing", "results"]) -> Comparison:
        """Only the changes of this kind. "model" leaves out what only moved on the diagram, and new results."""
        return Comparison((c for c in self if c.about == what), self.other_base, self.by_number)

    def table(self) -> Table:
        """One row for each value that changed, and for each item that was added or deleted."""
        rows: list[tuple[Any, ...]] = []
        for c in self:
            if c.what == "changed":
                rows += [(c.kind, c.name, c.within, c.what, f.field, f.before, f.after) for f in c.fields]
            else:
                rows.append((c.kind, c.name, c.within, c.what, "", "", ""))
        return Table(["kind", "name", "within", "what", "field", "before", "after"], rows)

    def __str__(self) -> str:
        return "\n".join(map(str, self)) or "No differences."


def compare(before: Study | str | os.PathLike[str], after: Study | str | os.PathLike[str]) -> Comparison:
    """Find what differs between two studies, or files: vail.compare("north.vail", study)

    Items are matched by their identity, so another name or number is a change, and not a deleted and a new item.
    """
    first, second = (s._core if isinstance(s, Study) else _core.Study("file", os.fspath(s)) for s in (before, after))
    changes, other_base, by_number = first.compare(second)
    return Comparison((Change(*head, tuple(FieldChange(*f) for f in fields)) for *head, fields in changes), other_base, by_number)
