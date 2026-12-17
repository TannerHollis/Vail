#pragma once

#include <vail/core/network.hpp>
#include <vail/protection/relay_models.hpp>
#include <vail/study/cases.hpp>
#include <vail/study/results.hpp>

namespace vail::io {

// ---------------------------------------------------------------------------
// Each type's fields are listed once, in a fields() overload. The study file's writer and
// reader and the Python module all walk that list, so they cannot disagree. When a struct
// gains a member, add it here.
// ---------------------------------------------------------------------------

template <class V> void fields(V& v, DiagramPoint& o) { v("x", o.x); v("y", o.y); }

template <class V> void fields(V& v, BranchGraphic& o) {
    v("from_offset", o.from_offset); v("to_offset", o.to_offset); v("bends", o.bends); v("placed", o.placed);
}

template <class V> void fields(V& v, EquipmentGraphic& o) {
    v("offset", o.offset); v("side", o.side); v("placed", o.placed);
}

template <class V> void fields(V& v, Xfmr3Graphic& o) {
    v("center", o.center);
    v("offset_p", o.offsets[0]); v("offset_s", o.offsets[1]); v("offset_t", o.offsets[2]);
    v("placed", o.placed);
}

template <class V> void fields(V& v, Substation& o) {
    v("id", o.id); v("uid", o.uid); v("name", o.name); v("latitude", o.latitude); v("longitude", o.longitude);
}

template <class V> void fields(V& v, Bus& o) {
    v("id", o.id); v("uid", o.uid); v("name", o.name); v("base_kv", o.base_kv); v("type", o.type, BusType::Isolated);
    v("area", o.area); v("zone", o.zone); v("substation_id", o.substation_id);
    v("v_mag_pu", o.v_mag_pu); v("v_ang_deg", o.v_ang_deg); v("v_min_pu", o.v_min_pu); v("v_max_pu", o.v_max_pu);
    v("pos_x", o.pos_x); v("pos_y", o.pos_y); v("has_pos", o.has_position);
    v("bar_length", o.bar_length); v("bar_vertical", o.bar_vertical);
}

template <class V> void fields(V& v, TransmissionLine& o) {
    v("id", o.id); v("uid", o.uid); v("name", o.name); v("ckt", o.circuit_id); v("bus_from", o.bus_from); v("bus_to", o.bus_to);
    v("r1_pu", o.r1_pu); v("x1_pu", o.x1_pu); v("b1_pu", o.b1_pu);
    v("r2_pu", o.r2_pu); v("x2_pu", o.x2_pu); v("b2_pu", o.b2_pu);
    v("r0_pu", o.r0_pu); v("x0_pu", o.x0_pu); v("b0_pu", o.b0_pu);
    v("length_miles", o.length_miles); v("long_line_correction", o.use_long_line_correction);
    v("rate_a_mva", o.rate_a_mva); v("rate_b_mva", o.rate_b_mva); v("rate_c_mva", o.rate_c_mva);
    v("max_load_mva", o.max_load_mva); v("max_load_angle_deg", o.max_load_angle_deg); v("max_load_v_pu", o.max_load_v_pu);
    v("conductor_metal", o.conductor_metal, ConductorMetal::Copper); v("conductor_kcmil", o.conductor_kcmil);
    v("conductors_per_phase", o.conductors_per_phase);
    v("conductor_start_c", o.conductor_start_c); v("conductor_limit_c", o.conductor_limit_c);
    v("breaker_from_closed", o.breaker_from_closed); v("breaker_to_closed", o.breaker_to_closed);
    v("in_service", o.in_service); v("graphic", o.graphic);
}

template <class V> void fields(V& v, MutualCouplingPair& o) {
    v("id", o.id); v("uid", o.uid); v("line1_id", o.line1_id); v("line2_id", o.line2_id);
    v("from_pct_1", o.from_pct_1); v("to_pct_1", o.to_pct_1);
    v("from_pct_2", o.from_pct_2); v("to_pct_2", o.to_pct_2);
    v("rm0_pu", o.rm0_pu); v("xm0_pu", o.xm0_pu);
}

template <class V> void fields(V& v, Transformer2W& o) {
    v("id", o.id); v("uid", o.uid); v("name", o.name); v("ckt", o.circuit_id);
    v("bus_primary", o.bus_primary); v("bus_secondary", o.bus_secondary);
    v("r1_pu", o.r1_pu); v("x1_pu", o.x1_pu); v("r0_pu", o.r0_pu); v("x0_pu", o.x0_pu);
    v("g_mag_pu", o.g_mag_pu); v("b_mag_pu", o.b_mag_pu);
    v("conn_primary", o.conn_primary, WindingConnection::Auto);
    v("conn_secondary", o.conn_secondary, WindingConnection::Auto);
    v("rg_primary_pu", o.rg_primary_pu); v("xg_primary_pu", o.xg_primary_pu);
    v("rg_secondary_pu", o.rg_secondary_pu); v("xg_secondary_pu", o.xg_secondary_pu);
    v("has_buried_tertiary_delta", o.has_buried_tertiary_delta);
    v("r0_tertiary_pu", o.r0_tertiary_pu); v("x0_tertiary_pu", o.x0_tertiary_pu);
    v("tap_primary_pu", o.tap_primary_pu); v("tap_secondary_pu", o.tap_secondary_pu);
    v("phase_shift_deg", o.phase_shift_deg);
    v("ultc_enabled", o.ultc_enabled); v("controlled_bus", o.controlled_bus);
    v("v_target_pu", o.v_target_pu); v("v_deadband_pu", o.v_deadband_pu);
    v("tap_min_pu", o.tap_min_pu); v("tap_max_pu", o.tap_max_pu); v("tap_step_pu", o.tap_step_pu);
    v("rate_a_mva", o.rate_a_mva); v("self_cooled_mva", o.self_cooled_mva); v("frequent_faults", o.frequent_faults);
    v("breaker_primary_closed", o.breaker_primary_closed); v("breaker_secondary_closed", o.breaker_secondary_closed);
    v("mva_base", o.mva_base); v("in_service", o.in_service);
    v("graphic", o.graphic);
}

template <class V> void fields(V& v, Transformer3W& o) {
    v("id", o.id); v("uid", o.uid); v("name", o.name);
    v("bus_primary", o.bus_primary); v("bus_secondary", o.bus_secondary); v("bus_tertiary", o.bus_tertiary);
    v("z1_p_pu", o.z1_p_pu); v("z1_s_pu", o.z1_s_pu); v("z1_t_pu", o.z1_t_pu);
    v("z0_p_pu", o.z0_p_pu); v("z0_s_pu", o.z0_s_pu); v("z0_t_pu", o.z0_t_pu);
    v("conn_primary", o.conn_primary, WindingConnection::Auto);
    v("conn_secondary", o.conn_secondary, WindingConnection::Auto);
    v("conn_tertiary", o.conn_tertiary, WindingConnection::Auto);
    v("zg_primary_pu", o.zg_primary_pu); v("zg_secondary_pu", o.zg_secondary_pu);
    v("zg_tertiary_pu", o.zg_tertiary_pu);
    v("tap_primary_pu", o.tap_primary_pu); v("tap_secondary_pu", o.tap_secondary_pu);
    v("tap_tertiary_pu", o.tap_tertiary_pu);
    v("breaker_primary_closed", o.breaker_primary_closed); v("breaker_secondary_closed", o.breaker_secondary_closed);
    v("breaker_tertiary_closed", o.breaker_tertiary_closed);
    v("in_service", o.in_service); v("graphic", o.graphic);
}

template <class V> void fields(V& v, Generator& o) {
    v("id", o.id); v("uid", o.uid); v("name", o.name); v("bus_id", o.bus_id);
    v("p_mw", o.p_mw); v("q_mvar", o.q_mvar); v("q_min_mvar", o.q_min_mvar); v("q_max_mvar", o.q_max_mvar);
    v("v_set_pu", o.v_set_pu); v("mva_base", o.mva_base);
    v("ra_pu", o.ra_pu); v("xd_sub_pu", o.xd_sub_pu); v("xd_tran_pu", o.xd_tran_pu); v("xd_sync_pu", o.xd_sync_pu);
    v("r2_pu", o.r2_pu); v("x2_pu", o.x2_pu); v("r0_pu", o.r0_pu); v("x0_pu", o.x0_pu);
    v("rn_pu", o.rn_pu); v("xn_pu", o.xn_pu); v("grounded", o.grounded); v("in_service", o.in_service);
    v("graphic", o.graphic);
}

template <class V> void fields(V& v, InverterBasedResource& o) {
    v("id", o.id); v("uid", o.uid); v("name", o.name); v("bus_id", o.bus_id);
    v("p_mw", o.p_mw); v("q_mvar", o.q_mvar); v("v_set_pu", o.v_set_pu);
    v("q_min_mvar", o.q_min_mvar); v("q_max_mvar", o.q_max_mvar); v("mva_rating", o.mva_rating);
    v("i_max_pu", o.i_max_pu); v("k_v1", o.k_v1); v("k_v2", o.k_v2);
    v("inject_negative_sequence", o.inject_negative_sequence); v("reactive_priority", o.reactive_priority);
    v("low_voltage_mode", o.low_voltage_mode, LowVoltageMode::Cease); v("cease_below_pu", o.cease_below_pu);
    v("in_service", o.in_service); v("graphic", o.graphic);
}

template <class V> void fields(V& v, Load& o) {
    v("id", o.id); v("uid", o.uid); v("name", o.name); v("bus_id", o.bus_id); v("p_mw", o.p_mw); v("q_mvar", o.q_mvar);
    v("zip_z_frac", o.zip_z_frac); v("zip_i_frac", o.zip_i_frac); v("zip_p_frac", o.zip_p_frac);
    v("include_in_short_circuit", o.include_in_short_circuit); v("grounded_wye", o.grounded_wye);
    v("in_service", o.in_service); v("graphic", o.graphic);
}

template <class V> void fields(V& v, Shunt& o) {
    v("id", o.id); v("uid", o.uid); v("name", o.name); v("bus_id", o.bus_id); v("g_mw", o.g_mw); v("b_mvar", o.b_mvar);
    v("grounded_wye", o.grounded_wye); v("in_service", o.in_service); v("graphic", o.graphic);
}

template <class V> void fields(V& v, GroundingBank& o) {
    v("id", o.id); v("uid", o.uid); v("name", o.name); v("bus_id", o.bus_id);
    v("r0_pu", o.r0_pu); v("x0_pu", o.x0_pu); v("rn_pu", o.rn_pu); v("xn_pu", o.xn_pu);
    v("in_service", o.in_service); v("graphic", o.graphic);
}

template <class V> void fields(V& v, protection::InstrumentTransformers& o) {
    v("ct_primary_amps", o.ct_primary_amps); v("ct_secondary_amps", o.ct_secondary_amps);
    v("vt_primary_kv_ll", o.vt_primary_kv_ll); v("vt_secondary_v_ll", o.vt_secondary_v_ll);
}

template <class V> void fields(V& v, protection::OvercurrentElement& o) {
    v("id", o.id); v("uid", o.uid); fields(v, o.transformers);
    v("quantity", o.quantity, protection::OCQuantity::PositiveSeqI1);
    v("curve", o.curve, protection::TCCCurveType::IEC_ShortTimeInverse);
    v("pickup_sec_amps", o.pickup_sec_amps); v("time_dial", o.time_dial);
    v("min_definite_time_sec", o.min_definite_time_sec);
    v("inst_enabled", o.inst_enabled); v("inst_pickup_sec_amps", o.inst_pickup_sec_amps);
    v("inst_delay_sec", o.inst_delay_sec);
    v("direction", o.direction, protection::DirectionMode::Reverse);
    v("polarization", o.polarization, protection::PolarizationMethod::DualPolarized); v("mta_deg", o.mta_deg);
    v("polarizing_relay_group_id", o.polarizing_relay_group_id);
    v("custom_a", o.custom_a); v("custom_b", o.custom_b); v("custom_p", o.custom_p); v("custom_c", o.custom_c);
    v("tabular_points", o.tabular_points); v("enabled", o.enabled);
    v("enabled_by", o.enabled_by); v("trips", o.trips);
    v("pilot_role", o.pilot_role, protection::PilotRole::Blocking);
}

template <class V> void fields(V& v, protection::DistanceZone& o) {
    v("id", o.id); v("uid", o.uid); fields(v, o.transformers);
    v("zone_number", o.zone_number);
    v("loop_type", o.loop_type, protection::DistanceLoopType::Ground21G);
    v("shape", o.shape, protection::DistanceZoneShape::Quadrilateral);
    v("direction", o.direction, protection::DirectionMode::Reverse);
    v("reach_ohms", o.reach_ohms); v("min_current_pct", o.min_current_pct); v("line_angle_deg", o.line_angle_deg);
    v("reverse_offset_ohms", o.reverse_offset_ohms); v("delay_sec", o.delay_sec);
    v("in_primary_ohms", o.in_primary_ohms); v("memory_polarization_factor", o.memory_polarization_factor);
    v("quad_r_right_ohms", o.quad_r_right_ohms); v("quad_r_left_ohms", o.quad_r_left_ohms);
    v("quad_tilt_deg", o.quad_tilt_deg);
    v("k0_factor", o.k0_factor); v("k0m_factor", o.k0m_factor);
    v("mutual_parallel_line_id", o.mutual_parallel_line_id);
    v("load_encroachment_enabled", o.load_encroachment_enabled);
    v("load_blocking", o.load_blocking, protection::LoadBlocking::Blinders);
    v("blinder_right_ohms", o.blinder_right_ohms); v("blinder_left_ohms", o.blinder_left_ohms); v("blinder_angle_deg", o.blinder_angle_deg);
    v("min_load_impedance_ohms", o.min_load_impedance_ohms); v("max_load_angle_deg", o.max_load_angle_deg);
    v("enabled", o.enabled); v("enabled_by", o.enabled_by); v("trips", o.trips);
    v("pilot_role", o.pilot_role, protection::PilotRole::Blocking);
}

template <class V> void fields(V& v, protection::DifferentialElement& o) {
    v("id", o.id); v("uid", o.uid); fields(v, o.transformers);
    v("is_alpha_plane", o.is_alpha_plane); v("remote_relay_group_id", o.remote_relay_group_id);
    v("second_remote_relay_group_id", o.second_remote_relay_group_id);
    v("pickup_diff_sec_amps", o.pickup_diff_sec_amps);
    v("alpha_restraint_ratio", o.alpha_restraint_ratio); v("alpha_restraint_angle_deg", o.alpha_restraint_angle_deg);
    v("slope1_pct", o.slope1_pct); v("slope2_pct", o.slope2_pct);
    v("slope_breakpoint_sec_amps", o.slope_breakpoint_sec_amps); v("delay_sec", o.delay_sec); v("enabled", o.enabled);
}

template <class V> void fields(V& v, protection::PilotSchemeConfig& o) {
    v("scheme_type", o.scheme_type, protection::PilotSchemeType::DCUB);
    v("remote_relay_group_id", o.remote_relay_group_id); v("channel_delay_sec", o.channel_delay_sec);
    v("dcb_coord_delay_sec", o.dcb_coord_delay_sec); v("pott_echo_enabled", o.pott_echo_enabled);
    v("breaker_failure_enabled", o.breaker_failure_enabled);
    v("breaker_failure_delay_sec", o.breaker_failure_delay_sec); v("custom_trip_equation", o.custom_trip_equation);
}

template <class V> void fields(V& v, protection::RelayDevice& o) {
    v("id", o.id); v("uid", o.uid); v("role", o.role); v("manufacturer", o.manufacturer); v("model", o.model);
    v("serial_number", o.serial_number); v("firmware", o.firmware); v("settings_date", o.settings_date);
    v("notes", o.notes); v("in_service", o.in_service);
}

template <class V> void fields(V& v, Ref& o) { v("kind", o.kind, Kind::GroundingBank); v("id", o.id); }

template <class V> void fields(V& v, protection::RelayGroup& o) {
    v("id", o.id); v("uid", o.uid); v("name", o.name); v("branch", o.branch); v("end", o.end, End::ThirdNeutral);
    v("breaker_interrupt_time_sec", o.breaker_interrupt_time_sec);
    v("oc_elements", o.oc_elements); v("distance_zones", o.distance_zones); v("diff_elements", o.diff_elements);
    v("pilot_scheme", o.pilot_scheme); v("devices", o.devices); v("in_service", o.in_service);
}

template <class V> void fields(V& v, study::Setting& o) {
    v("on", o.on); v("what", o.what, study::Setting::What::TapTertiary); v("value", o.value);
}

template <class V> void fields(V& v, study::Case& o) {
    v("id", o.id); v("uid", o.uid); v("name", o.name); v("load_scale", o.load_scale); v("generation_scale", o.generation_scale);
    v("outages", o.outages); v("restored", o.restored); v("settings", o.settings);
}

template <class V> void fields(V& v, study::FlowSetup& o) {
    v("method", o.method, powerflow::PowerFlowMethod::DC); v("flat_start", o.flat_start);
    v("max_iterations", o.max_iterations); v("tolerance_pu", o.tolerance_pu);
    v("q_limits", o.q_limits); v("tap_changers", o.tap_changers);
}

template <class V> void fields(V& v, study::FaultSetup& o) {
    v("where", o.where, shortcircuit::FaultLocationKind::SeriesLine); v("bus_id", o.bus_id); v("line_id", o.line_id);
    v("percent", o.percent); v("type", o.type, shortcircuit::FaultType::Open2Phase_AB); v("r_ohm", o.r_ohm); v("x_ohm", o.x_ohm);
    v("from_power_flow", o.from_power_flow); v("inverters", o.inverters);
}

template <class V> void fields(V& v, study::PowerFlowCase& o) {
    fields(v, static_cast<study::Case&>(o));
    fields(v, static_cast<study::FlowSetup&>(o));
}

template <class V> void fields(V& v, study::FaultCase& o) {
    fields(v, static_cast<study::Case&>(o));
    fields(v, static_cast<study::FaultSetup&>(o));
}

template <class V> void fields(V& v, study::FlowNumbers& o) {
    v("converged", o.converged); v("loss_mw", o.loss_mw);
    v("lowest_pu", o.lowest_pu); v("lowest_bus", o.lowest_bus);
    v("highest_pu", o.highest_pu); v("highest_bus", o.highest_bus);
    v("loading_pct", o.loading_pct); v("loaded", o.loaded);
}

template <class V> void fields(V& v, study::StudyTerminal& o) { v("branch", o.branch); v("end", o.end, End::ThirdNeutral); }

template <class V> void fields(V& v, study::CaseStudy& o) {
    v("id", o.id); v("uid", o.uid); v("name", o.name); v("type", o.type, study::StudyType::PowerFlow);
    v("terminals", o.terminals); v("notes", o.notes);
    fields(v, static_cast<study::FlowSetup&>(o));
}

template <class V> void fields(V& v, study::Contingency& o) {
    v("study_id", o.study_id);
    fields(v, static_cast<study::Case&>(o));
    v("notes", o.notes); v("accepted", o.accepted);
}

template <class V> void fields(V& v, study::MatrixChange& o) { v("primary", o.primary); v("backup", o.backup); v("on", o.on); }

template <class V> void fields(V& v, study::RuledOut& o) { v("outages", o.outages); v("note", o.note); }

template <class V> void fields(V& v, study::PairSettings& o) {
    v("id", o.id); v("primary_id", o.primary_id); v("backup_id", o.backup_id); v("kind", o.kind, protection::PairKind::Blocking);
    v("added", o.added); v("off", o.off); v("min_margin_sec", o.min_margin_sec); v("matrix", o.matrix);
    v("ruled_out", o.ruled_out); v("searched", o.searched); v("searched_types", o.searched_types); v("unsolved", o.unsolved); v("notes", o.notes);
}

template <class V> void fields(V& v, protection::PairResult& o) {
    v("verdict", o.verdict, protection::PairVerdict::Unseen); v("primary_element", o.primary_element); v("backup_element", o.backup_element);
    v("primary_sec", o.primary_sec); v("backup_sec", o.backup_sec); v("margin", o.margin);
}

template <class V> void fields(V& v, study::PairCase& o) {
    v("pair_id", o.pair_id); v("check_primary", o.check.primary); v("check_backup", o.check.backup); v("custom", o.custom); v("fixed", o.fixed);
    fields(v, static_cast<study::Case&>(o));
    fields(v, static_cast<study::FaultSetup&>(o));
    v("notes", o.notes); v("accepted", o.accepted);
}

template <class V> void fields(V& v, study::CoverageCase& o) {
    v("element", o.element); v("high_set", o.high_set); v("line", o.line); v("outages", o.outages);
}

template <class V> void fields(V& v, study::CoverageSettings& o) {
    v("relay_id", o.relay_id); v("ruled_out", o.ruled_out); v("searched", o.searched); v("unsolved", o.unsolved); v("worst", o.worst);
}

template <class V> void fields(V& v, study::CoordinationSetup& o) {
    v("min_margin_sec", o.min_margin_sec); v("buses_out", o.buses_out); v("two_out", o.two_out);
    v("far_end_open", o.far_end_open); v("ground_r_ohm", o.ground_r_ohm); v("check_load", o.check_load); v("fault_types", o.fault_types);
    v("from_power_flow", o.from_power_flow);
}

// --- Results, for issued studies ---

template <class V> void fields(V& v, study::PairKey& o) {
    v("primary_id", o.primary_id); v("backup_id", o.backup_id); v("kind", o.kind, protection::PairKind::Blocking);
}

template <class V> void fields(V& v, study::FlowOutcome& o) {
    v("contingency_id", o.contingency_id); v("problem", o.problem); v("numbers", o.numbers);
    v("low", o.low); v("high", o.high); v("overloaded", o.overloaded); v("swing_over", o.swing_over);
}

template <class V> void fields(V& v, study::PairCaseOutcome& o) {
    v("case_id", o.case_id); v("check_primary", o.check.primary); v("check_backup", o.check.backup);
    v("problem", o.problem); v("result", o.result); v("share", o.share);
}

template <class V> void fields(V& v, study::PairOutcome& o) {
    v("key", o.key); v("problem", o.problem); v("cases", o.cases);
    v("searched", o.searched); v("unsolved", o.unsolved); v("search_again", o.search_again);
}

template <class V> void fields(V& v, study::CoveredLine& o) { v("line", o.line); v("from_near", o.from_near); v("own", o.own); }

template <class V> void fields(V& v, study::Reach& o) {
    v("outages", o.outages); v("percent", o.percent); v("fault", o.fault); v("verdict", o.verdict, study::CoverageVerdict::Beyond);
}

template <class V> void fields(V& v, study::CoverageRow& o) {
    v("element", o.element); v("high_set", o.high_set); v("line", o.line); v("worst", o.worst); v("zone", o.zone);
}

template <class V> void fields(V& v, study::LoadRow& o) { v("element", o.element); v("percent", o.percent); v("amps", o.amps); }

template <class V> void fields(V& v, study::CoverageOutcome& o) {
    v("relay_id", o.relay_id); v("problem", o.problem); v("rows", o.rows); v("load", o.load);
    v("searched", o.searched); v("unsolved", o.unsolved); v("search_again", o.search_again);
}

template <class V> void fields(V& v, study::StudyResults& o) { v("flows", o.flows); v("pairs", o.pairs); v("coverage", o.coverage); }

} // namespace vail::io
