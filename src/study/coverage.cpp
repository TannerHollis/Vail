#include <vail/study/coverage.hpp>

#include "search_common.hpp"

#include <vail/core/parallel.hpp>
#include <vail/protection/coordination.hpp>
#include <vail/protection/stepped_event.hpp>
#include <vail/study/run.hpp>

#include <algorithm>
#include <cmath>
#include <map>
#include <numbers>
#include <set>

namespace vail::study {

namespace {

using protection::RelayGroup;
using shortcircuit::FaultLocationKind;

constexpr std::array<Real, 13> kPercents{1.0, 5.0, 10.0, 20.0, 30.0, 40.0, 50.0, 60.0, 70.0, 80.0, 90.0, 95.0, 99.0};
constexpr Real kEdge = 0.25;      // how closely the end of the reach is found, in percent
constexpr Real kNoDelaySec = 0.1; // faster than this leaves no time for the breakers beyond the line
constexpr Real kMostLoad = 10.0;  // times the maximum load. Farther away than that does not matter

template <class T>
const T* find_id(const std::vector<T>& items, int id) {
    const auto it = std::find_if(items.begin(), items.end(), [id](const T& t) { return t.id == id; });
    return it == items.end() ? nullptr : &*it;
}

bool in_use(const RelayGroup& rg, const NetworkModel& net) { return rg.in_service && protection::branch_in_service(net, rg.branch); }

/// A relay with everything that looking at its reach takes.
struct Subject {
    int relay_id{0};
    std::vector<CoveringElement> elements;
    std::vector<CoveredLine> lines;
    std::vector<RelayGroup> involved; // the relay itself comes first
    bool from_power_flow{false};
};

std::string problem_of(const edit::Study& study, int relay_id) {
    const auto* rg = find_id(study.relay_groups, relay_id);
    if (!rg) return "The relay is not in the model.";
    if (!in_use(*rg, study.network)) return rg->name + " or what it protects is out of service.";
    if (covering_elements(*rg).empty()) return "No zone or overcurrent element looks into the line.";
    if (covered_lines(study, relay_id).empty()) return "There is no line to look at.";
    return {};
}

Subject subject(const edit::Study& study, int relay_id) {
    const auto& rg = *find_id(study.relay_groups, relay_id);
    return {relay_id, covering_elements(rg), covered_lines(study, relay_id), protection::with_remotes(study.relay_groups, {relay_id}), study.cases.coordination.from_power_flow};
}

/// Which elements see one fault.
std::vector<bool> seen_by(const Subject& s, const NetworkModel& net, const FaultSetup& fault) {
    std::vector<bool> out(s.elements.size());
    const auto solved = solve_in(net, fault);
    if (!solved.success) return out;
    const auto& relay = s.involved.front();
    for (const auto& ev : protection::ProtectionEngine::evaluate_relays(net, s.involved, solved)) {
        if (ev.relay_group_id != s.relay_id) continue;
        for (std::size_t i = 0; i < out.size(); ++i) {
            for (const auto& op : ev.element_ops) {
                if (op.element_id != s.elements[i].id || !op.picked_up) continue;
                const auto e = std::find_if(relay.oc_elements.begin(), relay.oc_elements.end(), [&op](const auto& o) { return o.id == op.element_id; });
                out[i] = !s.elements[i].high_set || (e != relay.oc_elements.end() && op.operating_quantity >= e->inst_pickup_sec_amps);
            }
        }
    }
    return out;
}

FaultSetup fault_on(const CoveredLine& line, Real percent, shortcircuit::FaultType type, bool from_power_flow) {
    FaultSetup f;
    f.type = type;
    f.from_power_flow = from_power_flow;
    f.where = FaultLocationKind::SlidingLine;
    f.line_id = line.line.id;
    f.percent = line.from_near ? percent : 100.0 - percent;
    return f;
}

/// How far each element sees along one line, for one type of fault: up to the first place that it misses. What it sees after
/// that is not reach. The far end of a parallel line, for one, is next to the relay itself.
std::vector<Real> walk(const Subject& s, const NetworkModel& net, const CoveredLine& line, shortcircuit::FaultType type) {
    std::map<Real, std::vector<bool>> known; // the elements share the faults
    const auto at = [&](Real percent, std::size_t element) {
        auto it = known.find(percent);
        if (it == known.end()) it = known.emplace(percent, seen_by(s, net, fault_on(line, percent, type, s.from_power_flow))).first;
        return static_cast<bool>(it->second[element]);
    };
    std::vector<Real> out(s.elements.size(), 0.0);
    for (std::size_t e = 0; e < out.size(); ++e) {
        std::size_t count = 0; // of the steps that are seen
        while (count < kPercents.size() && at(kPercents[count], e)) ++count;
        if (count == 0) continue;
        if (count == kPercents.size()) {
            out[e] = 100.0;
            continue;
        }
        Real low = kPercents[count - 1], high = kPercents[count];
        while (high - low > kEdge) {
            const Real middle = (low + high) / 2.0;
            (at(middle, e) ? low : high) = middle;
        }
        out[e] = low;
    }
    return out;
}

CoverageVerdict verdict_of(const CoveringElement& e, const CoveredLine& line, Real percent) {
    if (line.own) {
        if (percent <= 0.0) return CoverageVerdict::Nothing;
        if (percent >= 100.0) return e.stays_on_line ? CoverageVerdict::PastLine : CoverageVerdict::Good;
        return e.stays_on_line ? CoverageVerdict::Good : CoverageVerdict::Partly;
    }
    if (percent > 0.0 && e.stays_on_line) return CoverageVerdict::PastLine;
    return percent >= 100.0 ? CoverageVerdict::Beyond : CoverageVerdict::Good;
}

/// The reach of every element on one line with some equipment out. Nothing where no type of fault tests the element.
std::vector<std::optional<Reach>> reach_on(const Subject& s, const CoveredLine& line, const edit::Study& study, const NetworkModel& net,
                                           const std::vector<Ref>& outages, const ByFault<bool>& solvable, const std::atomic<bool>* stop) {
    std::vector<std::optional<Reach>> out(s.elements.size());
    const auto* there = find_id(net.lines(), line.line.id);
    if (!there || !there->in_service) return out;
    for (std::size_t type = 0; type < kPairFaults.size(); ++type) {
        if (!solvable[type] || !study.cases.coordination.fault_types[type] || (stop && stop->load())) continue;
        const auto tests = [&](const CoveringElement& e) { return protection::tested_with(e.sees, e.sees, kPairFaults[type]); };
        if (std::none_of(s.elements.begin(), s.elements.end(), tests)) continue;
        const auto percents = walk(s, net, line, kPairFaults[type]);
        for (std::size_t e = 0; e < out.size(); ++e) {
            if (!tests(s.elements[e])) continue;
            if (out[e] && (line.own ? percents[e] >= out[e]->percent : percents[e] <= out[e]->percent)) continue;
            out[e] = Reach{outages, percents[e], fault_on(line, std::clamp(percents[e], 1.0, 99.0), kPairFaults[type], s.from_power_flow), verdict_of(s.elements[e], line, percents[e])};
        }
    }
    return out;
}

ByFault<bool> solvable_types(const NetworkModel& net) {
    ByFault<bool> out{};
    for (std::size_t i = 0; i < out.size(); ++i) out[i] = !data_missing(net, kPairFaults[i]);
    return out;
}

std::vector<Ref> near_relay(const edit::Study& study, int relay_id) {
    const auto* rg = find_id(study.relay_groups, relay_id);
    const auto at = rg ? protection::terminal_of(study.network, *rg) : std::nullopt;
    if (!at) return {};
    return equipment_near(study.network, buses_of(*at), {branch_of(*rg)}, study.cases.coordination.buses_out);
}

/// Whether anything behind the relay feeds a fault in its line. Without that it has nothing to clear.
bool has_source_behind(const edit::Study& study, int relay_id, const NetworkModel& net) {
    const auto& rg = *find_id(study.relay_groups, relay_id);
    const auto at = protection::terminal_of(study.network, rg);
    if (!at) return false;
    std::set<int> live{at->bus};
    for (std::size_t before = 0; before != live.size();) {
        before = live.size();
        const auto join = [&live](std::initializer_list<int> buses) {
            if (std::any_of(buses.begin(), buses.end(), [&live](int b) { return live.contains(b); })) live.insert(buses);
        };
        for (const auto& l : net.lines()) if (l.in_service && Ref{Kind::Line, l.id} != branch_of(rg)) join({l.bus_from, l.bus_to});
        for (const auto& x : net.transformers_2w()) if (x.in_service && Ref{Kind::Transformer2W, x.id} != branch_of(rg)) join({x.bus_primary, x.bus_secondary});
        for (const auto& x : net.transformers_3w()) if (x.in_service && Ref{Kind::Transformer3W, x.id} != branch_of(rg)) join({x.bus_primary, x.bus_secondary, x.bus_tertiary});
    }
    const auto feeds = [&live](const auto& source) { return source.in_service && live.contains(source.bus_id); };
    return std::any_of(net.generators().begin(), net.generators().end(), feeds) || std::any_of(net.ibrs().begin(), net.ibrs().end(), feeds);
}

std::string signature_with(const edit::Study& study, int relay_id, const std::string& network) {
    const auto& setup = study.cases.coordination;
    std::string text = network + kSearchVersion + std::to_string(setup.buses_out) + (setup.two_out ? "two" : "one") + (setup.from_power_flow ? "flow" : "flat");
    for (const bool on : setup.fault_types) text += on ? '+' : '-';
    return hash_of(text + relays_text(study, {relay_id}));
}

CoverageSettings& settings_of(Cases& cases, int relay_id) {
    for (auto& s : cases.coverage) {
        if (s.relay_id == relay_id) return s;
    }
    cases.coverage.emplace_back().relay_id = relay_id;
    return cases.coverage.back();
}

// --- Load -------------------------------------------------------------------

/// Whether an element picks up for a balanced load, in either direction.
bool sees_load(const RelayGroup& rg, const std::string& id, Real amps, Real kv, Real angle_deg, int depth = 0) {
    const auto enabled = [&](const std::string& by) { return by.empty() || (depth < 8 && sees_load(rg, by, amps, kv, angle_deg, depth + 1)); };
    for (const auto& e : rg.oc_elements) {
        if (e.id != id) continue;
        return rg.uses(e) && e.quantity == protection::OCQuantity::PhaseMaxABC && e.pickup_sec_amps > 0.0 && e.transformers.known() &&
               amps >= e.pickup_sec_amps * e.transformers.ct_ratio() && enabled(e.enabled_by);
    }
    for (const auto& z : rg.distance_zones) {
        if (z.id != id) continue;
        if (!rg.uses(z) || z.loop_type != protection::DistanceLoopType::Phase21P || !z.transformers.known()) return false;
        if (amps < z.min_current_pct / 100.0 * z.transformers.ct_primary_amps) return false;
        const Real ohms = kv * 1000.0 / (std::numbers::sqrt3 * amps) * (z.in_primary_ohms ? 1.0 : z.transformers.z_ohms_pri_to_sec_factor());
        for (int step = -8; step <= 8; ++step) {
            const Complex load = std::polar(ohms, angle_deg * step / 8.0 * std::numbers::pi / 180.0);
            if (z.is_impedance_inside(load) || z.is_impedance_inside(-load)) return enabled(z.enabled_by);
        }
        return false;
    }
    return false;
}

std::vector<LoadRow> load_rows(const edit::Study& study, const RelayGroup& rg) {
    std::vector<LoadRow> out;
    const auto* line = rg.branch.kind != Kind::Line ? nullptr : find_id(study.network.lines(), rg.branch.id);
    if (!line || line->max_load_mva <= 0.0 || !study.cases.coordination.check_load) return out;
    const Real kv = study.network.bus_by_id(line->bus_from).base_kv;
    if (kv <= 0.0) return out;
    const Real most = line->max_load_mva * 1000.0 / (std::numbers::sqrt3 * kv);
    const auto add = [&](const std::string& id) {
        LoadRow row{id, {}, most};
        const auto sees = [&](Real times) { return sees_load(rg, id, times * most, kv * line->max_load_v_pu, line->max_load_angle_deg); };
        Real low = 0.0, high = 0.0;
        for (Real times = 0.05; times <= kMostLoad && high == 0.0; times *= 1.05) (sees(times) ? high : low) = times;
        while (high > 0.0 && high - low > 0.001) {
            const Real middle = (low + high) / 2.0;
            (sees(middle) ? high : low) = middle;
        }
        if (high > 0.0) row.percent = 100.0 * high;
        out.push_back(std::move(row));
    };
    // What only enables others may well pick up for load.
    for (const auto& z : rg.distance_zones) {
        if (rg.uses(z) && z.trips && z.loop_type == protection::DistanceLoopType::Phase21P) add(z.id);
    }
    for (const auto& e : rg.oc_elements) {
        if (rg.uses(e) && e.trips && e.quantity == protection::OCQuantity::PhaseMaxABC) add(e.id);
    }
    return out;
}

} // namespace

std::vector<CoveringElement> covering_elements(const RelayGroup& relay) {
    const auto all = protection::matrix_elements(relay, PairKind::Blocking); // with those that do not trip
    const auto looks_in = [&all](const std::string& id) {
        const auto it = std::find_if(all.begin(), all.end(), [&id](const auto& e) { return e.id == id; });
        return it == all.end() || it->reverse ? nullptr : &*it;
    };
    std::vector<CoveringElement> out;
    for (const auto& z : relay.distance_zones) {
        if (const auto* e = looks_in(z.id)) out.push_back({z.id, false, true, z.trips && (z.zone_number == 1 || z.delay_sec < kNoDelaySec), e->sees});
    }
    for (const auto& o : relay.oc_elements) {
        const auto* e = looks_in(o.id);
        if (!e) continue;
        const auto time = o.curve == protection::TCCCurveType::DefiniteTime ? o.compute_curve_time_sec(2.0) : std::nullopt;
        out.push_back({o.id, false, false, o.trips && time && *time < kNoDelaySec, e->sees});
        if (o.trips && o.inst_enabled && o.inst_pickup_sec_amps > 0.0) out.push_back({o.id, true, false, o.inst_delay_sec < kNoDelaySec, e->sees});
    }
    return out;
}

std::vector<CoveredLine> covered_lines(const edit::Study& study, int relay_id) {
    const auto* rg = find_id(study.relay_groups, relay_id);
    const auto at = rg ? protection::terminal_of(study.network, *rg) : std::nullopt;
    if (!at) return {};
    std::vector<CoveredLine> out;
    if (is_neutral(rg->end)) return {}; // it looks no way in particular
    if (rg->branch.kind == Kind::Line) out.push_back({rg->branch, rg->end == End::First, true});
    for (const auto& l : study.network.lines()) {
        const Ref ref{Kind::Line, l.id};
        if (!l.in_service || ref == branch_of(*rg)) continue;
        const auto seen = [&at](int bus) { return std::find(at->looks_at.begin(), at->looks_at.end(), bus) != at->looks_at.end(); };
        if (seen(l.bus_from) || seen(l.bus_to)) out.push_back({ref, seen(l.bus_from), false});
    }
    return out;
}

bool CoverageRow::good() const {
    if (!worst || worst->verdict == CoverageVerdict::Good || worst->verdict == CoverageVerdict::Beyond) return true;
    return worst->verdict != CoverageVerdict::PastLine && !zone;
}

std::optional<Real> max_load_ohms(const NetworkModel& net, const TransmissionLine& line) {
    const Real kv = net.bus_by_id(line.bus_from).base_kv;
    return line.max_load_mva > 0.0 && kv > 0.0 ? std::optional(kv * kv * line.max_load_v_pu / line.max_load_mva) : std::nullopt;
}

std::string coverage_signature(const edit::Study& study, int relay_id) { return signature_with(study, relay_id, network_text(study.network)); }

const CoverageSettings* coverage_of(const Cases& cases, int relay_id) {
    const auto it = std::find_if(cases.coverage.begin(), cases.coverage.end(), [relay_id](const auto& s) { return s.relay_id == relay_id; });
    return it == cases.coverage.end() ? nullptr : &*it;
}

std::vector<CoverageOutcome> evaluate_coverage(const edit::Study& study, const std::vector<int>& relays, const std::atomic<bool>* stop) {
    std::vector<CoverageOutcome> out(relays.size());
    const auto solvable = solvable_types(study.network);
    const bool any = std::any_of(study.cases.coverage.begin(), study.cases.coverage.end(), [](const auto& s) { return !s.searched.empty(); });
    const std::string network = any ? network_text(study.network) : std::string();
    in_parallel(relays.size(), [&](std::size_t i) {
        CoverageOutcome& o = out[i];
        o.relay_id = relays[i];
        o.problem = problem_of(study, relays[i]);
        if (!o.problem.empty() || (stop && stop->load())) return;
        o.load = load_rows(study, *find_id(study.relay_groups, relays[i]));
        const Subject s = subject(study, relays[i]);
        for (const auto& e : s.elements) {
            for (const auto& line : s.lines) o.rows.push_back({e.id, e.high_set, line, {}, e.zone});
        }
        const auto* stored = coverage_of(study.cases, relays[i]);
        if (!stored || stored->searched.empty()) return;
        o.searched = true;
        o.unsolved = stored->unsolved;
        o.search_again = stored->searched != signature_with(study, relays[i], network);
        std::map<std::pair<std::vector<Ref>, Ref>, std::vector<std::optional<Reach>>> solved; // the elements share these
        for (std::size_t r = 0; r < o.rows.size(); ++r) {
            CoverageRow& row = o.rows[r];
            const auto c = std::find_if(stored->worst.begin(), stored->worst.end(), [&row](const auto& w) { return row.is(w); });
            if (c == stored->worst.end()) continue;
            const std::pair key{c->outages, row.line.line};
            auto it = solved.find(key);
            if (it == solved.end()) {
                const auto net = with_outages(study.network, c->outages, s.from_power_flow);
                it = solved.emplace(key, net ? reach_on(s, row.line, study, *net, c->outages, solvable, stop) : std::vector<std::optional<Reach>>(s.elements.size())).first;
            }
            row.worst = it->second[r / s.lines.size()];
        }
    });
    return out;
}

int coverage_states(const edit::Study& study, const std::vector<int>& relays) {
    std::size_t states = 0;
    for (const int id : relays) {
        if (problem_of(study, id).empty()) states += count_sets(near_relay(study, id).size(), study.cases.coordination.two_out);
    }
    return static_cast<int>(std::min<std::size_t>(states, 2'000'000'000));
}

std::vector<CoverageSearch> find_coverage(const edit::Study& study, const std::vector<int>& relays, Progress* progress) {
    Progress own;
    Progress& p = progress ? *progress : own;
    std::vector<CoverageSearch> out(relays.size());
    std::vector<Subject> subjects(relays.size());
    struct Job {
        std::size_t relay;
        std::vector<Ref> outages;
        std::vector<std::vector<std::optional<Reach>>> found; // by line and element
        bool solved{true};
    };
    std::vector<Job> jobs;
    const std::string network = network_text(study.network);
    for (std::size_t i = 0; i < relays.size(); ++i) {
        out[i].relay_id = relays[i];
        out[i].problem = problem_of(study, relays[i]);
        out[i].signature = signature_with(study, relays[i], network);
        if (!out[i].problem.empty()) continue;
        subjects[i] = subject(study, relays[i]);
        for (const auto& e : subjects[i].elements) {
            for (const auto& line : subjects[i].lines) out[i].rows.push_back({{e.id, e.high_set, line, {}, e.zone}, {}});
        }
        for (auto& set : outage_sets(near_relay(study, relays[i]), study.cases.coordination.two_out)) jobs.push_back({i, std::move(set), {}, true});
    }
    p.done = 0;
    p.total = static_cast<int>(jobs.size());
    const auto solvable = solvable_types(study.network);
    in_parallel(jobs.size(), [&](std::size_t j) {
        if (p.stop) return;
        Job& job = jobs[j];
        const Subject& s = subjects[job.relay];
        const auto net = with_outages(study.network, job.outages, s.from_power_flow);
        job.solved = net.has_value();
        if (!net || (!job.outages.empty() && !has_source_behind(study, s.relay_id, *net))) {
            job.found.resize(s.lines.size(), std::vector<std::optional<Reach>>(s.elements.size()));
            ++p.done;
            return;
        }
        for (const auto& line : s.lines) job.found.push_back(reach_on(s, line, study, *net, job.outages, solvable, &p.stop));
        ++p.done;
    });
    if (p.stop) return {};
    for (auto& job : jobs) {
        if (!job.solved && job.outages.empty()) out[job.relay].problem = kNoPowerFlow;
        else if (!job.solved) out[job.relay].unsolved.push_back(job.outages);
        auto& rows = out[job.relay].rows;
        const std::size_t lines = subjects[job.relay].lines.size();
        for (std::size_t r = 0; r < rows.size(); ++r) {
            if (auto& reach = job.found[r % lines][r / lines]) rows[r].tried.push_back(std::move(*reach));
        }
    }
    for (auto& search : out) {
        for (auto& [row, tried] : search.rows) {
            // Nothing out comes first among those that are as good as the same.
            const auto step = [](const Reach& r) { return std::round(2.0 * r.percent); };
            std::stable_sort(tried.begin(), tried.end(), [&step, least = row.line.own](const Reach& a, const Reach& b) { return least ? step(a) < step(b) : step(a) > step(b); });
        }
    }
    return out;
}

const RuledOut* ruled_out(const CoverageSettings& coverage, const std::vector<Ref>& outages) {
    for (const auto& r : coverage.ruled_out) {
        if (same_outage(r.outages, outages)) return &r;
    }
    return nullptr;
}

void store_coverage(edit::Study& study, const CoverageSearch& search) {
    if (!search.problem.empty()) return;
    CoverageSettings& s = settings_of(study.cases, search.relay_id);
    s.searched = search.signature;
    s.unsolved = static_cast<int>(std::count_if(search.unsolved.begin(), search.unsolved.end(), [&s](const auto& o) { return !ruled_out(s, o); }));
    s.worst.clear();
    for (const auto& [row, tried] : search.rows) {
        const auto worst = std::find_if(tried.begin(), tried.end(), [&s](const Reach& r) { return !ruled_out(s, r.outages); });
        if (worst != tried.end()) s.worst.push_back({row.element, row.high_set, row.line.line, worst->outages});
    }
}

void rule_out(Cases& cases, int relay_id, const std::vector<Ref>& outages, const std::string& note) {
    if (outages.empty()) return; // the base model can always happen
    CoverageSettings& s = settings_of(cases, relay_id);
    for (auto& r : s.ruled_out) {
        if (!same_outage(r.outages, outages)) continue;
        r.note = note;
        return;
    }
    s.ruled_out.push_back({outages, note});
    if (std::erase_if(s.worst, [&outages](const CoverageCase& c) { return same_outage(c.outages, outages); }) > 0) s.searched = "ruled out";
}

void bring_back(Cases& cases, int relay_id, const std::vector<Ref>& outages) {
    CoverageSettings& s = settings_of(cases, relay_id);
    if (std::erase_if(s.ruled_out, [&](const RuledOut& r) { return same_outage(r.outages, outages); }) > 0 && !s.searched.empty()) s.searched = "brought back";
}

} // namespace vail::study
