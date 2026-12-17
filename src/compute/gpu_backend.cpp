#include <vail/compute/gpu_backend.hpp>

#include <algorithm>
#include <cstring>
#include <thread>

#if defined(_WIN32)
#include <windows.h>
#else
#include <dlfcn.h>
#endif

namespace vail::compute {

namespace {

// Minimal portable OpenCL ABI types & constants (zero external header dependency!)
using cl_int = std::int32_t;
using cl_uint = std::uint32_t;
using cl_ulong = std::uint64_t;
using cl_bitfield = cl_ulong;
using cl_device_type = cl_bitfield;
using cl_mem_flags = cl_bitfield;
using cl_platform_id = void*;
using cl_device_id = void*;
using cl_context = void*;
using cl_command_queue = void*;
using cl_mem = void*;
using cl_program = void*;
using cl_kernel = void*;

constexpr cl_int CL_SUCCESS = 0;
constexpr cl_device_type CL_DEVICE_TYPE_GPU = (1ULL << 2);
constexpr cl_uint CL_DEVICE_NAME = 0x102B;
constexpr cl_uint CL_DEVICE_VENDOR = 0x102C;
constexpr cl_uint CL_DEVICE_MAX_COMPUTE_UNITS = 0x1002;
constexpr cl_uint CL_DEVICE_EXTENSIONS = 0x1030;
constexpr cl_mem_flags CL_MEM_READ_ONLY = (1ULL << 2);
constexpr cl_mem_flags CL_MEM_WRITE_ONLY = (1ULL << 1);
constexpr cl_mem_flags CL_MEM_COPY_HOST_PTR = (1ULL << 5);

#if defined(_WIN32)
#define VAIL_CL_API __stdcall
#else
#define VAIL_CL_API
#endif

using PFN_clGetPlatformIDs = cl_int(VAIL_CL_API*)(cl_uint, cl_platform_id*, cl_uint*);
using PFN_clGetDeviceIDs = cl_int(VAIL_CL_API*)(cl_platform_id, cl_device_type, cl_uint, cl_device_id*, cl_uint*);
using PFN_clGetDeviceInfo = cl_int(VAIL_CL_API*)(cl_device_id, cl_uint, std::size_t, void*, std::size_t*);
using PFN_clCreateContext = cl_context(VAIL_CL_API*)(const void*, cl_uint, const cl_device_id*, void*, void*, cl_int*);
using PFN_clCreateCommandQueue = cl_command_queue(VAIL_CL_API*)(cl_context, cl_device_id, cl_ulong, cl_int*);
using PFN_clCreateProgramWithSource = cl_program(VAIL_CL_API*)(cl_context, cl_uint, const char**, const std::size_t*, cl_int*);
using PFN_clBuildProgram = cl_int(VAIL_CL_API*)(cl_program, cl_uint, const cl_device_id*, const char*, void*, void*);
using PFN_clCreateKernel = cl_kernel(VAIL_CL_API*)(cl_program, const char*, cl_int*);
using PFN_clCreateBuffer = cl_mem(VAIL_CL_API*)(cl_context, cl_mem_flags, std::size_t, void*, cl_int*);
using PFN_clSetKernelArg = cl_int(VAIL_CL_API*)(cl_kernel, cl_uint, std::size_t, const void*);
using PFN_clEnqueueNDRangeKernel = cl_int(VAIL_CL_API*)(
    cl_command_queue, cl_kernel, cl_uint, const std::size_t*, const std::size_t*, const std::size_t*,
    cl_uint, const void*, void*);
using PFN_clEnqueueReadBuffer = cl_int(VAIL_CL_API*)(
    cl_command_queue, cl_mem, cl_uint, std::size_t, std::size_t, void*, cl_uint, const void*, void*);
using PFN_clFinish = cl_int(VAIL_CL_API*)(cl_command_queue);
using PFN_clReleaseMemObject = cl_int(VAIL_CL_API*)(cl_mem);
using PFN_clReleaseKernel = cl_int(VAIL_CL_API*)(cl_kernel);
using PFN_clReleaseProgram = cl_int(VAIL_CL_API*)(cl_program);
using PFN_clReleaseCommandQueue = cl_int(VAIL_CL_API*)(cl_command_queue);
using PFN_clReleaseContext = cl_int(VAIL_CL_API*)(cl_context);

// Host-side single-task solver (shared by CPU multi-threaded worker and verified against GPU kernel)
BatchedFaultOutput solve_single_fault_cpu(const BatchedFaultTask& t) noexcept {
    BatchedFaultOutput out{};
    const Complex vf = t.v_pre_pu;
    const Complex z0 = t.z0_th_pu;
    const Complex z1 = t.z1_th_pu;
    const Complex z2 = t.z2_th_pu;
    const Complex zf = t.z_fault_pu;

    // Phase rotation operators for Phase B or Phase C referenced faults:
    // For Phase A reference: rot1 = 1, rot2 = 1
    // For Phase B reference: V1_B = a^2 * V1_A, V2_B = a * V2_A => rot1 = a^2, rot2 = a
    // For Phase C reference: V1_C = a * V1_A,   V2_C = a^2 * V2_A => rot1 = a, rot2 = a^2
    Complex rot1{1.0, 0.0};
    Complex rot2{1.0, 0.0};
    if (t.fault_type_code == 2 || t.fault_type_code == 5 || t.fault_type_code == 8) {
        rot1 = kAlpha2;
        rot2 = kAlpha;
    } else if (t.fault_type_code == 3 || t.fault_type_code == 6 || t.fault_type_code == 9) {
        rot1 = kAlpha;
        rot2 = kAlpha2;
    }

    Seq012 i_ref{};
    if (t.fault_type_code == 0) {
        // 3LG / 3L fault
        const Complex denom = z1 + zf;
        i_ref.v1 = (std::abs(denom) > 1e-15) ? (vf / denom) : Complex{0.0, 0.0};
        i_ref.v2 = {0.0, 0.0};
        i_ref.v0 = {0.0, 0.0};
    } else if (t.fault_type_code >= 1 && t.fault_type_code <= 3) {
        // 1LG fault (A-G, B-G, C-G)
        const Complex vf_ref = vf * rot1;
        const Complex denom = z0 + z1 + z2 + 3.0 * zf;
        const Complex i_seq = (std::abs(denom) > 1e-15) ? (vf_ref / denom) : Complex{0.0, 0.0};
        i_ref.v0 = i_seq;
        i_ref.v1 = i_seq;
        i_ref.v2 = i_seq;
    } else if (t.fault_type_code >= 4 && t.fault_type_code <= 6) {
        // 2L fault (B-C, C-A, A-B)
        const Complex vf_ref = vf * rot1;
        const Complex denom = z1 + z2 + zf;
        const Complex i1_ref = (std::abs(denom) > 1e-15) ? (vf_ref / denom) : Complex{0.0, 0.0};
        i_ref.v0 = {0.0, 0.0};
        i_ref.v1 = i1_ref;
        i_ref.v2 = -i1_ref;
    } else if (t.fault_type_code >= 7 && t.fault_type_code <= 9) {
        // 2LG fault (BC-G, CA-G, AB-G)
        const Complex vf_ref = vf * rot1;
        const Complex z0_eff = z0 + 3.0 * zf;
        const Complex z_par_denom = z2 + z0_eff;
        const Complex z_par = (std::abs(z_par_denom) > 1e-15) ? ((z2 * z0_eff) / z_par_denom) : Complex{0.0, 0.0};
        const Complex denom = z1 + z_par;
        const Complex i1_ref = (std::abs(denom) > 1e-15) ? (vf_ref / denom) : Complex{0.0, 0.0};
        i_ref.v1 = i1_ref;
        i_ref.v2 = (std::abs(z_par_denom) > 1e-15) ? (-i1_ref * (z0_eff / z_par_denom)) : Complex{0.0, 0.0};
        i_ref.v0 = (std::abs(z_par_denom) > 1e-15) ? (-i1_ref * (z2 / z_par_denom)) : Complex{0.0, 0.0};
    }

    // Rotate reference sequence currents back to Phase A reference:
    // I1_A = conj(rot1) * I1_ref = rot2 * I1_ref, I2_A = conj(rot2) * I2_ref = rot1 * I2_ref
    out.i_fault_012_pu.v0 = i_ref.v0;
    out.i_fault_012_pu.v1 = i_ref.v1 * rot2;
    out.i_fault_012_pu.v2 = i_ref.v2 * rot1;
    out.i_fault_abc_pu = out.i_fault_012_pu.to_abc();

    out.v_bus_012_pu.v0 = -z0 * out.i_fault_012_pu.v0;
    out.v_bus_012_pu.v1 = vf - z1 * out.i_fault_012_pu.v1;
    out.v_bus_012_pu.v2 = -z2 * out.i_fault_012_pu.v2;
    out.v_bus_abc_pu = out.v_bus_012_pu.to_abc();
    return out;
}

const char* kOpenCLProgramSource = R"CLC(
#pragma OPENCL EXTENSION cl_khr_fp64 : enable

typedef struct {
    int fault_bus_idx;
    int fault_type_code;
    int pad0;
    int pad1;
    double2 v_pre;
    double2 z0;
    double2 z1;
    double2 z2;
    double2 zf;
} GpuFaultTask;

typedef struct {
    double2 i0;
    double2 i1;
    double2 i2;
    double2 ia;
    double2 ib;
    double2 ic;
    double2 v0;
    double2 v1;
    double2 v2;
    double2 va;
    double2 vb;
    double2 vc;
} GpuFaultOut;

inline double2 cmul(double2 a, double2 b) {
    return (double2)(a.x * b.x - a.y * b.y, a.x * b.y + a.y * b.x);
}

inline double2 cdiv(double2 a, double2 b) {
    double denom = b.x * b.x + b.y * b.y;
    if (denom < 1e-30) return (double2)(0.0, 0.0);
    return (double2)((a.x * b.x + a.y * b.y) / denom, (a.y * b.x - a.x * b.y) / denom);
}

__kernel void solve_batched_faults(
    __global const GpuFaultTask* tasks,
    __global GpuFaultOut* outs,
    const int num_tasks)
{
    int gid = get_global_id(0);
    if (gid >= num_tasks) return;

    GpuFaultTask t = tasks[gid];
    double2 alpha  = (double2)(-0.5,  0.86602540378443864676);
    double2 alpha2 = (double2)(-0.5, -0.86602540378443864676);

    double2 rot1 = (double2)(1.0, 0.0);
    double2 rot2 = (double2)(1.0, 0.0);
    if (t.fault_type_code == 2 || t.fault_type_code == 5 || t.fault_type_code == 8) {
        rot1 = alpha2;
        rot2 = alpha;
    } else if (t.fault_type_code == 3 || t.fault_type_code == 6 || t.fault_type_code == 9) {
        rot1 = alpha;
        rot2 = alpha2;
    }

    double2 i0_ref = (double2)(0.0, 0.0);
    double2 i1_ref = (double2)(0.0, 0.0);
    double2 i2_ref = (double2)(0.0, 0.0);

    if (t.fault_type_code == 0) {
        i1_ref = cdiv(t.v_pre, t.z1 + t.zf);
    } else if (t.fault_type_code >= 1 && t.fault_type_code <= 3) {
        double2 vf_ref = cmul(t.v_pre, rot1);
        double2 denom = t.z0 + t.z1 + t.z2 + 3.0 * t.zf;
        double2 iseq = cdiv(vf_ref, denom);
        i0_ref = iseq;
        i1_ref = iseq;
        i2_ref = iseq;
    } else if (t.fault_type_code >= 4 && t.fault_type_code <= 6) {
        double2 vf_ref = cmul(t.v_pre, rot1);
        double2 denom = t.z1 + t.z2 + t.zf;
        i1_ref = cdiv(vf_ref, denom);
        i2_ref = -i1_ref;
    } else if (t.fault_type_code >= 7 && t.fault_type_code <= 9) {
        double2 vf_ref = cmul(t.v_pre, rot1);
        double2 z0_eff = t.z0 + 3.0 * t.zf;
        double2 z_par_denom = t.z2 + z0_eff;
        double2 z_par = cdiv(cmul(t.z2, z0_eff), z_par_denom);
        i1_ref = cdiv(vf_ref, t.z1 + z_par);
        i2_ref = cmul(-i1_ref, cdiv(z0_eff, z_par_denom));
        i0_ref = cmul(-i1_ref, cdiv(t.z2, z_par_denom));
    }

    double2 i0 = i0_ref;
    double2 i1 = cmul(i1_ref, rot2);
    double2 i2 = cmul(i2_ref, rot1);

    double2 ia = i0 + i1 + i2;
    double2 ib = i0 + cmul(alpha2, i1) + cmul(alpha, i2);
    double2 ic = i0 + cmul(alpha, i1)  + cmul(alpha2, i2);

    double2 v0 = -cmul(t.z0, i0);
    double2 v1 = t.v_pre - cmul(t.z1, i1);
    double2 v2 = -cmul(t.z2, i2);

    double2 va = v0 + v1 + v2;
    double2 vb = v0 + cmul(alpha2, v1) + cmul(alpha, v2);
    double2 vc = v0 + cmul(alpha, v1)  + cmul(alpha2, v2);

    GpuFaultOut o;
    o.i0 = i0; o.i1 = i1; o.i2 = i2;
    o.ia = ia; o.ib = ib; o.ic = ic;
    o.v0 = v0; o.v1 = v1; o.v2 = v2;
    o.va = va; o.vb = vb; o.vc = vc;
    outs[gid] = o;
}

__kernel void compute_post_fault_v1(
    __global const double2* v1_pre,
    __global const double2* z1_dense,
    __global const int* fault_bus_indices,
    __global const double2* i1_faults,
    __global double2* v1_post,
    const int num_tasks,
    const int num_buses)
{
    int gid = get_global_id(0);
    int total = num_tasks * num_buses;
    if (gid >= total) return;

    int task_idx = gid / num_buses;
    int bus_idx  = gid % num_buses;
    int f_bus    = fault_bus_indices[task_idx];

    double2 z_bf = z1_dense[bus_idx * num_buses + f_bus];
    double2 i1_f = i1_faults[task_idx];
    v1_post[gid] = v1_pre[bus_idx] - cmul(z_bf, i1_f);
}
)CLC";

} // namespace

