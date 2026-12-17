"""Chapter 14: study files. Follows a line and its relay through the text of a file, and compares with what Vail reports."""

import json
import math
import tempfile
from pathlib import Path

import vail

study = vail.sample("6-bus")
path = Path(tempfile.mkdtemp()) / "six-bus.json"
study.save(path)
text = path.read_text(encoding="utf-8")
data = json.loads(text)  # Python's own reader, not the one in Vail

print(f"{len(text):,} characters, {len(text.splitlines())} lines, version {data['version']}")

# Step 1: the line.
line = data["lines"][0]
print(f"\nLine {line['id']}, {line['name']}: bus {line['bus_from']} to bus {line['bus_to']}, {line['length_miles']} miles")

# Step 2: the number of a bus leads to its record, which has the base voltage.
bus = next(b for b in data["buses"] if b["id"] == line["bus_from"])
base_ohm = bus["base_kv"] ** 2 / data["base_mva"]
z = complex(line["r1_pu"], line["x1_pu"]) * base_ohm
print(f"Bus {bus['id']}, {bus['name']}: {bus['base_kv']} kV, so 1 pu is {base_ohm:.2f} ohm")
print(f"Z1 by hand: {abs(z):.4f} ohm at {math.degrees(math.atan2(z.imag, z.real)):.2f} degrees")

# Step 3: a relay names its branch by kind and number. Kind 1 is a line.
relay = next(r for r in data["relay_groups"] if r["branch"] == {"kind": 1, "id": line["id"]} and r["end"] == 0)
zone = relay["distance_zones"][0]
print(f"\nRelay {relay['id']}, {relay['name']}: {zone['id']} reaches {zone['reach_ohms']} ohm primary")
print(f"  share of the line by hand: {zone['reach_ohms'] / abs(z):.1%}")

# Step 4: a pickup is in secondary amperes. The ratio of the CT is in the same record.
element = relay["oc_elements"][0]
ratio = element["ct_primary_amps"] / element["ct_secondary_amps"]
print(f"  {element['id']}: {element['pickup_sec_amps']} A x {ratio:.0f} = {element['pickup_sec_amps'] * ratio:.0f} A primary by hand")
print(f"  {element['id']}: {study.relays[relay['id']].overcurrent[element['id']].pickup_amps:.0f} A primary from Vail")

# Step 5: what Vail reads from the file is the same study.
again = vail.open(path)
again.save(path)
print(f"\nOpened and saved again: {'the same text' if path.read_text(encoding='utf-8') == text else 'different'}")
