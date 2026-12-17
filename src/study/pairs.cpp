#include "search_common.hpp"

#include <vail/study/coverage.hpp>
#include <vail/study/pairs.hpp>

#include <vail/core/parallel.hpp>
#include <vail/edit/relay_edit.hpp>
#include <vail/protection/coordination.hpp>
#include <vail/protection/pairs.hpp>
#include <vail/protection/stepped_event.hpp>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <functional>
#include <map>
#include <set>

namespace vail::study {

namespace {

using protection::RelayGroup;
using shortcircuit::FaultLocationKind;
using shortcircuit::FaultType;

/// Percent along a line from the near end, then closer together around the worst of them.
constexpr std::array<Real, 11> kPercents{1.0, 10.0, 20.0, 30.0, 40.0, 50.0, 60.0, 70.0, 80.0, 90.0, 99.0};
constexpr std::array<Real, 2> kFiner{3.0, 1.0}; // steps, each time from two to either side
constexpr std::size_t kRefined = 3;             // outages that get the finer steps, for each check and type of fault
constexpr Real kEdge = 0.7;                     // how closely the end of a zone is found, in percent

template <class T>
const T* find_id(const std::vector<T>& items, int id) {
    const auto it = std::find_if(items.begin(), items.end(), [id](const T& t) { return t.id == id; });
    return it == items.end() ? nullptr : &*it;
}

template <class T>
int next_id(const std::vector<T>& all) {
    int id = 1;
    for (const auto& e : all) id = std::max(id, e.id + 1);
    return id;
}

std::vector<protection::MatrixElement> elements_of(const edit::Study& study, int relay, PairKind kind) {
    const auto* rg = find_id(study.relay_groups, relay);
    return rg ? protection::matrix_elements(*rg, kind) : std::vector<protection::MatrixElement>();
}
const protection::MatrixElement* element_in(const std::vector<protection::MatrixElement>& all, const std::string& id) {
    const auto it = std::find_if(all.begin(), all.end(), [&id](const auto& e) { return e.id == id; });
    return it == all.end() ? nullptr : &*it;
}
/// The cells of the matrix with any element on one side or both, and whether the backup sees the faults.
std::vector<ElementPair> with_any(const std::vector<protection::MatrixElement>& rows, const std::vector<protection::MatrixElement>& columns) {
    std::vector<ElementPair> out{protection::kWholeRelay};
    for (const auto& e : columns) out.push_back({protection::kAnyElement, e.id});
    for (const auto& e : rows) out.push_back({e.id, protection::kAnyElement});
    out.push_back(protection::kBackupSees);
    return out;
}

/// A pair with everything that testing it takes.
struct Tester {
    PairKey key;
    std::vector<ElementPair> checks;
    std::vector<std::array<bool, kPairFaults.size()>> types; // by check: which faults test it
    std::vector<std::pair<bool, bool>> zones;                // by check: whether the two elements are zones
    Real min_margin{0.3};
    std::vector<protection::FaultPlace> places;
    std::vector<RelayGroup> involved;
    bool one_voltage{false}; // both relays, so that their currents compare
    bool from_power_flow{false};

