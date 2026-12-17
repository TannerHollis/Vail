#define VAIL_C_API_EXPORTS
#include <vail/c_api/vail_c_api.h>

#include <vail/compute/gpu_backend.hpp>
#include <vail/compute/sparse_solver.hpp>
#include <vail/core/benchmarks.hpp>
#include <vail/core/network.hpp>
#include <vail/core/units.hpp>
#include <vail/edit/records.hpp>
#include <vail/io/model_io.hpp>
#include <vail/project/history.hpp>
#include <vail/powerflow/power_flow_solver.hpp>
#include <vail/protection/stepped_event.hpp>
#include <vail/shortcircuit/breaker_duty.hpp>
#include <vail/shortcircuit/short_circuit_solver.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <iomanip>
#include <sstream>
#include <string>
#include <vector>

struct VailSession_t {
    vail::NetworkModel net;
    std::vector<vail::protection::RelayGroup> relays;
    vail::study::Cases cases; // only carried from load to save
    vail::compute::GpuComputeBackend gpu_backend;
    vail::powerflow::PowerFlowResult last_pf;
    vail::shortcircuit::FaultResult last_fault;
    std::string import_messages;
    std::string path; // the last file that was loaded or saved, and what was in it
    vail::project::ModelText file;

    VailSession_t(double base_mva, double freq_hz)
        : net(base_mva, freq_hz) {}
};

namespace {

void copy_str(char* dst, size_t max_len, const std::string& src) noexcept {
    if (!dst || max_len == 0) return;
    const size_t n = std::min(max_len - 1, src.size());
    std::memcpy(dst, src.data(), n);
    dst[n] = '\0';
}

vail::shortcircuit::FaultType map_fault_type(int32_t code) noexcept {
    using vail::shortcircuit::FaultType;
    switch (code) {
        case 0:  return FaultType::LLLG;
        case 1:  return FaultType::LLL;
        case 2:  return FaultType::LG_A;
        case 3:  return FaultType::LG_B;
        case 4:  return FaultType::LG_C;
        case 5:  return FaultType::LL_BC;
        case 6:  return FaultType::LL_CA;
        case 7:  return FaultType::LL_AB;
        case 8:  return FaultType::LLG_BC;
        case 9:  return FaultType::LLG_CA;
        case 10: return FaultType::LLG_AB;
        default: return FaultType::LLLG;
    }
}

} // namespace

