"""Chapter 14: study files. Changes the text of a file by hand, and shows what the reader does with it."""

import json
import tempfile
from pathlib import Path

import vail


def attempt(what: str, text: str) -> None:
    try:
        vail.from_text(text)
        print(f"{what}: opens")
    except vail.StudyError as error:
        print(f"{what}:\n  {error}")


# The smallest useful file: every key that is missing takes its default.
small = """{"format": "vail-study", "version": 6,
  "buses": [{"id": 1, "name": "A", "type": 2}, {"id": 2, "name": "B"}],
  "lines": [{"id": 7, "bus_from": 1, "bus_to": 2, "x1_pu": 0.1, "owner": "North"}]}"""
study = vail.from_text(small)
line = study.lines[7]
print(f"Base {study.base_mva:g} MVA, bus B {study.buses['B'].base_kv:g} kV, line {line.length_miles:g} miles, {line.rate_a_mva:g} MVA")
path = Path(tempfile.mkdtemp()) / "small.json"
study.save(path)
print(f"The key \"owner\" is still there after saving: {'owner' in path.read_text()}\n")

attempt("A bus that does not exist", small.replace('"bus_to": 2', '"bus_to": 9'))
attempt("Text in place of a number", small.replace("0.1", '"0.1"'))
attempt("A missing comma", small.replace('"version": 6,\n ', '"version": 6\n '))
attempt("The same number twice", small.replace('"id": 2, "name": "B"', '"id": 1, "name": "B"'))
attempt("A bus type that does not exist", small.replace('"type": 2', '"type": 9'))
attempt("Saved by a later version", small.replace('"version": 6', '"version": 7'))
attempt("Another kind of file", json.dumps({"format": "other"}))

# A version 2 file: one set of ratios for the whole relay, and the place of the relay in two keys.
old = small.replace('"version": 6', '"version": 2').rstrip("}") + """,
  "relay_groups": [{"id": 1, "name": "R", "branch_id": 7, "at_from_terminal": false,
    "transformers": {"ct_primary_amps": 1200, "ct_secondary_amps": 5},
    "oc_elements": [{"id": "51P"}, {"id": "51N"}]}]}"""
relay = vail.from_text(old).relays["R"]
print(f"\nVersion 2 relay: {relay.branch}, {relay.end} end, CT "
      + ", ".join(f"{e.name} {e.ct_primary_amps:g}:{e.ct_secondary_amps:g}" for e in relay.overcurrent))
