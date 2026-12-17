"""
pyvail — High-Performance Python SDK for the Vail Power Systems Simulator
=========================================================================
Open-Source C++20 + GPU/CPU Replacement for ASPEN OneLiner(TM) & Power Flow(TM).
Works cross-platform on Windows (.dll), macOS (.dylib), and Linux (.so) with zero
build dependencies via ctypes FFI.
"""

from __future__ import annotations

import ctypes
import os
import platform
from dataclasses import dataclass
from pathlib import Path
from typing import Dict, List, Optional, Sequence, Tuple


class _VailBusPFResultC(ctypes.Structure):
    _fields_ = [
        ("bus_id", ctypes.c_int32),
        ("name", ctypes.c_char * 64),
        ("base_kv", ctypes.c_double),
        ("v_mag_pu", ctypes.c_double),
        ("v_ang_deg", ctypes.c_double),
        ("v_kv_ll", ctypes.c_double),
        ("p_gen_mw", ctypes.c_double),
        ("q_gen_mvar", ctypes.c_double),
        ("p_load_mw", ctypes.c_double),
        ("q_load_mvar", ctypes.c_double),
    ]


class _VailBusFaultRecordC(ctypes.Structure):
    _fields_ = [
        ("bus_id", ctypes.c_int32),
        ("name", ctypes.c_char * 64),
        ("base_kv", ctypes.c_double),
        ("v0_re_pu", ctypes.c_double),
        ("v0_im_pu", ctypes.c_double),
        ("v1_re_pu", ctypes.c_double),
        ("v1_im_pu", ctypes.c_double),
        ("v2_re_pu", ctypes.c_double),
        ("v2_im_pu", ctypes.c_double),
        ("va_mag_kv_ln", ctypes.c_double),
        ("va_ang_deg", ctypes.c_double),
        ("vb_mag_kv_ln", ctypes.c_double),
        ("vb_ang_deg", ctypes.c_double),
        ("vc_mag_kv_ln", ctypes.c_double),
        ("vc_ang_deg", ctypes.c_double),
    ]


class _VailBranchFaultRecordC(ctypes.Structure):
    _fields_ = [
        ("branch_id", ctypes.c_int32),
        ("is_transformer", ctypes.c_int32),
        ("name", ctypes.c_char * 64),
        ("bus_from", ctypes.c_int32),
        ("bus_to", ctypes.c_int32),
        ("ia_from_amps", ctypes.c_double),
        ("ia_from_ang_deg", ctypes.c_double),
        ("ib_from_amps", ctypes.c_double),
        ("ib_from_ang_deg", ctypes.c_double),
        ("ic_from_amps", ctypes.c_double),
        ("ic_from_ang_deg", ctypes.c_double),
        ("i3i0_from_amps", ctypes.c_double),
        ("i3i0_from_ang_deg", ctypes.c_double),
        ("ia_to_amps", ctypes.c_double),
        ("ia_to_ang_deg", ctypes.c_double),
        ("ib_to_amps", ctypes.c_double),
        ("ib_to_ang_deg", ctypes.c_double),
        ("ic_to_amps", ctypes.c_double),
        ("ic_to_ang_deg", ctypes.c_double),
        ("i3i0_to_amps", ctypes.c_double),
        ("i3i0_to_ang_deg", ctypes.c_double),
    ]


class _VailSteppedEventRecordC(ctypes.Structure):
    _fields_ = [
        ("step_index", ctypes.c_int32),
        ("time_sec", ctypes.c_double),
        ("time_cycles", ctypes.c_double),
        ("event_type", ctypes.c_int32),
        ("relay_group_id", ctypes.c_int32),
        ("relay_group_name", ctypes.c_char * 64),
        ("element_id", ctypes.c_char * 32),
        ("branch_id", ctypes.c_int32),
        ("terminal_bus_id", ctypes.c_int32),
        ("fault_current_amps", ctypes.c_double),
        ("description", ctypes.c_char * 128),
    ]


