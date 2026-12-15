#include "test_harness.hpp"

#include <vale/c_api/vale_c_api.h>
#include <vale/core/benchmarks.hpp>
#include <vale/io/model_io.hpp>
#include <vale/protection/stepped_event.hpp>
#include <vale/shortcircuit/breaker_duty.hpp>

namespace vale::tests {

void run_protection_and_io_tests() {
    using namespace vale::protection;

    // 1. Overcurrent TCC Curve Formula & Tabular Interpolation Test
    OvercurrentElement oc{};
    oc.id = "51P";
    oc.curve = TCCCurveType::IEEE_VeryInverse_U2;
    oc.pickup_sec_amps = 5.0;
    oc.time_dial = 2.0;

    // At M = 0.9 (< 1.0), should not pick up
    VALE_CHECK(!oc.compute_curve_time_sec(0.90).has_value());

    // At M = 5.0, IEEE U2 formula: t = TD * (19.61 / (5^2 - 1) + 0.491) = 2.0 * (19.61 / 24 + 0.491) = 2.616167 s
    const auto t_u2 = oc.compute_curve_time_sec(5.0);
    VALE_CHECK(t_u2.has_value());
    VALE_CHECK_NEAR(*t_u2, 2.0 * (19.61 / 24.0 + 0.491), 1e-5);

    // Custom Tabular Log-Log Interpolation Test
    OvercurrentElement oc_tab{};
    oc_tab.curve = TCCCurveType::CustomTabular;
    oc_tab.tabular_points = {{2.0, 4.0}, {8.0, 1.0}}; // log-log slope = -1 => at M = 4.0, t = 2.0 s
    const auto t_tab = oc_tab.compute_curve_time_sec(4.0);
    VALE_CHECK(t_tab.has_value());
    VALE_CHECK_NEAR(*t_tab, 2.0, 1e-6);

    // 2. SELogic Boolean Equation Evaluator Test
    std::unordered_map<std::string, bool> vars = {
        {"Z1P", false},
        {"Z1G", false},
        {"Z2G", true},
        {"RX_PERM", true},
        {"BLOCK", false}
    };
    VALE_CHECK(SELogicEvaluator::evaluate("Z1P OR Z1G OR (Z2G AND RX_PERM AND NOT BLOCK)", vars));
    vars["BLOCK"] = true;
    VALE_CHECK(!SELogicEvaluator::evaluate("Z1P OR Z1G OR (Z2G AND RX_PERM AND NOT BLOCK)", vars));

    // 3. Distance Zone Mho & Quad + Load Encroachment Test
    DistanceZone mho{};
    mho.shape = DistanceZoneShape::Mho;
    mho.direction = DirectionMode::Forward;
    mho.reach_ohms = 10.0;
    mho.line_angle_deg = 80.0;
    mho.load_encroachment_enabled = true;
    mho.min_load_impedance_ohms = 25.0;
    mho.max_load_angle_deg = 30.0;

    // 5.0 Ohms at 80 deg is well inside 10.0 Ohm Mho circle
    VALE_CHECK(mho.is_impedance_inside(phasor_deg(5.0, 80.0)));
    // 12.0 Ohms at 80 deg is outside 10.0 Ohm Mho circle
    VALE_CHECK(!mho.is_impedance_inside(phasor_deg(12.0, 80.0)));
    // Reverse fault at -100 deg is outside forward Mho circle
    VALE_CHECK(!mho.is_impedance_inside(phasor_deg(3.0, -100.0)));

    // 4. Stepped-Event Simulation: Sequential Step-Distance vs. High-Speed POTT Clearing
    NetworkModel net = benchmarks::create_aspen_benchmark_6bus();
    auto relays = benchmarks::create_aspen_benchmark_relays();

    shortcircuit::ShortCircuitOptions sc_opts{};
    sc_opts.pre_fault = shortcircuit::PreFaultCondition::FlatStart;

    // 4A. Fault at 85% of Line 1 (Step-Distance without pilot):
    // RG2 (at Bus 3, 15% from fault) trips in Z1G at 0.000s (breaker opens at 0.050s).
    // RG1 (at Bus 2, 85% from fault, outside 80% Z1 reach) trips sequentially in Z2G!
    const auto step_l1 = ProtectionEngine::run_stepped_event(
        net, relays,
        shortcircuit::FaultSpec::sliding_fault(1, 85.0, shortcircuit::FaultType::LG_A),
        sc_opts);
    VALE_CHECK(step_l1.fault_isolated);
    VALE_CHECK(step_l1.total_steps >= 2);
    VALE_CHECK(step_l1.total_clearing_time_sec > 0.30);

    // 4B. Fault at 85% of Line 2 (POTT Pilot Scheme enabled):
    // Both RG3 and RG4 see forward fault in Z2G/Z1G, exchange POTT permissive (16 ms), and clear in 1 step!
    const auto step_l2 = ProtectionEngine::run_stepped_event(
        net, relays,
        shortcircuit::FaultSpec::sliding_fault(2, 85.0, shortcircuit::FaultType::LG_A),
        sc_opts);
    VALE_CHECK(step_l2.fault_isolated);
    VALE_CHECK(step_l2.total_clearing_time_sec < 0.10);

    // 5. IEEE C37.010 Breaker Duty & IEEE 1584-2018 Arc-Flash Analysis
    std::vector<shortcircuit::BreakerRatingSpec> brks = {
        {1, "BRK_SUBB_138", 3, 138.0, 40.0, 2.0},
        {2, "BRK_SUBB_230", 4, 230.0, 50.0, 2.0}
    };
    const auto duty_res = shortcircuit::BreakerDutyAnalyzer::evaluate_breaker_duty(net, brks, sc_opts);
    VALE_CHECK(duty_res.size() == 2);
    VALE_CHECK(duty_res[0].interrupting_duty_ka > 0.0);
    VALE_CHECK(duty_res[0].momentary_asym_ka > duty_res[0].max_sym_ka);

    const auto af_res = shortcircuit::BreakerDutyAnalyzer::evaluate_arc_flash_ieee1584(
        net, 3, step_l2.total_clearing_time_sec, 36.0, 152.0, sc_opts);
    VALE_CHECK(af_res.incident_energy_cal_cm2 > 0.0);
    VALE_CHECK(af_res.arc_flash_boundary_inches > 0.0);

    // 6. Model I/O Round-Trip Tests (JSON, ASPEN .DXT, PSS/E .RAW+.SEQ, and COMTRADE)
    const std::string json_str = io::JsonModelIO::to_json_string(net, relays);
    const auto bundle_json = io::JsonModelIO::from_json_string(json_str);
    VALE_CHECK(bundle_json.network.buses().size() == net.buses().size());
    VALE_CHECK(bundle_json.network.lines().size() == net.lines().size());
    VALE_CHECK(bundle_json.network.mutuals().size() == net.mutuals().size());

    const std::string dxt_str = io::AspenDxtIO::to_dxt_string(net, relays);
    const auto bundle_dxt = io::AspenDxtIO::from_dxt_string(dxt_str);
    VALE_CHECK(bundle_dxt.network.buses().size() == net.buses().size());
    VALE_CHECK(bundle_dxt.relay_groups.size() == relays.size());

    const std::string raw_str = io::PsseRawSeqIO::to_raw_string(net);
    const std::string seq_str = io::PsseRawSeqIO::to_seq_string(net);
    const auto net_psse = io::PsseRawSeqIO::from_raw_and_seq_strings(raw_str, seq_str);
    VALE_CHECK(net_psse.buses().size() == net.buses().size());

    const auto f_res = shortcircuit::ShortCircuitSolver::simulate_fault(
        net, shortcircuit::FaultSpec::bus_fault(3, shortcircuit::FaultType::LG_A), sc_opts);
    const auto [cfg_str, dat_str] = io::ComtradeWriter::generate_comtrade_strings(net, f_res, 1);
    VALE_CHECK(cfg_str.find("VALE_SUBSTATION") != std::string::npos);
    VALE_CHECK(dat_str.size() > 1000);

    // 7. Phase 3 C ABI Shared Library (vale_c_api) Verification
    ValeSessionHandle c_sess = vale_create_benchmark_6bus_session();
    VALE_CHECK(c_sess != nullptr);
    VALE_CHECK(vale_get_bus_count(c_sess) == static_cast<int32_t>(net.buses().size()));
    VALE_CHECK(vale_get_line_count(c_sess) == static_cast<int32_t>(net.lines().size()));

    int32_t pf_iters = 0;
    double pf_mismatch = 1.0;
    VALE_CHECK(vale_solve_power_flow(c_sess, 0, 50, 1e-8, &pf_iters, &pf_mismatch) == 1);
    VALE_CHECK(pf_mismatch < 1e-6);

    double c_ia = 0.0, c_ib = 0.0, c_ic = 0.0, c_i3i0 = 0.0;
    double c_z1r = 0.0, c_z1x = 0.0, c_z0r = 0.0, c_z0x = 0.0, c_xr = 0.0;
    VALE_CHECK(vale_simulate_bus_fault(c_sess, 3, 2, 0.0, 0.0, 0,
                                       &c_ia, &c_ib, &c_ic, &c_i3i0,
                                       &c_z1r, &c_z1x, &c_z0r, &c_z0x, &c_xr) == 1);
    VALE_CHECK_NEAR(c_ia, std::abs(f_res.i_fault_abc_amps.a), 1e-2);

    int32_t se_isolated = 0;
    int32_t se_steps = 0;
    double se_time = 0.0;
    ValeSteppedEventRecord se_records[16]{};
    const int32_t num_events = vale_run_stepped_event(
        c_sess, 2, 85.0, 2, 0, &se_isolated, &se_steps, &se_time, se_records, 16);
    VALE_CHECK(num_events > 0);
    VALE_CHECK(se_isolated == 1);
    VALE_CHECK_NEAR(se_time, step_l2.total_clearing_time_sec, 1e-5);

    double batch_i[3] = {0.0, 0.0, 0.0};
    double batch_time_ms = 0.0;
    const int32_t batch_buses[3] = {2, 3, 4};
    const int32_t batch_types[3] = {0, 2, 5};
    const double batch_rf[3] = {0.0, 0.0, 0.0};
    const double batch_xf[3] = {0.0, 0.0, 0.0};
    VALE_CHECK(vale_run_gpu_batch_fault_sweep(
        c_sess, 3, batch_buses, batch_types, batch_rf, batch_xf, 1, batch_i, &batch_time_ms) == 3);
    VALE_CHECK(batch_i[1] > 1.0);

    vale_destroy_session(c_sess);
}

} // namespace vale::tests