extern "C" {

VAIL_API VailSessionHandle vail_create_session(double base_mva, double frequency_hz) {
    try {
        return new VailSession_t(base_mva, frequency_hz);
    } catch (...) {
        return nullptr;
    }
}

VAIL_API VailSessionHandle vail_create_benchmark_6bus_session(void) {
    try {
        auto* s = new VailSession_t(100.0, 60.0);
        s->net = vail::benchmarks::create_aspen_benchmark_6bus();
        s->relays = vail::benchmarks::create_aspen_benchmark_relays();
        vail::powerflow::PowerFlowOptions pf_opts{};
        s->last_pf = vail::powerflow::PowerFlowSolver::solve(s->net, pf_opts);
        return s;
    } catch (...) {
        return nullptr;
    }
}

VAIL_API void vail_destroy_session(VailSessionHandle session) {
    delete session;
}

VAIL_API int32_t vail_has_gpu_fp64(VailSessionHandle session) {
    if (!session) return 0;
    return (session->gpu_backend.has_gpu() && session->gpu_backend.device_info().supports_fp64) ? 1 : 0;
}

VAIL_API void vail_get_compute_device_name(VailSessionHandle session, char* out_buf, size_t buf_len) {
    if (!session) {
        copy_str(out_buf, buf_len, "Invalid Session");
        return;
    }
    const auto& info = session->gpu_backend.device_info();
    copy_str(out_buf, buf_len, info.device_name + " (" + info.vendor_name + ")");
}

VAIL_API int32_t vail_add_bus(
    VailSessionHandle session,
    int32_t id,
    const char* name,
    double base_kv,
    int32_t bus_type,
    double v_mag_pu,
    double v_ang_deg) {
    if (!session) return -1;
    vail::Bus b{};
    b.id = id;
    b.name = name ? name : ("BUS_" + std::to_string(id));
    b.base_kv = base_kv;
    b.type = static_cast<vail::BusType>(std::clamp(bus_type, 0, 3));
    b.v_mag_pu = v_mag_pu;
    b.v_ang_deg = v_ang_deg;
    return session->net.add_bus(b);
}

VAIL_API int32_t vail_add_line(
    VailSessionHandle session,
    int32_t id,
    const char* name,
    int32_t bus_from,
    int32_t bus_to,
    double r1_pu, double x1_pu, double b1_pu,
    double r0_pu, double x0_pu, double b0_pu,
    double length_miles,
    double rate_a_mva) {
    if (!session) return -1;
    vail::TransmissionLine l{};
    l.id = id;
    l.name = name ? name : ("LINE_" + std::to_string(id));
    l.bus_from = bus_from;
    l.bus_to = bus_to;
    l.r1_pu = r1_pu; l.x1_pu = x1_pu; l.b1_pu = b1_pu;
    l.r2_pu = r1_pu; l.x2_pu = x1_pu; l.b2_pu = b1_pu;
    l.r0_pu = r0_pu; l.x0_pu = x0_pu; l.b0_pu = b0_pu;
    l.length_miles = length_miles;
    l.rate_a_mva = rate_a_mva;
    return session->net.add_line(l);
}

VAIL_API int32_t vail_add_mutual_coupling(
    VailSessionHandle session,
    int32_t id,
    int32_t line1_id,
    int32_t line2_id,
    double rm0_pu,
    double xm0_pu) {
    if (!session) return -1;
    vail::MutualCouplingPair m{};
    m.id = id;
    m.line1_id = line1_id;
    m.line2_id = line2_id;
    m.rm0_pu = rm0_pu;
    m.xm0_pu = xm0_pu;
    return session->net.add_mutual_coupling(m);
}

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
    double rate_a_mva) {
    if (!session) return -1;
    vail::Transformer2W t{};
    t.id = id;
    t.name = name ? name : ("XFMR_" + std::to_string(id));
    t.bus_primary = bus_primary;
    t.bus_secondary = bus_secondary;
    t.r1_pu = r1_pu; t.x1_pu = x1_pu;
    t.r0_pu = r0_pu; t.x0_pu = x0_pu;
    t.conn_primary = static_cast<vail::WindingConnection>(std::clamp(conn_primary, 0, 4));
    t.conn_secondary = static_cast<vail::WindingConnection>(std::clamp(conn_secondary, 0, 4));
    t.rate_a_mva = rate_a_mva;
    return session->net.add_transformer_2w(t);
}

VAIL_API int32_t vail_add_generator(
    VailSessionHandle session,
    int32_t id,
    const char* name,
    int32_t bus_id,
    double p_mw, double q_mvar,
    double q_min_mvar, double q_max_mvar,
    double v_set_pu, double mva_base,
    double ra_pu, double xd_sub_pu, double x2_pu, double x0_pu,
    int32_t grounded) {
    if (!session) return -1;
    vail::Generator g{};
    g.id = id;
    g.name = name ? name : ("GEN_" + std::to_string(id));
    g.bus_id = bus_id;
    g.p_mw = p_mw; g.q_mvar = q_mvar;
    g.q_min_mvar = q_min_mvar; g.q_max_mvar = q_max_mvar;
    g.v_set_pu = v_set_pu; g.mva_base = mva_base;
    g.ra_pu = ra_pu; g.xd_sub_pu = xd_sub_pu; g.x2_pu = x2_pu; g.x0_pu = x0_pu;
    g.grounded = (grounded != 0);
    return session->net.add_generator(g);
}

