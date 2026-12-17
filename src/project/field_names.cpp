#include "field_names.hpp"

namespace vail::project {

namespace {

using enum Show;
using Words = std::vector<const char*>;

const Words kConnections{"grounded wye", "wye", "delta, lagging", "delta, leading", "autotransformer"};
const Words kFaults{"3LG", "3L", "1LG-A", "1LG-B", "1LG-C", "LL-BC", "LL-CA", "LL-AB", "2LG-BC", "2LG-CA", "2LG-AB",
                    "1OPEN-A", "1OPEN-B", "1OPEN-C", "2OPEN-BC", "2OPEN-CA", "2OPEN-AB"};

} // namespace

const std::vector<Field>& all_fields() {
    static const std::vector<Field> list{
        {"name", "Name"}, {"id", "Name"}, {"ckt", "Circuit"}, {"in_service", "In service"}, {"notes", "Notes"},
        {"latitude", "Latitude", "°"}, {"longitude", "Longitude", "°"},

        // Buses
        {"base_kv", "Nominal voltage", "kV"},
        {"Bus.type", "Type", "", Enum, {"load (PQ)", "voltage-controlled (PV)", "swing", "disconnected"}},
        {"area", "Area"}, {"zone", "Zone"},
        {"substation_id", "Substation", "", Record, {}, RecordKind::Substation},
        {"v_mag_pu", "Starting voltage", "pu"}, {"v_ang_deg", "Starting angle", "°"},
        {"v_min_pu", "Lowest acceptable voltage", "pu"}, {"v_max_pu", "Highest acceptable voltage", "pu"},
        {"pos_x", "Position, across"}, {"pos_y", "Position, down"}, {"has_pos", "Placed"},
        {"bar_length", "Length of the bar"}, {"bar_vertical", "Upright"},

        // Where things connect
        {"bus_id", "Bus", "", Record}, {"bus_from", "First bus", "", Record}, {"bus_to", "Second bus", "", Record},
        {"bus_primary", "Primary bus", "", Record}, {"bus_secondary", "Secondary bus", "", Record}, {"bus_tertiary", "Tertiary bus", "", Record},
        {"breaker_from_closed", "Breaker at the first bus", "", Breaker}, {"breaker_to_closed", "Breaker at the second bus", "", Breaker},
        {"breaker_primary_closed", "Primary breaker closed"}, {"breaker_secondary_closed", "Secondary breaker closed"},
        {"breaker_tertiary_closed", "Tertiary breaker closed"},

        // Lines
        {"r1_pu", "R1", "pu"}, {"x1_pu", "X1", "pu"}, {"b1_pu", "B1", "pu"}, {"r2_pu", "R2", "pu"}, {"x2_pu", "X2", "pu"}, {"b2_pu", "B2", "pu"},
        {"r0_pu", "R0", "pu"}, {"x0_pu", "X0", "pu"}, {"b0_pu", "B0", "pu"},
        {"length_miles", "Length", "miles"}, {"long_line_correction", "Long-line correction"},
        {"rate_a_mva", "Rating", "MVA"}, {"rate_b_mva", "Emergency rating", "MVA"}, {"rate_c_mva", "Short-time rating", "MVA"},
        {"max_load_mva", "Maximum load", "MVA"}, {"max_load_angle_deg", "Angle of the maximum load", "°"},
        {"max_load_v_pu", "Voltage at the maximum load", "pu"},
        {"conductor_metal", "Metal", "", Enum, {"aluminum", "copper"}}, {"conductor_kcmil", "Size of the conductor", "kcmil"},
        {"conductors_per_phase", "Conductors per phase"},
        {"conductor_start_c", "Temperature before the fault", "°C"}, {"conductor_limit_c", "Highest temperature allowed", "°C"},
        {"line1_id", "First line", "", Record, {}, RecordKind::Line}, {"line2_id", "Second line", "", Record, {}, RecordKind::Line},
        {"from_pct_1", "Start on the first line", "%"}, {"to_pct_1", "End on the first line", "%"},
        {"from_pct_2", "Start on the second line", "%"}, {"to_pct_2", "End on the second line", "%"},
        {"rm0_pu", "Mutual R0", "pu"}, {"xm0_pu", "Mutual X0", "pu"},

        // Transformers
        {"Transformer2W.r1_pu", "R1", "pu", Nameplate}, {"Transformer2W.x1_pu", "X1", "pu", Nameplate},
        {"Transformer2W.r0_pu", "R0", "pu", Nameplate}, {"Transformer2W.x0_pu", "X0", "pu", Nameplate},
        {"g_mag_pu", "Magnetizing G", "pu", NameplateY}, {"b_mag_pu", "Magnetizing B", "pu", NameplateY},
        {"conn_primary", "Primary connection", "", Enum, kConnections}, {"conn_secondary", "Secondary connection", "", Enum, kConnections},
        {"conn_tertiary", "Tertiary connection", "", Enum, kConnections},
        {"rg_primary_pu", "Primary neutral R", "pu", Nameplate}, {"xg_primary_pu", "Primary neutral X", "pu", Nameplate},
        {"rg_secondary_pu", "Secondary neutral R", "pu", Nameplate}, {"xg_secondary_pu", "Secondary neutral X", "pu", Nameplate},
        {"has_buried_tertiary_delta", "Buried delta tertiary"},
        {"r0_tertiary_pu", "Tertiary R0", "pu", Nameplate}, {"x0_tertiary_pu", "Tertiary X0", "pu", Nameplate},
        {"tap_primary_pu", "Primary tap", "pu"}, {"tap_secondary_pu", "Secondary tap", "pu"}, {"tap_tertiary_pu", "Tertiary tap", "pu"},
        {"phase_shift_deg", "Extra phase shift", "°"}, {"ultc_enabled", "Adjusts its tap automatically"}, {"controlled_bus", "Controlled bus", "", Record},
        {"v_target_pu", "Target voltage", "pu"}, {"v_deadband_pu", "Deadband", "pu"},
        {"tap_min_pu", "Lowest tap", "pu"}, {"tap_max_pu", "Highest tap", "pu"}, {"tap_step_pu", "Tap step", "pu"},
        {"self_cooled_mva", "Self-cooled rating", "MVA"}, {"frequent_faults", "Through faults are frequent"}, {"mva_base", "Nameplate base", "MVA"},
        {"z1_p_pu", "Z1, primary", "pu", Complex}, {"z1_s_pu", "Z1, secondary", "pu", Complex}, {"z1_t_pu", "Z1, tertiary", "pu", Complex},
        {"z0_p_pu", "Z0, primary", "pu", Complex}, {"z0_s_pu", "Z0, secondary", "pu", Complex}, {"z0_t_pu", "Z0, tertiary", "pu", Complex},
        {"zg_primary_pu", "Primary neutral Z", "pu", Complex}, {"zg_secondary_pu", "Secondary neutral Z", "pu", Complex},
        {"zg_tertiary_pu", "Tertiary neutral Z", "pu", Complex},

        // Sources, loads, and shunts
        {"p_mw", "Real power", "MW"}, {"q_mvar", "Reactive power", "Mvar"},
        {"q_min_mvar", "Lowest reactive power", "Mvar"}, {"q_max_mvar", "Highest reactive power", "Mvar"}, {"v_set_pu", "Holds its bus at", "pu"},
        {"Generator.mva_base", "Machine base", "MVA"}, {"ra_pu", "Armature R", "pu", Nameplate},
        {"xd_sub_pu", "Subtransient X", "pu", Nameplate}, {"xd_tran_pu", "Transient X", "pu", Nameplate}, {"xd_sync_pu", "Synchronous X", "pu", Nameplate},
        {"Generator.r2_pu", "R2", "pu", Nameplate}, {"Generator.x2_pu", "X2", "pu", Nameplate},
        {"Generator.r0_pu", "R0", "pu", Nameplate}, {"Generator.x0_pu", "X0", "pu", Nameplate},
        {"rn_pu", "Neutral R", "pu", Nameplate}, {"xn_pu", "Neutral X", "pu", Nameplate}, {"grounded", "Neutral is grounded"},
        {"mva_rating", "Rating", "MVA"}, {"i_max_pu", "Current limit", "pu of rating"},
        {"k_v1", "Positive-sequence gain"}, {"k_v2", "Negative-sequence gain"},
        {"inject_negative_sequence", "Injects negative-sequence current"}, {"reactive_priority", "Gives reactive current priority"},
        {"low_voltage_mode", "When its voltage nearly disappears", "", Enum, {"holds its angle", "follows the voltage", "stops"}},
        {"cease_below_pu", "Stops below", "pu"},
        {"zip_z_frac", "Share of constant impedance"}, {"zip_i_frac", "Share of constant current"}, {"zip_p_frac", "Share of constant power"},
        {"include_in_short_circuit", "Included in short-circuit studies"}, {"grounded_wye", "Grounded wye"},
        {"g_mw", "Losses", "MW"}, {"b_mvar", "Reactive power", "Mvar"},
        {"GroundingBank.r0_pu", "R0", "Ω", BankOhms}, {"GroundingBank.x0_pu", "X0", "Ω", BankOhms},
        {"GroundingBank.rn_pu", "Neutral R", "Ω", BankOhms}, {"GroundingBank.xn_pu", "Neutral X", "Ω", BankOhms},

        // How things are drawn
        {"graphic.from_offset", "Place on the first bus"}, {"graphic.to_offset", "Place on the second bus"},
        {"graphic.bends", "Bends", "", Count}, {"graphic.placed", "Placed"},
        {"graphic.offset", "Place on the bus"}, {"graphic.side", "Side of the bus"},
        {"graphic.center.x", "Position, across"}, {"graphic.center.y", "Position, down"},
        {"graphic.offset_p", "Place on the primary bus"}, {"graphic.offset_s", "Place on the secondary bus"}, {"graphic.offset_t", "Place on the tertiary bus"},

        // Relay groups
        {"branch", "Line or transformer", "", Equipment},
        {"end", "End", "", Enum, {"first", "second", "third", "first neutral", "second neutral", "third neutral"}},
        {"breaker_interrupt_time_sec", "Trip time", "s"},
        {"devices.order", "Order of the relays", "", Count}, {"oc_elements.order", "Order of the overcurrent elements", "", Count},
        {"distance_zones.order", "Order of the zones", "", Count}, {"diff_elements.order", "Order of the differential elements", "", Count},
        {"pilot_scheme.scheme_type", "Pilot scheme", "", Enum, {"none", "PUTT", "POTT", "DCB", "DCUB"}},
        {"pilot_scheme.remote_relay_group_id", "Other end of the scheme", "", Record, {}, RecordKind::RelayGroup},
        {"pilot_scheme.channel_delay_sec", "Channel delay", "s"}, {"pilot_scheme.dcb_coord_delay_sec", "Wait for block", "s"},
        {"pilot_scheme.pott_echo_enabled", "Echo"}, {"pilot_scheme.breaker_failure_enabled", "Breaker failure"},
        {"pilot_scheme.breaker_failure_delay_sec", "Breaker failure delay", "s"}, {"pilot_scheme.custom_trip_equation", "Trip equation"},
        {"role", "Role"}, {"manufacturer", "Manufacturer"}, {"model", "Model"}, {"serial_number", "Serial number"},
        {"firmware", "Firmware"}, {"settings_date", "Settings date"},

        // Elements
        {"ct_primary_amps", "CT primary", "A"}, {"ct_secondary_amps", "CT secondary", "A"},
        {"vt_primary_kv_ll", "VT primary", "kV"}, {"vt_secondary_v_ll", "VT secondary", "V"},
        {"quantity", "Measures", "", Enum, {"highest phase current", "ground (3I0)", "negative sequence (3I2)", "positive sequence (I1)"}},
        {"curve", "Curve", "", Enum,
         {"definite time", "IEEE moderately inverse", "IEEE very inverse", "IEEE extremely inverse", "CO2", "CO8 (older study)", "C1", "C2", "C3", "C4",
          "CO8", "CO9", "fast fuse", "slow fuse", "own equation", "table of points", "U1", "U2", "U3", "U4", "U5", "C5"}},
        {"pickup_sec_amps", "Pickup", "A sec"}, {"time_dial", "Time dial"}, {"min_definite_time_sec", "Shortest time", "s"},
        {"inst_enabled", "Instantaneous"}, {"inst_pickup_sec_amps", "Instant pickup", "A sec"}, {"inst_delay_sec", "Instant delay", "s"},
        {"direction", "Direction", "", Enum, {"both", "forward", "reverse"}},
        {"polarization", "Compares with", "", Enum, {"quadrature voltage", "voltage (3V0)", "negative-sequence voltage", "current in a neutral"}},
        {"mta_deg", "Torque angle", "°"},
        {"polarizing_relay_group_id", "Relay in the neutral", "", Record, {}, RecordKind::RelayGroup},
        {"custom_a", "A of the equation"}, {"custom_b", "B of the equation"}, {"custom_p", "P of the equation"}, {"custom_c", "C of the equation"},
        {"tabular_points", "Points of the curve", "", Count}, {"enabled", "In use"}, {"enabled_by", "Enabled by"}, {"trips", "Trips the breaker"},
        {"pilot_role", "In the scheme", "", Enum, {"automatic", "nothing", "underreaching", "overreaching", "blocking"}},
        {"zone_number", "Zone"}, {"loop_type", "Protects", "", Enum, {"phase faults (21P)", "ground faults (21G)"}},
        {"shape", "Shape", "", Enum, {"circle (mho)", "quadrilateral"}},
        {"reach_ohms", "Reach", "Ω"}, {"min_current_pct", "Least current", "% of CT"}, {"line_angle_deg", "Angle", "°"},
        {"reverse_offset_ohms", "Reach behind", "Ω"}, {"delay_sec", "Delay", "s"}, {"in_primary_ohms", "Ohms are primary"},
        {"memory_polarization_factor", "Share of the voltage before the fault"},
        {"quad_r_right_ohms", "R, right", "Ω"}, {"quad_r_left_ohms", "R, left", "Ω"}, {"quad_tilt_deg", "Tilt of the top", "°"},
        {"k0_factor", "k0", "", Complex}, {"k0m_factor", "k0 of the parallel line", "", Complex},
        {"mutual_parallel_line_id", "Parallel line", "", Record, {}, RecordKind::Line}, {"load_encroachment_enabled", "Load encroachment"},
        {"load_blocking", "Blocks load with", "", Enum, {"a load area", "blinders"}},
        {"blinder_right_ohms", "Right blinder", "Ω"}, {"blinder_left_ohms", "Left blinder", "Ω"}, {"blinder_angle_deg", "Blinder angle", "°"},
        {"min_load_impedance_ohms", "Load above", "Ω"}, {"Zone.max_load_angle_deg", "Load angle up to", "°"},
        {"is_alpha_plane", "Alpha plane"}, {"remote_relay_group_id", "Other end", "", Record, {}, RecordKind::RelayGroup},
        {"second_remote_relay_group_id", "Third side", "", Record, {}, RecordKind::RelayGroup}, {"pickup_diff_sec_amps", "Pickup", "A sec"},
        {"alpha_restraint_ratio", "Restraint ratio"}, {"alpha_restraint_angle_deg", "Restraint angle", "°"},
        {"slope1_pct", "First slope", "%"}, {"slope2_pct", "Second slope", "%"}, {"slope_breakpoint_sec_amps", "Second slope starts at", "A sec"},

        // Studies and cases
        {"load_scale", "Load", "× the model"}, {"generation_scale", "Generation", "× the model"},
        {"outages", "Out of service", "", Equipment}, {"restored", "Put in service", "", Equipment}, {"settings", "Other values", "", Count},
        {"method", "Method", "", Enum, {"Newton-Raphson", "fast decoupled", "DC"}}, {"flat_start", "Starts from 1.0 pu everywhere"},
        {"max_iterations", "Most iterations"}, {"tolerance_pu", "Tolerance", "pu"},
        {"q_limits", "Keeps generators within their Mvar limits"}, {"tap_changers", "Lets transformers change taps"},
        {"where", "Faulted", "", Enum, {"a bus", "a line", "a line, open at its first bus", "a line, open at its second bus", "a line"}},
        {"line_id", "Line", "", Record, {}, RecordKind::Line}, {"percent", "Along the line", "%"},
        {"FaultCase.type", "Fault", "", Enum, kFaults}, {"PairCase.type", "Fault", "", Enum, kFaults},
        {"r_ohm", "Fault R", "Ω"}, {"x_ohm", "Fault X", "Ω"}, {"from_power_flow", "Starts from the power flow"}, {"inverters", "Includes inverters"},
        {"Study.type", "Type", "", Enum, {"coordination", "power flow"}}, {"terminals", "Terminals", "", Count},
        {"study_id", "Study", "", Record, {}, RecordKind::Study}, {"accepted", "Accepted results", "", Count},

        // Coordination pairs
        {"primary_id", "Primary relay", "", Record, {}, RecordKind::RelayGroup}, {"backup_id", "Backup relay", "", Record, {}, RecordKind::RelayGroup},
        {"Pair.kind", "Type", "", Enum, {"time", "blocking"}}, {"added", "Added by you"}, {"off", "Off"}, {"min_margin_sec", "Margin", "s"},
        {"matrix", "Ticks that differ", "", Count}, {"ruled_out", "Outages ruled out", "", Count}, {"searched", "Search"},
        {"searched_types", "Searched for", "", FaultTypes}, {"unsolved", "Outages without a solution"},
        {"pair_id", "Pair", "", Record, {}, RecordKind::Pair}, {"check_primary", "Element of the primary"}, {"check_backup", "Element of the backup"},
        {"custom", "Added by you"}, {"fixed", "Chosen by you"}, {"worst", "Worst cases found", "", Count},

        // The whole model
        {"base_mva", "System base", "MVA"}, {"frequency_hz", "Frequency", "Hz"},
        {"buses_out", "Outages up to this many buses away"}, {"two_out", "Outages two at a time"},
        {"far_end_open", "Also with the far breaker open"}, {"ground_r_ohm", "Resistance in ground faults", "Ω"},
        {"check_load", "Checks the maximum load"}, {"fault_types", "Types of fault", "", FaultTypes},
    };
    return list;
}

} // namespace vail::project
