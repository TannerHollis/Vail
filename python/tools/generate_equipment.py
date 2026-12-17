"""Writes vail/equipment.py: one typed class per kind of equipment, from the C++ field lists.

Run after changing a field list in src/io/study_fields.hpp and building, with the folder the module was built in:

    python python/tools/generate_equipment.py build/Release/python/vail

The Python tests fail when equipment.py is out of date or a field has no description here.
"""

from __future__ import annotations

import importlib.util
import re
import sys
from pathlib import Path
from typing import Any

# Fields that are handled by hand, or only matter inside the file.
HIDDEN = {"id", "has_pos", "where", "line_id", "percent", "pilot_scheme",
          "oc_elements", "distance_zones", "diff_elements", "devices", "settings", "accepted", "pair_id", "custom", "fixed", "check_primary", "check_backup"}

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
    "remote_relay_group_id": ("remote_relay", "relay", True),
    "second_remote_relay_group_id": ("second_remote_relay", "relay", True),
    "polarizing_relay_group_id": ("polarizing_relay", "relay", True),
    "mutual_parallel_line_id": ("parallel_line", "line", True),
    "study_id": ("case_study", "case_study", False),
}

# Properties written by hand in _base.py, with the types their add() takes. Most of them are stored otherwise.
BY_HAND = {
    "outages": "Iterable[Equipment]",
    "restored": "Iterable[Equipment]",
    "changes": "Changes",
    "pair": "Pair",
    "terminals": "Iterable[Equipment | Terminal | tuple[Equipment, str]]",
    "at": "Bus | LinePoint | int | str",
    "type": "FaultType",
    "branch": "Line | Transformer | Transformer3 | GroundingBank | str",
    "end": "End",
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
        "bar_length": "Length of the bus bar on the diagram. 0 lets Vail choose.",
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
        "max_load_mva": "The most load that relays have to let through, MVA at rated voltage. 0 means it has not been entered yet.",
        "max_load_angle_deg": "Largest angle between voltage and current at that load, leading or lagging, degrees.",
        "max_load_v_pu": "Lowest voltage at that load, per unit.",
        "conductor_metal": "Metal that carries the current. Use aluminum for a conductor with a steel core.",
        "conductor_kcmil": "Size of one conductor, kcmil, without any steel. 0 means it has not been entered yet.",
        "conductors_per_phase": "Number of conductors in each phase.",
        "conductor_start_c": "Temperature of the conductor before a fault, degrees Celsius.",
        "conductor_limit_c": "Highest temperature allowed during a fault, degrees Celsius.",
        "breaker_from_closed": "Breaker poles A, B and C at the start: True is closed. All three have to be the same.",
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
        "rg_primary_pu": f"Primary neutral grounding resistance, {PU}. For an autotransformer, that of the one neutral.",
        "xg_primary_pu": f"Primary neutral grounding reactance, {PU}.",
        "rg_secondary_pu": f"Secondary neutral grounding resistance, {PU}.",
        "xg_secondary_pu": f"Secondary neutral grounding reactance, {PU}.",
        "has_buried_tertiary_delta": "True when it has a buried delta tertiary.",
        "r0_tertiary_pu": f"Zero-sequence resistance of the buried tertiary, {PU}.",
        "x0_tertiary_pu": f"Zero-sequence reactance of the buried tertiary, {PU}.",
        "tap_primary_pu": "Primary tap, per unit of nominal.",
        "tap_secondary_pu": "Secondary tap, per unit of nominal.",
        "phase_shift_deg": "Angle by which the primary voltage leads the secondary, degrees, on top of the shift that the winding connections cause.",
        "ultc_enabled": "True when it changes taps under load to hold a voltage.",
        "controlled_bus": "Bus whose voltage the tap changer holds, or None.",
        "v_target_pu": "Voltage the tap changer aims for, per unit.",
        "v_deadband_pu": "Deadband of the tap changer, per unit.",
        "tap_min_pu": "Lowest tap, per unit.",
        "tap_max_pu": "Highest tap, per unit.",
        "tap_step_pu": "Size of one tap step, per unit.",
        "self_cooled_mva": "Three-phase rating at the lowest cooling stage, MVA, for the damage curve. 0 means it has not been entered yet.",
        "frequent_faults": "True when through faults are frequent, so that mechanical damage counts from 0.5 to 30 MVA.",
        "rate_a_mva": "Normal rating, MVA. Loading is measured against this one.",
        "mva_base": "Nameplate MVA used for data entry. The impedances here stay on the system base.",
        "breaker_primary_closed": "False when its breaker on the primary side is open. The other side keeps it energized.",
        "breaker_secondary_closed": "False when its breaker on the secondary side is open.",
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
        "zg_primary_pu": f"Primary neutral grounding impedance, {PU}. For an autotransformer, that of the one neutral.",
        "zg_secondary_pu": f"Secondary neutral grounding impedance, {PU}.",
        "zg_tertiary_pu": f"Tertiary neutral grounding impedance, {PU}.",
        "tap_primary_pu": "Primary tap, per unit of nominal.",
        "tap_secondary_pu": "Secondary tap, per unit of nominal.",
        "tap_tertiary_pu": "Tertiary tap, per unit of nominal.",
        "breaker_primary_closed": "False when its breaker on the primary side is open.",
        "breaker_secondary_closed": "False when its breaker on the secondary side is open.",
        "breaker_tertiary_closed": "False when its breaker on the tertiary side is open.",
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
        "low_voltage_mode": "What it does when a close fault leaves almost no voltage: 'hold angle' keeps the angle of before the fault, 'follow voltage' uses the angle of what is left, 'cease' stops its current below cease_below_pu.",
        "cease_below_pu": "For 'cease': the positive-sequence voltage below which it supplies nothing, per unit, judged without the current of any inverter.",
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
    "grounding_bank": ("GroundingBank", "GroundingBanks", "A grounding bank: a zigzag or other transformer that only gives ground current a way back.",
                       ["bus_id", "x0_pu"], {
        "r0_pu": f"Zero-sequence resistance, {PU}.",
        "x0_pu": f"Zero-sequence reactance, {PU}.",
        "rn_pu": f"Resistance between its neutral and ground, {PU}.",
        "xn_pu": f"Reactance between its neutral and ground, {PU}.",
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
        "restored": "",
        "changes": "",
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
        "restored": "",
        "changes": "",
        "from_power_flow": "True starts from solved voltages instead of 1.0 per unit everywhere. The scales only matter then.",
        "load_scale": "Multiplies every load.",
        "generation_scale": "Multiplies the real power of every generator and inverter.",
        "inverters": "False leaves out inverter-based sources.",
    }),
    "case_study": ("CaseStudy", "CaseStudies", "A coordination study of some terminals, or a power flow study with its contingencies, saved with the model.", ["name"], {
        "name": "Name of the study.",
        "type": "'coordination' shows the relay pairs of its terminals, 'power flow' solves contingencies. It cannot be changed later.",
        "terminals": "",
        "notes": "Notes.",
        "method": "How its power flows are solved.",
        "flat_start": "True starts from 1.0 per unit instead of the voltages stored in the study.",
        "max_iterations": "Steps to try before giving up.",
        "tolerance_pu": "Largest power mismatch accepted, per unit.",
        "q_limits": "True keeps generators within their reactive limits.",
        "tap_changers": "True lets transformers with tap control change taps.",
    }),
    "contingency": ("Contingency", "Contingencies", "A contingency in a power flow study: what differs from the base model.", ["study_id", "name"], {
        "study_id": "The power flow study it is in.",
        "name": "Name of the contingency.",
        "load_scale": "Multiplies every load.",
        "generation_scale": "Multiplies the real power of every generator and inverter.",
        "outages": "",
        "restored": "",
        "changes": "",
        "notes": "Notes.",
    }),
    "pair_case": ("PairCase", "PairCases", "A case of a coordination pair: the worst one found for a type of fault, or your own.", ["pair", "name", "at"], {
        "pair": "",
        "name": "Name of the case. A worst case is named after its outage.",
        "at": "",
        "type": "",
        "r_ohm": "Fault resistance, ohms.",
        "x_ohm": "Fault reactance, ohms.",
        "outages": "",
        "restored": "",
        "changes": "",
        "from_power_flow": "True starts from solved voltages instead of 1.0 per unit everywhere. The scales only matter then.",
        "load_scale": "Multiplies every load.",
        "generation_scale": "Multiplies the real power of every generator and inverter.",
        "inverters": "False leaves out inverter-based sources.",
        "notes": "Notes.",
    }),
    "relay": ("Relay", "Relays", "The relay group at one breaker or neutral: the protection at one end of a line or transformer.", ["branch", "end"], {
        "name": "Name of the relay.",
        "branch": "",
        "end": "",
        "breaker_interrupt_time_sec": "Time its breaker takes to open, seconds.",
        "in_service": "False takes it out of service without deleting it.",
    }),
}