class FaultType:
    LLLG = 0
    LLL = 1
    LG_A = 2
    LG_B = 3
    LG_C = 4
    LL_BC = 5
    LL_CA = 6
    LL_AB = 7
    LLG_BC = 8
    LLG_CA = 9
    LLG_AB = 10


class BusType:
    PQ = 0
    PV = 1
    SLACK = 2
    ISOLATED = 3


class WindingConnection:
    WYE_GROUNDED = 0
    WYE_UNGROUNDED = 1
    DELTA_LAGGING = 2
    DELTA_LEADING = 3
    AUTO = 4


class PowerFlowMethod:
    NEWTON_RAPHSON = 0
    FAST_DECOUPLED_XB = 1
    DC = 2


class PreFaultMode:
    FLAT_START = 0
    POWER_FLOW = 1


@dataclass
class BusPFResult:
    bus_id: int
    name: str
    base_kv: float
    v_mag_pu: float
    v_ang_deg: float
    v_kv_ll: float
    p_gen_mw: float
    q_gen_mvar: float
    p_load_mw: float
    q_load_mvar: float


@dataclass
class BusFaultResult:
    bus_id: int
    name: str
    base_kv: float
    v0_pu: complex
    v1_pu: complex
    v2_pu: complex
    va_kv_ln: float
    va_ang_deg: float
    vb_kv_ln: float
    vb_ang_deg: float
    vc_kv_ln: float
    vc_ang_deg: float


@dataclass
class BranchFaultResult:
    branch_id: int
    is_transformer: bool
    name: str
    bus_from: int
    bus_to: int
    ia_from_amps: float
    ia_from_ang_deg: float
    ib_from_amps: float
    ic_from_amps: float
    i3i0_from_amps: float
    ia_to_amps: float
    ia_to_ang_deg: float
    ib_to_amps: float
    ic_to_amps: float
    i3i0_to_amps: float


@dataclass
class SteppedEventTimelineEntry:
    step_index: int
    time_sec: float
    time_cycles: float
    event_type: int
    relay_group_id: int
    relay_group_name: str
    element_id: str
    branch_id: int
    terminal_bus_id: int
    fault_current_amps: float
    description: str


def _load_vail_shared_library() -> ctypes.CDLL:
    env_path = os.environ.get("VAIL_LIB_PATH")
    if env_path and os.path.isfile(env_path):
        return ctypes.CDLL(env_path)

    repo_root = Path(__file__).resolve().parent.parent.parent
    sys_name = platform.system().lower()
    if "windows" in sys_name:
        lib_names = ["vail_c_api.dll", "libvail_c_api.dll"]
    elif "darwin" in sys_name:
        lib_names = ["libvail_c_api.dylib"]
    else:
        lib_names = ["libvail_c_api.so"]

    search_dirs = [
        repo_root / "build" / "Release",
        repo_root / "build" / "Debug",
        repo_root / "build",
        Path(__file__).resolve().parent,
    ]
    for d in search_dirs:
        for name in lib_names:
            candidate = d / name
            if candidate.is_file():
                return ctypes.CDLL(str(candidate))

    raise FileNotFoundError(
        f"Could not locate Vail shared library ({lib_names}) in {search_dirs}. "
        "Please build the CMake target `vail_c_api` first."
    )


_LIB: Optional[ctypes.CDLL] = None


