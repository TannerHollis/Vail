"""
Automated test suite for the Python `pyvale` SDK and `pyvale.olxapi` ASPEN compatibility layer.
"""

import os
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

import pyvale
from pyvale import FaultType, ValeSession, olxapi


def main() -> None:
    print("==============================================================================")
    print("  PYVALE PYTHON SDK & ASPEN OLXAPI COMPATIBILITY TEST SUITE")
    print("==============================================================================")

    sess = ValeSession.from_benchmark_6bus()
    print(f"[1] Active Compute Hardware: {sess.compute_device_name} | FP64 GPU: {sess.has_gpu_fp64}")
    assert sess.bus_count == 6
    assert sess.line_count == 4

    ok, iters, mismatch = sess.solve_power_flow()
    print(f"[2] Power Flow: converged={ok} in {iters} iterations (max dP = {mismatch:.3e} MW)")
    assert ok and iters <= 10 and mismatch < 1e-4

    buses = sess.get_power_flow_buses()
    assert len(buses) == 6
    for b in buses:
        print(f"    Bus {b.bus_id} ({b.name:10s}): V = {b.v_mag_pu:.4f} pu @ {b.v_ang_deg:+6.2f} deg ({b.v_kv_ll:.2f} kV_LL)")

    flt_3lg = sess.simulate_bus_fault(3, FaultType.LLLG)
    flt_1lg = sess.simulate_bus_fault(3, FaultType.LG_A)
    print(f"[3] Bus 3 (SUBB_138) Faults: 3LG |Ia| = {flt_3lg['ia_amps']:.1f} A | 1LG |Ia| = {flt_1lg['ia_amps']:.1f} A | X/R = {flt_3lg['xr_ratio']:.1f}")
    assert flt_3lg["ia_amps"] > 3500.0
    assert flt_1lg["ia_amps"] > 4000.0

    # Stepped-event simulation via Python SDK
    iso1, steps1, tc1, tl1 = sess.run_stepped_event(1, 85.0, FaultType.LG_A)
    iso2, steps2, tc2, tl2 = sess.run_stepped_event(2, 85.0, FaultType.LG_A)
    print(f"[4] Stepped-Event Line 1 (Step-Distance): isolated={iso1}, steps={steps1}, t_clear={tc1:.3f} s")
    print(f"    Stepped-Event Line 2 (POTT Scheme)  : isolated={iso2}, steps={steps2}, t_clear={tc2:.3f} s")
    assert iso1 and steps1 >= 2 and tc1 > 0.30
    assert iso2 and tc2 < 0.10

    # IEEE 1584-2018 Arc-Flash evaluation via Python SDK
    af = sess.evaluate_arc_flash(3, clearing_time_sec=tc2)
    print(f"[5] IEEE 1584-2018 Arc-Flash at Bus 3: IE = {af['incident_energy_cal_cm2']:.2f} cal/cm^2 | AFB = {af['arc_flash_boundary_inches']:.1f} in | PPE Cat = {af['ppe_category']}")
    assert af["incident_energy_cal_cm2"] > 0.0

    # GPU Batch Fault Sweep via Python SDK
    vals, ms = sess.run_gpu_batch_fault_sweep(50000, prefer_gpu=True)
    print(f"[6] GPU Batch Sweep (50,000 faults): completed in {ms:.2f} ms (sample |I| = {vals[0]:.3f} pu)")
    assert len(vals) == 50000 and vals[0] > 1.0

    # ASPEN OlxAPI compatibility layer verification
    assert olxapi.InitOlxAPI() == olxapi.OLXAPI_OK
    print(f"[7] OlxAPI VersionInfo: {olxapi.VersionInfo()}")
    assert olxapi.DoFault(3, olxapi.FLT_1LG_A) == olxapi.OLXAPI_OK
    psc_v = olxapi.GetPSCVoltage(3)
    sc_i = olxapi.GetSCCurrent(3)
    iso_olx, _, tc_olx, events_olx = olxapi.DoSteppedEvent(2, 85.0, olxapi.FLT_1LG_A)
    print(f"    OlxAPI Bus 3 Pre-Fault V = {psc_v['v_mag_pu']:.4f} pu | Post-Fault Branch Ia = {sc_i['ia_amps']:.1f} A | POTT Clear = {tc_olx:.3f} s ({len(events_olx)} events)")
    assert iso_olx and tc_olx < 0.10
    olxapi.CloseOlxAPI()

    print("ALL PYVALE & OLXAPI PYTHON AUTOMATION TESTS PASSED SUCCESSFULLY!")


if __name__ == "__main__":
    main()