RATIOS = {
    "ct_primary_amps": "Primary current of its CT ratio, amps. 0 means it has not been entered yet.",
    "ct_secondary_amps": "Secondary current of its CT ratio, amps.",
    "vt_primary_kv_ll": "Primary voltage of its VT ratio, kV between phases.",
    "vt_secondary_v_ll": "Secondary voltage of its VT ratio, volts between phases.",
}

# Parts of a relay: {field that holds them: (class, collection class, what it is, {field: description})}
PARTS = {
    "pilot_scheme": ("PilotScheme", None, "How a relay works together with the one at the other end of its line.", {
        "scheme_type": "The scheme, or 'none'.",
        "remote_relay_group_id": "Relay at the other end, or None.",
        "channel_delay_sec": "Time a signal takes to arrive, seconds.",
        "dcb_coord_delay_sec": "Time a DCB scheme waits for a blocking signal, seconds.",
        "pott_echo_enabled": "True sends a permissive signal back while the breaker at the other end is open.",
        "breaker_failure_enabled": "True when breaker failure protection is in use. Stored only: fault results do not include it.",
        "breaker_failure_delay_sec": "Breaker failure delay, seconds.",
        "custom_trip_equation": "A trip equation of your own, such as 'Z1P OR (Z2G AND RX_PERM)'.",
    }),
    "devices": ("RelayDevice", "RelayDevices", "One of the relays at a breaker: what it is, for the records, and whether it is in service.", {
        "role": "What it is for, such as 'Primary' or 'Backup'. Any text.",
        "manufacturer": "Manufacturer.",
        "model": "Model.",
        "serial_number": "Serial number.",
        "firmware": "Firmware version.",
        "settings_date": "When its settings were issued. Any text.",
        "notes": "Notes.",
        "in_service": "False takes this relay out of service, and leaves the others at the breaker in.",
    }),
    "oc_elements": ("OvercurrentElement", "OvercurrentElements", "An overcurrent element: a curve, an instantaneous setting, or both.", {
        **RATIOS,
        "quantity": "What it measures: the highest phase current, 3I0, 3I2 or I1.",
        "curve": "The time-current curve. U1 to U5 and C1 to C5 are the US and IEC curves by their usual relay names.",
        "pickup_sec_amps": "Pickup, secondary amps. 0 means it has not been entered yet.",
        "time_dial": "Time dial, or the delay in seconds for definite time.",
        "min_definite_time_sec": "The curve never operates faster than this, seconds.",
        "inst_enabled": "True when the instantaneous setting is in use.",
        "inst_pickup_sec_amps": "Instantaneous pickup, secondary amps.",
        "inst_delay_sec": "Delay of the instantaneous setting, seconds.",
        "direction": "Forward is into the branch.",
        "polarization": "What its direction is compared with. With 'dual', ground current is compared with that in the neutral of polarizing_relay, and with V0 while the neutral has none.",
        "polarizing_relay_group_id": "For 'dual': a relay in a neutral, whose current shows the direction, or None for V0 alone.",
        "mta_deg": "Maximum torque angle, degrees.",
        "custom_a": "A in time = dial x (A / (M^P - 1) + B) + C, for the 'equation' curve.",
        "custom_b": "B in the equation.",
        "custom_p": "P in the equation.",
        "custom_c": "C in the equation.",
        "tabular_points": "Points of the 'table' curve: (multiple of pickup, seconds).",
        "enabled": "False leaves it out without deleting it.",
        "enabled_by": "Name of the zone or overcurrent element of the same relay that enables it, or '' for none. It only operates while that one picks up.",
        "trips": "False for an element that picks up without tripping: to enable others, for a pilot scheme or for the trip equation.",
        "pilot_role": "What it does in the pilot scheme. 'automatic' takes zone 1 as underreaching, zone 2 as overreaching and anything that looks in reverse as blocking.",
    }),
    "distance_zones": ("DistanceZone", "DistanceZones", "A distance zone.", {
        **RATIOS,
        "zone_number": "Number of the zone.",
        "loop_type": "Whether it protects against phase or ground faults.",
        "shape": "Shape on the R-X plane.",
        "direction": "Forward is into the branch.",
        "reach_ohms": "Reach, ohms. 0 means it has not been entered yet.",
        "min_current_pct": "Least current in the faulted phases, percent of the CT rating. With less, the zone does not trip.",
        "line_angle_deg": "Angle of the reach, degrees.",
        "reverse_offset_ohms": "Reach behind the relay, ohms. Only for a circle with the direction 'both'.",
        "delay_sec": "Delay, seconds.",
        "in_primary_ohms": "True when the ohms of this zone are primary. Setting it leaves the numbers alone; see convert_ohms().",
        "memory_polarization_factor": "Share of pre-fault voltage in the polarizing voltage, 0 to 1.",
        "quad_r_right_ohms": "Reach to the right of a quadrilateral, ohms.",
        "quad_r_left_ohms": "Reach to the left of a quadrilateral, ohms.",
        "quad_tilt_deg": "Tilt of the top of a quadrilateral, degrees.",
        "k0_factor": "Zero-sequence compensation, (Z0 - Z1) / 3 Z1.",
        "k0m_factor": "Compensation for the parallel line, Z0M / 3 Z1.",
        "mutual_parallel_line_id": "Parallel line whose ground current is compensated, or None.",
        "load_encroachment_enabled": "True blocks the zone for load, in the way that load_blocking says.",
        "load_blocking": "What blocks it: an 'area' from min_load_impedance_ohms outwards, up to max_load_angle_deg, or everything outside two 'blinders'.",
        "blinder_right_ohms": "Where the right blinder crosses the R axis, ohms. 0 leaves this side open.",
        "blinder_left_ohms": "Where the left blinder crosses the R axis, ohms to the left of the origin. 0 leaves this side open.",
        "blinder_angle_deg": "Angle of both blinders, degrees. 0 makes them parallel to the reach.",
        "min_load_impedance_ohms": "For an area: impedance above which it can be load, ohms.",
        "max_load_angle_deg": "For an area: largest angle that can be load, degrees.",
        "enabled": "False leaves it out without deleting it.",
        "enabled_by": "Name of the zone or overcurrent element of the same relay that enables it, or '' for none. It only operates while that one picks up.",
        "trips": "False for an element that picks up without tripping: to enable others, for a pilot scheme or for the trip equation.",
        "pilot_role": "What it does in the pilot scheme. 'automatic' takes zone 1 as underreaching, zone 2 as overreaching and anything that looks in reverse as blocking.",
    }),
    "diff_elements": ("DifferentialElement", "DifferentialElements", "A differential element.", {
        **RATIOS,
        "is_alpha_plane": "True restrains by the ratio of the two currents, False by percentage slopes.",
        "remote_relay_group_id": "Relay at the other end, or None.",
        "second_remote_relay_group_id": "Relay at the third side, or None. Only for a transformer with three windings.",
        "pickup_diff_sec_amps": "Pickup, secondary amps. 0 means it has not been entered yet.",
        "alpha_restraint_ratio": "Largest ratio of the two currents that restrains.",
        "alpha_restraint_angle_deg": "Width of the sector around 180 degrees that restrains in the alpha plane, degrees.",
        "slope1_pct": "First slope, percent.",
        "slope2_pct": "Second slope, percent.",
        "slope_breakpoint_sec_amps": "Restraint current where the second slope starts, secondary amps.",
        "delay_sec": "Delay, seconds.",
        "enabled": "False leaves it out without deleting it.",
    }),
}

