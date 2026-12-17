#include <vail/compute/sparse_solver.hpp>
#include <vail/core/parallel.hpp>
#include <vail/shortcircuit/short_circuit_solver.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <unordered_map>

namespace vail::shortcircuit {

namespace {

int fault_type_to_gpu_code(FaultType ft) noexcept {
    switch (ft) {
        case FaultType::LLLG:
        case FaultType::LLL:    return 0;
        case FaultType::LG_A:   return 1;
        case FaultType::LG_B:   return 2;
        case FaultType::LG_C:   return 3;
        case FaultType::LL_BC:  return 4;
        case FaultType::LL_CA:  return 5;
        case FaultType::LL_AB:  return 6;
        case FaultType::LLG_BC: return 7;
        case FaultType::LLG_CA: return 8;
        case FaultType::LLG_AB: return 9;
        default:                return 0;
    }
}

/// Augment a NetworkModel for a Sliding Fault or Line-End Fault, returning the virtual fault bus ID. Where a line has open
/// conductors, it comes apart there: its second part starts at a bus of its own, with the next number.
int apply_sliding_or_line_end_topology(
    NetworkModel& work_net,
    const FaultSpec& spec,
    int virtual_bus_id) {
    if (spec.location_kind == FaultLocationKind::Bus) {
        return spec.target_bus_id;
    }

    // Locate target line
    std::size_t line_idx = work_net.lines().size();
    for (std::size_t i = 0; i < work_net.lines().size(); ++i) {
        if (work_net.lines()[i].id == spec.target_line_id) {
            line_idx = i;
            break;
        }
    }
    if (line_idx >= work_net.lines().size()) {
        return spec.target_bus_id;
    }

    const TransmissionLine orig_line = work_net.lines()[line_idx];
    const auto& bus_f = work_net.bus_by_id(orig_line.bus_from);
    const auto& bus_t = work_net.bus_by_id(orig_line.bus_to);

    if (spec.location_kind == FaultLocationKind::LineEndTo ||
        spec.location_kind == FaultLocationKind::LineEndFrom) {
        // Line-End Fault: create virtual fault bus at the open terminal end
        Bus vbus{};
        vbus.id = virtual_bus_id;
        vbus.name = orig_line.name + "_LINE_END";
        vbus.base_kv = bus_f.base_kv;
        vbus.type = BusType::PQ;
        vbus.v_mag_pu = (spec.location_kind == FaultLocationKind::LineEndTo) ? bus_f.v_mag_pu : bus_t.v_mag_pu;
        vbus.v_ang_deg = (spec.location_kind == FaultLocationKind::LineEndTo) ? bus_f.v_ang_deg : bus_t.v_ang_deg;
        work_net.add_bus(vbus);

        if (spec.location_kind == FaultLocationKind::LineEndTo) {
            work_net.lines_mut()[line_idx].bus_to = virtual_bus_id;
        } else {
            work_net.lines_mut()[line_idx].bus_from = virtual_bus_id;
        }
        return virtual_bus_id;
    }

    if (spec.location_kind == FaultLocationKind::SlidingLine || spec.location_kind == FaultLocationKind::SeriesLine) {
        const Real alpha = std::clamp(spec.line_location_pct / 100.0, 0.001, 0.999);
        const Real beta = 1.0 - alpha;

        // Interpolate pre-fault voltage phasor along the line
        const Complex vf_pre = bus_f.v_phasor_pu();
        const Complex vt_pre = bus_t.v_phasor_pu();
        const Complex v_mid = vf_pre * beta + vt_pre * alpha;

        Bus vbus{};
        vbus.id = virtual_bus_id;
        vbus.name = orig_line.name + "_SLIDE_" + std::to_string(static_cast<int>(spec.line_location_pct));
        vbus.base_kv = bus_f.base_kv;
        vbus.type = BusType::PQ;
        vbus.v_mag_pu = std::abs(v_mid);
        vbus.v_ang_deg = angle_deg(v_mid);
        work_net.add_bus(vbus);
        const int second_bus_id = spec.location_kind == FaultLocationKind::SeriesLine ? virtual_bus_id + 1 : virtual_bus_id;
        if (second_bus_id != virtual_bus_id) {
            vbus.id = second_bus_id;
            work_net.add_bus(vbus);
        }

        // Segment 1: bus_from -> virtual_bus_id (fraction alpha)
        TransmissionLine seg1 = orig_line;
        seg1.bus_to = virtual_bus_id;
        seg1.breaker_from_closed = orig_line.breaker_from_closed;
        seg1.breaker_to_closed = {true, true, true};
        seg1.r1_pu = orig_line.r1_pu * alpha;
        seg1.x1_pu = orig_line.x1_pu * alpha;
        seg1.b1_pu = orig_line.b1_pu * alpha;
        seg1.r2_pu = orig_line.r2_pu * alpha;
        seg1.x2_pu = orig_line.x2_pu * alpha;
        seg1.b2_pu = orig_line.b2_pu * alpha;
        seg1.r0_pu = orig_line.r0_pu * alpha;
        seg1.x0_pu = orig_line.x0_pu * alpha;
        seg1.b0_pu = orig_line.b0_pu * alpha;
        seg1.length_miles = orig_line.length_miles * alpha;
        work_net.lines_mut()[line_idx] = seg1;

        // Segment 2: virtual_bus_id -> bus_to (fraction beta)
        TransmissionLine seg2 = orig_line;
        seg2.id = virtual_bus_id + 10000;
        seg2.name = orig_line.name + "_SEG2";
        seg2.bus_from = second_bus_id;
        seg2.bus_to = orig_line.bus_to;
        seg2.breaker_from_closed = {true, true, true};
        seg2.breaker_to_closed = orig_line.breaker_to_closed;
        seg2.r1_pu = orig_line.r1_pu * beta;
        seg2.x1_pu = orig_line.x1_pu * beta;
        seg2.b1_pu = orig_line.b1_pu * beta;
        seg2.r2_pu = orig_line.r2_pu * beta;
        seg2.x2_pu = orig_line.x2_pu * beta;
        seg2.b2_pu = orig_line.b2_pu * beta;
        seg2.r0_pu = orig_line.r0_pu * beta;
        seg2.x0_pu = orig_line.x0_pu * beta;
        seg2.b0_pu = orig_line.b0_pu * beta;
        seg2.length_miles = orig_line.length_miles * beta;
        const int seg2_id = work_net.add_line(seg2);

        // Divide each coupling of the line between its two parts, by how much of the coupled section is on each side. Where a
        // section lies matters only here: without a fault in it, a line carries the same current along all of its length.
        const auto share_before = [at = 100.0 * alpha](Real from, Real to) {
            const Real first = std::min(from, to), last = std::max(from, to);
            return last - first < 1e-9 ? (at >= first ? 1.0 : 0.0) : std::clamp((at - first) / (last - first), 0.0, 1.0);
        };
        const std::size_t orig_mut_count = work_net.mutuals().size();
        std::vector<MutualCouplingPair> extra_mutuals;
        for (std::size_t m = 0; m < orig_mut_count; ++m) {
            auto& mut = const_cast<MutualCouplingPair&>(work_net.mutuals()[m]);
            if (mut.line1_id == orig_line.id || mut.line2_id == orig_line.id) {
                MutualCouplingPair mut2 = mut;
                mut2.id = virtual_bus_id + 20000 + static_cast<int>(m);
                if (mut2.line1_id == orig_line.id) mut2.line1_id = seg2_id;
                if (mut2.line2_id == orig_line.id) mut2.line2_id = seg2_id;

                const Real before = mut.line1_id == orig_line.id ? share_before(mut.from_pct_1, mut.to_pct_1) : share_before(mut.from_pct_2, mut.to_pct_2);
                mut.rm0_pu *= before;
                mut.xm0_pu *= before;
                mut2.rm0_pu *= 1.0 - before;
                mut2.xm0_pu *= 1.0 - before;
                extra_mutuals.push_back(mut2);
            }
        }
        for (const auto& em : extra_mutuals) {
            work_net.add_mutual_coupling(em);
        }
        return virtual_bus_id;
    }

    return spec.target_bus_id;
}

/// Which buses are connected to a generator in service.
std::vector<bool> energized_buses(const NetworkModel& net, int exclude_line_id) {
    const std::size_t n = net.buses().size();
    std::vector<std::vector<std::size_t>> joined(n);
    const auto join = [&](int a, int b) {
        const auto i = net.bus_index(a);
        const auto j = net.bus_index(b);
        if (!i || !j) return;
        joined[*i].push_back(*j);
        joined[*j].push_back(*i);
    };
    for (const auto& l : net.lines()) {
        if (l.in_service && l.id != exclude_line_id && l.breaker_from_closed[0] && l.breaker_to_closed[0]) join(l.bus_from, l.bus_to);
    }
    const auto join_all = [&](const auto& transformers) {
        for (const auto& x : transformers) {
            const auto buses = x.joined_buses();
            for (std::size_t i = 1; i < buses.size(); ++i) join(buses[0], buses[i]);
        }
    };
    join_all(net.transformers_2w());
    join_all(net.transformers_3w());
    std::vector<bool> energized(n, false);
    std::vector<std::size_t> pending;
    const auto reach = [&](std::size_t i) {
        if (energized[i]) return;
        energized[i] = true;
        pending.push_back(i);
    };
    for (const auto& g : net.generators()) {
        if (const auto i = net.bus_index(g.bus_id); g.in_service && i) reach(*i);
    }
    while (!pending.empty()) {
        const std::size_t i = pending.back();
        pending.pop_back();
        for (const std::size_t j : joined[i]) reach(j);
    }
    return energized;
}

PhaseABC to_amps(const PhaseABC& pu, Real s_base, Real kv) noexcept {
    return {units::pu_to_amps(pu.a, s_base, kv), units::pu_to_amps(pu.b, s_base, kv), units::pu_to_amps(pu.c, s_base, kv)};
}

Complex fault_impedance_pu(const FaultSpec& spec, Real s_base, Real kv) noexcept {
    return spec.use_physical_ohms ? units::ohms_to_pu(Complex{spec.r_fault_ohms, spec.x_fault_ohms}, s_base, kv)
                                  : spec.z_fault_pu;
}

/// Positive-sequence voltages before the fault. Angles follow the transformer phase shifts, with each island's highest
/// voltage as reference, because the admittance matrices contain those shifts.
std::vector<Complex> pre_fault_voltages(const NetworkModel& net, const ShortCircuitOptions& options) {
    const bool solved = options.pre_fault == PreFaultCondition::PowerFlow;
    const std::size_t n = net.buses().size();
    std::vector<Complex> v(n, Complex{1.0, 0.0});
    if (solved) {
        for (std::size_t i = 0; i < n; ++i) v[i] = net.buses()[i].v_phasor_pu();
    }
    if (!options.include_transformer_phase_shift) return v;

    struct Link { std::size_t to; Real lead; }; // `to` leads this bus by `lead` degrees
    std::vector<std::vector<Link>> links(n);
    const auto join = [&](int a, int b, Real a_leads_b) {
        const auto i = net.bus_index(a);
        const auto j = net.bus_index(b);
        if (!i || !j) return;
        links[*i].push_back({*j, -a_leads_b});
        links[*j].push_back({*i, a_leads_b});
    };
    for (const auto& l : net.lines()) {
        if (l.in_service && l.breaker_from_closed[0] && l.breaker_to_closed[0]) join(l.bus_from, l.bus_to, 0.0);
    }
    for (const auto& x : net.transformers_2w()) {
        if (x.joined_buses().size() < 2) continue;
        // Solved voltages already include a shift entered as a number, but not the one caused by the windings.
        join(x.bus_primary, x.bus_secondary, solved ? NetworkModel::connection_shift_deg(x) : NetworkModel::xfmr2w_shift_deg(x));
    }
    for (const auto& x : net.transformers_3w()) {
        if (!x.in_service) continue;
        struct Side { int bus; bool closed; Real shift; };
        const std::array<Side, 3> sides{{{x.bus_primary, x.breaker_primary_closed, NetworkModel::winding_shift_deg(x.conn_primary)},
                                         {x.bus_secondary, x.breaker_secondary_closed, NetworkModel::winding_shift_deg(x.conn_secondary)},
                                         {x.bus_tertiary, x.breaker_tertiary_closed, NetworkModel::winding_shift_deg(x.conn_tertiary)}}};
        for (std::size_t i = 0; i < 3; ++i) {
            for (std::size_t j = i + 1; j < 3; ++j) if (sides[i].closed && sides[j].closed) join(sides[i].bus, sides[j].bus, sides[i].shift - sides[j].shift);
        }
    }

    std::vector<std::size_t> order(n);
    for (std::size_t i = 0; i < n; ++i) order[i] = i;
    std::stable_sort(order.begin(), order.end(), [&](std::size_t a, std::size_t b) { return net.buses()[a].base_kv > net.buses()[b].base_kv; });
    std::vector<Real> angle(n, 0.0);
    std::vector<bool> seen(n, false);
    for (const std::size_t root : order) {
        if (seen[root]) continue;
        seen[root] = true;
        std::vector<std::size_t> open{root};
        while (!open.empty()) {
            const std::size_t at = open.back();
            open.pop_back();
            for (const Link& l : links[at]) {
                if (seen[l.to]) continue;
                seen[l.to] = true;
                angle[l.to] = angle[at] + l.lead;
                open.push_back(l.to);
            }
        }
    }
    for (std::size_t i = 0; i < n; ++i) v[i] *= phasor_deg(1.0, angle[i]);
    return v;
}

/// Sequence currents into a fault, given the Thevenin voltage and impedance in each sequence. There is a
/// negative-sequence voltage before the fault current flows only when inverters inject negative sequence.
Seq012 solve_fault_currents(FaultType type, Complex e1, Complex e2, Complex z0, Complex z1, Complex z2, Complex zf) noexcept {
    const auto ratio = [](Complex a, Complex b) { return std::abs(b) > 1e-15 ? a / b : Complex{0.0, 0.0}; };
    // Rotate so the odd phase out is the reference.
    Complex rot1{1.0, 0.0};
    Complex rot2{1.0, 0.0};
    switch (type) {
        case FaultType::LG_B: case FaultType::LL_CA: case FaultType::LLG_CA: rot1 = kAlpha2; rot2 = kAlpha; break;
        case FaultType::LG_C: case FaultType::LL_AB: case FaultType::LLG_AB: rot1 = kAlpha; rot2 = kAlpha2; break;
        default: break;
    }
    e1 *= rot1;
    e2 *= rot2;
    Seq012 i{};
    switch (type) {
        case FaultType::LG_A: case FaultType::LG_B: case FaultType::LG_C:
            i.v0 = i.v1 = i.v2 = ratio(e1 + e2, z0 + z1 + z2 + 3.0 * zf);
            break;
        case FaultType::LL_BC: case FaultType::LL_CA: case FaultType::LL_AB:
            i.v1 = ratio(e1 - e2, z1 + z2 + zf);
            i.v2 = -i.v1;
            break;
        case FaultType::LLG_BC: case FaultType::LLG_CA: case FaultType::LLG_AB: {
            const Complex zg = z0 + 3.0 * zf;
            const Complex v = ratio(e1 * z2 * zg + e2 * z1 * zg, z2 * zg + z1 * zg + z1 * z2); // common to V1 and V2
            i.v1 = ratio(e1 - v, z1);
            i.v2 = ratio(e2 - v, z2);
            i.v0 = -i.v1 - i.v2;
            break;
        }
        default:
            i.v1 = ratio(e1, z1 + zf);
            i.v2 = ratio(e2, z2 + zf);
            break;
    }
    i.v1 *= rot2;
    i.v2 *= rot1;
    return i;
}

/// Currents through a line with open conductors, given the voltage that would be across the opening with all of them open, and
/// the impedance of the network around it, in each sequence.
Seq012 solve_open_phase_currents(FaultType type, Complex e1, Complex e2, Complex z0, Complex z1, Complex z2) noexcept {
    Complex rot1{1.0, 0.0}, rot2{1.0, 0.0}; // so that the odd phase out is the reference
    if (type == FaultType::Open1Phase_B || type == FaultType::Open2Phase_CA) rot1 = kAlpha2, rot2 = kAlpha;
    if (type == FaultType::Open1Phase_C || type == FaultType::Open2Phase_AB) rot1 = kAlpha, rot2 = kAlpha2;
    e1 *= rot1;
    e2 *= rot2;
    Seq012 i{};
    if (type >= FaultType::Open2Phase_BC) {
        // Nothing in two phases: the same current in every sequence. No voltage across the third.
        const Complex z = z0 + z1 + z2;
        if (std::abs(z) > 1e-15) i.v0 = i.v1 = i.v2 = (e1 + e2) / z;
    } else {
        // Voltage across one phase only: the same in every sequence. No current in that phase.
        const Complex across = (e1 * z0 * z2 + e2 * z0 * z1) / (z0 * z1 + z1 * z2 + z2 * z0);
        i.v0 = -across / z0;
        i.v1 = (e1 - across) / z1;
        i.v2 = (e2 - across) / z2;
    }
    i.v1 *= rot2;
    i.v2 *= rot1;
    return i;
}

/// Populate branch fault current contributions for all lines (including zero-sequence mutual coupling) and 2W transformers.
void compute_branch_contributions(
    const NetworkModel& net,
    std::vector<BusFaultState> bus_states,
    const ShortCircuitOptions& options,
    int exclude_line_id,
    FaultResult& res) {
    const bool include_phase_shifts = options.include_transformer_phase_shift;
    auto& out_branches = res.branch_contributions;
    out_branches.clear();
    const Real s_base = net.base_mva();

    // With a flat profile no current flows before the fault, so only the change in voltage drives current.
    const std::vector<BusFaultState> actual = bus_states;
    if (options.pre_fault == PreFaultCondition::FlatStart) {
        for (auto& b : bus_states) b.v_012_pu.v1 -= b.v1_pre_pu;
    }

    // Pre-collect active lines for zero-sequence mutual branch current calculation
    std::vector<const TransmissionLine*> active_lines;
    std::unordered_map<int, std::size_t> line_to_active_idx;
    for (const auto& line : net.lines()) {
        if (!line.in_service || line.id == exclude_line_id) continue;
        if (!line.breaker_from_closed[0] || !line.breaker_to_closed[0]) continue;
        line_to_active_idx[line.id] = active_lines.size();
        active_lines.push_back(&line);
    }

    const std::size_t m = active_lines.size();
    std::vector<Complex> i0_series_line(m, Complex{0.0, 0.0});

    if (m > 0) {
        // Solve Z0_branch * I0_series = dV0_line for the exact mutually-coupled zero-sequence series currents
        compute::SparseMatrixBuilder<Complex> z0_builder(m, m);
        std::vector<Complex> dv0(m, Complex{0.0, 0.0});
        for (std::size_t idx = 0; idx < m; ++idx) {
            Complex y_ser{}, y_sh_f{}, y_sh_t{};
            NetworkModel::compute_line_pi_params(*active_lines[idx], 0, y_ser, y_sh_f, y_sh_t);
            z0_builder.add(idx, idx, Complex{1.0, 0.0} / y_ser);
            const auto i_f = net.bus_index(active_lines[idx]->bus_from);
            const auto i_t = net.bus_index(active_lines[idx]->bus_to);
            if (i_f && i_t) dv0[idx] = bus_states[*i_f].v_012_pu.v0 - bus_states[*i_t].v_012_pu.v0;
        }
        for (const auto& mut : net.mutuals()) {
            const auto it1 = line_to_active_idx.find(mut.line1_id);
            const auto it2 = line_to_active_idx.find(mut.line2_id);
            if (it1 == line_to_active_idx.end() || it2 == line_to_active_idx.end() || it1->second == it2->second) continue;
            z0_builder.add(it1->second, it2->second, mut.zm0_pu());
            z0_builder.add(it2->second, it1->second, mut.zm0_pu());
        }
        compute::SparseLUSolver<Complex> lu0;
        if (lu0.factorize(z0_builder.build())) {
            i0_series_line = lu0.solve(dv0);
        }
    }

    // 1. Transmission Lines
    for (std::size_t idx = 0; idx < m; ++idx) {
        const auto& line = *active_lines[idx];
        auto i_f = net.bus_index(line.bus_from);
        auto i_t = net.bus_index(line.bus_to);
        if (!i_f || !i_t) continue;

        const auto& bf = bus_states[*i_f];
        const auto& bt = bus_states[*i_t];

        Complex y1_ser{}, y1_sh_f{}, y1_sh_t{};
        Complex y2_ser{}, y2_sh_f{}, y2_sh_t{};
        Complex y0_ser{}, y0_sh_f{}, y0_sh_t{};
        NetworkModel::compute_line_pi_params(line, 1, y1_ser, y1_sh_f, y1_sh_t);
        NetworkModel::compute_line_pi_params(line, 2, y2_ser, y2_sh_f, y2_sh_t);
        NetworkModel::compute_line_pi_params(line, 0, y0_ser, y0_sh_f, y0_sh_t);

        BranchFaultContribution br{};
        br.branch_id = line.id;
        br.is_transformer = false;
        br.name = line.name;
        br.bus_from = line.bus_from;
        br.bus_to = line.bus_to;

        br.i_from_012_pu.v1 = (bf.v_012_pu.v1 - bt.v_012_pu.v1) * y1_ser + bf.v_012_pu.v1 * y1_sh_f;
        br.i_from_012_pu.v2 = (bf.v_012_pu.v2 - bt.v_012_pu.v2) * y2_ser + bf.v_012_pu.v2 * y2_sh_f;
        br.i_from_012_pu.v0 = i0_series_line[idx] + bf.v_012_pu.v0 * y0_sh_f;

        br.i_to_012_pu.v1 = (bt.v_012_pu.v1 - bf.v_012_pu.v1) * y1_ser + bt.v_012_pu.v1 * y1_sh_t;
        br.i_to_012_pu.v2 = (bt.v_012_pu.v2 - bf.v_012_pu.v2) * y2_ser + bt.v_012_pu.v2 * y2_sh_t;
        br.i_to_012_pu.v0 = -i0_series_line[idx] + bt.v_012_pu.v0 * y0_sh_t;

        br.i_from_abc_pu = br.i_from_012_pu.to_abc();
        br.i_to_abc_pu = br.i_to_012_pu.to_abc();

        br.i_from_abc_amps = {
            units::pu_to_amps(br.i_from_abc_pu.a, s_base, bf.base_kv),
            units::pu_to_amps(br.i_from_abc_pu.b, s_base, bf.base_kv),
            units::pu_to_amps(br.i_from_abc_pu.c, s_base, bf.base_kv)
        };
        br.i_to_abc_amps = {
            units::pu_to_amps(br.i_to_abc_pu.a, s_base, bt.base_kv),
            units::pu_to_amps(br.i_to_abc_pu.b, s_base, bt.base_kv),
            units::pu_to_amps(br.i_to_abc_pu.c, s_base, bt.base_kv)
        };

        if (std::abs(br.i_from_012_pu.v1) > 1e-12) {
            br.z1_apparent_from_pu = actual[*i_f].v_012_pu.v1 / br.i_from_012_pu.v1;
        }
        out_branches.push_back(std::move(br));
    }

    // 2. Two-Winding Transformers
    for (const auto& xfmr : net.transformers_2w()) {
        if (!xfmr.in_service) continue;
        auto i_p = net.bus_index(xfmr.bus_primary);
        auto i_s = net.bus_index(xfmr.bus_secondary);
        if (!i_p || !i_s) continue;

        const auto& bp = bus_states[*i_p];
        const auto& bs = bus_states[*i_s];

        Complex y1_pp{}, y1_ps{}, y1_sp{}, y1_ss{};
        Complex y2_pp{}, y2_ps{}, y2_sp{}, y2_ss{};
        Complex y0_pp{}, y0_ps{}, y0_sp{}, y0_ss{};
        net.compute_xfmr2w_nodal_stamp(xfmr, 1, include_phase_shifts, y1_pp, y1_ps, y1_sp, y1_ss);
        net.compute_xfmr2w_nodal_stamp(xfmr, 2, include_phase_shifts, y2_pp, y2_ps, y2_sp, y2_ss);
        net.compute_xfmr2w_nodal_stamp(xfmr, 0, include_phase_shifts, y0_pp, y0_ps, y0_sp, y0_ss);

        BranchFaultContribution br{};
        br.branch_id = xfmr.id;
        br.is_transformer = true;
        br.name = xfmr.name;
        br.bus_from = xfmr.bus_primary;
        br.bus_to = xfmr.bus_secondary;

        br.i_from_012_pu.v1 = y1_pp * bp.v_012_pu.v1 + y1_ps * bs.v_012_pu.v1;
        br.i_from_012_pu.v2 = y2_pp * bp.v_012_pu.v2 + y2_ps * bs.v_012_pu.v2;
        br.i_from_012_pu.v0 = y0_pp * bp.v_012_pu.v0 + y0_ps * bs.v_012_pu.v0;

        br.i_to_012_pu.v1 = y1_sp * bp.v_012_pu.v1 + y1_ss * bs.v_012_pu.v1;
        br.i_to_012_pu.v2 = y2_sp * bp.v_012_pu.v2 + y2_ss * bs.v_012_pu.v2;
        br.i_to_012_pu.v0 = y0_sp * bp.v_012_pu.v0 + y0_ss * bs.v_012_pu.v0;

        br.i_from_abc_pu = br.i_from_012_pu.to_abc();
        br.i_to_abc_pu = br.i_to_012_pu.to_abc();

        br.i_from_abc_amps = {
            units::pu_to_amps(br.i_from_abc_pu.a, s_base, bp.base_kv),
            units::pu_to_amps(br.i_from_abc_pu.b, s_base, bp.base_kv),
            units::pu_to_amps(br.i_from_abc_pu.c, s_base, bp.base_kv)
        };
        br.i_to_abc_amps = {
            units::pu_to_amps(br.i_to_abc_pu.a, s_base, bs.base_kv),
            units::pu_to_amps(br.i_to_abc_pu.b, s_base, bs.base_kv),
            units::pu_to_amps(br.i_to_abc_pu.c, s_base, bs.base_kv)
        };

        if (std::abs(br.i_from_012_pu.v1) > 1e-12) {
            br.z1_apparent_from_pu = actual[*i_p].v_012_pu.v1 / br.i_from_012_pu.v1;
        }
        out_branches.push_back(std::move(br));
    }

    // 3. Three-Winding Transformers
    res.transformer3_contributions.clear();
    for (const auto& x : net.transformers_3w()) {
        const std::array idx{net.bus_index(x.bus_primary), net.bus_index(x.bus_secondary), net.bus_index(x.bus_tertiary)};
        if (!x.in_service || !idx[0] || !idx[1] || !idx[2]) continue;
        const auto y0 = net.compute_xfmr3w_nodal_stamp(x, 0, include_phase_shifts);
        const auto y1 = net.compute_xfmr3w_nodal_stamp(x, 1, include_phase_shifts);
        const auto y2 = net.compute_xfmr3w_nodal_stamp(x, 2, include_phase_shifts);
        Transformer3WContribution c{};
        c.id = x.id;
        for (std::size_t i = 0; i < 3; ++i) {
            for (std::size_t j = 0; j < 3; ++j) {
                const Seq012& v = bus_states[*idx[j]].v_012_pu;
                c.i_012_pu[i].v0 += y0[i][j] * v.v0;
                c.i_012_pu[i].v1 += y1[i][j] * v.v1;
                c.i_012_pu[i].v2 += y2[i][j] * v.v2;
            }
            c.i_abc_amps[i] = to_amps(c.i_012_pu[i].to_abc(), s_base, bus_states[*idx[i]].base_kv);
        }
        res.transformer3_contributions.push_back(c);
    }

    // 4. Grounding banks
    res.bank_contributions.clear();
    for (const auto& bank : net.grounding_banks()) {
        const auto idx = net.bus_index(bank.bus_id);
        if (!bank.in_service || !idx) continue;
        const Complex z = bank.z0_fault_pu();
        GroundingBankContribution c{};
        c.id = bank.id;
        c.i_012_pu.v0 = bus_states[*idx].v_012_pu.v0 / (std::abs(z) < 1e-12 ? Complex{0.0, 1e-6} : z);
        c.i_abc_amps = to_amps(c.i_012_pu.to_abc(), s_base, bus_states[*idx].base_kv);
        res.bank_contributions.push_back(c);
    }

    // 5. Generators
    res.source_contributions.clear();
    if (options.pre_fault != PreFaultCondition::FlatStart) return;
    for (const auto& g : net.generators()) {
        const auto idx = net.bus_index(g.bus_id);
        if (!g.in_service || !idx) continue;
        const auto current = [](Complex v, Complex z) { return -v / (std::abs(z) < 1e-12 ? Complex{0.0, 1e-6} : z); };
        const BusFaultState& b = bus_states[*idx];
        SourceContribution c{};
        c.id = g.id;
        c.bus_id = g.bus_id;
        c.i_012_pu = {g.grounded ? current(b.v_012_pu.v0, g.z0_fault_pu()) : Complex{},
                      current(b.v_012_pu.v1, g.z1_fault_pu()), current(b.v_012_pu.v2, g.z2_fault_pu())};
        c.i_abc_amps = to_amps(c.i_012_pu.to_abc(), s_base, b.base_kv);
        res.source_contributions.push_back(c);
    }
}

} // namespace

BranchEndCurrents branch_end_currents(const FaultResult& fault, const BranchFaultContribution& branch) {
    BranchEndCurrents ends{branch.i_from_012_pu, branch.i_to_012_pu};
    if (branch.is_transformer || fault.spec.target_line_id != branch.branch_id) return ends;
    switch (fault.spec.location_kind) {
        case FaultLocationKind::LineEndFrom: ends.from.reset(); break;
        case FaultLocationKind::LineEndTo: ends.to.reset(); break;
        default: break;
    }
    return ends;
}

namespace {

struct InverterCurrents {
    Real active{0.0};   // positive sequence, in phase with the voltage
    Real reactive{0.0}; // positive sequence, lagging by 90 degrees
    Real negative{0.0}; // negative sequence, leading its own voltage by 90 degrees
};

/// Keep every phase within the limit. The controls give up the less important current first: active current with reactive
/// priority, and otherwise reactive current of both sequences together.
InverterCurrents limited(InverterCurrents want, Complex v1_unit, Complex v2_unit, Real limit, bool reactive_first) {
    const auto highest = [&](const InverterCurrents& c) {
        const PhaseABC i = Seq012{{0.0, 0.0}, Complex{c.active, -c.reactive} * v1_unit, Complex{0.0, c.negative} * v2_unit}.to_abc();
        return std::max({std::abs(i.a), std::abs(i.b), std::abs(i.c)});
    };
    const auto with = [&](Real active_share, Real reactive_share) {
        return InverterCurrents{want.active * active_share, want.reactive * reactive_share, want.negative * reactive_share};
    };
    // The current grows with each share, so halving finds the largest one that fits.
    const auto largest = [&](const auto& make) {
        if (highest(make(1.0)) <= limit) return Real{1.0};
        Real low = 0.0, high = 1.0;
        for (int i = 0; i < 50; ++i) {
            const Real middle = 0.5 * (low + high);
            (highest(make(middle)) <= limit ? low : high) = middle;
        }
        return low;
    };
    if (reactive_first) {
        const Real reactive = largest([&](Real s) { return with(0.0, s); });
        return with(largest([&](Real s) { return with(s, reactive); }), reactive);
    }
    const Real active = largest([&](Real s) { return with(s, 0.0); });
    return with(active, largest([&](Real s) { return with(active, s); }));
}

/// Below this part of the voltage before the fault, the grid gives an inverter less and less of an angle to follow.
constexpr Real kGridToFollow = 0.10;

} // namespace

FaultResult ShortCircuitSolver::simulate_fault(
    const NetworkModel& net,
    const FaultSpec& spec,
    const ShortCircuitOptions& options) {
    FaultResult res{};
    res.spec = spec;
    res.phase_shifts_included = options.include_transformer_phase_shift;
    if (net.buses().empty()) return res;

    // Open conductors change the current that a line carried before, so the model includes the loads that it fed.
    const bool series = is_open_phase(spec.fault_type);
    if (series != (spec.location_kind == FaultLocationKind::SeriesLine)) return res;
    NetworkModel work_net = net;
    if (series) {
        for (auto& load : work_net.loads_mut()) load.include_in_short_circuit = true;
    }
    const int fault_bus_id = apply_sliding_or_line_end_topology(work_net, spec, 990001);
    auto fault_idx_opt = work_net.bus_index(fault_bus_id);
    if (!fault_idx_opt) return res;

    const std::size_t f_idx = *fault_idx_opt;
    const std::size_t n = work_net.buses().size();
    const auto far_idx = series ? work_net.bus_index(fault_bus_id + 1) : std::nullopt; // the other side of the opening
    if (series && !far_idx) return res;
    const Real s_base = work_net.base_mva();
    const Real fault_kv = work_net.buses()[f_idx].base_kv;

    const Complex zf_pu = fault_impedance_pu(spec, s_base, fault_kv);

    const auto y1 = compute::NetworkAdmittanceBuilder::build_shortcircuit_ybus(
        work_net, 1, options.include_transformer_phase_shift, spec.outage_line_id);
    const auto y2 = compute::NetworkAdmittanceBuilder::build_shortcircuit_ybus(
        work_net, 2, options.include_transformer_phase_shift, spec.outage_line_id);
    const auto y0 = compute::NetworkAdmittanceBuilder::build_shortcircuit_ybus(
        work_net, 0, options.include_transformer_phase_shift, spec.outage_line_id);

    compute::SparseLUSolver<Complex> lu1, lu2, lu0;
    if (!lu1.factorize(y1) || !lu2.factorize(y2) || !lu0.factorize(y0)) {
        return res;
    }

    // Extract column f_idx of Z1, Z2, Z0
    std::vector<Complex> e_f(n, Complex{0.0, 0.0});
    e_f[f_idx] = {1.0, 0.0};
    if (series) e_f[*far_idx] = {-1.0, 0.0}; // what leaves the network at one side of the opening comes back at the other
    const auto at_fault = [&](const std::vector<Complex>& v) { return series ? v[f_idx] - v[*far_idx] : v[f_idx]; };
    const std::vector<Complex> z1_col_f = lu1.solve(e_f);
    const std::vector<Complex> z2_col_f = lu2.solve(e_f);
    const std::vector<Complex> z0_col_f = lu0.solve(e_f);

    const Complex z1_th = at_fault(z1_col_f);
    const Complex z2_th = at_fault(z2_col_f);
    const Complex z0_th = at_fault(z0_col_f);

    // Establish pre-fault positive-sequence bus voltages
    std::vector<Complex> v1_pre = pre_fault_voltages(series ? net : work_net, options);
    Complex i1_before{}; // through the conductors that open
    if (series) {
        const auto at = std::find_if(work_net.lines().begin(), work_net.lines().end(), [&spec](const auto& l) { return l.id == spec.target_line_id; });
        const auto& near = *at;
        const auto rest = std::find_if(work_net.lines().begin(), work_net.lines().end(), [&](const auto& l) { return l.bus_from == fault_bus_id + 1; });
        Complex y_near{}, y_near_from{}, y_near_to{}, y_rest{}, y_rest_from{}, y_rest_to{};
        NetworkModel::compute_line_pi_params(near, 1, y_near, y_near_from, y_near_to);
        NetworkModel::compute_line_pi_params(*rest, 1, y_rest, y_rest_from, y_rest_to);
        const Complex v_from = v1_pre[*work_net.bus_index(near.bus_from)], v_to = v1_pre[*work_net.bus_index(rest->bus_to)];
        const bool from_closed = near.breaker_from_closed[0], to_closed = rest->breaker_to_closed[0], carries = near.in_service && from_closed && to_closed;
        const Complex v_there = carries         ? (v_from * y_near + v_to * y_rest) / (y_near + y_rest + y_near_to + y_rest_from)
                                : from_closed ? v_from
                                              : v_to;
        if (carries) i1_before = (v_from - v_there) * y_near - v_there * y_near_to;
        v1_pre.resize(n, v_there);
    }

    // Iterative loop if IEEE 2800 Inverter-Based Resources (IBRs) are active
    const bool has_ibrs = options.include_ibr_contributions && !work_net.ibrs().empty();
    // Inverters follow the voltage of the grid. Cut off from every generator, they have none to follow and shut down.
    const std::vector<bool> energized = has_ibrs ? energized_buses(series ? net : work_net, spec.outage_line_id) : std::vector<bool>{};
    const int max_iters = has_ibrs ? std::max(1, options.max_ibr_iterations) : 1;

    std::vector<Complex> dv1_ibr(n, Complex{0.0, 0.0});
    std::vector<Complex> dv2_ibr(n, Complex{0.0, 0.0});

    Seq012 i_fault{};
    std::vector<SourceContribution> ibr_currents;
    std::vector<Complex> v1_post(n), v2_post(n), v0_post(n);
    std::vector<Complex> v1_grid; // without any inverter current
    Real damping = 1.0, last_diff = 0.0;

    for (int iter = 0; iter < max_iters; ++iter) {
        // With all three conductors open, the current of before drives a voltage across the opening.
        i_fault = series ? solve_open_phase_currents(spec.fault_type, i1_before * z1_th + at_fault(dv1_ibr), at_fault(dv2_ibr), z0_th, z1_th, z2_th)
                         : solve_fault_currents(spec.fault_type, v1_pre[f_idx] + dv1_ibr[f_idx], dv2_ibr[f_idx], z0_th, z1_th, z2_th, zf_pu);
        for (std::size_t i = 0; i < n; ++i) {
            v1_post[i] = v1_pre[i] + dv1_ibr[i] - z1_col_f[i] * (i_fault.v1 - i1_before);
            v2_post[i] = dv2_ibr[i] - z2_col_f[i] * i_fault.v2;
            v0_post[i] = -z0_col_f[i] * i_fault.v0;
        }

        if (!has_ibrs) break;
        if (iter == 0) v1_grid = v1_post;

        // Evaluate IEEE 2800 voltage-dependent fault current injections for each IBR
        std::vector<Complex> i1_ibr_inj(n, Complex{0.0, 0.0});
        std::vector<Complex> i2_ibr_inj(n, Complex{0.0, 0.0});
        std::vector<SourceContribution> next_currents;

        for (const auto& ibr : work_net.ibrs()) {
            if (!ibr.in_service) continue;
            auto b_idx = work_net.bus_index(ibr.bus_id);
            if (!b_idx || !energized[*b_idx]) continue;

            const Complex v1_term = v1_post[*b_idx];
            const Complex v2_term = v2_post[*b_idx];
            const Real v1_mag = std::abs(v1_term);
            const Real v2_mag = std::abs(v2_term);
            // The controls follow the angle of the voltage. If the fault takes away the voltage of the grid, then all that is left
            // comes from the inverter's own current, and it would follow itself around forever. Controls hold their angle then.
            const Complex before_unit = v1_pre[*b_idx] / std::max(1e-9, std::abs(v1_pre[*b_idx]));
            // An inverter set to follow the voltage in any case may find no angle that fits, and the currents do not settle then.
            const Real hold = ibr.low_voltage_mode == LowVoltageMode::FollowVoltage ? 0.0 : std::clamp(1.0 - std::abs(v1_grid[*b_idx]) / kGridToFollow, 0.0, 1.0);
            const Complex followed = (v1_mag > 1e-6 ? v1_term / v1_mag : before_unit) * (1.0 - hold) + before_unit * hold;
            const Complex v1_unit = std::abs(followed) > 1e-6 ? followed / std::abs(followed) : before_unit;
            const Complex v2_unit = (v2_mag > 1e-6) ? (v2_term / v2_mag) : Complex{1.0, 0.0};

            const Real mva_scale = ibr.mva_rating / s_base;
            // The voltage without any inverter decides, so that they do not start and stop each other.
            const bool ceased = ibr.low_voltage_mode == LowVoltageMode::Cease && std::abs(v1_grid[*b_idx]) < ibr.cease_below_pu;
            const Real i_max_sys = ceased ? 0.0 : ibr.i_max_pu * mva_scale;

            // Incremental reactive current boost during voltage sag (< 0.90 pu)
            const Real iq1_wanted = std::clamp(ibr.k_v1 * std::max(0.0, 0.90 - v1_mag), 0.0, ibr.i_max_pu) * mva_scale;
            const Real iq2_wanted = ibr.inject_negative_sequence
                ? (std::clamp(ibr.k_v2 * v2_mag, 0.0, 0.5 * ibr.i_max_pu) * mva_scale)
                : 0.0;

            Real ip1_wanted = 0.0;
            Complex already_flowing{0.0, 0.0};
            if (options.pre_fault == PreFaultCondition::PowerFlow) {
                ip1_wanted = (ibr.p_mw / s_base) / std::max(0.5, v1_mag);
                // The solved voltages already include its normal output, so only the change is injected.
                const Complex v_before = v1_pre[*b_idx];
                const Real before_mag = std::max(0.5, std::abs(v_before));
                already_flowing = (ibr.p_mw / s_base) / before_mag * (v_before / before_mag);
            }

            // I1 = (Ip1 - j*Iq1) aligned with terminal positive-sequence voltage phasor
            const auto c12 = limited({ip1_wanted, iq1_wanted, iq2_wanted}, v1_unit, v2_unit, i_max_sys, ibr.reactive_priority);
            const Complex i1 = Complex{c12.active, -c12.reactive} * v1_unit;
            // Negative sequence reactive current opposes V2
            const Complex i2 = Complex{0.0, c12.negative} * v2_unit;
            i1_ibr_inj[*b_idx] += i1 - already_flowing;
            i2_ibr_inj[*b_idx] += i2;

            SourceContribution c{};
            c.id = ibr.id;
            c.is_inverter = true;
            c.bus_id = ibr.bus_id;
            c.i_012_pu = {{0.0, 0.0}, i1, i2};
            c.i_abc_amps = to_amps(c.i_012_pu.to_abc(), s_base, work_net.buses()[*b_idx].base_kv);
            next_currents.push_back(c);
        }

        const auto next_dv1 = lu1.solve(i1_ibr_inj);
        const auto next_dv2 = lu2.solve(i2_ibr_inj);

        Real max_diff = 0.0;
        for (std::size_t i = 0; i < n; ++i) {
            max_diff = std::max({max_diff, std::abs(next_dv1[i] - dv1_ibr[i]), std::abs(next_dv2[i] - dv2_ibr[i])});
        }
        // The voltages above belong to the previous injection, so stop before replacing it.
        res.inverters_settled = max_diff < 1e-9;
        if (iter + 1 == max_iters || (iter > 0 && res.inverters_settled)) break;
        // In a weak network, a full step can overshoot by more than it corrects. Smaller steps get there.
        if (iter > 1 && max_diff > 0.9 * last_diff) damping = std::max(0.05, 0.5 * damping);
        last_diff = max_diff;
        for (std::size_t i = 0; i < n; ++i) {
            dv1_ibr[i] += damping * (next_dv1[i] - dv1_ibr[i]);
            dv2_ibr[i] += damping * (next_dv2[i] - dv2_ibr[i]);
        }
        ibr_currents = std::move(next_currents);
    }

    res.success = true;
    res.effective_fault_bus_id = fault_bus_id;
    res.fault_base_kv = fault_kv;
    res.z0_thevenin_pu = z0_th;
    res.z1_thevenin_pu = z1_th;
    res.z2_thevenin_pu = z2_th;
    res.xr_ratio = (std::abs(z1_th.real()) > 1e-9) ? std::abs(z1_th.imag() / z1_th.real()) : 999.0;

    res.i_fault_012_pu = i_fault;
    res.i_fault_abc_pu = i_fault.to_abc();
    res.i_fault_abc_amps = to_amps(res.i_fault_abc_pu, s_base, fault_kv);
    res.max_phase_fault_amps = std::max({
        std::abs(res.i_fault_abc_amps.a),
        std::abs(res.i_fault_abc_amps.b),
        std::abs(res.i_fault_abc_amps.c)
    });

    res.v_fault_012_pu = {v0_post[f_idx], v1_post[f_idx], v2_post[f_idx]};
    res.v_fault_abc_pu = res.v_fault_012_pu.to_abc();

    // Populate bus states
    res.bus_states.resize(n);
    for (std::size_t i = 0; i < n; ++i) {
        const auto& b = work_net.buses()[i];
        BusFaultState bs{};
        bs.bus_id = b.id;
        bs.bus_name = b.name;
        bs.base_kv = b.base_kv;
        bs.v_012_pu = {v0_post[i], v1_post[i], v2_post[i]};
        bs.v1_pre_pu = v1_pre[i];
        bs.v_abc_pu = bs.v_012_pu.to_abc();
        bs.v_abc_kv_ln = {
            units::pu_to_kv_ln(bs.v_abc_pu.a, b.base_kv),
            units::pu_to_kv_ln(bs.v_abc_pu.b, b.base_kv),
            units::pu_to_kv_ln(bs.v_abc_pu.c, b.base_kv)
        };
        res.bus_states[i] = std::move(bs);
    }

    // Populate branch fault current contributions
    compute_branch_contributions(
        work_net, res.bus_states, options, spec.outage_line_id, res);
    if (options.pre_fault == PreFaultCondition::FlatStart) {
        res.source_contributions.insert(res.source_contributions.end(), ibr_currents.begin(), ibr_currents.end());
    }

    // For a fault along target_line_id, unify seg1 (from-side) and seg2 (to-side) terminal contributions
    // under the original branch_id so relays on either terminal of target_line_id read their true terminal currents!
    if (spec.location_kind == FaultLocationKind::SlidingLine || series) {
        const int seg1_id = spec.target_line_id;
        const int seg2_id = fault_bus_id + 10000;
        BranchFaultContribution* br1_ptr = nullptr;
        BranchFaultContribution* br2_ptr = nullptr;
        for (auto& br : res.branch_contributions) {
            if (!br.is_transformer && br.branch_id == seg1_id) br1_ptr = &br;
            if (!br.is_transformer && br.branch_id == seg2_id) br2_ptr = &br;
        }
        if (br1_ptr && br2_ptr) {
            br1_ptr->bus_to = br2_ptr->bus_to;
            br1_ptr->i_to_012_pu = br2_ptr->i_to_012_pu;
            br1_ptr->i_to_abc_pu = br2_ptr->i_to_abc_pu;
            br1_ptr->i_to_abc_amps = br2_ptr->i_to_abc_amps;
        } else if (!br1_ptr && br2_ptr) {
            // Segment 1 (from-side) breaker is open, Segment 2 (to-side) breaker is closed
            for (const auto& orig_l : net.lines()) {
                if (orig_l.id == seg1_id) {
                    BranchFaultContribution unified{};
                    unified.branch_id = seg1_id;
                    unified.is_transformer = false;
                    unified.name = orig_l.name;
                    unified.bus_from = orig_l.bus_from;
                    unified.bus_to = br2_ptr->bus_to;
                    unified.i_to_012_pu = br2_ptr->i_to_012_pu;
                    unified.i_to_abc_pu = br2_ptr->i_to_abc_pu;
                    unified.i_to_abc_amps = br2_ptr->i_to_abc_amps;
                    res.branch_contributions.push_back(unified);
                    break;
                }
            }
        } else if (br1_ptr && !br2_ptr) {
            // Segment 2 (to-side) breaker is open, Segment 1 (from-side) breaker is closed
            for (const auto& orig_l : net.lines()) {
                if (orig_l.id == seg1_id) {
                    br1_ptr->bus_to = orig_l.bus_to;
                    br1_ptr->i_to_012_pu = {};
                    br1_ptr->i_to_abc_pu = {};
                    br1_ptr->i_to_abc_amps = {};
                    break;
                }
            }
        }
    }

    return res;
}

FaultResult ShortCircuitSolver::simulate_simultaneous_faults(
    const NetworkModel& net,
    const std::vector<FaultSpec>& specs,
    const ShortCircuitOptions& options) {
    if (specs.empty()) return FaultResult{};
    if (specs.size() == 1) return simulate_fault(net, specs[0], options);
    if (std::any_of(specs.begin(), specs.end(), [](const auto& s) { return is_open_phase(s.fault_type) || s.location_kind == FaultLocationKind::SeriesLine; })) {
        return FaultResult{}; // only faults between the phases and ground can be combined
    }

    NetworkModel work_net = net;
    const std::size_t m = specs.size();
    std::vector<int> fault_bus_ids(m);
    for (std::size_t k = 0; k < m; ++k) {
        fault_bus_ids[k] = apply_sliding_or_line_end_topology(work_net, specs[k], 990001 + static_cast<int>(k * 10));
    }

    const std::size_t n = work_net.buses().size();
    const auto y1 = compute::NetworkAdmittanceBuilder::build_shortcircuit_ybus(work_net, 1, options.include_transformer_phase_shift);
    const auto y2 = compute::NetworkAdmittanceBuilder::build_shortcircuit_ybus(work_net, 2, options.include_transformer_phase_shift);
    const auto y0 = compute::NetworkAdmittanceBuilder::build_shortcircuit_ybus(work_net, 0, options.include_transformer_phase_shift);

    compute::SparseLUSolver<Complex> lu1, lu2, lu0;
    if (!lu1.factorize(y1) || !lu2.factorize(y2) || !lu0.factorize(y0)) {
        return FaultResult{};
    }

    std::vector<std::size_t> port_bus_indices(m);
    for (std::size_t k = 0; k < m; ++k) {
        auto idx = work_net.bus_index(fault_bus_ids[k]);
        if (!idx) return FaultResult{};
        port_bus_indices[k] = *idx;
    }

    const auto z1_cols = lu1.solve_unit_columns(port_bus_indices);
    const auto z2_cols = lu2.solve_unit_columns(port_bus_indices);
    const auto z0_cols = lu0.solve_unit_columns(port_bus_indices);

    const auto v1_pre = pre_fault_voltages(work_net, options);

    // Build 3m x 3m Phase-Domain (ABC) Multi-Port Thevenin + Fault Impedance System
    // For each port k, we solve in Phase ABC coordinates: V_abc_pre = (Z_abc_port + Z_fault_abc) * I_abc_fault
    // with open-phase penalty impedance (1e8 pu) on unfaulted phases!
    const std::size_t dim3 = 3 * m;
    compute::SparseMatrixBuilder<Complex> sys_builder(dim3, dim3);
    std::vector<Complex> rhs(dim3, Complex{0.0, 0.0});

    for (std::size_t p = 0; p < m; ++p) {
        const std::size_t bus_p = port_bus_indices[p];
        const PhaseABC v_abc_pre = Seq012{{0.0, 0.0}, v1_pre[bus_p], {0.0, 0.0}}.to_abc();

        rhs[3 * p + 0] = v_abc_pre.a;
        rhs[3 * p + 1] = v_abc_pre.b;
        rhs[3 * p + 2] = v_abc_pre.c;

        for (std::size_t q = 0; q < m; ++q) {
            const Matrix3x3 z012_pq = Matrix3x3::diagonal(
                z0_cols[q][bus_p], z1_cols[q][bus_p], z2_cols[q][bus_p]);
            const Matrix3x3 zabc_pq = seq_to_phase_matrix(z012_pq);
            for (std::size_t r = 0; r < 3; ++r) {
                for (std::size_t c = 0; c < 3; ++c) {
                    sys_builder.add(3 * p + r, 3 * q + c, zabc_pq(r, c));
                }
            }
        }

        // Stamp the fault itself on the diagonal 3x3 block of port p: which phases it joins, and through what.
        const FaultType ft = specs[p].fault_type;
        const Complex zf = fault_impedance_pu(specs[p], work_net.base_mva(), work_net.buses()[bus_p].base_kv);
        constexpr Real kOpenZ = 1e8;
        const auto joined = [ft](FaultType ab, FaultType bc, FaultType ca) -> std::array<bool, 3> {
            return {ft == ab || ft == ca, ft == ab || ft == bc, ft == bc || ft == ca};
        };
        const bool one = ft == FaultType::LG_A || ft == FaultType::LG_B || ft == FaultType::LG_C;
        const bool two = ft == FaultType::LL_AB || ft == FaultType::LL_BC || ft == FaultType::LL_CA;
        const bool two_ground = ft == FaultType::LLG_AB || ft == FaultType::LLG_BC || ft == FaultType::LLG_CA;
        std::array<bool, 3> in{true, true, true};
        if (one) in = {ft == FaultType::LG_A, ft == FaultType::LG_B, ft == FaultType::LG_C};
        if (two) in = joined(FaultType::LL_AB, FaultType::LL_BC, FaultType::LL_CA);
        if (two_ground) in = joined(FaultType::LLG_AB, FaultType::LLG_BC, FaultType::LLG_CA);
        for (std::size_t r = 0; r < 3; ++r) {
            if (!in[r]) {
                sys_builder.add(3 * p + r, 3 * p + r, kOpenZ);
                continue;
            }
            if (!two && !two_ground) sys_builder.add(3 * p + r, 3 * p + r, zf);
            if (two) sys_builder.add(3 * p + r, 3 * p + r, 0.5 * zf);
            for (std::size_t c = 0; c < 3; ++c) {
                // Current returning through a shared path: the ground impedance, or no path at all.
                if (in[c] && two_ground) sys_builder.add(3 * p + r, 3 * p + c, zf);
                if (in[c] && two) sys_builder.add(3 * p + r, 3 * p + c, kOpenZ);
            }
        }
    }

    compute::SparseLUSolver<Complex> port_lu;
    if (!port_lu.factorize(sys_builder.build())) return FaultResult{};
    const auto i_abc_vec = port_lu.solve(rhs);

    std::vector<Seq012> port_i012(m);
    for (std::size_t p = 0; p < m; ++p) {
        PhaseABC i_abc{i_abc_vec[3 * p + 0], i_abc_vec[3 * p + 1], i_abc_vec[3 * p + 2]};
        port_i012[p] = i_abc.to_012();
    }

    // Superimpose all M port sequence fault currents across all buses
    FaultResult res{};
    res.success = true;
    res.spec = specs[0];
    res.phase_shifts_included = options.include_transformer_phase_shift;
    res.effective_fault_bus_id = fault_bus_ids[0];
    const std::size_t f0 = port_bus_indices[0];
    res.fault_base_kv = work_net.buses()[f0].base_kv;
    res.z0_thevenin_pu = z0_cols[0][f0];
    res.z1_thevenin_pu = z1_cols[0][f0];
    res.z2_thevenin_pu = z2_cols[0][f0];
    res.i_fault_012_pu = port_i012[0];
    res.i_fault_abc_pu = port_i012[0].to_abc();
    res.i_fault_abc_amps = {
        units::pu_to_amps(res.i_fault_abc_pu.a, work_net.base_mva(), res.fault_base_kv),
        units::pu_to_amps(res.i_fault_abc_pu.b, work_net.base_mva(), res.fault_base_kv),
        units::pu_to_amps(res.i_fault_abc_pu.c, work_net.base_mva(), res.fault_base_kv)
    };
    res.max_phase_fault_amps = std::max({
        std::abs(res.i_fault_abc_amps.a),
        std::abs(res.i_fault_abc_amps.b),
        std::abs(res.i_fault_abc_amps.c)
    });

    res.bus_states.resize(n);
    for (std::size_t i = 0; i < n; ++i) {
        const auto& b = work_net.buses()[i];
        Complex v1 = v1_pre[i];
        Complex v2{0.0, 0.0};
        Complex v0{0.0, 0.0};
        for (std::size_t p = 0; p < m; ++p) {
            v1 -= z1_cols[p][i] * port_i012[p].v1;
            v2 -= z2_cols[p][i] * port_i012[p].v2;
            v0 -= z0_cols[p][i] * port_i012[p].v0;
        }
        BusFaultState bs{};
        bs.bus_id = b.id;
        bs.bus_name = b.name;
        bs.base_kv = b.base_kv;
        bs.v_012_pu = {v0, v1, v2};
        bs.v1_pre_pu = v1_pre[i];
        bs.v_abc_pu = bs.v_012_pu.to_abc();
        bs.v_abc_kv_ln = {
            units::pu_to_kv_ln(bs.v_abc_pu.a, b.base_kv),
            units::pu_to_kv_ln(bs.v_abc_pu.b, b.base_kv),
            units::pu_to_kv_ln(bs.v_abc_pu.c, b.base_kv)
        };
        res.bus_states[i] = std::move(bs);
    }

    res.v_fault_012_pu = res.bus_states[f0].v_012_pu;
    res.v_fault_abc_pu = res.bus_states[f0].v_abc_pu;

    compute_branch_contributions(
        work_net, res.bus_states, options, -1, res);
    return res;
}

std::vector<FaultSweepSummaryItem> ShortCircuitSolver::run_fault_sweep(
    const NetworkModel& net,
    const std::vector<FaultSpec>& sweep_specs,
    const ShortCircuitOptions& options,
    const compute::GpuComputeBackend* gpu_backend) {
    const std::size_t num_specs = sweep_specs.size();
    std::vector<FaultSweepSummaryItem> results(num_specs);
    if (num_specs == 0 || net.buses().empty()) return results;

    const auto solve_alone = [&](std::size_t k) {
        const auto full = simulate_fault(net, sweep_specs[k], options);
        auto& r = results[k];
        r.spec = sweep_specs[k];
        r.fault_bus_id = full.effective_fault_bus_id;
        r.base_kv = full.fault_base_kv;
        r.z0_th_pu = full.z0_thevenin_pu;
        r.z1_th_pu = full.z1_thevenin_pu;
        r.z2_th_pu = full.z2_thevenin_pu;
        r.i_fault_012_pu = full.i_fault_012_pu;
        r.i_fault_abc_pu = full.i_fault_abc_pu;
        r.i_fault_abc_amps = full.i_fault_abc_amps;
        r.v_fault_abc_pu = full.v_fault_abc_pu;
        r.max_fault_amps = full.max_phase_fault_amps;
    };

    // The current of an inverter depends on its voltage during the fault, so no impedance stands for it, and each fault needs the
    // iterations of the full solver.
    const bool inverters = options.include_ibr_contributions &&
        std::any_of(net.ibrs().begin(), net.ibrs().end(), [](const auto& ibr) { return ibr.in_service; });
    if (inverters) {
        in_parallel(num_specs, solve_alone);
        return results;
    }

    const std::size_t n = net.buses().size();
    const Real s_base = net.base_mva();

    // Pre-factorize base network Y1, Y2, Y0 and extract driving-point & transfer impedances for all buses
    const auto y1 = compute::NetworkAdmittanceBuilder::build_shortcircuit_ybus(net, 1, options.include_transformer_phase_shift);
    const auto y2 = compute::NetworkAdmittanceBuilder::build_shortcircuit_ybus(net, 2, options.include_transformer_phase_shift);
    const auto y0 = compute::NetworkAdmittanceBuilder::build_shortcircuit_ybus(net, 0, options.include_transformer_phase_shift);

    compute::SparseLUSolver<Complex> lu1, lu2, lu0;
    if (!lu1.factorize(y1) || !lu2.factorize(y2) || !lu0.factorize(y0)) {
        return results;
    }

    std::vector<std::size_t> all_bus_indices(n);
    for (std::size_t i = 0; i < n; ++i) all_bus_indices[i] = i;

    const auto z1_cols = lu1.solve_unit_columns(all_bus_indices);
    const auto z2_cols = lu2.solve_unit_columns(all_bus_indices);
    const auto z0_cols = lu0.solve_unit_columns(all_bus_indices);

    // Build GPU tasks for all bus & sliding faults (using exact analytical sliding Thevenin impedance formula!)
    std::vector<compute::BatchedFaultTask> gpu_tasks;
    std::vector<std::size_t> gpu_spec_map;
    gpu_tasks.reserve(num_specs);
    gpu_spec_map.reserve(num_specs);

    std::vector<std::size_t> one_by_one; // which the impedances of the whole network do not cover
    for (std::size_t k = 0; k < num_specs; ++k) {
        const auto& sp = sweep_specs[k];
        results[k].spec = sp;

        if (sp.outage_line_id >= 0 ||
            sp.location_kind == FaultLocationKind::LineEndFrom ||
            sp.location_kind == FaultLocationKind::LineEndTo ||
            sp.location_kind == FaultLocationKind::SeriesLine) {
            // These change the network
            one_by_one.push_back(k);
            continue;
        }

        if (sp.location_kind == FaultLocationKind::Bus) {
            auto idx = net.bus_index(sp.target_bus_id);
            if (!idx) continue;
            const std::size_t b = *idx;
            const Real kv = net.buses()[b].base_kv;
            const Complex zf = sp.use_physical_ohms
                ? units::ohms_to_pu({sp.r_fault_ohms, sp.x_fault_ohms}, s_base, kv)
                : sp.z_fault_pu;

            compute::BatchedFaultTask t{};
            t.fault_bus_idx = static_cast<int>(b);
            t.fault_type_code = fault_type_to_gpu_code(sp.fault_type);
            t.v_pre_pu = (options.pre_fault == PreFaultCondition::PowerFlow)
                ? net.buses()[b].v_phasor_pu() : Complex{1.0, 0.0};
            t.z0_th_pu = z0_cols[b][b];
            t.z1_th_pu = z1_cols[b][b];
            t.z2_th_pu = z2_cols[b][b];
            t.z_fault_pu = zf;

            results[k].fault_bus_id = sp.target_bus_id;
            results[k].base_kv = kv;
            gpu_tasks.push_back(t);
            gpu_spec_map.push_back(k);
        } else if (sp.location_kind == FaultLocationKind::SlidingLine) {
            // Exact analytical sliding fault Thevenin impedance along uncoupled line (i, j) at fraction alpha:
            // Check if line has mutual coupling; if so, use full topology solver
            bool has_mut = false;
            for (const auto& mut : net.mutuals()) {
                if (mut.line1_id == sp.target_line_id || mut.line2_id == sp.target_line_id) {
                    has_mut = true;
                    break;
                }
            }
            const TransmissionLine* line_ptr = nullptr;
            for (const auto& l : net.lines()) {
                if (l.id == sp.target_line_id) { line_ptr = &l; break; }
            }
            if (!line_ptr || has_mut) {
                if (line_ptr) one_by_one.push_back(k);
                continue;
            }

            auto idx_i = net.bus_index(line_ptr->bus_from);
            auto idx_j = net.bus_index(line_ptr->bus_to);
            if (!idx_i || !idx_j) continue;
            const std::size_t bi = *idx_i;
            const std::size_t bj = *idx_j;

            const Real alpha = std::clamp(sp.line_location_pct / 100.0, 0.001, 0.999);
            const Real beta = 1.0 - alpha;

            // Exact sliding driving-point impedance formula along branch Z_L between buses i and j:
            // Z_th(alpha) = beta^2 * Z_ii + 2*alpha*beta * Z_ij + alpha^2 * Z_jj + alpha*beta * Z_L
            // combined with midpoint pi-segment charging susceptance j*B/2
            const auto calc_sliding_z = [alpha, beta](Complex z_ii, Complex z_ij, Complex z_jj, Complex z_line, Real b_line) {
                const Complex z_ser = (beta * beta) * z_ii + (2.0 * alpha * beta) * z_ij + (alpha * alpha) * z_jj + (alpha * beta) * z_line;
                if (std::abs(b_line) < 1e-12 || std::abs(z_ser) < 1e-12) return z_ser;
                const Complex y_mid_shunt{0.0, 0.5 * alpha * beta * b_line};
                return Complex{1.0, 0.0} / ((Complex{1.0, 0.0} / z_ser) + y_mid_shunt);
            };

            const Real kv = net.buses()[bi].base_kv;
            const Complex zf = sp.use_physical_ohms
                ? units::ohms_to_pu({sp.r_fault_ohms, sp.x_fault_ohms}, s_base, kv)
                : sp.z_fault_pu;

            const Complex vi_pre = (options.pre_fault == PreFaultCondition::PowerFlow)
                ? net.buses()[bi].v_phasor_pu() : Complex{1.0, 0.0};
            const Complex vj_pre = (options.pre_fault == PreFaultCondition::PowerFlow)
                ? net.buses()[bj].v_phasor_pu() : Complex{1.0, 0.0};

            compute::BatchedFaultTask t{};
            t.fault_bus_idx = static_cast<int>(bi);
            t.fault_type_code = fault_type_to_gpu_code(sp.fault_type);
            t.v_pre_pu = beta * vi_pre + alpha * vj_pre;
            t.z0_th_pu = calc_sliding_z(z0_cols[bi][bi], z0_cols[bj][bi], z0_cols[bj][bj], line_ptr->z0_pu(), line_ptr->b0_pu);
            t.z1_th_pu = calc_sliding_z(z1_cols[bi][bi], z1_cols[bj][bi], z1_cols[bj][bj], line_ptr->z1_pu(), line_ptr->b1_pu);
            t.z2_th_pu = calc_sliding_z(z2_cols[bi][bi], z2_cols[bj][bi], z2_cols[bj][bj], line_ptr->z2_pu(),
                                        (line_ptr->b2_pu == 0.0) ? line_ptr->b1_pu : line_ptr->b2_pu);
            t.z_fault_pu = zf;

            results[k].fault_bus_id = line_ptr->bus_from;
            results[k].base_kv = kv;
            gpu_tasks.push_back(t);
            gpu_spec_map.push_back(k);
        }
    }

    in_parallel(one_by_one.size(), [&](std::size_t i) { solve_alone(one_by_one[i]); });

    if (!gpu_tasks.empty()) {
        std::unique_ptr<compute::GpuComputeBackend> local_backend;
        const compute::GpuComputeBackend* backend = gpu_backend;
        if (!backend) {
            local_backend = std::make_unique<compute::GpuComputeBackend>();
            backend = local_backend.get();
        }

        const auto gpu_outs = backend->execute_batched_faults(gpu_tasks, options.prefer_gpu);
        for (std::size_t idx = 0; idx < gpu_tasks.size(); ++idx) {
            const std::size_t k = gpu_spec_map[idx];
            const auto& t = gpu_tasks[idx];
            const auto& o = gpu_outs[idx];
            const Real kv = results[k].base_kv;

            results[k].z0_th_pu = t.z0_th_pu;
            results[k].z1_th_pu = t.z1_th_pu;
            results[k].z2_th_pu = t.z2_th_pu;
            results[k].i_fault_012_pu = o.i_fault_012_pu;
            results[k].i_fault_abc_pu = o.i_fault_abc_pu;
            results[k].i_fault_abc_amps = {
                units::pu_to_amps(o.i_fault_abc_pu.a, s_base, kv),
                units::pu_to_amps(o.i_fault_abc_pu.b, s_base, kv),
                units::pu_to_amps(o.i_fault_abc_pu.c, s_base, kv)
            };
            results[k].v_fault_abc_pu = o.v_bus_abc_pu;
            results[k].max_fault_amps = std::max({
                std::abs(results[k].i_fault_abc_amps.a),
                std::abs(results[k].i_fault_abc_amps.b),
                std::abs(results[k].i_fault_abc_amps.c)
            });
        }
    }

    return results;
}

} // namespace vail::shortcircuit
