#include <vale/protection/coordination.hpp>


#include <algorithm>
#include <cmath>

namespace vale::protection {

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

std::optional<Terminal> terminal_of(const NetworkModel& net, const RelayGroup& relay) {
    Terminal t;
    if (relay.is_transformer) {
        const auto* x = find_id(net.transformers_2w(), relay.branch_id);
        if (!x) return std::nullopt;
        t = {x->bus_primary, x->bus_secondary};
    } else {
        const auto* l = find_id(net.lines(), relay.branch_id);
        if (!l) return std::nullopt;
        t = {l->bus_from, l->bus_to};
    }
    if (!relay.at_from_terminal) std::swap(t.bus, t.remote_bus);
    return t;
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

std::vector<Complex> zone_outline(const DistanceZone& zone) {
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

} // namespace vale::protection
