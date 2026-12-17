"""Chapter 16: one workbook with a sheet for each result."""

import tempfile
from pathlib import Path

import vail

study = vail.sample("6-bus")
flow = study.power_flow()
levels = study.sweep(study.buses, types=["3LG", "1LG"], from_power_flow=True)
table = levels.table().select("place", "type", "amps", "x_over_r")
path = Path(tempfile.mkdtemp()) / "six-bus.xlsx"
vail.to_excel(path, {
    "Voltages": flow.bus_table(),
    "Loading": flow.branch_table().sort("loading_pct", descending=True),
    "Fault levels": table,
})
print(f"{path.name}: {path.stat().st_size:,} bytes")
print(table.sort("amps", descending=True).to_text(rows=5))
