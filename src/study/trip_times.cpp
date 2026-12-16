#include <vale/study/trip_times.hpp>

#include <vale/protection/coordination.hpp>
#include <vale/protection/stepped_event.hpp>
#include <vale/study/run.hpp>
#include <vale/study/trajectory.hpp>

#include <algorithm>

namespace vale::study {

namespace {

constexpr Real kClosest = 0.2; // how closely a place where something changes is found, in percent

template <class T>
const T* find_id(const std::vector<T>& items, int id) {
    const auto it = std::find_if(items.begin(), items.end(), [id](const T& t) { return t.id == id; });
    return it == items.end() ? nullptr : &*it;
}

std::optional<Trip> trip_of(const TimedElement& wanted, const std::vector<protection::RelayGroup>& relays, const std::vector<protection::RelayGroupEvaluation>& seen) {
    const auto ev = std::find_if(seen.begin(), seen.end(), [&](const auto& e) { return e.relay_group_id == wanted.relay_id; });
    const auto* relay = find_id(relays, wanted.relay_id);
    if (ev == seen.end() || !relay) return std::nullopt;
    if (wanted.element.empty()) return ev->will_trip ? std::optional(Trip{ev->fastest_relay_time_sec, ev->fastest_element_id}) : std::nullopt;
    const protection::ElementOperation* op = nullptr;
    if (wanted.element == protection::kAnyElement) {
        op = protection::first_trip(*relay, *ev);
    } else {
        const auto it = std::find_if(ev->element_ops.begin(), ev->element_ops.end(), [&](const auto& o) { return o.element_id == wanted.element; });
        op = it == ev->element_ops.end() ? nullptr : &*it;
    }
    if (!op || !op->picked_up || !op->relay_operate_time_sec) return std::nullopt;
    return Trip{*op->relay_operate_time_sec, op->element_id};
}

/// Whether nothing starts, stops or takes over between two places.
bool alike(const PlaceTimes& a, const PlaceTimes& b) {
    const auto same = [](const std::optional<Trip>& x, const std::optional<Trip>& y) { return x.has_value() == y.has_value() && (!x || x->element == y->element); };
    return a.judged.verdict == b.judged.verdict && std::equal(a.trips.begin(), a.trips.end(), b.trips.begin(), b.trips.end(), same);
}

} // namespace

std::vector<PathLine> path_to(const NetworkModel& net, const protection::RelayGroup* relay, int line_id) {
    const auto* line = find_id(net.lines(), line_id);
    if (!line) return {};
    if (!relay) return {{line_id, true}};
    std::vector<PathLine> path;
    const auto at = protection::terminal_of(net, *relay);
    const bool leads_there = at && !relay->is_transformer && relay->branch_id != line_id && (line->bus_from == at->remote_bus || line->bus_to == at->remote_bus);
    if (leads_there) path.push_back({relay->branch_id, relay->at_from_terminal});
    path.push_back({line_id, counts_from_first_bus(net, *relay, line_id)});
    return path;
}

std::optional<std::vector<PathLine>> follow(const NetworkModel& net, const std::vector<int>& line_ids) {
    std::vector<const TransmissionLine*> lines;
    for (const int id : line_ids) {
        lines.push_back(find_id(net.lines(), id));
        if (!lines.back()) return std::nullopt;
    }
    if (lines.empty()) return std::nullopt;
    std::vector<PathLine> path{{lines[0]->id, true}};
    int at = lines[0]->bus_to;
    for (std::size_t i = 1; i < lines.size(); ++i) {
        const auto touches = [&](int bus) { return lines[i]->bus_from == bus || lines[i]->bus_to == bus; };
        if (i == 1 && !touches(at)) { // the first one the other way around
            path[0].from_first = false;
            at = lines[0]->bus_from;
        }
        if (!touches(at)) return std::nullopt;
        path.push_back({lines[i]->id, lines[i]->bus_from == at});
        at = path.back().from_first ? lines[i]->bus_to : lines[i]->bus_from;
    }
    return path;
}

std::vector<LineTimes> times_along(const NetworkModel& net, const std::vector<protection::RelayGroup>& relays, const TimesRequest& request) {
    std::vector<int> ids;
    for (const auto& e : request.elements) ids.push_back(e.relay_id);
    if (request.check) ids.insert(ids.end(), {request.check->key.primary_id, request.check->key.backup_id});
    const auto involved = protection::with_remotes(relays, ids);
    const NetworkModel with = with_conditions(net, request.fault);

    std::vector<LineTimes> out;
    for (const PathLine& line : request.path) {
        LineTimes& times = out.emplace_back(LineTimes{line, {}});
        FaultSetup fault = request.fault;
        fault.where = shortcircuit::FaultLocationKind::SlidingLine;
        fault.line_id = line.line_id;
        const auto* primary = request.check ? find_id(relays, request.check->key.primary_id) : nullptr;
        const bool judged = primary && !primary->is_transformer && primary->branch_id == line.line_id;
        const auto solve_at = [&](const std::vector<Real>& percents) {
            std::vector<Real> from_first = percents;
            if (!line.from_first) for (Real& p : from_first) p = 100.0 - p;
            const auto solved = solve_along(with, fault, from_first);
            if (!solved.result) return false;
            for (std::size_t i = 0; i < percents.size(); ++i) {
                const auto& result = (*solved.result)[i];
                const auto seen = protection::ProtectionEngine::evaluate_relays(with, involved, result);
                PlaceTimes place{percents[i], {}, {}};
                for (const auto& e : request.elements) place.trips.push_back(trip_of(e, involved, seen));
                if (judged) place.judged = protection::judge(request.check->key, {request.check->check}, request.check->min_margin_sec, with, involved, result, seen).front();
                times.places.push_back(std::move(place));
            }
            std::sort(times.places.begin(), times.places.end(), [](const auto& a, const auto& b) { return a.percent < b.percent; });
            return true;
        };
        std::vector<Real> next{1.0};
        for (Real p = 5.0; p < 99.0; p += 5.0) next.push_back(p);
        next.push_back(99.0);
        while (!next.empty() && solve_at(next)) {
            next.clear();
            for (std::size_t i = 0; i + 1 < times.places.size(); ++i) {
                const auto& a = times.places[i];
                const auto& b = times.places[i + 1];
                if (b.percent - a.percent > kClosest && !alike(a, b)) next.push_back(0.5 * (a.percent + b.percent));
            }
        }
    }
    return out;
}

} // namespace vale::study
