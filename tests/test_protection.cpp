#include "test_harness.hpp"

#include <vail/c_api/vail_c_api.h>
#include <vail/core/benchmarks.hpp>
#include <vail/io/model_io.hpp>
#include <vail/powerflow/power_flow_solver.hpp>
#include <vail/protection/stepped_event.hpp>
#include <vail/shortcircuit/breaker_duty.hpp>

#include <filesystem>
#include <fstream>

namespace vail::tests {

namespace {

using namespace protection;
using shortcircuit::FaultSpec;
using shortcircuit::FaultType;
using shortcircuit::ShortCircuitSolver;

/// Whether an element is in a relay's list of what picked up. "" is any element.
bool operates(const std::vector<RelayGroupEvaluation>& all, int relay, const std::string& element) {
    for (const auto& ev : all) {
        if (ev.relay_group_id != relay) continue;
        for (const auto& op : ev.element_ops) {
            if (op.picked_up && (element.empty() || op.element_id == element)) return true;
        }
    }
    return false;
}

void run_direction_tests() {
    const NetworkModel net = benchmarks::create_aspen_benchmark_6bus();
    auto relays = benchmarks::create_aspen_benchmark_relays();
    // Bus 2 is behind RG1 and RG3, and in front of nobody's zone 1. Nothing of the voltage is left there to tell.
    const auto behind = ProtectionEngine::evaluate_relays(net, relays, ShortCircuitSolver::simulate_fault(net, FaultSpec::bus_fault(2, FaultType::LLLG)));
    VAIL_CHECK(!operates(behind, 1, "Z1P") && !operates(behind, 1, "Z2P") && !operates(behind, 3, "Z1P") && !operates(behind, 3, "Z2P"));
    VAIL_CHECK(!operates(behind, 4, "POTT_TRIP"));
    VAIL_CHECK(operates(behind, 2, "Z2P")); // the far end looks at it

    // Just in front of the relay is the same without a voltage, but it must trip.
    const auto close_in = ProtectionEngine::evaluate_relays(net, relays, ShortCircuitSolver::simulate_fault(net, FaultSpec::sliding_fault(1, 0.01, FaultType::LLLG)));
    VAIL_CHECK(operates(close_in, 1, "Z1P"));

    // A zone that looks back sees a bolted fault at its own bus, whatever its shape.
    for (const auto shape : {DistanceZoneShape::Mho, DistanceZoneShape::Quadrilateral}) {
        auto back = relays;
        for (auto& z : back[0].distance_zones) {
            if (z.id != "Z2P") continue;
            z.direction = DirectionMode::Reverse;
            z.shape = shape;
        }
        for (const auto type : {FaultType::LLLG, FaultType::LL_BC}) {
            VAIL_CHECK(operates(ProtectionEngine::evaluate_relays(net, back, ShortCircuitSolver::simulate_fault(net, FaultSpec::bus_fault(2, type))), 1, "Z2P"));
        }
    }

    // Load does not keep a ground element from a fault with resistance.
    auto loaded = net;
    VAIL_CHECK(powerflow::PowerFlowSolver::solve(loaded).converged);
    shortcircuit::ShortCircuitOptions from_solved{};
    from_solved.pre_fault = shortcircuit::PreFaultCondition::PowerFlow;
    for (auto& r : relays) {
        for (auto& o : r.oc_elements) if (o.id == "67N") o.pickup_sec_amps = 0.2;
    }
    for (const Real at : {10.0, 50.0, 90.0}) {
        auto spec = FaultSpec::sliding_fault(1, at, FaultType::LG_A, {100.0 / (138.0 * 138.0 / net.base_mva()), 0.0});
        const auto seen = ProtectionEngine::evaluate_relays(loaded, relays, ShortCircuitSolver::simulate_fault(loaded, spec, from_solved));
        VAIL_CHECK(operates(seen, 1, "67N") && operates(seen, 2, "67N"));
    }
}

void run_differential_tests() {
    NetworkModel net = benchmarks::create_aspen_benchmark_6bus();
    const auto relay = [](int id, Ref branch, End end, int other, Real ct) {
        RelayGroup rg{};
        rg.id = id;
        rg.name = "R" + std::to_string(id);
        rg.branch = branch;
        rg.end = end;
        DifferentialElement d{};
        d.id = "87";
        d.transformers = {ct, 5.0, 138.0, 115.0};
        d.remote_relay_group_id = other;
        d.pickup_diff_sec_amps = 0.3;
        rg.diff_elements = {d};
        return rg;
    };
    const auto seen = [&](const std::vector<RelayGroup>& relays, const FaultSpec& spec) {
        return operates(ProtectionEngine::evaluate_relays(net, relays, ShortCircuitSolver::simulate_fault(net, spec)), 1, "87");
    };

    // On a line: inside trips and outside does not, and without the other end there is nothing to compare.
    const Ref line{Kind::Line, 1};
    std::vector<RelayGroup> pair{relay(1, line, End::First, 2, 800.0), relay(2, line, End::Second, 1, 800.0)};
    VAIL_CHECK(seen(pair, FaultSpec::sliding_fault(1, 50.0, FaultType::LG_A)));
    VAIL_CHECK(!seen(pair, FaultSpec::bus_fault(3, FaultType::LG_A)) && !seen(pair, FaultSpec::bus_fault(2, FaultType::LLLG)));
    pair[1].in_service = false;
    VAIL_CHECK(!seen(pair, FaultSpec::bus_fault(3, FaultType::LG_A)) && !seen(pair, FaultSpec::sliding_fault(1, 50.0, FaultType::LG_A)));

    // Across every transformer, with any type of fault outside, whatever its windings do to the angles and to zero sequence.
    for (std::size_t at = 0; at < net.transformers_2w().size(); ++at) {
        for (const auto windings : {std::pair{WindingConnection::DeltaLagging, WindingConnection::WyeGrounded}, std::pair{WindingConnection::DeltaLeading, WindingConnection::WyeGrounded},
                                    std::pair{WindingConnection::WyeGrounded, WindingConnection::WyeGrounded}}) {
            auto& x = net.transformers_2w_mut()[at];
            x.conn_primary = windings.first;
            x.conn_secondary = windings.second;
            const Ref branch{Kind::Transformer2W, x.id};
            const std::vector<RelayGroup> ends{relay(1, branch, End::First, 2, 600.0),
                                               relay(2, branch, End::Second, 1, 600.0 * net.bus_by_id(x.bus_primary).base_kv / net.bus_by_id(x.bus_secondary).base_kv)};
            for (const auto& b : net.buses()) {
                for (const auto type : {FaultType::LLLG, FaultType::LG_A, FaultType::LL_BC, FaultType::LLG_BC}) VAIL_CHECK(!seen(ends, FaultSpec::bus_fault(b.id, type)));
            }
        }
    }

    // A transformer with three windings needs all three sides, and says so when one is missing.
    {
        auto three = net;
        three.add_bus({7, "TERTIARY", 13.8, BusType::PQ});
        for (const auto [first, second, third] : {std::tuple{WindingConnection::WyeGrounded, WindingConnection::WyeGrounded, WindingConnection::DeltaLagging},
                                                  std::tuple{WindingConnection::DeltaLeading, WindingConnection::WyeGrounded, WindingConnection::DeltaLagging}}) {
            {
                const std::size_t at = 0;
                auto changed = three;
                const auto old = changed.transformers_2w()[at];
                changed.transformers_2w_mut().erase(changed.transformers_2w_mut().begin() + at);
                Transformer3W x{};
                x.id = 1; x.name = "T3";
                x.bus_primary = old.bus_primary; x.bus_secondary = old.bus_secondary; x.bus_tertiary = 7;
                x.conn_primary = first; x.conn_secondary = second; x.conn_tertiary = third;
                changed.add_transformer_3w(x);
                const Ref branch{Kind::Transformer3W, 1};
                std::vector<RelayGroup> sides{relay(1, branch, End::First, 2, 600.0), relay(2, branch, End::Second, 1, 1200.0), relay(3, branch, End::Third, 1, 6000.0)};
                const auto look = [&](const FaultSpec& spec) {
                    const auto all = ProtectionEngine::evaluate_relays(changed, sides, ShortCircuitSolver::simulate_fault(changed, spec));
                    return all[0].element_ops.at(0);
                };
                const auto any = FaultSpec::bus_fault(7, FaultType::LLLG);
                VAIL_CHECK(look(any).silent_because == "it needs a relay at each of the other two sides" && !look(any).picked_up);
                sides[0].diff_elements[0].second_remote_relay_group_id = 3;
                for (const bool alpha : {false, true}) {
                    sides[0].diff_elements[0].is_alpha_plane = alpha;
                    for (const auto& b : changed.buses()) {
                        for (const auto type : {FaultType::LLLG, FaultType::LG_A, FaultType::LL_BC, FaultType::LLG_BC}) {
                            const auto op = look(FaultSpec::bus_fault(b.id, type));
                            VAIL_CHECK(op.silent_because.empty() && !op.picked_up);
                        }
                    }
                }
                // The same currents through windings that shift them differently do not cancel.
                auto& t = changed.transformers_3w_mut()[0];
                const auto through = ShortCircuitSolver::simulate_fault(changed, any);
                t.conn_tertiary = WindingConnection::DeltaLeading;
                sides[0].diff_elements[0].is_alpha_plane = false;
                VAIL_CHECK(ProtectionEngine::evaluate_relays(changed, sides, through)[0].element_ops.at(0).picked_up);
                t.conn_tertiary = third;
                sides[0].diff_elements[0].second_remote_relay_group_id = 2;
                VAIL_CHECK(look(any).silent_because == "R2 is not at another end of the same branch");
                sides[0].diff_elements[0].second_remote_relay_group_id = 3;
                sides[2].in_service = false;
                VAIL_CHECK(look(any).silent_because == "R3 is out of service");
            }
        }
    }

    // The alpha plane restrains in the sector around 180 degrees that the setting names.
    auto& plane = pair[0].diff_elements[0];
    pair[1].in_service = true;
    plane.is_alpha_plane = true;
    VAIL_CHECK(!seen(pair, FaultSpec::bus_fault(3, FaultType::LLLG)));
    VAIL_CHECK(seen(pair, FaultSpec::sliding_fault(1, 50.0, FaultType::LLLG)));
}

void run_stepped_event_tests() {
    const NetworkModel net = benchmarks::create_aspen_benchmark_6bus();
    const auto event = ProtectionEngine::run_stepped_event(net, benchmarks::create_aspen_benchmark_relays(), FaultSpec::sliding_fault(1, 85.0, FaultType::LG_A));
    // Zone 1 at one end is gone after 0.05 s. Zone 2 at the other end was timing all along, so its 0.3 s do not start again.
    VAIL_CHECK(event.fault_isolated);
    VAIL_CHECK_NEAR(event.total_clearing_time_sec, 0.35, 1e-6);
    for (std::size_t i = 1; i < event.timeline.size(); ++i) VAIL_CHECK(event.timeline[i - 1].time_sec <= event.timeline[i].time_sec);
}

void run_import_tests() {
    NetworkModel net(200.0, 50.0);
    net.add_bus({1, "ONE", 138.0, BusType::Slack, 1, 1, 0, 1.0, 0.0});
    net.add_bus({2, "TWO", 138.0, BusType::PQ, 1, 1, 0, 1.0, 0.0});
    TransmissionLine l{};
    l.id = 1; l.bus_from = 1; l.bus_to = 2; l.circuit_id = "1";
    l.r1_pu = 0.01; l.x1_pu = 0.10; l.r0_pu = 0.07; l.x0_pu = 0.42; l.b0_pu = 0.01;
    net.add_line(l);
    const std::string raw = io::PsseRawSeqIO::to_raw_string(net);
    const auto back = io::PsseRawSeqIO::from_raw_and_seq_strings(raw, io::PsseRawSeqIO::to_seq_string(net));
    VAIL_CHECK(back.base_mva() == 200.0 && back.frequency_hz() == 50.0);
    VAIL_CHECK_NEAR(back.lines()[0].r0_pu, 0.07, 1e-9);
    VAIL_CHECK_NEAR(back.lines()[0].x0_pu, 0.42, 1e-9);

    // A broken file leaves the study alone, and does not end the program.
    const auto path = (std::filesystem::temp_directory_path() / "vail_broken.raw").string();
    std::string broken = raw;
    broken.replace(broken.find("138.0"), 5, "abcde");
    std::ofstream(path) << broken;
    auto* session = vail_create_session(100.0, 60.0);
    VAIL_CHECK(session && vail_import_psse_raw(session, path.c_str(), nullptr) == 0);
    vail_destroy_session(session);
    std::filesystem::remove(path);
}

} // namespace

void run_protection_and_io_tests() {
    run_direction_tests();
    run_differential_tests();
    run_stepped_event_tests();
    run_import_tests();

    using namespace vail::protection;

    // 1. Overcurrent TCC Curve Formula & Tabular Interpolation Test
    OvercurrentElement oc{};
    oc.id = "51P";
    oc.curve = TCCCurveType::IEEE_VeryInverse_U2;
    oc.pickup_sec_amps = 5.0;
    oc.time_dial = 2.0;

    // At M = 0.9 (< 1.0), should not pick up
    VAIL_CHECK(!oc.compute_curve_time_sec(0.90).has_value());

    // At M = 5.0, IEEE U2 formula: t = TD * (19.61 / (5^2 - 1) + 0.491) = 2.0 * (19.61 / 24 + 0.491) = 2.616167 s
    const auto t_u2 = oc.compute_curve_time_sec(5.0);
    VAIL_CHECK(t_u2.has_value());
    VAIL_CHECK_NEAR(*t_u2, 2.0 * (19.61 / 24.0 + 0.491), 1e-5);

    // Custom Tabular Log-Log Interpolation Test
    OvercurrentElement oc_tab{};
    oc_tab.curve = TCCCurveType::CustomTabular;
    oc_tab.tabular_points = {{2.0, 4.0}, {8.0, 1.0}}; // log-log slope = -1 => at M = 4.0, t = 2.0 s
    const auto t_tab = oc_tab.compute_curve_time_sec(4.0);
    VAIL_CHECK(t_tab.has_value());
    VAIL_CHECK_NEAR(*t_tab, 2.0, 1e-6);

    // 2. SELogic Boolean Equation Evaluator Test
    std::unordered_map<std::string, bool> vars = {
        {"Z1P", false},
        {"Z1G", false},
        {"Z2G", true},
        {"RX_PERM", true},
        {"BLOCK", false}
    };
    VAIL_CHECK(SELogicEvaluator::evaluate("Z1P OR Z1G OR (Z2G AND RX_PERM AND NOT BLOCK)", vars));
    vars["BLOCK"] = true;
    VAIL_CHECK(!SELogicEvaluator::evaluate("Z1P OR Z1G OR (Z2G AND RX_PERM AND NOT BLOCK)", vars));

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
    VAIL_CHECK(mho.is_impedance_inside(phasor_deg(5.0, 80.0)));
    // 12.0 Ohms at 80 deg is outside 10.0 Ohm Mho circle
    VAIL_CHECK(!mho.is_impedance_inside(phasor_deg(12.0, 80.0)));
    // Reverse fault at -100 deg is outside forward Mho circle
    VAIL_CHECK(!mho.is_impedance_inside(phasor_deg(3.0, -100.0)));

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
    VAIL_CHECK(step_l1.fault_isolated);
    VAIL_CHECK(step_l1.total_steps >= 2);
    VAIL_CHECK(step_l1.total_clearing_time_sec > 0.30);

    // 4B. Fault at 85% of Line 2 (POTT Pilot Scheme enabled):
    // Both RG3 and RG4 see forward fault in Z2G/Z1G, exchange POTT permissive (16 ms), and clear in 1 step!
    const auto step_l2 = ProtectionEngine::run_stepped_event(
        net, relays,
        shortcircuit::FaultSpec::sliding_fault(2, 85.0, shortcircuit::FaultType::LG_A),
        sc_opts);
    VAIL_CHECK(step_l2.fault_isolated);
    VAIL_CHECK(step_l2.total_clearing_time_sec < 0.10);

    // 5. IEEE C37.010 Breaker Duty & IEEE 1584-2018 Arc-Flash Analysis
    std::vector<shortcircuit::BreakerRatingSpec> brks = {
        {1, "BRK_SUBB_138", 3, 138.0, 40.0, 2.0},
        {2, "BRK_SUBB_230", 4, 230.0, 50.0, 2.0}
    };
    const auto duty_res = shortcircuit::BreakerDutyAnalyzer::evaluate_breaker_duty(net, brks, sc_opts);
    VAIL_CHECK(duty_res.size() == 2);
    VAIL_CHECK(duty_res[0].interrupting_duty_ka > 0.0);
    VAIL_CHECK(duty_res[0].momentary_asym_ka > duty_res[0].max_sym_ka);

    const auto af_res = shortcircuit::BreakerDutyAnalyzer::evaluate_arc_flash_ieee1584(
        net, 3, step_l2.total_clearing_time_sec, 36.0, 152.0, sc_opts);
    VAIL_CHECK(af_res.incident_energy_cal_cm2 > 0.0);
    VAIL_CHECK(af_res.arc_flash_boundary_inches > 0.0);

    // 6. Model I/O Round-Trip Tests (JSON, ASPEN .DXT, PSS/E .RAW+.SEQ, and COMTRADE)
    const std::string json_str = io::JsonModelIO::to_json_string(net, relays);
    const auto bundle_json = io::JsonModelIO::from_json_string(json_str);
    VAIL_CHECK(bundle_json.network.buses().size() == net.buses().size());
    VAIL_CHECK(bundle_json.network.lines().size() == net.lines().size());
    VAIL_CHECK(bundle_json.network.mutuals().size() == net.mutuals().size());

    const std::string dxt_str = io::AspenDxtIO::to_dxt_string(net, relays);
    const auto bundle_dxt = io::AspenDxtIO::from_dxt_string(dxt_str);
    VAIL_CHECK(bundle_dxt.network.buses().size() == net.buses().size());
    VAIL_CHECK(bundle_dxt.relay_groups.size() == relays.size());

    const std::string raw_str = io::PsseRawSeqIO::to_raw_string(net);
    const std::string seq_str = io::PsseRawSeqIO::to_seq_string(net);
    const auto net_psse = io::PsseRawSeqIO::from_raw_and_seq_strings(raw_str, seq_str);
    VAIL_CHECK(net_psse.buses().size() == net.buses().size());

    const auto f_res = shortcircuit::ShortCircuitSolver::simulate_fault(
        net, shortcircuit::FaultSpec::bus_fault(3, shortcircuit::FaultType::LG_A), sc_opts);
    const auto [cfg_str, dat_str] = io::ComtradeWriter::generate_comtrade_strings(net, f_res, 1);
    VAIL_CHECK(cfg_str.find("VAIL_SUBSTATION") != std::string::npos);
    VAIL_CHECK(dat_str.size() > 1000);

    // 7. Phase 3 C ABI Shared Library (vail_c_api) Verification
    VailSessionHandle c_sess = vail_create_benchmark_6bus_session();
    VAIL_CHECK(c_sess != nullptr);
    VAIL_CHECK(vail_get_bus_count(c_sess) == static_cast<int32_t>(net.buses().size()));
    VAIL_CHECK(vail_get_line_count(c_sess) == static_cast<int32_t>(net.lines().size()));

    int32_t pf_iters = 0;
    double pf_mismatch = 1.0;
    VAIL_CHECK(vail_solve_power_flow(c_sess, 0, 50, 1e-8, &pf_iters, &pf_mismatch) == 1);
    VAIL_CHECK(pf_mismatch < 1e-6);

    double c_ia = 0.0, c_ib = 0.0, c_ic = 0.0, c_i3i0 = 0.0;
    double c_z1r = 0.0, c_z1x = 0.0, c_z0r = 0.0, c_z0x = 0.0, c_xr = 0.0;
    VAIL_CHECK(vail_simulate_bus_fault(c_sess, 3, 2, 0.0, 0.0, 0,
                                       &c_ia, &c_ib, &c_ic, &c_i3i0,
                                       &c_z1r, &c_z1x, &c_z0r, &c_z0x, &c_xr) == 1);
    VAIL_CHECK_NEAR(c_ia, std::abs(f_res.i_fault_abc_amps.a), 1e-2);

    int32_t se_isolated = 0;
    int32_t se_steps = 0;
    double se_time = 0.0;
    VailSteppedEventRecord se_records[16]{};
    const int32_t num_events = vail_run_stepped_event(
        c_sess, 2, 85.0, 2, 0, &se_isolated, &se_steps, &se_time, se_records, 16);
    VAIL_CHECK(num_events > 0);
    VAIL_CHECK(se_isolated == 1);
    VAIL_CHECK_NEAR(se_time, step_l2.total_clearing_time_sec, 1e-5);

    double batch_i[3] = {0.0, 0.0, 0.0};
    double batch_time_ms = 0.0;
    const int32_t batch_buses[3] = {2, 3, 4};
    const int32_t batch_types[3] = {0, 2, 5};
    const double batch_rf[3] = {0.0, 0.0, 0.0};
    const double batch_xf[3] = {0.0, 0.0, 0.0};
    VAIL_CHECK(vail_run_gpu_batch_fault_sweep(
        c_sess, 3, batch_buses, batch_types, batch_rf, batch_xf, 1, batch_i, &batch_time_ms) == 3);
    VAIL_CHECK(batch_i[1] > 1.0);

    vail_destroy_session(c_sess);
}

} // namespace vail::tests