HEADER = '''"""The kinds of equipment in a study. Generated by python/tools/generate_equipment.py: change that, not this file."""

from __future__ import annotations

from typing import TYPE_CHECKING, Iterable, Literal

from ._base import (BranchBase, BusBase, CaseStudyBase, Changes, Collection, ContingencyBase, DeviceBase, DifferentialBase,
                    DistanceZoneBase, Elements, End, Equipment, FaultCaseBase, FaultType, LineBase, LinePoint, Method, OvercurrentBase,
                    PairCaseBase, PowerFlowCaseBase, RelayBase, RelayPart)

if TYPE_CHECKING:
    from ._pairs import Pair, Terminal

BusType = Literal["PQ", "PV", "Slack", "Isolated"]
Connection = Literal["wye-grounded", "wye", "delta-lagging", "delta-leading", "auto"]
Metal = Literal["aluminum", "copper"]
Curve = Literal["U1", "U2", "U3", "U4", "U5", "C1", "C2", "C3", "C4", "C5", "IEEE moderately inverse", "IEEE very inverse",
                "IEEE extremely inverse", "CO2", "CO8", "CO9", "definite time", "table", "equation", "fast fuse", "slow fuse", "CO8 (older study)"]
Quantity = Literal["phase", "3I0", "3I2", "I1"]
Direction = Literal["both", "forward", "reverse"]
Polarization = Literal["quadrature", "V0", "V2", "dual"]
Loop = Literal["phase", "ground"]
Shape = Literal["mho", "quadrilateral"]
LoadBlocking = Literal["area", "blinders"]
Scheme = Literal["none", "PUTT", "POTT", "DCB", "DCUB"]
PilotRole = Literal["automatic", "none", "underreaching", "overreaching", "blocking"]
LowVoltageMode = Literal["hold angle", "follow voltage", "cease"]
StudyType = Literal["coordination", "power flow"]
'''
# {the values: the name above that stands for them}
ENUMS = {frozenset(re.findall(r'"([^"]*)"', values)): name for name, values in re.findall(r"^(\w+) = Literal\[(.*?)\]$", HEADER, re.M | re.S)}
ENUMS[frozenset(("newton", "fast decoupled", "dc"))] = "Method"
BASES = {"bus": "BusBase", "line": "LineBase", "transformer": "BranchBase", "power_flow_case": "PowerFlowCaseBase", "fault_case": "FaultCaseBase",
         "case_study": "CaseStudyBase", "contingency": "ContingencyBase", "pair_case": "PairCaseBase",
         "relay": "RelayBase", "pilot_scheme": "RelayPart", "oc_elements": "OvercurrentBase", "distance_zones": "DistanceZoneBase",
         "diff_elements": "DifferentialBase", "devices": "DeviceBase"}


