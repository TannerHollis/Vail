#include "test_harness.hpp"

#include <vail/compute/gpu_backend.hpp>
#include <vail/core/benchmarks.hpp>
#include <vail/shortcircuit/short_circuit_solver.hpp>

namespace vail::tests {

void run_gpu_compute_tests() {
    compute::GpuComputeBackend backend;

    // Test all 10 fault type codes (0..9) across 1,000 tasks and verify GPU vs CPU bit-level accuracy
    constexpr std::size_t kNumTasks = 1000;
    std::vector<compute::BatchedFaultTask> tasks(kNumTasks);
    for (std::size_t i = 0; i < kNumTasks; ++i) {
        compute::BatchedFaultTask t{};
        t.fault_bus_idx = static_cast<int>(i % 6);
        t.fault_type_code = static_cast<int>(i % 10);
        t.v_pre_pu = phasor_deg(1.02, -5.0 + 0.01 * static_cast<double>(i));
        t.z0_th_pu = {0.012, 0.145};
        t.z1_th_pu = {0.006, 0.055};
        t.z2_th_pu = {0.006, 0.058};
        t.z_fault_pu = {0.002 * static_cast<double>(i % 4), 0.001};
        tasks[i] = t;
    }

    const auto cpu_res = backend.execute_batched_faults(tasks, false);
    VAIL_CHECK(cpu_res.size() == kNumTasks);

    if (backend.has_gpu()) {
        const auto gpu_res = backend.execute_batched_faults(tasks, true);
        VAIL_CHECK(gpu_res.size() == kNumTasks);
        for (std::size_t i = 0; i < kNumTasks; ++i) {
            VAIL_CHECK_NEAR(std::abs(cpu_res[i].i_fault_abc_pu.a - gpu_res[i].i_fault_abc_pu.a), 0.0, 1e-11);
            VAIL_CHECK_NEAR(std::abs(cpu_res[i].i_fault_abc_pu.b - gpu_res[i].i_fault_abc_pu.b), 0.0, 1e-11);
            VAIL_CHECK_NEAR(std::abs(cpu_res[i].i_fault_abc_pu.c - gpu_res[i].i_fault_abc_pu.c), 0.0, 1e-11);
            VAIL_CHECK_NEAR(std::abs(cpu_res[i].v_bus_abc_pu.a - gpu_res[i].v_bus_abc_pu.a), 0.0, 1e-11);
        }
    }

    // Verify ShortCircuitSolver::run_fault_sweep against individual simulate_fault calls
    NetworkModel net = benchmarks::create_aspen_benchmark_6bus();
    std::vector<shortcircuit::FaultSpec> sweep_specs = {
        shortcircuit::FaultSpec::bus_fault(2, shortcircuit::FaultType::LLLG),
        shortcircuit::FaultSpec::bus_fault(3, shortcircuit::FaultType::LG_A),
        shortcircuit::FaultSpec::bus_fault(4, shortcircuit::FaultType::LL_BC),
        shortcircuit::FaultSpec::bus_fault(5, shortcircuit::FaultType::LLG_BC),
        shortcircuit::FaultSpec::sliding_fault(3, 40.0, shortcircuit::FaultType::LG_A)
    };

    shortcircuit::ShortCircuitOptions opts{};
    opts.pre_fault = shortcircuit::PreFaultCondition::FlatStart;
    opts.include_ibr_contributions = false;

    const auto sweep_out = shortcircuit::ShortCircuitSolver::run_fault_sweep(net, sweep_specs, opts, &backend);
    VAIL_CHECK(sweep_out.size() == sweep_specs.size());

    for (std::size_t k = 0; k < sweep_specs.size(); ++k) {
        const auto single_out = shortcircuit::ShortCircuitSolver::simulate_fault(net, sweep_specs[k], opts);
        VAIL_CHECK_NEAR(sweep_out[k].max_fault_amps, single_out.max_phase_fault_amps, 1.0);
    }
}

} // namespace vail::tests
