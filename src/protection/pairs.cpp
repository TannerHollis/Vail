#include <vail/protection/pairs.hpp>

#include <vail/protection/coordination.hpp>

#include <algorithm>
#include <cmath>
#include <map>
#include <set>
#include <tuple>

namespace vail::protection {

namespace {

template <class T>
const T* find_id(const std::vector<T>& items, int id) {
    const auto it = std::find_if(items.begin(), items.end(), [id](const T& t) { return t.id == id; });
    return it == items.end() ? nullptr : &*it;
}

bool same_branch(const RelayGroup& a, const RelayGroup& b) { return a.branch == b.branch; }

/// Whether current flows from the relay's bus into its branch to feed the fault. Fault current lags the voltage by the
/// angle of the network, so it is compared with a typical one; current the other way is about half a turn off.
/// Uses the network's currents, not the relay's, so that a relay without a CT ratio still counts as a gap.
bool feeds_fault(const NetworkModel& net, const shortcircuit::FaultResult& fault, const RelayGroup& relay, int bus) {
    const auto amps = current_at(net, fault, relay.branch, relay.end);
    if (!amps) return false;
    if (is_neutral(relay.end)) return std::abs(amps->residual_3i0()) > 1e-3; // a neutral carries only what goes to a fault
    for (const auto& state : fault.bus_states) {
        if (state.bus_id != bus) continue;
        const Complex reference = state.v_abc_kv_ln.to_012().v1 * phasor_deg(1.0, -75.0);
        return (amps->to_012().v1 * std::conj(reference)).real() > 1e-6;
    }
    return false;
}

/// The bus, and those behind transformers that have no relay on their far side to act as a backup.
std::set<int> looked_through(const NetworkModel& net, const std::set<std::pair<Ref, int>>& protected_sides, const RelayGroup& primary, int bus) {
    std::set<int> reached{bus};
    std::vector<int> next{bus};
    while (!next.empty()) {
        const int at = next.back();
        next.pop_back();
        const auto add = [&](int far) {
            if (reached.insert(far).second) next.push_back(far);
        };
        for (const auto& x : net.transformers_2w()) {
            const Ref ref{Kind::Transformer2W, x.id};
            if (!x.in_service || primary.branch == ref) continue;
            if (x.bus_primary != at && x.bus_secondary != at) continue;
            const int far = x.bus_primary == at ? x.bus_secondary : x.bus_primary;
            if (!protected_sides.contains({ref, far})) add(far);
        }
        for (const auto& x : net.transformers_3w()) {
            const Ref ref{Kind::Transformer3W, x.id};
            if (!x.in_service || primary.branch == ref || (x.bus_primary != at && x.bus_secondary != at && x.bus_tertiary != at)) continue;
            for (const int far : {x.bus_primary, x.bus_secondary, x.bus_tertiary}) {
                if (!protected_sides.contains({ref, far})) add(far);
            }
        }
    }
    return reached;
}

const ElementOperation* operation(const RelayGroupEvaluation& seen, const std::string& id) {
    for (const auto& op : seen.element_ops) {
        if (op.element_id == id) return &op;
    }
    return nullptr;
}

} // namespace

std::vector<MatrixElement> matrix_elements(const RelayGroup& relay, PairKind kind) {
    std::vector<MatrixElement> all;
    const auto counts = [kind, &relay](const auto& e) { return relay.uses(e) && (e.trips || kind == PairKind::Blocking); };
    for (const auto& e : relay.oc_elements) {
        if (!counts(e)) continue;
        const Sees sees = e.quantity == OCQuantity::NeutralResidual3I0 ? Sees::Ground : e.quantity == OCQuantity::NegativeSeq3I2 ? Sees::Negative : Sees::Phase;
        all.push_back({e.id, e.direction == DirectionMode::Reverse, e.direction == DirectionMode::Forward, false, sees, 0, true});
    }
    for (const auto& z : relay.distance_zones) {
        if (!counts(z)) continue;
        all.push_back({z.id, z.direction == DirectionMode::Reverse, z.direction == DirectionMode::Forward && z.zone_number >= 2, false,
                       z.loop_type == DistanceLoopType::Ground21G ? Sees::Ground : Sees::Phase, z.zone_number, false});
    }
    for (const auto& d : relay.diff_elements) {
        if (relay.uses(d)) all.push_back({d.id, false, false, true});
    }
    switch (relay.pilot_scheme.scheme_type) {
        case PilotSchemeType::StepDistanceAndOC: break;
        case PilotSchemeType::PUTT: all.push_back({"PUTT_TRIP", false, false, true}); break;
        case PilotSchemeType::POTT:
        case PilotSchemeType::DCUB: all.push_back({"POTT_TRIP", false, false, true}); break;
        case PilotSchemeType::DCB: all.push_back({"DCB_UNBLOCKED_TRIP", false, false, true}); break;
    }
    if (const auto& trip = relay.pilot_scheme.custom_trip_equation; !trip.empty()) {
        all.push_back({"SELOGIC_TRIP", false, false, trip.find("RX_") != std::string::npos});
    }
    for (auto& e : all) {
        if (const auto* d = relay.device_of(e.id)) e.device = d->id;
    }
    return all;
}

bool ticked_at_first(PairKind kind, const MatrixElement& primary, const MatrixElement& backup) {
    if (kind == PairKind::Blocking) return primary.reverse && backup.overreaches;
    if (primary.reverse || backup.reverse || primary.sees != backup.sees) return false;
    if (primary.overcurrent && backup.overcurrent) return true;
    return (primary.zone == 1 && backup.zone == 2) || (primary.zone == 2 && (backup.zone == 2 || backup.zone == 3));
}

bool ticked_at_first(PairKind kind, const ElementPair& with_any) {
    return kind == PairKind::Time && (with_any == kWholeRelay || with_any == kBackupSees);
}

bool tested_with(Sees primary, Sees backup, shortcircuit::FaultType type) {
    using shortcircuit::FaultType;
    if (primary != backup) return true;
    const bool one = type >= FaultType::LG_A && type <= FaultType::LG_C;
    const bool two_to_ground = type >= FaultType::LLG_BC && type <= FaultType::LLG_AB;
    switch (primary) {
        case Sees::Phase: return !one;
        case Sees::Ground: return one || two_to_ground;
        case Sees::Negative: return type != FaultType::LLLG;
        case Sees::Everything: return true;
    }
    return true;
}

std::vector<PairKey> find_pairs(const NetworkModel& net, const std::vector<RelayGroup>& relays) {
    struct Placed {
        const RelayGroup* relay;
        Terminal at;
    };
    std::vector<Placed> placed;
    std::map<int, std::vector<std::size_t>> looking_at; // by the bus at the far end
    std::set<std::pair<Ref, int>> protected_sides;      // of transformers: which one, and the bus the relay is at
    for (const auto& rg : relays) {
        const auto at = rg.in_service && branch_in_service(net, rg.branch) ? terminal_of(net, rg) : std::nullopt;
        if (!at) continue;
        for (const int bus : at->looks_at) looking_at[bus].push_back(placed.size());
        if (rg.branch.kind != Kind::Line && !is_neutral(rg.end)) protected_sides.insert({rg.branch, at->bus});
        placed.push_back({&rg, *at});
    }

    std::vector<PairKey> found;
    for (const Placed& primary : placed) {
        if (is_neutral(primary.relay->end)) continue; // it only stands behind others
        std::set<int> backups;
        for (const int bus : looked_through(net, protected_sides, *primary.relay, primary.at.bus)) {
            const auto there = looking_at.find(bus);
            if (there == looking_at.end()) continue;
            for (const std::size_t b : there->second) {
                // No ground current gets through the transformers that are looked through, as far as a neutral is concerned.
                if (is_neutral(placed[b].relay->end) && bus != primary.at.bus) continue;
                if (!same_branch(*placed[b].relay, *primary.relay)) backups.insert(placed[b].relay->id);
            }
        }
        for (const int id : backups) found.push_back({primary.relay->id, id, PairKind::Time});
    }
    return found;
}

std::vector<FaultPlace> fault_places(const NetworkModel& net, const std::vector<RelayGroup>& relays, const PairKey& pair) {
    const auto* primary = find_id(relays, pair.primary_id);
    const auto at = primary ? terminal_of(net, *primary) : std::nullopt;
    if (!at) return {};
    if (pair.kind == PairKind::Time) {
        if (primary->branch.kind == Kind::Line) return {{primary->branch, primary->end == End::First}};
        std::vector<FaultPlace> behind;
        for (const int bus : at->looks_at) behind.push_back({{Kind::Bus, bus}});
        return behind;
    }
    std::vector<FaultPlace> places{{{Kind::Bus, at->bus}}};
    for (const auto& l : net.lines()) {
        const bool own = primary->branch == Ref{Kind::Line, l.id};
        if (!own && l.in_service && (l.bus_from == at->bus || l.bus_to == at->bus)) places.push_back({{Kind::Line, l.id}, l.bus_from == at->bus});
    }
    for (const auto& x : net.transformers_2w()) {
        const bool own = primary->branch == Ref{Kind::Transformer2W, x.id};
        if (own || !x.in_service || (x.bus_primary != at->bus && x.bus_secondary != at->bus)) continue;
        places.push_back({{Kind::Bus, x.bus_primary == at->bus ? x.bus_secondary : x.bus_primary}});
    }
    return places;
}

std::vector<RelayGroup> with_remotes(const std::vector<RelayGroup>& relays, const std::vector<int>& ids) {
    std::map<int, const RelayGroup*> index;
    for (const auto& rg : relays) index[rg.id] = &rg;
    std::vector<const RelayGroup*> wanted;
    const auto add = [&](int id) {
        const auto it = index.find(id);
        if (it != index.end() && std::find(wanted.begin(), wanted.end(), it->second) == wanted.end()) wanted.push_back(it->second);
    };
    for (const int id : ids) add(id);
    std::vector<RelayGroup> out;
    for (std::size_t i = 0; i < wanted.size(); ++i) { // grows on the way
        const RelayGroup& rg = *wanted[i];
        add(rg.pilot_scheme.remote_relay_group_id);
        for (const auto& d : rg.diff_elements) {
            add(d.remote_relay_group_id);
            add(d.second_remote_relay_group_id);
        }
        for (const auto& e : rg.oc_elements) if (e.polarization == PolarizationMethod::DualPolarized) add(e.polarizing_relay_group_id);
        out.push_back(rg);
    }
    return out;
}

bool worse(const PairResult& a, const PairResult& b) {
    const auto rank = [](PairVerdict v) {
        switch (v) {
            case PairVerdict::PrimarySilent: return 0;
            case PairVerdict::BothSilent: return 1;
            case PairVerdict::Overreach:
            case PairVerdict::Short: return 2;
            case PairVerdict::Unseen: return 3;
            case PairVerdict::Good: return 4;
            case PairVerdict::BackupSilent: return 5;
            case PairVerdict::NotInvolved: return 6;
        }
        return 6;
    };
    const auto micros = [](const PairResult& r) { return std::round(r.margin.value_or(0.0) * 1e6); }; // so that equal margins are equal
    return std::tuple(rank(a.verdict), micros(a)) < std::tuple(rank(b.verdict), micros(b));
}

bool tells_something(PairVerdict verdict) { return verdict != PairVerdict::BackupSilent && verdict != PairVerdict::NotInvolved; }

bool in_seconds(PairKind kind, const ElementPair& check) { return kind == PairKind::Time && check != kBackupSees; }

namespace {

/// One relay of a pair, with what its elements did.
struct Side {
    std::vector<MatrixElement> elements;
    const RelayGroupEvaluation* seen{nullptr};
    bool feeds{false};

