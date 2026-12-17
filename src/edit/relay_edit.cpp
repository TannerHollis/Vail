#include <vail/edit/relay_edit.hpp>

#include <vail/protection/coordination.hpp>

#include <algorithm>
#include <cctype>
#include <map>
#include <set>
#include <type_traits>

namespace vail::edit {

using namespace protection;

namespace {

template <class T>
const T* find_id(const std::vector<T>& items, int id) {
    const auto it = std::find_if(items.begin(), items.end(), [id](const T& t) { return t.id == id; });
    return it == items.end() ? nullptr : &*it;
}

template <class F>
void each_element_name(const RelayGroup& relay, F f) {
    for (const auto& e : relay.oc_elements) f(e.id);
    for (const auto& z : relay.distance_zones) f(z.id);
    for (const auto& d : relay.diff_elements) f(d.id);
}

/// The elements that can have a condition.
template <class R, class F>
void each_enabled(R& relay, F f) {
    for (auto& e : relay.oc_elements) f(e);
    for (auto& z : relay.distance_zones) f(z);
}

std::map<std::string, std::string> conditions_of(const RelayGroup& relay) {
    std::map<std::string, std::string> out;
    each_enabled(relay, [&out](const auto& e) { out[e.id] = e.enabled_by; });
    return out;
}

/// Whether `element` is, or waits for, `other`.
bool waits_for(const std::map<std::string, std::string>& conditions, std::string element, const std::string& other) {
    for (std::size_t steps = 0; steps <= conditions.size() && !element.empty(); ++steps) {
        if (element == other) return true;
        const auto next = conditions.find(element);
        element = next == conditions.end() ? std::string() : next->second;
    }
    return false;
}

} // namespace

std::optional<RelayGroup> blank_relay(const NetworkModel& net, Ref branch, End end) {
    RelayGroup rg;
    rg.branch = branch;
    rg.end = end;
    const auto possible = ends_of(net, branch);
    if (std::find(possible.begin(), possible.end(), end) == possible.end()) return std::nullopt;
    return rg;
}

int add_relay(const NetworkModel& net, std::vector<RelayGroup>& relays, Ref branch, End end) {
    auto rg = blank_relay(net, branch, end);
    if (!rg) return 0;
    for (const auto& other : relays) rg->id = std::max(rg->id, other.id);
    ++rg->id;
    rg->name = "RG" + std::to_string(rg->id);
    const auto at = terminal_of(net, *rg);
    if (const Bus* bus = at ? find_id(net.buses(), at->bus) : nullptr; bus && !bus->name.empty()) rg->name += "_" + bus->name;
    if (is_neutral(end)) rg->name += "_N";
    relays.push_back(std::move(*rg));
    return relays.back().id;
}

namespace {

/// Run `f` on what says whether the breaker is closed, of whichever type that is.
template <class Lines, class Two, class Three, class F>
void with_breaker(Lines& lines, Two& two, Three& three, Ref branch, End end, F f) {
    const auto each = [&branch](auto& all, auto use) {
        for (auto& x : all) if (x.id == branch.id) use(x);
    };
    if (is_neutral(end)) return;
    if (branch.kind == Kind::Line) each(lines, [&](auto& l) { f(end == End::First ? l.breaker_from_closed : l.breaker_to_closed); });
    if (branch.kind == Kind::Transformer2W) each(two, [&](auto& x) { f(end == End::First ? x.breaker_primary_closed : x.breaker_secondary_closed); });
    if (branch.kind == Kind::Transformer3W) {
        each(three, [&](auto& x) { f(end == End::First ? x.breaker_primary_closed : end == End::Second ? x.breaker_secondary_closed : x.breaker_tertiary_closed); });
    }
}

} // namespace

std::optional<bool> breaker_closed(const NetworkModel& net, Ref branch, End end) {
    std::optional<bool> closed;
    with_breaker(net.lines(), net.transformers_2w(), net.transformers_3w(), branch, end, [&closed](const auto& state) {
        if constexpr (std::is_same_v<std::decay_t<decltype(state)>, bool>) closed = state;
        else closed = state[0] || state[1] || state[2];
    });
    return closed;
}

void set_breaker(NetworkModel& net, Ref branch, End end, bool closed) {
    with_breaker(net.lines_mut(), net.transformers_2w_mut(), net.transformers_3w_mut(), branch, end, [closed](auto& state) {
        if constexpr (std::is_same_v<std::decay_t<decltype(state)>, bool>) state = closed;
        else state.fill(closed);
    });
}

InstrumentTransformers blank_transformers(const NetworkModel& net, const RelayGroup& relay) {
    InstrumentTransformers t;
    t.ct_primary_amps = 0.0;
    const auto end = terminal_of(net, relay);
    if (const Bus* bus = end ? find_id(net.buses(), end->bus) : nullptr) t.vt_primary_kv_ll = bus->base_kv;
    return t;
}

OvercurrentElement blank_overcurrent(const NetworkModel& net, const RelayGroup& relay) {
    OvercurrentElement e;
    e.transformers = blank_transformers(net, relay);
    e.pickup_sec_amps = 0.0;
    e.time_dial = 1.0;
    if (is_neutral(relay.end)) e.quantity = OCQuantity::NeutralResidual3I0; // all there is in a neutral
    return e;
}

DistanceZone blank_zone(const NetworkModel& net, const RelayGroup& relay) {
    DistanceZone z;
    z.transformers = blank_transformers(net, relay);
    z.zone_number = static_cast<int>(relay.distance_zones.size()) + 1;
    z.reach_ohms = 0.0;
    if (const auto* line = relay.branch.kind != Kind::Line ? nullptr : find_id(net.lines(), relay.branch.id)) {
        const Complex z1{line->r1_pu, line->x1_pu};
        if (z1 != Complex{}) {
            z.line_angle_deg = angle_deg(z1);
            z.k0_factor = line_k0(*line).value_or(Complex{});
        }
    }
    return z;
}

DifferentialElement blank_differential(const NetworkModel& net, const RelayGroup& relay) {
    DifferentialElement d;
    d.transformers = blank_transformers(net, relay);
    d.pickup_diff_sec_amps = 0.0;
    return d;
}

std::optional<Complex> line_k0(const TransmissionLine& line) {
    const Complex z1{line.r1_pu, line.x1_pu};
    const Complex z0{line.r0_pu, line.x0_pu};
    if (z1 == Complex{} || z0 == Complex{}) return std::nullopt;
    return (z0 - z1) / (3.0 * z1);
}

std::string free_element_name(const RelayGroup& relay, const std::string& wanted) {
    std::set<std::string> taken;
    each_element_name(relay, [&taken](const std::string& name) { taken.insert(name); });
    std::string name = wanted;
    for (int n = 2; taken.contains(name); ++n) name = wanted + "_" + std::to_string(n);
    return name;
}

std::vector<std::string> possible_enablers(const RelayGroup& relay, const std::string& element) {
    const auto conditions = conditions_of(relay);
    std::vector<std::string> out;
    each_enabled(relay, [&](const auto& e) {
        if (relay.device_of(e.id) == relay.device_of(element) && !waits_for(conditions, e.id, element)) out.push_back(e.id);
    });
    return out;
}

void rename_element(RelayGroup& relay, const std::string& from, const std::string& to) {
    each_enabled(relay, [&](auto& e) {
        if (e.id == from) e.id = to;
        if (e.enabled_by == from) e.enabled_by = to;
    });
    for (auto& d : relay.diff_elements) {
        if (d.id == from) d.id = to;
    }
    // Whole words only, as the equation is read.
    std::string& trip = relay.pilot_scheme.custom_trip_equation;
    const auto in_word = [](char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '_' || c == '.'; };
    std::string out;
    for (std::size_t i = 0; i < trip.size();) {
        std::size_t end = i;
        while (end < trip.size() && in_word(trip[end])) ++end;
        if (end == i) {
            out += trip[i++];
            continue;
        }
        const std::string word = trip.substr(i, end - i);
        out += word == from ? to : word;
        i = end;
    }
    trip = out;
}

void remove_element(RelayGroup& relay, const std::string& name) {
    const auto gone = [&name](const auto& e) { return e.id == name; };
    std::erase_if(relay.oc_elements, gone);
    std::erase_if(relay.distance_zones, gone);
    std::erase_if(relay.diff_elements, gone);
    each_enabled(relay, [&name](auto& e) {
        if (e.enabled_by == name) e.enabled_by.clear();
    });
}

std::string free_device_name(const RelayGroup& relay) {
    const auto taken = [&relay](const std::string& name) {
        return std::any_of(relay.devices.begin(), relay.devices.end(), [&name](const auto& d) { return d.id == name; });
    };
    for (char c = 'A'; c <= 'Z'; ++c) if (!taken({c})) return {c};
    int n = 1;
    while (taken("R" + std::to_string(n))) ++n;
    return "R" + std::to_string(n);
}

std::optional<std::string> device_name_problem(const std::string& name) {
    if (name.empty()) return "A relay needs a name.";
    if (std::all_of(name.begin(), name.end(), [](char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '_'; })) return std::nullopt;
    return "The name of a relay can have letters, digits and underscores, because the names of its elements start with it.";
}

std::vector<std::string> elements_in(const RelayGroup& relay, const std::string& device) {
    std::vector<std::string> out;
    each_element_name(relay, [&](const std::string& name) {
        const auto* d = relay.device_of(name);
        if (d && d->id == device) out.push_back(name);
    });
    return out;
}

void remove_device(RelayGroup& relay, const std::string& device) {
    for (const auto& name : elements_in(relay, device)) remove_element(relay, name);
    std::erase_if(relay.devices, [&device](const auto& d) { return d.id == device; });
}

void remove_relay(std::vector<RelayGroup>& relays, int id) {
    std::erase_if(relays, [id](const RelayGroup& rg) { return rg.id == id; });
    for (auto& rg : relays) {
        if (rg.pilot_scheme.remote_relay_group_id == id) rg.pilot_scheme.remote_relay_group_id = -1;
        for (auto& d : rg.diff_elements) {
            for (int* far : {&d.remote_relay_group_id, &d.second_remote_relay_group_id}) if (*far == id) *far = -1;
        }
        for (auto& e : rg.oc_elements) if (e.polarizing_relay_group_id == id) e.polarizing_relay_group_id = -1;
    }
}

void pilot_roles_from_names(RelayGroup& relay) {
    each_enabled(relay, [&relay](auto& e) {
        const std::string called = relay.short_name(e.id);
        const auto has = [&called](const char* part) { return called.find(part) != std::string::npos; };
        const bool both_ways = e.direction == DirectionMode::NonDirectional;
        const bool blocks = e.direction == DirectionMode::Reverse || (both_ways && (has("R") || has("Z3") || has("Z4")));
        const bool overreaches = has("Z2") || has("67");
        PilotRole role = PilotRole::None;
        if (e.direction == DirectionMode::Reverse || (blocks && (!overreaches || relay.pilot_scheme.scheme_type == PilotSchemeType::DCB))) role = PilotRole::Blocking;
        else if (overreaches) role = PilotRole::Overreaching;
        else if (has("Z1")) role = PilotRole::Underreaching;
        e.pilot_role = PilotRole::Automatic;
        if (role_in_scheme(e) != role) e.pilot_role = role;
    });
}

void set_transformers(RelayGroup& relay, const InstrumentTransformers& transformers, const std::string& like) {
    const auto set = [&](auto& all) {
        for (auto& e : all) if (like.empty() || relay.device_of(e.id) == relay.device_of(like)) e.transformers = transformers;
    };
    set(relay.oc_elements);
    set(relay.distance_zones);
    set(relay.diff_elements);
}

bool convert_zone_ohms(DistanceZone& zone, bool primary) {
    if (zone.in_primary_ohms == primary) return true;
    if (!zone.transformers.known()) return false;
    const Real to_secondary = zone.transformers.z_ohms_pri_to_sec_factor();
    const Real k = primary ? 1.0 / to_secondary : to_secondary;
    for (Real* o : {&zone.reach_ohms, &zone.reverse_offset_ohms, &zone.quad_r_right_ohms, &zone.quad_r_left_ohms, &zone.min_load_impedance_ohms,
                    &zone.blinder_right_ohms, &zone.blinder_left_ohms}) *o *= k;
    zone.in_primary_ohms = primary;
    return true;
}

bool share_load_blocking(RelayGroup& relay, const std::string& zone_id) {
    const auto from = std::find_if(relay.distance_zones.begin(), relay.distance_zones.end(), [&zone_id](const auto& z) { return z.id == zone_id; });
    if (from == relay.distance_zones.end()) return false;
    std::vector<DistanceZone> all = relay.distance_zones;
    for (DistanceZone& z : all) {
        if (z.id == zone_id || relay.device_of(z.id) != relay.device_of(zone_id)) continue;
        DistanceZone same = *from;
        if (z.in_primary_ohms != from->in_primary_ohms || (!z.in_primary_ohms && z.transformers.z_ohms_pri_to_sec_factor() != from->transformers.z_ohms_pri_to_sec_factor())) {
            // By way of primary ohms, which are the same for all.
            if (!convert_zone_ohms(same, true)) return false;
            same.transformers = z.transformers;
            if (!convert_zone_ohms(same, z.in_primary_ohms)) return false;
        }
        z.load_encroachment_enabled = same.load_encroachment_enabled;
        z.load_blocking = same.load_blocking;
        z.min_load_impedance_ohms = same.min_load_impedance_ohms;
        z.max_load_angle_deg = same.max_load_angle_deg;
        z.blinder_right_ohms = same.blinder_right_ohms;
        z.blinder_left_ohms = same.blinder_left_ohms;
        z.blinder_angle_deg = same.blinder_angle_deg;
    }
    relay.distance_zones = std::move(all);
    return true;
}

std::optional<std::string> relay_problem(const NetworkModel& net, const std::vector<RelayGroup>& relays, const RelayGroup& relay) {
    if (!terminal_of(net, relay)) return "What this relay is connected to is not in the study, or has no such end.";
    if (is_neutral(relay.end)) {
        if (windings_on(net, relay.branch, relay.end).empty()) return "This winding has no grounded neutral of its own for a relay to be in.";
        const bool others = std::any_of(relay.oc_elements.begin(), relay.oc_elements.end(), [](const auto& e) { return e.quantity != OCQuantity::NeutralResidual3I0; });
        if (others || !relay.distance_zones.empty() || !relay.diff_elements.empty()) return "A relay in a neutral only sees ground current, so it can only have overcurrent elements that measure 3I0.";
    }

    std::set<std::string> names;
    std::optional<std::string> found;
    const auto problem = [&found](std::string text) { if (!found) found = std::move(text); };
    std::set<std::string> devices;
    for (const auto& d : relay.devices) {
        if (const auto wrong = device_name_problem(d.id)) problem(*wrong);
        else if (!devices.insert(d.id).second) problem("There is already a relay called \"" + d.id + "\" at this breaker.");
    }
    each_element_name(relay, [&](const std::string& name) {
        if (name.empty()) problem("An element of a relay needs a name.");
        else if (!names.insert(name).second) problem("This relay already has an element called \"" + name + "\".");
    });
    const auto conditions = conditions_of(relay);
    each_enabled(relay, [&](const auto& e) {
        if (e.enabled_by.empty()) return;
        const std::string what = "\"" + e.id + "\"";
        if (e.enabled_by == e.id) problem(what + " cannot enable itself.");
        else if (!conditions.contains(e.enabled_by)) problem(what + " is enabled by \"" + e.enabled_by + "\", which is not a zone or overcurrent element of this relay.");
        else if (relay.device_of(e.enabled_by) != relay.device_of(e.id)) problem(what + " is enabled by \"" + e.enabled_by + "\", which is in another relay.");
        else if (waits_for(conditions, e.enabled_by, e.id)) problem(what + " and \"" + e.enabled_by + "\" would wait for each other.");
    });
    const auto other_end = [&](int id, const char* key) {
        if (id == -1) return;
        if (id == relay.id) problem(std::string(key) + " should be another relay.");
        else if (!find_id(relays, id)) problem(std::string(key) + " is not in the study.");
    };
    const auto not_negative = [&](Real v, const char* key) { if (v < 0.0) problem(std::string(key) + " should not be negative."); };
    const auto above_zero = [&](Real v, const char* key) { if (!(v > 0.0)) problem(std::string(key) + " should be greater than zero."); };

    const auto ratios = [&](const InstrumentTransformers& t) {
        not_negative(t.ct_primary_amps, "ct_primary_amps");
        above_zero(t.ct_secondary_amps, "ct_secondary_amps");
        above_zero(t.vt_primary_kv_ll, "vt_primary_kv_ll");
        above_zero(t.vt_secondary_v_ll, "vt_secondary_v_ll");
    };
    not_negative(relay.breaker_interrupt_time_sec, "breaker_interrupt_time_sec");

    for (const auto& e : relay.oc_elements) {
        ratios(e.transformers);
        not_negative(e.pickup_sec_amps, "pickup_sec_amps");
        not_negative(e.time_dial, "time_dial");
        not_negative(e.min_definite_time_sec, "min_definite_time_sec");
        not_negative(e.inst_pickup_sec_amps, "inst_pickup_sec_amps");
        not_negative(e.inst_delay_sec, "inst_delay_sec");
        above_zero(e.custom_p, "custom_p");
        if (e.polarizing_relay_group_id != -1) {
            const auto* in = find_id(relays, e.polarizing_relay_group_id);
            if (!in || !is_neutral(in->end)) problem("polarizing_relay should be a relay in a neutral.");
        }
        for (std::size_t i = 0; i < e.tabular_points.size(); ++i) {
            const auto& [m, s] = e.tabular_points[i];
            if (m < 1.0 || s <= 0.0 || (i && m <= e.tabular_points[i - 1].first)) {
                problem("tabular_points should be pairs of a multiple of pickup, 1 or more and rising, and a time in seconds.");
            }
        }
    }
    for (const auto& z : relay.distance_zones) {
        ratios(z.transformers);
        not_negative(z.reach_ohms, "reach_ohms");
        not_negative(z.min_current_pct, "min_current_pct");
        not_negative(z.reverse_offset_ohms, "reverse_offset_ohms");
        not_negative(z.delay_sec, "delay_sec");
        not_negative(z.quad_r_right_ohms, "quad_r_right_ohms");
        not_negative(z.quad_r_left_ohms, "quad_r_left_ohms");
        not_negative(z.min_load_impedance_ohms, "min_load_impedance_ohms");
        not_negative(z.blinder_right_ohms, "blinder_right_ohms");
        not_negative(z.blinder_left_ohms, "blinder_left_ohms");
        if (z.blinder_angle_deg < 0.0 || z.blinder_angle_deg >= 180.0) problem("blinder_angle_deg should be between 0 and 180.");
        if (z.mutual_parallel_line_id != -1 && !find_id(net.lines(), z.mutual_parallel_line_id)) problem("The parallel line of a zone is not in the study.");
    }
    for (const auto& d : relay.diff_elements) {
        ratios(d.transformers);
        not_negative(d.pickup_diff_sec_amps, "pickup_diff_sec_amps");
        above_zero(d.alpha_restraint_ratio, "alpha_restraint_ratio");
        not_negative(d.delay_sec, "delay_sec");
        other_end(d.remote_relay_group_id, "remote_relay");
        other_end(d.second_remote_relay_group_id, "second_remote_relay");
    }
    const auto& p = relay.pilot_scheme;
    other_end(p.remote_relay_group_id, "remote_relay");
    not_negative(p.channel_delay_sec, "channel_delay_sec");
    not_negative(p.dcb_coord_delay_sec, "dcb_coord_delay_sec");
    not_negative(p.breaker_failure_delay_sec, "breaker_failure_delay_sec");
    return found;
}

} // namespace vail::edit