VAIL_API int32_t vail_add_load(
    VailSessionHandle session,
    int32_t id,
    const char* name,
    int32_t bus_id,
    double p_mw,
    double q_mvar) {
    if (!session) return -1;
    vail::Load ld{};
    ld.id = id;
    ld.name = name ? name : ("LOAD_" + std::to_string(id));
    ld.bus_id = bus_id;
    ld.p_mw = p_mw;
    ld.q_mvar = q_mvar;
    return session->net.add_load(ld);
}

VAIL_API int32_t vail_get_bus_count(VailSessionHandle session) {
    if (!session) return 0;
    return static_cast<int32_t>(session->net.buses().size());
}

VAIL_API int32_t vail_get_line_count(VailSessionHandle session) {
    if (!session) return 0;
    return static_cast<int32_t>(session->net.lines().size());
}

VAIL_API int32_t vail_save_json(VailSessionHandle session, const char* filepath) {
    if (!session || !filepath) return 0;
    try {
        vail::edit::Study study;
        study.network = session->net;
        study.relay_groups = session->relays;
        study.cases = session->cases;
        vail::edit::settle_identities(study);
        const bool known = session->file.state.known();
        session->file = vail::project::save_version(filepath, study, known ? &session->file : nullptr, nullptr, known && session->path == filepath);
        session->path = filepath;
        session->net = std::move(study.network); // with the identities that new equipment got
        session->relays = std::move(study.relay_groups);
        session->cases = std::move(study.cases);
        return 1;
    } catch (...) {
        return 0;
    }
}

VAIL_API int32_t vail_load_json(VailSessionHandle session, const char* filepath) {
    if (!session || !filepath) return 0;
    try {
        auto file = vail::project::read_model(filepath);
        auto bundle = vail::io::JsonModelIO::from_json_string(file.text);
        session->file = std::move(file);
        session->path = filepath;
        session->net = std::move(bundle.network);
        session->relays = std::move(bundle.relay_groups);
        session->cases = std::move(bundle.cases);
        return 1;
    } catch (...) {
        return 0;
    }
}

VAIL_API int32_t vail_export_text(VailSessionHandle session, const char* filepath) {
    if (!session || !filepath) return 0;
    std::ofstream ofs(filepath, std::ios::binary);
    if (!ofs) return 0;
    ofs << vail::io::EquipmentTextIO::to_text(session->net, session->relays);
    return 1;
}

VAIL_API int32_t vail_import_psse_raw(VailSessionHandle session, const char* raw_path, const char* seq_path) {
    if (!session || !raw_path) return 0;
    session->import_messages.clear();
    try {
        const auto read = [](const std::string& path) {
            std::ifstream in(std::filesystem::path(std::u8string(path.begin(), path.end())), std::ios::binary);
            if (!in) throw std::runtime_error("The file " + path + " can't be opened.");
            return std::string(std::istreambuf_iterator<char>(in), {});
        };
        auto bundle = vail::io::PsseRawSeqIO::from_raw_and_seq_strings(read(raw_path), seq_path && *seq_path ? read(seq_path) : "");
        for (const auto& warning : bundle.warnings) session->import_messages += warning + "\n";
        session->net = std::move(bundle.network);
    } catch (const std::exception& e) {
        session->import_messages = std::string(e.what()) + "\n";
        return 0; // the study stays as it was
    }
    // Relays, cases, and results belong to the study before
    session->relays.clear();
    session->cases = {};
    session->last_pf = {};
    session->last_fault = {};
    return 1;
}

VAIL_API int32_t vail_get_import_messages(VailSessionHandle session, char* out_buf, size_t buf_len) {
    if (!session) return 0;
    if (out_buf && buf_len > 0) copy_str(out_buf, buf_len, session->import_messages);
    return static_cast<int32_t>(session->import_messages.size() + 1);
}

