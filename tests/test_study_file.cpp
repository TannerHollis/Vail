#include "test_harness.hpp"

#include <vail/core/benchmarks.hpp>
#include <vail/edit/records.hpp>
#include <vail/io/model_io.hpp>
#include <vail/powerflow/power_flow_solver.hpp>
#include <vail/protection/stepped_event.hpp>

#include <filesystem>

namespace vail::tests {

namespace {

bool rejects(const std::string& text) {
    try {
        (void)io::JsonModelIO::from_json_string(text);
        return false;
    } catch (const std::runtime_error&) {
        return true;
    }
}

} // namespace

void run_study_file_tests() {
    NetworkModel net = benchmarks::create_aspen_benchmark_6bus();
    auto relays = benchmarks::create_aspen_benchmark_relays();

    // Values the old format lost, plus text that needs escaping and numbers that need full precision.
    net.buses_mut()[0].name = "GEN \"A\" \\ \xC3\x89t\xC3\xA9";
    net.lines_mut()[0].r1_pu = 0.1 + 0.2;
    net.lines_mut()[0].breaker_to_closed = {true, false, true};
    net.lines_mut()[0].graphic = {12.5, -20.0, {{100.0, 40.0}, {300.0, 40.0}}, true};
    net.transformers_2w_mut()[0].tap_primary_pu = 0.975;
    net.transformers_2w_mut()[0].ultc_enabled = true;
    net.transformers_2w_mut()[0].controlled_bus = 2;
    Transformer3W x3{};
    x3.name = "T3";
    x3.bus_primary = 4; x3.bus_secondary = 3; x3.bus_tertiary = 1;
    x3.z0_t_pu = {0.001, 0.2};
    x3.graphic.center = {500.0, 600.0};
    net.add_transformer_3w(x3);
    relays[0].oc_elements[0].tabular_points = {{2.0, 4.0}, {8.0, 1.0}};
    relays[0].pilot_scheme.custom_trip_equation = "Z1P OR (Z2G AND RX_PERM)";
    relays[0].distance_zones[1].enabled_by = relays[0].oc_elements[0].id;
    relays[0].distance_zones[1].trips = false;

    io::SystemStudyBundle whole{net, relays, {}, {}};
    edit::derive_identities(whole); // reading gives them to what has none
    const std::string text = io::JsonModelIO::to_json_string(whole);
    const auto back = io::JsonModelIO::from_json_string(text);
    const auto& n = back.network;
    VAIL_CHECK(back.warnings.empty());
    VAIL_CHECK(io::JsonModelIO::to_json_string(n, back.relay_groups) == text);

    VAIL_CHECK(n.loads().size() == net.loads().size());
    VAIL_CHECK(n.shunts().size() == net.shunts().size());
    VAIL_CHECK(n.ibrs().size() == net.ibrs().size());
    VAIL_CHECK(n.substations().size() == net.substations().size());
    VAIL_CHECK(n.buses()[0].name == net.buses()[0].name);
    VAIL_CHECK(n.lines()[0].r1_pu == net.lines()[0].r1_pu);
    VAIL_CHECK(n.lines()[0].breaker_to_closed == net.lines()[0].breaker_to_closed);
    VAIL_CHECK(n.lines()[0].graphic.bends == net.lines()[0].graphic.bends);
    VAIL_CHECK(n.transformers_2w()[0].tap_primary_pu == 0.975);
    VAIL_CHECK(n.transformers_2w()[1].has_buried_tertiary_delta);
    VAIL_CHECK(n.transformers_2w()[1].x0_tertiary_pu == 0.12);
    VAIL_CHECK(n.transformers_3w().size() == 1);
    VAIL_CHECK(n.transformers_3w()[0].z0_t_pu == x3.z0_t_pu);
    VAIL_CHECK(n.transformers_3w()[0].graphic.center == x3.graphic.center);
    VAIL_CHECK(back.relay_groups.size() == relays.size());
    VAIL_CHECK(back.relay_groups[0].distance_zones.size() == relays[0].distance_zones.size());
    VAIL_CHECK(back.relay_groups[0].distance_zones[2].reach_ohms == relays[0].distance_zones[2].reach_ohms);
    VAIL_CHECK(back.relay_groups[0].oc_elements[0].tabular_points == relays[0].oc_elements[0].tabular_points);
    VAIL_CHECK(back.relay_groups[0].distance_zones[1].enabled_by == relays[0].oc_elements[0].id && !back.relay_groups[0].distance_zones[1].trips);
    VAIL_CHECK(back.relay_groups[0].pilot_scheme.custom_trip_equation == relays[0].pilot_scheme.custom_trip_equation);

    // Reopened studies must give the same answers, not merely the same counts.
    {
        NetworkModel before = benchmarks::create_aspen_benchmark_6bus();
        const auto groups = benchmarks::create_aspen_benchmark_relays();
        auto after = io::JsonModelIO::from_json_string(io::JsonModelIO::to_json_string(before, groups));
        const auto fault = shortcircuit::FaultSpec::sliding_fault(1, 85.0, shortcircuit::FaultType::LG_A);
        const auto ev_a = protection::ProtectionEngine::run_stepped_event(before, groups, fault, {});
        const auto ev_b = protection::ProtectionEngine::run_stepped_event(after.network, after.relay_groups, fault, {});
        VAIL_CHECK(ev_a.timeline.size() == ev_b.timeline.size());
        VAIL_CHECK(ev_a.total_clearing_time_sec == ev_b.total_clearing_time_sec);
        const auto pf_a = powerflow::PowerFlowSolver::solve(before);
        const auto pf_b = powerflow::PowerFlowSolver::solve(after.network);
        VAIL_CHECK(pf_a.converged && pf_b.converged);
        for (std::size_t i = 0; i < pf_a.bus_results.size(); ++i) {
            VAIL_CHECK(pf_a.bus_results[i].v_mag_pu == pf_b.bus_results[i].v_mag_pu);
            VAIL_CHECK(pf_a.bus_results[i].v_ang_deg == pf_b.bus_results[i].v_ang_deg);
        }
    }

    // Files from the first version open, with a warning about what they never contained.
    const auto old = io::JsonModelIO::from_json_string(
        R"({"base_mva": 100.0, "frequency_hz": 60.0,
            "buses": [{"id": 1, "name": "A", "base_kv": 138.0, "has_pos": 1}, {"id": 2, "name": "B", "base_kv": 138.0, "has_pos": 0}],
            "lines": [{"id": 1, "name": "L", "ckt": "2", "bus_from": 1, "bus_to": 2, "r1_pu": 0.01, "x1_pu": 0.08}],
            "relay_groups": [{"id": 1, "name": "RG", "branch_id": 1, "oc_count": 2}]})");
    VAIL_CHECK(!old.warnings.empty());
    VAIL_CHECK(old.network.buses()[0].has_position && !old.network.buses()[1].has_position);
    VAIL_CHECK(old.network.lines()[0].x2_pu == 0.08 && old.network.lines()[0].circuit_id == "2");

