"""
pyvail.olxapi — Drop-in ASPEN OneLiner(TM) OlxAPI Compatibility Layer
=====================================================================
Allows existing ASPEN OneLiner Python automation scripts and AI protection agents
to run directly on the open-source C++20 Vail engine with zero hardware dongle
or subscription requirements.
"""

from __future__ import annotations

import os
from typing import Dict, List, Optional, Tuple
from . import FaultType, PreFaultMode, VailSession

# Standard ASPEN OlxAPI return codes
OLXAPI_OK = 1
OLXAPI_FAILURE = 0

# Standard ASPEN OlxAPI fault type constants
FLT_3LG = FaultType.LLLG
FLT_3L = FaultType.LLL
FLT_1LG_A = FaultType.LG_A
FLT_1LG_B = FaultType.LG_B
FLT_1LG_C = FaultType.LG_C
FLT_2L_BC = FaultType.LL_BC
FLT_2L_CA = FaultType.LL_CA
FLT_2L_AB = FaultType.LL_AB
FLT_2LG_BC = FaultType.LLG_BC
FLT_2LG_CA = FaultType.LLG_CA
FLT_2LG_AB = FaultType.LLG_AB

_ACTIVE_SESSION: Optional[VailSession] = None


def InitOlxAPI(dll_path: str = "") -> int:
    """Initialize the OlxAPI session (no hardware dongle check required!)."""
    global _ACTIVE_SESSION
    _ACTIVE_SESSION = VailSession.from_benchmark_6bus()
    return OLXAPI_OK


def CloseOlxAPI() -> int:
    """Release the active OlxAPI session."""
    global _ACTIVE_SESSION
    _ACTIVE_SESSION = None
    return OLXAPI_OK


def VersionInfo() -> str:
    """Return version and active GPU/CPU compute hardware string."""
    global _ACTIVE_SESSION
    if _ACTIVE_SESSION is None:
        InitOlxAPI()
    assert _ACTIVE_SESSION is not None
    return f"Vail OpenLiner OlxAPI v2.0 (C++20 + {_ACTIVE_SESSION.compute_device_name})"


def LoadDataFile(file_path: str, read_only: int = 0) -> int:
    """Load a study file (.vail or .json), PSS/E data (.raw, with a .seq of the same name beside it), or 'BENCHMARK_6BUS'."""
    global _ACTIVE_SESSION
    if file_path.upper() == "BENCHMARK_6BUS" or not file_path:
        _ACTIVE_SESSION = VailSession.from_benchmark_6bus()
        return OLXAPI_OK

    if _ACTIVE_SESSION is None:
        _ACTIVE_SESSION = VailSession()

    lower = file_path.lower()
    if lower.endswith((".vail", ".json")):
        ok = _ACTIVE_SESSION.load_json(file_path)
        if ok:
            _ACTIVE_SESSION.solve_power_flow()
        return OLXAPI_OK if ok else OLXAPI_FAILURE
    elif lower.endswith(".raw"):
        # The sequence data has the same name, and the ending in either case.
        beside = (os.path.splitext(file_path)[0] + ending for ending in (".seq", ".SEQ"))
        ok = _ACTIVE_SESSION.import_psse_raw(file_path, next(filter(os.path.isfile, beside), ""))
        if ok:
            _ACTIVE_SESSION.solve_power_flow()
        return OLXAPI_OK if ok else OLXAPI_FAILURE
    return OLXAPI_FAILURE


def SaveDataFile(file_path: str) -> int:
    """Save the active case to a study file (.vail, or .json for plain text). Vail can't write the formats of ASPEN, so it refuses those."""
    global _ACTIVE_SESSION
    if _ACTIVE_SESSION is None:
        return OLXAPI_FAILURE
    if file_path.lower().endswith((".dxt", ".olr")):
        return OLXAPI_FAILURE
    return OLXAPI_OK if _ACTIVE_SESSION.save_json(file_path) else OLXAPI_FAILURE


def DoFault(
    equipment_handle: int,
    fault_type: int = FLT_3LG,
    r_ohms: float = 0.0,
    x_ohms: float = 0.0,
    line_pct: Optional[float] = None,
    pre_fault_pf: bool = True,
) -> int:
    """Simulate a bus fault or sliding intermediate line fault."""
    global _ACTIVE_SESSION
    if _ACTIVE_SESSION is None:
        InitOlxAPI()
    assert _ACTIVE_SESSION is not None
    pf_mode = PreFaultMode.POWER_FLOW if pre_fault_pf else PreFaultMode.FLAT_START
    try:
        if line_pct is not None:
            _ACTIVE_SESSION.simulate_sliding_fault(
                equipment_handle, line_pct, fault_type, r_ohms, x_ohms, pf_mode
            )
        else:
            _ACTIVE_SESSION.simulate_bus_fault(
                equipment_handle, fault_type, r_ohms, x_ohms, pf_mode
            )
        return OLXAPI_OK
    except Exception:
        return OLXAPI_FAILURE


def GetPSCVoltage(bus_id: int) -> Dict[str, float]:
    """Return pre-fault / power-flow positive-sequence voltage at bus_id."""
    global _ACTIVE_SESSION
    if _ACTIVE_SESSION is None:
        InitOlxAPI()
    assert _ACTIVE_SESSION is not None
    for b in _ACTIVE_SESSION.get_power_flow_buses():
        if b.bus_id == bus_id:
            return {"v_mag_pu": b.v_mag_pu, "v_ang_deg": b.v_ang_deg, "v_kv_ll": b.v_kv_ll}
    raise KeyError(f"Bus {bus_id} not found")


def GetSCCurrent(bus_id: int = -1) -> Dict[str, float]:
    """Return post-fault phase and 3I0 currents from the most recent fault."""
    global _ACTIVE_SESSION
    if _ACTIVE_SESSION is None:
        raise RuntimeError("No active OlxAPI session")
    branches = _ACTIVE_SESSION.get_last_fault_branches()
    if bus_id < 0 and branches:
        return {
            "num_branches": len(branches),
            "max_branch_ia_amps": max(max(b.ia_from_amps, b.ia_to_amps) for b in branches),
        }
    for b in branches:
        if b.bus_from == bus_id:
            return {"ia_amps": b.ia_from_amps, "ib_amps": b.ib_from_amps, "ic_amps": b.ic_from_amps, "i3i0_amps": b.i3i0_from_amps}
        if b.bus_to == bus_id:
            return {"ia_amps": b.ia_to_amps, "ib_amps": b.ib_to_amps, "ic_amps": b.ic_to_amps, "i3i0_amps": b.i3i0_to_amps}
    return {"ia_amps": 0.0, "ib_amps": 0.0, "ic_amps": 0.0, "i3i0_amps": 0.0}


def DoSteppedEvent(
    line_id: int,
    pct_from_bus_from: float = 85.0,
    fault_type: int = FLT_1LG_A,
) -> Tuple[bool, int, float, List[Dict[str, object]]]:
    """Run an ASPEN-style stepped-event protection & pilot scheme clearing simulation."""
    global _ACTIVE_SESSION
    if _ACTIVE_SESSION is None:
        InitOlxAPI()
    assert _ACTIVE_SESSION is not None
    isolated, steps, t_clear, timeline = _ACTIVE_SESSION.run_stepped_event(
        line_id, pct_from_bus_from, fault_type
    )
    events = [
        {
            "step": e.step_index,
            "time_sec": e.time_sec,
            "time_cycles": e.time_cycles,
            "relay_group": e.relay_group_name,
            "element": e.element_id,
            "description": e.description,
        }
        for e in timeline
    ]
    return isolated, steps, t_clear, events
