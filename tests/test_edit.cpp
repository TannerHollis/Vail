#include "test_harness.hpp"

#include <vale/core/benchmarks.hpp>
#include <vale/edit/diagram.hpp>
#include <vale/edit/study_edit.hpp>
#include <vale/powerflow/power_flow_solver.hpp>
#include <vale/shortcircuit/short_circuit_solver.hpp>

#include <algorithm>
#include <array>
#include <map>

namespace vale::tests {

namespace {

edit::Study sample() {
    return {benchmarks::create_aspen_benchmark_6bus(), benchmarks::create_aspen_benchmark_relays(), {}};
}

bool right_angles(const std::vector<DiagramPoint>& path) {
    for (std::size_t i = 1; i < path.size(); ++i) {
        if (std::abs(path[i].x - path[i - 1].x) > 0.01 && std::abs(path[i].y - path[i - 1].y) > 0.01) return false;
    }
    return true;
}

bool blocked(const NetworkModel& net) {
    const auto issues = edit::check(net);
    return std::any_of(issues.begin(), issues.end(), [](const edit::Issue& i) { return i.blocks_solution; });
}

/// Number of places where two different branches are drawn on top of each other.
int shared_runs(const NetworkModel& net) {
    const auto lanes = diagram::choose_lanes(net);
    std::vector<std::vector<DiagramPoint>> paths;
    const auto add = [&](int id, int from, int to, const BranchGraphic& g, const std::map<int, int>& chosen) {
        const Bus& a = net.bus_by_id(from);
        const Bus& b = net.bus_by_id(to);
        const auto lane = chosen.find(id);
        paths.push_back(diagram::route(diagram::bar_point(a, g.from_offset), a.bar_vertical, diagram::bar_point(b, g.to_offset),
                                       b.bar_vertical, g.bends, lane == chosen.end() ? 0 : lane->second));
    };
    for (const auto& l : net.lines()) add(l.id, l.bus_from, l.bus_to, l.graphic, lanes.lines);
    for (const auto& x : net.transformers_2w()) add(x.id, x.bus_primary, x.bus_secondary, x.graphic, lanes.transformers);

    const auto overlap = [](Real a, Real b, Real c, Real d) { return std::min(std::max(a, b), std::max(c, d)) - std::max(std::min(a, b), std::min(c, d)); };
    int count = 0;
    for (std::size_t i = 0; i < paths.size(); ++i) {
        for (std::size_t j = i + 1; j < paths.size(); ++j) {
            for (std::size_t m = 1; m < paths[i].size(); ++m) {
                for (std::size_t n = 1; n < paths[j].size(); ++n) {
                    const auto [a, b, c, d] = std::array{paths[i][m - 1], paths[i][m], paths[j][n - 1], paths[j][n]};
                    const bool upright = a.x == b.x && c.x == d.x && std::abs(a.x - c.x) < 5.0 && overlap(a.y, b.y, c.y, d.y) > 1.0;
                    const bool level = a.y == b.y && c.y == d.y && std::abs(a.y - c.y) < 5.0 && overlap(a.x, b.x, c.x, d.x) > 1.0;
                    if (upright || level) ++count;
                }
            }
        }
    }
    return count;
}

} // namespace

void run_edit_tests() {
    using edit::Kind;

    // Automatic routes are orthogonal for every bar orientation, and parallel lanes do not coincide.
    for (const bool a : {false, true}) {
        for (const bool b : {false, true}) {
            for (const DiagramPoint to : {DiagramPoint{300, 200}, DiagramPoint{-300, 0}, DiagramPoint{10, 200}, DiagramPoint{200, 10}}) {
                const auto path = diagram::route({0, 0}, a, to, b, {});
                VALE_CHECK(right_angles(path));
                VALE_CHECK(path.front() == (DiagramPoint{0, 0}) && path.back() == to);
            }
        }
    }
    VALE_CHECK(diagram::route({0, 0}, true, {300, 200}, true, {}, 0)[1] != diagram::route({0, 0}, true, {300, 200}, true, {}, 1)[1]);
    VALE_CHECK(diagram::route({0, 0}, true, {300, 0}, true, {{50, 70}}).size() == 3);

    std::vector<DiagramPoint> bends{{100, 0}, {100, 200}};
    diagram::follow_terminal(bends, true, {0, 0}, {-20, 30});
    diagram::follow_terminal(bends, false, {300, 200}, {300, 170});
    VALE_CHECK(bends == (std::vector<DiagramPoint>{{100, 30}, {100, 170}}));
    VALE_CHECK(diagram::simplified_bends({{0, 0}, {50, 0}, {100, 0}, {100, 0}, {100, 80}, {200, 80}}) ==
               (std::vector<DiagramPoint>{{100, 0}, {100, 80}}));

    // First-time placement gives everything on a bus its own spot on the bar, and is stable afterwards.
    edit::Study s = sample();
    diagram::place_missing(s.network);
    for (const auto& b : s.network.buses()) {
        std::vector<Real> used;
        const auto use = [&](int bus, Real offset) {
            if (bus != b.id) return;
            VALE_CHECK(std::abs(offset) <= 0.5 * b.bar_length);
            VALE_CHECK(std::find(used.begin(), used.end(), offset) == used.end());
            used.push_back(offset);
        };
        for (const auto& l : s.network.lines()) { use(l.bus_from, l.graphic.from_offset); use(l.bus_to, l.graphic.to_offset); }
        for (const auto& x : s.network.transformers_2w()) {
            use(x.bus_primary, x.graphic.from_offset);
            use(x.bus_secondary, x.graphic.to_offset);
        }
        for (const auto& e : s.network.loads()) use(e.bus_id, e.graphic.offset);
        for (const auto& e : s.network.generators()) use(e.bus_id, e.graphic.offset);
        for (const auto& e : s.network.ibrs()) use(e.bus_id, e.graphic.offset);
        for (const auto& e : s.network.shunts()) use(e.bus_id, e.graphic.offset);
    }
    VALE_CHECK(shared_runs(s.network) == 0);
    NetworkModel ieee14 = benchmarks::create_ieee14_protection_benchmark();
    diagram::place_missing(ieee14);
    VALE_CHECK(shared_runs(ieee14) == 0);

    const std::string drawn = io::JsonModelIO::to_json_string(s.network, s.relay_groups);
    diagram::place_missing(s.network);
    VALE_CHECK(io::JsonModelIO::to_json_string(s.network, s.relay_groups) == drawn);

    // Deleting a line takes its coupling and relays with it and leaves no dangling references.
    edit::Study cut = s;
    edit::remove(cut, {{Kind::Line, 1}});
    VALE_CHECK(cut.network.mutuals().empty());
    VALE_CHECK(cut.relay_groups.size() == 2);
    for (const auto& rg : cut.relay_groups) {
        for (const auto& z : rg.distance_zones) VALE_CHECK(z.mutual_parallel_line_id != 1);
    }
    (void)io::JsonModelIO::from_json_string(io::JsonModelIO::to_json_string(cut.network, cut.relay_groups));

    // Every bus can be deleted, leaving an empty study.
    std::vector<edit::Ref> all;
    for (const auto& b : s.network.buses()) all.push_back({Kind::Bus, b.id});
    edit::Study empty = s;
    edit::remove(empty, all);
    VALE_CHECK(empty.network.buses().empty() && empty.network.lines().empty() && empty.relay_groups.empty());
    VALE_CHECK(blocked(empty.network));

    // Copying two buses brings what is on and between them, but not branches leading elsewhere.
    const edit::Study clip = edit::extract(s, {{Kind::Bus, 2}, {Kind::Bus, 3}});
    VALE_CHECK(clip.network.lines().size() == 2 && clip.network.mutuals().size() == 1);
    VALE_CHECK(clip.network.transformers_2w().empty());
    VALE_CHECK(clip.network.loads().size() == 1 && clip.network.shunts().size() == 1);
    edit::Study doubled = s;
    const auto added = edit::paste(doubled, clip, 40.0, 60.0);
    VALE_CHECK(added.size() == 6);
    for (const auto& r : added) VALE_CHECK(edit::exists(doubled.network, r) && !edit::exists(s.network, r));
    VALE_CHECK(doubled.network.buses().back().pos_y == s.network.bus_by_id(3).pos_y + 60.0);
    (void)io::JsonModelIO::from_json_string(io::JsonModelIO::to_json_string(doubled.network, doubled.relay_groups));
    VALE_CHECK(blocked(doubled.network)); // the copy is an island

    // Changing the MVA base does not change physical results.
    NetworkModel a = s.network;
    NetworkModel b = s.network;
    edit::rebase_mva(b, 250.0);
    const auto fault = shortcircuit::FaultSpec::bus_fault(3, shortcircuit::FaultType::LG_A);
    const auto fa = shortcircuit::ShortCircuitSolver::simulate_fault(a, fault, {});
    const auto fb = shortcircuit::ShortCircuitSolver::simulate_fault(b, fault, {});
    VALE_CHECK_NEAR(std::abs(fa.i_fault_abc_amps.a), std::abs(fb.i_fault_abc_amps.a), 1e-3);
    const auto pa = powerflow::PowerFlowSolver::solve(a);
    const auto pb = powerflow::PowerFlowSolver::solve(b);
    for (std::size_t i = 0; i < pa.bus_results.size(); ++i) {
        VALE_CHECK_NEAR(pa.bus_results[i].v_mag_pu, pb.bus_results[i].v_mag_pu, 1e-6);
    }

    // Fault data checks: equipment is drawn with no impedance until the user enters it.
    for (const auto& net : {s.network, benchmarks::create_ieee14_protection_benchmark()}) {
        VALE_CHECK(edit::check_fault_data(net, true).empty());
    }
    NetworkModel unfinished = s.network;
    unfinished.lines_mut()[0].r0_pu = unfinished.lines_mut()[0].x0_pu = 0.0;
    VALE_CHECK(edit::check_fault_data(unfinished, false).empty());
    VALE_CHECK(edit::check_fault_data(unfinished, true).size() == 1);
    unfinished.generators_mut()[0].xd_sub_pu = 0.0;
    VALE_CHECK(edit::check_fault_data(unfinished, false).size() == 1);
    for (auto& g : unfinished.generators_mut()) g.in_service = false;
    VALE_CHECK(edit::check_fault_data(unfinished, false).size() == 1);

    // Model checks.
    VALE_CHECK(edit::line_connected(s.network, 2) == (std::set<int>{2, 3, 6}));
    VALE_CHECK(!blocked(s.network));
    NetworkModel bad = s.network;
    bad.lines_mut()[2].in_service = false; // strands bus 5
    VALE_CHECK(blocked(bad));
    bad = s.network;
    bad.buses_mut()[0].type = BusType::PQ;
    VALE_CHECK(blocked(bad));
    bad = s.network;
    bad.lines_mut()[0].r1_pu = bad.lines_mut()[0].x1_pu = 0.0;
    VALE_CHECK(blocked(bad));
}

} // namespace vale::tests