struct GpuComputeBackend::Impl {
    ComputeDeviceInfo info{};
    void* lib_handle{nullptr};

    PFN_clGetPlatformIDs clGetPlatformIDs{nullptr};
    PFN_clGetDeviceIDs clGetDeviceIDs{nullptr};
    PFN_clGetDeviceInfo clGetDeviceInfo{nullptr};
    PFN_clCreateContext clCreateContext{nullptr};
    PFN_clCreateCommandQueue clCreateCommandQueue{nullptr};
    PFN_clCreateProgramWithSource clCreateProgramWithSource{nullptr};
    PFN_clBuildProgram clBuildProgram{nullptr};
    PFN_clCreateKernel clCreateKernel{nullptr};
    PFN_clCreateBuffer clCreateBuffer{nullptr};
    PFN_clSetKernelArg clSetKernelArg{nullptr};
    PFN_clEnqueueNDRangeKernel clEnqueueNDRangeKernel{nullptr};
    PFN_clEnqueueReadBuffer clEnqueueReadBuffer{nullptr};
    PFN_clFinish clFinish{nullptr};
    PFN_clReleaseMemObject clReleaseMemObject{nullptr};
    PFN_clReleaseKernel clReleaseKernel{nullptr};
    PFN_clReleaseProgram clReleaseProgram{nullptr};
    PFN_clReleaseCommandQueue clReleaseCommandQueue{nullptr};
    PFN_clReleaseContext clReleaseContext{nullptr};

