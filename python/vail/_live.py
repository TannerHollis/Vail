"""The study and the diagram in the Vail window, for scripts that run from there."""

from __future__ import annotations

import math
import os
from contextlib import contextmanager
from typing import Any, Callable, Iterator, Literal

from . import _core
from ._base import BranchBase, CaseBase, DeviceBase, Equipment, LinePoint, OvercurrentBase, RelayBase, RelayElement, RelayPart, overcurrent_elements
from ._core import StudyError
from ._study import Study
from .results import FaultPoint, PowerFlow
from .table import Table

_KINDS = ("bus", "line", "transformer", "transformer3", "generator", "inverter", "load", "shunt", "grounding_bank")  # numbered as in C++

Ask = Callable[..., "dict[str, Any]"]
"""Ask the window to do something and wait for its answer."""


_MOST_ROWS = 100_000  # in the window


def _plain(value: Any) -> Any:
    """A table cell as the window can take it."""
    if hasattr(value, "item"):  # a numpy number
        value = value.item()
    if value is None or isinstance(value, (bool, str)):
        return value
    if isinstance(value, float) and math.isfinite(value) or isinstance(value, int) and abs(value) < 2**53:
        return value
    return str(value)


class _Refused(StudyError):
    """The window's study is not the one the script started from."""

    def __init__(self, reply: dict[str, Any]) -> None:
        super().__init__("The study was changed in the window while the script was changing it, so the script's change was not made. "
                         "vail.study now matches the window. Run the script again.")
        self.reply = reply


class LiveStudy(Study):
    """The study open in the window. An edit block becomes one undo step there; changes outside a block are sent together."""

    def __init__(self, ask: Ask, text: str, path: str | None, revision: int) -> None:
        super().__init__(_core.Study("text", text), path)
        self._ask = ask
        self._revision = revision
        self._editing = False
        self._unsent = False
        self._step = "Script"
        """Name of the undo step for changes made outside an edit block."""

    def _changed(self) -> None:
        super()._changed()
        self._unsent = True

    def _take(self, text: str, revision: int) -> None:
        """Replace everything with the window's version."""
        self._core.restore(_core.Study("text", text))
        self._changed()
        self._unsent = False
        self._revision = revision

    def _send(self, name: str | None = None) -> None:
        """Pass changes to the window."""
        if not self._unsent:
            return
        self._core.place_missing()
        reply = self._ask("commit", name=name or self._step, study=self._core.to_text(), base=self._revision)
        if reply.get("refused"):
            raise _Refused(reply)
        self._revision = reply["revision"]
        self._unsent = False

    def _send_loose(self) -> None:
        """Pass on changes made outside an edit block. If they are refused, they are dropped."""
        if self._editing:
            return
        try:
            self._send()
        except _Refused as e:
            self._take(e.reply["study"], e.reply["revision"])
            raise

    @contextmanager
    def edit(self, name: str = "Edit") -> Iterator[Study]:
        if self._editing:  # part of the block around it
            with super().edit(name):
                yield self
            return
        self._send_loose()
        self._editing = True
        try:
            with super().edit(name):
                yield self
                self._send(name)
        except _Refused as e:
            self._take(e.reply["study"], e.reply["revision"])
            raise
        except BaseException:
            self._unsent = False  # the block was undone, so there is nothing to pass on
            raise
        finally:
            self._editing = False

    def save(self, path: str | os.PathLike[str] | None = None) -> None:
        if self._editing:
            raise StudyError("Save after the edit block, not inside it.")
        self._send_loose()
        # With no path, the window decides: it may have saved the study under another name since.
        target = os.path.abspath(os.fspath(path)) if path is not None else None
        self.path = self._ask("save", path=target, base=self._revision)["path"]


