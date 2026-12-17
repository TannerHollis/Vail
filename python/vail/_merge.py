"""The changes of two people who started from the same study, in one study."""

from __future__ import annotations

import os
from dataclasses import dataclass
from typing import Any, Callable, Iterable, Literal

from . import _core
from ._core import StudyError
from ._study import Study


@dataclass(frozen=True)
class MergedValue:
    """One value that at least one of them changed."""

    field: str
    """What it is, as the dialogs call it, such as "X1"."""
    base: str
    """The value that both started from, with its unit."""
    mine: str
    theirs: str

    def __str__(self) -> str:
        return f"{self.field}: {self.base or 'nothing'} → mine {self.mine or 'nothing'}, theirs {self.theirs or 'nothing'}"


@dataclass(frozen=True)
class MergedChange:
    """An item that was added or deleted, or values of an item that belong together, such as the impedances of a line."""

    kind: str
    """Such as "Line" or "Distance zone"."""
    name: str
    within: str
    """The relay group or study that it belongs to, or an empty text."""
    label: str
    """What the values are, such as "Impedances". Empty if it is about the whole item."""
    about: Literal["model", "drawing", "results"]
    mine: Literal["added", "deleted", "changed", ""]
    """What your study did with it. Empty for nothing."""
    theirs: Literal["added", "deleted", "changed", ""]
    """What the other study did with it."""
    taken: Literal["mine", "theirs", "both", ""]
    """Whose version is in the result. "both" if they made the same change, and empty while that has to be chosen."""
    because: str
    """The item that it goes with, or that needs it, if that decided. Otherwise empty."""
    values: tuple[MergedValue, ...]

    def __str__(self) -> str:
        title = f"{self.kind} {self.name}" + (f" in {self.within}" if self.within else "") + (f", {self.label}" if self.label else "")
        if self.label:
            return f"{title}: " + "; ".join(map(str, self.values))
        return f"{title}: mine {self.mine or 'not changed'}, theirs {self.theirs or 'not changed'}"


class Merged(tuple[MergedChange, ...]):
    """What became of the changes of both: one MergedChange for each."""

    study: Study | None
    """The study with the changes of both. None while there are conflicts."""
    notes: tuple[str, ...]
    """What had to change so that both fit, such as the number of a bus, and what looks like the same thing twice."""
    by_number: bool
    """True if something that both added was matched by its number, because a file is older than identities."""

    def __new__(cls, changes: Iterable[MergedChange], study: Study | None, notes: Iterable[str] = (), by_number: bool = False) -> Merged:
        made = super().__new__(cls, changes)
        made.study = study
        made.notes = tuple(notes)
        made.by_number = by_number
        return made

    @property
    def conflicts(self) -> tuple[MergedChange, ...]:
        """What both changed in different ways, and nobody has chosen between."""
        return tuple(c for c in self if not c.taken)

    def __str__(self) -> str:
        if self.conflicts:
            return "To choose:\n" + "\n".join(f"  {c}" for c in self.conflicts)
        return "\n".join((f"{len(self)} change{'' if len(self) == 1 else 's'} fit together.", *self.notes))


def merge(base: Study | str | os.PathLike[str], mine: Study | str | os.PathLike[str], theirs: Study | str | os.PathLike[str],
          choose: Literal["mine", "theirs"] | Callable[[MergedChange], Literal["mine", "theirs"] | None] | None = None) -> Merged:
    """Bring the changes of two studies together that both started from base: vail.merge("monday.vail", study, "north.vail").study

    What only one of them changed is taken. If both changed the same values in different ways, choose decides: "mine", "theirs", or a
    function that gets the MergedChange and returns one of these, or None to leave it open. None of the three studies changes.
    """
    first, second, third = (_core_of(s) for s in (base, mine, theirs))
    return _choose(lambda choices: first.merge(second, third, choices), choose)


def bring_in(study: Study | str | os.PathLike[str], copy: Study | str | os.PathLike[str],
             choose: Literal["mine", "theirs"] | Callable[[MergedChange], Literal["mine", "theirs"] | None] | None = None) -> Merged:
    """Bring the changes of a copy into a study: vail.bring_in("north.vail", "north - line 5.vail").study

    The copy was made from the study with Save As, or the other way round. Their histories show the last version that both have in
    common. Raises StudyError if there is none. In the result, "mine" is the study and "theirs" the copy.
    """
    first, second = _core_of(study), _core_of(copy)

    def bring(choices: dict[str, str]) -> Any:
        found = first.bring_in(second, choices)
        if found is None:
            raise StudyError("These two have no version in common, so it isn't known who changed what. vail.compare() lists what differs.")
        return found

    result = _choose(bring, choose)
    if result.study is not None:  # save() without a path goes on with the file of the study
        result.study.path = study.path if isinstance(study, Study) else os.fspath(study)
    return result


def _core_of(study: Study | str | os.PathLike[str]) -> Any:
    return study._core if isinstance(study, Study) else _core.Study("file", os.fspath(study))


def _choose(ask: Callable[[dict[str, str]], Any], choose: Any) -> Merged:
    if choose is not None and not callable(choose) and choose not in ("mine", "theirs"):
        raise StudyError(f'choose can be "mine", "theirs", or a function, not {choose!r}.')
    choices: dict[str, str] = {}
    while True:
        rows, notes, by_number, study = ask(choices)
        changes = [(id, MergedChange(*head, "" if is_open else side, because, tuple(MergedValue(*v) for v in values)))
                   for id, *head, side, is_open, because, values in rows]
        before = len(choices)
        for id, change in changes:  # an answer can open another question, such as about a line that a chosen relay needs
            if change.taken or id in choices or choose is None:
                continue
            answer = choose(change) if callable(choose) else choose
            if answer not in ("mine", "theirs", None):
                raise StudyError(f'choose returned {answer!r} for {change.kind} {change.name}. It can return "mine", "theirs", or None.')
            if answer:
                choices[id] = answer
        if len(choices) == before:
            return Merged((c for _, c in changes), Study(study) if study is not None else None, notes, by_number)
