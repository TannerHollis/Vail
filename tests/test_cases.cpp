#include "test_harness.hpp"

#include <vail/core/benchmarks.hpp>
#include <vail/edit/records.hpp>
#include <vail/study/run.hpp>

#include <algorithm>

namespace vail::tests {

namespace {

edit::Study sample_with_cases() {
    edit::Study s{benchmarks::create_aspen_benchmark_6bus(), {}, {}};
    study::PowerFlowCase peak;
    peak.id = 1;
    peak.name = "Peak";
    peak.load_scale = 1.15;
    peak.outages = {{Kind::Line, 2}, {Kind::Inverter, 1}};
    peak.tolerance_pu = 1e-7;
    peak.method = powerflow::PowerFlowMethod::FastDecoupled;
    s.cases.power_flow.push_back(peak);

    study::FaultCase middle;
    middle.id = 1;
    middle.name = "Mid-line";
    middle.where = shortcircuit::FaultLocationKind::SlidingLine;
    middle.line_id = 1;
    middle.percent = 30.0;
    middle.type = shortcircuit::FaultType::LG_B;
    middle.r_ohm = 5.0;
    middle.outages = {{Kind::Line, 2}};
    s.cases.fault.push_back(middle);

    study::FaultCase bus;
    bus.id = 2;
    bus.name = "Bus 3";
    bus.bus_id = 3;
    s.cases.fault.push_back(bus);
    edit::derive_identities(s);
    return s;
}

bool refused(const std::string& text) {
    try {
        (void)io::JsonModelIO::from_json_string(text);
    } catch (const std::runtime_error&) {
        return true;
    }
    return false;
}

void check_file() {
    const auto s = sample_with_cases();
    const std::string text = io::JsonModelIO::to_json_string(s);
    const auto back = io::JsonModelIO::from_json_string(text);
    VAIL_CHECK(io::JsonModelIO::to_json_string(back) == text);
    VAIL_CHECK(back.cases.power_flow[0].outages == s.cases.power_flow[0].outages);
    VAIL_CHECK(back.cases.fault[0].type == shortcircuit::FaultType::LG_B);

    // Files from before cases existed still open.
    std::string older = io::JsonModelIO::to_json_string(s.network);
    const auto version = older.find("\"version\": 7");
    VAIL_CHECK(version != std::string::npos);
    older.replace(version, 12, "\"version\": 2");
    older.replace(older.find("power_flow_cases"), 16, "unknown_to_vail_");
    VAIL_CHECK(io::JsonModelIO::from_json_string(older).cases.power_flow.empty());

    auto broken = s;
    broken.cases.fault[1].bus_id = 99;
    VAIL_CHECK(refused(io::JsonModelIO::to_json_string(broken)));
    broken = s;
    broken.cases.power_flow[0].outages.push_back({Kind::Load, 99});
    VAIL_CHECK(refused(io::JsonModelIO::to_json_string(broken)));
    broken = s;
    broken.cases.power_flow[0].outages.push_back({Kind::Bus, 3});
    VAIL_CHECK(refused(io::JsonModelIO::to_json_string(broken)));
    broken = s;
    broken.cases.fault[1].id = 1;
    VAIL_CHECK(refused(io::JsonModelIO::to_json_string(broken)));
}

void check_editing() {
    auto s = sample_with_cases();
    edit::remove(s, {{Kind::Line, 2}});
    VAIL_CHECK(s.cases.power_flow[0].outages == std::vector<Ref>({{Kind::Inverter, 1}}));
    VAIL_CHECK(s.cases.fault.size() == 2 && s.cases.fault[0].outages.empty());
    edit::remove(s, {{Kind::Line, 1}});
    VAIL_CHECK(s.cases.fault.size() == 1 && s.cases.fault[0].name == "Bus 3");

    VAIL_CHECK(!edit::renumber_bus(s, 3, 4));
    VAIL_CHECK(edit::renumber_bus(s, 3, 300));
    VAIL_CHECK(s.cases.fault[0].bus_id == 300 && s.network.bus_index(300));
    (void)io::JsonModelIO::from_json_string(io::JsonModelIO::to_json_string(s));
    edit::remove(s, {{Kind::Bus, 300}});
    VAIL_CHECK(s.cases.fault.empty());
}

void check_running() {
    const auto s = sample_with_cases();
    const auto flow = study::run(s.network, s.cases.power_flow[0]);
    VAIL_CHECK(flow.result && flow.result->converged);
    auto same = s.network;
    for (auto& l : same.loads_mut()) { l.p_mw *= 1.15; l.q_mvar *= 1.15; }
    same.lines_mut()[1].in_service = false;
    same.ibrs_mut()[0].in_service = false;
    const auto expected_flow = powerflow::PowerFlowSolver::solve(same);
    VAIL_CHECK_NEAR(flow.result->total_load_mw, expected_flow.total_load_mw, 1e-3);
    VAIL_CHECK_NEAR(flow.result->total_loss_mw, expected_flow.total_loss_mw, 1e-3);
    for (const auto& b : flow.result->branch_results) VAIL_CHECK(b.is_transformer || b.branch_id != 2);
    VAIL_CHECK(s.network.lines()[1].in_service); // the study itself is untouched

    // The same conditions made by hand give the same answer.
    auto by_hand = s.network;
    by_hand.lines_mut()[1].in_service = false;
    const auto fault = study::run(s.network, s.cases.fault[0]);
    auto spec = shortcircuit::FaultSpec::sliding_fault(1, 30.0, shortcircuit::FaultType::LG_B);
    spec.use_physical_ohms = true;
    spec.r_fault_ohms = 5.0;
    const auto expected = shortcircuit::ShortCircuitSolver::simulate_fault(by_hand, spec);
    VAIL_CHECK(fault.result.has_value());
    VAIL_CHECK_NEAR(fault.result->max_phase_fault_amps, expected.max_phase_fault_amps, 1e-9);

    auto impossible = s.cases.fault[0];
    impossible.outages = {{Kind::Line, 1}};
    const auto none = study::run(s.network, impossible);
    VAIL_CHECK(!none.result && !none.problem.empty());
    auto empty = s.cases.power_flow[0];
    empty.outages.clear();
    const auto nothing = study::run(NetworkModel{}, empty);
    VAIL_CHECK(!nothing.result && !nothing.issues.empty());
}

} // namespace

void run_case_tests() {
    check_file();
    check_editing();
    check_running();
}

} // namespace vail::tests