VAIL_API int32_t vail_solve_power_flow(
    VailSessionHandle session,
    int32_t method,
    int32_t max_iterations,
    double tolerance_pu,
    int32_t* out_iterations,
    double* out_max_mismatch_mw) {
    if (!session) return 0;
    vail::powerflow::PowerFlowOptions opts{};
    if (method == 1) opts.method = vail::powerflow::PowerFlowMethod::FastDecoupled;
    else if (method == 2) opts.method = vail::powerflow::PowerFlowMethod::DC;
    else opts.method = vail::powerflow::PowerFlowMethod::NewtonRaphson;

    if (max_iterations > 0) opts.max_iterations = max_iterations;
    if (tolerance_pu > 0.0) opts.tolerance_pu = tolerance_pu;

    session->last_pf = vail::powerflow::PowerFlowSolver::solve(session->net, opts);
    if (out_iterations) *out_iterations = session->last_pf.iterations;
    if (out_max_mismatch_mw) *out_max_mismatch_mw = session->last_pf.max_p_mismatch_mw;
    return session->last_pf.converged ? 1 : 0;
}

VAIL_API int32_t vail_get_power_flow_buses(
    VailSessionHandle session,
    VailBusPFResult* out_records,
    int32_t max_records) {
    if (!session || !out_records || max_records <= 0) return 0;
    const auto& buses = session->net.buses();
    const int32_t count = std::min(static_cast<int32_t>(buses.size()), max_records);
    for (int32_t i = 0; i < count; ++i) {
        const auto& b = buses[i];
        VailBusPFResult r{};
        r.bus_id = b.id;
        copy_str(r.name, sizeof(r.name), b.name);
        r.base_kv = b.base_kv;
        r.v_mag_pu = b.v_mag_pu;
        r.v_ang_deg = b.v_ang_deg;
        r.v_kv_ll = b.v_mag_pu * b.base_kv;
        if (i < static_cast<int32_t>(session->last_pf.bus_results.size())) {
            r.p_gen_mw = session->last_pf.bus_results[i].p_gen_mw;
            r.q_gen_mvar = session->last_pf.bus_results[i].q_gen_mvar;
            r.p_load_mw = session->last_pf.bus_results[i].p_load_mw;
            r.q_load_mvar = session->last_pf.bus_results[i].q_load_mvar;
        }
        out_records[i] = r;
    }
    return count;
}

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
    double* out_xr_ratio) {
    if (!session) return 0;
    vail::shortcircuit::FaultSpec spec = vail::shortcircuit::FaultSpec::bus_fault(
        bus_id, map_fault_type(fault_type));
    if (std::abs(r_fault_ohms) > 1e-12 || std::abs(x_fault_ohms) > 1e-12) {
        spec.use_physical_ohms = true;
        spec.r_fault_ohms = r_fault_ohms;
        spec.x_fault_ohms = x_fault_ohms;
    }

    vail::shortcircuit::ShortCircuitOptions opts{};
    opts.pre_fault = (pre_fault_mode == 1)
        ? vail::shortcircuit::PreFaultCondition::PowerFlow
        : vail::shortcircuit::PreFaultCondition::FlatStart;

    session->last_fault = vail::shortcircuit::ShortCircuitSolver::simulate_fault(session->net, spec, opts);
    if (!session->last_fault.success) return 0;

    if (out_ia_amps) *out_ia_amps = std::abs(session->last_fault.i_fault_abc_amps.a);
    if (out_ib_amps) *out_ib_amps = std::abs(session->last_fault.i_fault_abc_amps.b);
    if (out_ic_amps) *out_ic_amps = std::abs(session->last_fault.i_fault_abc_amps.c);
    if (out_i3i0_amps) *out_i3i0_amps = std::abs(session->last_fault.i_fault_abc_amps.residual_3i0());
    if (out_z1_th_re) *out_z1_th_re = session->last_fault.z1_thevenin_pu.real();
    if (out_z1_th_im) *out_z1_th_im = session->last_fault.z1_thevenin_pu.imag();
    if (out_z0_th_re) *out_z0_th_re = session->last_fault.z0_thevenin_pu.real();
    if (out_z0_th_im) *out_z0_th_im = session->last_fault.z0_thevenin_pu.imag();
    if (out_xr_ratio) *out_xr_ratio = session->last_fault.xr_ratio;
    return 1;
}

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
    double* out_i3i0_amps) {
    if (!session) return 0;
    vail::shortcircuit::FaultSpec spec = vail::shortcircuit::FaultSpec::sliding_fault(
        line_id, pct_from_bus_from, map_fault_type(fault_type));
    if (std::abs(r_fault_ohms) > 1e-12 || std::abs(x_fault_ohms) > 1e-12) {
        spec.use_physical_ohms = true;
        spec.r_fault_ohms = r_fault_ohms;
        spec.x_fault_ohms = x_fault_ohms;
    }

    vail::shortcircuit::ShortCircuitOptions opts{};
    opts.pre_fault = (pre_fault_mode == 1)
        ? vail::shortcircuit::PreFaultCondition::PowerFlow
        : vail::shortcircuit::PreFaultCondition::FlatStart;

    session->last_fault = vail::shortcircuit::ShortCircuitSolver::simulate_fault(session->net, spec, opts);
    if (!session->last_fault.success) return 0;

    if (out_ia_amps) *out_ia_amps = std::abs(session->last_fault.i_fault_abc_amps.a);
    if (out_ib_amps) *out_ib_amps = std::abs(session->last_fault.i_fault_abc_amps.b);
    if (out_ic_amps) *out_ic_amps = std::abs(session->last_fault.i_fault_abc_amps.c);
    if (out_i3i0_amps) *out_i3i0_amps = std::abs(session->last_fault.i_fault_abc_amps.residual_3i0());
    return 1;
}

