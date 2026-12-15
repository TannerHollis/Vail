"""Writes vale/equipment.py: one typed class per kind of equipment, from the C++ field lists.

Run after changing a field list in src/io/study_fields.hpp and building, with the folder the module was built in:

    python python/tools/generate_equipment.py build/Release/python/vale

The Python tests fail when equipment.py is out of date or a field has no description here.
"""

from __future__ import annotations

import importlib.util
import sys
from pathlib import Path
from typing import Any

# Fields that are handled by hand, or only matter inside the file.
HIDDEN = {"id", "has_pos", "where", "line_id", "percent"}

# Fields that hold another item's number. Python shows the item itself: {field: (Python name, kind, may be nothing)}
LINKS = {
    "bus_id": ("bus", "bus", False),
    "bus_from": ("bus_from", "bus", False),
    "bus_to": ("bus_to", "bus", False),
    "bus_primary": ("bus_primary", "bus", False),
    "bus_secondary": ("bus_secondary", "bus", False),
    "bus_tertiary": ("bus_tertiary", "bus", False),
    "controlled_bus": ("controlled_bus", "bus", True),
    "substation_id": ("substation", "substation", True),
    "line1_id": ("line1", "line", False),
    "line2_id": ("line2", "line", False),
}

# Properties written by hand in _base.py, with the types their add() takes. "at" stands for several stored fields.
BY_HAND = {
    "outages": "Iterable[Equipment]",
    "at": "Bus | LinePoint | int | str",
    "type": "FaultType",
}

COMMON = {
    "name": "Name shown on the diagram.",
    "ckt": "Circuit number, which tells parallel branches apart.",
    "in_service": "False takes it out of service without deleting it.",
    "graphic": "How it is drawn on the diagram.",
    "bus_id": "Bus it is connected to.",
}

PU = "per unit on the system MVA base"

