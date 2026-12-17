#pragma once

#include <stddef.h>
#include <stdint.h>

#if defined(_WIN32) || defined(__CYGWIN__)
  #if defined(VAIL_C_API_EXPORTS)
    #define VAIL_API __declspec(dllexport)
  #else
    #define VAIL_API __declspec(dllimport)
  #endif
#else
  #define VAIL_API __attribute__((visibility("default")))
#endif

#ifdef __cplusplus
extern "C" {
#endif

/// Opaque handle to a C++20 vail::NetworkModel + Protection RelayGroup database
typedef struct VailSession_t* VailSessionHandle;

/// Bus result record for C/Python FFI
typedef struct VailBusPFResult {
    int32_t bus_id;
    char name[64];
    double base_kv;
    double v_mag_pu;
    double v_ang_deg;
    double v_kv_ll;
    double p_gen_mw;
    double q_gen_mvar;
    double p_load_mw;
    double q_load_mvar;
} VailBusPFResult;

/// Bus post-fault result record for C/Python FFI
typedef struct VailBusFaultRecord {
    int32_t bus_id;
    char name[64];
    double base_kv;
    double v0_re_pu, v0_im_pu;
    double v1_re_pu, v1_im_pu;
    double v2_re_pu, v2_im_pu;
    double va_mag_kv_ln, va_ang_deg;
    double vb_mag_kv_ln, vb_ang_deg;
    double vc_mag_kv_ln, vc_ang_deg;
} VailBusFaultRecord;

/// Branch post-fault contribution record for C/Python FFI
typedef struct VailBranchFaultRecord {
    int32_t branch_id;
    int32_t is_transformer;
    char name[64];
    int32_t bus_from;
    int32_t bus_to;
    double ia_from_amps, ia_from_ang_deg;
    double ib_from_amps, ib_from_ang_deg;
    double ic_from_amps, ic_from_ang_deg;
    double i3i0_from_amps, i3i0_from_ang_deg;
    double ia_to_amps, ia_to_ang_deg;
    double ib_to_amps, ib_to_ang_deg;
    double ic_to_amps, ic_to_ang_deg;
    double i3i0_to_amps, i3i0_to_ang_deg;
} VailBranchFaultRecord;

/// Stepped-event timeline record for C/Python FFI
typedef struct VailSteppedEventRecord {
    int32_t step_index;
    double time_sec;
    double time_cycles;
    int32_t event_type;
    int32_t relay_group_id;
    char relay_group_name[64];
    char element_id[32];
    int32_t branch_id;
    int32_t terminal_bus_id;
    double fault_current_amps;
    char description[128];
} VailSteppedEventRecord;

// ============================================================================
// Lifecycle & Benchmark Initialization
// ============================================================================

VAIL_API VailSessionHandle vail_create_session(double base_mva, double frequency_hz);
VAIL_API VailSessionHandle vail_create_benchmark_6bus_session(void);
VAIL_API void vail_destroy_session(VailSessionHandle session);

// ============================================================================
// Hardware / GPU Compute Introspection
// ============================================================================

VAIL_API int32_t vail_has_gpu_fp64(VailSessionHandle session);
VAIL_API void vail_get_compute_device_name(VailSessionHandle session, char* out_buf, size_t buf_len);

// ============================================================================
// Network Construction API
// ============================================================================

/// bus_type: 0 = PQ, 1 = PV, 2 = Slack, 3 = Isolated
VAIL_API int32_t vail_add_bus(
    VailSessionHandle session,
    int32_t id,
    const char* name,
    double base_kv,
    int32_t bus_type,
    double v_mag_pu,
    double v_ang_deg);

VAIL_API int32_t vail_add_line(
    VailSessionHandle session,
    int32_t id,
    const char* name,
    int32_t bus_from,
    int32_t bus_to,
    double r1_pu, double x1_pu, double b1_pu,
    double r0_pu, double x0_pu, double b0_pu,
    double length_miles,
    double rate_a_mva);

VAIL_API int32_t vail_add_mutual_coupling(
    VailSessionHandle session,
    int32_t id,
    int32_t line1_id,
    int32_t line2_id,
    double rm0_pu,
    double xm0_pu);

/// conn_primary / conn_secondary: 0=WyeGrounded, 1=WyeUngrounded, 2=DeltaLagging, 3=DeltaLeading, 4=Auto
VAIL_API int32_t vail_add_transformer_2w(
    VailSessionHandle session,
    int32_t id,
    const char* name,
    int32_t bus_primary,
    int32_t bus_secondary,
    double r1_pu, double x1_pu,
    double r0_pu, double x0_pu,
    int32_t conn_primary,
    int32_t conn_secondary,
    double rate_a_mva);

VAIL_API int32_t vail_add_generator(
    VailSessionHandle session,
    int32_t id,
    const char* name,
    int32_t bus_id,
    double p_mw, double q_mvar,
    double q_min_mvar, double q_max_mvar,
    double v_set_pu, double mva_base,
    double ra_pu, double xd_sub_pu, double x2_pu, double x0_pu,
    int32_t grounded);

VAIL_API int32_t vail_add_load(
    VailSessionHandle session,
    int32_t id,
    const char* name,
    int32_t bus_id,
    double p_mw,
    double q_mvar);

VAIL_API int32_t vail_get_bus_count(VailSessionHandle session);
VAIL_API int32_t vail_get_line_count(VailSessionHandle session);

// ============================================================================
// File I/O API (study files, equipment text, PSS/E RAW and SEQ)
// ============================================================================

VAIL_API int32_t vail_save_json(VailSessionHandle session, const char* filepath);
VAIL_API int32_t vail_load_json(VailSessionHandle session, const char* filepath);
/// The main equipment in a text layout of Vail's own. It holds less than a study file.
VAIL_API int32_t vail_export_text(VailSessionHandle session, const char* filepath);
/// seq_path may be null or empty. If the import fails, it returns 0 and leaves the study as it was.
VAIL_API int32_t vail_import_psse_raw(VailSessionHandle session, const char* raw_path, const char* seq_path);
/// What the last import of PSS/E data could not take over, or why it failed, one message in each line. Empty if all went
/// well. Returns the length that the whole text needs with its closing zero.
VAIL_API int32_t vail_get_import_messages(VailSessionHandle session, char* out_buf, size_t buf_len);

// ============================================================================
// Power Flow API
// ============================================================================

/// method: 0 = NewtonRaphson, 1 = FastDecoupledXB, 2 = DC
VAIL_API int32_t vail_solve_power_flow(
    VailSessionHandle session,
    int32_t method,
    int32_t max_iterations,
    double tolerance_pu,
    int32_t* out_iterations,
    double* out_max_mismatch_mw);

VAIL_API int32_t vail_get_power_flow_buses(
    VailSessionHandle session,
    VailBusPFResult* out_records,
    int32_t max_records);

// ============================================================================
// Short-Circuit & GPU Batch Fault API
// ============================================================================

/// fault_type: 0=3LG, 1=3L, 2=LG_A, 3=LG_B, 4=LG_C, 5=LL_BC, 6=LL_CA, 7=LL_AB, 8=LLG_BC, 9=LLG_CA, 10=LLG_AB
/// pre_fault_mode: 0=FlatStart, 1=PowerFlow
VAIL_API int32_t vail_simulate_bus_fault(
    VailSessionHandle session,
    int32_t bus_id,
    int32_t fault_type,
    double r_fault_ohms,
    double x_fault_ohms,
    int32_t pre_fault_mode,
    double* out_ia_amps,
    double* out_ib_amps,
    double* out_ic_amps,
    double* out_i3i0_amps,
    double* out_z1_th_re, double* out_z1_th_im,
    double* out_z0_th_re, double* out_z0_th_im,
    double* out_xr_ratio);

VAIL_API int32_t vail_simulate_sliding_fault(
    VailSessionHandle session,
    int32_t line_id,
    double pct_from_bus_from,
    int32_t fault_type,
    double r_fault_ohms,
    double x_fault_ohms,
    int32_t pre_fault_mode,
    double* out_ia_amps,
    double* out_ib_amps,
    double* out_ic_amps,
    double* out_i3i0_amps);

VAIL_API int32_t vail_get_last_fault_buses(
    VailSessionHandle session,
    VailBusFaultRecord* out_records,
    int32_t max_records);

VAIL_API int32_t vail_get_last_fault_branches(
    VailSessionHandle session,
    VailBranchFaultRecord* out_records,
    int32_t max_records);

/// Execute a GPU/CPU batched fault sweep over N tasks and return max phase fault currents (pu)
VAIL_API int32_t vail_run_gpu_batch_fault_sweep(
    VailSessionHandle session,
    int32_t num_tasks,
    const int32_t* bus_ids,
    const int32_t* fault_type_codes,
    const double* r_fault_pu,
    const double* x_fault_pu,
    int32_t prefer_gpu,
    double* out_max_phase_pu,
    double* out_elapsed_ms);

// ============================================================================
// Stepped-Event Protection API
// ============================================================================

VAIL_API int32_t vail_run_stepped_event(
    VailSessionHandle session,
    int32_t line_id,
    double pct_from_bus_from,
    int32_t fault_type,
    int32_t pre_fault_mode,
    int32_t* out_fault_isolated,
    int32_t* out_total_steps,
    double* out_total_clearing_time_sec,
    VailSteppedEventRecord* out_timeline,
    int32_t max_timeline_records);

/// Export full simulation state & interactive results as a JSON document string
VAIL_API int32_t vail_export_Interactive_state_json(
    VailSessionHandle session,
    char* out_json_buf,
    size_t buf_len);

#ifdef __cplusplus
}
#endif
