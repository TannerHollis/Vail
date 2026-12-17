#include "test_harness.hpp"

#include <vail/core/benchmarks.hpp>
#include <vail/edit/relay_edit.hpp>
#include <vail/edit/study_edit.hpp>
#include <vail/io/model_io.hpp>
#include <vail/powerflow/power_flow_solver.hpp>
#include <vail/protection/coordination.hpp>
#include <vail/protection/pairs.hpp>
#include <vail/shortcircuit/short_circuit_solver.hpp>

#include <algorithm>

/// Windings, neutrals and grounding banks, and the relays at them.
namespace vail::tests {

namespace {

using namespace protection;
using shortcircuit::FaultSpec;
using shortcircuit::FaultType;
using shortcircuit::ShortCircuitSolver;
using Y3 = std::array<std::array<Complex, 3>, 3>;

constexpr Complex j{0.0, 1.0};

bool near(Complex a, Complex b, Real within = 1e-9) { return std::abs(a - b) < within; }

/// A 230 kV source and a 69 kV system joined by one transformer, with a line from 69 kV to a third bus.
NetworkModel network(WindingConnection primary, WindingConnection secondary) {
    NetworkModel net(100.0, 60.0);
    net.add_bus({1, "HV", 230.0, BusType::Slack});
    net.add_bus({2, "LV", 69.0, BusType::PQ});
    net.add_bus({3, "END", 69.0, BusType::PQ});
    Generator g{};
    g.bus_id = 1;
    g.xd_sub_pu = 0.05; g.x2_pu = 0.05; g.x0_pu = 0.04;
    net.add_generator(g);
    Transformer2W x{};
    x.name = "T1";
    x.bus_primary = 1; x.bus_secondary = 2;
    x.x1_pu = x.x0_pu = 0.10;
    x.conn_primary = primary; x.conn_secondary = secondary;
    net.add_transformer_2w(x);
    TransmissionLine l{};
    l.name = "L1";
    l.bus_from = 2; l.bus_to = 3;
    l.x1_pu = l.x2_pu = 0.10; l.x0_pu = 0.30;
    net.add_line(l);
    return net;
}

void autotransformer_neutral() {
    const Real n = 230.0 / 69.0;
    const Complex zn{0.01, 0.04}; // on the base of the 230 kV side
    const auto stamp = [](const NetworkModel& net) {
        Complex pp, ps, sp, ss;
        net.compute_xfmr2w_nodal_stamp(net.transformers_2w()[0], 0, false, pp, ps, sp, ss);
        return std::array{pp, ps, sp, ss};
    };

    // Without a delta the neutral is in series: 3 Zn (1 - N)^2.
    auto net = network(WindingConnection::Auto, WindingConnection::Auto);
    auto& x = net.transformers_2w_mut()[0];
    const auto solid = stamp(net);
    x.rg_primary_pu = zn.real(); x.xg_primary_pu = zn.imag();
    const auto y = stamp(net);
    const Complex series = 0.10 * j + 3.0 * zn * (1.0 - n) * (1.0 - n);
    VAIL_CHECK(near(y[0], 1.0 / series) && near(y[1], -1.0 / series) && near(y[2], -1.0 / series) && near(y[3], 1.0 / series));
    // The same ohms entered for the other side.
    x.rg_primary_pu = x.xg_primary_pu = 0.0;
    x.rg_secondary_pu = zn.real() * n * n; x.xg_secondary_pu = zn.imag() * n * n;
    VAIL_CHECK(near(stamp(net)[0], y[0]) && near(stamp(net)[3], y[3]));
    x.rg_secondary_pu = x.xg_secondary_pu = 0.0;
    VAIL_CHECK(near(stamp(net)[0], solid[0]) && near(solid[0], 1.0 / (0.10 * j)));

    // With a delta tertiary, the textbook star: 3 Zn (1 - N) in the high side, 3 Zn N (N - 1) in the low, 3 Zn N in the delta.
    Transformer3W t{};
    t.bus_primary = 1; t.bus_secondary = 2; t.bus_tertiary = 3;
    t.z0_p_pu = 0.05 * j; t.z0_s_pu = 0.03 * j; t.z0_t_pu = 0.15 * j;
    t.conn_primary = t.conn_secondary = WindingConnection::Auto;
    t.zg_primary_pu = zn;
    const Complex h = t.z0_p_pu + 3.0 * zn * (1.0 - n), l = t.z0_s_pu + 3.0 * zn * n * (n - 1.0), d = t.z0_t_pu + 3.0 * zn * n;
    const Complex sum = h * l + l * d + d * h;
    const Y3 y3 = net.compute_xfmr3w_nodal_stamp(t, 0, true);
    VAIL_CHECK(near(y3[0][0], (l + d) / sum) && near(y3[1][1], (h + d) / sum) && near(y3[0][1], -d / sum) && near(y3[1][0], -d / sum));
    VAIL_CHECK(y3[2][2] == Complex{} && y3[0][2] == Complex{});
    // The buried delta of a two-winding unit is the same thing.
    x.has_buried_tertiary_delta = true;
    x.x0_pu = 0.08; x.r0_tertiary_pu = 0.0; x.x0_tertiary_pu = 0.15;
    x.rg_primary_pu = zn.real(); x.xg_primary_pu = zn.imag();
    t.z0_p_pu = t.z0_s_pu = 0.04 * j;
    const Y3 same = net.compute_xfmr3w_nodal_stamp(t, 0, true);
    VAIL_CHECK(near(stamp(net)[0], same[0][0]) && near(stamp(net)[1], same[0][1]) && near(stamp(net)[3], same[1][1]));

    // The neutral carries what both sides bring, in amps.
    const auto fault = ShortCircuitSolver::simulate_fault(net, FaultSpec::bus_fault(3, FaultType::LG_A));
    const auto& b = *std::find_if(fault.branch_contributions.begin(), fault.branch_contributions.end(), [](const auto& c) { return c.is_transformer; });
    const Ref t1{Kind::Transformer2W, 1};
    const auto up = current_at(net, fault, t1, End::FirstNeutral);
    VAIL_CHECK(up && near(up->residual_3i0(), -(b.i_from_abc_amps.residual_3i0() + b.i_to_abc_amps.residual_3i0()), 1e-6) && std::abs(up->residual_3i0()) > 100.0);
    VAIL_CHECK(ends_of(net, t1) == (std::vector{End::First, End::Second, End::FirstNeutral}) && end_name(net, t1, End::FirstNeutral) == "neutral");
    VAIL_CHECK(terminal_of(net, t1, End::FirstNeutral)->looks_at == (std::vector{1, 2}));
}

void entered_shift_adds_up() {
    auto net = network(WindingConnection::DeltaLeading, WindingConnection::WyeGrounded);
    auto& x = net.transformers_2w_mut()[0];
    VAIL_CHECK_NEAR(NetworkModel::xfmr2w_shift_deg(x), 30.0, 1e-12);
    x.phase_shift_deg = 10.0;
    VAIL_CHECK_NEAR(NetworkModel::xfmr2w_shift_deg(x), 40.0, 1e-12);
    const auto flat = ShortCircuitSolver::simulate_fault(net, FaultSpec::bus_fault(3, FaultType::LG_A));
    VAIL_CHECK_NEAR(angle_deg(flat.bus_states[1].v1_pre_pu), -40.0, 1e-9);

    // The power flow only counts what was entered, and a fault after it adds the rest.
    const auto flow = powerflow::PowerFlowSolver::solve(net);
    VAIL_CHECK(flow.converged);
    VAIL_CHECK_NEAR(angle_deg(net.buses()[1].v_phasor_pu()), -10.0, 1e-4);
    shortcircuit::ShortCircuitOptions options;
    options.pre_fault = shortcircuit::PreFaultCondition::PowerFlow;
    const auto solved = ShortCircuitSolver::simulate_fault(net, FaultSpec::bus_fault(3, FaultType::LG_A), options);
    VAIL_CHECK_NEAR(angle_deg(solved.bus_states[1].v1_pre_pu), -40.0, 1e-4);
    VAIL_CHECK_NEAR(std::abs(solved.i_fault_abc_pu.a), std::abs(flat.i_fault_abc_pu.a), 1e-4);
}

void grounding_bank() {
    // A delta secondary leaves 69 kV without ground until a bank gives it one.
    auto net = network(WindingConnection::WyeGrounded, WindingConnection::DeltaLagging);
    const auto at3 = FaultSpec::bus_fault(3, FaultType::LG_A);
    VAIL_CHECK(std::abs(ShortCircuitSolver::simulate_fault(net, at3).i_fault_abc_pu.a) < 1e-6);
    GroundingBank bank{};
    bank.name = "ZZ";
    bank.bus_id = 2;
    net.add_grounding_bank(bank);
    const auto issues = edit::check_fault_data(net, true);
    VAIL_CHECK(issues.size() == 1 && issues[0].blocks_solution && issues[0].refs == (std::vector<Ref>{{Kind::GroundingBank, 1}}));
    VAIL_CHECK(edit::check_fault_data(net, false).empty());

    net.grounding_banks_mut()[0].x0_pu = 0.20;
    net.grounding_banks_mut()[0].rn_pu = 0.05;
    const auto r = ShortCircuitSolver::simulate_fault(net, at3);
    VAIL_CHECK(near(r.z0_thevenin_pu, Complex{0.15, 0.50}, 1e-8)); // the bank, three times its neutral, and the line
    VAIL_CHECK(r.bank_contributions.size() == 1);
    const Ref ref{Kind::GroundingBank, 1};
    const auto up = current_at(net, r, ref, End::FirstNeutral);
    VAIL_CHECK(up && near(up->residual_3i0(), r.i_fault_abc_amps.a, 1e-3)); // all of it comes back by the bank
    // Nothing but zero sequence goes through it.
    const auto two = ShortCircuitSolver::simulate_fault(net, FaultSpec::bus_fault(3, FaultType::LL_BC));
    VAIL_CHECK(std::abs(current_at(net, two, ref, End::FirstNeutral)->residual_3i0()) < 1e-6);

    // A wye-delta transformer with nothing on its delta does the same.
    auto other = net;
    other.grounding_banks_mut().clear();
    other.add_bus({4, "IDLE", 13.8, BusType::PQ});
    Transformer2W x{};
    x.bus_primary = 2; x.bus_secondary = 4;
    x.x1_pu = x.x0_pu = 0.20;
    x.rg_primary_pu = 0.05;
    x.conn_secondary = WindingConnection::DeltaLagging;
    other.add_transformer_2w(x);
    VAIL_CHECK(near(ShortCircuitSolver::simulate_fault(other, at3).i_fault_abc_pu.a, r.i_fault_abc_pu.a, 1e-8));

    // Editing, and the file.
    edit::Study study{net, {}, {}};
    edit::rebase_mva(study.network, 50.0);
    VAIL_CHECK(study.network.grounding_banks()[0].x0_pu == 0.10);
    const auto back = io::JsonModelIO::from_json_string(io::JsonModelIO::to_json_string(study));
    VAIL_CHECK(back.network.grounding_banks().size() == 1 && back.network.grounding_banks()[0].rn_pu == 0.025 && back.network.grounding_banks()[0].name == "ZZ");
    const auto clip = edit::extract(study, {{Kind::Bus, 2}});
    VAIL_CHECK(edit::paste(study, clip, 10.0, 10.0).size() == 2 && study.network.grounding_banks().size() == 2);
    edit::remove(study, {{Kind::Bus, 2}});
    VAIL_CHECK(study.network.grounding_banks().size() == 1);
}

RelayGroup ground_relay(int id, Ref branch, End end, Real seconds) {
    RelayGroup rg;
    rg.id = id;
    rg.name = "R" + std::to_string(id);
    rg.branch = branch;
    rg.end = end;
    OvercurrentElement e;
    e.id = "51N";
    e.quantity = OCQuantity::NeutralResidual3I0;
    e.curve = TCCCurveType::DefiniteTime;
    e.pickup_sec_amps = 0.5;
    e.time_dial = e.min_definite_time_sec = seconds;
    e.transformers = {600.0, 5.0, 69.0, 115.0};
    rg.oc_elements = {e};
    return rg;
}

void relay_in_a_neutral() {
    const auto net = network(WindingConnection::DeltaLagging, WindingConnection::WyeGrounded);
    const Ref t1{Kind::Transformer2W, 1};
    VAIL_CHECK(ends_of(net, t1) == (std::vector{End::First, End::Second, End::SecondNeutral}));
    VAIL_CHECK(edit::blank_relay(net, t1, End::SecondNeutral) && !edit::blank_relay(net, t1, End::FirstNeutral) && !edit::blank_relay(net, {Kind::Line, 1}, End::FirstNeutral));

    // It backs up the feeder at its bus, and nothing backs it up.
    std::vector<RelayGroup> relays{ground_relay(1, {Kind::Line, 1}, End::First, 0.2), ground_relay(2, t1, End::SecondNeutral, 0.6)};
    const PairKey key{1, 2, PairKind::Time};
    VAIL_CHECK(find_pairs(net, relays) == std::vector{key});

    const auto judged = [&](FaultType type) {
        const auto fault = ShortCircuitSolver::simulate_fault(net, FaultSpec::bus_fault(3, type));
        const auto seen = ProtectionEngine::evaluate_relays(net, relays, fault);
        return std::pair{judge(key, {kWholeRelay}, 0.3, net, relays, fault, seen).front(), seen};
    };
    const auto [ground, seen] = judged(FaultType::LG_A);
    VAIL_CHECK(ground.verdict == PairVerdict::Good);
    VAIL_CHECK_NEAR(*ground.margin, 0.4, 1e-9);
    // With one ground source, the neutral and the feeder carry the same current.
    VAIL_CHECK(near(seen[0].i_abc_amps.residual_3i0(), seen[1].i_abc_amps.residual_3i0(), 1e-3));
    VAIL_CHECK_NEAR(seen[0].element_ops[0].operating_quantity, seen[1].element_ops[0].operating_quantity, 1e-6);
    auto phase = relays[0].oc_elements[0];
    phase.id = "51P";
    phase.quantity = OCQuantity::PhaseMaxABC;
    relays[0].oc_elements.push_back(phase);
    VAIL_CHECK(judged(FaultType::LL_BC).first.verdict == PairVerdict::NotInvolved); // no ground current, so nothing to back up
    relays[0].oc_elements.pop_back();

    // A directional one looks out to the system that its winding feeds.
    for (const auto [direction, operates] : {std::pair{DirectionMode::Forward, true}, {DirectionMode::Reverse, false}}) {
        relays[1].oc_elements[0].direction = direction;
        VAIL_CHECK(judged(FaultType::LG_A).second[1].element_ops[0].picked_up == operates);
    }
    relays[1].oc_elements[0].direction = DirectionMode::NonDirectional;

    // Only 3I0 makes sense there.
    VAIL_CHECK(!edit::relay_problem(net, relays, relays[1]) && edit::blank_overcurrent(net, relays[1]).quantity == OCQuantity::NeutralResidual3I0);
    relays[1].oc_elements[0].quantity = OCQuantity::PhaseMaxABC;
    VAIL_CHECK(edit::relay_problem(net, relays, relays[1]) && judged(FaultType::LG_A).second[1].element_ops.empty());
}

/// The current in a neutral tells where a ground fault is when the voltage would not.
void polarized_by_a_neutral() {
    auto net = network(WindingConnection::DeltaLagging, WindingConnection::WyeGrounded);
    Generator far{}; // a source with a ground of its own at the other end of the line
    far.id = 2; far.bus_id = 3;
    far.xd_sub_pu = far.x2_pu = 0.10; far.x0_pu = 0.05;
    net.add_generator(far);
    std::vector<RelayGroup> relays{ground_relay(1, {Kind::Line, 1}, End::First, 0.2), ground_relay(2, {Kind::Transformer2W, 1}, End::SecondNeutral, 0.6)};
    auto& e = relays[0].oc_elements[0];
    e.direction = DirectionMode::Forward;
    e.polarization = PolarizationMethod::DualPolarized;
    e.mta_deg = 70.0;
    const auto forward = [&](const FaultSpec& spec) {
        return ProtectionEngine::evaluate_relays(net, relays, ShortCircuitSolver::simulate_fault(net, spec))[0].element_ops.at(0).picked_up;
    };
    const auto ahead = FaultSpec::sliding_fault(1, 50.0, FaultType::LG_A), behind = FaultSpec::bus_fault(2, FaultType::LG_A);
    for (const int reference : {-1, 2}) { // both ways agree
        e.polarizing_relay_group_id = reference;
        VAIL_CHECK(forward(ahead) && !forward(behind));
    }
    // A neutral with a capacitive path turns the zero-sequence voltage around. The current still points to the fault.
    auto& x = net.transformers_2w_mut()[0];
    x.xg_secondary_pu = -0.10;
    e.polarizing_relay_group_id = -1;
    VAIL_CHECK(!forward(ahead));
    e.polarizing_relay_group_id = 2;
    VAIL_CHECK(forward(ahead) && !forward(behind));

    // While the neutral is open, it has no current, and the voltage decides again. A bank gives the bus its ground.
    x.xg_secondary_pu = 0.0;
    x.conn_secondary = WindingConnection::WyeUngrounded;
    GroundingBank bank{};
    bank.bus_id = 2;
    bank.x0_pu = 0.10;
    net.add_grounding_bank(bank);
    VAIL_CHECK(forward(ahead) && !forward(behind));
    x.conn_secondary = WindingConnection::WyeGrounded;

    // The pair logic takes the neutral along, and deleting its relay forgets it.
    VAIL_CHECK(with_remotes(relays, {1}).size() == 2 && !edit::relay_problem(net, relays, relays[0]));
    auto wrong = relays[0];
    wrong.oc_elements[0].polarizing_relay_group_id = 1;
    VAIL_CHECK(edit::relay_problem(net, relays, wrong).has_value());
    edit::remove_relay(relays, 2);
    VAIL_CHECK(relays.size() == 1 && relays[0].oc_elements[0].polarizing_relay_group_id == -1);
}

void relay_on_three_windings() {
    auto net = network(WindingConnection::WyeGrounded, WindingConnection::WyeGrounded);
    net.transformers_2w_mut().clear();
    net.add_bus({4, "TERT", 13.8, BusType::PQ});
    Transformer3W x{};
    x.name = "T3";
    x.bus_primary = 1; x.bus_secondary = 2; x.bus_tertiary = 4;
    const int id = net.add_transformer_3w(x);
    const Ref t3{Kind::Transformer3W, id};
    VAIL_CHECK(ends_of(net, t3) == (std::vector{End::First, End::Second, End::Third, End::FirstNeutral, End::SecondNeutral}));
    const auto at = terminal_of(net, t3, End::Second);
    VAIL_CHECK(at && at->bus == 2 && at->looks_at == (std::vector{4, 1}));

    std::vector<RelayGroup> relays{ground_relay(1, {Kind::Line, 1}, End::First, 0.2), ground_relay(2, t3, End::First, 0.6)};
    for (auto& rg : relays) rg.oc_elements[0].quantity = OCQuantity::PhaseMaxABC;
    const PairKey key{1, 2, PairKind::Time};
    VAIL_CHECK(find_pairs(net, relays) == std::vector{key});
    const auto fault = ShortCircuitSolver::simulate_fault(net, FaultSpec::bus_fault(3, FaultType::LLLG));
    const auto seen = ProtectionEngine::evaluate_relays(net, relays, fault);
    // 230 kV amps on the one, 69 kV amps on the other.
    VAIL_CHECK_NEAR(std::abs(seen[1].i_abc_amps.a) * 230.0 / 69.0, std::abs(seen[0].i_abc_amps.a), 1e-3);
    const auto r = judge(key, {kWholeRelay}, 0.3, net, relays, fault, seen).front();
    VAIL_CHECK(r.verdict == PairVerdict::Good);
    VAIL_CHECK_NEAR(*r.margin, 0.4, 1e-9);
    // As the primary, it is tested at every other bus.
    const auto places = fault_places(net, relays, {2, 1, PairKind::Time});
    VAIL_CHECK(places.size() == 2 && places[0].at == (Ref{Kind::Bus, 2}) && places[1].at == (Ref{Kind::Bus, 4}));

    edit::Study study{net, relays, {}};
    const auto back = io::JsonModelIO::from_json_string(io::JsonModelIO::to_json_string(study));
    VAIL_CHECK(back.relay_groups[1].branch == t3 && back.relay_groups[1].end == End::First);
    edit::remove(study, {t3});
    VAIL_CHECK(study.relay_groups.size() == 1);
}

/// Relays and studies from before relays could be anywhere but at two ends.
void older_places() {
    const auto s = io::JsonModelIO::from_json_string(
        R"({"format": "vail-study", "version": 4, "buses": [{"id": 1, "base_kv": 230.0}, {"id": 2, "base_kv": 69.0}, {"id": 3, "base_kv": 69.0}],
            "lines": [{"id": 1, "bus_from": 2, "bus_to": 3, "x1_pu": 0.1}], "transformers_2w": [{"id": 1, "bus_primary": 1, "bus_secondary": 2}],
            "relay_groups": [{"id": 1, "branch_id": 1, "is_transformer": true, "at_from_terminal": false}, {"id": 2, "branch_id": 1, "is_transformer": false, "at_from_terminal": true}],
            "studies": [{"id": 1, "name": "S", "terminals": [{"branch": {"kind": 2, "id": 1}, "at_from": false}, {"branch": {"kind": 1, "id": 1}, "at_from": true}]}]})");
    VAIL_CHECK(s.relay_groups[0].branch == (Ref{Kind::Transformer2W, 1}) && s.relay_groups[0].end == End::Second);
    VAIL_CHECK(s.relay_groups[1].branch == (Ref{Kind::Line, 1}) && s.relay_groups[1].end == End::First);
    const auto& t = s.cases.studies[0].terminals;
    VAIL_CHECK(t[0].end == End::Second && t[0].branch.kind == Kind::Transformer2W && t[1].end == End::First);
}

} // namespace

void run_transformer_tests() {
    autotransformer_neutral();
    entered_shift_adds_up();
    grounding_bank();
    relay_in_a_neutral();
    polarized_by_a_neutral();
    relay_on_three_windings();
    older_places();
}

} // namespace vail::tests