# kind: (class, collection class, what it is, values needed to add one, {field: description})
KINDS = {
    "bus": ("Bus", "Buses", "A bus.", ["base_kv"], {
        "base_kv": "Nominal line-to-line voltage, kV.",
        "type": "How the power flow treats it: load (PQ), voltage-controlled (PV), swing (Slack) or disconnected (Isolated).",
        "area": "Area number.",
        "zone": "Zone number.",
        "substation_id": "Substation it belongs to, or None.",
        "v_mag_pu": "Starting voltage for the power flow, per unit. Solved voltages are in the power flow's results.",
        "v_ang_deg": "Starting voltage angle for the power flow, degrees.",
        "v_min_pu": "Lowest acceptable voltage, per unit.",
        "v_max_pu": "Highest acceptable voltage, per unit.",
        "pos_x": "Horizontal position on the diagram. See also move_to().",
        "pos_y": "Vertical position on the diagram, increasing downwards. See also move_to().",
        "bar_length": "Length of the bus bar on the diagram. 0 lets Vale choose.",
        "bar_vertical": "True draws the bus bar upright.",
    }),
    "line": ("Line", "Lines", "A transmission line.", ["bus_from", "bus_to"], {
        "bus_from": "Bus at the start. Positions along the line are measured from here.",
        "bus_to": "Bus at the end.",
        "r1_pu": f"Positive-sequence resistance, {PU}. The negative sequence follows unless it was made different.",
        "x1_pu": f"Positive-sequence reactance, {PU}. The negative sequence follows unless it was made different.",
        "b1_pu": f"Positive-sequence charging, whole line, {PU}. The negative sequence follows unless it was made different.",
        "r2_pu": f"Negative-sequence resistance, {PU}.",
        "x2_pu": f"Negative-sequence reactance, {PU}.",
        "b2_pu": f"Negative-sequence charging, whole line, {PU}.",
        "r0_pu": f"Zero-sequence resistance, {PU}.",
        "x0_pu": f"Zero-sequence reactance, {PU}.",
        "b0_pu": f"Zero-sequence charging, whole line, {PU}.",
        "length_miles": "Length, miles.",
        "long_line_correction": "True corrects the impedances for a long line.",
        "rate_a_mva": "Normal rating, MVA. Loading is measured against this one.",
        "rate_b_mva": "Second rating, MVA.",
        "rate_c_mva": "Third rating, MVA.",
        "breaker_from_closed": "Breaker poles A, B and C at the start: True is closed.",
        "breaker_to_closed": "Breaker poles A, B and C at the end: True is closed.",
    }),
    "transformer": ("Transformer", "Transformers", "A two-winding transformer.", ["bus_primary", "bus_secondary"], {
        "bus_primary": "Bus on the primary side.",
        "bus_secondary": "Bus on the secondary side.",
        "r1_pu": f"Positive-sequence resistance, {PU}.",
        "x1_pu": f"Positive-sequence reactance, {PU}.",
        "r0_pu": f"Zero-sequence resistance, {PU}.",
        "x0_pu": f"Zero-sequence reactance, {PU}.",
        "g_mag_pu": f"Magnetizing conductance, {PU}.",
        "b_mag_pu": f"Magnetizing susceptance, {PU}.",
        "conn_primary": "Primary winding connection.",
        "conn_secondary": "Secondary winding connection.",
        "rg_primary_pu": f"Primary neutral grounding resistance, {PU}.",
        "xg_primary_pu": f"Primary neutral grounding reactance, {PU}.",
        "rg_secondary_pu": f"Secondary neutral grounding resistance, {PU}.",
        "xg_secondary_pu": f"Secondary neutral grounding reactance, {PU}.",
        "has_buried_tertiary_delta": "True when it has a buried delta tertiary.",
        "r0_tertiary_pu": f"Zero-sequence resistance of the buried tertiary, {PU}.",
        "x0_tertiary_pu": f"Zero-sequence reactance of the buried tertiary, {PU}.",
        "tap_primary_pu": "Primary tap, per unit of nominal.",
        "tap_secondary_pu": "Secondary tap, per unit of nominal.",
        "phase_shift_deg": "Angle by which the primary voltage leads the secondary, degrees.",
        "ultc_enabled": "True when it changes taps under load to hold a voltage.",
        "controlled_bus": "Bus whose voltage the tap changer holds, or None.",
        "v_target_pu": "Voltage the tap changer aims for, per unit.",
        "v_deadband_pu": "Deadband of the tap changer, per unit.",
        "tap_min_pu": "Lowest tap, per unit.",
        "tap_max_pu": "Highest tap, per unit.",
        "tap_step_pu": "Size of one tap step, per unit.",
        "rate_a_mva": "Normal rating, MVA. Loading is measured against this one.",
        "mva_base": "Nameplate MVA used for data entry. The impedances here stay on the system base.",
    }),
    "transformer3": ("Transformer3", "Transformers3", "A three-winding transformer, as three impedances meeting at a star point.",
                     ["bus_primary", "bus_secondary", "bus_tertiary"], {
        "bus_primary": "Bus on the primary side.",
        "bus_secondary": "Bus on the secondary side.",
        "bus_tertiary": "Bus on the tertiary side.",
        "z1_p_pu": f"Positive-sequence impedance, primary to star point, {PU}.",
        "z1_s_pu": f"Positive-sequence impedance, secondary to star point, {PU}.",
        "z1_t_pu": f"Positive-sequence impedance, tertiary to star point, {PU}.",
        "z0_p_pu": f"Zero-sequence impedance, primary to star point, {PU}.",
        "z0_s_pu": f"Zero-sequence impedance, secondary to star point, {PU}.",
        "z0_t_pu": f"Zero-sequence impedance, tertiary to star point, {PU}.",
        "conn_primary": "Primary winding connection.",
        "conn_secondary": "Secondary winding connection.",
        "conn_tertiary": "Tertiary winding connection.",
        "zg_primary_pu": f"Primary neutral grounding impedance, {PU}.",
        "zg_secondary_pu": f"Secondary neutral grounding impedance, {PU}.",
        "zg_tertiary_pu": f"Tertiary neutral grounding impedance, {PU}.",
        "tap_primary_pu": "Primary tap, per unit of nominal.",
        "tap_secondary_pu": "Secondary tap, per unit of nominal.",
        "tap_tertiary_pu": "Tertiary tap, per unit of nominal.",
    }),
    "generator": ("Generator", "Generators", "A synchronous generator.", ["bus_id"], {
        "p_mw": "Real power output, MW.",
        "q_mvar": "Reactive power output, Mvar. Used where the bus does not hold its voltage.",
        "q_min_mvar": "Lowest reactive power, Mvar.",
        "q_max_mvar": "Highest reactive power, Mvar.",
        "v_set_pu": "Voltage it holds at its bus, per unit.",
        "mva_base": "Nameplate MVA used for data entry. The impedances here stay on the system base.",
        "ra_pu": f"Armature resistance, {PU}.",
        "xd_sub_pu": f"Subtransient reactance, {PU}. Fault studies use this one.",
        "xd_tran_pu": f"Transient reactance, {PU}.",
        "xd_sync_pu": f"Synchronous reactance, {PU}.",
        "r2_pu": f"Negative-sequence resistance, {PU}.",
        "x2_pu": f"Negative-sequence reactance, {PU}.",
        "r0_pu": f"Zero-sequence resistance, {PU}.",
        "x0_pu": f"Zero-sequence reactance, {PU}.",
        "rn_pu": f"Neutral grounding resistance, {PU}.",
        "xn_pu": f"Neutral grounding reactance, {PU}.",
        "grounded": "True when the neutral is grounded.",
    }),
    "inverter": ("Inverter", "Inverters", "An inverter-based source: wind, solar or battery.", ["bus_id"], {
        "p_mw": "Real power output, MW.",
        "q_mvar": "Reactive power output, Mvar. Used where the bus does not hold its voltage.",
        "v_set_pu": "Voltage it holds at its bus, per unit.",
        "q_min_mvar": "Lowest reactive power, Mvar.",
        "q_max_mvar": "Highest reactive power, Mvar.",
        "mva_rating": "Rating, MVA.",
        "i_max_pu": "Largest current during a fault, per unit of its own rating.",
        "k_v1": "Positive-sequence reactive current added per unit of voltage drop.",
        "k_v2": "Negative-sequence current per unit of negative-sequence voltage.",
        "inject_negative_sequence": "True when it supplies negative-sequence current during a fault.",
        "reactive_priority": "True gives reactive current priority at the current limit; False gives it to real current.",
    }),
    "load": ("Load", "Loads", "A load.", ["bus_id"], {
        "p_mw": "Real power, MW.",
        "q_mvar": "Reactive power, Mvar.",
        "zip_z_frac": "Share that behaves as a constant impedance, 0 to 1.",
        "zip_i_frac": "Share that behaves as a constant current, 0 to 1.",
        "zip_p_frac": "Share that behaves as constant power, 0 to 1.",
        "include_in_short_circuit": "True includes it in fault studies.",
        "grounded_wye": "True when it is connected in grounded wye.",
    }),
    "shunt": ("Shunt", "Shunts", "A shunt capacitor or reactor.", ["bus_id"], {
        "g_mw": "Real power at nominal voltage, MW.",
        "b_mvar": "Reactive power supplied at nominal voltage, Mvar. Positive is a capacitor, negative a reactor.",
        "grounded_wye": "True when it is connected in grounded wye.",
    }),
    "mutual": ("MutualCoupling", "MutualCouplings", "Zero-sequence mutual coupling between two lines.", ["line1_id", "line2_id"], {
        "line1_id": "First line.",
        "line2_id": "Second line.",
        "from_pct_1": "Where the coupled section starts on the first line, percent. Stored only: faults are solved as if the whole line were coupled.",
        "to_pct_1": "Where the coupled section ends on the first line, percent. Stored only: faults are solved as if the whole line were coupled.",
        "from_pct_2": "Where the coupled section starts on the second line, percent. Stored only: faults are solved as if the whole line were coupled.",
        "to_pct_2": "Where the coupled section ends on the second line, percent. Stored only: faults are solved as if the whole line were coupled.",
        "rm0_pu": f"Zero-sequence mutual resistance of the whole section, {PU}.",
        "xm0_pu": f"Zero-sequence mutual reactance of the whole section, {PU}.",
    }),
    "substation": ("Substation", "Substations", "A named group of buses at one place.", [], {
        "latitude": "Latitude, degrees.",
        "longitude": "Longitude, degrees.",
    }),
    "power_flow_case": ("PowerFlowCase", "PowerFlowCases", "A power flow case: named conditions, saved with the study.", ["name"], {
        "name": "Name of the case.",
        "load_scale": "Multiplies every load.",
        "generation_scale": "Multiplies the real power of every generator and inverter.",
        "outages": "",
        "method": "How it is solved.",
        "flat_start": "True starts from 1.0 per unit instead of the voltages stored in the study.",
        "max_iterations": "Steps to try before giving up.",
        "tolerance_pu": "Largest power mismatch accepted, per unit.",
        "q_limits": "True keeps generators within their reactive limits.",
        "tap_changers": "True lets transformers with tap control change taps.",
    }),
    "fault_case": ("FaultCase", "FaultCases", "A fault case: named conditions, saved with the study.", ["name", "at"], {
        "name": "Name of the case.",
        "at": "",
        "type": "",
        "r_ohm": "Fault resistance, ohms.",
        "x_ohm": "Fault reactance, ohms.",
        "outages": "",
        "from_power_flow": "True starts from solved voltages instead of 1.0 per unit everywhere. The scales only matter then.",
        "load_scale": "Multiplies every load.",
        "generation_scale": "Multiplies the real power of every generator and inverter.",
        "inverters": "False leaves out inverter-based sources.",
    }),
}

