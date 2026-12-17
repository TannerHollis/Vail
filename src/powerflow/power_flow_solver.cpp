#include <vail/compute/sparse_solver.hpp>
#include <vail/powerflow/power_flow_solver.hpp>

#include <algorithm>
#include <cmath>
#include <map>
#include <set>

namespace vail::powerflow {

namespace {

struct BusPowerSpec {
    Real p_gen_pu{0.0};
    Real q_gen_pu{0.0};
    Real q_min_pu{-999.0};
    Real q_max_pu{999.0};
    Real v_set_pu{1.0};
    bool has_gen{false};

    /// Load as a function of voltage: z V^2 + i V + p. P and Q have their own, because loads with different shares can meet
    /// at a bus, and a load can have one without the other.
    struct Zip {
        Real z{0.0};
        Real i{0.0};
        Real p{0.0};
        void add(Real amount, const Load& ld) {
            z += amount * ld.zip_z_frac;
            i += amount * ld.zip_i_frac;
            p += amount * ld.zip_p_frac;
        }
        [[nodiscard]] Real at(Real v) const { return z * v * v + i * v + p; }
        [[nodiscard]] Real slope_times_v(Real v) const { return 2.0 * z * v * v + i * v; }
    };
    Zip p_load;
    Zip q_load;
};

std::vector<BusPowerSpec> build_bus_specs(const NetworkModel& net) {
    const std::size_t n = net.buses().size();
    const Real s_base = net.base_mva();
    std::vector<BusPowerSpec> specs(n);

    for (std::size_t i = 0; i < n; ++i) {
        specs[i].v_set_pu = net.buses()[i].v_mag_pu;
        specs[i].q_min_pu = 0.0;
        specs[i].q_max_pu = 0.0;
    }

    for (const auto& gen : net.generators()) {
        if (!gen.in_service) continue;
        auto idx = net.bus_index(gen.bus_id);
        if (!idx) continue;
        auto& sp = specs[*idx];
        sp.p_gen_pu += gen.p_mw / s_base;
        sp.q_gen_pu += gen.q_mvar / s_base;
        sp.q_min_pu += gen.q_min_mvar / s_base;
        sp.q_max_pu += gen.q_max_mvar / s_base;
        sp.v_set_pu = gen.v_set_pu;
        sp.has_gen = true;
    }

    for (const auto& ibr : net.ibrs()) {
        if (!ibr.in_service) continue;
        auto idx = net.bus_index(ibr.bus_id);
        if (!idx) continue;
        auto& sp = specs[*idx];
        sp.p_gen_pu += ibr.p_mw / s_base;
        sp.q_gen_pu += ibr.q_mvar / s_base;
        sp.q_min_pu += ibr.q_min_mvar / s_base;
        sp.q_max_pu += ibr.q_max_mvar / s_base;
        sp.v_set_pu = ibr.v_set_pu;
        sp.has_gen = true;
    }

    for (const auto& ld : net.loads()) {
        if (!ld.in_service) continue;
        auto idx = net.bus_index(ld.bus_id);
        if (!idx) continue;
        auto& sp = specs[*idx];
        sp.p_load.add(ld.p_mw / s_base, ld);
        sp.q_load.add(ld.q_mvar / s_base, ld);
    }

    return specs;
}

void compute_power_injections(
    const compute::SparseMatrixCSR<Complex>& ybus,
    const std::vector<Real>& v_mag,
    const std::vector<Real>& v_ang_rad,
    std::vector<Real>& p_calc,
    std::vector<Real>& q_calc) {
    const std::size_t n = ybus.rows;
    p_calc.assign(n, 0.0);
    q_calc.assign(n, 0.0);

    std::vector<Complex> v_phasor(n);
    for (std::size_t i = 0; i < n; ++i) {
        v_phasor[i] = {v_mag[i] * std::cos(v_ang_rad[i]), v_mag[i] * std::sin(v_ang_rad[i])};
    }

    for (std::size_t i = 0; i < n; ++i) {
        Complex i_inj{0.0, 0.0};
        for (int k = ybus.row_ptr[i]; k < ybus.row_ptr[i + 1]; ++k) {
            const auto j = static_cast<std::size_t>(ybus.col_idx[static_cast<std::size_t>(k)]);
            i_inj += ybus.values[static_cast<std::size_t>(k)] * v_phasor[j];
        }
        const Complex s_inj = v_phasor[i] * std::conj(i_inj);
        p_calc[i] = s_inj.real();
        q_calc[i] = s_inj.imag();
    }
}

/// Number of branches from a bus to another one without passing through a transformer, or a large number if there is no way.
int steps_without(const NetworkModel& net, int from, int to, int without_transformer) {
    std::map<int, std::vector<int>> next;
    const auto join = [&next](int a, int b) {
        next[a].push_back(b);
        next[b].push_back(a);
    };
    for (const auto& l : net.lines()) {
        if (l.in_service && l.breaker_from_closed[0] && l.breaker_to_closed[0]) join(l.bus_from, l.bus_to);
    }
    for (const auto& x : net.transformers_2w()) {
        if (const auto buses = x.joined_buses(); buses.size() == 2 && x.id != without_transformer) join(buses[0], buses[1]);
    }
    for (const auto& x : net.transformers_3w()) {
        const auto buses = x.joined_buses();
        for (std::size_t i = 1; i < buses.size(); ++i) join(buses[0], buses[i]);
    }
    std::set<int> seen{from};
    std::vector<int> here{from};
    for (int steps = 0; !here.empty(); ++steps) {
        std::vector<int> after;
        for (const int bus : here) {
            if (bus == to) return steps;
            for (const int n : next[bus]) {
                if (seen.insert(n).second) after.push_back(n);
            }
        }
        here = std::move(after);
    }
    return 1 << 30;
}

/// Whether a bus is on the primary side of a transformer, where a higher primary tap raises the voltage. On the other side it
/// lowers it. In a loop, the closer side decides.
bool on_primary_side(const NetworkModel& net, const Transformer2W& x, int bus) {
    if (bus == x.bus_primary) return true;
    if (bus == x.bus_secondary) return false;
    return steps_without(net, x.bus_primary, bus, x.id) < steps_without(net, x.bus_secondary, bus, x.id);
}

} // namespace

PowerFlowResult PowerFlowSolver::solve(
    NetworkModel& net,
    const PowerFlowOptions& options,
    bool update_network_state) {
    PowerFlowResult result{};
    const std::size_t n = net.buses().size();
    if (n == 0) {
        result.converged = true;
        return result;
    }

    const Real s_base = net.base_mva();
    std::vector<BusPowerSpec> specs = build_bus_specs(net);

    // Initialize bus voltage magnitudes, angles, and effective bus types
    std::vector<Real> v_mag(n, 1.0);
    std::vector<Real> v_ang_rad(n, 0.0);
    std::vector<BusType> eff_type(n, BusType::PQ);

    std::size_t slack_idx = 0;
    bool found_slack = false;
    for (std::size_t i = 0; i < n; ++i) {
        eff_type[i] = net.buses()[i].type;
        // Nothing holds the voltage of a bus whose sources are all out of service.
        if (eff_type[i] == BusType::PV && !specs[i].has_gen) eff_type[i] = BusType::PQ;
        if (eff_type[i] == BusType::Slack && !found_slack) {
            slack_idx = i;
            found_slack = true;
        }
        if (options.flat_start) {
            v_mag[i] = (eff_type[i] == BusType::PV || eff_type[i] == BusType::Slack) ? specs[i].v_set_pu : 1.0;
            v_ang_rad[i] = (eff_type[i] == BusType::Slack) ? (net.buses()[i].v_ang_deg * kDegToRad) : 0.0;
        } else {
            const bool held = eff_type[i] == BusType::PV || eff_type[i] == BusType::Slack;
            v_mag[i] = (held && specs[i].has_gen) ? specs[i].v_set_pu : net.buses()[i].v_mag_pu;
            v_ang_rad[i] = net.buses()[i].v_ang_deg * kDegToRad;
        }
    }
    if (!found_slack) {
        eff_type[0] = BusType::Slack;
        slack_idx = 0;
    }

    // Special case: DC Power Flow
    if (options.method == PowerFlowMethod::DC) {
        compute::SparseMatrixBuilder<Real> b_builder(n, n);
        std::vector<Real> p_rhs(n, 0.0);

        for (std::size_t i = 0; i < n; ++i) {
            p_rhs[i] = specs[i].p_gen_pu - specs[i].p_load.at(1.0);
        }

        for (const auto& line : net.lines()) {
            if (!line.in_service || !line.breaker_from_closed[0] || !line.breaker_to_closed[0]) continue;
            auto i_f = net.bus_index(line.bus_from);
            auto i_t = net.bus_index(line.bus_to);
            if (!i_f || !i_t) continue;
            const Real x = (std::abs(line.x1_pu) > 1e-9) ? line.x1_pu : 1e-5;
            const Real b = 1.0 / x;
            b_builder.add(*i_f, *i_f, b);
            b_builder.add(*i_t, *i_t, b);
            b_builder.add(*i_f, *i_t, -b);
            b_builder.add(*i_t, *i_f, -b);
        }

        for (const auto& xfmr : net.transformers_2w()) {
            if (xfmr.joined_buses().size() < 2) continue;
            auto i_p = net.bus_index(xfmr.bus_primary);
            auto i_s = net.bus_index(xfmr.bus_secondary);
            if (!i_p || !i_s) continue;
            const Real x = (std::abs(xfmr.x1_pu) > 1e-9) ? xfmr.x1_pu : 1e-5;
            const Real b = 1.0 / (x * xfmr.tap_primary_pu * xfmr.tap_secondary_pu);
            b_builder.add(*i_p, *i_p, b);
            b_builder.add(*i_s, *i_s, b);
            b_builder.add(*i_p, *i_s, -b);
            b_builder.add(*i_s, *i_p, -b);

            const Real shift_rad = xfmr.phase_shift_deg * kDegToRad;
            p_rhs[*i_p] -= b * shift_rad;
            p_rhs[*i_s] += b * shift_rad;
        }

        for (const auto& x : net.transformers_3w()) {
            const std::array idx{net.bus_index(x.bus_primary), net.bus_index(x.bus_secondary), net.bus_index(x.bus_tertiary)};
            if (!x.in_service || !idx[0] || !idx[1] || !idx[2]) continue;
            // The star point is eliminated from the same matrix as in the AC solution, here without resistance.
            Transformer3W lossless = x;
            for (Complex* z : {&lossless.z1_p_pu, &lossless.z1_s_pu, &lossless.z1_t_pu}) *z = {0.0, z->imag()};
            const auto y = net.compute_xfmr3w_nodal_stamp(lossless, 1, false);
            for (std::size_t a = 0; a < 3; ++a) {
                for (std::size_t b = 0; b < 3; ++b) {
                    if (a == b) continue;
                    const Real susceptance = y[a][b].imag();
                    b_builder.add(*idx[a], *idx[a], susceptance);
                    b_builder.add(*idx[a], *idx[b], -susceptance);
                }
            }
        }

        // Anchor slack bus angle
        auto b_csr = b_builder.build();
        compute::SparseMatrixBuilder<Real> b_anchored(n, n);
        for (std::size_t i = 0; i < n; ++i) {
            if (i == slack_idx) {
                b_anchored.set(i, i, 1.0);
                p_rhs[i] = v_ang_rad[slack_idx];
                continue;
            }
            for (int k = b_csr.row_ptr[i]; k < b_csr.row_ptr[i + 1]; ++k) {
                const auto j = static_cast<std::size_t>(b_csr.col_idx[static_cast<std::size_t>(k)]);
                const Real val = b_csr.values[static_cast<std::size_t>(k)];
                if (j == slack_idx) {
                    p_rhs[i] -= val * v_ang_rad[slack_idx];
                } else {
                    b_anchored.add(i, j, val);
                }
            }
        }

        compute::SparseLUSolver<Real> lu;
        if (lu.factorize(b_anchored.build())) {
            v_ang_rad = lu.solve(p_rhs);
            for (std::size_t i = 0; i < n; ++i) v_mag[i] = 1.0;
            result.converged = true;
            result.iterations = 1;
        }
    } else {
        // AC Power Flow (Newton-Raphson or Fast-Decoupled) with outer ULTC loop
        const int max_outer = options.enable_ultc ? std::max(1, options.max_ultc_outer_loops) : 1;
        std::vector<Real> q_clamped_gen(n, 0.0);
        for (std::size_t i = 0; i < n; ++i) q_clamped_gen[i] = specs[i].q_gen_pu;

        // Which limit a bus is held at: 1 the upper, -1 the lower, 0 none.
        std::vector<int> at_limit(n, 0);
        std::vector<int> returns(n, 0);
        constexpr int kMostReturns = 20;
        bool one_at_a_time = false;
        enum class Limits { Settled, Changed, Unsettled };
        const auto hold = [&](std::size_t i, int limit) {
            at_limit[i] = limit;
            eff_type[i] = BusType::PQ;
            q_clamped_gen[i] = limit > 0 ? specs[i].q_max_pu : specs[i].q_min_pu;
        };
        const auto let_go = [&](std::size_t i) {
            at_limit[i] = 0;
            eff_type[i] = BusType::PV;
            v_mag[i] = specs[i].v_set_pu;
            ++returns[i];
        };
        // With a solution: sources beyond a limit are held there. A source at its upper limit with the voltage above the set point has
        // more than it needs, so it regulates again, and the same the other way around. Sources near each other share the work: if all
        // of them change at once, they can overshoot and come back forever. So after the first return, only the worst one changes.
        const auto check_limits = [&](const std::vector<Real>& q_calc) {
            std::vector<std::pair<Real, std::size_t>> beyond, spare;
            for (std::size_t i = 0; i < n; ++i) {
                if (eff_type[i] == BusType::PV) {
                    const Real q = q_calc[i] + specs[i].q_load.at(v_mag[i]);
                    const Real over = std::max(q - specs[i].q_max_pu, specs[i].q_min_pu - q);
                    if (over > 1e-6) beyond.emplace_back(q > specs[i].q_max_pu ? over : -over, i);
                } else if (at_limit[i] != 0) {
                    const Real extra = (v_mag[i] - specs[i].v_set_pu) * at_limit[i];
                    if (extra > 1e-6) spare.emplace_back(extra, i);
                }
            }
            const auto smaller = [](const auto& a, const auto& b) { return std::abs(a.first) < std::abs(b.first); };
            if (one_at_a_time && beyond.size() > 1) beyond = {*std::max_element(beyond.begin(), beyond.end(), smaller)};
            for (const auto& [over, i] : beyond) hold(i, over > 0.0 ? 1 : -1);
            if (!beyond.empty()) return Limits::Changed;
            if (spare.empty()) return Limits::Settled;
            one_at_a_time = true;
            const std::size_t most = std::max_element(spare.begin(), spare.end(), smaller)->second;
            if (returns[most] >= kMostReturns) return Limits::Unsettled;
            let_go(most);
            return Limits::Changed;
        };
        std::map<int, int> tap_direction; // by transformer: the way it has moved so far

        for (int outer = 0; outer < max_outer; ++outer) {
            result.converged = false;
            const auto ybus = compute::NetworkAdmittanceBuilder::build_powerflow_ybus(net, true);
            std::vector<Real> p_calc(n, 0.0), q_calc(n, 0.0);

            for (int iter = 1; iter <= options.max_iterations; ++iter) {
                result.iterations += 1;
                compute_power_injections(ybus, v_mag, v_ang_rad, p_calc, q_calc);

                // Identify active non-slack angle equations and PQ voltage equations
                std::vector<std::size_t> p_buses;
                std::vector<std::size_t> q_buses;
                std::vector<int> bus_to_p_eq(n, -1);
                std::vector<int> bus_to_q_eq(n, -1);

                for (std::size_t i = 0; i < n; ++i) {
                    if (eff_type[i] == BusType::Slack || eff_type[i] == BusType::Isolated) continue;
                    bus_to_p_eq[i] = static_cast<int>(p_buses.size());
                    p_buses.push_back(i);
                    if (eff_type[i] == BusType::PQ) {
                        bus_to_q_eq[i] = static_cast<int>(q_buses.size());
                        q_buses.push_back(i);
                    }
                }

                const std::size_t np = p_buses.size();
                const std::size_t nq = q_buses.size();
                std::vector<Real> dp(np, 0.0);
                std::vector<Real> dq(nq, 0.0);

                Real max_dp = 0.0;
                Real max_dq = 0.0;

                for (std::size_t idx_p = 0; idx_p < np; ++idx_p) {
                    const std::size_t i = p_buses[idx_p];
                    const Real v = v_mag[i];
                    const Real p_spec = specs[i].p_gen_pu - specs[i].p_load.at(v);
                    dp[idx_p] = p_spec - p_calc[i];
                    max_dp = std::max(max_dp, std::abs(dp[idx_p]));
                }

                for (std::size_t idx_q = 0; idx_q < nq; ++idx_q) {
                    const std::size_t i = q_buses[idx_q];
                    const Real v = v_mag[i];
                    const Real q_gen = (net.buses()[i].type == BusType::PV) ? q_clamped_gen[i] : specs[i].q_gen_pu;
                    const Real q_spec = q_gen - specs[i].q_load.at(v);
                    dq[idx_q] = q_spec - q_calc[i];
                    max_dq = std::max(max_dq, std::abs(dq[idx_q]));
                }

                result.max_p_mismatch_mw = max_dp * s_base;
                result.max_q_mismatch_mvar = max_dq * s_base;

                // Only a solution says which sources are at a limit. Voltages on the way to it can ask for far too many Mvar, and sources
                // that are held at a limit because of them can leave the network without a solution.
                if (std::max(max_dp, max_dq) <= options.tolerance_pu) {
                    const Limits limits = options.enforce_q_limits ? check_limits(q_calc) : Limits::Settled;
                    if (limits == Limits::Changed) {
                        iter = 0; // another network to solve. It ends, because the number of returns is limited
                        continue;
                    }
                    result.converged = limits == Limits::Settled;
                    break;
                }

                if (options.method == PowerFlowMethod::FastDecoupled) {
                    // Fast Decoupled Power Flow: (-B') * dTheta = dP / V  and  (-B'') * dV = dQ / V
                    compute::SparseMatrixBuilder<Real> bp_builder(np, np);
                    for (std::size_t r = 0; r < np; ++r) {
                        const std::size_t i = p_buses[r];
                        for (int k = ybus.row_ptr[i]; k < ybus.row_ptr[i + 1]; ++k) {
                            const auto j = static_cast<std::size_t>(ybus.col_idx[static_cast<std::size_t>(k)]);
                            const int c = bus_to_p_eq[j];
                            if (c >= 0) {
                                bp_builder.add(r, static_cast<std::size_t>(c), -ybus.values[static_cast<std::size_t>(k)].imag());
                            }
                        }
                    }
                    std::vector<Real> rhs_p(np);
                    for (std::size_t r = 0; r < np; ++r) rhs_p[r] = dp[r] / std::max(0.5, v_mag[p_buses[r]]);

                    compute::SparseLUSolver<Real> lu_p;
                    if (lu_p.factorize(bp_builder.build())) {
                        auto d_theta = lu_p.solve(rhs_p);
                        for (std::size_t r = 0; r < np; ++r) {
                            v_ang_rad[p_buses[r]] += std::clamp(d_theta[r], -0.35, 0.35);
                        }
                    }

                    if (nq > 0) {
                        compute_power_injections(ybus, v_mag, v_ang_rad, p_calc, q_calc);
                        compute::SparseMatrixBuilder<Real> bpp_builder(nq, nq);
                        std::vector<Real> rhs_q(nq);
                        for (std::size_t r = 0; r < nq; ++r) {
                            const std::size_t i = q_buses[r];
                            const Real v = v_mag[i];
                            const Real q_gen = (net.buses()[i].type == BusType::PV) ? q_clamped_gen[i] : specs[i].q_gen_pu;
                            const Real q_spec = q_gen - specs[i].q_load.at(v);
                            rhs_q[r] = (q_spec - q_calc[i]) / std::max(0.5, v);

                            for (int k = ybus.row_ptr[i]; k < ybus.row_ptr[i + 1]; ++k) {
                                const auto j = static_cast<std::size_t>(ybus.col_idx[static_cast<std::size_t>(k)]);
                                const int c = bus_to_q_eq[j];
                                if (c >= 0) {
                                    bpp_builder.add(r, static_cast<std::size_t>(c), -ybus.values[static_cast<std::size_t>(k)].imag());
                                }
                            }
                        }
                        compute::SparseLUSolver<Real> lu_q;
                        if (lu_q.factorize(bpp_builder.build())) {
                            auto dv = lu_q.solve(rhs_q);
                            for (std::size_t r = 0; r < nq; ++r) {
                                v_mag[q_buses[r]] = std::clamp(v_mag[q_buses[r]] + std::clamp(dv[r], -0.15, 0.15), 0.4, 1.5);
                            }
                        }
                    }
                    continue;
                }

                // Full Newton-Raphson Jacobian assembly: state dx = [dTheta (np); dV/V (nq)]
                const std::size_t dim = np + nq;
                compute::SparseMatrixBuilder<Real> jac(dim, dim);
                std::vector<Real> rhs(dim, 0.0);
                for (std::size_t r = 0; r < np; ++r) rhs[r] = dp[r];
                for (std::size_t r = 0; r < nq; ++r) rhs[np + r] = dq[r];

                for (std::size_t i = 0; i < n; ++i) {
                    const int rp = bus_to_p_eq[i];
                    const int rq = bus_to_q_eq[i];
                    if (rp < 0 && rq < 0) continue;

                    const Real vi = v_mag[i];
                    const Real ti = v_ang_rad[i];
                    Complex yii{0.0, 0.0};

                    for (int k = ybus.row_ptr[i]; k < ybus.row_ptr[i + 1]; ++k) {
                        const auto j = static_cast<std::size_t>(ybus.col_idx[static_cast<std::size_t>(k)]);
                        const Complex yij = ybus.values[static_cast<std::size_t>(k)];
                        if (i == j) {
                            yii = yij;
                            continue;
                        }

                        const int cp = bus_to_p_eq[j];
                        const int cq = bus_to_q_eq[j];
                        if (cp < 0 && cq < 0) continue;

                        const Real vj = v_mag[j];
                        const Real tj = v_ang_rad[j];
                        const Real dt = ti - tj;
                        const Real s_dt = std::sin(dt);
                        const Real c_dt = std::cos(dt);
                        const Real gij = yij.real();
                        const Real bij = yij.imag();

                        // Off-diagonal Jacobian entries:
                        // H_ij = dP_i / dTheta_j = V_i * V_j * (G_ij * sin(dt) - B_ij * cos(dt))
                        // N_ij = V_j * dP_i / dV_j = V_i * V_j * (G_ij * cos(dt) + B_ij * sin(dt))
                        // M_ij = dQ_i / dTheta_j = -V_i * V_j * (G_ij * cos(dt) + B_ij * sin(dt))
                        // L_ij = V_j * dQ_i / dV_j = V_i * V_j * (G_ij * sin(dt) - B_ij * cos(dt))
                        const Real hij = vi * vj * (gij * s_dt - bij * c_dt);
                        const Real nij = vi * vj * (gij * c_dt + bij * s_dt);

                        if (rp >= 0 && cp >= 0) jac.add(static_cast<std::size_t>(rp), static_cast<std::size_t>(cp), hij);
                        if (rp >= 0 && cq >= 0) jac.add(static_cast<std::size_t>(rp), np + static_cast<std::size_t>(cq), nij);
                        if (rq >= 0 && cp >= 0) jac.add(np + static_cast<std::size_t>(rq), static_cast<std::size_t>(cp), -nij);
                        if (rq >= 0 && cq >= 0) jac.add(np + static_cast<std::size_t>(rq), np + static_cast<std::size_t>(cq), hij);
                    }

                    // Diagonal Jacobian entries (including ZIP load voltage sensitivity):
                    const Real gii = yii.real();
                    const Real bii = yii.imag();
                    const Real hii = -q_calc[i] - vi * vi * bii;
                    const Real nii_net = p_calc[i] + vi * vi * gii;
                    const Real mii = p_calc[i] - vi * vi * gii;
                    const Real lii_net = q_calc[i] - vi * vi * bii;

                    // Load derivative dP_load/dV * V = 2*z*V^2 + i*V
                    const Real dp_load_dv_v = specs[i].p_load.slope_times_v(vi);
                    const Real dq_load_dv_v = specs[i].q_load.slope_times_v(vi);

                    if (rp >= 0) {
                        jac.add(static_cast<std::size_t>(rp), static_cast<std::size_t>(rp), hii);
                        if (rq >= 0) {
                            jac.add(static_cast<std::size_t>(rp), np + static_cast<std::size_t>(rq), nii_net + dp_load_dv_v);
                        }
                    }
                    if (rq >= 0) {
                        if (rp >= 0) {
                            jac.add(np + static_cast<std::size_t>(rq), static_cast<std::size_t>(rp), mii);
                        }
                        jac.add(np + static_cast<std::size_t>(rq), np + static_cast<std::size_t>(rq), lii_net + dq_load_dv_v);
                    }
                }

                compute::SparseLUSolver<Real> lu;
                if (!lu.factorize(jac.build())) {
                    result.converged = false;
                    break;
                }
                const auto dx = lu.solve(rhs);

                for (std::size_t r = 0; r < np; ++r) {
                    v_ang_rad[p_buses[r]] += std::clamp(dx[r], -0.35, 0.35);
                }
                for (std::size_t r = 0; r < nq; ++r) {
                    const std::size_t i = q_buses[r];
                    const Real dv_over_v = std::clamp(dx[np + r], -0.20, 0.20);
                    v_mag[i] = std::clamp(v_mag[i] * (1.0 + dv_over_v), 0.4, 1.5);
                }
            }

            if (!result.converged || !options.enable_ultc || outer + 1 == max_outer) break; // every move needs a solution after it

            // Check ULTC discrete tap adjustments in outer loop
            bool any_tap_changed = false;
            for (auto& xfmr : net.transformers_2w_mut()) {
                if (xfmr.joined_buses().size() < 2 || !xfmr.ultc_enabled) continue;
                const int ctrl_id = (xfmr.controlled_bus != 0) ? xfmr.controlled_bus : xfmr.bus_secondary;
                auto idx_ctrl = net.bus_index(ctrl_id);
                if (!idx_ctrl) continue;

                const Real v_ctrl = v_mag[*idx_ctrl];
                const Real err = v_ctrl - xfmr.v_target_pu;
                if (std::abs(err) > xfmr.v_deadband_pu) {
                    // A higher primary tap lowers the voltage on the secondary side, and raises it on the primary side.
                    const int way = ((err > 0.0) != on_primary_side(net, xfmr, ctrl_id)) ? 1 : -1;
                    // Turning around means that one step is larger than the deadband. It stays at the first tap past it.
                    if (!tap_direction.emplace(xfmr.id, way).second && tap_direction[xfmr.id] != way) continue;
                    const Real step = way * xfmr.tap_step_pu;
                    const Real new_tap = std::clamp(xfmr.tap_primary_pu + step, xfmr.tap_min_pu, xfmr.tap_max_pu);
                    if (std::abs(new_tap - xfmr.tap_primary_pu) > 1e-6) {
                        xfmr.tap_primary_pu = new_tap;
                        any_tap_changed = true;
                        result.ultc_adjustments += 1;
                    }
                }
            }
            if (!any_tap_changed) break;
        }
    }

    // Finalize bus & branch results
    const auto ybus = compute::NetworkAdmittanceBuilder::build_powerflow_ybus(net, true);
    std::vector<Real> p_calc(n, 0.0), q_calc(n, 0.0);
    compute_power_injections(ybus, v_mag, v_ang_rad, p_calc, q_calc);

    result.bus_results.resize(n);
    for (std::size_t i = 0; i < n; ++i) {
        const auto& b = net.buses()[i];
        const Real v = v_mag[i];
        const Real ang_deg = v_ang_rad[i] * kRadToDeg;
        const Real p_load_mw = specs[i].p_load.at(v) * s_base;
        const Real q_load_mvar = specs[i].q_load.at(v) * s_base;

        Real p_gen_mw = specs[i].p_gen_pu * s_base;
        Real q_gen_mvar = specs[i].q_gen_pu * s_base;
        if (eff_type[i] == BusType::Slack) {
            p_gen_mw = p_calc[i] * s_base + p_load_mw;
            q_gen_mvar = q_calc[i] * s_base + q_load_mvar;
        } else if (eff_type[i] == BusType::PV || specs[i].has_gen) {
            q_gen_mvar = q_calc[i] * s_base + q_load_mvar;
        }

        result.bus_results[i] = BusPowerFlowResult{
            b.id,
            b.name,
            eff_type[i],
            v,
            ang_deg,
            v * b.base_kv,
            p_gen_mw,
            q_gen_mvar,
            p_load_mw,
            q_load_mvar,
            (p_gen_mw - p_load_mw) - p_calc[i] * s_base,
            (q_gen_mvar - q_load_mvar) - q_calc[i] * s_base
        };

        result.total_gen_mw += p_gen_mw;
        result.total_gen_mvar += q_gen_mvar;
        result.total_load_mw += p_load_mw;
        result.total_load_mvar += q_load_mvar;

        if (update_network_state) {
            net.buses_mut()[i].v_mag_pu = v;
            net.buses_mut()[i].v_ang_deg = ang_deg;
        }
    }

    // Compute line flows
    for (const auto& line : net.lines()) {
        if (!line.in_service || !line.breaker_from_closed[0] || !line.breaker_to_closed[0]) continue;
        auto i_f = net.bus_index(line.bus_from);
        auto i_t = net.bus_index(line.bus_to);
        if (!i_f || !i_t) continue;

        const Complex vf = phasor_deg(v_mag[*i_f], v_ang_rad[*i_f] * kRadToDeg);
        const Complex vt = phasor_deg(v_mag[*i_t], v_ang_rad[*i_t] * kRadToDeg);

        Complex y_ser{}, y_sh_f{}, y_sh_t{};
        NetworkModel::compute_line_pi_params(line, 1, y_ser, y_sh_f, y_sh_t);

        const Complex i_ft = (vf - vt) * y_ser + vf * y_sh_f;
        const Complex i_tf = (vt - vf) * y_ser + vt * y_sh_t;
        const Complex s_ft = vf * std::conj(i_ft) * s_base;
        const Complex s_tf = vt * std::conj(i_tf) * s_base;
        const Complex s_loss = s_ft + s_tf;

        const Real kv_from = net.buses()[*i_f].base_kv;
        const Real i_amps = std::abs(units::pu_to_amps(i_ft, s_base, kv_from));
        const Real s_mva = std::abs(s_ft);
        const Real loading = (line.rate_a_mva > 0.0) ? (100.0 * std::max(s_mva, std::abs(s_tf)) / line.rate_a_mva) : 0.0;

        result.branch_results.push_back(BranchPowerFlowResult{
            line.id, false, line.name, line.bus_from, line.bus_to,
            s_ft.real(), s_ft.imag(), s_mva,
            s_tf.real(), s_tf.imag(), std::abs(s_tf),
            s_loss.real(), s_loss.imag(), i_amps, loading
        });
        result.total_loss_mw += s_loss.real();
    }

    // Compute 2W transformer flows
    for (const auto& xfmr : net.transformers_2w()) {
        if (!xfmr.in_service) continue;
        auto i_p = net.bus_index(xfmr.bus_primary);
        auto i_s = net.bus_index(xfmr.bus_secondary);
        if (!i_p || !i_s) continue;

        const Complex vp = phasor_deg(v_mag[*i_p], v_ang_rad[*i_p] * kRadToDeg);
        const Complex vs = phasor_deg(v_mag[*i_s], v_ang_rad[*i_s] * kRadToDeg);

        Transformer2W pf_xfmr = xfmr;
        pf_xfmr.conn_primary = WindingConnection::WyeGrounded;
        pf_xfmr.conn_secondary = WindingConnection::WyeGrounded;
        Complex y_pp{}, y_ps{}, y_sp{}, y_ss{};
        net.compute_xfmr2w_nodal_stamp(pf_xfmr, 1, true, y_pp, y_ps, y_sp, y_ss);

        const Complex i_ps = y_pp * vp + y_ps * vs;
        const Complex i_sp = y_sp * vp + y_ss * vs;
        const Complex s_ps = vp * std::conj(i_ps) * s_base;
        const Complex s_sp = vs * std::conj(i_sp) * s_base;
        const Complex s_loss = s_ps + s_sp;

        const Real kv_p = net.buses()[*i_p].base_kv;
        const Real i_amps = std::abs(units::pu_to_amps(i_ps, s_base, kv_p));
        const Real s_mva = std::abs(s_ps);
        const Real loading = (xfmr.rate_a_mva > 0.0) ? (100.0 * std::max(s_mva, std::abs(s_sp)) / xfmr.rate_a_mva) : 0.0;

        result.branch_results.push_back(BranchPowerFlowResult{
            xfmr.id, true, xfmr.name, xfmr.bus_primary, xfmr.bus_secondary,
            s_ps.real(), s_ps.imag(), s_mva,
            s_sp.real(), s_sp.imag(), std::abs(s_sp),
            s_loss.real(), s_loss.imag(), i_amps, loading
        });
        result.total_loss_mw += s_loss.real();
    }

    // Three-winding transformer flows, with the same model as the network matrix
    for (const auto& x : net.transformers_3w()) {
        const std::array idx{net.bus_index(x.bus_primary), net.bus_index(x.bus_secondary), net.bus_index(x.bus_tertiary)};
        if (!x.in_service || !idx[0] || !idx[1] || !idx[2]) continue;
        const auto y = net.compute_xfmr3w_nodal_stamp(x, 1, false);
        std::array<Complex, 3> v{};
        for (std::size_t i = 0; i < 3; ++i) v[i] = phasor_deg(v_mag[*idx[i]], v_ang_rad[*idx[i]] * kRadToDeg);
        Transformer3WPowerFlowResult flow{};
        flow.id = x.id;
        for (std::size_t i = 0; i < 3; ++i) {
            const Complex current = y[i][0] * v[0] + y[i][1] * v[1] + y[i][2] * v[2];
            flow.s_mva[i] = v[i] * std::conj(current) * s_base;
            result.total_loss_mw += flow.s_mva[i].real();
        }
        result.transformer3_results.push_back(flow);
    }

    return result;
}

} // namespace vail::powerflow