    cl_context context{nullptr};
    cl_command_queue queue{nullptr};
    cl_program program{nullptr};
    cl_kernel fault_kernel{nullptr};
    cl_kernel v1_kernel{nullptr};

    Impl() {
        info.compute_units = std::max(1u, std::thread::hardware_concurrency());
#if defined(VAIL_ENABLE_GPU)
        init_opencl();
#endif
    }

    ~Impl() {
        if (v1_kernel && clReleaseKernel) clReleaseKernel(v1_kernel);
        if (fault_kernel && clReleaseKernel) clReleaseKernel(fault_kernel);
        if (program && clReleaseProgram) clReleaseProgram(program);
        if (queue && clReleaseCommandQueue) clReleaseCommandQueue(queue);
        if (context && clReleaseContext) clReleaseContext(context);
        if (lib_handle) {
#if defined(_WIN32)
            FreeLibrary(static_cast<HMODULE>(lib_handle));
#else
            dlclose(lib_handle);
#endif
        }
    }

    void* load_sym(const char* name) {
        if (!lib_handle) return nullptr;
#if defined(_WIN32)
        return reinterpret_cast<void*>(GetProcAddress(static_cast<HMODULE>(lib_handle), name));
#else
        return dlsym(lib_handle, name);
#endif
    }

