#include <vail/compute/sparse_solver.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <iterator>
#include <set>
#include <thread>
#include <unordered_map>

namespace vail::compute {

namespace {

/// Order in which to eliminate unknowns: always the one with the fewest remaining neighbours. Eliminating one joins its
/// neighbours to each other, which is exactly the fill it would create.
std::vector<std::size_t> minimum_degree_order(std::size_t n, const std::vector<int>& row_ptr, const std::vector<int>& col_idx) {
    std::vector<std::vector<std::size_t>> adjacent(n); // sorted
    for (std::size_t i = 0; i < n; ++i) {
        for (int k = row_ptr[i]; k < row_ptr[i + 1]; ++k) {
            const auto j = static_cast<std::size_t>(col_idx[static_cast<std::size_t>(k)]);
            if (i == j) continue;
            adjacent[i].push_back(j);
            adjacent[j].push_back(i);
        }
    }
    std::set<std::pair<std::size_t, std::size_t>> queue; // degree, unknown
    for (std::size_t i = 0; i < n; ++i) {
        auto& a = adjacent[i];
        std::sort(a.begin(), a.end());
        a.erase(std::unique(a.begin(), a.end()), a.end());
        queue.emplace(a.size(), i);
    }

    std::vector<std::size_t> order;
    order.reserve(n);
    std::vector<std::size_t> joined;
    while (!queue.empty()) {
        const std::size_t v = queue.begin()->second;
        queue.erase(queue.begin());
        order.push_back(v);
        const std::vector<std::size_t> neighbours = std::move(adjacent[v]);
        for (const std::size_t u : neighbours) {
            queue.erase({adjacent[u].size(), u});
            joined.clear();
            std::set_union(adjacent[u].begin(), adjacent[u].end(), neighbours.begin(), neighbours.end(), std::back_inserter(joined));
            std::erase_if(joined, [&](std::size_t w) { return w == u || w == v; });
            adjacent[u] = joined;
            queue.emplace(joined.size(), u);
        }
    }
    return order;
}

} // namespace

// Left-looking factorization (Gilbert and Peierls). Each column of A is solved against the columns of L found so far; a
// depth-first search through L first finds which of them matter.
template <typename Scalar>
bool SparseLUSolver<Scalar>::factorize(const SparseMatrixCSR<Scalar>& matrix, Real pivot_tol) {
    n_ = matrix.rows;
    factorized_ = false;
    if (n_ == 0 || matrix.rows != matrix.cols) return false;

    constexpr auto kNone = static_cast<std::size_t>(-1);
    // Keep the diagonal as pivot unless it is far smaller than the largest candidate. This preserves the ordering.
    constexpr Real kDiagonalPreference = 1e-3;

    std::vector<std::vector<std::pair<std::size_t, Scalar>>> columns(n_);
    for (std::size_t i = 0; i < n_; ++i) {
        for (int k = matrix.row_ptr[i]; k < matrix.row_ptr[i + 1]; ++k) {
            const auto at = static_cast<std::size_t>(k);
            columns[static_cast<std::size_t>(matrix.col_idx[at])].emplace_back(i, matrix.values[at]);
        }
    }

    column_at_ = minimum_degree_order(n_, matrix.row_ptr, matrix.col_idx);
    row_position_.assign(n_, kNone);
    lower_ = {};
    upper_ = {};
    u_diag_.assign(n_, Scalar{1});

    std::vector<Scalar> x(n_, Scalar{0});     // the current column, by original row
    std::vector<std::size_t> seen(n_, kNone); // last column in which each row was reached
    std::vector<std::size_t> finished;        // rows reached, each before the rows that lead to it
    std::vector<std::pair<std::size_t, std::size_t>> stack; // row, next entry of its L column to follow

    for (std::size_t k = 0; k < n_; ++k) {
        const std::size_t column = column_at_[k];

        // Until the end, L holds original row numbers.
        finished.clear();
        const auto visit = [&](std::size_t row) {
            seen[row] = k;
            const std::size_t position = row_position_[row];
            stack.emplace_back(row, position == kNone ? 0 : lower_.start[position]);
        };
        for (const auto& entry : columns[column]) {
            if (seen[entry.first] == k) continue;
            visit(entry.first);
            while (!stack.empty()) {
                const std::size_t row = stack.back().first;
                const std::size_t position = row_position_[row];
                const std::size_t end = position == kNone ? 0 : lower_.start[position + 1];
                std::size_t next = stack.back().second;
                while (next < end && seen[lower_.row[next]] == k) ++next;
                if (next < end) {
                    stack.back().second = next + 1;
                    visit(lower_.row[next]);
                } else {
                    finished.push_back(row);
                    stack.pop_back();
                }
            }
        }

        for (const auto& [row, value] : columns[column]) x[row] += value;
        for (auto it = finished.rbegin(); it != finished.rend(); ++it) {
            const std::size_t position = row_position_[*it];
            if (position == kNone) continue;
            const Scalar value = x[*it];
            if (value == Scalar{0}) continue;
            upper_.row.push_back(position);
            upper_.value.push_back(value);
            for (std::size_t e = lower_.start[position]; e < lower_.start[position + 1]; ++e) x[lower_.row[e]] -= lower_.value[e] * value;
        }
        upper_.start.push_back(upper_.row.size());

        std::size_t pivot_row = kNone;
        Real largest = 0.0;
        for (const std::size_t row : finished) {
            if (row_position_[row] != kNone) continue;
            const Real size = std::abs(x[row]);
            if (size > largest) {
                largest = size;
                pivot_row = row;
            }
        }
        if (!(largest >= pivot_tol)) return false; // singular, or so close that the answer would mean nothing
        if (row_position_[column] == kNone && std::abs(x[column]) >= std::max(pivot_tol, kDiagonalPreference * largest)) pivot_row = column;

        const Scalar pivot = x[pivot_row];
        u_diag_[k] = pivot;
        row_position_[pivot_row] = k;
        for (const std::size_t row : finished) {
            if (row_position_[row] == kNone && x[row] != Scalar{0}) {
                lower_.row.push_back(row);
                lower_.value.push_back(x[row] / pivot);
            }
            x[row] = Scalar{0};
        }
        lower_.start.push_back(lower_.row.size());
    }

    for (std::size_t& row : lower_.row) row = row_position_[row];
    factorized_ = true;
    return true;
}

template <typename Scalar>
std::vector<Scalar> SparseLUSolver<Scalar>::solve(const std::vector<Scalar>& rhs) const {
    std::vector<Scalar> out(n_, Scalar{0});
    if (!factorized_ || rhs.size() != n_) return out;

    std::vector<Scalar> x(n_);
    for (std::size_t i = 0; i < n_; ++i) x[row_position_[i]] = rhs[i];

    const auto eliminate = [&x](const Factor& factor, std::size_t k) {
        const Scalar value = x[k];
        if (value == Scalar{0}) return;
        for (std::size_t e = factor.start[k]; e < factor.start[k + 1]; ++e) x[factor.row[e]] -= factor.value[e] * value;
    };
    for (std::size_t k = 0; k < n_; ++k) eliminate(lower_, k);
    for (std::size_t k = n_; k-- > 0;) {
        x[k] /= u_diag_[k];
        eliminate(upper_, k);
    }

    for (std::size_t k = 0; k < n_; ++k) out[column_at_[k]] = x[k];
    return out;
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
    bool include_phase_shift,
    SparseMatrixBuilder<Complex>& builder) {
    const std::array idx{net.bus_index(x3.bus_primary), net.bus_index(x3.bus_secondary), net.bus_index(x3.bus_tertiary)};
    if (!x3.in_service || !idx[0] || !idx[1] || !idx[2]) return;
    const auto y = net.compute_xfmr3w_nodal_stamp(x3, seq, include_phase_shift);
    for (std::size_t i = 0; i < 3; ++i) {
        for (std::size_t j = 0; j < 3; ++j) {
            if (y[i][j] != Complex{}) builder.add(*idx[i], *idx[j], y[i][j]);
        }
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
        // In power flow, the shift of the connections is cancelled by a shift of the base voltages
        pf_xfmr.conn_primary = WindingConnection::WyeGrounded;
        pf_xfmr.conn_secondary = WindingConnection::WyeGrounded;

        Complex y_pp{}, y_ps{}, y_sp{}, y_ss{};
        net.compute_xfmr2w_nodal_stamp(pf_xfmr, 1, include_phase_shifters, y_pp, y_ps, y_sp, y_ss);

        builder.add(*i_p, *i_p, y_pp);
        builder.add(*i_p, *i_s, y_ps);
        builder.add(*i_s, *i_p, y_sp);
        builder.add(*i_s, *i_s, y_ss);
    }

    // 3. Three-Winding Transformers
    for (const auto& x3 : net.transformers_3w()) {
        stamp_xfmr_3w(net, x3, 1, false, builder);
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

    // Sort the lines into groups that are coupled to each other, directly or through other lines. Most are alone.
    std::vector<std::size_t> parent(m);
    for (std::size_t i = 0; i < m; ++i) parent[i] = i;
    const auto group_of = [&parent](std::size_t i) {
        while (parent[i] != i) i = parent[i] = parent[parent[i]];
        return i;
    };
    struct Coupling { std::size_t a; std::size_t b; Complex z; };
    std::unordered_map<std::size_t, std::vector<Coupling>> couplings; // by group
    std::vector<Coupling> active;
    for (const auto& mut : net.mutuals()) {
        const auto it1 = line_id_to_local.find(mut.line1_id);
        const auto it2 = line_id_to_local.find(mut.line2_id);
        if (it1 == line_id_to_local.end() || it2 == line_id_to_local.end() || it1->second == it2->second) continue;
        active.push_back({it1->second, it2->second, mut.zm0_pu()});
        parent[group_of(it1->second)] = group_of(it2->second);
    }
    for (const Coupling& c : active) couplings[group_of(c.a)].push_back(c);
    std::unordered_map<std::size_t, std::vector<std::size_t>> groups;
    for (std::size_t i = 0; i < m; ++i) groups[group_of(i)].push_back(i);

    // Stamp A * Z^-1 * A^T for each group, where A is its bus-branch incidence matrix
    for (const auto& [group, lines] : groups) {
        const std::size_t size = lines.size();
        std::vector<Complex> z(size * size, Complex{0.0, 0.0});
        for (std::size_t i = 0; i < size; ++i) {
            Complex y_ser{}, y_sh_f{}, y_sh_t{};
            NetworkModel::compute_line_pi_params(*active_lines[lines[i]], 0, y_ser, y_sh_f, y_sh_t);
            z[i * size + i] = Complex{1.0, 0.0} / y_ser;
        }
        if (const auto found = couplings.find(group); found != couplings.end()) {
            const auto local = [&lines = lines](std::size_t line) { // the group's lines are in ascending order
                return static_cast<std::size_t>(std::lower_bound(lines.begin(), lines.end(), line) - lines.begin());
            };
            for (const Coupling& c : found->second) {
                z[local(c.a) * size + local(c.b)] += c.z;
                z[local(c.b) * size + local(c.a)] += c.z;
            }
        }
        const std::vector<Complex> y = invert_dense_complex(size, std::move(z));
        for (std::size_t p = 0; p < size; ++p) {
            const auto i_p = net.bus_index(active_lines[lines[p]]->bus_from);
            const auto j_p = net.bus_index(active_lines[lines[p]]->bus_to);
            if (!i_p || !j_p) continue;
            for (std::size_t q = 0; q < size; ++q) {
                const auto i_q = net.bus_index(active_lines[lines[q]]->bus_from);
                const auto j_q = net.bus_index(active_lines[lines[q]]->bus_to);
                if (!i_q || !j_q) continue;
                const Complex y_pq = y[p * size + q];
                builder.add(*i_p, *i_q, y_pq);
                builder.add(*j_p, *j_q, y_pq);
                builder.add(*i_p, *j_q, -y_pq);
                builder.add(*j_p, *i_q, -y_pq);
            }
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
        net.compute_xfmr2w_nodal_stamp(xfmr, seq, include_phase_shifts, y_pp, y_ps, y_sp, y_ss);

        builder.add(*i_p, *i_p, y_pp);
        builder.add(*i_p, *i_s, y_ps);
        builder.add(*i_s, *i_p, y_sp);
        builder.add(*i_s, *i_s, y_ss);
    }

    // 3. Three-Winding Transformers
    for (const auto& x3 : net.transformers_3w()) {
        stamp_xfmr_3w(net, x3, seq, include_phase_shifts, builder);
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

    for (const auto& bank : net.grounding_banks()) {
        const auto idx = net.bus_index(bank.bus_id);
        if (seq != 0 || !bank.in_service || !idx) continue;
        const Complex z = bank.z0_fault_pu();
        builder.add(*idx, *idx, Complex{1.0, 0.0} / (std::abs(z) < 1e-12 ? Complex{0.0, 1e-6} : z));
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

} // namespace vail::compute
