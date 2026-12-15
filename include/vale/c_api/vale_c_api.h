#pragma once

#include <stddef.h>
#include <stdint.h>

#if defined(_WIN32) || defined(__CYGWIN__)
  #if defined(VALE_C_API_EXPORTS)
    #define VALE_API __declspec(dllexport)
  #else
    #define VALE_API __declspec(dllimport)
  #endif
#else
  #define VALE_API __attribute__((visibility("default")))
#endif

#ifdef __cplusplus
extern "C" {
#endif

/// Opaque handle to a C++20 vale::NetworkModel + Protection RelayGroup database
typedef struct ValeSession_t* ValeSessionHandle;

/// Bus result record for C/Python FFI
typedef struct ValeBusPFResult {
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
} ValeBusPFResult;

/// Bus post-fault result record for C/Python FFI
typedef struct ValeBusFaultRecord {
    int32_t bus_id;
    char name[64];
    double base_kv;
    double v0_re_pu, v0_im_pu;
    double v1_re_pu, v1_im_pu;
    double v2_re_pu, v2_im_pu;
    double va_mag_kv_ln, va_ang_deg;
    double vb_mag_kv_ln, vb_ang_deg;
    double vc_mag_kv_ln, vc_ang_deg;
} ValeBusFaultRecord;

/// Branch post-fault contribution record for C/Python FFI
typedef struct ValeBranchFaultRecord {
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
} ValeBranchFaultRecord;

/// Stepped-event timeline record for C/Python FFI
typedef struct ValeSteppedEventRecord {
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
} ValeSteppedEventRecord;

// ============================================================================
// Lifecycle & Benchmark Initialization
// ============================================================================

VALE_API ValeSessionHandle vale_create_session(double base_mva, double frequency_hz);
VALE_API ValeSessionHandle vale_create_benchmark_6bus_session(void);
VALE_API void vale_destroy_session(ValeSessionHandle session);

// ============================================================================
// Hardware / GPU Compute Introspection
// ============================================================================

VALE_API int32_t vale_has_gpu_fp64(ValeSessionHandle session);
VALE_API void vale_get_compute_device_name(ValeSessionHandle session, char* out_buf, size_t buf_len);

// ============================================================================
// Network Construction API
// ============================================================================

/// bus_type: 0 = PQ, 1 = PV, 2 = Slack, 3 = Isolated
VALE_API int32_t vale_add_bus(
    ValeSessionHandle session,
    int32_t id,
    const char* name,
    double base_kv,
    int32_t bus_type,
    double v_mag_pu,
    double v_ang_deg);

VALE_API int32_t vale_add_line(
    ValeSessionHandle session,
    int32_t id,
    const char* name,
    int32_t bus_from,
    int32_t bus_to,
    double r1_pu, double x1_pu, double b1_pu,
    double r0_pu, double x0_pu, double b0_pu,
    double length_miles,
    double rate_a_mva);

VALE_API int32_t vale_add_mutual_coupling(
    ValeSessionHandle session,
    int32_t id,
    int32_t line1_id,
    int32_t line2_id,
    double rm0_pu,
    double xm0_pu);

/// conn_primary / conn_secondary: 0=WyeGrounded, 1=WyeUngrounded, 2=DeltaLagging, 3=DeltaLeading, 4=Auto
VALE_API int32_t vale_add_transformer_2w(
    ValeSessionHandle session,
    int32_t id,
    const char* name,
    int32_t bus_primary,
    int32_t bus_secondary,
    double r1_pu, double x1_pu,
    double r0_pu, double x0_pu,
    int32_t conn_primary,
    int32_t conn_secondary,
    double rate_a_mva);

VALE_API int32_t vale_add_generator(
    ValeSessionHandle session,
    int32_t id,
    const char* name,
    int32_t bus_id,
    double p_mw, double q_mvar,
    double q_min_mvar, double q_max_mvar,
    double v_set_pu, double mva_base,
    double ra_pu, double xd_sub_pu, double x2_pu, double x0_pu,
    int32_t grounded);

VALE_API int32_t vale_add_load(
    ValeSessionHandle session,
    int32_t id,
    const char* name,
    int32_t bus_id,
    double p_mw,
    double q_mvar);

VALE_API int32_t vale_get_bus_count(ValeSessionHandle session);
VALE_API int32_t vale_get_line_count(ValeSessionHandle session);

// ============================================================================
// File I/O API (Git-JSON, ASPEN .DXT, PSS/E .RAW+.SEQ, COMTRADE)
// ============================================================================

VALE_API int32_t vale_save_json(ValeSessionHandle session, const char* filepath);
VALE_API int32_t vale_load_json(ValeSessionHandle session, const char* filepath);
VALE_API int32_t vale_export_aspen_dxt(ValeSessionHandle session, const char* filepath);
VALE_API int32_t vale_import_psse_raw(ValeSessionHandle session, const char* raw_path, const char* seq_path);

// ============================================================================
// Power Flow API
// ============================================================================

/// method: 0 = NewtonRaphson, 1 = FastDecoupledXB, 2 = DC
VALE_API int32_t vale_solve_power_flow(
    ValeSessionHandle session,
    int32_t method,
    int32_t max_iterations,
    double tolerance_pu,
    int32_t* out_iterations,
    double* out_max_mismatch_mw);

VALE_API int32_t vale_get_power_flow_buses(
    ValeSessionHandle session,
    ValeBusPFResult* out_records,
    int32_t max_records);

// ============================================================================
// Short-Circuit & GPU Batch Fault API
// ============================================================================

/// fault_type: 0=3LG, 1=3L, 2=LG_A, 3=LG_B, 4=LG_C, 5=LL_BC, 6=LL_CA, 7=LL_AB, 8=LLG_BC, 9=LLG_CA, 10=LLG_AB
/// pre_fault_mode: 0=FlatStart, 1=PowerFlow
VALE_API int32_t vale_simulate_bus_fault(
    ValeSessionHandle session,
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

VALE_API int32_t vale_simulate_sliding_fault(
    ValeSessionHandle session,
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

VALE_API int32_t vale_get_last_fault_buses(
    ValeSessionHandle session,
    ValeBusFaultRecord* out_records,
    int32_t max_records);

VALE_API int32_t vale_get_last_fault_branches(
    ValeSessionHandle session,
    ValeBranchFaultRecord* out_records,
    int32_t max_records);

/// Execute a GPU/CPU batched fault sweep over N tasks and return max phase fault currents (pu)
VALE_API int32_t vale_run_gpu_batch_fault_sweep(
    ValeSessionHandle session,
    int32_t num_tasks,
    const int32_t* bus_ids,
    const int32_t* fault_type_codes,
    const double* r_fault_pu,
    const double* x_fault_pu,
    int32_t prefer_gpu,
    double* out_max_phase_pu,
    double* out_elapsed_ms);

// ============================================================================
// Stepped-Event Protection, Breaker Duty & Arc-Flash API
// ============================================================================

VALE_API int32_t vale_run_stepped_event(
    ValeSessionHandle session,
    int32_t line_id,
    double pct_from_bus_from,
    int32_t fault_type,
    int32_t pre_fault_mode,
    int32_t* out_fault_isolated,
    int32_t* out_total_steps,
    double* out_total_clearing_time_sec,
    ValeSteppedEventRecord* out_timeline,
    int32_t max_timeline_records);

VALE_API int32_t vale_evaluate_arc_flash(
    ValeSessionHandle session,
    int32_t bus_id,
    double clearing_time_sec,
    double working_distance_inches,
    double electrode_gap_mm,
    double* out_bolted_fault_ka,
    double* out_arcing_current_ka,
    double* out_incident_energy_cal_cm2,
    double* out_afb_inches,
    int32_t* out_ppe_category);

/// Export full simulation state & interactive results as a JSON document string
VALE_API int32_t vale_export_Interactive_state_json(
    ValeSessionHandle session,
    char* out_json_buf,
    size_t buf_len);

#ifdef __cplusplus
}
#endif