    void init_opencl() {
#if defined(_WIN32)
        lib_handle = static_cast<void*>(LoadLibraryA("OpenCL.dll"));
#elif defined(__APPLE__)
        lib_handle = dlopen("/System/Library/Frameworks/OpenCL.framework/OpenCL", RTLD_LAZY);
#else
        lib_handle = dlopen("libOpenCL.so.1", RTLD_LAZY);
        if (!lib_handle) lib_handle = dlopen("libOpenCL.so", RTLD_LAZY);
#endif
        if (!lib_handle) return;

        clGetPlatformIDs = reinterpret_cast<PFN_clGetPlatformIDs>(load_sym("clGetPlatformIDs"));
        clGetDeviceIDs = reinterpret_cast<PFN_clGetDeviceIDs>(load_sym("clGetDeviceIDs"));
        clGetDeviceInfo = reinterpret_cast<PFN_clGetDeviceInfo>(load_sym("clGetDeviceInfo"));
        clCreateContext = reinterpret_cast<PFN_clCreateContext>(load_sym("clCreateContext"));
        clCreateCommandQueue = reinterpret_cast<PFN_clCreateCommandQueue>(load_sym("clCreateCommandQueue"));
        clCreateProgramWithSource = reinterpret_cast<PFN_clCreateProgramWithSource>(load_sym("clCreateProgramWithSource"));
        clBuildProgram = reinterpret_cast<PFN_clBuildProgram>(load_sym("clBuildProgram"));
        clCreateKernel = reinterpret_cast<PFN_clCreateKernel>(load_sym("clCreateKernel"));
        clCreateBuffer = reinterpret_cast<PFN_clCreateBuffer>(load_sym("clCreateBuffer"));
        clSetKernelArg = reinterpret_cast<PFN_clSetKernelArg>(load_sym("clSetKernelArg"));
        clEnqueueNDRangeKernel = reinterpret_cast<PFN_clEnqueueNDRangeKernel>(load_sym("clEnqueueNDRangeKernel"));
        clEnqueueReadBuffer = reinterpret_cast<PFN_clEnqueueReadBuffer>(load_sym("clEnqueueReadBuffer"));
        clFinish = reinterpret_cast<PFN_clFinish>(load_sym("clFinish"));
        clReleaseMemObject = reinterpret_cast<PFN_clReleaseMemObject>(load_sym("clReleaseMemObject"));
        clReleaseKernel = reinterpret_cast<PFN_clReleaseKernel>(load_sym("clReleaseKernel"));
        clReleaseProgram = reinterpret_cast<PFN_clReleaseProgram>(load_sym("clReleaseProgram"));
        clReleaseCommandQueue = reinterpret_cast<PFN_clReleaseCommandQueue>(load_sym("clReleaseCommandQueue"));
        clReleaseContext = reinterpret_cast<PFN_clReleaseContext>(load_sym("clReleaseContext"));

        if (!clGetPlatformIDs || !clGetDeviceIDs || !clCreateContext || !clCreateCommandQueue ||
            !clCreateProgramWithSource || !clBuildProgram || !clCreateKernel || !clCreateBuffer ||
            !clSetKernelArg || !clEnqueueNDRangeKernel || !clEnqueueReadBuffer || !clFinish) {
            return;
        }

        cl_uint num_platforms = 0;
        if (clGetPlatformIDs(0, nullptr, &num_platforms) != CL_SUCCESS || num_platforms == 0) return;

        std::vector<cl_platform_id> platforms(num_platforms);
        clGetPlatformIDs(num_platforms, platforms.data(), nullptr);

        cl_device_id chosen_device = nullptr;
        for (auto plat : platforms) {
            cl_uint num_devs = 0;
            if (clGetDeviceIDs(plat, CL_DEVICE_TYPE_GPU, 0, nullptr, &num_devs) == CL_SUCCESS && num_devs > 0) {
                std::vector<cl_device_id> devs(num_devs);
                clGetDeviceIDs(plat, CL_DEVICE_TYPE_GPU, num_devs, devs.data(), nullptr);
                for (auto d : devs) {
                    char ext_buf[4096] = {0};
                    clGetDeviceInfo(d, CL_DEVICE_EXTENSIONS, sizeof(ext_buf) - 1, ext_buf, nullptr);
                    if (std::strstr(ext_buf, "cl_khr_fp64") != nullptr) {
                        chosen_device = d;
                        break;
                    }
                }
            }
            if (chosen_device) break;
        }

        if (!chosen_device) return;

        cl_int err = 0;
        context = clCreateContext(nullptr, 1, &chosen_device, nullptr, nullptr, &err);
        if (err != CL_SUCCESS || !context) return;

        queue = clCreateCommandQueue(context, chosen_device, 0, &err);
        if (err != CL_SUCCESS || !queue) return;

        const char* src = kOpenCLProgramSource;
        const std::size_t src_len = std::strlen(src);
        program = clCreateProgramWithSource(context, 1, &src, &src_len, &err);
        if (err != CL_SUCCESS || !program) return;

        if (clBuildProgram(program, 1, &chosen_device, nullptr, nullptr, nullptr) != CL_SUCCESS) {
            return;
        }

        fault_kernel = clCreateKernel(program, "solve_batched_faults", &err);
        if (err != CL_SUCCESS || !fault_kernel) return;

        v1_kernel = clCreateKernel(program, "compute_post_fault_v1", &err);
        if (err != CL_SUCCESS || !v1_kernel) return;

        char name_buf[256] = {0};
        char vendor_buf[256] = {0};
        cl_uint cu = 1;
        clGetDeviceInfo(chosen_device, CL_DEVICE_NAME, sizeof(name_buf) - 1, name_buf, nullptr);
        clGetDeviceInfo(chosen_device, CL_DEVICE_VENDOR, sizeof(vendor_buf) - 1, vendor_buf, nullptr);
        clGetDeviceInfo(chosen_device, CL_DEVICE_MAX_COMPUTE_UNITS, sizeof(cu), &cu, nullptr);

        info.gpu_available = true;
        info.backend_name = "GPU OpenCL FP64";
        info.device_name = name_buf;
        info.vendor_name = vendor_buf;
        info.compute_units = cu;
        info.supports_fp64 = true;
    }
};

