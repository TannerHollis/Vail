#include <vale/protection/coordination.hpp>

#include <vale/core/parallel.hpp>
#include <vale/protection/stepped_event.hpp>

#include <algorithm>
#include <cmath>
#include <map>
#include <tuple>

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

/// Whether current flows from the relay's bus into its branch to feed the fault. Fault current lags the voltage by the
/// angle of the network, so it is compared with a typical one; current the other way is about half a turn off.
/// Uses the network's currents, not the relay's, so that a relay without a CT ratio still counts as a gap.
bool feeds_fault(const shortcircuit::FaultResult& fault, const RelayGroup& relay, int bus) {
    for (const auto& br : fault.branch_contributions) {
        if (br.branch_id != relay.branch_id || br.is_transformer != relay.is_transformer) continue;
        const Complex amps = (relay.at_from_terminal ? br.i_from_abc_amps : br.i_to_abc_amps).to_012().v1;
        for (const auto& state : fault.bus_states) {
            if (state.bus_id != bus) continue;
            const Complex reference = state.v_abc_kv_ln.to_012().v1 * phasor_deg(1.0, -75.0);
            return (amps * std::conj(reference)).real() > 1e-6;
        }
    }
    return false;
}

/// These relays and every relay they exchange signals with, which is all that their own operation depends on.
std::vector<RelayGroup> with_remotes(const std::vector<RelayGroup>& relays, const std::map<int, std::size_t>& index, std::vector<std::size_t> wanted) {
    const auto add = [&](int id) {
        const auto it = index.find(id);
        if (it != index.end() && std::find(wanted.begin(), wanted.end(), it->second) == wanted.end()) wanted.push_back(it->second);
    };
    std::vector<RelayGroup> out;
    for (std::size_t i = 0; i < wanted.size(); ++i) { // grows on the way
        const RelayGroup& rg = relays[wanted[i]];
        add(rg.pilot_scheme.remote_relay_group_id);
        for (const auto& d : rg.diff_elements) add(d.remote_relay_group_id);
        out.push_back(rg);
    }
    return out;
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

std::vector<PairCheck> check_pairs(const NetworkModel& net, const std::vector<RelayGroup>& relays, const PairOptions& options) {
    std::vector<std::optional<Terminal>> terminals;
    for (const auto& rg : relays) terminals.push_back(rg.in_service ? terminal_of(net, rg) : std::nullopt);

    std::map<int, std::size_t> index;
    for (std::size_t i = 0; i < relays.size(); ++i) index[relays[i].id] = i;

    struct Primary {
        std::size_t at;
        std::vector<std::size_t> backups;
        std::vector<RelayGroup> involved; // the primary, then the backups, then those they listen to
    };
    struct Job {
        std::size_t primary;
        shortcircuit::FaultSpec spec;
    };
    std::vector<Primary> primaries;
    std::vector<Job> jobs;
    for (std::size_t p = 0; p < relays.size(); ++p) {
        const RelayGroup& primary = relays[p];
        if (!terminals[p] || primary.is_transformer) continue;
        if (const auto* line = find_id(net.lines(), primary.branch_id); !line || !line->in_service) continue;

        std::vector<std::size_t> backups;
        for (std::size_t b = 0; b < relays.size(); ++b) {
            const bool same_branch = relays[b].branch_id == primary.branch_id && relays[b].is_transformer == primary.is_transformer;
            if (terminals[b] && !same_branch && terminals[b]->remote_bus == terminals[p]->bus) backups.push_back(b);
        }
        if (backups.empty()) continue;
        std::vector<std::size_t> wanted{p};
        wanted.insert(wanted.end(), backups.begin(), backups.end());
        for (const Real percent : options.percents) {
            for (const auto type : options.types) {
                jobs.push_back({primaries.size(), shortcircuit::FaultSpec::sliding_fault(
                                                      primary.branch_id, primary.at_from_terminal ? percent : 100.0 - percent, type)});
            }
        }
        primaries.push_back({p, std::move(backups), with_remotes(relays, index, std::move(wanted))});
    }

    std::vector<std::vector<PairCheck>> found(jobs.size());
    in_parallel(jobs.size(), [&](std::size_t job) {
        const auto& [which, spec] = jobs[job];
        const auto& [p, backups, involved] = primaries[which];
        const auto fault = shortcircuit::ShortCircuitSolver::simulate_fault(net, spec, options.solver);
        if (!fault.success) return;
        const auto seen = ProtectionEngine::evaluate_relays(net, involved, fault);
        const auto time = [&seen](std::size_t i) {
            return seen[i].will_trip ? std::optional(seen[i].fastest_relay_time_sec) : std::nullopt;
        };
        for (std::size_t i = 0; i < backups.size(); ++i) {
            const std::size_t b = backups[i];
            PairCheck c;
            c.primary_id = relays[p].id;
            c.backup_id = relays[b].id;
            c.fault = spec;
            c.primary_element = seen[0].fastest_element_id;
            c.backup_element = seen[i + 1].fastest_element_id;
            c.primary_sec = time(0);
            c.backup_sec = time(i + 1);
            if (!c.primary_sec) c.verdict = PairCheck::Verdict::PrimarySilent;
            else if (!c.backup_sec) c.verdict = feeds_fault(fault, relays[b], terminals[b]->bus) ? PairCheck::Verdict::BackupSilent : PairCheck::Verdict::NotFeeding;
            else if (*c.margin_sec() < options.min_margin_sec - 1e-9) c.verdict = PairCheck::Verdict::Short;
            found[job].push_back(std::move(c));
        }
    });
    std::vector<PairCheck> checks;
    for (auto& some : found) checks.insert(checks.end(), some.begin(), some.end());
    std::stable_sort(checks.begin(), checks.end(), [](const PairCheck& a, const PairCheck& b) {
        return std::tuple(a.verdict, a.margin_sec().value_or(0.0)) < std::tuple(b.verdict, b.margin_sec().value_or(0.0));
    });
    return checks;
}

} // namespace vale::protection
