#pragma once

#include <vail/core/types.hpp>

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace vail::compute {

/// Packed GPU-friendly task descriptor for batched classical/sliding/contingency fault sweeps.
struct BatchedFaultTask {
    int fault_bus_idx{0};
    /// Fault type code:
    /// 0 = 3LG/3L, 1 = 1LG_A, 2 = 1LG_B, 3 = 1LG_C,
    /// 4 = 2L_BC,  5 = 2L_CA, 6 = 2L_AB,
    /// 7 = 2LG_BC, 8 = 2LG_CA, 9 = 2LG_AB
    int fault_type_code{0};
    Complex v_pre_pu{1.0, 0.0};
    Complex z0_th_pu{0.0, 0.1};
    Complex z1_th_pu{0.0, 0.1};
    Complex z2_th_pu{0.0, 0.1};
    Complex z_fault_pu{0.0, 0.0};
};

/// Packed GPU output per fault task (sequence currents, phase currents, and faulted bus phase voltages).
struct BatchedFaultOutput {
    Seq012 i_fault_012_pu{};
    PhaseABC i_fault_abc_pu{};
    Seq012 v_bus_012_pu{};
    PhaseABC v_bus_abc_pu{};
};

struct ComputeDeviceInfo {
    bool gpu_available{false};
    std::string backend_name{"CPU Multi-Threaded C++20"};
    std::string device_name{"Host CPU"};
    std::string vendor_name{"Generic"};
    std::uint32_t compute_units{1};
    bool supports_fp64{true};
};

/// Cross-platform GPU + Multi-Core CPU Compute Engine.
/// Dynamically loads OpenCL at runtime on Windows (OpenCL.dll), Linux (libOpenCL.so), and macOS (OpenCL.framework)
/// with zero compile-time SDK requirements, and falls back to multi-threaded C++20 CPU execution when needed.
class GpuComputeBackend {
public:
    GpuComputeBackend();
    ~GpuComputeBackend();

    GpuComputeBackend(const GpuComputeBackend&) = delete;
    GpuComputeBackend& operator=(const GpuComputeBackend&) = delete;

    [[nodiscard]] const ComputeDeviceInfo& device_info() const noexcept;
    [[nodiscard]] bool has_gpu() const noexcept;

    /// Execute a batch of fault tasks on the GPU (or multi-threaded CPU if force_cpu == true or no GPU).
    [[nodiscard]] std::vector<BatchedFaultOutput> execute_batched_faults(
        const std::vector<BatchedFaultTask>& tasks,
        bool prefer_gpu = true) const;

    /// Compute post-fault positive-sequence bus voltages across (num_tasks x num_buses) on GPU or CPU:
    /// V1_post[task, bus] = V1_pre[bus] - Z1_col[fault_bus_of_task, bus] * I1_fault[task]
    [[nodiscard]] std::vector<Complex> compute_batched_post_fault_v1(
        const std::vector<Complex>& v1_pre_bus,
        const std::vector<Complex>& z1_dense_matrix, // num_buses x num_buses row-major
        const std::vector<BatchedFaultTask>& tasks,
        const std::vector<BatchedFaultOutput>& fault_outputs,
        bool prefer_gpu = true) const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace vail::compute
