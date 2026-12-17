#include <vail/protection/coordination.hpp>

#include <algorithm>
#include <cmath>
#include <iterator>
#include <set>

namespace vail::protection {

namespace {

constexpr Real kFirstMultiple = 1.001; // just above pickup, where a curve starts
constexpr Real kTopSeconds = 1e6;      // far above any chart

template <class T>
const T* find_id(const std::vector<T>& items, int id) {
    const auto it = std::find_if(items.begin(), items.end(), [id](const T& t) { return t.id == id; });
    return it == items.end() ? nullptr : &*it;
}

/// Keep the part of a convex outline where inside(z) is not negative. `inside` must be linear.
template <class F>
std::vector<Complex> clip(const std::vector<Complex>& outline, F inside) {
    std::vector<Complex> kept;
    for (std::size_t i = 0; i < outline.size(); ++i) {
        const Complex a = outline[i];
        const Complex b = outline[(i + 1) % outline.size()];
        const Real at_a = inside(a);
        const Real at_b = inside(b);
        if (at_a >= 0.0) kept.push_back(a);
        if ((at_a > 0.0 && at_b < 0.0) || (at_a < 0.0 && at_b > 0.0)) kept.push_back(a + (b - a) * (at_a / (at_a - at_b)));
    }
    return kept;
}

} // namespace

namespace {

struct Winding {
    int bus;
    WindingConnection connection;
};

/// Ends of a line count as windings without a neutral.
std::vector<Winding> windings_of(const NetworkModel& net, Ref branch) {
    constexpr auto kNone = WindingConnection::WyeUngrounded;
    switch (branch.kind) {
        case Kind::Line:
            if (const auto* l = find_id(net.lines(), branch.id)) return {{l->bus_from, kNone}, {l->bus_to, kNone}};
            break;
        case Kind::Transformer2W:
            if (const auto* x = find_id(net.transformers_2w(), branch.id)) return {{x->bus_primary, x->conn_primary}, {x->bus_secondary, x->conn_secondary}};
            break;
        case Kind::Transformer3W:
            if (const auto* x = find_id(net.transformers_3w(), branch.id)) {
                return {{x->bus_primary, x->conn_primary}, {x->bus_secondary, x->conn_secondary}, {x->bus_tertiary, x->conn_tertiary}};
            }
            break;
        case Kind::GroundingBank:
            if (const auto* g = find_id(net.grounding_banks(), branch.id)) return {{g->bus_id, WindingConnection::WyeGrounded}};
            break;
        default: break;
    }
    return {};
}

std::vector<std::size_t> windings_on(const std::vector<Winding>& all, End neutral) {
    const std::size_t at = index_of(neutral);
    if (!is_neutral(neutral) || at >= all.size()) return {};
    if (all[at].connection == WindingConnection::WyeGrounded) return {at};
    if (all[at].connection != WindingConnection::Auto) return {};
    std::vector<std::size_t> shared;
    for (std::size_t i = 0; i < all.size(); ++i) {
        if (all[i].connection == WindingConnection::Auto) shared.push_back(i);
    }
    return shared.front() == at ? shared : std::vector<std::size_t>{}; // it goes by the name of the first of them
}

} // namespace

std::optional<Terminal> terminal_of(const NetworkModel& net, Ref branch, End end) {
    const auto all = windings_of(net, branch);
    const std::size_t at = index_of(end);
    if (at >= all.size() || (branch.kind == Kind::GroundingBank && !is_neutral(end)) || (branch.kind == Kind::Line && is_neutral(end))) return std::nullopt;
    Terminal t{all[at].bus, all[at].bus, {}};
    if (is_neutral(end)) {
        for (const std::size_t i : windings_on(all, end)) t.looks_at.push_back(all[i].bus);
        if (t.looks_at.empty()) t.looks_at.push_back(t.bus);
    } else {
        for (std::size_t i = 1; i < all.size(); ++i) t.looks_at.push_back(all[(at + i) % all.size()].bus);
        t.remote_bus = t.looks_at.front();
    }
    return t;
}

std::optional<Terminal> terminal_of(const NetworkModel& net, const RelayGroup& relay) { return terminal_of(net, relay.branch, relay.end); }

std::vector<std::size_t> windings_on(const NetworkModel& net, Ref branch, End neutral) { return windings_on(windings_of(net, branch), neutral); }

std::vector<End> ends_of(const NetworkModel& net, Ref branch) {
    const auto all = windings_of(net, branch);
    std::vector<End> out;
    for (std::size_t i = 0; i < all.size() && branch.kind != Kind::GroundingBank; ++i) out.push_back(static_cast<End>(i));
    for (const End neutral : {End::FirstNeutral, End::SecondNeutral, End::ThirdNeutral}) {
        if (!windings_on(all, neutral).empty()) out.push_back(neutral);
    }
    return out;
}

std::string end_name(const NetworkModel& net, Ref branch, End end) {
    if (branch.kind == Kind::Line) return end == End::First ? "from" : "to";
    if (is_neutral(end) && (branch.kind == Kind::GroundingBank || windings_on(net, branch, end).size() > 1)) return "neutral";
    const char* names[] = {"primary", "secondary", "tertiary"};
    return std::string(names[index_of(end)]) + (is_neutral(end) ? " neutral" : "");
}

bool branch_in_service(const NetworkModel& net, Ref branch) {
    const auto in = [&](const auto& items) {
        const auto* e = find_id(items, branch.id);
        return e && e->in_service;
    };
    switch (branch.kind) {
        case Kind::Line: return in(net.lines());
        case Kind::Transformer2W: return in(net.transformers_2w());
        case Kind::Transformer3W: return in(net.transformers_3w());
        case Kind::GroundingBank: return in(net.grounding_banks());
        default: return false;
    }
}

std::optional<PhaseABC> current_at(const NetworkModel& net, const shortcircuit::FaultResult& fault, Ref branch, End end) {
    std::vector<std::optional<PhaseABC>> into; // at each end
    if (branch.kind == Kind::Transformer3W) {
        if (const auto* c = find_id(fault.transformer3_contributions, branch.id)) into.assign(c->i_abc_amps.begin(), c->i_abc_amps.end());
    } else if (branch.kind == Kind::GroundingBank) {
        if (const auto* c = find_id(fault.bank_contributions, branch.id)) into.push_back(c->i_abc_amps);
    } else {
        for (const auto& b : fault.branch_contributions) {
            if (b.branch_id != branch.id || b.is_transformer != (branch.kind == Kind::Transformer2W)) continue;
            const auto ends = shortcircuit::branch_end_currents(fault, b);
            into = {ends.from ? std::optional(b.i_from_abc_amps) : std::nullopt, ends.to ? std::optional(b.i_to_abc_amps) : std::nullopt};
            break;
        }
    }
    const std::size_t at = index_of(end);
    if (at >= into.size()) return std::nullopt;
    if (!is_neutral(end)) return into[at];
    Complex up{};
    for (const std::size_t i : windings_on(net, branch, end)) {
        if (into[i]) up -= into[i]->a + into[i]->b + into[i]->c; // what goes in by the phases goes down to ground
    }
    return PhaseABC{up / 3.0, up / 3.0, up / 3.0};
}

std::optional<Real> operate_time_sec(const OvercurrentElement& element, Real secondary_amps) {
    if (!element.enabled) return std::nullopt;
    std::optional<Real> t;
    if (element.pickup_sec_amps > 0.0) t = element.compute_curve_time_sec(secondary_amps / element.pickup_sec_amps);
    if (element.inst_enabled && element.inst_pickup_sec_amps > 0.0 && secondary_amps >= element.inst_pickup_sec_amps) {
        t = t ? std::min(*t, element.inst_delay_sec) : element.inst_delay_sec;
    }
    return t;
}

std::optional<Real> dial_for_time(const OvercurrentElement& element, Real multiple, Real seconds) {
    OvercurrentElement e = element;
    e.enabled = true;
    e.min_definite_time_sec = 0.0;
    e.time_dial = 1.0;
    const auto one = e.compute_curve_time_sec(multiple);
    e.time_dial = 2.0;
    const auto two = e.compute_curve_time_sec(multiple);
    if (!one || !two || !(*two > *one)) return std::nullopt;
    const Real dial = 1.0 + (seconds - *one) / (*two - *one); // every curve with a dial is linear in it
    return dial > 0.0 ? std::optional(dial) : std::nullopt;
}

std::vector<CurvePoint> curve_points(const OvercurrentElement& element, Real ct_ratio, Real to_amps) {
    if (!element.enabled || ct_ratio <= 0.0) return {};
    const Real to = to_amps / ct_ratio;
    const bool curve = element.pickup_sec_amps > 0.0;
    const bool inst = element.inst_enabled && element.inst_pickup_sec_amps > 0.0;

    std::vector<Real> at; // secondary amps
    if (curve) {
        // Close together just above pickup, where the curve is steepest.
        constexpr int kSteps = 160;
        const Real last = std::max(to / element.pickup_sec_amps, 1.01) - 1.0;
        const Real first = kFirstMultiple - 1.0;
        for (int i = 0; i <= kSteps; ++i) {
            at.push_back(element.pickup_sec_amps * (1.0 + first * std::pow(last / first, static_cast<Real>(i) / kSteps)));
        }
        if (element.curve == TCCCurveType::CustomTabular) {
            for (const auto& [m, t] : element.tabular_points) {
                if (m > kFirstMultiple) at.push_back(m * element.pickup_sec_amps);
            }
        }
    }
    if (inst) {
        // Both sides of the step down to the instantaneous time.
        at.push_back(element.inst_pickup_sec_amps * (1.0 - 1e-9));
        at.push_back(element.inst_pickup_sec_amps);
        at.push_back(std::max(to, element.inst_pickup_sec_amps));
    }
    std::sort(at.begin(), at.end());

    std::vector<CurvePoint> points;
    for (const Real amps : at) {
        if (amps > to) break;
        const auto t = operate_time_sec(element, amps);
        if (!t) continue;
        if (points.empty()) points.push_back({amps * ct_ratio, kTopSeconds});
        points.push_back({amps * ct_ratio, *t});
    }
    return points;
}

namespace {

/// Cut the load area out of an outline that has the origin in it or on its edge, so that each direction has one edge only.
std::vector<Complex> cut_load(const std::vector<Complex>& outline, Real ohms, Real angle) {
    const auto is_load = [&](Complex z) {
        const Real at = std::abs(angle_deg(z));
        return std::abs(z) > ohms && (at <= angle || at >= 180.0 - angle);
    };
    const auto shortened = [&](Complex z) { return std::abs(z) > ohms ? z * (ohms / std::abs(z)) : z; };
    std::vector<Complex> out;
    const auto add = [&out](Complex z) {
        if (out.empty() || std::abs(out.back() - z) > 1e-9) out.push_back(z);
    };
    for (std::size_t i = 0; i < outline.size(); ++i) {
        const Complex a = outline[i];
        const Complex d = outline[(i + 1) % outline.size()] - a;
        if (std::abs(d) < 1e-12) continue;
        // Where it enters and leaves the area, and steps that are short enough to follow its round side.
        std::set<Real> at{0.0, 1.0};
        const int steps = static_cast<int>(std::clamp(std::abs(d) / std::max(0.02 * ohms, 1e-9), 1.0, 200.0));
        for (int s = 1; s < steps; ++s) at.insert(static_cast<Real>(s) / steps);
        for (const Real edge : {angle, -angle}) {
            const Complex ray = phasor_deg(1.0, edge);
            const Real along = (d * std::conj(ray)).imag();
            if (std::abs(along) > 1e-12) at.insert(std::clamp(-(a * std::conj(ray)).imag() / along, 0.0, 1.0));
        }
        const Real half = (a * std::conj(d)).real() / std::norm(d);
        const Real root = half * half - (std::norm(a) - ohms * ohms) / std::norm(d);
        if (root > 0.0) {
            for (const Real sign : {1.0, -1.0}) at.insert(std::clamp(-half + sign * std::sqrt(root), 0.0, 1.0));
        }
        for (auto t = at.begin(); std::next(t) != at.end(); ++t) {
            const Complex from = a + d * *t;
            const Complex to = a + d * *std::next(t);
            const bool load = is_load(0.5 * (from + to));
            add(load ? shortened(from) : from);
            add(load ? shortened(to) : to);
        }
    }
    return out;
}

} // namespace

std::vector<Complex> whole_zone_outline(const DistanceZone& zone) {
    if (zone.reach_ohms <= 0.0) return {};
    const bool reverse = zone.direction == DirectionMode::Reverse;
    const Complex ahead = phasor_deg(1.0, zone.line_angle_deg + (reverse ? 180.0 : 0.0));
    const Real behind = zone.reverse_offset_ohms;

    if (zone.shape == DistanceZoneShape::Mho) {
        const Complex center = ahead * (0.5 * (zone.reach_ohms - behind));
        const Real radius = 0.5 * (zone.reach_ohms + behind);
        std::vector<Complex> circle;
        for (int deg = 0; deg < 360; deg += 3) circle.push_back(center + phasor_deg(radius, deg));
        return circle;
    }

    const Real left = -zone.quad_r_left_ohms;
    const Real right = zone.quad_r_right_ohms;
    if (right <= left) return {};
    if (zone.direction == DirectionMode::NonDirectional) {
        return {{left, -zone.reach_ohms}, {right, -zone.reach_ohms}, {right, zone.reach_ohms}, {left, zone.reach_ohms}};
    }
    const Real tilt = reverse ? 0.0 : std::tan(zone.quad_tilt_deg * kDegToRad);
    const Real low = reverse ? -zone.reach_ohms : -behind;
    const auto top = [&](Real r) { return reverse ? behind : zone.reach_ohms + r * tilt; };
    const Real high = std::max(top(left), top(right));
    if (high <= low) return {};
    std::vector<Complex> area{{left, low}, {right, low}, {right, high}, {left, high}};
    area = clip(area, [&](Complex z) { return top(z.real()) - z.imag(); });
    area = clip(area, [&](Complex z) { return (z * std::conj(ahead)).real() + behind; });
    return area.size() < 3 ? std::vector<Complex>{} : area;
}

std::vector<std::vector<Complex>> load_limits(const DistanceZone& zone) {
    std::vector<std::vector<Complex>> limits;
    if (!zone.load_encroachment_enabled) return limits;
    const Real far = 20.0 * std::max({zone.reach_ohms, zone.reverse_offset_ohms, zone.min_load_impedance_ohms, zone.blinder_right_ohms, zone.blinder_left_ohms});
    if (zone.load_blocking == LoadBlocking::Blinders) {
        const Complex along = phasor_deg(far, zone.blinder_angle_deg != 0.0 ? zone.blinder_angle_deg : zone.line_angle_deg);
        if (zone.blinder_right_ohms > 0.0) limits.push_back({zone.blinder_right_ohms - along, zone.blinder_right_ohms + along});
        if (zone.blinder_left_ohms > 0.0) limits.push_back({-zone.blinder_left_ohms - along, -zone.blinder_left_ohms + along});
        return limits;
    }
    const Real angle = std::min(zone.max_load_angle_deg, 90.0);
    for (const Real side : {1.0, -1.0}) {
        std::vector<Complex> edge{side * phasor_deg(far, angle)};
        for (int i = 12; i >= -12; --i) edge.push_back(side * phasor_deg(zone.min_load_impedance_ohms, angle * i / 12.0));
        edge.push_back(side * phasor_deg(far, -angle));
        limits.push_back(std::move(edge));
    }
    return limits;
}

std::vector<Complex> zone_outline(const DistanceZone& zone) {
    auto area = whole_zone_outline(zone);
    if (!zone.load_encroachment_enabled || area.empty()) return area;
    if (zone.load_blocking == LoadBlocking::Area) return cut_load(area, zone.min_load_impedance_ohms, std::min(zone.max_load_angle_deg, 90.0));
    for (const std::size_t side : {0u, 1u}) area = clip(area, [&](Complex z) { return zone.inside_blinders(z)[side]; });
    return area.size() < 3 ? std::vector<Complex>{} : area;
}

} // namespace vail::protection