def _get_lib() -> ctypes.CDLL:
    global _LIB
    if _LIB is not None:
        return _LIB
    lib = _load_vail_shared_library()

    lib.vail_create_session.argtypes = [ctypes.c_double, ctypes.c_double]
    lib.vail_create_session.restype = ctypes.c_void_p

    lib.vail_create_benchmark_6bus_session.argtypes = []
    lib.vail_create_benchmark_6bus_session.restype = ctypes.c_void_p

    lib.vail_destroy_session.argtypes = [ctypes.c_void_p]
    lib.vail_destroy_session.restype = None

    lib.vail_has_gpu_fp64.argtypes = [ctypes.c_void_p]
    lib.vail_has_gpu_fp64.restype = ctypes.c_int32

    lib.vail_get_compute_device_name.argtypes = [ctypes.c_void_p, ctypes.c_char_p, ctypes.c_size_t]
    lib.vail_get_compute_device_name.restype = None

    lib.vail_add_bus.argtypes = [
        ctypes.c_void_p, ctypes.c_int32, ctypes.c_char_p,
        ctypes.c_double, ctypes.c_int32, ctypes.c_double, ctypes.c_double
    ]
    lib.vail_add_bus.restype = ctypes.c_int32

    lib.vail_add_line.argtypes = [
        ctypes.c_void_p, ctypes.c_int32, ctypes.c_char_p,
        ctypes.c_int32, ctypes.c_int32,
        ctypes.c_double, ctypes.c_double, ctypes.c_double,
        ctypes.c_double, ctypes.c_double, ctypes.c_double,
        ctypes.c_double, ctypes.c_double
    ]
    lib.vail_add_line.restype = ctypes.c_int32

    lib.vail_add_mutual_coupling.argtypes = [
        ctypes.c_void_p, ctypes.c_int32, ctypes.c_int32, ctypes.c_int32,
        ctypes.c_double, ctypes.c_double
    ]
    lib.vail_add_mutual_coupling.restype = ctypes.c_int32

    lib.vail_add_transformer_2w.argtypes = [
        ctypes.c_void_p, ctypes.c_int32, ctypes.c_char_p,
        ctypes.c_int32, ctypes.c_int32,
        ctypes.c_double, ctypes.c_double, ctypes.c_double, ctypes.c_double,
        ctypes.c_int32, ctypes.c_int32, ctypes.c_double
    ]
    lib.vail_add_transformer_2w.restype = ctypes.c_int32

    lib.vail_add_generator.argtypes = [
        ctypes.c_void_p, ctypes.c_int32, ctypes.c_char_p, ctypes.c_int32,
        ctypes.c_double, ctypes.c_double, ctypes.c_double, ctypes.c_double,
        ctypes.c_double, ctypes.c_double,
        ctypes.c_double, ctypes.c_double, ctypes.c_double, ctypes.c_double,
        ctypes.c_int32
    ]
    lib.vail_add_generator.restype = ctypes.c_int32

    lib.vail_add_load.argtypes = [
        ctypes.c_void_p, ctypes.c_int32, ctypes.c_char_p, ctypes.c_int32,
        ctypes.c_double, ctypes.c_double
    ]
    lib.vail_add_load.restype = ctypes.c_int32

    lib.vail_get_bus_count.argtypes = [ctypes.c_void_p]
    lib.vail_get_bus_count.restype = ctypes.c_int32

    lib.vail_get_line_count.argtypes = [ctypes.c_void_p]
    lib.vail_get_line_count.restype = ctypes.c_int32

    lib.vail_save_json.argtypes = [ctypes.c_void_p, ctypes.c_char_p]
    lib.vail_save_json.restype = ctypes.c_int32

    lib.vail_load_json.argtypes = [ctypes.c_void_p, ctypes.c_char_p]
    lib.vail_load_json.restype = ctypes.c_int32

    lib.vail_export_aspen_dxt.argtypes = [ctypes.c_void_p, ctypes.c_char_p]
    lib.vail_export_aspen_dxt.restype = ctypes.c_int32

    lib.vail_import_psse_raw.argtypes = [ctypes.c_void_p, ctypes.c_char_p, ctypes.c_char_p]
    lib.vail_import_psse_raw.restype = ctypes.c_int32

    lib.vail_solve_power_flow.argtypes = [
        ctypes.c_void_p, ctypes.c_int32, ctypes.c_int32, ctypes.c_double,
        ctypes.POINTER(ctypes.c_int32), ctypes.POINTER(ctypes.c_double)
    ]
    lib.vail_solve_power_flow.restype = ctypes.c_int32

    lib.vail_get_power_flow_buses.argtypes = [
        ctypes.c_void_p, ctypes.POINTER(_VailBusPFResultC), ctypes.c_int32
    ]
    lib.vail_get_power_flow_buses.restype = ctypes.c_int32

    lib.vail_simulate_bus_fault.argtypes = [
        ctypes.c_void_p, ctypes.c_int32, ctypes.c_int32,
        ctypes.c_double, ctypes.c_double, ctypes.c_int32,
        ctypes.POINTER(ctypes.c_double), ctypes.POINTER(ctypes.c_double),
        ctypes.POINTER(ctypes.c_double), ctypes.POINTER(ctypes.c_double),
        ctypes.POINTER(ctypes.c_double), ctypes.POINTER(ctypes.c_double),
        ctypes.POINTER(ctypes.c_double), ctypes.POINTER(ctypes.c_double),
        ctypes.POINTER(ctypes.c_double),
    ]
    lib.vail_simulate_bus_fault.restype = ctypes.c_int32

    lib.vail_simulate_sliding_fault.argtypes = [
        ctypes.c_void_p, ctypes.c_int32, ctypes.c_double, ctypes.c_int32,
        ctypes.c_double, ctypes.c_double, ctypes.c_int32,
        ctypes.POINTER(ctypes.c_double), ctypes.POINTER(ctypes.c_double),
        ctypes.POINTER(ctypes.c_double), ctypes.POINTER(ctypes.c_double),
    ]
    lib.vail_simulate_sliding_fault.restype = ctypes.c_int32

    lib.vail_get_last_fault_buses.argtypes = [
        ctypes.c_void_p, ctypes.POINTER(_VailBusFaultRecordC), ctypes.c_int32
    ]
    lib.vail_get_last_fault_buses.restype = ctypes.c_int32

    lib.vail_get_last_fault_branches.argtypes = [
        ctypes.c_void_p, ctypes.POINTER(_VailBranchFaultRecordC), ctypes.c_int32
    ]
    lib.vail_get_last_fault_branches.restype = ctypes.c_int32

    lib.vail_run_gpu_batch_fault_sweep.argtypes = [
        ctypes.c_void_p, ctypes.c_int32,
        ctypes.POINTER(ctypes.c_int32), ctypes.POINTER(ctypes.c_int32),
        ctypes.POINTER(ctypes.c_double), ctypes.POINTER(ctypes.c_double),
        ctypes.c_int32, ctypes.POINTER(ctypes.c_double), ctypes.POINTER(ctypes.c_double),
    ]
    lib.vail_run_gpu_batch_fault_sweep.restype = ctypes.c_int32

    lib.vail_run_stepped_event.argtypes = [
        ctypes.c_void_p, ctypes.c_int32, ctypes.c_double, ctypes.c_int32, ctypes.c_int32,
        ctypes.POINTER(ctypes.c_int32), ctypes.POINTER(ctypes.c_int32),
        ctypes.POINTER(ctypes.c_double), ctypes.POINTER(_VailSteppedEventRecordC), ctypes.c_int32
    ]
    lib.vail_run_stepped_event.restype = ctypes.c_int32

    lib.vail_evaluate_arc_flash.argtypes = [
        ctypes.c_void_p, ctypes.c_int32, ctypes.c_double, ctypes.c_double, ctypes.c_double,
        ctypes.POINTER(ctypes.c_double), ctypes.POINTER(ctypes.c_double),
        ctypes.POINTER(ctypes.c_double), ctypes.POINTER(ctypes.c_double),
        ctypes.POINTER(ctypes.c_int32),
    ]
    lib.vail_evaluate_arc_flash.restype = ctypes.c_int32

    _LIB = lib
    return lib


