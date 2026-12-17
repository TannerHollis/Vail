"""Chapter 17: the same fault through the C API and through the vail package."""

import sys
from pathlib import Path

import vail

sys.path.append(str(Path(__file__).resolve().parents[3] / "python"))  # the folder with pyvail
import pyvail

session = pyvail.VailSession.from_benchmark_6bus()
session.solve_power_flow()
fault = session.simulate_bus_fault(3, pyvail.FaultType.LG_A)
print(f"pyvail: {fault['ia_amps']:.1f} A, X/R {fault['xr_ratio']:.2f}")

same = vail.sample("6-bus").fault(3, "1LG", from_power_flow=True)
print(f"vail:   {same.amps:.1f} A, X/R {same.x_over_r:.2f}")