    [[nodiscard]] bool uses(std::size_t type) const {
        return std::any_of(types.begin(), types.end(), [type](const auto& t) { return t[type]; });
    }
};

Tester tester_for(const edit::Study& study, const PairSettings& pair) {
    Tester t;
    t.key = pair.key();
    t.checks = matrix_of(study, pair);
    const auto rows = elements_of(study, t.key.primary_id, t.key.kind), columns = elements_of(study, t.key.backup_id, t.key.kind);
    for (const auto& check : t.checks) {
        t.types.push_back(faults_of(study, t.key, check));
        const auto *p = element_in(rows, check.primary), *b = element_in(columns, check.backup);
        t.zones.emplace_back(p && p->zone > 0, b && b->zone > 0);
    }
    t.min_margin = margin_of(study.cases, pair);
    t.places = protection::fault_places(study.network, study.relay_groups, t.key);
    t.involved = protection::with_remotes(study.relay_groups, {t.key.primary_id, t.key.backup_id});
    const auto kv = [&study](int relay) {
        const auto at = protection::terminal_of(study.network, *find_id(study.relay_groups, relay));
        return at ? study.network.bus_by_id(at->bus).base_kv : 0.0;
    };
    t.from_power_flow = study.cases.coordination.from_power_flow;
    t.one_voltage = kv(t.key.primary_id) == kv(t.key.backup_id);
    return t;
}

FaultSetup fault_at(const protection::FaultPlace& place, Real percent, FaultType type, bool from_power_flow) {
    FaultSetup f;
    f.type = type;
    f.from_power_flow = from_power_flow;
    if (place.at.kind == Kind::Bus) {
        f.bus_id = place.at.id;
    } else {
        f.where = FaultLocationKind::SlidingLine;
        f.line_id = place.at.id;
        f.percent = place.from_near ? percent : 100.0 - percent;
    }
    return f;
}

std::vector<protection::RelayGroupEvaluation> relays_in(const Tester& t, const NetworkModel& net, const shortcircuit::FaultResult& fault) {
    return protection::ProtectionEngine::evaluate_relays(net, t.involved, fault);
}

/// The backup's current as part of the primary's: zero sequence for one phase to ground, or else the highest phase.
std::optional<Real> share_of(const Tester& t, const std::vector<protection::RelayGroupEvaluation>& seen, FaultType type) {
    if (!t.one_voltage) return std::nullopt;
    const auto amps = [&](int id) {
        const auto it = std::find_if(seen.begin(), seen.end(), [id](const auto& s) { return s.relay_group_id == id; });
        if (it == seen.end()) return 0.0;
        if (type >= FaultType::LG_A && type <= FaultType::LG_C) return std::abs(it->i_012_amps.v0);
        return std::max({std::abs(it->i_abc_amps.a), std::abs(it->i_abc_amps.b), std::abs(it->i_abc_amps.c)});
    };
    const Real primary = amps(t.key.primary_id), backup = amps(t.key.backup_id);
    return primary > 1.0 ? std::optional(backup / primary) : std::nullopt;
}

/// The worst first. Between equal margins, the backup that comes closest to reaching past the primary's zone, or that sees
/// the least of the line.
bool worse_for(const ElementPair& check, const Tried& a, const Tried& b) {
    if (protection::worse(a.result, b.result)) return true;
    if (protection::worse(b.result, a.result)) return false;
    const auto spare = [&check](const Tried& t) {
        if (check == protection::kBackupSees) return t.backup_reach.value_or(0.0);
        return t.primary_reach && t.backup_reach ? *t.primary_reach - *t.backup_reach : 0.0;
    };
    return spare(a) < spare(b);
}

using Testers = std::vector<const Tester*>;

/// How far from the primary a fault on its line is, in percent.
Real near_of(const Tester& t, const FaultSetup& f) {
    return !t.places.empty() && t.places.front().from_near ? f.percent : 100.0 - f.percent;
}

/// The worst of some faults, by tester and by check.
struct Worst {
    std::vector<std::vector<std::optional<Tried>>> of;
    explicit Worst(const Testers& testers) {
        for (const Tester* t : testers) of.emplace_back(t->checks.size());
    }
};

/// Solve one fault for several pairs, and keep it for the checks that do worse than before. Returns what each element did:
/// two places with the same answer have no end of a zone between them. `near_pct` is how far along the line it is, if that
/// should count for the reach of zones.
std::string test(const Testers& testers, const NetworkModel& net, const FaultSetup& fault, std::size_t type, std::optional<Real> near_pct, Worst& worst) {
    const auto solved = solve_in(net, fault);
    std::string state;
    if (!solved.success) return state;
    for (std::size_t i = 0; i < testers.size(); ++i) {
        const Tester& t = *testers[i];
        if (!t.uses(type)) continue;
        const auto seen = relays_in(t, net, solved);
        const auto results = protection::judge(t.key, t.checks, t.min_margin, net, t.involved, solved, seen);
        const auto share = share_of(t, seen, fault.type);
        const auto trips = [&](int relay, const std::string& element) {
            for (const auto& s : seen) {
                if (s.relay_group_id != relay) continue;
                for (const auto& op : s.element_ops) {
                    if (op.element_id == element) return op.picked_up;
                }
            }
            return false;
        };
        for (std::size_t c = 0; c < t.checks.size(); ++c) {
            if (!t.types[c][type]) continue;
            auto& kept = worst.of[i][c];
            const PairResult& r = results[c];
            state += static_cast<char>('0' + static_cast<int>(r.verdict));
            state += r.primary_element + "/" + r.backup_element + ";";
            // Between zones the margin is the same all the way. The end of what the backup sees is where it gets close.
            const bool farther = near_pct && t.zones[c].first && t.zones[c].second && r.verdict == PairVerdict::Good;
            if (!kept) {
                kept = Tried{{}, fault, r, {}, {}, share};
            } else if (protection::worse(r, kept->result) || (farther && *near_pct > near_of(t, kept->fault) && !protection::worse(kept->result, r))) {
                kept->fault = fault;
                kept->result = r;
                kept->share = share;
            }
            const auto reach = [&](bool zone, int relay, const std::string& element, std::optional<Real>& to) {
                if (!zone) return;
                const bool on = trips(relay, element);
                state += on ? '+' : '-';
                if (near_pct) to = std::max(to.value_or(0.0), on ? *near_pct : 0.0);
            };
            reach(t.zones[c].first, t.key.primary_id, t.checks[c].primary, kept->primary_reach);
            reach(t.zones[c].second, t.key.backup_id, t.checks[c].backup, kept->backup_reach);
            if (near_pct && t.checks[c] == protection::kBackupSees) {
                kept->backup_reach = std::max(kept->backup_reach.value_or(0.0), r.verdict == PairVerdict::Good ? *near_pct : 0.0);
            }
        }
    }
    return state;
}

/// Faults along a line, closer together wherever something changes: margins jump where a zone ends.
void walk(const Testers& testers, const NetworkModel& net, const protection::FaultPlace& place, std::size_t type, Real r_ohm, Worst& worst) {
    const auto at = [&](Real percent) {
        FaultSetup f = fault_at(place, percent, kPairFaults[type], testers.front()->from_power_flow);
        f.r_ohm = r_ohm;
        return test(testers, net, f, type, r_ohm == 0.0 ? std::optional(percent) : std::nullopt, worst);
    };
    const std::function<void(Real, const std::string&, Real, const std::string&)> between = [&](Real low, const std::string& a, Real high, const std::string& b) {
        if (a == b || high - low <= kEdge) return;
        const Real middle = (low + high) / 2.0;
        const std::string m = at(middle);
        between(low, a, middle, m);
        between(middle, m, high, b);
    };
    std::string before;
    for (std::size_t i = 0; i < kPercents.size(); ++i) {
        std::string now = at(kPercents[i]);
        if (i > 0) between(kPercents[i - 1], before, kPercents[i], now);
        before = std::move(now);
    }
}

/// The worst place for each check of some pairs with the same primary.
Worst worst_places(const Testers& testers, const NetworkModel& net, std::size_t type, const CoordinationSetup& setup) {
    Worst worst(testers);
    if (std::none_of(testers.begin(), testers.end(), [type](const Tester* t) { return t->uses(type); })) return worst;
    const Real r_ohm = to_ground(kPairFaults[type]) ? setup.ground_r_ohm : 0.0;
    for (const auto& place : testers.front()->places) {
        if (!in_service(net, place.at)) continue;
        if (place.at.kind == Kind::Bus) {
            FaultSetup f = fault_at(place, 0.0, kPairFaults[type], testers.front()->from_power_flow);
            test(testers, net, f, type, std::nullopt, worst);
            f.r_ohm = r_ohm;
            if (r_ohm > 0.0) test(testers, net, f, type, std::nullopt, worst);
            continue;
        }
        walk(testers, net, place, type, 0.0, worst);
        if (r_ohm > 0.0) walk(testers, net, place, type, r_ohm, worst);
        if (setup.far_end_open && testers.front()->key.kind == PairKind::Time) {
            FaultSetup f = fault_at(place, 100.0, kPairFaults[type], testers.front()->from_power_flow);
            f.where = place.from_near ? FaultLocationKind::LineEndTo : FaultLocationKind::LineEndFrom;
            test(testers, net, f, type, std::nullopt, worst);
        }
    }
    return worst;
}

/// Smaller steps around the worst place of one check.
void refine(const Tester& t, std::size_t check, const NetworkModel& net, std::size_t type, Tried& tried) {
    if (tried.fault.where != FaultLocationKind::SlidingLine || tried.result.verdict == PairVerdict::NotInvolved) return;
    Tester alone = t;
    alone.checks = {t.checks[check]};
    alone.types = {t.types[check]};
    alone.zones = {t.zones[check]};
    const Testers one{&alone};
    Worst worst(one);
    worst.of[0][0] = tried;
    for (const Real step : kFiner) {
        const FaultSetup middle = worst.of[0][0]->fault;
        for (const int i : {-2, -1, 1, 2}) {
            FaultSetup f = middle;
            f.percent += step * i;
            if (f.percent >= 0.5 && f.percent <= 99.5) test(one, net, f, type, std::nullopt, worst);
        }
    }
    tried = std::move(*worst.of[0][0]);
}

/// Pairs that the same faults test, so that each is solved once.
std::vector<std::vector<std::size_t>> grouped(const std::vector<std::optional<Tester>>& testers) {
    std::map<std::pair<int, PairKind>, std::vector<std::size_t>> groups;
    for (std::size_t i = 0; i < testers.size(); ++i) {
        if (testers[i]) groups[{testers[i]->key.primary_id, testers[i]->key.kind}].push_back(i);
    }
    std::vector<std::vector<std::size_t>> out;
    for (auto& [_, members] : groups) out.push_back(std::move(members));
    return out;
}

/// What can be tested of some pairs. A pair that cannot has no tester, and says why.
struct Prepared {
    std::vector<std::optional<Tester>> testers;
    std::vector<std::string> problems;
    std::array<bool, kPairFaults.size()> solvable{};
};
Prepared prepare(const edit::Study& study, const std::vector<Pair>& pairs) {
    Prepared p;
    for (std::size_t i = 0; i < kPairFaults.size(); ++i) p.solvable[i] = !data_missing(study.network, kPairFaults[i]);
    const bool none = std::none_of(p.solvable.begin(), p.solvable.end(), [](bool b) { return b; });
    for (const Pair& pair : pairs) {
        auto problem = pair_problem(study, pair.key());
        std::optional<Tester> t;
        if (!problem) {
            t = tester_for(study, pair.settings);
            if (t->checks.empty()) {
                problem = pair.settings.matrix.empty() && pair.key().kind == PairKind::Blocking ? "There is no element that looks in reverse, or none that overreaches."
                                                                                                : "Nothing is ticked in the trip matrix.";
            } else if (none) {
                problem = "Some data needed for faults is missing. Check Model lists it.";
            }
        }
        if (problem) t.reset();
        p.testers.push_back(std::move(t));
        p.problems.push_back(problem.value_or(""));
    }
    return p;
}

std::string signature_with(const edit::Study& study, const PairSettings& pair, const std::string& network) {
    const auto& setup = study.cases.coordination;
    std::string text = network + std::to_string(margin_of(study.cases, pair)) + kSearchVersion;
    text += std::to_string(setup.buses_out) + (setup.two_out ? "two" : "one") + (setup.far_end_open ? "open" : "closed") + (setup.from_power_flow ? "flow" : "flat") + std::to_string(setup.ground_r_ohm);
    for (const auto& cell : matrix_of(study, pair)) text += cell.primary + "/" + cell.backup + ";";
    return hash_of(text + relays_text(study, {pair.primary_id, pair.backup_id}));
}

std::string verdict_text(PairKind kind, const ElementPair& check, const PairResult& r) {
    const bool blocking = kind == PairKind::Blocking, sight = check == protection::kBackupSees;
    char number[64] = "";
    if (r.margin) std::snprintf(number, sizeof number, blocking ? "%.2f times as sensitive" : sight ? "the backup at %.2f times its pickup" : "a margin of %.3f s", *r.margin);
    switch (r.verdict) {
        case PairVerdict::PrimarySilent: return blocking ? "the fault not seen in reverse" : "only the backup operating";
        case PairVerdict::BothSilent: return "neither operating";
        case PairVerdict::Short:
        case PairVerdict::Good: return number;
        case PairVerdict::Overreach: return "the backup's zone reaching past the primary's";
        case PairVerdict::Unseen:
        case PairVerdict::BackupSilent: return "the backup not operating";
        case PairVerdict::NotInvolved: return blocking ? "nothing to block" : "the backup not involved";
    }
    return {};
}

template <class C>
auto* find_worst_case(C& cases, int pair_id, const ElementPair& check, FaultType type) {
    const auto it = std::find_if(cases.pair_cases.begin(), cases.pair_cases.end(),
                                 [&](const PairCase& c) { return c.pair_id == pair_id && !c.custom && c.check == check && c.type == type; });
    return it == cases.pair_cases.end() ? nullptr : &*it;
}

/// Worst cases have one of kPairFaults as their type.
bool type_is_on(const CoordinationSetup& setup, FaultType type) {
    const auto it = std::find(kPairFaults.begin(), kPairFaults.end(), type);
    return it == kPairFaults.end() || setup.fault_types[static_cast<std::size_t>(it - kPairFaults.begin())];
}

/// The order of checks in lists: by what they compare.
int order_of(const protection::MatrixElement* p, const protection::MatrixElement* b, const ElementPair& check) {
    if (check == protection::kWholeRelay) return 0;
    if (check == protection::kBackupSees) return 90;
    if (!p || !b || p->sees != b->sees) return 80;
    const bool ground = p->sees != protection::Sees::Phase;
    if (p->zone > 0 && b->zone > 0) return 10 + (ground ? 20 : 0) + std::min(p->zone, 3) * 4 + std::min(b->zone, 3);
    if (p->overcurrent && b->overcurrent) return ground ? 61 : 60;
    return 80;
}

} // namespace

std::optional<std::string> pair_problem(const edit::Study& study, const PairKey& key) {
    const auto* p = find_id(study.relay_groups, key.primary_id);
    const auto* b = find_id(study.relay_groups, key.backup_id);
    if (!p || !b) return "A relay of this pair is not in the model.";
    if (p->id == b->id) return "A pair needs two different relays.";
    if (key.kind == PairKind::Blocking && p->branch.kind != Kind::Line) return "Blocking is checked between the two ends of a line.";
    if (key.kind == PairKind::Blocking && branch_of(*p) != branch_of(*b)) return "Both relays should be on the same line to block each other.";
    if (!p->in_service) return p->name + " is out of service.";
    if (!b->in_service) return b->name + " is out of service.";
    return std::nullopt;
}

std::vector<Pair> pairs_of(const edit::Study& study) {
    std::map<PairKey, Pair> all;
    for (const auto& key : protection::find_pairs(study.network, study.relay_groups)) {
        Pair p;
        p.settings.primary_id = key.primary_id;
        p.settings.backup_id = key.backup_id;
        p.settings.kind = key.kind;
        p.found = true;
        all[key] = p;
    }
    for (const auto& s : study.cases.pairs) {
        if (!find_id(study.relay_groups, s.primary_id) || !find_id(study.relay_groups, s.backup_id)) continue;
        Pair& p = all[s.key()];
        p.settings = s;
        if (!p.found && s.off && !s.added) all.erase(s.key());
    }
    std::vector<Pair> out;
    for (auto& [_, p] : all) out.push_back(std::move(p));
    return out;
}

std::optional<Pair> pair_of(const edit::Study& study, const PairKey& key) {
    for (auto& p : pairs_of(study)) {
        if (p.key() == key) return p;
    }
    return std::nullopt;
}

std::vector<int> relays_at(const edit::Study& study, const StudyTerminal& terminal) {
    std::vector<int> ids;
    for (const auto& rg : study.relay_groups) {
        if (branch_of(rg) == terminal.branch && rg.end == terminal.end) ids.push_back(rg.id);
    }
    return ids;
}

std::vector<TerminalPairs> pairs_in(const edit::Study& study, const CaseStudy& in, const std::vector<Pair>& all) {
    std::vector<TerminalPairs> out;
    std::vector<std::vector<int>> relays;
    for (const auto& t : in.terminals) {
        out.push_back({t, {}});
        relays.push_back(relays_at(study, t));
    }
    const auto terminal_with = [&relays](int id) -> std::optional<std::size_t> {
        for (std::size_t i = 0; i < relays.size(); ++i) {
            if (std::find(relays[i].begin(), relays[i].end(), id) != relays[i].end()) return i;
        }
        return std::nullopt;
    };
    for (const Pair& p : all) {
        if (!p.on()) continue;
        auto at = terminal_with(p.settings.primary_id);
        if (!at) at = terminal_with(p.settings.backup_id);
        if (at) out[*at].pairs.push_back(p);
    }
    return out;
}

PairSettings& settings_for(Cases& cases, const PairKey& key) {
    for (auto& s : cases.pairs) {
        if (s.key() == key) return s;
    }
    PairSettings s;
    s.id = next_id(cases.pairs);
    s.primary_id = key.primary_id;
    s.backup_id = key.backup_id;
    s.kind = key.kind;
    cases.pairs.push_back(s);
    return cases.pairs.back();
}

void remove_pair(Cases& cases, const PairKey& key) {
    std::erase_if(cases.pairs, [&key](const PairSettings& s) { return s.key() == key; });
    std::erase_if(cases.pair_cases, [&cases](const PairCase& c) { return !find_id(cases.pairs, c.pair_id); });
}

void tidy_pairs(Cases& cases) {
    std::erase_if(cases.pairs, [&cases](const PairSettings& s) {
        PairSettings plain;
        plain.id = s.id;
        plain.primary_id = s.primary_id;
        plain.backup_id = s.backup_id;
        plain.kind = s.kind;
        return s == plain && std::none_of(cases.pair_cases.begin(), cases.pair_cases.end(), [&s](const auto& c) { return c.pair_id == s.id; });
    });
}

namespace {

/// Make a change that changes no result, so worst cases that were up to date stay that way.
template <class F>
void keep_searches(edit::Study& study, F change) {
    Cases& cases = study.cases;
    std::vector<PairSettings*> current;
    for (auto& s : cases.pairs) {
        if (!s.searched.empty() && !pair_problem(study, s.key()) && s.searched == signature_of(study, s)) current.push_back(&s);
    }
    std::vector<CoverageSettings*> covered;
    for (auto& s : cases.coverage) {
        if (!s.searched.empty() && s.searched == coverage_signature(study, s.relay_id)) covered.push_back(&s);
    }
    change();
    for (auto* s : current) s->searched = signature_of(study, *s);
    for (auto* s : covered) s->searched = coverage_signature(study, s->relay_id);
}

void follow_name(edit::Study& study, int relay_id, const std::string& from, const std::string& to) {
    Cases& cases = study.cases;
    for (auto& rg : study.relay_groups) {
        if (rg.id == relay_id) edit::rename_element(rg, from, to);
    }
    const auto follow = [&](std::string& name) {
        if (name == from) name = to;
    };
    for (auto& s : cases.pairs) {
        for (auto& cell : s.matrix) {
            if (s.primary_id == relay_id) follow(cell.primary);
            if (s.backup_id == relay_id) follow(cell.backup);
        }
    }
    for (auto& c : cases.pair_cases) {
        const auto* s = find_id(cases.pairs, c.pair_id);
        if (!s) continue;
        if (s->primary_id == relay_id) {
            follow(c.check.primary);
            if (c.accepted) follow(c.accepted->primary_element);
        }
        if (s->backup_id == relay_id) {
            follow(c.check.backup);
            if (c.accepted) follow(c.accepted->backup_element);
        }
    }
    for (auto& s : cases.coverage) {
        for (auto& c : s.worst) {
            if (s.relay_id == relay_id) follow(c.element);
        }
    }
}

RelayGroup* group_of(edit::Study& study, int id) {
    const auto it = std::find_if(study.relay_groups.begin(), study.relay_groups.end(), [id](const auto& rg) { return rg.id == id; });
    return it == study.relay_groups.end() ? nullptr : &*it;
}

std::vector<std::string> element_names(const RelayGroup& rg) {
    std::vector<std::string> out;
    for (const auto& e : rg.oc_elements) out.push_back(e.id);
    for (const auto& z : rg.distance_zones) out.push_back(z.id);
    for (const auto& d : rg.diff_elements) out.push_back(d.id);
    return out;
}

bool can_be_called(const RelayGroup& rg, const std::string& name) {
    return !edit::device_name_problem(name) && std::none_of(rg.devices.begin(), rg.devices.end(), [&name](const auto& d) { return d.id == name; }) &&
           std::ranges::none_of(element_names(rg), [&name](const auto& e) { return e.starts_with(name + "."); });
}

} // namespace

void rename_element(edit::Study& study, int relay_id, const std::string& from, const std::string& to) {
    keep_searches(study, [&] { follow_name(study, relay_id, from, to); });
}

bool add_device(edit::Study& study, int relay_id, const std::string& name) {
    RelayGroup* rg = group_of(study, relay_id);
    if (!rg || !can_be_called(*rg, name)) return false;
    keep_searches(study, [&] {
        if (rg->devices.empty()) {
            for (const auto& e : element_names(*rg)) follow_name(study, relay_id, e, name + "." + e);
        }
        protection::RelayDevice d;
        d.id = name;
        rg->devices.push_back(std::move(d));
    });
    return true;
}

bool rename_device(edit::Study& study, int relay_id, const std::string& from, const std::string& to) {
    RelayGroup* rg = group_of(study, relay_id);
    const auto d = rg ? std::find_if(rg->devices.begin(), rg->devices.end(), [&from](const auto& x) { return x.id == from; }) : std::vector<protection::RelayDevice>::iterator();
    if (!rg || d == rg->devices.end()) return false;
    if (from == to) return true;
    if (!can_be_called(*rg, to)) return false;
    keep_searches(study, [&] {
        for (const auto& e : edit::elements_in(*rg, from)) follow_name(study, relay_id, e, to + e.substr(from.size()));
        d->id = to;
    });
    return true;
}

std::optional<std::string> move_element(edit::Study& study, int relay_id, const std::string& element, const std::string& device) {
    RelayGroup* rg = group_of(study, relay_id);
    if (!rg || std::none_of(rg->devices.begin(), rg->devices.end(), [&device](const auto& d) { return d.id == device; })) return std::nullopt;
    const auto names = element_names(*rg);
    if (std::find(names.begin(), names.end(), element) == names.end()) return std::nullopt;
    const auto* from = rg->device_of(element);
    if (from && from->id == device) return element;
    const auto let_go = [&](auto& all) {
        for (auto& e : all) if (e.id == element || e.enabled_by == element) e.enabled_by.clear();
    };
    let_go(rg->oc_elements);
    let_go(rg->distance_zones);
    const std::string to = edit::free_element_name(*rg, device + "." + rg->short_name(element));
    rename_element(study, relay_id, element, to);
    return to;
}

void forget_missing_relays(edit::Study& study) {
    Cases& cases = study.cases;
    std::erase_if(cases.pairs, [&study](const PairSettings& s) {
        return !find_id(study.relay_groups, s.primary_id) || !find_id(study.relay_groups, s.backup_id);
    });
    std::erase_if(cases.pair_cases, [&cases](const PairCase& c) { return !find_id(cases.pairs, c.pair_id); });
    std::erase_if(cases.coverage, [&study](const CoverageSettings& s) { return !find_id(study.relay_groups, s.relay_id); });
}

std::vector<ElementPair> matrix_of(const edit::Study& study, const PairSettings& pair) {
    const auto rows = elements_of(study, pair.primary_id, pair.kind), columns = elements_of(study, pair.backup_id, pair.kind);
    if (rows.empty() || columns.empty()) return {};
    std::vector<std::pair<int, ElementPair>> ticked;
    const auto add = [&](const ElementPair& check, bool on) {
        for (const auto& change : pair.matrix) {
            if (change.primary == check.primary && change.backup == check.backup) on = change.on;
        }
        if (on) ticked.emplace_back(order_of(element_in(rows, check.primary), element_in(columns, check.backup), check), check);
    };
    for (const auto& row : rows) {
        for (const auto& column : columns) add({row.id, column.id}, protection::ticked_at_first(pair.kind, row, column));
    }
    if (pair.kind == PairKind::Time) {
        for (const auto& check : with_any(rows, columns)) add(check, protection::ticked_at_first(pair.kind, check));
    }
    std::stable_sort(ticked.begin(), ticked.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    std::vector<ElementPair> out;
    for (auto& [_, check] : ticked) out.push_back(std::move(check));
    return out;
}

void set_matrix(const edit::Study& study, PairSettings& pair, const std::vector<ElementPair>& ticked) {
    const auto rows = elements_of(study, pair.primary_id, pair.kind), columns = elements_of(study, pair.backup_id, pair.kind);
    pair.matrix.clear();
    if (rows.empty() || columns.empty()) return;
    const auto look = [&](const ElementPair& check, bool at_first) {
        const bool on = std::find(ticked.begin(), ticked.end(), check) != ticked.end();
        if (on != at_first) pair.matrix.push_back({check.primary, check.backup, on});
    };
    for (const auto& row : rows) {
        for (const auto& column : columns) look({row.id, column.id}, protection::ticked_at_first(pair.kind, row, column));
    }
    if (pair.kind == PairKind::Time) {
        for (const auto& check : with_any(rows, columns)) look(check, protection::ticked_at_first(pair.kind, check));
    }
}

std::string check_name(const edit::Study& study, const PairKey& key, const ElementPair& check) {
    if (check == protection::kWholeRelay) return "Whole relay";
    if (check == protection::kBackupSees) return "Backup sees the fault";
    if (key.kind == PairKind::Blocking) return check.primary + " blocks " + check.backup;
    const auto rows = elements_of(study, key.primary_id, key.kind), columns = elements_of(study, key.backup_id, key.kind);
    const auto *p = element_in(rows, check.primary), *b = element_in(columns, check.backup);
    if (p && b && p->sees == b->sees) {
        const bool ground = p->sees == protection::Sees::Ground;
        // Which relays, where they are recorded. In front, because the list may cut off the end.
        const auto zone = [](const protection::MatrixElement& e) { return (e.device.empty() ? "" : e.device + " ") + "Zone " + std::to_string(e.zone); };
        const auto who = [](const std::string& device, const char* side) { return device.empty() ? std::string(side) : device; };
        const std::string in = p->device.empty() && b->device.empty() ? "" : ", " + who(p->device, "primary") + " / " + who(b->device, "backup");
        if (p->zone > 0 && b->zone > 0) return zone(*p) + " / " + zone(*b) + (ground ? ", ground" : ", phase");
        if (p->overcurrent && b->overcurrent) return (ground ? "Ground overcurrent" : p->sees == protection::Sees::Negative ? "Negative sequence" : "Phase overcurrent") + in;
    }
    const auto name = [](const std::string& id) { return id == protection::kAnyElement ? std::string("any element") : id; };
    return "Own check, " + name(check.primary) + " / " + name(check.backup);
}

ByFault<bool> faults_of(const edit::Study& study, const PairKey& key, const ElementPair& check) {
    const auto rows = elements_of(study, key.primary_id, key.kind), columns = elements_of(study, key.backup_id, key.kind);
    const auto *p = element_in(rows, check.primary), *b = element_in(columns, check.backup);
    ByFault<bool> out{};
    for (std::size_t i = 0; i < out.size(); ++i) {
        out[i] = study.cases.coordination.fault_types[i] && protection::tested_with(p ? p->sees : protection::Sees::Everything, b ? b->sees : protection::Sees::Everything, kPairFaults[i]);
    }
    return out;
}

Real margin_of(const Cases& cases, const PairSettings& pair) { return pair.min_margin_sec.value_or(cases.coordination.min_margin_sec); }

std::vector<PairOutcome> evaluate_pairs(const edit::Study& study, const std::vector<Pair>& pairs, const std::atomic<bool>* stop) {
    const auto stopped = [stop] { return stop && stop->load(); };
    const Prepared ready = prepare(study, pairs);
    std::vector<PairOutcome> out(pairs.size());
    const bool searched = std::any_of(pairs.begin(), pairs.end(), [](const Pair& p) { return !p.settings.searched.empty(); });
    const std::string network = searched ? network_text(study.network) : std::string();
    for (std::size_t i = 0; i < pairs.size(); ++i) {
        out[i].key = pairs[i].key();
        out[i].problem = ready.problems[i];
        const auto& s = pairs[i].settings;
        out[i].searched = !s.searched.empty();
        out[i].unsolved = out[i].searched ? s.unsolved : 0;
        bool missing = false;
        for (std::size_t type = 0; type < kPairFaults.size(); ++type) missing |= study.cases.coordination.fault_types[type] && !s.searched_types[type];
        out[i].search_again = out[i].searched && (missing || s.searched != signature_with(study, s, network));
    }

    struct Job {
        std::size_t pair;
        const PairCase* of;
        PairCaseOutcome outcome;
    };
    std::vector<Job> jobs;
    for (std::size_t i = 0; i < pairs.size(); ++i) {
        for (const auto& c : study.cases.pair_cases) {
            if (pairs[i].settings.id == 0 || c.pair_id != pairs[i].settings.id) continue;
            const auto& t = ready.testers[i];
            if (!c.custom && !type_is_on(study.cases.coordination, c.type)) continue;
            if (!c.custom && t && std::find(t->checks.begin(), t->checks.end(), c.check) == t->checks.end()) continue;
            jobs.push_back({i, &c, {c.id, c.check, {}, {}, {}, {}}});
        }
    }
    in_parallel(jobs.size(), [&](std::size_t j) {
        Job& job = jobs[j];
        const auto& tester = ready.testers[job.pair];
        if (stopped()) return;
        if (!tester) {
            job.outcome.problem = ready.problems[job.pair];
            return;
        }
        const NetworkModel net = with_conditions(study.network, *job.of);
        const auto solved = solve(net, static_cast<const FaultSetup&>(*job.of));
        if (!solved.result) {
            job.outcome.problem = solved.problem;
            return;
        }
        const auto seen = relays_in(*tester, net, *solved.result);
        job.outcome.result = protection::judge(tester->key, {job.of->check}, tester->min_margin, net, tester->involved, *solved.result, seen).front();
        job.outcome.share = share_of(*tester, seen, job.of->type);
        if (job.of->accepted) job.outcome.changes = differences(tester->key.kind, job.of->check, *job.of->accepted, *job.outcome.result);
    });
    if (stopped()) return {};
    for (auto& job : jobs) out[job.pair].cases.push_back(std::move(job.outcome));
    return out;
}

std::vector<std::string> differences(PairKind kind, const ElementPair& check, const PairResult& was, const PairResult& now) {
    const bool numbers = was.margin && now.margin;
    if (was.verdict == now.verdict && numbers == (was.margin || now.margin) && (!numbers || std::abs(*was.margin - *now.margin) <= 0.001)) return {};
    const std::string before = verdict_text(kind, check, was), after = verdict_text(kind, check, now);
    if (before == after) return {};
    return {"It was accepted with " + before + " and now has " + after + "."};
}

std::vector<Ref> outages_near(const edit::Study& study, const PairKey& key, int buses_out) {
    const NetworkModel& net = study.network;
    const auto* primary = find_id(study.relay_groups, key.primary_id);
    const auto* backup = find_id(study.relay_groups, key.backup_id);
    const auto at = primary ? protection::terminal_of(net, *primary) : std::nullopt;
    if (!at || !backup) return {};
    return equipment_near(net, buses_of(*at), {branch_of(*primary), branch_of(*backup)}, buses_out);
}

int states_to_try(const edit::Study& study, const std::vector<Pair>& pairs) {
    std::map<std::pair<int, PairKind>, std::set<Ref>> groups;
    for (const auto& p : pairs) {
        const auto near = outages_near(study, p.key(), study.cases.coordination.buses_out);
        groups[{p.settings.primary_id, p.settings.kind}].insert(near.begin(), near.end());
    }
    std::size_t states = 0;
    for (const auto& [_, near] : groups) states += count_sets(near.size(), study.cases.coordination.two_out);
    return static_cast<int>(std::min<std::size_t>(states, 2'000'000'000));
}

std::vector<PairSearch> find_worst(const edit::Study& study, const std::vector<Pair>& pairs, Progress* progress) {
    Progress own;
    Progress& p = progress ? *progress : own;
    const Prepared ready = prepare(study, pairs);
    std::vector<PairSearch> out(pairs.size());
    const std::string network = network_text(study.network);
    for (std::size_t i = 0; i < pairs.size(); ++i) {
        out[i].key = pairs[i].key();
        out[i].problem = ready.problems[i];
        out[i].signature = signature_with(study, pairs[i].settings, network);
        out[i].types = study.cases.coordination.fault_types;
    }

    struct Job {
        std::vector<std::size_t> members;
        std::vector<Ref> outages;
        bool solved{false};
    };
    std::vector<Job> jobs;
    for (const auto& members : grouped(ready.testers)) {
        // Each pair leaves out its own backup's branch, so the same set can serve only some of them.
        std::map<std::vector<Ref>, std::vector<std::size_t>> sets;
        for (const std::size_t i : members) {
            for (auto& set : outage_sets(outages_near(study, out[i].key, study.cases.coordination.buses_out), study.cases.coordination.two_out)) sets[std::move(set)].push_back(i);
        }
        for (auto& [set, who] : sets) jobs.push_back({std::move(who), set, false});
    }
    p.done = 0;
    p.total = static_cast<int>(jobs.size());

    for (std::size_t i = 0; i < pairs.size(); ++i) {
        if (!ready.testers[i]) continue;
        for (const auto& check : ready.testers[i]->checks) out[i].checks.push_back({check, {}});
    }
    std::vector<std::vector<Worst>> found(jobs.size()); // by job and type
    in_parallel(jobs.size(), [&](std::size_t j) {
        if (p.stop) return;
        Job& job = jobs[j];
        const auto net = with_outages(study.network, job.outages, study.cases.coordination.from_power_flow);
        job.solved = net.has_value();
        if (!net) {
            ++p.done;
            return;
        }
        Testers testers;
        for (const std::size_t i : job.members) testers.push_back(&*ready.testers[i]);
        for (std::size_t type = 0; type < kPairFaults.size() && !p.stop; ++type) {
            found[j].push_back(ready.solvable[type] ? worst_places(testers, *net, type, study.cases.coordination) : Worst(testers));
        }
        ++p.done;
    });
    if (p.stop) return {};
    for (std::size_t j = 0; j < jobs.size(); ++j) {
        if (!jobs[j].solved) {
            for (const std::size_t i : jobs[j].members) {
                if (jobs[j].outages.empty()) out[i].problem = kNoPowerFlow;
                else out[i].unsolved.push_back(jobs[j].outages);
            }
            continue;
        }
        for (std::size_t type = 0; type < kPairFaults.size(); ++type) {
            for (std::size_t k = 0; k < jobs[j].members.size(); ++k) {
                auto& checks = found[j][type].of[k];
                for (std::size_t c = 0; c < checks.size(); ++c) {
                    if (!checks[c]) continue;
                    checks[c]->outages = jobs[j].outages;
                    out[jobs[j].members[k]].checks[c].tried[type].push_back(std::move(*checks[c]));
                }
            }
        }
        found[j].clear();
    }

    const auto rank = [](const ElementPair& check, std::vector<Tried>& all) {
        std::stable_sort(all.begin(), all.end(), [&check](const Tried& a, const Tried& b) { return worse_for(check, a, b); });
    };
    struct Finer {
        std::size_t pair, check, type;
    };
    std::vector<Finer> finer;
    for (std::size_t i = 0; i < out.size(); ++i) {
        for (std::size_t c = 0; c < out[i].checks.size(); ++c) {
            for (std::size_t type = 0; type < kPairFaults.size(); ++type) finer.push_back({i, c, type});
        }
    }
    in_parallel(finer.size(), [&](std::size_t job) {
        const auto [i, c, type] = finer[job];
        auto& all = out[i].checks[c].tried[type];
        rank(out[i].checks[c].check, all);
        std::size_t refined = 0;
        for (auto& t : all) {
            if (p.stop || refined == kRefined) break;
            if (ruled_out(pairs[i].settings, t.outages)) continue;
            refine(*ready.testers[i], c, *with_outages(study.network, t.outages, t.fault.from_power_flow), type, t);
            ++refined;
        }
        rank(out[i].checks[c].check, all);
    });
    if (p.stop) return {};
    return out;
}

const CheckSearch* PairSearch::of(const ElementPair& check) const {
    const auto it = std::find_if(checks.begin(), checks.end(), [&check](const auto& c) { return c.check == check; });
    return it == checks.end() ? nullptr : &*it;
}

std::string signature_of(const edit::Study& study, const PairSettings& pair) { return signature_with(study, pair, network_text(study.network)); }

const RuledOut* ruled_out(const PairSettings& pair, const std::vector<Ref>& outages) {
    for (const auto& r : pair.ruled_out) {
        if (same_outage(r.outages, outages)) return &r;
    }
    return nullptr;
}

void store_worst(edit::Study& study, const PairSearch& search) {
    if (!search.problem.empty()) return;
    PairSettings& pair = settings_for(study.cases, search.key);
    for (std::size_t type = 0; type < kPairFaults.size(); ++type) {
        pair.searched_types[type] = search.types[type] || (pair.searched_types[type] && pair.searched == search.signature);
    }
    pair.searched = search.signature;
    pair.unsolved = static_cast<int>(std::count_if(search.unsolved.begin(), search.unsolved.end(), [&pair](const auto& o) { return !ruled_out(pair, o); }));
    auto& cases = study.cases.pair_cases;
    std::erase_if(cases, [&](const PairCase& c) { return c.pair_id == pair.id && !c.custom && !c.fixed && !search.of(c.check); }); // not ticked any more
    for (const auto& [check, tried] : search.checks) {
        for (std::size_t type = 0; type < kPairFaults.size(); ++type) {
            if (!search.types[type]) continue; // what was found before stays
            PairCase* kept = find_worst_case(study.cases, pair.id, check, kPairFaults[type]);
            if (kept && kept->fixed) continue;
            const auto worst = std::find_if(tried[type].begin(), tried[type].end(), [&pair](const Tried& t) { return !ruled_out(pair, t.outages); });
            if (worst == tried[type].end() || !protection::tells_something(worst->result.verdict)) {
                if (kept) cases.erase(cases.begin() + (kept - cases.data()));
                continue;
            }
            if (!kept) {
                PairCase c;
                c.id = next_id(cases);
                c.pair_id = pair.id;
                c.check = check;
                cases.push_back(std::move(c));
                kept = &cases.back();
            }
            if (!same_outage(kept->outages, worst->outages)) {
                kept->accepted.reset();
                kept->notes.clear();
            }
            kept->outages = worst->outages;
            kept->name = outages_name(study.network, worst->outages);
            static_cast<FaultSetup&>(*kept) = worst->fault;
        }
    }
}

const PairCase* worst_of(const Cases& cases, const PairKey& key, const ElementPair& check, FaultType type) {
    for (const auto& s : cases.pairs) {
        if (s.key() == key) return find_worst_case(cases, s.id, check, type);
    }
    return nullptr;
}

int choose_worst(edit::Study& study, const PairKey& key, const ElementPair& check, FaultType type, const Case& conditions, const FaultSetup& fault) {
    const int pair = settings_for(study.cases, key).id;
    PairCase* c = find_worst_case(study.cases, pair, check, type);
    if (!c) {
        PairCase made;
        made.id = next_id(study.cases.pair_cases);
        made.pair_id = pair;
        made.check = check;
        study.cases.pair_cases.push_back(std::move(made));
        c = &study.cases.pair_cases.back();
    }
    const int id = c->id;
    static_cast<Case&>(*c) = conditions;
    c->id = id;
    static_cast<FaultSetup&>(*c) = fault;
    c->type = type;
    c->fixed = true;
    c->accepted.reset();
    if (c->name.empty()) c->name = outages_name(study.network, c->outages);
    return id;
}

void release_worst(Cases& cases, int case_id) {
    const auto* c = find_id(cases.pair_cases, case_id);
    if (!c || !c->fixed) return;
    const int pair = c->pair_id;
    std::erase_if(cases.pair_cases, [case_id](const PairCase& e) { return e.id == case_id; });
    for (auto& s : cases.pairs) {
        if (s.id == pair && !s.searched.empty()) s.searched = "released";
    }
}

void rule_out(Cases& cases, const PairKey& key, const std::vector<Ref>& outages, const std::string& note) {
    if (outages.empty()) return; // the base model can always happen
    PairSettings& pair = settings_for(cases, key);
    for (auto& r : pair.ruled_out) {
        if (!same_outage(r.outages, outages)) continue;
        r.note = note;
        return;
    }
    pair.ruled_out.push_back({outages, note});
    const int id = pair.id;
    const auto gone = std::erase_if(cases.pair_cases, [&](const PairCase& c) { return c.pair_id == id && !c.custom && !c.fixed && same_outage(c.outages, outages); });
    if (gone > 0) settings_for(cases, key).searched = "ruled out";
}

void bring_back(Cases& cases, const PairKey& key, const std::vector<Ref>& outages) {
    PairSettings& pair = settings_for(cases, key);
    if (std::erase_if(pair.ruled_out, [&](const RuledOut& r) { return same_outage(r.outages, outages); }) > 0 && !pair.searched.empty()) {
        pair.searched = "brought back";
    }
}

std::string outages_name(const NetworkModel& net, const std::vector<Ref>& outages) {
    std::string text;
    for (std::size_t i = 0; i < outages.size(); ++i) {
        if (i > 0) text += i + 1 == outages.size() ? " and " : ", ";
        text += name_of(net, outages[i]);
    }
    return text.empty() ? "Nothing out" : text + " out";
}

} // namespace vail::study
