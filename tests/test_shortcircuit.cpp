#include "test_harness.hpp"

#include <vale/core/benchmarks.hpp>
#include <vale/shortcircuit/short_circuit_solver.hpp>

namespace vale::tests {

void run_shortcircuit_tests() {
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
    VALE_CHECK(f3lg.success);
    VALE_CHECK_NEAR(f3lg.z1_thevenin_pu.imag(), 0.20, 1e-6);
    VALE_CHECK_NEAR(f3lg.z0_thevenin_pu.imag(), 0.45, 1e-6);
    VALE_CHECK_NEAR(std::abs(f3lg.i_fault_abc_pu.a), 5.0, 1e-5);
    VALE_CHECK_NEAR(std::abs(f3lg.i_fault_abc_pu.b), 5.0, 1e-5);
    VALE_CHECK_NEAR(std::abs(f3lg.i_fault_abc_pu.c), 5.0, 1e-5);

    // 1LG_A Fault at Bus 2: Ia = 3.0 / (Z0 + Z1 + Z2) = 3.0 / j(0.45 + 0.20 + 0.20) = 3.0 / j0.85 = -j3.5294118 pu
    const auto f1lg_a = shortcircuit::ShortCircuitSolver::simulate_fault(
        net, shortcircuit::FaultSpec::bus_fault(2, shortcircuit::FaultType::LG_A), opts);
    VALE_CHECK_NEAR(std::abs(f1lg_a.i_fault_abc_pu.a), 3.0 / 0.85, 1e-5);
    VALE_CHECK_NEAR(std::abs(f1lg_a.i_fault_abc_pu.b), 0.0, 1e-6);
    VALE_CHECK_NEAR(std::abs(f1lg_a.i_fault_abc_pu.c), 0.0, 1e-6);

    // 1LG_B and 1LG_C symmetry checks
    const auto f1lg_b = shortcircuit::ShortCircuitSolver::simulate_fault(
        net, shortcircuit::FaultSpec::bus_fault(2, shortcircuit::FaultType::LG_B), opts);
    VALE_CHECK_NEAR(std::abs(f1lg_b.i_fault_abc_pu.b), 3.0 / 0.85, 1e-5);
    VALE_CHECK_NEAR(std::abs(f1lg_b.i_fault_abc_pu.a), 0.0, 1e-6);

    // 2L_BC Fault at Bus 2: |Ib| = |Ic| = sqrt(3) / (Z1 + Z2) = sqrt(3) / 0.40 = 4.330127 pu
    const auto f2l_bc = shortcircuit::ShortCircuitSolver::simulate_fault(
        net, shortcircuit::FaultSpec::bus_fault(2, shortcircuit::FaultType::LL_BC), opts);
    VALE_CHECK_NEAR(std::abs(f2l_bc.i_fault_abc_pu.a), 0.0, 1e-6);
    VALE_CHECK_NEAR(std::abs(f2l_bc.i_fault_abc_pu.b), kSqrt3 / 0.40, 1e-5);
    VALE_CHECK_NEAR(std::abs(f2l_bc.i_fault_abc_pu.c), kSqrt3 / 0.40, 1e-5);

    // Sliding Fault at 50% of Line 1 and Line-End Fault on Line 1
    const auto f_slide = shortcircuit::ShortCircuitSolver::simulate_fault(
        net, shortcircuit::FaultSpec::sliding_fault(1, 50.0, shortcircuit::FaultType::LG_A), opts);
    VALE_CHECK(f_slide.success);
    VALE_CHECK(std::abs(f_slide.i_fault_abc_pu.a) > std::abs(f1lg_a.i_fault_abc_pu.a));

    const auto f_line_end = shortcircuit::ShortCircuitSolver::simulate_fault(
        net, shortcircuit::FaultSpec::line_end_fault(1, true, shortcircuit::FaultType::LG_A), opts);
    VALE_CHECK(f_line_end.success);
    // Line-end fault at remote end of L1 has only single line L1 path from Bus 1:
    // Z1_th = 0.10 + 0.20 = 0.30, Z2_th = 0.30, Z0_th = 0.05 + 0.50 = 0.55 (since L2 carries no net loop 0-seq current when Bus 2 is unfaulted!)
    VALE_CHECK_NEAR(f_line_end.z1_thevenin_pu.imag(), 0.30, 1e-5);

    // Simultaneous Faults Test (Cross-country 1LG_A on Bus 1 and 1LG_B on Bus 2)
    const auto f_simul = shortcircuit::ShortCircuitSolver::simulate_simultaneous_faults(
        net,
        {
            shortcircuit::FaultSpec::bus_fault(1, shortcircuit::FaultType::LG_A),
            shortcircuit::FaultSpec::bus_fault(2, shortcircuit::FaultType::LG_B)
        },
        opts);
    VALE_CHECK(f_simul.success);
    VALE_CHECK_NEAR(std::abs(f_simul.bus_states[0].v_abc_pu.a), 0.0, 1e-5);
    VALE_CHECK_NEAR(std::abs(f_simul.bus_states[1].v_abc_pu.b), 0.0, 1e-5);
}

} // namespace vale::tests
