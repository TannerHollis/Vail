// Open conductors, breakers on the sides of a transformer, inverters at low voltage, and roles in a pilot scheme.
#include "test_harness.hpp"

#include <vail/core/benchmarks.hpp>
#include <vail/edit/relay_edit.hpp>
#include <vail/edit/study_edit.hpp>
#include <vail/io/model_io.hpp>
#include <vail/powerflow/power_flow_solver.hpp>
#include <vail/protection/stepped_event.hpp>
#include <vail/shortcircuit/short_circuit_solver.hpp>
#include <vail/study/run.hpp>

#include <algorithm>

namespace vail::tests {

namespace {

using namespace protection;
using shortcircuit::FaultResult;
using shortcircuit::FaultSpec;
using shortcircuit::FaultType;
using shortcircuit::ShortCircuitOptions;
using shortcircuit::ShortCircuitSolver;

ShortCircuitOptions from_flow() {
    ShortCircuitOptions o;
    o.pre_fault = shortcircuit::PreFaultCondition::PowerFlow;
    return o;
}

NetworkModel solved(NetworkModel net) {
    powerflow::PowerFlowOptions options;
    options.tolerance_pu = 1e-11;
    VAIL_CHECK(powerflow::PowerFlowSolver::solve(net, options).converged);
    return net;
}

const shortcircuit::BranchFaultContribution& line_current(const FaultResult& r, int id) {
    return *std::find_if(r.branch_contributions.begin(), r.branch_contributions.end(), [id](const auto& b) { return !b.is_transformer && b.branch_id == id; });
}

/// A source, a line and a load, so that each sequence is one loop.
NetworkModel one_loop(bool grounded) {
    NetworkModel net(100.0, 60.0);
    net.add_bus({1, "A", 138.0, BusType::Slack});
    net.add_bus({2, "B", 138.0, BusType::PQ});
    Generator g{};
    g.bus_id = 1;
    g.xd_sub_pu = 0.1; g.x2_pu = 0.12; g.x0_pu = 0.05;
    net.add_generator(g);
    TransmissionLine l{};
    l.id = 1; l.bus_from = 1; l.bus_to = 2;
    l.r1_pu = l.r2_pu = 0.01; l.x1_pu = l.x2_pu = 0.1; l.r0_pu = 0.03; l.x0_pu = 0.3;
    net.add_line(l);
    Load load{};
    load.id = 1; load.bus_id = 2; load.p_mw = 80.0; load.q_mvar = 30.0; load.grounded_wye = grounded;
    net.add_load(load);
    return solved(net);
}

void one_loop_by_hand() {
    for (const bool grounded : {true, false}) {
        const auto net = one_loop(grounded);
        const auto& b = net.bus_by_id(2);
        const Complex v2 = std::polar(b.v_mag_pu, b.v_ang_deg * kDegToRad);
        const Complex s{0.8, 0.3};
        const Complex load = std::norm(v2) / std::conj(s), before = std::conj(s / v2);
        const Complex z1 = Complex{0.01, 0.2} + load, z2 = Complex{0.01, 0.22} + load, z0 = Complex{0.03, 0.35} + load;
        const Complex e = before * z1; // what drives the loop
        for (const Real at : {5.0, 50.0, 95.0}) { // the place does not matter in a loop
            const auto one = ShortCircuitSolver::simulate_fault(net, FaultSpec::open_phase_fault(1, FaultType::Open1Phase_A, at), from_flow());
            VAIL_CHECK(one.success);
            const Complex i1 = grounded ? e / (z1 + z2 * z0 / (z2 + z0)) : e / (z1 + z2);
            VAIL_CHECK(std::abs(one.i_fault_012_pu.v1 - i1) < 1e-6);
            VAIL_CHECK(std::abs(one.i_fault_abc_pu.a) < 1e-9);
            if (!grounded) VAIL_CHECK(std::abs(one.i_fault_012_pu.v0) < 1e-9);
            const auto two = ShortCircuitSolver::simulate_fault(net, FaultSpec::open_phase_fault(1, FaultType::Open2Phase_BC, at), from_flow());
            VAIL_CHECK(two.success);
            VAIL_CHECK(std::abs(two.i_fault_abc_pu.b) < 1e-9 && std::abs(two.i_fault_abc_pu.c) < 1e-9);
            VAIL_CHECK(std::abs(two.i_fault_abc_pu.a - (grounded ? 3.0 * e / (z0 + z1 + z2) : Complex{})) < 1e-6);
            // Both ends of the line carry it, and the load gets the voltage that it makes there.
            const auto& line = line_current(one, 1);
            VAIL_CHECK(std::abs(line.i_from_012_pu.v1 - i1) < 1e-6 && std::abs(line.i_to_012_pu.v1 + i1) < 1e-6);
            VAIL_CHECK(std::abs(one.bus_states[*net.bus_index(2)].v_012_pu.v1 - i1 * load) < 1e-6);
        }
    }
}

void open_in_a_network() {
    const auto net = solved(benchmarks::create_aspen_benchmark_6bus());
    const struct { FaultType type; bool a, b, c; } types[] = {
        {FaultType::Open1Phase_A, true, false, false}, {FaultType::Open1Phase_B, false, true, false}, {FaultType::Open1Phase_C, false, false, true},
        {FaultType::Open2Phase_BC, false, true, true}, {FaultType::Open2Phase_CA, true, false, true}, {FaultType::Open2Phase_AB, true, true, false}};
    for (const auto& t : types) {
        const auto r = ShortCircuitSolver::simulate_fault(net, FaultSpec::open_phase_fault(1, t.type, 30.0), from_flow());
        VAIL_CHECK(r.success && r.inverters_settled);
        const auto& i = r.i_fault_abc_pu;
        VAIL_CHECK((std::abs(i.a) < 1e-9) == t.a && (std::abs(i.b) < 1e-9) == t.b && (std::abs(i.c) < 1e-9) == t.c);
        // Nothing is connected at bus 2 but the two lines and the transformer, so their currents add up to nothing.
        Seq012 sum{};
        for (const auto& b : r.branch_contributions) {
            for (const auto& [bus, at] : {std::pair{b.bus_from, b.i_from_012_pu}, {b.bus_to, b.i_to_012_pu}}) {
                if (bus == 2) sum.v0 += at.v0, sum.v1 += at.v1, sum.v2 += at.v2;
            }
        }
        // The power flow has the line in one piece, and two pieces hold its charging a little differently: a few hundredths of an ampere.
        VAIL_CHECK(std::abs(sum.v0) < 1e-6 && std::abs(sum.v1) < 5e-4 && std::abs(sum.v2) < 1e-6);
        // The line next to it takes over, and no voltage comes near that of a short circuit.
        VAIL_CHECK(std::abs(line_current(r, 2).i_from_012_pu.v1) > std::abs(line_current(r, 1).i_from_012_pu.v1));
        for (const auto& b : r.bus_states) VAIL_CHECK(std::abs(b.v_012_pu.v1) > 0.9);
    }

    // A sensitive ground element sees it, and none of the zones does.
    auto relays = benchmarks::create_aspen_benchmark_relays();
    OvercurrentElement ground{};
    ground.id = "50N";
    ground.quantity = OCQuantity::NeutralResidual3I0;
    ground.transformers = {800.0, 5.0, 138.0, 115.0};
    ground.pickup_sec_amps = 0.05;
    ground.curve = TCCCurveType::DefiniteTime;
    relays[0].oc_elements = {ground};
    const auto seen = ProtectionEngine::evaluate_relays(net, relays, ShortCircuitSolver::simulate_fault(net, FaultSpec::open_phase_fault(1), from_flow()));
    bool picked = false;
    for (const auto& op : seen[0].element_ops) {
        picked |= op.element_id == "50N" && op.picked_up;
        VAIL_CHECK(op.element_id[0] != 'Z' || !op.picked_up);
    }
    VAIL_CHECK(picked);

    // It needs a line to be in, and voltages to start from.
    auto wrong = FaultSpec::bus_fault(2, FaultType::Open1Phase_A);
    VAIL_CHECK(!ShortCircuitSolver::simulate_fault(net, wrong, from_flow()).success);
    study::FaultCase c;
    c.type = FaultType::Open1Phase_A;
    c.where = shortcircuit::FaultLocationKind::SeriesLine;
    c.line_id = 1;
    VAIL_CHECK(!study::run(net, c).result);
    c.from_power_flow = true;
    VAIL_CHECK(study::run(net, c).result);
    c.where = shortcircuit::FaultLocationKind::SlidingLine;
    VAIL_CHECK(!study::run(net, c).result);
}

bool stuck(const NetworkModel& net) {
    const auto issues = edit::check(net);
    return std::any_of(issues.begin(), issues.end(), [](const auto& i) { return i.blocks_solution; });
}

/// The sample network with a second transformer next to the first one.
NetworkModel two_transformers() {
    auto net = benchmarks::create_aspen_benchmark_6bus();
    auto second = net.transformers_2w()[0];
    second.id = 3;
    second.name = "SECOND";
    net.add_transformer_2w(second);
    return net;
}

Real amps(const NetworkModel& net, FaultType type) {
    return ShortCircuitSolver::simulate_fault(net, FaultSpec::bus_fault(2, type)).max_phase_fault_amps;
}

void transformer_breakers() {
    const auto closed = two_transformers();
    auto out = closed, low_open = closed, high_open = closed;
    out.transformers_2w_mut().back().in_service = false;
    low_open.transformers_2w_mut().back().breaker_secondary_closed = false;
    high_open.transformers_2w_mut().back().breaker_primary_closed = false;

    // Without the side of the source it carries nothing, but its wye winding still gives ground current a way back.
    VAIL_CHECK_NEAR(amps(low_open, FaultType::LLLG), amps(out, FaultType::LLLG), 1e-6);
    VAIL_CHECK(amps(low_open, FaultType::LG_A) > 1.01 * amps(out, FaultType::LG_A));
    for (const auto type : {FaultType::LLLG, FaultType::LG_A}) VAIL_CHECK_NEAR(amps(high_open, type), amps(out, type), 1e-6);

    auto flow = low_open;
    const auto r = powerflow::PowerFlowSolver::solve(flow);
    VAIL_CHECK(r.converged);
    for (const auto& b : r.branch_results) {
        if (b.is_transformer && b.branch_id == 3) VAIL_CHECK(std::abs(b.p_from_to_mw) < 1e-6 && std::abs(b.p_to_from_mw) < 1e-6);
    }

    // With the only other way open as well, the rest of the network has no swing bus.
    VAIL_CHECK(!stuck(low_open));
    auto split = low_open;
    split.transformers_2w_mut()[0].breaker_primary_closed = false;
    VAIL_CHECK(stuck(split));

    // Three windings: opening one leaves the other two connected as before.
    NetworkModel three(100.0, 60.0);
    three.add_bus({1, "HV", 230.0, BusType::Slack});
    three.add_bus({2, "MV", 138.0, BusType::PQ});
    three.add_bus({3, "LV", 13.8, BusType::PQ});
    Generator g{};
    g.bus_id = 1;
    g.xd_sub_pu = 0.1; g.x2_pu = 0.1; g.x0_pu = 0.05;
    three.add_generator(g);
    Transformer3W x{};
    x.bus_primary = 1; x.bus_secondary = 2; x.bus_tertiary = 3;
    x.z1_p_pu = x.z0_p_pu = {0.0, 0.05}; x.z1_s_pu = x.z0_s_pu = {0.0, 0.03}; x.z1_t_pu = x.z0_t_pu = {0.0, 0.15};
    x.conn_tertiary = WindingConnection::DeltaLagging;
    three.add_transformer_3w(x);
    const Real ground = amps(three, FaultType::LG_A), phase = amps(three, FaultType::LLLG);
    three.transformers_3w_mut()[0].breaker_tertiary_closed = false;
    VAIL_CHECK_NEAR(amps(three, FaultType::LG_A), ground, 1e-6); // the delta is still closed in itself
    VAIL_CHECK_NEAR(amps(three, FaultType::LLLG), phase, 1e-6);
    three.transformers_3w_mut()[0].breaker_primary_closed = false;
    VAIL_CHECK(three.transformers_3w()[0].joined_buses().size() < 2);

    // The file keeps them.
    edit::Study s{low_open, {}, {}};
    const auto back = io::JsonModelIO::from_json_string(io::JsonModelIO::to_json_string(s));
    VAIL_CHECK(!back.network.transformers_2w().back().breaker_secondary_closed && back.network.transformers_2w().back().breaker_primary_closed);
}

/// A relay opens its own side. One in a neutral has no side, so it opens all of them.
void stepped_event_at_a_transformer() {
    const auto net = benchmarks::create_aspen_benchmark_6bus();
    const auto fast = [&](int id, End end, OCQuantity quantity, Real delay) {
        RelayGroup rg{};
        rg.id = id;
        rg.name = "R" + std::to_string(id);
        rg.branch = {Kind::Transformer2W, 1};
        rg.end = end;
        rg.breaker_interrupt_time_sec = 0.05;
        OvercurrentElement e{};
        e.id = "50";
        e.quantity = quantity;
        e.transformers = {1000.0, 5.0, 0.0, 0.0};
        e.pickup_sec_amps = 0.5;
        e.curve = TCCCurveType::DefiniteTime;
        e.time_dial = delay;
        rg.oc_elements = {e};
        return rg;
    };
    const auto opened = [&](const std::vector<RelayGroup>& relays) {
        std::vector<std::pair<int, Real>> out;
        for (const auto& e : ProtectionEngine::run_stepped_event(net, relays, FaultSpec::sliding_fault(1, 50.0, FaultType::LG_A)).timeline) {
            if (e.event_type == SteppedEventType::BreakerOpened) out.emplace_back(e.relay_group_id, e.time_sec);
        }
        return out;
    };
    const auto low = fast(1, End::Second, OCQuantity::PhaseMaxABC, 0.1), neutral = fast(2, End::FirstNeutral, OCQuantity::NeutralResidual3I0, 1.0);
    const auto both = opened({low, neutral});
    VAIL_CHECK(both.size() == 2 && both[0].first == 1 && both[1].first == 2);
    VAIL_CHECK_NEAR(both[1].second, 1.05, 1e-6); // the wye winding feeds the fault until then
    // The other way round, nothing is left for the relay on the low side.
    auto quick = neutral, late = low;
    quick.oc_elements[0].time_dial = 0.1;
    late.oc_elements[0].time_dial = 1.0;
    const auto first = opened({late, quick});
    VAIL_CHECK(first.size() == 1 && first[0].first == 2);
}

void inverters_at_low_voltage() {
    auto net = benchmarks::create_aspen_benchmark_6bus();
    const auto supplies = [&](LowVoltageMode mode, int bus) {
        net.ibrs_mut()[0].low_voltage_mode = mode;
        const auto r = ShortCircuitSolver::simulate_fault(net, FaultSpec::bus_fault(bus, bus == 6 ? FaultType::LLLG : FaultType::LG_A));
        VAIL_CHECK(r.success);
        for (const auto& c : r.source_contributions) if (c.is_inverter) return std::abs(c.i_012_pu.v1);
        return 0.0;
    };
    const Real limit = 1.2 * 75.0 / 100.0;
    VAIL_CHECK_NEAR(supplies(LowVoltageMode::HoldAngle, 6), limit, 1e-6);
    VAIL_CHECK_NEAR(supplies(LowVoltageMode::FollowVoltage, 6), limit, 1e-6);
    VAIL_CHECK(supplies(LowVoltageMode::Cease, 6) < 1e-12);
    VAIL_CHECK_NEAR(supplies(LowVoltageMode::Cease, 5), supplies(LowVoltageMode::HoldAngle, 5), 1e-9); // one phase leaves enough voltage
    net.ibrs_mut()[0].cease_below_pu = 0.99;
    VAIL_CHECK(supplies(LowVoltageMode::Cease, 5) < 1e-12);
}

void roles_in_a_scheme() {
    const auto net = benchmarks::create_aspen_benchmark_6bus();
    const auto relays = benchmarks::create_aspen_benchmark_relays(); // 3 and 4 have POTT
    const auto trips = [&](const std::vector<RelayGroup>& all) {
        const auto seen = ProtectionEngine::evaluate_relays(net, all, ShortCircuitSolver::simulate_fault(net, FaultSpec::sliding_fault(2, 90.0, FaultType::LLLG)));
        for (const auto& op : seen[2].element_ops) if (op.element_id == "POTT_TRIP") return op.picked_up;
        return false;
    };
    const auto each_zone = [](std::vector<RelayGroup> all, const auto& change) {
        for (const int i : {2, 3}) {
            for (auto& z : all[static_cast<std::size_t>(i)].distance_zones) change(z);
            all[static_cast<std::size_t>(i)].oc_elements.clear();
        }
        return all;
    };
    VAIL_CHECK(trips(each_zone(relays, [](auto&) {})));
    // Names say nothing. The number and the direction do, unless the role is set.
    VAIL_CHECK(trips(each_zone(relays, [](auto& z) { z.id = z.zone_number == 2 ? "Over" + std::to_string(static_cast<int>(z.loop_type)) : "In" + std::to_string(static_cast<int>(z.loop_type)); })));
    VAIL_CHECK(!trips(each_zone(relays, [](auto& z) { if (z.zone_number == 2) z.pilot_role = PilotRole::None; })));
    VAIL_CHECK(trips(each_zone(relays, [](auto& z) { if (z.zone_number == 2) z.zone_number = 4, z.pilot_role = PilotRole::Overreaching; })));

    // An older file has only names to go by.
    edit::Study s{net, relays, {}};
    for (auto& z : s.relay_groups[2].distance_zones) {
        if (z.zone_number == 2) z.zone_number = 4; // still called Z2P and Z2G
        z.pilot_role = PilotRole::Automatic;
    }
    std::string text = io::JsonModelIO::to_json_string(s);
    const auto role = [](const edit::Study& study, const std::string& id) {
        for (const auto& z : study.relay_groups[2].distance_zones) if (z.id == id) return role_in_scheme(z);
        return PilotRole::Automatic;
    };
    VAIL_CHECK(role(io::JsonModelIO::from_json_string(text), "Z2P") == PilotRole::None);
    text.replace(text.find("\"version\": 5"), 12, "\"version\": 4");
    const auto older = io::JsonModelIO::from_json_string(text);
    VAIL_CHECK(role(older, "Z2P") == PilotRole::Overreaching && role(older, "Z1P") == PilotRole::Underreaching);
}

} // namespace

void run_open_conductor_tests() {
    one_loop_by_hand();
    open_in_a_network();
    transformer_breakers();
    stepped_event_at_a_transformer();
    inverters_at_low_voltage();
    roles_in_a_scheme();
}

} // namespace vail::tests
