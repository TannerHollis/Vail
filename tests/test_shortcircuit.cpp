#include "test_harness.hpp"

#include <vail/core/benchmarks.hpp>
#include <vail/powerflow/power_flow_solver.hpp>
#include <vail/shortcircuit/short_circuit_solver.hpp>

#include <algorithm>
#include <array>
#include <vector>

namespace vail::tests {

namespace {

/// Largest violation of Kirchhoff's current law at any bus, in any sequence (pu).
Real worst_kcl(const NetworkModel& net, const shortcircuit::FaultResult& r, int faulted_bus) {
    std::vector<Seq012> sum(net.buses().size());
    const auto add = [&](int bus, const Seq012& i, Real sign) {
        Seq012& s = sum[*net.bus_index(bus)];
        s.v0 += sign * i.v0; s.v1 += sign * i.v1; s.v2 += sign * i.v2;
    };
    for (const auto& b : r.branch_contributions) { add(b.bus_from, b.i_from_012_pu, 1.0); add(b.bus_to, b.i_to_012_pu, 1.0); }
    for (const auto& c : r.transformer3_contributions) {
        const auto& xs = net.transformers_3w();
        const auto& x = *std::find_if(xs.begin(), xs.end(), [&](const auto& t) { return t.id == c.id; });
        add(x.bus_primary, c.i_012_pu[0], 1.0); add(x.bus_secondary, c.i_012_pu[1], 1.0); add(x.bus_tertiary, c.i_012_pu[2], 1.0);
    }
    for (const auto& c : r.source_contributions) add(c.bus_id, c.i_012_pu, -1.0);
    for (const auto& sh : net.shunts()) {
        const auto& b = r.bus_states[*net.bus_index(sh.bus_id)];
        const Complex y{sh.g_mw / net.base_mva(), sh.b_mvar / net.base_mva()};
        add(sh.bus_id, {y * b.v_012_pu.v0, y * (b.v_012_pu.v1 - b.v1_pre_pu), y * b.v_012_pu.v2}, 1.0);
    }
    if (faulted_bus) add(faulted_bus, r.i_fault_012_pu, 1.0);
    Real worst = 0.0;
    for (const auto& s : sum) worst = std::max({worst, std::abs(s.v0), std::abs(s.v1), std::abs(s.v2)});
    return worst;
}

/// Three voltage levels joined by one three-winding transformer, sources on the first two.
NetworkModel three_winding_network(WindingConnection secondary) {
    NetworkModel net(100.0, 60.0);
    net.add_bus({1, "HV", 230.0, BusType::Slack});
    net.add_bus({2, "MV", 138.0, BusType::PQ});
    net.add_bus({3, "LV", 13.8, BusType::PQ});
    for (const int bus : {1, 2}) {
        Generator g{};
        g.bus_id = bus;
        g.xd_sub_pu = 0.1; g.x2_pu = 0.12; g.x0_pu = 0.06;
        net.add_generator(g);
    }
    Transformer3W x{};
    x.bus_primary = 1; x.bus_secondary = 2; x.bus_tertiary = 3;
    x.z1_p_pu = {0.0, 0.05}; x.z1_s_pu = {0.0, 0.03}; x.z1_t_pu = {0.0, 0.15};
    x.z0_p_pu = {0.0, 0.05}; x.z0_s_pu = {0.0, 0.03}; x.z0_t_pu = {0.0, 0.15};
    x.conn_secondary = secondary;
    net.add_transformer_3w(x);
    return net;
}

void check_network_laws() {
    using namespace shortcircuit;
    const FaultType all[] = {FaultType::LLLG, FaultType::LG_A, FaultType::LG_B, FaultType::LG_C, FaultType::LL_BC,
                             FaultType::LL_CA, FaultType::LL_AB, FaultType::LLG_BC, FaultType::LLG_CA, FaultType::LLG_AB};
    for (const auto& net : {benchmarks::create_aspen_benchmark_6bus(), benchmarks::create_ieee14_protection_benchmark(),
                            three_winding_network(WindingConnection::WyeGrounded), three_winding_network(WindingConnection::DeltaLagging)}) {
        ShortCircuitOptions opts{};
        opts.max_ibr_iterations = 200;
        for (const auto& b : net.buses()) {
            for (const FaultType t : all) {
                const auto r = ShortCircuitSolver::simulate_fault(net, FaultSpec::bus_fault(b.id, t, {0.01, 0.0}), opts);
                VAIL_CHECK(r.success);
                VAIL_CHECK(worst_kcl(net, r, b.id) < 1e-6);
            }
        }
    }

    // The 6-bus system without its inverter and capacitor, against an independent calculation in numpy. Bus 1 and the
    // generator transformer are on the far side of a delta-wye bank from the fault.
    NetworkModel net = benchmarks::create_aspen_benchmark_6bus();
    net.ibrs_mut().clear();
    net.shunts_mut().clear();
    const auto three = ShortCircuitSolver::simulate_fault(net, FaultSpec::bus_fault(3, FaultType::LLLG));
    VAIL_CHECK_NEAR(std::abs(three.i_fault_abc_amps.a), 3823.0, 0.1);
    VAIL_CHECK_NEAR(std::abs(three.bus_states[0].v_abc_pu.a), 0.4672, 1e-4);
    VAIL_CHECK_NEAR(std::abs(three.bus_states[4].v_abc_pu.a), 0.5242, 1e-4);
    const auto ground = ShortCircuitSolver::simulate_fault(net, FaultSpec::bus_fault(3, FaultType::LG_A));
    VAIL_CHECK_NEAR(std::abs(ground.i_fault_abc_amps.a), 4291.3, 0.1);
    VAIL_CHECK_NEAR(std::abs(ground.bus_states[0].v_abc_pu.a), 0.7319, 1e-4);
    VAIL_CHECK_NEAR(std::abs(ground.bus_states[0].v_abc_pu.b), 0.7119, 1e-4);
    VAIL_CHECK_NEAR(std::abs(ground.bus_states[0].v_abc_pu.c), 0.9999, 1e-4);
    const auto gsu = std::find_if(ground.branch_contributions.begin(), ground.branch_contributions.end(),
                                  [](const auto& b) { return b.is_transformer && b.branch_id == 1; });
    VAIL_CHECK_NEAR(std::abs(gsu->i_from_012_pu.v1), 1.6624, 1e-4);

    // A wye-delta-delta bank is a ground source on its wye side: Z0 = (0.05 + 0.03 || 0.15) || generator 0.06.
    const auto wdd = ShortCircuitSolver::simulate_fault(three_winding_network(WindingConnection::DeltaLagging),
                                                        FaultSpec::bus_fault(1, FaultType::LG_A));
    VAIL_CHECK_NEAR(wdd.z0_thevenin_pu.imag(), 0.075 * 0.06 / (0.075 + 0.06), 1e-9);

    // The simultaneous-fault method must agree with the single-fault one when the second fault is negligible.
    for (const FaultType t : {FaultType::LL_BC, FaultType::LLG_CA, FaultType::LG_B}) {
        const auto one = ShortCircuitSolver::simulate_fault(net, FaultSpec::bus_fault(3, t, {0.02, 0.01}));
        const auto two = ShortCircuitSolver::simulate_simultaneous_faults(
            net, {FaultSpec::bus_fault(3, t, {0.02, 0.01}), FaultSpec::bus_fault(5, FaultType::LG_A, {1e7, 0.0})});
        VAIL_CHECK_NEAR(std::abs(one.i_fault_abc_pu.b - two.i_fault_abc_pu.b), 0.0, 1e-5);
        VAIL_CHECK_NEAR(std::abs(one.i_fault_abc_pu.c - two.i_fault_abc_pu.c), 0.0, 1e-5);
    }
}

} // namespace

void run_shortcircuit_tests() {
    check_network_laws();

    // 1. Exact Analytical Parallel Mutually-Coupled Line Zero-Sequence Impedance Test
    // Bus 1 (Gen: Z1 = Z2 = j0.10, Z0 = j0.05) -> Two parallel lines L1 & L2 to Bus 2:
    // Each line has Z1 = Z2 = j0.20, Z0 = j0.50, and mutual coupling Zm0 = j0.30.
    // Analytical equivalent impedance from Bus 1 to Bus 2:
    //   Z1_th(Bus 2) = j0.10 + (j0.20 / 2) = j0.20 pu
    //   Z2_th(Bus 2) = j0.20 pu
    //   Z0_parallel_lines = (Z0_self + Zm0) / 2 = (j0.50 + j0.30) / 2 = j0.40 pu
    //   Z0_th(Bus 2) = j0.05 + j0.40 = j0.45 pu
    NetworkModel net(100.0, 60.0);
    net.add_bus({1, "SOURCE_138", 138.0, BusType::Slack, 1, 1, 0, 1.0, 0.0});
    net.add_bus({2, "REMOTE_138", 138.0, BusType::PQ,    1, 1, 0, 1.0, 0.0});

    Generator g{};
    g.id = 1; g.bus_id = 1;
    g.ra_pu = 0.0; g.xd_sub_pu = 0.10; g.x2_pu = 0.10; g.x0_pu = 0.05; g.grounded = true;
    net.add_generator(g);

    TransmissionLine l1{};
    l1.id = 1; l1.name = "L1"; l1.bus_from = 1; l1.bus_to = 2;
    l1.r1_pu = 0.0; l1.x1_pu = 0.20;
    l1.r2_pu = 0.0; l1.x2_pu = 0.20;
    l1.r0_pu = 0.0; l1.x0_pu = 0.50;
    net.add_line(l1);

    TransmissionLine l2 = l1;
    l2.id = 2; l2.name = "L2";
    net.add_line(l2);

    MutualCouplingPair mut{};
    mut.id = 1; mut.line1_id = 1; mut.line2_id = 2;
    mut.rm0_pu = 0.0; mut.xm0_pu = 0.30;
    net.add_mutual_coupling(mut);

    shortcircuit::ShortCircuitOptions opts{};
    opts.pre_fault = shortcircuit::PreFaultCondition::FlatStart;

    // 3LG Fault at Bus 2: I_3LG = 1.0 / j0.20 = -j5.0 pu
    const auto f3lg = shortcircuit::ShortCircuitSolver::simulate_fault(
        net, shortcircuit::FaultSpec::bus_fault(2, shortcircuit::FaultType::LLLG), opts);
    VAIL_CHECK(f3lg.success);
    VAIL_CHECK_NEAR(f3lg.z1_thevenin_pu.imag(), 0.20, 1e-6);
    VAIL_CHECK_NEAR(f3lg.z0_thevenin_pu.imag(), 0.45, 1e-6);
    VAIL_CHECK_NEAR(std::abs(f3lg.i_fault_abc_pu.a), 5.0, 1e-5);
    VAIL_CHECK_NEAR(std::abs(f3lg.i_fault_abc_pu.b), 5.0, 1e-5);
    VAIL_CHECK_NEAR(std::abs(f3lg.i_fault_abc_pu.c), 5.0, 1e-5);

    // 1LG_A Fault at Bus 2: Ia = 3.0 / (Z0 + Z1 + Z2) = 3.0 / j(0.45 + 0.20 + 0.20) = 3.0 / j0.85 = -j3.5294118 pu
    const auto f1lg_a = shortcircuit::ShortCircuitSolver::simulate_fault(
        net, shortcircuit::FaultSpec::bus_fault(2, shortcircuit::FaultType::LG_A), opts);
    VAIL_CHECK_NEAR(std::abs(f1lg_a.i_fault_abc_pu.a), 3.0 / 0.85, 1e-5);
    VAIL_CHECK_NEAR(std::abs(f1lg_a.i_fault_abc_pu.b), 0.0, 1e-6);
    VAIL_CHECK_NEAR(std::abs(f1lg_a.i_fault_abc_pu.c), 0.0, 1e-6);

    // 1LG_B and 1LG_C symmetry checks
    const auto f1lg_b = shortcircuit::ShortCircuitSolver::simulate_fault(
        net, shortcircuit::FaultSpec::bus_fault(2, shortcircuit::FaultType::LG_B), opts);
    VAIL_CHECK_NEAR(std::abs(f1lg_b.i_fault_abc_pu.b), 3.0 / 0.85, 1e-5);
    VAIL_CHECK_NEAR(std::abs(f1lg_b.i_fault_abc_pu.a), 0.0, 1e-6);

    // 2L_BC Fault at Bus 2: |Ib| = |Ic| = sqrt(3) / (Z1 + Z2) = sqrt(3) / 0.40 = 4.330127 pu
    const auto f2l_bc = shortcircuit::ShortCircuitSolver::simulate_fault(
        net, shortcircuit::FaultSpec::bus_fault(2, shortcircuit::FaultType::LL_BC), opts);
    VAIL_CHECK_NEAR(std::abs(f2l_bc.i_fault_abc_pu.a), 0.0, 1e-6);
    VAIL_CHECK_NEAR(std::abs(f2l_bc.i_fault_abc_pu.b), kSqrt3 / 0.40, 1e-5);
    VAIL_CHECK_NEAR(std::abs(f2l_bc.i_fault_abc_pu.c), kSqrt3 / 0.40, 1e-5);

    // Sliding Fault at 50% of Line 1 and Line-End Fault on Line 1
    const auto f_slide = shortcircuit::ShortCircuitSolver::simulate_fault(
        net, shortcircuit::FaultSpec::sliding_fault(1, 50.0, shortcircuit::FaultType::LG_A), opts);
    VAIL_CHECK(f_slide.success);
    VAIL_CHECK(std::abs(f_slide.i_fault_abc_pu.a) > std::abs(f1lg_a.i_fault_abc_pu.a));

    const auto f_line_end = shortcircuit::ShortCircuitSolver::simulate_fault(
        net, shortcircuit::FaultSpec::line_end_fault(1, true, shortcircuit::FaultType::LG_A), opts);
    VAIL_CHECK(f_line_end.success);
    // Line-end fault at remote end of L1 has only single line L1 path from Bus 1:
    // Z1_th = 0.10 + 0.20 = 0.30, Z2_th = 0.30, Z0_th = 0.05 + 0.50 = 0.55 (since L2 carries no net loop 0-seq current when Bus 2 is unfaulted!)
    VAIL_CHECK_NEAR(f_line_end.z1_thevenin_pu.imag(), 0.30, 1e-5);

    // Simultaneous Faults Test (Cross-country 1LG_A on Bus 1 and 1LG_B on Bus 2)
    const auto f_simul = shortcircuit::ShortCircuitSolver::simulate_simultaneous_faults(
        net,
        {
            shortcircuit::FaultSpec::bus_fault(1, shortcircuit::FaultType::LG_A),
            shortcircuit::FaultSpec::bus_fault(2, shortcircuit::FaultType::LG_B)
        },
        opts);
    VAIL_CHECK(f_simul.success);
    VAIL_CHECK_NEAR(std::abs(f_simul.bus_states[0].v_abc_pu.a), 0.0, 1e-5);
    VAIL_CHECK_NEAR(std::abs(f_simul.bus_states[1].v_abc_pu.b), 0.0, 1e-5);

    // An open phase carries nothing, and the others go on with about what they had before.
    {
        auto loaded = benchmarks::create_aspen_benchmark_6bus();
        VAIL_CHECK(powerflow::PowerFlowSolver::solve(loaded).converged);
        shortcircuit::ShortCircuitOptions solved{};
        solved.pre_fault = shortcircuit::PreFaultCondition::PowerFlow;
        const auto& line = loaded.lines()[0];
        const Real before = std::abs((loaded.bus_by_id(line.bus_from).v_phasor_pu() - loaded.bus_by_id(line.bus_to).v_phasor_pu()) / line.z1_pu());
        const auto open = [&](shortcircuit::FaultType type) {
            const auto r = shortcircuit::ShortCircuitSolver::simulate_fault(loaded, shortcircuit::FaultSpec::open_phase_fault(line.id, type), solved);
            VAIL_CHECK(r.success);
            return std::array{std::abs(r.i_fault_abc_pu.a), std::abs(r.i_fault_abc_pu.b), std::abs(r.i_fault_abc_pu.c)};
        };
        using shortcircuit::FaultType;
        const std::array one{open(FaultType::Open1Phase_A), open(FaultType::Open1Phase_B), open(FaultType::Open1Phase_C)};
        const std::array two{open(FaultType::Open2Phase_BC), open(FaultType::Open2Phase_CA), open(FaultType::Open2Phase_AB)};
        for (std::size_t phase = 0; phase < 3; ++phase) {
            for (std::size_t k = 0; k < 3; ++k) {
                if (k == phase) VAIL_CHECK(one[phase][k] < 1e-9 && two[phase][k] > 0.3 * before && two[phase][k] < 1.3 * before);
                else VAIL_CHECK(two[phase][k] < 1e-9 && one[phase][k] > 0.5 * before && one[phase][k] < 1.3 * before);
            }
        }
    }

    // Inverters settle for every fault, also where the fault cuts them off from the grid, and no phase is above the limit.
    for (const bool solved : {false, true}) {
        auto with_inverter = benchmarks::create_aspen_benchmark_6bus();
        if (solved) VAIL_CHECK(powerflow::PowerFlowSolver::solve(with_inverter).converged);
        shortcircuit::ShortCircuitOptions inverter{};
        if (solved) inverter.pre_fault = shortcircuit::PreFaultCondition::PowerFlow;
        for (const bool reactive_first : {false, true}) {
            for (auto& i : with_inverter.ibrs_mut()) i.reactive_priority = reactive_first;
            for (const auto& b : with_inverter.buses()) {
                for (const auto type : {shortcircuit::FaultType::LLLG, shortcircuit::FaultType::LG_A, shortcircuit::FaultType::LLG_BC, shortcircuit::FaultType::LL_BC}) {
                    const auto r = shortcircuit::ShortCircuitSolver::simulate_fault(with_inverter, shortcircuit::FaultSpec::bus_fault(b.id, type), inverter);
                    VAIL_CHECK(r.success && r.inverters_settled);
                    for (const auto& s : r.source_contributions) {
                        if (!s.is_inverter) continue;
                        const auto& ibr = with_inverter.ibrs()[0];
                        const Real limit = ibr.i_max_pu * ibr.mva_rating * 1000.0 / (kSqrt3 * with_inverter.bus_by_id(s.bus_id).base_kv);
                        const auto& i = s.i_abc_amps;
                        VAIL_CHECK(std::max({std::abs(i.a), std::abs(i.b), std::abs(i.c)}) < limit * 1.0001);
                    }
                }
            }
        }
    }
}

} // namespace vail::tests