GpuComputeBackend::GpuComputeBackend() : impl_(std::make_unique<Impl>()) {}
GpuComputeBackend::~GpuComputeBackend() = default;

const ComputeDeviceInfo& GpuComputeBackend::device_info() const noexcept {
    return impl_->info;
}

bool GpuComputeBackend::has_gpu() const noexcept {
    return impl_->info.gpu_available;
}

std::vector<BatchedFaultOutput> GpuComputeBackend::execute_batched_faults(
    const std::vector<BatchedFaultTask>& tasks,
    bool prefer_gpu) const {
    const std::size_t n = tasks.size();
    std::vector<BatchedFaultOutput> results(n);
    if (n == 0) return results;

    if (prefer_gpu && impl_->info.gpu_available && impl_->fault_kernel) {
        // Pack tasks with explicit 16-byte field alignment matching OpenCL struct GpuFaultTask
        struct ClTask {
            std::int32_t fault_bus_idx;
            std::int32_t fault_type_code;
            std::int32_t pad0;
            std::int32_t pad1;
            double v_pre_r, v_pre_i;
            double z0_r, z0_i;
            double z1_r, z1_i;
            double z2_r, z2_i;
            double zf_r, zf_i;
        };
        struct ClOut {
            double i0_r, i0_i, i1_r, i1_i, i2_r, i2_i;
            double ia_r, ia_i, ib_r, ib_i, ic_r, ic_i;
            double v0_r, v0_i, v1_r, v1_i, v2_r, v2_i;
            double va_r, va_i, vb_r, vb_i, vc_r, vc_i;
        };

        std::vector<ClTask> cl_tasks(n);
        for (std::size_t i = 0; i < n; ++i) {
            cl_tasks[i] = ClTask{
                tasks[i].fault_bus_idx,
                tasks[i].fault_type_code,
                0,
                0,
                tasks[i].v_pre_pu.real(), tasks[i].v_pre_pu.imag(),
                tasks[i].z0_th_pu.real(), tasks[i].z0_th_pu.imag(),
                tasks[i].z1_th_pu.real(), tasks[i].z1_th_pu.imag(),
                tasks[i].z2_th_pu.real(), tasks[i].z2_th_pu.imag(),
                tasks[i].z_fault_pu.real(), tasks[i].z_fault_pu.imag()
            };
        }

        cl_int err1 = 0, err2 = 0;
        cl_mem d_in = impl_->clCreateBuffer(
            impl_->context, CL_MEM_READ_ONLY | CL_MEM_COPY_HOST_PTR,
            n * sizeof(ClTask), cl_tasks.data(), &err1);
        cl_mem d_out = impl_->clCreateBuffer(
            impl_->context, CL_MEM_WRITE_ONLY,
            n * sizeof(ClOut), nullptr, &err2);

        if (err1 == CL_SUCCESS && err2 == CL_SUCCESS && d_in && d_out) {
            const int num_tasks_int = static_cast<int>(n);
            impl_->clSetKernelArg(impl_->fault_kernel, 0, sizeof(cl_mem), &d_in);
            impl_->clSetKernelArg(impl_->fault_kernel, 1, sizeof(cl_mem), &d_out);
            impl_->clSetKernelArg(impl_->fault_kernel, 2, sizeof(int), &num_tasks_int);

            const std::size_t global_work_size = ((n + 63) / 64) * 64;
            const std::size_t local_work_size = 64;

            if (impl_->clEnqueueNDRangeKernel(
                    impl_->queue, impl_->fault_kernel, 1, nullptr,
                    &global_work_size, &local_work_size, 0, nullptr, nullptr) == CL_SUCCESS) {
                std::vector<ClOut> cl_outs(n);
                if (impl_->clEnqueueReadBuffer(
                        impl_->queue, d_out, 1, 0, n * sizeof(ClOut),
                        cl_outs.data(), 0, nullptr, nullptr) == CL_SUCCESS) {
                    impl_->clFinish(impl_->queue);
                    impl_->clReleaseMemObject(d_in);
                    impl_->clReleaseMemObject(d_out);

                    for (std::size_t i = 0; i < n; ++i) {
                        const auto& o = cl_outs[i];
                        results[i].i_fault_012_pu = {{o.i0_r, o.i0_i}, {o.i1_r, o.i1_i}, {o.i2_r, o.i2_i}};
                        results[i].i_fault_abc_pu = {{o.ia_r, o.ia_i}, {o.ib_r, o.ib_i}, {o.ic_r, o.ic_i}};
                        results[i].v_bus_012_pu   = {{o.v0_r, o.v0_i}, {o.v1_r, o.v1_i}, {o.v2_r, o.v2_i}};
                        results[i].v_bus_abc_pu   = {{o.va_r, o.va_i}, {o.vb_r, o.vb_i}, {o.vc_r, o.vc_i}};
                    }
                    return results;
                }
            }
        }
        if (d_in) impl_->clReleaseMemObject(d_in);
        if (d_out) impl_->clReleaseMemObject(d_out);
    }

    // Multi-Threaded C++20 CPU Execution
    const unsigned int hw = std::max(1u, std::thread::hardware_concurrency());
    if (n < 64 || hw <= 1) {
        for (std::size_t i = 0; i < n; ++i) {
            results[i] = solve_single_fault_cpu(tasks[i]);
        }
        return results;
    }

    const std::size_t num_threads = std::min<std::size_t>(hw, n);
    const std::size_t chunk = (n + num_threads - 1) / num_threads;
    std::vector<std::thread> workers;
    workers.reserve(num_threads);
    for (std::size_t t = 0; t < num_threads; ++t) {
        const std::size_t start = t * chunk;
        const std::size_t end = std::min(n, start + chunk);
        if (start >= end) break;
        workers.emplace_back([&tasks, &results, start, end]() {
            for (std::size_t i = start; i < end; ++i) {
                results[i] = solve_single_fault_cpu(tasks[i]);
            }
        });
    }
    for (auto& w : workers) w.join();
    return results;
}