class View:
    """The diagram in the Vail window."""

    def __init__(self) -> None:
        self._ask: Ask | None = None
        self._study: LiveStudy | None = None

    def _connect(self, ask: Ask, study: LiveStudy) -> None:
        self._ask = ask
        self._study = study

    def _request(self, do: str, *, same_study: bool = False, **values: Any) -> dict[str, Any]:
        """With `same_study`, the window refuses if its study is no longer the one the script has."""
        if self._ask is None or self._study is None:
            raise StudyError("There is no diagram here. vail.view works in scripts run from the Vail window.")
        if self._study._editing:
            raise StudyError("Use vail.view after the edit block. The window does not have the changes until it ends.")
        self._study._send_loose()
        if same_study:
            values["base"] = self._study._revision  # only now, because sending changes raises it
        return self._ask(do, **values)

    def _ask_window(self, do: str, **values: Any) -> dict[str, Any]:
        """A request that has nothing to do with the study."""
        if self._ask is None:
            raise StudyError("There is no window here. vail.view works in scripts run from the Vail window.")
        return self._ask(do, **values)

    def _refs(self, items: tuple[Any, ...]) -> list[list[int]]:
        refs = []
        for item in items:
            for one in item if isinstance(item, (list, tuple, set)) else (item,):
                one = one.line if isinstance(one, LinePoint) else one.relay if isinstance(one, RelayPart) else one
                if not isinstance(one, Equipment) or one.study is not self._study:
                    raise StudyError(f"{one!r} is not equipment in vail.study.")
                if not one.exists:
                    raise StudyError(f"{one!r} is not in the study any more.")
                if isinstance(one, RelayBase):
                    one = one.branch
                if one.kind not in _KINDS:
                    raise StudyError(f"{one} is not drawn on the diagram.")
                refs.append([_KINDS.index(one.kind), one.id])
        return refs

    def select(self, *items: Equipment | LinePoint | list[Any]) -> None:
        """Select equipment on the diagram. With nothing given, select nothing. A relay selects its line or transformer."""
        self._request("select", refs=self._refs(items))

    @property
    def selected(self) -> list[Equipment]:
        """What is selected on the diagram."""
        refs = self._request("selected")["refs"]
        study = self._study
        assert study is not None
        return [study._item(_KINDS[k], id) for k, id in refs if study._core.has(_KINDS[k], id)]

    def zoom_to(self, *items: Equipment | LinePoint | list[Any]) -> None:
        """Zoom so that this equipment fills the view. With nothing given, show the whole diagram."""
        self._request("zoom", refs=self._refs(items))

    def split(self, how: Literal["beside", "below"] | None = "beside") -> None:
        """Open a second view beside or below the first. None goes back to one view."""
        if how not in ("beside", "below", None):
            raise StudyError('how should be "beside", "below" or None.')
        self._request("split", how=how or "")

    def show(self, result: PowerFlow | FaultPoint | CaseBase | RelayBase | RelayElement | Table | Any, name: str | None = None) -> None:
        """Show a result in the window.

        A power flow, a fault, one fault of a sweep or a saved case goes on the diagram.
        A contingency or a case of a coordination pair opens there too, and a study opens its results.
        A relay or one of its elements opens in the coordination window.
        A table or a matplotlib figure goes in the Results panel, in a tab with this name.
        """
        if isinstance(result, Table):
            if len(result) > _MOST_ROWS:
                raise StudyError(f"This table has {len(result)} rows, and the window shows up to {_MOST_ROWS}. Save it with to_csv().")
            self._ask_window("table", name=name or "Table", columns=[str(c) for c in result.columns],
                             rows=[[_plain(v) for v in row] for row in result.rows])
            return
        figure = result if hasattr(result, "savefig") else getattr(result, "figure", None)
        if hasattr(figure, "savefig"):
            from . import _window_backend

            _window_backend.send(figure, name)
            return
        if name is not None:
            raise StudyError("Only tables and figures take a name.")
        if isinstance(result, CaseBase):
            if self._study is None or result.study is not self._study:
                raise StudyError("This case belongs to another study. The diagram shows vail.study.")
            self._request("show case", same_study=True, kind=result.kind, case=result.id)
            return
        if isinstance(result, (RelayBase, RelayPart)):
            relay = result.relay if isinstance(result, RelayPart) else result
            if self._study is None or relay.study is not self._study:
                raise StudyError("This relay belongs to another study. The window shows vail.study.")
            element = result if isinstance(result, RelayElement) and not isinstance(result, DeviceBase) else None
            if not relay.exists or element is not None and not element.exists:
                raise StudyError(f"{result!r} is not in the study any more.")
            self._request("show relay", same_study=True, relay=relay.id, part=element._where if element is not None else "",
                          element=element.name if element is not None else "")
            return
        if not isinstance(result, (PowerFlow, FaultPoint)):
            raise StudyError("show() takes a power flow, a fault, a saved case, a study, a relay, a table or a figure.")
        if isinstance(result, PowerFlow) and not result.converged:
            raise StudyError("This power flow has no solution to show.")
        asked = result._asked
        # The window solves it again, which gives the same answer only while the study is the same.
        if asked is None or self._study is None or asked.study is not self._study:
            raise StudyError("This result belongs to another study. The diagram shows vail.study.")
        if asked.edits != self._study._edits:
            raise StudyError("The study has changed since this was solved. Solve it again, then show it.")
        self._request("show", same_study=True, case=asked.as_case())


    def show_curves(self, *elements: RelayBase | OvercurrentBase | BranchBase | list[Any]) -> None:
        """Draw these time-current curves in the coordination window, and no others.

        A relay stands for all of its curves, a line or transformer for its damage curve.
        """
        branches = [b for b in elements if isinstance(b, BranchBase)]
        refs = self._refs(tuple(branches))
        for b in branches:
            b._damage()  # for its message if the data is missing
        chosen = overcurrent_elements(self._study, [e for e in elements if not isinstance(e, BranchBase)])
        for e in chosen:
            if not e.exists:
                raise StudyError(f"{e!r} is not in the study any more.")
        self._request("show curves", same_study=True, curves=[[e.relay.id, e.name] for e in chosen], refs=refs)


view = View()