class VailSession:
    """High-level Pythonic wrapper around a C++20 Vail power systems & protection session."""

    def __init__(self, base_mva: float = 100.0, frequency_hz: float = 60.0, _handle: Optional[int] = None) -> None:
        self._lib = _get_lib()
        self._handle = _handle if _handle is not None else self._lib.vail_create_session(base_mva, frequency_hz)
        if not self._handle:
            raise RuntimeError("Failed to initialize VailSession C++20 handle.")

    @classmethod
    def from_benchmark_6bus(cls) -> "VailSession":
        lib = _get_lib()
        h = lib.vail_create_benchmark_6bus_session()
        return cls(_handle=h)

    def __del__(self) -> None:
        if getattr(self, "_handle", None):
            self._lib.vail_destroy_session(self._handle)
            self._handle = None

    @property
    def has_gpu_fp64(self) -> bool:
        return bool(self._lib.vail_has_gpu_fp64(self._handle))

    @property
    def compute_device_name(self) -> str:
        buf = ctypes.create_string_buffer(256)
        self._lib.vail_get_compute_device_name(self._handle, buf, 256)
        return buf.value.decode("utf-8", errors="replace")

    @property
    def bus_count(self) -> int:
        return int(self._lib.vail_get_bus_count(self._handle))

    @property
    def line_count(self) -> int:
        return int(self._lib.vail_get_line_count(self._handle))

    def add_bus(self, id: int, name: str, base_kv: float, bus_type: int = BusType.PQ,
                v_mag_pu: float = 1.0, v_ang_deg: float = 0.0) -> int:
        return int(self._lib.vail_add_bus(
            self._handle, id, name.encode("utf-8"), base_kv, bus_type, v_mag_pu, v_ang_deg))

    def add_line(self, id: int, name: str, bus_from: int, bus_to: int,
                 r1_pu: float, x1_pu: float, b1_pu: float,
                 r0_pu: float, x0_pu: float, b0_pu: float,
                 length_miles: float = 10.0, rate_a_mva: float = 100.0) -> int:
        return int(self._lib.vail_add_line(
            self._handle, id, name.encode("utf-8"), bus_from, bus_to,
            r1_pu, x1_pu, b1_pu, r0_pu, x0_pu, b0_pu, length_miles, rate_a_mva))

    def add_mutual_coupling(self, id: int, line1_id: int, line2_id: int, rm0_pu: float, xm0_pu: float) -> int:
        return int(self._lib.vail_add_mutual_coupling(self._handle, id, line1_id, line2_id, rm0_pu, xm0_pu))

    def solve_power_flow(self, method: int = PowerFlowMethod.NEWTON_RAPHSON,
                         max_iterations: int = 50, tolerance_pu: float = 1e-7) -> Tuple[bool, int, float]:
        iters = ctypes.c_int32(0)
        mismatch = ctypes.c_double(0.0)
        ok = self._lib.vail_solve_power_flow(
            self._handle, method, max_iterations, tolerance_pu,
            ctypes.byref(iters), ctypes.byref(mismatch))
        return bool(ok), int(iters.value), float(mismatch.value)

    def get_power_flow_buses(self) -> List[BusPFResult]:
        n = max(1, self.bus_count)
        arr = (_VailBusPFResultC * n)()
        count = self._lib.vail_get_power_flow_buses(self._handle, arr, n)
        return [
            BusPFResult(
                bus_id=arr[i].bus_id,
                name=arr[i].name.decode("utf-8", errors="replace"),
                base_kv=arr[i].base_kv,
                v_mag_pu=arr[i].v_mag_pu,
                v_ang_deg=arr[i].v_ang_deg,
                v_kv_ll=arr[i].v_kv_ll,
                p_gen_mw=arr[i].p_gen_mw,
                q_gen_mvar=arr[i].q_gen_mvar,
                p_load_mw=arr[i].p_load_mw,
                q_load_mvar=arr[i].q_load_mvar,
            )
            for i in range(count)
        ]

    def simulate_bus_fault(self, bus_id: int, fault_type: int = FaultType.LLLG,
                           r_fault_ohms: float = 0.0, x_fault_ohms: float = 0.0,
                           pre_fault_mode: int = PreFaultMode.POWER_FLOW) -> Dict[str, float]:
        ia, ib, ic, i3i0 = ctypes.c_double(), ctypes.c_double(), ctypes.c_double(), ctypes.c_double()
        z1r, z1x, z0r, z0x, xr = (
            ctypes.c_double(), ctypes.c_double(), ctypes.c_double(), ctypes.c_double(), ctypes.c_double()
        )
        ok = self._lib.vail_simulate_bus_fault(
            self._handle, bus_id, fault_type, r_fault_ohms, x_fault_ohms, pre_fault_mode,
            ctypes.byref(ia), ctypes.byref(ib), ctypes.byref(ic), ctypes.byref(i3i0),
            ctypes.byref(z1r), ctypes.byref(z1x), ctypes.byref(z0r), ctypes.byref(z0x),
            ctypes.byref(xr),
        )
        if not ok:
            raise RuntimeError(f"Short-circuit simulation failed at bus {bus_id}")
        return {
            "ia_amps": ia.value,
            "ib_amps": ib.value,
            "ic_amps": ic.value,
            "i3i0_amps": i3i0.value,
            "z1_thevenin_pu": complex(z1r.value, z1x.value),
            "z0_thevenin_pu": complex(z0r.value, z0x.value),
            "xr_ratio": xr.value,
        }

    def simulate_sliding_fault(self, line_id: int, pct_from_bus_from: float,
                               fault_type: int = FaultType.LG_A,
                               r_fault_ohms: float = 0.0, x_fault_ohms: float = 0.0,
                               pre_fault_mode: int = PreFaultMode.POWER_FLOW) -> Dict[str, float]:
        ia, ib, ic, i3i0 = ctypes.c_double(), ctypes.c_double(), ctypes.c_double(), ctypes.c_double()
        ok = self._lib.vail_simulate_sliding_fault(
            self._handle, line_id, pct_from_bus_from, fault_type, r_fault_ohms, x_fault_ohms, pre_fault_mode,
            ctypes.byref(ia), ctypes.byref(ib), ctypes.byref(ic), ctypes.byref(i3i0)
        )
        if not ok:
            raise RuntimeError(f"Sliding fault failed on line {line_id} at {pct_from_bus_from}%")
        return {
            "ia_amps": ia.value,
            "ib_amps": ib.value,
            "ic_amps": ic.value,
            "i3i0_amps": i3i0.value,
        }

    def get_last_fault_buses(self) -> List[BusFaultResult]:
        max_n = max(16, self.bus_count + 4)
        arr = (_VailBusFaultRecordC * max_n)()
        count = self._lib.vail_get_last_fault_buses(self._handle, arr, max_n)
        return [
            BusFaultResult(
                bus_id=arr[i].bus_id,
                name=arr[i].name.decode("utf-8", errors="replace"),
                base_kv=arr[i].base_kv,
                v0_pu=complex(arr[i].v0_re_pu, arr[i].v0_im_pu),
                v1_pu=complex(arr[i].v1_re_pu, arr[i].v1_im_pu),
                v2_pu=complex(arr[i].v2_re_pu, arr[i].v2_im_pu),
                va_kv_ln=arr[i].va_mag_kv_ln,
                va_ang_deg=arr[i].va_ang_deg,
                vb_kv_ln=arr[i].vb_mag_kv_ln,
                vb_ang_deg=arr[i].vb_ang_deg,
                vc_kv_ln=arr[i].vc_mag_kv_ln,
                vc_ang_deg=arr[i].vc_ang_deg,
            )
            for i in range(count)
        ]

    def get_last_fault_branches(self) -> List[BranchFaultResult]:
        max_n = max(32, self.line_count * 2 + 16)
        arr = (_VailBranchFaultRecordC * max_n)()
        count = self._lib.vail_get_last_fault_branches(self._handle, arr, max_n)
        return [
            BranchFaultResult(
                branch_id=arr[i].branch_id,
                is_transformer=bool(arr[i].is_transformer),
                name=arr[i].name.decode("utf-8", errors="replace"),
                bus_from=arr[i].bus_from,
                bus_to=arr[i].bus_to,
                ia_from_amps=arr[i].ia_from_amps,
                ia_from_ang_deg=arr[i].ia_from_ang_deg,
                ib_from_amps=arr[i].ib_from_amps,
                ic_from_amps=arr[i].ic_from_amps,
                i3i0_from_amps=arr[i].i3i0_from_amps,
                ia_to_amps=arr[i].ia_to_amps,
                ia_to_ang_deg=arr[i].ia_to_ang_deg,
                ib_to_amps=arr[i].ib_to_amps,
                ic_to_amps=arr[i].ic_to_amps,
                i3i0_to_amps=arr[i].i3i0_to_amps,
            )
            for i in range(count)
        ]

    def run_gpu_batch_fault_sweep(self, num_tasks: int, prefer_gpu: bool = True) -> Tuple[List[float], float]:
        out_arr = (ctypes.c_double * num_tasks)()
        elapsed_ms = ctypes.c_double(0.0)
        n = self._lib.vail_run_gpu_fault_sweep if hasattr(self._lib, "vail_run_gpu_fault_sweep") else None
        count = self._lib.vail_run_gpu_batch_fault_sweep(
            self._handle, num_tasks, None, None, None, None,
            1 if prefer_gpu else 0, out_arr, ctypes.byref(elapsed_ms)
        )
        return [float(out_arr[i]) for i in range(count)], float(elapsed_ms.value)

    def run_stepped_event(self, line_id: int, pct_from_bus_from: float = 85.0,
                          fault_type: int = FaultType.LG_A,
                          pre_fault_mode: int = PreFaultMode.POWER_FLOW
                          ) -> Tuple[bool, int, float, List[SteppedEventTimelineEntry]]:
        isolated = ctypes.c_int32(0)
        steps = ctypes.c_int32(0)
        t_clear = ctypes.c_double(0.0)
        max_rec = 64
        arr = (_VailSteppedEventRecordC * max_rec)()
        count = self._lib.vail_run_stepped_event(
            self._handle, line_id, pct_from_bus_from, fault_type, pre_fault_mode,
            ctypes.byref(isolated), ctypes.byref(steps), ctypes.byref(t_clear),
            arr, max_rec
        )
        timeline = [
            SteppedEventTimelineEntry(
                step_index=arr[i].step_index,
                time_sec=arr[i].time_sec,
                time_cycles=arr[i].time_cycles,
                event_type=arr[i].event_type,
                relay_group_id=arr[i].relay_group_id,
                relay_group_name=arr[i].relay_group_name.decode("utf-8", errors="replace"),
                element_id=arr[i].element_id.decode("utf-8", errors="replace"),
                branch_id=arr[i].branch_id,
                terminal_bus_id=arr[i].terminal_bus_id,
                fault_current_amps=arr[i].fault_current_amps,
                description=arr[i].description.decode("utf-8", errors="replace"),
            )
            for i in range(count)
        ]
        return bool(isolated.value), int(steps.value), float(t_clear.value), timeline

    def evaluate_arc_flash(self, bus_id: int, clearing_time_sec: float = 0.066,
                           working_distance_inches: float = 36.0,
                           electrode_gap_mm: float = 152.0) -> Dict[str, float]:
        ibf, iarc, ie, afb = ctypes.c_double(), ctypes.c_double(), ctypes.c_double(), ctypes.c_double()
        ppe = ctypes.c_int32()
        self._lib.vail_evaluate_arc_flash(
            self._handle, bus_id, clearing_time_sec, working_distance_inches, electrode_gap_mm,
            ctypes.byref(ibf), ctypes.byref(iarc), ctypes.byref(ie), ctypes.byref(afb), ctypes.byref(ppe)
        )
        return {
            "bolted_fault_ka": ibf.value,
            "arcing_current_ka": iarc.value,
            "incident_energy_cal_cm2": ie.value,
            "arc_flash_boundary_inches": afb.value,
            "ppe_category": int(ppe.value),
        }

    def save_json(self, filepath: str) -> bool:
        return bool(self._lib.vail_save_json(self._handle, filepath.encode("utf-8")))

    def load_json(self, filepath: str) -> bool:
        return bool(self._lib.vail_load_json(self._handle, filepath.encode("utf-8")))

    def export_aspen_dxt(self, filepath: str) -> bool:
        return bool(self._lib.vail_export_aspen_dxt(self._handle, filepath.encode("utf-8")))

    def import_psse_raw(self, raw_path: str, seq_path: str = "") -> bool:
        return bool(self._lib.vail_import_psse_raw(
            self._handle, raw_path.encode("utf-8"), seq_path.encode("utf-8")))