VAIL_API int32_t vail_get_last_fault_buses(
    VailSessionHandle session,
    VailBusFaultRecord* out_records,
    int32_t max_records) {
    if (!session || !out_records || max_records <= 0 || !session->last_fault.success) return 0;
    const auto& bs_list = session->last_fault.bus_states;
    const int32_t count = std::min(static_cast<int32_t>(bs_list.size()), max_records);
    for (int32_t i = 0; i < count; ++i) {
        const auto& b = bs_list[i];
        VailBusFaultRecord r{};
        r.bus_id = b.bus_id;
        copy_str(r.name, sizeof(r.name), b.bus_name);
        r.base_kv = b.base_kv;
        r.v0_re_pu = b.v_012_pu.v0.real(); r.v0_im_pu = b.v_012_pu.v0.imag();
        r.v1_re_pu = b.v_012_pu.v1.real(); r.v1_im_pu = b.v_012_pu.v1.imag();
        r.v2_re_pu = b.v_012_pu.v2.real(); r.v2_im_pu = b.v_012_pu.v2.imag();
        r.va_mag_kv_ln = std::abs(b.v_abc_kv_ln.a); r.va_ang_deg = vail::angle_deg(b.v_abc_kv_ln.a);
        r.vb_mag_kv_ln = std::abs(b.v_abc_kv_ln.b); r.vb_ang_deg = vail::angle_deg(b.v_abc_kv_ln.b);
        r.vc_mag_kv_ln = std::abs(b.v_abc_kv_ln.c); r.vc_ang_deg = vail::angle_deg(b.v_abc_kv_ln.c);
        out_records[i] = r;
    }
    return count;
}