    // Relays used to have one CT and VT ratio for all their elements.
    const auto shared = io::JsonModelIO::from_json_string(
        R"({"format": "vail-study", "version": 4, "buses": [{"id": 1, "base_kv": 69.0}, {"id": 2, "base_kv": 69.0}],
            "lines": [{"id": 1, "bus_from": 1, "bus_to": 2, "x1_pu": 0.08}],
            "relay_groups": [{"id": 1, "branch_id": 1, "oc_elements": [{"id": "51P"}], "distance_zones": [{"id": "Z1P"}], "diff_elements": [{"id": "87L"}],
                "transformers": {"ct_primary_amps": 1200, "ct_secondary_amps": 1, "vt_primary_kv_ll": 69, "vt_secondary_v_ll": 120}}]})");
    const auto has_ratio = [](const protection::InstrumentTransformers& r) {
        return r.ct_primary_amps == 1200.0 && r.ct_secondary_amps == 1.0 && r.vt_primary_kv_ll == 69.0 && r.vt_secondary_v_ll == 120.0;
    };
    const auto& rg = shared.relay_groups[0];
    VAIL_CHECK(has_ratio(rg.oc_elements[0].transformers) && has_ratio(rg.distance_zones[0].transformers) && has_ratio(rg.diff_elements[0].transformers));

    // Damaged files are refused instead of opening as a partial network.
    VAIL_CHECK(rejects(""));
    VAIL_CHECK(rejects("{}"));
    VAIL_CHECK(rejects(text.substr(0, text.size() / 2)));
    VAIL_CHECK(rejects(R"({"format": "vail-study", "version": 99, "buses": []})"));
    VAIL_CHECK(!rejects(R"({"format": "vale-study", "version": 4, "buses": []})")); // as it was once spelled
    VAIL_CHECK(rejects(R"({"buses": [{"id": 1}, {"id": 1}]})"));
    VAIL_CHECK(rejects(R"({"buses": [{"id": 1}], "loads": [{"id": 1, "bus_id": 7}]})"));
    VAIL_CHECK(rejects(R"({"buses": [{"id": 1, "base_kv": "138"}]})"));

    // File round trip, including a non-ASCII name and overwriting an existing file.
    const auto path = std::filesystem::temp_directory_path() / std::filesystem::path(u8"vail_tést_study.json");
    const auto u8 = path.u8string();
    const std::string utf8(u8.begin(), u8.end());
    VAIL_CHECK(io::JsonModelIO::save_file(utf8, NetworkModel{}, {}));
    VAIL_CHECK(io::JsonModelIO::save_file(utf8, net, relays));
    const auto loaded = io::JsonModelIO::load_file(utf8);
    std::filesystem::remove(path);
    VAIL_CHECK(io::JsonModelIO::to_json_string(loaded.network, loaded.relay_groups) == text);

    // Renumbering and deleting keep every reference consistent.
    VAIL_CHECK(!net.renumber_bus(3, 4));
    VAIL_CHECK(net.renumber_bus(3, 300));
    VAIL_CHECK(!net.bus_index(3) && net.bus_by_id(300).name == "SUBB_138");
    VAIL_CHECK(net.transformers_3w()[0].bus_secondary == 300);
    VAIL_CHECK(io::JsonModelIO::fingerprint_text(
        io::JsonModelIO::from_json_string(io::JsonModelIO::to_json_string(net)).network) ==
        io::JsonModelIO::fingerprint_text(net));
    VAIL_CHECK(net.remove_bus(300));
    VAIL_CHECK(net.transformers_3w().empty() && net.mutuals().empty());
    (void)io::JsonModelIO::from_json_string(io::JsonModelIO::to_json_string(net));
}

} // namespace vail::tests
