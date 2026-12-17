#include <vail/study/results.hpp>

#include <vail/core/parallel.hpp>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <set>

namespace vail::study {

namespace {

template <class T>
const T* find_id(const std::vector<T>& items, int id) {
    const auto it = std::find_if(items.begin(), items.end(), [id](const T& t) { return t.id == id; });
    return it == items.end() ? nullptr : &*it;
}

std::string text(Real value, int decimals) {
    char buffer[64];
    std::snprintf(buffer, sizeof buffer, "%.*f", decimals, value);
    return buffer;
}

std::string bus_name(const NetworkModel& net, int id) {
    const auto* b = find_id(net.buses(), id);
    return "bus " + std::to_string(id) + (b && !b->name.empty() ? " " + b->name : "");
}

std::string branch_name(const NetworkModel& net, Ref ref) {
    const auto name = [&ref](const auto& items) {
        const auto* e = find_id(items, ref.id);
        return e ? e->name : std::string();
    };
    const std::string found = ref.kind == Kind::Line ? name(net.lines()) : name(net.transformers_2w());
    return found.empty() ? (ref.kind == Kind::Line ? "Line " : "Transformer ") + std::to_string(ref.id) : found;
}

/// Percent of its rating, or nothing for a branch without one.
std::optional<Real> loading_of(const NetworkModel& net, const powerflow::BranchPowerFlowResult& b) {
    Real rating = 0.0;
    if (b.is_transformer) {
        if (const auto* x = find_id(net.transformers_2w(), b.branch_id)) rating = x->rate_a_mva;
    } else if (const auto* l = find_id(net.lines(), b.branch_id)) {
        rating = l->rate_a_mva;
    }
    if (rating <= 0.0) return std::nullopt;
    return 100.0 * std::max(b.s_from_to_mva, b.s_to_from_mva) / rating;
}

FlowOutcome outcome_of(const edit::Study& study, const CaseStudy& in, const Contingency& c) {
    FlowOutcome out;
    out.contingency_id = c.id;
    const NetworkModel net = with_conditions(study.network, c);
    const auto solved = solve(net, static_cast<const FlowSetup&>(in));
    if (!solved.result) {
        out.problem = solved.problem;
        const auto why = std::find_if(solved.issues.begin(), solved.issues.end(), [](const auto& i) { return i.blocks_solution; });
        if (why != solved.issues.end()) out.problem = why->text;
        return out;
    }
    out.numbers = numbers_of(net, *solved.result);
    if (c.accepted) out.changes = differences(study, *c.accepted, *out.numbers);
    if (!out.numbers->converged) {
        out.problem = "The power flow has no solution.";
        return out;
    }
    for (const auto& b : solved.result->bus_results) {
        const auto* bus = find_id(net.buses(), b.bus_id);
        if (!bus || bus->type == BusType::Isolated) continue;
        out.low += b.v_mag_pu < bus->v_min_pu - 1e-6;
        out.high += b.v_mag_pu > bus->v_max_pu + 1e-6;
    }
    out.swing_over = in.q_limits && in.method != powerflow::PowerFlowMethod::DC && swing_issue(net, *solved.result).has_value();
    for (const auto& b : solved.result->branch_results) out.overloaded += loading_of(net, b).value_or(0.0) > 100.0 + 1e-6;
    return out;
}

} // namespace

FlowNumbers numbers_of(const NetworkModel& net, const powerflow::PowerFlowResult& r) {
    FlowNumbers n;
    n.converged = r.converged;
    if (!r.converged) return n;
    n.loss_mw = r.total_loss_mw;
    for (const auto& b : r.bus_results) {
        const auto* bus = find_id(net.buses(), b.bus_id);
        if (bus && bus->type == BusType::Isolated) continue;
        if (!n.lowest_bus || b.v_mag_pu < n.lowest_pu) {
            n.lowest_pu = b.v_mag_pu;
            n.lowest_bus = b.bus_id;
        }
        if (!n.highest_bus || b.v_mag_pu > n.highest_pu) {
            n.highest_pu = b.v_mag_pu;
            n.highest_bus = b.bus_id;
        }
    }
    for (const auto& b : r.branch_results) {
        const auto loading = loading_of(net, b);
        if (!loading || (n.loaded.id && *loading <= n.loading_pct)) continue;
        n.loading_pct = *loading;
        n.loaded = {b.is_transformer ? Kind::Transformer2W : Kind::Line, b.branch_id};
    }
    return n;
}

StudyResults evaluate(const edit::Study& study, const Scope& scope, const std::atomic<bool>* stop) {
    StudyResults out;
    const auto wanted = [](int only, int id) { return only == 0 || only == id; };
    const auto all = scope.contingency ? std::vector<Pair>() : pairs_of(study);
    std::set<PairKey> keys;
    std::set<int> relays;
    for (const CaseStudy& in : study.cases.studies) {
        if (!wanted(scope.study, in.id)) continue;
        if (in.type == StudyType::Coordination) {
            for (const auto& at : pairs_in(study, in, all)) {
                for (const auto& p : at.pairs) keys.insert(p.key());
            }
            for (const auto& at : in.terminals) {
                for (const int id : relays_at(study, at)) relays.insert(id);
            }
            continue;
        }
        std::vector<const Contingency*> contingencies;
        for (const auto& c : study.cases.contingencies) {
            if (c.study_id == in.id && wanted(scope.contingency, c.id)) contingencies.push_back(&c);
        }
        std::vector<std::optional<FlowOutcome>> found(contingencies.size());
        in_parallel(contingencies.size(), [&](std::size_t i) {
            if (!stop || !stop->load()) found[i] = outcome_of(study, in, *contingencies[i]);
        });
        for (auto& r : found) {
            if (r) out.flows.push_back(std::move(*r));
        }
    }
    std::vector<Pair> pairs;
    for (const auto& p : all) {
        const bool cases = scope.study == 0 && std::any_of(study.cases.pair_cases.begin(), study.cases.pair_cases.end(), [&p](const auto& c) { return c.pair_id == p.settings.id; });
        const bool relay = std::any_of(scope.relays.begin(), scope.relays.end(), [&p](int id) { return p.settings.primary_id == id || p.settings.backup_id == id; });
        if (keys.contains(p.key()) || (p.on() && cases) || relay) pairs.push_back(p);
    }
    out.pairs = evaluate_pairs(study, pairs, stop);
    for (const int id : scope.relays) {
        if (find_id(study.relay_groups, id)) relays.insert(id);
    }
    if (!scope.contingency) out.coverage = evaluate_coverage(study, {relays.begin(), relays.end()}, stop);
    return out;
}

void accept(Cases& cases, const StudyResults& results) {
    for (const auto& r : results.flows) {
        for (auto& c : cases.contingencies) {
            if (c.id == r.contingency_id) c.accepted = r.numbers;
        }
    }
    for (const auto& r : results.pairs) {
        for (const auto& outcome : r.cases) {
            for (auto& c : cases.pair_cases) {
                if (c.id == outcome.case_id) c.accepted = outcome.result;
            }
        }
    }
}

std::vector<std::string> differences(const edit::Study& study, const FlowNumbers& was, const FlowNumbers& now) {
    if (was.converged != now.converged) return {now.converged ? "The power flow now has a solution." : "The power flow no longer has a solution."};
    if (!now.converged) return {};
    std::vector<std::string> out;
    const NetworkModel& net = study.network;
    const auto voltage = [&](const char* what, Real before, int at, Real after, int at_now) {
        if (std::abs(before - after) <= 0.0005) return;
        out.push_back(std::string(what) + " voltage was " + text(before, 4) + " pu at " + bus_name(net, at) + " and is now " + text(after, 4) +
                      " pu at " + bus_name(net, at_now) + ".");
    };
    voltage("Lowest", was.lowest_pu, was.lowest_bus, now.lowest_pu, now.lowest_bus);
    voltage("Highest", was.highest_pu, was.highest_bus, now.highest_pu, now.highest_bus);
    if (std::abs(was.loading_pct - now.loading_pct) > 0.1) {
        const auto at = [&net](Ref ref) { return ref.id ? " on " + branch_name(net, ref) : std::string(); };
        out.push_back("Highest loading was " + text(was.loading_pct, 1) + "%" + at(was.loaded) + " and is now " + text(now.loading_pct, 1) + "%" +
                      at(now.loaded) + ".");
    }
    if (std::abs(was.loss_mw - now.loss_mw) > std::max(0.01, 0.001 * std::abs(was.loss_mw))) {
        out.push_back("Losses were " + text(was.loss_mw, 2) + " MW and are now " + text(now.loss_mw, 2) + " MW.");
    }
    return out;
}

} // namespace vail::study
