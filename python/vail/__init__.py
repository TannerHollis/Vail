"""Power flow and fault studies from Python.

    import vail

    study = vail.open("north.vail")
    line = study.lines["NORTH TIE"]
    fault = study.fault(line.point(50), "1LG", r_ohm=5)
    print(fault.amps, fault.branches[line].start.zero)

Names carry their units, and phasors are ordinary complex numbers.
"""

from __future__ import annotations

import os
from typing import TYPE_CHECKING, Any, Literal, Mapping

from . import _core
from ._base import Collection, Equipment, LinePoint
from ._core import StudyError
from .equipment import (Bus, CaseStudy, Contingency, DifferentialElement, DistanceZone, FaultCase, Generator, GroundingBank, Inverter, Line,
                        Load, MutualCoupling, OvercurrentElement, PairCase, PilotScheme, PowerFlowCase, Relay, RelayDevice, Shunt, Substation, Transformer, Transformer3)
from ._pairs import Pair, Pairs, Terminal
from .results import Coordination, Fault, FaultPoint, PairResult, Phasors, PowerFlow, StudyFlowResult, StudyResults, Sweep, angle, polar
from ._compare import Change, Comparison, FieldChange, compare
from ._history import Version
from ._issued import Issued, IssuedCheck, IssuedResult
from ._merge import Merged, MergedChange, MergedValue, bring_in, merge
from ._live import View, view
from ._study import Problem, Study
from .table import Table

__all__ = ["open", "new", "sample", "from_text", "to_excel", "compare", "Comparison", "Change", "FieldChange", "merge", "bring_in", "Version", "Issued", "IssuedCheck", "IssuedResult", "Merged", "MergedChange", "MergedValue", "Study", "StudyError", "Problem", "Table", "PowerFlow", "Fault", "FaultPoint", "Sweep",
           "Phasors", "angle", "polar", "LinePoint", "Equipment", "Collection", "Bus", "Line", "Transformer", "Transformer3",
           "Generator", "Inverter", "Load", "Shunt", "GroundingBank", "MutualCoupling", "Substation",
           "Relay", "RelayDevice", "OvercurrentElement", "DistanceZone", "DifferentialElement", "PilotScheme", "Coordination",
           "PowerFlowCase", "FaultCase", "CaseStudy", "Contingency", "StudyResults", "StudyFlowResult", "Pair", "Pairs", "PairCase", "PairResult", "Terminal",
           "View", "view"]

if TYPE_CHECKING:
    study: Study
    """The study open in the Vail window. Only there in scripts run from the window."""


def __getattr__(name: str) -> Any:
    if name == "study":
        raise AttributeError("vail.study is the study open in the Vail window, so it only works in scripts run from there. "
                             "Elsewhere, use vail.open().")
    raise AttributeError(f"module 'vail' has no attribute {name!r}")


def open(path: str | os.PathLike[str]) -> Study:
    """Open a study file."""
    return Study(_core.Study("file", os.fspath(path)), os.fspath(path))


def new(base_mva: float = 100.0, frequency_hz: float = 60.0) -> Study:
    """An empty study."""
    study = Study(_core.Study("new"))
    study._core.set_system(base_mva, frequency_hz)
    return study


def sample(name: Literal["6-bus", "14-bus"] = "6-bus") -> Study:
    """One of the sample studies."""
    return Study(_core.Study(name))


def to_excel(path: str | os.PathLike[str], sheets: Mapping[str, Table]) -> None:
    """Save tables as one Excel workbook, a sheet each: vail.to_excel("north.xlsx", {"Buses": flow.bus_table()})"""
    from . import _xlsx

    _xlsx.save(path, sheets)


def from_text(text: str) -> Study:
    """A study from the contents of a study file."""
    return Study(_core.Study("text", text))
