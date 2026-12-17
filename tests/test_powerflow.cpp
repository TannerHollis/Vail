#include "test_harness.hpp"

#include <vail/core/benchmarks.hpp>
#include <vail/powerflow/power_flow_solver.hpp>

namespace vail::tests {

namespace {

/// A source at bus 1, and bus 2 behind a line. Bus 3 is free.
NetworkModel small_network(BusType at_2) {
    NetworkModel net(100.0, 60.0);
    net.add_bus({1, "SOURCE", 138.0, BusType::Slack, 1, 1, 0, 1.00, 0.0});
    net.add_bus({2, "LOAD", 138.0, at_2, 1, 1, 0, 1.00, 0.0});
    Generator g{};
    g.id = 1; g.bus_id = 1; g.v_set_pu = 1.04;
    net.add_generator(g);
    TransmissionLine line{};
    line.id = 1; line.name = "L12"; line.bus_from = 1; line.bus_to = 2;
    line.r1_pu = 0.01; line.x1_pu = 0.10;
    net.add_line(line);
    return net;
}

void run_powerflow_control_tests() {
    using powerflow::PowerFlowSolver;
    powerflow::PowerFlowOptions opts{};

    // The swing bus is at the set point of its source, with and without a flat start.
    for (const bool flat : {true, false}) {
        auto net = small_network(BusType::PQ);
        opts.flat_start = flat;
        VAIL_CHECK_NEAR(PowerFlowSolver::solve(net, opts, false).bus_results[0].v_mag_pu, 1.04, 1e-12);
    }

    // Nothing holds a voltage, and nothing supplies Mvar, when the only source at a bus is out.
    {
        auto net = small_network(BusType::PV);
        Generator g{};
        g.id = 2; g.bus_id = 2; g.v_set_pu = 1.06; g.q_max_mvar = 300.0; g.q_min_mvar = -300.0; g.in_service = false;
        net.add_generator(g);
        net.add_load({.id = 1, .bus_id = 2, .p_mw = 50.0, .q_mvar = 20.0});
        const auto out = PowerFlowSolver::solve(net, opts, false);
        VAIL_CHECK(out.converged && out.bus_results[1].v_mag_pu < 1.04);
        net.generators_mut()[1].in_service = true;
        VAIL_CHECK_NEAR(PowerFlowSolver::solve(net, opts, false).bus_results[1].v_mag_pu, 1.06, 1e-9);

        // At a limit, the voltage gives way. With less load, the source has enough, and the voltage holds, also when the
        // solution with the limit is the start.
        net.generators_mut()[1].q_max_mvar = 10.0;
        const auto limited = PowerFlowSolver::solve(net, opts, true);
        VAIL_CHECK(limited.converged && limited.bus_results[1].v_mag_pu < 1.06);
        VAIL_CHECK_NEAR(limited.bus_results[1].q_gen_mvar, 10.0, 1e-3);
        opts.flat_start = false;
        VAIL_CHECK_NEAR(PowerFlowSolver::solve(net, opts, false).bus_results[1].q_gen_mvar, 10.0, 1e-3); // solved from the start on
    }

    // A load without MW follows its own shares.
    {
        auto net = small_network(BusType::PQ);
        net.add_load({.id = 1, .bus_id = 2, .p_mw = 0.0, .q_mvar = 40.0, .zip_z_frac = 1.0, .zip_i_frac = 0.0, .zip_p_frac = 0.0});
        const auto r = PowerFlowSolver::solve(net, opts, false);
        const Real v = r.bus_results[1].v_mag_pu;
        VAIL_CHECK(r.converged && v < 1.03);
        VAIL_CHECK_NEAR(r.bus_results[1].q_load_mvar, 40.0 * v * v, 1e-6);
    }

    // Tap changers move the right way, whichever side the bus is on, and the last move is solved.
    for (const bool primary : {false, true}) {
        auto net = small_network(BusType::PQ);
        net.add_bus({3, "FAR", 69.0, BusType::PQ, 1, 1, 0, 1.00, 0.0});
        Transformer2W x{};
        x.id = 1; x.name = "T";
        x.bus_primary = primary ? 3 : 2;
        x.bus_secondary = primary ? 2 : 3;
        x.conn_primary = x.conn_secondary = WindingConnection::WyeGrounded;
        x.r1_pu = 0.0; x.x1_pu = 0.10;
        x.ultc_enabled = true; x.controlled_bus = 3; x.v_target_pu = 1.03; x.v_deadband_pu = 0.01;
        x.tap_min_pu = 0.8; x.tap_max_pu = 1.2; x.tap_step_pu = 0.00625;
        net.add_transformer_2w(x);
        net.add_load({.id = 1, .bus_id = 3, .p_mw = 60.0, .q_mvar = 40.0});
        const auto r = PowerFlowSolver::solve(net, opts, true);
        VAIL_CHECK(r.converged);
        VAIL_CHECK_NEAR(r.bus_results[2].v_mag_pu, 1.03, 0.0101);
        VAIL_CHECK((net.transformers_2w()[0].tap_primary_pu > 1.0) == primary);
        opts.enable_ultc = false;
        VAIL_CHECK_NEAR(PowerFlowSolver::solve(net, opts, false).bus_results[2].v_mag_pu, r.bus_results[2].v_mag_pu, 1e-6);
        opts.enable_ultc = true;
    }

    // The DC method sees three-winding transformers.
    {
        auto net = small_network(BusType::PQ);
        net.add_bus({3, "LOW", 69.0, BusType::PQ, 1, 1, 0, 1.00, 0.0});
        net.add_bus({4, "TERTIARY", 13.8, BusType::PQ, 1, 1, 0, 1.00, 0.0});
        Transformer3W x{};
        x.bus_primary = 2; x.bus_secondary = 3; x.bus_tertiary = 4;
        x.z1_p_pu = {0.0, 0.05}; x.z1_s_pu = {0.0, 0.03}; x.z1_t_pu = {0.0, 0.15};
        net.add_transformer_3w(x);
        net.add_load({.id = 1, .bus_id = 3, .p_mw = 50.0});
        opts.method = powerflow::PowerFlowMethod::DC;
        const auto r = PowerFlowSolver::solve(net, opts, false);
        VAIL_CHECK(r.converged);
        VAIL_CHECK_NEAR(r.bus_results[2].v_ang_deg, -0.5 * (0.10 + 0.08) * 180.0 / 3.14159265358979, 1e-6);
        VAIL_CHECK_NEAR(r.bus_results[3].v_ang_deg, -0.5 * (0.10 + 0.05) * 180.0 / 3.14159265358979, 1e-6);
    }
}

} // namespace

void run_powerflow_tests() {
    // Published IEEE 14-bus solution (three-decimal voltages, two-decimal angles).
    {
        const double v[] = {1.060, 1.045, 1.010, 1.019, 1.020, 1.070, 1.062, 1.090, 1.056, 1.051, 1.057, 1.055, 1.050, 1.036};
        const double a[] = {0.0, -4.98, -12.72, -10.33, -8.78, -14.22, -13.37, -13.36, -14.94, -15.10, -14.79, -15.07, -15.16, -16.04};
        NetworkModel ieee14 = benchmarks::create_ieee14_protection_benchmark();
        const auto r = powerflow::PowerFlowSolver::solve(ieee14);
        VAIL_CHECK(r.converged);
        for (std::size_t i = 0; i < 14; ++i) {
            VAIL_CHECK_NEAR(r.bus_results[i].v_mag_pu, v[i], 0.002);
            VAIL_CHECK_NEAR(r.bus_results[i].v_ang_deg, a[i], 0.03);
        }
    }

    // 1. Analytical 2-Bus Transmission Line Power Flow Test
    NetworkModel net2(100.0, 60.0);
    net2.add_bus({1, "SLACK_BUS", 138.0, BusType::Slack, 1, 1, 0, 1.00, 0.0});
    net2.add_bus({2, "LOAD_BUS",  138.0, BusType::PQ,    1, 1, 0, 1.00, 0.0});

    Generator g{};
    g.id = 1; g.bus_id = 1; g.v_set_pu = 1.00;
    net2.add_generator(g);

    TransmissionLine line{};
    line.id = 1; line.name = "L12"; line.bus_from = 1; line.bus_to = 2;
    line.r1_pu = 0.01; line.x1_pu = 0.10; line.b1_pu = 0.0;
    net2.add_line(line);

    Load ld{};
    ld.id = 1; ld.bus_id = 2; ld.p_mw = 100.0; ld.q_mvar = 50.0;
    net2.add_load(ld);

    powerflow::PowerFlowOptions opts{};
    opts.method = powerflow::PowerFlowMethod::NewtonRaphson;
    opts.tolerance_pu = 1e-9;

    const auto res_nr = powerflow::PowerFlowSolver::solve(net2, opts, true);
    VAIL_CHECK(res_nr.converged);
    VAIL_CHECK(res_nr.iterations <= 10);
    VAIL_CHECK_NEAR(res_nr.max_p_mismatch_mw, 0.0, 1e-5);
    VAIL_CHECK_NEAR(res_nr.max_q_mismatch_mvar, 0.0, 1e-5);

    // Check KCL / power conservation at Bus 2: V2 * conj((V1 - V2) / Z) = -(P_load + jQ_load)
    const Complex v1 = net2.bus_by_id(1).v_phasor_pu();
    const Complex v2 = net2.bus_by_id(2).v_phasor_pu();
    const Complex z12{0.01, 0.10};
    const Complex i12 = (v1 - v2) / z12;
    const Complex s2_received = v2 * std::conj(i12) * 100.0;
    VAIL_CHECK_NEAR(s2_received.real(), 100.0, 1e-4);
    VAIL_CHECK_NEAR(s2_received.imag(), 50.0, 1e-4);

    // 2. Fast-Decoupled Power Flow on 6-bus Benchmark
    NetworkModel net6_fd = benchmarks::create_aspen_benchmark_6bus();
    powerflow::PowerFlowOptions fd_opts{};
    fd_opts.method = powerflow::PowerFlowMethod::FastDecoupled;
    fd_opts.tolerance_pu = 1e-5;
    const auto res_fd = powerflow::PowerFlowSolver::solve(net6_fd, fd_opts, false);
    VAIL_CHECK(res_fd.converged);

    // Compare against Newton-Raphson on 6-bus Benchmark
    NetworkModel net6_nr = benchmarks::create_aspen_benchmark_6bus();
    powerflow::PowerFlowOptions nr_opts{};
    nr_opts.method = powerflow::PowerFlowMethod::NewtonRaphson;
    nr_opts.tolerance_pu = 1e-8;
    const auto res_6nr = powerflow::PowerFlowSolver::solve(net6_nr, nr_opts, true);
    VAIL_CHECK(res_6nr.converged);

    for (std::size_t i = 0; i < res_6nr.bus_results.size(); ++i) {
        VAIL_CHECK_NEAR(res_fd.bus_results[i].v_mag_pu, res_6nr.bus_results[i].v_mag_pu, 1e-4);
        VAIL_CHECK_NEAR(res_fd.bus_results[i].v_ang_deg, res_6nr.bus_results[i].v_ang_deg, 1e-2);
    }

    // 3. DC Power Flow Test
    powerflow::PowerFlowOptions dc_opts{};
    dc_opts.method = powerflow::PowerFlowMethod::DC;
    const auto res_dc = powerflow::PowerFlowSolver::solve(net6_nr, dc_opts, false);
    VAIL_CHECK(res_dc.converged);
    run_powerflow_control_tests();
}

} // namespace vail::tests