    [[nodiscard]] const MatrixElement* element(const std::string& id) const {
        const auto it = std::find_if(elements.begin(), elements.end(), [&id](const auto& e) { return e.id == id; });
        return it == elements.end() ? nullptr : &*it;
    }
    /// What an element did, if it operates.
    [[nodiscard]] const ElementOperation* trip(const std::string& id) const {
        const auto* op = operation(*seen, id);
        return op && op->picked_up && op->relay_operate_time_sec ? op : nullptr;
    }
    /// The first to trip, of all elements or only of the zones of one relay.
    [[nodiscard]] const ElementOperation* first(const std::string* zones_of = nullptr) const {
        const ElementOperation* best = nullptr;
        for (const auto& e : elements) {
            if (e.reverse || e.needs_channel || (zones_of && (e.zone == 0 || e.device != *zones_of))) continue;
            const auto* op = trip(e.id);
            if (op && (!best || *op->relay_operate_time_sec < *best->relay_operate_time_sec)) best = op;
        }
        return best;
    }
};

PairResult judge_blocking(const ElementPair& check, const Side& front, const Side& back) {
    PairResult r;
    const auto* b = operation(*back.seen, check.backup);
    if (!b || !b->picked_up) return r; // a fault that the backup does not see needs no blocking
    r.backup_element = check.backup;
    r.backup_sec = b->relay_operate_time_sec;
    const auto* p = operation(*front.seen, check.primary);
    if (!p || !p->picked_up) {
        r.verdict = PairVerdict::PrimarySilent;
        return r;
    }
    r.primary_element = check.primary;
    r.primary_sec = p->relay_operate_time_sec;
    if (b->multiple_of_pickup > 0.0 && p->multiple_of_pickup > 0.0) r.margin = p->multiple_of_pickup / b->multiple_of_pickup;
    r.verdict = r.margin && *r.margin < 1.0 - 1e-9 ? PairVerdict::Short : PairVerdict::Good;
    return r;
}

PairResult judge_sight(const Side& back) {
    PairResult r;
    if (!back.feeds) return r;
    r.verdict = PairVerdict::Unseen;
    for (const auto& e : back.elements) {
        const auto* op = e.reverse || e.needs_channel ? nullptr : back.trip(e.id);
        if (!op || (r.margin && op->multiple_of_pickup <= *r.margin)) continue;
        r.verdict = PairVerdict::Good;
        r.margin = op->multiple_of_pickup;
        r.backup_element = e.id;
        r.backup_sec = op->relay_operate_time_sec;
    }
    return r;
}

PairResult judge_time(const ElementPair& check, Real min_margin_sec, const Side& front, const Side& back) {
    const bool any = check.primary == kAnyElement;
    const auto* p = any ? front.first() : front.trip(check.primary);
    const auto* b = check.backup == kAnyElement ? back.first() : back.trip(check.backup);
    const auto* primary = any ? nullptr : front.element(check.primary);
    const auto* backup = back.element(check.backup);
    const bool zone = primary && primary->zone > 0;

    PairResult r;
    if (p) {
        r.primary_element = p->element_id;
        r.primary_sec = p->relay_operate_time_sec;
    }
    if (b) {
        r.backup_element = b->element_id;
        r.backup_sec = b->relay_operate_time_sec;
    }
    if (zone && p) {
        const auto* faster = front.first(&primary->device);
        if (faster && *faster->relay_operate_time_sec < *p->relay_operate_time_sec - 1e-9) return {}; // another check is about this place
    }
    if (p && b) {
        r.margin = *r.backup_sec - *r.primary_sec;
        r.verdict = *r.margin < min_margin_sec - 1e-9 ? PairVerdict::Short : PairVerdict::Good;
    } else if (b && zone) {
        // Beyond the zone. That is wrong only if the backup's zone gets there before another zone has had its time.
        if (!backup || backup->zone == 0) return {};
        if (const auto* other = front.first(&primary->device)) {
            r.primary_element = other->element_id;
            r.primary_sec = other->relay_operate_time_sec;
            r.margin = *r.backup_sec - *r.primary_sec;
            if (*r.margin >= min_margin_sec - 1e-9) return {};
        }
        r.verdict = PairVerdict::Overreach;
    } else if (b) {
        r.verdict = PairVerdict::PrimarySilent;
    } else if (p) {
        r.verdict = back.feeds ? PairVerdict::BackupSilent : PairVerdict::NotInvolved;
    } else if (any) {
        r.verdict = front.feeds ? PairVerdict::BothSilent : PairVerdict::NotInvolved;
    }
    return r;
}

} // namespace

const ElementOperation* first_trip(const RelayGroup& relay, const RelayGroupEvaluation& seen) {
    Side s;
    s.elements = matrix_elements(relay, PairKind::Time);
    s.seen = &seen;
    return s.first();
}

std::vector<PairResult> judge(const PairKey& pair, const std::vector<ElementPair>& checks, Real min_margin_sec, const NetworkModel& net,
                              const std::vector<RelayGroup>& relays, const shortcircuit::FaultResult& fault, const std::vector<RelayGroupEvaluation>& seen) {
    std::vector<PairResult> out(checks.size());
    const auto side = [&](int id) {
        Side s;
        const auto it = std::find_if(seen.begin(), seen.end(), [id](const auto& e) { return e.relay_group_id == id; });
        const auto* relay = find_id(relays, id);
        if (it == seen.end() || !relay) return s;
        s.seen = &*it;
        s.elements = matrix_elements(*relay, pair.kind);
        const auto at = terminal_of(net, *relay);
        s.feeds = at && feeds_fault(net, fault, *relay, at->bus);
        return s;
    };
    const Side front = side(pair.primary_id), back = side(pair.backup_id);
    if (!front.seen || !back.seen) return out;
    for (std::size_t i = 0; i < checks.size(); ++i) {
        out[i] = pair.kind == PairKind::Blocking ? judge_blocking(checks[i], front, back)
                 : checks[i] == kBackupSees      ? judge_sight(back)
                                                 : judge_time(checks[i], min_margin_sec, front, back);
    }
    return out;
}

} // namespace vail::protection