def hint(field: str, kind: str, allowed: list[str], setting: bool, by_hand: dict[str, str] = {}) -> str:
    """The type of a field when read, or the types accepted when setting it."""
    if field in by_hand:
        return by_hand[field]
    if field == "enabled_by" and setting:
        return "OvercurrentBase | DistanceZoneBase | str | None"
    if field in LINKS:
        _, target, optional = LINKS[field]
        name = KINDS[target][0]
        return name + (" | int | str" if setting else "") + (" | None" if optional else "")
    return ENUMS[frozenset(allowed)] if kind == "enum" else kind


def prop(name: str, reading: str, setting: str, about: str, get: str, put: str) -> str:
    return f'''
    @property
    def {name}(self) -> {reading}:
        """{about}"""
        return {get}

    @{name}.setter
    def {name}(self, value: {setting}) -> None:
        {put}
'''


def options_of(fields: list[str], rows: dict[str, Any], names: dict[str, str], by_hand: dict[str, str] = {}) -> list[str]:
    """Parameters of add() that may be left out."""
    out = []
    for f in fields:
        type_ = hint(f, *rows[f], True, by_hand)
        out.append(f"{names[f]}: {type_ if type_.endswith('None') else type_ + ' | None'} = None")
    return out


def generate_parts(schema: dict[str, Any]) -> list[str]:
    out = []
    for where, (cls, collection, about, docs) in PARTS.items():
        rows = {name: (type_, allowed) for name, type_, _, allowed in schema["relay." + where]}
        visible = [f for f in rows if f != "id"]
        if set(visible) != set(docs):
            raise SystemExit(f"{where}: descriptions do not match the fields: {sorted(set(visible) ^ set(docs))}")
        names = {f: LINKS[f][0] if f in LINKS else f for f in visible}
        fields = (("name",) if collection else ()) + tuple(names.values())
        out.append(f'\n\nclass {cls}({BASES[where]}):\n    """{about}"""\n\n    __slots__ = ()\n    _where = "{where}"\n    _fields = {fields!r}\n')
        for f in visible:
            link = LINKS[f][1] if f in LINKS else None
            out.append(prop(names[f], hint(f, *rows[f], False), hint(f, *rows[f], True), docs[f],
                            f'self._link("{f}", "{link}")' if link else f'self._get("{f}")',
                            f'self._set("{f}", self._number("{link}", value))' if link else f'self._set("{f}", value)'))
        if collection is None:
            continue
        signature = "self, name: str, *,\n            " + ",\n            ".join(options_of(visible, rows, names))
        values = ", ".join(f'"{n}": {n}' for n in names.values())
        links = {names[f]: (f, LINKS[f][1]) for f in visible if f in LINKS}
        out.append(f'''

class {collection}(Elements[{cls}]):
    """The {"relays at a breaker" if cls == "RelayDevice" else about.split(":")[0].split(" ", 1)[1].rstrip(".") + "s of a relay"}, by name."""

    __slots__ = ()
    _type = {cls}
    _links = {links!r}

    def add({signature}) -> {cls}:
        """Add one and return it. Anything left out starts as it does in the window."""
        return self._add(name, {{{values}}})
''')
    return out


