"""Power flow and fault studies from Python.

    import vale

    study = vale.open("north.json")
    line = study.lines["NORTH TIE"]
    fault = study.fault(line.point(50), "1LG", r_ohm=5)
    print(fault.amps, fault.branches[line].start.zero)

Names carry their units, and phasors are ordinary complex numbers.
"""

from __future__ import annotations

import os
from typing import Literal

from . import _core
from ._base import Collection, Equipment, LinePoint
from ._core import StudyError
from .equipment import (Bus, FaultCase, Generator, Inverter, Line, Load, MutualCoupling, PowerFlowCase, Shunt, Substation,
                        Transformer, Transformer3)
from .results import Fault, FaultPoint, Phasors, PowerFlow, Sweep, angle, polar
from .study import Problem, Study
from .table import Table

__all__ = ["open", "new", "sample", "from_text", "Study", "StudyError", "Problem", "Table", "PowerFlow", "Fault", "FaultPoint", "Sweep",
           "Phasors", "angle", "polar", "LinePoint", "Equipment", "Collection", "Bus", "Line", "Transformer", "Transformer3",
           "Generator", "Inverter", "Load", "Shunt", "MutualCoupling", "Substation",
           "PowerFlowCase", "FaultCase"]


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


def from_text(text: str) -> Study:
    """A study from the contents of a study file."""
    return Study(_core.Study("text", text))