VAIL_API int32_t vail_get_last_fault_branches(
    VailSessionHandle session,
    VailBranchFaultRecord* out_records,
    int32_t max_records) {
    if (!session || !out_records || max_records <= 0 || !session->last_fault.success) return 0;
    const auto& br_list = session->last_fault.branch_contributions;
    const int32_t count = std::min(static_cast<int32_t>(br_list.size()), max_records);
    for (int32_t i = 0; i < count; ++i) {
        const auto& b = br_list[i];
        VailBranchFaultRecord r{};
        r.branch_id = b.branch_id;
        r.is_transformer = b.is_transformer ? 1 : 0;
        copy_str(r.name, sizeof(r.name), b.name);
        r.bus_from = b.bus_from;
        r.bus_to = b.bus_to;
        r.ia_from_amps = std::abs(b.i_from_abc_amps.a); r.ia_from_ang_deg = vail::angle_deg(b.i_from_abc_amps.a);
        r.ib_from_amps = std::abs(b.i_from_abc_amps.b); r.ib_from_ang_deg = vail::angle_deg(b.i_from_abc_amps.b);
        r.ic_from_amps = std::abs(b.i_from_abc_amps.c); r.ic_from_ang_deg = vail::angle_deg(b.i_from_abc_amps.c);
        const auto i3_f = b.i_from_abc_amps.residual_3i0();
        r.i3i0_from_amps = std::abs(i3_f); r.i3i0_from_ang_deg = vail::angle_deg(i3_f);

        r.ia_to_amps = std::abs(b.i_to_abc_amps.a); r.ia_to_ang_deg = vail::angle_deg(b.i_to_abc_amps.a);
        r.ib_to_amps = std::abs(b.i_to_abc_amps.b); r.ib_to_ang_deg = vail::angle_deg(b.i_to_abc_amps.b);
        r.ic_to_amps = std::abs(b.i_to_abc_amps.c); r.ic_to_ang_deg = vail::angle_deg(b.i_to_abc_amps.c);
        const auto i3_t = b.i_to_abc_amps.residual_3i0();
        r.i3i0_to_amps = std::abs(i3_t); r.i3i0_to_ang_deg = vail::angle_deg(i3_t);
        out_records[i] = r;
    }
    return count;
}