std::vector<Complex> GpuComputeBackend::compute_batched_post_fault_v1(
    const std::vector<Complex>& v1_pre_bus,
    const std::vector<Complex>& z1_dense_matrix,
    const std::vector<BatchedFaultTask>& tasks,
    const std::vector<BatchedFaultOutput>& fault_outputs,
    bool prefer_gpu) const {
    const std::size_t num_buses = v1_pre_bus.size();
    const std::size_t num_tasks = tasks.size();
    const std::size_t total = num_tasks * num_buses;
    std::vector<Complex> v1_post(total, Complex{0.0, 0.0});
    if (total == 0 || z1_dense_matrix.size() != num_buses * num_buses) return v1_post;

    if (prefer_gpu && impl_->info.gpu_available && impl_->v1_kernel) {
        std::vector<int> fault_buses(num_tasks);
        std::vector<Complex> i1_faults(num_tasks);
        for (std::size_t k = 0; k < num_tasks; ++k) {
            fault_buses[k] = tasks[k].fault_bus_idx;
            i1_faults[k] = fault_outputs[k].i_fault_012_pu.v1;
        }

        cl_int e1 = 0, e2 = 0, e3 = 0, e4 = 0, e5 = 0;
        cl_mem d_vpre = impl_->clCreateBuffer(
            impl_->context, CL_MEM_READ_ONLY | CL_MEM_COPY_HOST_PTR,
            num_buses * sizeof(Complex), const_cast<Complex*>(v1_pre_bus.data()), &e1);
        cl_mem d_z1 = impl_->clCreateBuffer(
            impl_->context, CL_MEM_READ_ONLY | CL_MEM_COPY_HOST_PTR,
            z1_dense_matrix.size() * sizeof(Complex), const_cast<Complex*>(z1_dense_matrix.data()), &e2);
        cl_mem d_fb = impl_->clCreateBuffer(
            impl_->context, CL_MEM_READ_ONLY | CL_MEM_COPY_HOST_PTR,
            num_tasks * sizeof(int), fault_buses.data(), &e3);
        cl_mem d_if = impl_->clCreateBuffer(
            impl_->context, CL_MEM_READ_ONLY | CL_MEM_COPY_HOST_PTR,
            num_tasks * sizeof(Complex), i1_faults.data(), &e4);
        cl_mem d_vpost = impl_->clCreateBuffer(
            impl_->context, CL_MEM_WRITE_ONLY,
            total * sizeof(Complex), nullptr, &e5);

        if (e1 == CL_SUCCESS && e2 == CL_SUCCESS && e3 == CL_SUCCESS && e4 == CL_SUCCESS && e5 == CL_SUCCESS) {
            const int nt = static_cast<int>(num_tasks);
            const int nb = static_cast<int>(num_buses);
            impl_->clSetKernelArg(impl_->v1_kernel, 0, sizeof(cl_mem), &d_vpre);
            impl_->clSetKernelArg(impl_->v1_kernel, 1, sizeof(cl_mem), &d_z1);
            impl_->clSetKernelArg(impl_->v1_kernel, 2, sizeof(cl_mem), &d_fb);
            impl_->clSetKernelArg(impl_->v1_kernel, 3, sizeof(cl_mem), &d_if);
            impl_->clSetKernelArg(impl_->v1_kernel, 4, sizeof(cl_mem), &d_vpost);
            impl_->clSetKernelArg(impl_->v1_kernel, 5, sizeof(int), &nt);
            impl_->clSetKernelArg(impl_->v1_kernel, 6, sizeof(int), &nb);

            const std::size_t global_ws = ((total + 63) / 64) * 64;
            const std::size_t local_ws = 64;
            if (impl_->clEnqueueNDRangeKernel(
                    impl_->queue, impl_->v1_kernel, 1, nullptr,
                    &global_ws, &local_ws, 0, nullptr, nullptr) == CL_SUCCESS &&
                impl_->clEnqueueReadBuffer(
                    impl_->queue, d_vpost, 1, 0, total * sizeof(Complex),
                    v1_post.data(), 0, nullptr, nullptr) == CL_SUCCESS) {
                impl_->clFinish(impl_->queue);
                impl_->clReleaseMemObject(d_vpre);
                impl_->clReleaseMemObject(d_z1);
                impl_->clReleaseMemObject(d_fb);
                impl_->clReleaseMemObject(d_if);
                impl_->clReleaseMemObject(d_vpost);
                return v1_post;
            }
        }
        if (d_vpre) impl_->clReleaseMemObject(d_vpre);
        if (d_z1) impl_->clReleaseMemObject(d_z1);
        if (d_fb) impl_->clReleaseMemObject(d_fb);
        if (d_if) impl_->clReleaseMemObject(d_if);
        if (d_vpost) impl_->clReleaseMemObject(d_vpost);
    }

    // Multi-threaded CPU fallback
    for (std::size_t k = 0; k < num_tasks; ++k) {
        const auto f_bus = static_cast<std::size_t>(tasks[k].fault_bus_idx);
        const Complex i1_f = fault_outputs[k].i_fault_012_pu.v1;
        for (std::size_t b = 0; b < num_buses; ++b) {
            v1_post[k * num_buses + b] = v1_pre_bus[b] - z1_dense_matrix[b * num_buses + f_bus] * i1_f;
        }
    }
    return v1_post;
}

} // namespace vail::compute