HEADER = '''"""The kinds of equipment in a study. Generated by python/tools/generate_equipment.py: change that, not this file."""

from __future__ import annotations

from typing import Iterable, Literal

from ._base import BusBase, Collection, Equipment, FaultCaseBase, FaultType, LineBase, LinePoint, Method, PowerFlowCaseBase

BusType = Literal["PQ", "PV", "Slack", "Isolated"]
Connection = Literal["wye-grounded", "wye", "delta-lagging", "delta-leading", "auto"]
'''
ENUMS = {("PQ", "PV", "Slack", "Isolated"): "BusType",
         ("wye-grounded", "wye", "delta-lagging", "delta-leading", "auto"): "Connection",
         ("newton", "fast decoupled", "dc"): "Method"}
BASES = {"bus": "BusBase", "line": "LineBase", "power_flow_case": "PowerFlowCaseBase", "fault_case": "FaultCaseBase"}


def hint(field: str, kind: str, allowed: list[str], setting: bool, case: bool = False) -> str:
    """The type of a field when read, or the types accepted when setting it."""
    if case and field in BY_HAND:
        return BY_HAND[field]
    if field in LINKS:
        _, target, optional = LINKS[field]
        name = KINDS[target][0]
        return name + (" | int | str" if setting else "") + (" | None" if optional else "")
    return ENUMS[tuple(allowed)] if kind == "enum" else kind


