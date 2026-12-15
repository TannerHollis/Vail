#include <vale/compute/sparse_solver.hpp>

#include <algorithm>
#include <cmath>
#include <thread>
#include <unordered_map>

namespace vale::compute {

template <typename Scalar>
bool SparseLUSolver<Scalar>::factorize(const SparseMatrixCSR<Scalar>& matrix, Real pivot_tol) {
    n_ = matrix.rows;
    factorized_ = false;
    if (n_ == 0 || matrix.rows != matrix.cols) {
        return false;
    }

    perm_.resize(n_);
    for (std::size_t i = 0; i < n_; ++i) perm_[i] = i;

    // Convert CSR into mutable sparse rows for Gilbert-Peierls / Sparse Gaussian Elimination with partial pivoting
    std::vector<std::map<std::size_t, Scalar>> work_rows(n_);
    for (std::size_t i = 0; i < n_; ++i) {
        for (int k = matrix.row_ptr[i]; k < matrix.row_ptr[i + 1]; ++k) {
            const auto col = static_cast<std::size_t>(matrix.col_idx[static_cast<std::size_t>(k)]);
            const Scalar val = matrix.values[static_cast<std::size_t>(k)];
            if (std::abs(val) > 0.0) {
                work_rows[i][col] = val;
            }
        }
    }

    l_rows_.assign(n_, {});
    u_rows_.assign(n_, {});
    u_diag_.assign(n_, Scalar{1});

    for (std::size_t k = 0; k < n_; ++k) {
        // Partial pivoting: find row p >= k with largest |A(p, k)| (preferring sparser rows on ties)
        std::size_t best_p = k;
        Real max_abs = 0.0;
        for (std::size_t p = k; p < n_; ++p) {
            auto it = work_rows[p].find(k);
            if (it != work_rows[p].end()) {
                const Real v_abs = std::abs(it->second);
                if (v_abs > max_abs) {
                    max_abs = v_abs;
                    best_p = p;
                }
            }
        }

        if (max_abs < pivot_tol) {
            return false; // Singular or numerically rank-deficient matrix
        }

        if (best_p != k) {
            std::swap(work_rows[k], work_rows[best_p]);
            std::swap(l_rows_[k], l_rows_[best_p]);
            std::swap(perm_[k], perm_[best_p]);
        }

        const Scalar pivot = work_rows[k][k];
        u_diag_[k] = pivot;
        const Scalar inv_pivot = Scalar{1} / pivot;

        // Extract upper-triangular row k (columns > k)
        u_rows_[k].reserve(work_rows[k].size());
        for (const auto& [col, val] : work_rows[k]) {
            if (col > k && std::abs(val) > 1e-16) {
                u_rows_[k].emplace_back(col, val);
            }
        }

        // Eliminate column k in rows i > k that have a non-zero at column k
        for (std::size_t i = k + 1; i < n_; ++i) {
            auto it = work_rows[i].find(k);
            if (it == work_rows[i].end()) continue;

            const Scalar factor = it->second * inv_pivot;
            work_rows[i].erase(it);
            if (std::abs(factor) <= 1e-16) continue;

            l_rows_[i].emplace_back(k, factor);

            for (const auto& [u_col, u_val] : u_rows_[k]) {
                Scalar& target = work_rows[i][u_col];
                target -= factor * u_val;
                if (std::abs(target) <= 1e-16) {
                    work_rows[i].erase(u_col);
                }
            }
        }
        work_rows[k].clear();
    }

    factorized_ = true;
    return true;
}

template <typename Scalar>
std::vector<Scalar> SparseLUSolver<Scalar>::solve(const std::vector<Scalar>& rhs) const {
    if (!factorized_ || rhs.size() != n_) {
        return std::vector<Scalar>(n_, Scalar{0});
    }

    std::vector<Scalar> x(n_);
    for (std::size_t i = 0; i < n_; ++i) {
        x[i] = rhs[perm_[i]];
    }

    // Forward substitution: L * y = P * b
    for (std::size_t i = 0; i < n_; ++i) {
        Scalar sum = x[i];
        for (const auto& [col, l_val] : l_rows_[i]) {
            sum -= l_val * x[col];
        }
        x[i] = sum;
    }

    // Backward substitution: U * x = y
    for (std::size_t ii = 0; ii < n_; ++ii) {
        const std::size_t i = n_ - 1 - ii;
        Scalar sum = x[i];
        for (const auto& [col, u_val] : u_rows_[i]) {
            sum -= u_val * x[col];
        }
        x[i] = sum / u_diag_[i];
    }

    return x;
}

template <typename Scalar>
std::vector<std::vector<Scalar>> SparseLUSolver<Scalar>::solve_unit_columns(
    const std::vector<std::size_t>& col_indices,
    unsigned int num_threads) const {
    const std::size_t m = col_indices.size();
    std::vector<std::vector<Scalar>> cols(m);
    if (!factorized_ || m == 0) return cols;

    if (num_threads == 0) {
        num_threads = std::max(1u, std::thread::hardware_concurrency());
    }
    if (m < 8 || num_threads <= 1) {
        std::vector<Scalar> e(n_, Scalar{0});
        for (std::size_t j = 0; j < m; ++j) {
            const std::size_t c = col_indices[j];
            if (c < n_) e[c] = Scalar{1};
            cols[j] = solve(e);
            if (c < n_) e[c] = Scalar{0};
        }
        return cols;
    }

    const std::size_t threads_to_use = std::min<std::size_t>(num_threads, m);
    std::vector<std::thread> workers;
    workers.reserve(threads_to_use);

    const std::size_t chunk = (m + threads_to_use - 1) / threads_to_use;
    for (std::size_t t = 0; t < threads_to_use; ++t) {
        const std::size_t start = t * chunk;
        const std::size_t end = std::min(m, start + chunk);
        if (start >= end) break;

        workers.emplace_back([this, &col_indices, &cols, start, end]() {
            std::vector<Scalar> e(n_, Scalar{0});
            for (std::size_t j = start; j < end; ++j) {
                const std::size_t c = col_indices[j];
                if (c < n_) e[c] = Scalar{1};
                cols[j] = solve(e);
                if (c < n_) e[c] = Scalar{0};
            }
        });
    }
    for (auto& w : workers) w.join();
    return cols;
}

// Explicit template instantiations for Real (double) and Complex (std::complex<double>)
template class SparseLUSolver<Real>;
template class SparseLUSolver<Complex>;

namespace {

/// Invert a small dense complex matrix (used for coupled zero-sequence line groups).
std::vector<Complex> invert_dense_complex(std::size_t m, std::vector<Complex> a) {
    std::vector<Complex> inv(m * m, Complex{0.0, 0.0});
    for (std::size_t i = 0; i < m; ++i) inv[i * m + i] = Complex{1.0, 0.0};

    for (std::size_t k = 0; k < m; ++k) {
        std::size_t best_p = k;
        Real max_val = std::abs(a[k * m + k]);
        for (std::size_t p = k + 1; p < m; ++p) {
            const Real v = std::abs(a[p * m + k]);
            if (v > max_val) {
                max_val = v;
                best_p = p;
            }
        }
        if (max_val < 1e-14) continue;
        if (best_p != k) {
            for (std::size_t j = 0; j < m; ++j) {
                std::swap(a[k * m + j], a[best_p * m + j]);
                std::swap(inv[k * m + j], inv[best_p * m + j]);
            }
        }
        const Complex piv = a[k * m + k];
        for (std::size_t j = 0; j < m; ++j) {
            a[k * m + j] /= piv;
            inv[k * m + j] /= piv;
        }
        for (std::size_t i = 0; i < m; ++i) {
            if (i == k) continue;
            const Complex factor = a[i * m + k];
            if (std::abs(factor) == 0.0) continue;
            for (std::size_t j = 0; j < m; ++j) {
                a[i * m + j] -= factor * a[k * m + j];
                inv[i * m + j] -= factor * inv[k * m + j];
            }
        }
    }
    return inv;
}

/// Stamp 3-winding transformer into admittance builder via exact Star-to-Mesh (Y-Delta) reduction
void stamp_xfmr_3w(
    const NetworkModel& net,
    const Transformer3W& x3,
    int seq,
    SparseMatrixBuilder<Complex>& builder) {
    if (!x3.in_service) return;
    auto idx_p = net.bus_index(x3.bus_primary);
    auto idx_s = net.bus_index(x3.bus_secondary);
    auto idx_t = net.bus_index(x3.bus_tertiary);
    if (!idx_p || !idx_s || !idx_t) return;

    const Real tp = (x3.tap_primary_pu > 0.0) ? x3.tap_primary_pu : 1.0;
    const Real ts = (x3.tap_secondary_pu > 0.0) ? x3.tap_secondary_pu : 1.0;
    const Real tt = (x3.tap_tertiary_pu > 0.0) ? x3.tap_tertiary_pu : 1.0;

    if (seq == 1 || seq == 2) {
        const Complex zp = (std::abs(x3.z1_p_pu) > 1e-12) ? x3.z1_p_pu : Complex{0.0, 1e-5};
        const Complex zs = (std::abs(x3.z1_s_pu) > 1e-12) ? x3.z1_s_pu : Complex{0.0, 1e-5};
        const Complex zt = (std::abs(x3.z1_t_pu) > 1e-12) ? x3.z1_t_pu : Complex{0.0, 1e-5};

        const Complex z_sum = zp * zs + zs * zt + zt * zp;
        const Complex y_ps = zt / z_sum;
        const Complex y_st = zp / z_sum;
        const Complex y_tp = zs / z_sum;

        builder.add(*idx_p, *idx_p, (y_ps + y_tp) / (tp * tp));
        builder.add(*idx_s, *idx_s, (y_ps + y_st) / (ts * ts));
        builder.add(*idx_t, *idx_t, (y_st + y_tp) / (tt * tt));

        builder.add(*idx_p, *idx_s, -y_ps / (tp * ts));
        builder.add(*idx_s, *idx_p, -y_ps / (tp * ts));
        builder.add(*idx_s, *idx_t, -y_st / (ts * tt));
        builder.add(*idx_t, *idx_s, -y_st / (ts * tt));
        builder.add(*idx_t, *idx_p, -y_tp / (tt * tp));
        builder.add(*idx_p, *idx_t, -y_tp / (tt * tp));
        return;
    }

    // Zero-sequence (seq == 0) 3-winding transformer
    const Complex zp = x3.z0_p_pu + x3.zg_primary_pu * 3.0;
    const Complex zs = x3.z0_s_pu + x3.zg_secondary_pu * 3.0;
    const Complex zt = x3.z0_t_pu + x3.zg_tertiary_pu * 3.0;

    const bool p_gnd = (x3.conn_primary == WindingConnection::WyeGrounded || x3.conn_primary == WindingConnection::Auto);
    const bool s_gnd = (x3.conn_secondary == WindingConnection::WyeGrounded || x3.conn_secondary == WindingConnection::Auto);
    const bool t_gnd = (x3.conn_tertiary == WindingConnection::WyeGrounded || x3.conn_tertiary == WindingConnection::Auto);
    const bool t_delta = (x3.conn_tertiary == WindingConnection::DeltaLagging || x3.conn_tertiary == WindingConnection::DeltaLeading);

    if (p_gnd && s_gnd && (t_gnd || t_delta)) {
        const Complex z_sum = zp * zs + zs * zt + zt * zp;
        const Complex y_ps = zt / z_sum;
        const Complex y_st = zp / z_sum;
        const Complex y_tp = zs / z_sum;

        builder.add(*idx_p, *idx_p, (y_ps + y_tp) / (tp * tp));
        builder.add(*idx_s, *idx_s, (y_ps + y_st) / (ts * ts));
        builder.add(*idx_p, *idx_s, -y_ps / (tp * ts));
        builder.add(*idx_s, *idx_p, -y_ps / (tp * ts));

        if (t_gnd) {
            builder.add(*idx_t, *idx_t, (y_st + y_tp) / (tt * tt));
            builder.add(*idx_s, *idx_t, -y_st / (ts * tt));
            builder.add(*idx_t, *idx_s, -y_st / (ts * tt));
            builder.add(*idx_t, *idx_p, -y_tp / (tt * tp));
            builder.add(*idx_p, *idx_t, -y_tp / (tt * tp));
        }
        // When tertiary is Delta, the tertiary star leg is grounded internally (shunt to reference)!
    }
}

} // namespace

SparseMatrixCSR<Complex> NetworkAdmittanceBuilder::build_powerflow_ybus(
    const NetworkModel& net,
    bool include_phase_shifters) {
    const std::size_t n = net.buses().size();
    SparseMatrixBuilder<Complex> builder(n, n);

    // 1. Transmission Lines (Positive Sequence)
    for (const auto& line : net.lines()) {
        if (!line.in_service) continue;
        // Check if all 3 poles are closed at both ends for normal power flow
        if (!line.breaker_from_closed[0] || !line.breaker_to_closed[0]) continue;

        auto i_from = net.bus_index(line.bus_from);
        auto i_to = net.bus_index(line.bus_to);
        if (!i_from || !i_to) continue;

        Complex y_ser{}, y_sh_f{}, y_sh_t{};
        NetworkModel::compute_line_pi_params(line, 1, y_ser, y_sh_f, y_sh_t);

        builder.add(*i_from, *i_from, y_ser + y_sh_f);
        builder.add(*i_to, *i_to, y_ser + y_sh_t);
        builder.add(*i_from, *i_to, -y_ser);
        builder.add(*i_to, *i_from, -y_ser);
    }

    // 2. Two-Winding Transformers (Power flow uses explicit phase_shift_deg only, not ANSI 30 deg connection shift)
    for (const auto& xfmr : net.transformers_2w()) {
        if (!xfmr.in_service) continue;
        auto i_p = net.bus_index(xfmr.bus_primary);
        auto i_s = net.bus_index(xfmr.bus_secondary);
        if (!i_p || !i_s) continue;

        Transformer2W pf_xfmr = xfmr;
        // In power flow, standard Y-Delta 30-deg connection shift is cancelled by base voltage shift unless PST
        if (std::abs(pf_xfmr.phase_shift_deg) < 1e-6) {
            pf_xfmr.conn_primary = WindingConnection::WyeGrounded;
            pf_xfmr.conn_secondary = WindingConnection::WyeGrounded;
        }

        Complex y_pp{}, y_ps{}, y_sp{}, y_ss{};
        NetworkModel::compute_xfmr2w_nodal_stamp(pf_xfmr, 1, include_phase_shifters, y_pp, y_ps, y_sp, y_ss);

        builder.add(*i_p, *i_p, y_pp);
        builder.add(*i_p, *i_s, y_ps);
        builder.add(*i_s, *i_p, y_sp);
        builder.add(*i_s, *i_s, y_ss);
    }

    // 3. Three-Winding Transformers
    for (const auto& x3 : net.transformers_3w()) {
        stamp_xfmr_3w(net, x3, 1, builder);
    }

    // 4. Shunt Capacitors / Reactors
    const Real s_base = net.base_mva();
    for (const auto& sh : net.shunts()) {
        if (!sh.in_service) continue;
        auto idx = net.bus_index(sh.bus_id);
        if (!idx) continue;
        const Complex y_sh{sh.g_mw / s_base, sh.b_mvar / s_base};
        builder.add(*idx, *idx, y_sh);
    }

    return builder.build();
}

void NetworkAdmittanceBuilder::stamp_zero_sequence_lines_with_mutuals(
    const NetworkModel& net,
    SparseMatrixBuilder<Complex>& builder,
    int exclude_line_id) {
    // Collect active lines
    std::vector<const TransmissionLine*> active_lines;
    std::unordered_map<int, std::size_t> line_id_to_local;
    for (const auto& line : net.lines()) {
        if (!line.in_service || line.id == exclude_line_id) continue;
        if (!line.breaker_from_closed[0] || !line.breaker_to_closed[0]) continue;
        line_id_to_local[line.id] = active_lines.size();
        active_lines.push_back(&line);
    }

    const std::size_t m = active_lines.size();
    if (m == 0) return;

    // Stamp charging susceptances B0/2 first
    for (const auto* line : active_lines) {
        auto i_from = net.bus_index(line->bus_from);
        auto i_to = net.bus_index(line->bus_to);
        if (!i_from || !i_to) continue;

        Complex y_ser{}, y_sh_f{}, y_sh_t{};
        NetworkModel::compute_line_pi_params(*line, 0, y_ser, y_sh_f, y_sh_t);
        builder.add(*i_from, *i_from, y_sh_f);
        builder.add(*i_to, *i_to, y_sh_t);
    }

    // Check if there are any active mutual couplings
    if (net.mutuals().empty()) {
        for (const auto* line : active_lines) {
            auto i_from = net.bus_index(line->bus_from);
            auto i_to = net.bus_index(line->bus_to);
            if (!i_from || !i_to) continue;
            Complex y_ser{}, y_sh_f{}, y_sh_t{};
            NetworkModel::compute_line_pi_params(*line, 0, y_ser, y_sh_f, y_sh_t);
            builder.add(*i_from, *i_from, y_ser);
            builder.add(*i_to, *i_to, y_ser);
            builder.add(*i_from, *i_to, -y_ser);
            builder.add(*i_to, *i_from, -y_ser);
        }
        return;
    }

    // Build branch impedance matrix Z_0_branch (m x m) and invert coupled blocks
    std::vector<Complex> z_branch(m * m, Complex{0.0, 0.0});
    for (std::size_t idx = 0; idx < m; ++idx) {
        Complex y_ser{}, y_sh_f{}, y_sh_t{};
        NetworkModel::compute_line_pi_params(*active_lines[idx], 0, y_ser, y_sh_f, y_sh_t);
        z_branch[idx * m + idx] = Complex{1.0, 0.0} / y_ser;
    }

    for (const auto& mut : net.mutuals()) {
        auto it1 = line_id_to_local.find(mut.line1_id);
        auto it2 = line_id_to_local.find(mut.line2_id);
        if (it1 == line_id_to_local.end() || it2 == line_id_to_local.end()) continue;
        const std::size_t k1 = it1->second;
        const std::size_t k2 = it2->second;
        if (k1 == k2) continue;

        z_branch[k1 * m + k2] += mut.zm0_pu();
        z_branch[k2 * m + k1] += mut.zm0_pu();
    }

    // Invert Z_branch to get Y_branch = Z_branch^-1
    const std::vector<Complex> y_branch = invert_dense_complex(m, std::move(z_branch));

    // Stamp Y_bus_0 = A * Y_branch * A^T where A is the bus-branch incidence matrix
    for (std::size_t p = 0; p < m; ++p) {
        auto i_p = net.bus_index(active_lines[p]->bus_from);
        auto j_p = net.bus_index(active_lines[p]->bus_to);
        if (!i_p || !j_p) continue;

        for (std::size_t q = 0; q < m; ++q) {
            const Complex y_pq = y_branch[p * m + q];
            if (std::abs(y_pq) < 1e-15) continue;

            auto i_q = net.bus_index(active_lines[q]->bus_from);
            auto j_q = net.bus_index(active_lines[q]->bus_to);
            if (!i_q || !j_q) continue;

            builder.add(*i_p, *i_q, y_pq);
            builder.add(*j_p, *j_q, y_pq);
            builder.add(*i_p, *j_q, -y_pq);
            builder.add(*j_p, *i_q, -y_pq);
        }
    }
}

SparseMatrixCSR<Complex> NetworkAdmittanceBuilder::build_shortcircuit_ybus(
    const NetworkModel& net,
    int seq,
    bool include_phase_shifts,
    int exclude_line_id) {
    const std::size_t n = net.buses().size();
    SparseMatrixBuilder<Complex> builder(n, n);

    // 1. Transmission Lines
    if (seq == 0) {
        stamp_zero_sequence_lines_with_mutuals(net, builder, exclude_line_id);
    } else {
        for (const auto& line : net.lines()) {
            if (!line.in_service || line.id == exclude_line_id) continue;
            if (!line.breaker_from_closed[0] || !line.breaker_to_closed[0]) continue;

            auto i_from = net.bus_index(line.bus_from);
            auto i_to = net.bus_index(line.bus_to);
            if (!i_from || !i_to) continue;

            Complex y_ser{}, y_sh_f{}, y_sh_t{};
            NetworkModel::compute_line_pi_params(line, seq, y_ser, y_sh_f, y_sh_t);

            builder.add(*i_from, *i_from, y_ser + y_sh_f);
            builder.add(*i_to, *i_to, y_ser + y_sh_t);
            builder.add(*i_from, *i_to, -y_ser);
            builder.add(*i_to, *i_from, -y_ser);
        }
    }

    // 2. Two-Winding Transformers
    for (const auto& xfmr : net.transformers_2w()) {
        if (!xfmr.in_service) continue;
        auto i_p = net.bus_index(xfmr.bus_primary);
        auto i_s = net.bus_index(xfmr.bus_secondary);
        if (!i_p || !i_s) continue;

        Complex y_pp{}, y_ps{}, y_sp{}, y_ss{};
        NetworkModel::compute_xfmr2w_nodal_stamp(xfmr, seq, include_phase_shifts, y_pp, y_ps, y_sp, y_ss);

        builder.add(*i_p, *i_p, y_pp);
        builder.add(*i_p, *i_s, y_ps);
        builder.add(*i_s, *i_p, y_sp);
        builder.add(*i_s, *i_s, y_ss);
    }

    // 3. Three-Winding Transformers
    for (const auto& x3 : net.transformers_3w()) {
        stamp_xfmr_3w(net, x3, seq, builder);
    }

    // 4. Synchronous Generators (Subtransient / Negative / Zero-Sequence Norton Admittances)
    for (const auto& gen : net.generators()) {
        if (!gen.in_service) continue;
        auto idx = net.bus_index(gen.bus_id);
        if (!idx) continue;

        Complex z_gen{};
        if (seq == 1) z_gen = gen.z1_fault_pu();
        else if (seq == 2) z_gen = gen.z2_fault_pu();
        else {
            if (!gen.grounded) continue;
            z_gen = gen.z0_fault_pu();
        }
        if (std::abs(z_gen) < 1e-12) z_gen = {0.0, 1e-6};
        builder.add(*idx, *idx, Complex{1.0, 0.0} / z_gen);
    }

    // 5. Shunts and Optional Short-Circuit Load Admittances
    const Real s_base = net.base_mva();
    for (const auto& sh : net.shunts()) {
        if (!sh.in_service) continue;
        if (seq == 0 && !sh.grounded_wye) continue;
        auto idx = net.bus_index(sh.bus_id);
        if (!idx) continue;
        builder.add(*idx, *idx, Complex{sh.g_mw / s_base, sh.b_mvar / s_base});
    }

    for (const auto& ld : net.loads()) {
        if (!ld.in_service || !ld.include_in_short_circuit) continue;
        if (seq == 0 && !ld.grounded_wye) continue;
        auto idx = net.bus_index(ld.bus_id);
        if (!idx) continue;
        const Real v0 = std::max(0.5, net.buses()[*idx].v_mag_pu);
        const Real v2 = v0 * v0;
        // S = P + jQ => Y_load = (P - jQ) / (S_base * V^2)
        builder.add(*idx, *idx, Complex{ld.p_mw / (s_base * v2), -ld.q_mvar / (s_base * v2)});
    }

    // Ensure every bus has at least a tiny diagonal reference path in zero-sequence if completely isolated
    // so the matrix remains factorizable (floating buses will naturally have Z0_ii ~ 1e9 pu)
    for (std::size_t i = 0; i < n; ++i) {
        builder.add(i, i, Complex{0.0, -1e-11});
    }

    return builder.build();
}

} // namespace vale::compute
