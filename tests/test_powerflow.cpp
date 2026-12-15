#include "test_harness.hpp"

#include <vale/core/benchmarks.hpp>
#include <vale/powerflow/power_flow_solver.hpp>

namespace vale::tests {

void run_powerflow_tests() {
    // Published IEEE 14-bus solution (three-decimal voltages, two-decimal angles).
    {
        const double v[] = {1.060, 1.045, 1.010, 1.019, 1.020, 1.070, 1.062, 1.090, 1.056, 1.051, 1.057, 1.055, 1.050, 1.036};
        const double a[] = {0.0, -4.98, -12.72, -10.33, -8.78, -14.22, -13.37, -13.36, -14.94, -15.10, -14.79, -15.07, -15.16, -16.04};
        NetworkModel ieee14 = benchmarks::create_ieee14_protection_benchmark();
        const auto r = powerflow::PowerFlowSolver::solve(ieee14);
        VALE_CHECK(r.converged);
        for (std::size_t i = 0; i < 14; ++i) {
            VALE_CHECK_NEAR(r.bus_results[i].v_mag_pu, v[i], 0.002);
            VALE_CHECK_NEAR(r.bus_results[i].v_ang_deg, a[i], 0.03);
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
    VALE_CHECK(res_nr.converged);
    VALE_CHECK(res_nr.iterations <= 10);
    VALE_CHECK_NEAR(res_nr.max_p_mismatch_mw, 0.0, 1e-5);
    VALE_CHECK_NEAR(res_nr.max_q_mismatch_mvar, 0.0, 1e-5);

    // Check KCL / power conservation at Bus 2: V2 * conj((V1 - V2) / Z) = -(P_load + jQ_load)
    const Complex v1 = net2.bus_by_id(1).v_phasor_pu();
    const Complex v2 = net2.bus_by_id(2).v_phasor_pu();
    const Complex z12{0.01, 0.10};
    const Complex i12 = (v1 - v2) / z12;
    const Complex s2_received = v2 * std::conj(i12) * 100.0;
    VALE_CHECK_NEAR(s2_received.real(), 100.0, 1e-4);
    VALE_CHECK_NEAR(s2_received.imag(), 50.0, 1e-4);

    // 2. Fast-Decoupled Power Flow on 6-bus Benchmark
    NetworkModel net6_fd = benchmarks::create_aspen_benchmark_6bus();
    powerflow::PowerFlowOptions fd_opts{};
    fd_opts.method = powerflow::PowerFlowMethod::FastDecoupled;
    fd_opts.tolerance_pu = 1e-5;
    const auto res_fd = powerflow::PowerFlowSolver::solve(net6_fd, fd_opts, false);
    VALE_CHECK(res_fd.converged);

    // Compare against Newton-Raphson on 6-bus Benchmark
    NetworkModel net6_nr = benchmarks::create_aspen_benchmark_6bus();
    powerflow::PowerFlowOptions nr_opts{};
    nr_opts.method = powerflow::PowerFlowMethod::NewtonRaphson;
    nr_opts.tolerance_pu = 1e-8;
    const auto res_6nr = powerflow::PowerFlowSolver::solve(net6_nr, nr_opts, true);
    VALE_CHECK(res_6nr.converged);

    for (std::size_t i = 0; i < res_6nr.bus_results.size(); ++i) {
        VALE_CHECK_NEAR(res_fd.bus_results[i].v_mag_pu, res_6nr.bus_results[i].v_mag_pu, 1e-4);
        VALE_CHECK_NEAR(res_fd.bus_results[i].v_ang_deg, res_6nr.bus_results[i].v_ang_deg, 1e-2);
    }

    // 3. DC Power Flow Test
    powerflow::PowerFlowOptions dc_opts{};
    dc_opts.method = powerflow::PowerFlowMethod::DC;
    const auto res_dc = powerflow::PowerFlowSolver::solve(net6_nr, dc_opts, false);
    VALE_CHECK(res_dc.converged);
}

} // namespace vale::tests