def generate(schema: dict[str, Any]) -> str:
    out = [HEADER]
    known = {*KINDS, *("relay." + part for part in PARTS)}
    if set(schema) != known:
        raise SystemExit(f"The kinds here and in C++ differ: {set(schema) ^ known}")
    out += generate_parts(schema)
    for kind, (cls, collection, about, required, docs) in KINDS.items():
        rows = {name: (type_, allowed) for name, type_, _, allowed in schema[kind]}
        docs = {**{k: v for k, v in COMMON.items() if k in rows}, **docs}
        case = kind in ("power_flow_case", "fault_case", "case_study", "contingency", "pair_case", "relay")  # some are written by hand
        by_hand = {k: v for k, v in BY_HAND.items() if case and not (kind == "case_study" and k == "type")}
        if "settings" in rows:
            rows["changes"] = ("dict", [])
        if kind == "pair_case":
            rows["pair"] = ("dict", [])
        if kind in ("fault_case", "pair_case"):
            rows = {**{k: v for k, v in rows.items() if k != "bus_id"}, "at": ("dict", [])}
            docs.pop("bus_id", None)
        if kind == "relay":
            rows.update(branch=("dict", []), end=("str", []))
        visible = [f for f in (docs if case else rows) if f not in HIDDEN]
        if case and set(docs) != {f for f in rows if f not in HIDDEN}:
            raise SystemExit(f"{kind}: descriptions do not match the fields: {sorted(set(docs) ^ set(rows))}")
        if set(visible) != set(docs):
            raise SystemExit(f"{kind}: descriptions do not match the fields: {sorted(set(visible) ^ set(docs))}")
        names = {f: LINKS[f][0] if f in LINKS else f for f in visible}

        out.append(f'\n\nclass {cls}({BASES.get(kind, "Equipment")}):\n    """{about}"""\n\n    __slots__ = ()\n    kind = "{kind}"\n')
        out.append(f"    _fields = {tuple(names.values())!r}\n")
        for field in visible:
            if field in by_hand:
                continue
            type_, allowed = rows[field]
            name = names[field]
            reading = hint(field, type_, allowed, False)
            setting = hint(field, type_, allowed, True)
            get = f'self._link("{field}", "{LINKS[field][1]}")' if field in LINKS else f'self._get("{field}")'
            value = f'self.study._number("{LINKS[field][1]}", value)' if field in LINKS else "value"
            put = f'self._set("{field}", {value})'
            out.append(prop(name, reading, setting, docs[field], get, put))

        first = "".join(f", {names[f]}: {hint(f, *rows[f], True, by_hand)}" for f in required)
        rest = [f for f in visible if f not in required]
        options = ["id: int | None = None", *options_of(rest, rows, names, by_hand)]
        signature = f"self{first}, *,\n            " + ",\n            ".join(options)
        values = ", ".join(f'"{names[f]}": {names[f]}' for f in required + rest)
        article = "an" if cls[0] in "AEIOU" else "a"
        what = about.split(".")[0].split(":")[0].split(",")[0]
        links = {names[f]: (f, LINKS[f][1]) for f in visible if f in LINKS}
        out.append(f'''

class {collection}(Collection[{cls}]):
    """Every {what[0].lower() + what[1:] if what[0:2] not in ("A ", "An", "Th") else what.split(" ", 1)[1]} in a study."""

    __slots__ = ()
    _type = {cls}
    _links = {links!r}

    def add({signature}) -> {cls}:
        """Add {article} {cls} and return it. Anything left out keeps its usual starting value."""
        return self._add({{"id": id, {values}}})
''')
    return "".join(out)


TARGET = Path(__file__).parents[1] / "vail" / "equipment.py"

if __name__ == "__main__":
    if len(sys.argv) != 2:
        raise SystemExit(__doc__)
    # Loaded by path: the package itself cannot be imported while equipment.py is missing or out of date.
    built = next(Path(sys.argv[1]).glob("_core.*[dos]"))
    spec = importlib.util.spec_from_file_location("vail._core", built)
    assert spec and spec.loader
    core = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(core)
    TARGET.write_text(generate(core.schema()), encoding="utf-8", newline="\n")
    print(f"Wrote {TARGET}")