def generate(schema: dict[str, Any]) -> str:
    out = [HEADER]
    if set(schema) != set(KINDS):
        raise SystemExit(f"The kinds here and in C++ differ: {set(schema) ^ set(KINDS)}")
    for kind, (cls, collection, about, required, docs) in KINDS.items():
        rows = {name: (type_, allowed) for name, type_, _, allowed in schema[kind]}
        docs = {**{k: v for k, v in COMMON.items() if k in rows}, **docs}
        case = kind.endswith("_case")
        if kind == "fault_case":
            rows = {**{k: v for k, v in rows.items() if k != "bus_id"}, "at": ("dict", [])}
            docs.pop("bus_id", None)
        visible = [f for f in (docs if case else rows) if f not in HIDDEN]
        if case and set(docs) != {f for f in rows if f not in HIDDEN}:
            raise SystemExit(f"{kind}: descriptions do not match the fields: {sorted(set(docs) ^ set(rows))}")
        if set(visible) != set(docs):
            raise SystemExit(f"{kind}: descriptions do not match the fields: {sorted(set(visible) ^ set(docs))}")
        names = {f: LINKS[f][0] if f in LINKS else f for f in visible}

        out.append(f'\n\nclass {cls}({BASES.get(kind, "Equipment")}):\n    """{about}"""\n\n    __slots__ = ()\n    kind = "{kind}"\n')
        out.append(f"    _fields = {tuple(names.values())!r}\n")
        for field in visible:
            if case and field in BY_HAND:
                continue
            type_, allowed = rows[field]
            name = names[field]
            reading = hint(field, type_, allowed, False)
            setting = hint(field, type_, allowed, True)
            get = f'self._link("{field}", "{LINKS[field][1]}")' if field in LINKS else f'self._get("{field}")'
            value = f'self.study._number("{LINKS[field][1]}", value)' if field in LINKS else "value"
            out.append(f'''
    @property
    def {name}(self) -> {reading}:
        """{docs[field]}"""
        return {get}

    @{name}.setter
    def {name}(self, value: {setting}) -> None:
        self._set("{field}", {value})
''')

        first = "".join(f", {names[f]}: {hint(f, *rows[f], True, case)}" for f in required)
        rest = [f for f in visible if f not in required]
        options = ["id: int | None = None"]
        for f in rest:
            type_ = hint(f, *rows[f], True, case)
            options.append(f"{names[f]}: {type_ if type_.endswith('None') else type_ + ' | None'} = None")
        signature = f"self{first}, *,\n            " + ",\n            ".join(options)
        values = ", ".join(f'"{names[f]}": {names[f]}' for f in required + rest)
        article = "an" if cls[0] in "AEIOU" else "a"
        what = about.split(".")[0].split(":")[0].split(",")[0]
        links = {names[f]: (f, LINKS[f][1]) for f in visible if f in LINKS}
        out.append(f'''

class {collection}(Collection[{cls}]):
    """Every {what[0].lower() + what[1:] if what[0:2] not in ("A ", "An") else what.split(" ", 1)[1]} in a study."""

    __slots__ = ()
    _type = {cls}
    _links = {links!r}

    def add({signature}) -> {cls}:
        """Add {article} {cls} and return it. Anything left out keeps its usual starting value."""
        return self._add({{"id": id, {values}}})
''')
    return "".join(out)


TARGET = Path(__file__).parents[1] / "vale" / "equipment.py"

if __name__ == "__main__":
    if len(sys.argv) != 2:
        raise SystemExit(__doc__)
    # Loaded by path: the package itself cannot be imported while equipment.py is missing or out of date.
    built = next(Path(sys.argv[1]).glob("_core.*[dos]"))
    spec = importlib.util.spec_from_file_location("vale._core", built)
    assert spec and spec.loader
    core = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(core)
    TARGET.write_text(generate(core.schema()), encoding="utf-8", newline="\n")
    print(f"Wrote {TARGET}")
