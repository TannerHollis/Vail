"""The versions that a study file keeps."""

from __future__ import annotations

from dataclasses import dataclass, field
from datetime import datetime
from typing import TYPE_CHECKING, Any

if TYPE_CHECKING:
    from ._study import Study


@dataclass(frozen=True)
class Version:
    """One saved version of a study, from study.history()."""

    id: str
    """Its identity. Copies of a file have the same one for the versions that they share."""
    by: str
    """Who saved it, as the name of the user in Windows."""
    at: datetime | None
    """When, with the time zone UTC. None for a version from before the history."""
    what: str
    """What changed since the version before, in words. Empty for the first one."""
    name: str
    """The name that someone gave it, or an empty text."""
    brought: tuple[str, ...]
    """The files whose changes came in with it."""
    cleared: int
    """If it isn't 0, then this is no version, but a note: so many versions were cleared here."""
    since: datetime | None
    """For such a note, when the first of these versions was saved."""
    _core: Any = field(repr=False, compare=False)

    def study(self) -> Study:
        """The study exactly as it was saved. Raises StudyError if the history in the file is damaged."""
        from ._study import Study

        return Study(self._core.version(self.id))

    def __str__(self) -> str:
        when = self.at.astimezone().strftime("%Y-%m-%d %H:%M") if self.at else "first version"
        what = f"history cleared, {self.cleared} versions" if self.cleared else "; ".join([f"changes from {f}" for f in self.brought] + [self.what] * bool(self.what))
        return "  ".join(part for part in (when, self.by, self.name and f'"{self.name}"', what) if part)

    @classmethod
    def _from(cls, core: Any, row: tuple[Any, ...]) -> Version:
        id, by, at, what, name, brought, cleared, since = row
        return cls(id, by, _time(at), what, name, tuple(brought), cleared, _time(since), core)


def _time(text: str) -> datetime | None:
    try:
        return datetime.fromisoformat(text.replace("Z", "+00:00"))
    except ValueError:
        return None