VAIL_API int32_t vail_run_gpu_batch_fault_sweep(
    VailSessionHandle session,
    int32_t num_tasks,
    const int32_t* bus_ids,
    const int32_t* fault_type_codes,
    const double* r_fault_pu,
    const double* x_fault_pu,
    int32_t prefer_gpu,
    double* out_max_phase_pu,
    double* out_elapsed_ms) {
    if (!session || num_tasks <= 0 || !out_max_phase_pu) return 0;

    // Pre-extract Thevenin impedances for all network buses
    const std::size_t n = session->net.buses().size();
    if (n == 0) return 0;

    const auto y1 = vail::compute::NetworkAdmittanceBuilder::build_shortcircuit_ybus(session->net, 1, true);
    const auto y2 = vail::compute::NetworkAdmittanceBuilder::build_shortcircuit_ybus(session->net, 2, true);
    const auto y0 = vail::compute::NetworkAdmittanceBuilder::build_shortcircuit_ybus(session->net, 0, true);

    vail::compute::SparseLUSolver<vail::Complex> lu1, lu2, lu0;
    if (!lu1.factorize(y1) || !lu2.factorize(y2) || !lu0.factorize(y0)) return 0;

    std::vector<std::size_t> all_idx(n);
    for (std::size_t i = 0; i < n; ++i) all_idx[i] = i;
    const auto z1_cols = lu1.solve_unit_columns(all_idx);
    const auto z2_cols = lu2.solve_unit_columns(all_idx);
    const auto z0_cols = lu0.solve_unit_columns(all_idx);

    std::vector<vail::compute::BatchedFaultTask> tasks(static_cast<std::size_t>(num_tasks));
    for (int32_t k = 0; k < num_tasks; ++k) {
        std::size_t b_idx = static_cast<std::size_t>(k) % n;
        if (bus_ids) {
            if (auto opt = session->net.bus_index(bus_ids[k])) b_idx = *opt;
        }
        vail::compute::BatchedFaultTask t{};
        t.fault_bus_idx = static_cast<int>(b_idx);
        t.fault_type_code = fault_type_codes ? (fault_type_codes[k] % 10) : (k % 10);
        t.v_pre_pu = session->net.buses()[b_idx].v_phasor_pu();
        t.z0_th_pu = z0_cols[b_idx][b_idx];
        t.z1_th_pu = z1_cols[b_idx][b_idx];
        t.z2_th_pu = z2_cols[b_idx][b_idx];
        t.z_fault_pu = {
            r_fault_pu ? r_fault_pu[k] : 0.0,
            x_fault_pu ? x_fault_pu[k] : 0.0
        };
        tasks[k] = t;
    }

    const auto t0 = std::chrono::steady_clock::now();
    const auto results = session->gpu_backend.execute_batched_faults(tasks, prefer_gpu != 0);
    const auto t1 = std::chrono::steady_clock::now();
    if (out_elapsed_ms) {
        *out_elapsed_ms = std::chrono::duration<double, std::milli>(t1 - t0).count();
    }

    for (int32_t k = 0; k < num_tasks; ++k) {
        const auto& abc = results[k].i_fault_abc_pu;
        out_max_phase_pu[k] = std::max({std::abs(abc.a), std::abs(abc.b), std::abs(abc.c)});
    }
    return num_tasks;
}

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
    int32_t max_timeline_records) {
    if (!session) return 0;
    vail::shortcircuit::FaultSpec spec = vail::shortcircuit::FaultSpec::sliding_fault(
        line_id, pct_from_bus_from, map_fault_type(fault_type));
    vail::shortcircuit::ShortCircuitOptions opts{};
    opts.pre_fault = (pre_fault_mode == 1)
        ? vail::shortcircuit::PreFaultCondition::PowerFlow
        : vail::shortcircuit::PreFaultCondition::FlatStart;

    const auto rep = vail::protection::ProtectionEngine::run_stepped_event(
        session->net, session->relays, spec, opts);

    if (out_fault_isolated) *out_fault_isolated = rep.fault_isolated ? 1 : 0;
    if (out_total_steps) *out_total_steps = rep.total_steps;
    if (out_total_clearing_time_sec) *out_total_clearing_time_sec = rep.total_clearing_time_sec;

    if (out_timeline && max_timeline_records > 0) {
        const int32_t count = std::min(static_cast<int32_t>(rep.timeline.size()), max_timeline_records);
        for (int32_t i = 0; i < count; ++i) {
            const auto& ev = rep.timeline[i];
            VailSteppedEventRecord r{};
            r.step_index = ev.step_index;
            r.time_sec = ev.time_sec;
            r.time_cycles = ev.time_cycles;
            r.event_type = static_cast<int32_t>(ev.event_type);
            r.relay_group_id = ev.relay_group_id;
            copy_str(r.relay_group_name, sizeof(r.relay_group_name), ev.relay_group_name);
            copy_str(r.element_id, sizeof(r.element_id), ev.element_id);
            r.branch_id = ev.branch_id;
            r.terminal_bus_id = ev.terminal_bus_id;
            r.fault_current_amps = ev.fault_current_amps;
            copy_str(r.description, sizeof(r.description), ev.description);
            out_timeline[i] = r;
        }
        return count;
    }
    return static_cast<int32_t>(rep.timeline.size());
}

VAIL_API int32_t vail_export_Interactive_state_json(
    VailSessionHandle session,
    char* out_json_buf,
    size_t buf_len) {
    if (!session || !out_json_buf || buf_len == 0) return 0;
    const std::string json = vail::io::JsonModelIO::to_json_string(session->net, session->relays);
    copy_str(out_json_buf, buf_len, json);
    return static_cast<int32_t>(std::min(buf_len - 1, json.size()));
}

} // extern "C"
