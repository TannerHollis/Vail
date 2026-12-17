#include <vail/compute/gpu_backend.hpp>
#include <vail/core/benchmarks.hpp>
#include <vail/io/model_io.hpp>
#include <vail/powerflow/power_flow_solver.hpp>
#include <vail/protection/stepped_event.hpp>
#include <vail/shortcircuit/breaker_duty.hpp>
#include <vail/shortcircuit/short_circuit_solver.hpp>

#include <chrono>
#include <iomanip>
#include <iostream>

int main() {
    using namespace vail;

    std::cout << "==============================================================================\n";
    std::cout << "  VAIL POWER SYSTEMS SIMULATOR — Phase 1 & 2 (C++20 + GPU/CPU + Protection)\n";
    std::cout << "  Open-Source ASPEN OneLiner & Power Flow Replacement\n";
    std::cout << "==============================================================================\n\n";

    compute::GpuComputeBackend gpu_engine;
    const auto& dev = gpu_engine.device_info();
    std::cout << "[Compute Backend]\n";
    std::cout << "  Active Backend : " << dev.backend_name << "\n";
    std::cout << "  Device Name    : " << dev.device_name << " (" << dev.vendor_name << ")\n";
    std::cout << "  Compute Units  : " << dev.compute_units << " | FP64 Double Precision: "
              << (dev.supports_fp64 ? "YES" : "NO") << "\n\n";

    NetworkModel net = benchmarks::create_aspen_benchmark_6bus();
    auto relays = benchmarks::create_aspen_benchmark_relays();

    // 1. Solve Newton-Raphson Power Flow
    powerflow::PowerFlowOptions pf_opts{};
    pf_opts.method = powerflow::PowerFlowMethod::NewtonRaphson;
    pf_opts.enforce_q_limits = true;
    const auto pf_res = powerflow::PowerFlowSolver::solve(net, pf_opts, true);

    std::cout << "[1] Power Flow Solution (Newton-Raphson): "
              << (pf_res.converged ? "CONVERGED" : "FAILED")
              << " in " << pf_res.iterations << " iterations (Max dP = "
              << std::scientific << std::setprecision(2) << pf_res.max_p_mismatch_mw << " MW)\n";
    std::cout << std::fixed << std::setprecision(4);
    std::cout << "  ----------------------------------------------------------------------------\n";
    std::cout << "  Bus  Name          kV_Base   V(pu)    Angle(deg)   V(kV_LL)   P_Gen(MW)  Q_Gen(MVAr)\n";
    std::cout << "  ----------------------------------------------------------------------------\n";
    for (const auto& b : pf_res.bus_results) {
        std::cout << "  " << std::setw(3) << b.bus_id << "  "
                  << std::left << std::setw(12) << b.bus_name << std::right
                  << std::setw(8) << std::setprecision(1) << (b.v_kv_ll / b.v_mag_pu)
                  << std::setw(9) << std::setprecision(4) << b.v_mag_pu
                  << std::setw(11) << std::setprecision(2) << b.v_ang_deg
                  << std::setw(11) << std::setprecision(2) << b.v_kv_ll
                  << std::setw(11) << std::setprecision(1) << b.p_gen_mw
                  << std::setw(12) << std::setprecision(1) << b.q_gen_mvar << "\n";
    }
    std::cout << "\n";

    // 2. Classical Faults at Bus 3 (SUBB_138) initialized from Power Flow
    shortcircuit::ShortCircuitOptions sc_opts{};
    sc_opts.pre_fault = shortcircuit::PreFaultCondition::PowerFlow;
    sc_opts.include_transformer_phase_shift = true;
    sc_opts.include_ibr_contributions = true;

    std::cout << "[2] Short-Circuit Analysis at Bus 3 (SUBB_138, 138.0 kV) — Pre-Fault: Power Flow + IEEE 2800 IBR\n";
    const std::pair<const char*, shortcircuit::FaultType> fault_cases[] = {
        {"3LG (Three-Phase)",            shortcircuit::FaultType::LLLG},
        {"1LG (Phase A to Ground)",      shortcircuit::FaultType::LG_A},
        {"2L  (Phase B to Phase C)",     shortcircuit::FaultType::LL_BC},
        {"2LG (Phase B-C to Ground)",    shortcircuit::FaultType::LLG_BC}
    };

    for (const auto& [label, ftype] : fault_cases) {
        const auto fres = shortcircuit::ShortCircuitSolver::simulate_fault(
            net, shortcircuit::FaultSpec::bus_fault(3, ftype), sc_opts);
        std::cout << "  * " << std::left << std::setw(28) << label << std::right
                  << " | |Ia| = " << std::setw(8) << std::setprecision(1) << std::abs(fres.i_fault_abc_amps.a) << " A"
                  << " | |Ib| = " << std::setw(8) << std::abs(fres.i_fault_abc_amps.b) << " A"
                  << " | |Ic| = " << std::setw(8) << std::abs(fres.i_fault_abc_amps.c) << " A"
                  << " | 3I0 = "  << std::setw(8) << std::abs(fres.i_fault_012_pu.v0 * 3.0 * units::base_current_amps(100.0, 138.0)) << " A\n";
    }
    std::cout << "\n";

    // 3. Stepped-Event Protection Simulation (Step-Distance on Line 1 vs. POTT Pilot Scheme on Line 2)
    std::cout << "[3] Stepped-Event Protection Simulation — 1LG Fault at 85% of Line 1 (Step-Distance) vs Line 2 (POTT)\n";
    const auto step_l1 = protection::ProtectionEngine::run_stepped_event(
        net, relays, shortcircuit::FaultSpec::sliding_fault(1, 85.0, shortcircuit::FaultType::LG_A), sc_opts);
    std::cout << "  Line 1 (Step-Distance) Clearing Timeline (" << (step_l1.fault_isolated ? "ISOLATED" : "UNISOLATED")
              << " in " << std::setprecision(3) << step_l1.total_clearing_time_sec << " s / "
              << std::setprecision(1) << step_l1.total_clearing_cycles << " cycles):\n";
    for (const auto& ev : step_l1.timeline) {
        std::cout << "    [t = " << std::setw(6) << std::setprecision(3) << ev.time_sec << " s | "
                  << std::setw(4) << std::setprecision(1) << ev.time_cycles << " cyc] "
                  << ev.description << "\n";
    }

    const auto step_l2 = protection::ProtectionEngine::run_stepped_event(
        net, relays, shortcircuit::FaultSpec::sliding_fault(2, 85.0, shortcircuit::FaultType::LG_A), sc_opts);
    std::cout << "  Line 2 (POTT Pilot Scheme) Clearing Timeline (" << (step_l2.fault_isolated ? "ISOLATED" : "UNISOLATED")
              << " in " << std::setprecision(3) << step_l2.total_clearing_time_sec << " s / "
              << std::setprecision(1) << step_l2.total_clearing_cycles << " cycles):\n";
    for (const auto& ev : step_l2.timeline) {
        std::cout << "    [t = " << std::setw(6) << std::setprecision(3) << ev.time_sec << " s | "
                  << std::setw(4) << std::setprecision(1) << ev.time_cycles << " cyc] "
                  << ev.description << "\n";
    }
    std::cout << "\n";

    // 4. IEEE C37.010 Circuit Breaker Duty & IEEE 1584-2018 Arc-Flash Analysis
    std::cout << "[4] IEEE C37.010 Breaker Duty & IEEE 1584-2018 Arc-Flash Hazard Summary\n";
    const std::vector<shortcircuit::BreakerRatingSpec> breakers = {
        {1, "CB_SUBA_138", 2, 138.0, 40.0, 2.0},
        {2, "CB_SUBB_138", 3, 138.0, 40.0, 2.0},
        {3, "CB_SUBB_230", 4, 230.0, 50.0, 2.0}
    };
    const auto duty_list = shortcircuit::BreakerDutyAnalyzer::evaluate_breaker_duty(net, breakers, sc_opts);
    for (const auto& d : duty_list) {
        std::cout << "  * Breaker " << std::left << std::setw(12) << d.breaker_name << std::right
                  << " (" << std::setw(5) << std::setprecision(1) << d.base_kv << " kV) | Sym = "
                  << std::setw(5) << std::setprecision(2) << d.max_sym_ka << " kA | X/R = "
                  << std::setw(5) << std::setprecision(1) << d.xr_ratio << " | Mom = "
                  << std::setw(5) << std::setprecision(2) << d.momentary_asym_ka << " kA | Int Duty = "
                  << std::setw(5) << d.interrupting_duty_ka << " kA ("
                  << std::setw(4) << std::setprecision(1) << d.duty_pct << "% of " << d.rated_interrupting_ka << " kA)\n";
    }
    const auto af = shortcircuit::BreakerDutyAnalyzer::evaluate_arc_flash_ieee1584(
        net, 3, step_l2.total_clearing_time_sec, 36.0, 152.0, sc_opts);
    std::cout << "  * Arc-Flash at " << af.bus_name << " (t_clear = " << std::setprecision(3) << af.clearing_time_sec
              << " s): Incident Energy = " << std::setprecision(2) << af.incident_energy_cal_cm2
              << " cal/cm^2 | Boundary = " << std::setprecision(1) << af.arc_flash_boundary_inches
              << " in | PPE Category = " << af.ppe_category << "\n\n";

    // 5. GPU vs. Multi-Threaded CPU Batch Fault Sweep Benchmark (100,000 Faults)
    constexpr std::size_t kBatchSize = 100000;
    std::vector<compute::BatchedFaultTask> batch_tasks(kBatchSize);
    for (std::size_t i = 0; i < kBatchSize; ++i) {
        compute::BatchedFaultTask t{};
        t.fault_bus_idx = static_cast<int>(i % 6);
        t.fault_type_code = static_cast<int>(i % 10);
        t.v_pre_pu = {1.02, 0.0};
        t.z0_th_pu = {0.015 + 0.0000001 * static_cast<double>(i % 100), 0.145};
        t.z1_th_pu = {0.008, 0.062};
        t.z2_th_pu = {0.008, 0.062};
        t.z_fault_pu = {0.001 * static_cast<double>(i % 5), 0.0};
        batch_tasks[i] = t;
    }

    const auto t0_cpu = std::chrono::steady_clock::now();
    const auto cpu_batch = gpu_engine.execute_batched_faults(batch_tasks, false);
    const auto t1_cpu = std::chrono::steady_clock::now();
    const double cpu_ms = std::chrono::duration<double, std::milli>(t1_cpu - t0_cpu).count();

    std::cout << "[5] High-Throughput Batch Fault Sweep (" << kBatchSize << " Faults: 3LG/1LG/2L/2LG)\n";
    std::cout << "  * Multi-Threaded C++20 CPU Time : " << std::setprecision(2) << cpu_ms << " ms\n";

    if (gpu_engine.has_gpu()) {
        (void)gpu_engine.execute_batched_faults({batch_tasks[0]}, true);
        const auto t0_gpu = std::chrono::steady_clock::now();
        const auto gpu_batch = gpu_engine.execute_batched_faults(batch_tasks, true);
        const auto t1_gpu = std::chrono::steady_clock::now();
        const double gpu_ms = std::chrono::duration<double, std::milli>(t1_gpu - t0_gpu).count();

        double max_err = 0.0;
        for (std::size_t i = 0; i < kBatchSize; ++i) {
            max_err = std::max(max_err, std::abs(cpu_batch[i].i_fault_abc_pu.a - gpu_batch[i].i_fault_abc_pu.a));
        }
        std::cout << "  * GPU OpenCL FP64 Kernel Time   : " << std::setprecision(2) << gpu_ms << " ms\n";
        std::cout << "  * Max |I_GPU - I_CPU| Discrepancy: " << std::scientific << max_err << " pu\n";
    }

    std::cout << "\n==============================================================================\n";
    return 0;
}
