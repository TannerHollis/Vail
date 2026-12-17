#include <vail/protection/damage.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <exception>
#include <numbers>

namespace vail::protection {

namespace {

// Points every category shares: multiple of the rated current, seconds.
constexpr std::array<CurvePoint, 6> kThermal{{{2.0, 1800.0}, {3.0, 300.0}, {4.75, 60.0}, {6.3, 30.0}, {11.3, 10.0}, {25.0, 2.0}}};
constexpr Real kThermalI2t = 1250.0; // beyond the last point
constexpr Real kSystemCountsMva = 5.0; // above this, the system limits the largest current too

/// Straight between points on log-log axes.
Real between(const CurvePoint& a, const CurvePoint& b, Real amps) {
    return a.seconds * std::pow(amps / a.amps, std::log(b.seconds / a.seconds) / std::log(b.amps / a.amps));
}

Real thermal_sec(Real multiple) {
    for (std::size_t i = 1; i < kThermal.size(); ++i) {
        if (multiple <= kThermal[i].amps) return between(kThermal[i - 1], kThermal[i], multiple);
    }
    return kThermalI2t / (multiple * multiple);
}

template <class T>
const T* find_id(const std::vector<T>& items, int id) {
    const auto it = std::find_if(items.begin(), items.end(), [id](const T& t) { return t.id == id; });
    return it == items.end() ? nullptr : &*it;
}

bool is_delta(WindingConnection c) { return c == WindingConnection::DeltaLagging || c == WindingConnection::DeltaLeading; }

} // namespace

std::vector<CurvePoint> transformer_damage(Real self_cooled_mva, Real impedance_pu, bool frequent_faults, std::optional<Real> largest) {
    if (!(self_cooled_mva >= 0.015) || !(impedance_pu > 0.0)) return {};
    Real most = 1.0 / impedance_pu;
    // A system too weak to reach the curve at all leaves the transformer's own limit.
    if (largest && self_cooled_mva > kSystemCountsMva && *largest > kThermal.front().amps) most = std::min(most, *largest);
    if (most <= kThermal.front().amps) return {};

    // Mechanical damage counts from this share of the largest current. Category I has no such part, and category IV always.
    Real mechanical_from = most;
    if (self_cooled_mva > 30.0 || (self_cooled_mva > kSystemCountsMva && frequent_faults)) mechanical_from = 0.5 * most;
    else if (self_cooled_mva > 0.5 && frequent_faults) mechanical_from = 0.7 * most;

    std::vector<CurvePoint> points;
    for (const auto& p : kThermal) {
        if (p.amps < mechanical_from) points.push_back(p);
    }
    if (mechanical_from >= most) {
        points.push_back({most, thermal_sec(most)});
        return points;
    }
    const auto mechanical_sec = [most](Real multiple) { return 2.0 * most * most / (multiple * multiple); }; // 2 s at the largest current
    if (mechanical_from > kThermal.front().amps) points.push_back({mechanical_from, thermal_sec(mechanical_from)});
    // A very low impedance can leave the thermal limit the lower one. Both are straight beyond the last thermal point.
    const Real start = std::max(mechanical_from, kThermal.front().amps);
    points.push_back({start, std::min(mechanical_sec(start), thermal_sec(start))});
    for (const auto& p : kThermal) {
        if (p.amps > start && p.amps < most) points.push_back({p.amps, std::min(mechanical_sec(p.amps), p.seconds)});
    }
    points.push_back({most, std::min(2.0, thermal_sec(most))});
    return points;
}

std::vector<CurvePoint> conductor_damage(ConductorMetal metal, Real kcmil, int per_phase, Real start_c, Real limit_c) {
    const bool copper = metal == ConductorMetal::Copper;
    const Real zero_c = copper ? 234.0 : 228.0; // the resistance would be zero this far below 0 C
    if (!(kcmil > 0.0) || per_phase < 1 || !(limit_c > start_c) || !(start_c > -zero_c)) return {};
    const Real i2t = (copper ? 0.0297 : 0.0125) * std::log10((limit_c + zero_c) / (start_c + zero_c));
    const Real one_second = kcmil * 1000.0 * per_phase * std::sqrt(i2t);
    return {{one_second / std::sqrt(10.0), 10.0}, {one_second * 10.0, 0.01}};
}

std::optional<Real> through_fault_amps(const NetworkModel& net, int transformer_id) {
    const auto* x = find_id(net.transformers_2w(), transformer_id);
    if (!x || !x->in_service) return std::nullopt;
    Real most = 0.0;
    for (const int bus : {x->bus_primary, x->bus_secondary}) {
        try {
            const auto fault = shortcircuit::ShortCircuitSolver::simulate_fault(net, shortcircuit::FaultSpec::bus_fault(bus, shortcircuit::FaultType::LLLG));
            if (fault.success) most = std::max(most, branch_fault_amps(net, fault, {Kind::Transformer2W, transformer_id}).value_or(0.0));
        } catch (const std::exception&) {
            // Data is missing elsewhere in the study, which Model Check reports.
        }
    }
    return most > 0.0 && std::isfinite(most) ? std::optional(most) : std::nullopt;
}

std::optional<DamageCurve> damage_curve(const NetworkModel& net, Ref branch, bool with_system) {
    if (branch.kind != Kind::Line && branch.kind != Kind::Transformer2W) return std::nullopt; // no rating is stored
    DamageCurve out;
    if (branch.kind == Kind::Transformer2W) {
        const auto* x = find_id(net.transformers_2w(), branch.id);
        const Bus* bus = x ? find_id(net.buses(), x->bus_primary) : nullptr;
        if (!bus || !(bus->base_kv > 0.0)) return std::nullopt;
        const Real impedance = std::abs(Complex{x->r1_pu, x->x1_pu}) * x->self_cooled_mva / net.base_mva();
        const Real rated = x->self_cooled_mva * 1000.0 / (std::numbers::sqrt3 * bus->base_kv);
        std::optional<Real> largest;
        if (with_system && x->self_cooled_mva > kSystemCountsMva) {
            if (const auto amps = through_fault_amps(net, branch.id)) largest = *amps / rated;
        }
        out.points = transformer_damage(x->self_cooled_mva, impedance, x->frequent_faults, largest);
        out.base_kv = bus->base_kv;
        for (auto& p : out.points) p.amps *= rated;
        if ((is_delta(x->conn_primary) && x->conn_secondary == WindingConnection::WyeGrounded) ||
            (is_delta(x->conn_secondary) && x->conn_primary == WindingConnection::WyeGrounded)) {
            out.ground_shift = 1.0 / std::numbers::sqrt3;
        }
    } else {
        const auto* line = find_id(net.lines(), branch.id);
        const Bus* bus = line ? find_id(net.buses(), line->bus_from) : nullptr;
        if (!bus) return std::nullopt;
        out.points = conductor_damage(line->conductor_metal, line->conductor_kcmil, line->conductors_per_phase, line->conductor_start_c, line->conductor_limit_c);
        out.base_kv = bus->base_kv;
    }
    if (out.points.empty()) return std::nullopt;
    return out;
}

std::optional<Real> damage_time_sec(const DamageCurve& curve, Real amps) {
    const auto& p = curve.points;
    if (p.empty() || amps < p.front().amps) return std::nullopt;
    for (std::size_t i = 1; i < p.size(); ++i) {
        if (amps < p[i].amps) return between(p[i - 1], p[i], amps);
    }
    const Real ratio = p.back().amps / amps;
    return p.back().seconds * ratio * ratio;
}

std::optional<Real> branch_fault_amps(const NetworkModel& net, const shortcircuit::FaultResult& fault, Ref branch) {
    if (branch.kind != Kind::Line && branch.kind != Kind::Transformer2W) return std::nullopt;
    const int bus_id = [&] {
        if (branch.kind == Kind::Transformer2W) {
            const auto* x = find_id(net.transformers_2w(), branch.id);
            return x ? x->bus_primary : 0;
        }
        const auto* line = find_id(net.lines(), branch.id);
        return line ? line->bus_from : 0;
    }();
    const Bus* bus = find_id(net.buses(), bus_id);
    if (!bus || !(bus->base_kv > 0.0)) return std::nullopt;
    for (const auto& b : fault.branch_contributions) {
        if (b.branch_id != branch.id || b.is_transformer != (branch.kind == Kind::Transformer2W)) continue;
        const auto ends = shortcircuit::branch_end_currents(fault, b);
        Real most = 0.0;
        for (const auto& end : {ends.from, ends.to}) {
            if (!end) continue;
            const PhaseABC i = end->to_abc();
            most = std::max({most, std::abs(i.a), std::abs(i.b), std::abs(i.c)});
        }
        return most * net.base_mva() * 1000.0 / (std::numbers::sqrt3 * bus->base_kv);
    }
    return std::nullopt;
}

} // namespace vail::protection
