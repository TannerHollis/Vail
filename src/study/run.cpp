#include <vail/study/run.hpp>

#include <vail/core/parallel.hpp>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <stdexcept>
#include <type_traits>

namespace vail::study {

using shortcircuit::FaultType;

namespace {

bool blocked(const std::vector<edit::Issue>& issues) {
    return std::any_of(issues.begin(), issues.end(), [](const edit::Issue& i) { return i.blocks_solution; });
}

/// Call f with a piece of equipment, if it is there and not a bus.
template <class Net, class F>
void with_equipment(Net& net, Ref ref, F f) {
    const auto in = [&](auto& items) {
        const auto it = std::find_if(items.begin(), items.end(), [&ref](const auto& e) { return e.id == ref.id; });
        if (it != items.end()) f(*it);
    };
    if constexpr (std::is_const_v<Net>) {
        switch (ref.kind) {
            case Kind::Bus: break;
            case Kind::Line: in(net.lines()); break;
            case Kind::Transformer2W: in(net.transformers_2w()); break;
            case Kind::Transformer3W: in(net.transformers_3w()); break;
            case Kind::Generator: in(net.generators()); break;
            case Kind::Inverter: in(net.ibrs()); break;
            case Kind::Load: in(net.loads()); break;
            case Kind::Shunt: in(net.shunts()); break;
            case Kind::GroundingBank: in(net.grounding_banks()); break;
        }
    } else {
        switch (ref.kind) {
            case Kind::Bus: break;
            case Kind::Line: in(net.lines_mut()); break;
            case Kind::Transformer2W: in(net.transformers_2w_mut()); break;
            case Kind::Transformer3W: in(net.transformers_3w_mut()); break;
            case Kind::Generator: in(net.generators_mut()); break;
            case Kind::Inverter: in(net.ibrs_mut()); break;
            case Kind::Load: in(net.loads_mut()); break;
            case Kind::Shunt: in(net.shunts_mut()); break;
            case Kind::GroundingBank: in(net.grounding_banks_mut()); break;
        }
    }
}

/// Where a piece of equipment keeps a number that a case can set. Null if it has none.
template <class T>
auto number_in(T& e, Setting::What what) -> std::conditional_t<std::is_const_v<T>, const Real*, Real*> {
    using W = Setting::What;
    if constexpr (requires { e.v_set_pu; }) {
        if (what == W::VoltagePu) return &e.v_set_pu;
    }
    if constexpr (requires { e.q_mvar; }) {
        if (what == W::Mw) return &e.p_mw;
        if (what == W::Mvar) return &e.q_mvar;
    }
    if constexpr (requires { e.b_mvar; }) {
        if (what == W::Mvar) return &e.b_mvar;
    }
    if constexpr (requires { e.tap_primary_pu; }) {
        if (what == W::TapPrimary) return &e.tap_primary_pu;
        if (what == W::TapSecondary) return &e.tap_secondary_pu;
    }
    if constexpr (requires { e.tap_tertiary_pu; }) {
        if (what == W::TapTertiary) return &e.tap_tertiary_pu;
    }
    return nullptr;
}

} // namespace

std::vector<Setting::What> settable(Kind kind) {
    using W = Setting::What;
    switch (kind) {
        case Kind::Generator:
        case Kind::Inverter: return {W::Mw, W::Mvar, W::VoltagePu};
        case Kind::Load: return {W::Mw, W::Mvar};
        case Kind::Shunt: return {W::Mvar};
        case Kind::Transformer2W: return {W::TapPrimary, W::TapSecondary};
        case Kind::Transformer3W: return {W::TapPrimary, W::TapSecondary, W::TapTertiary};
        case Kind::Bus:
        case Kind::GroundingBank:
        case Kind::Line: break;
    }
    return {};
}

std::optional<Real> value_of(const NetworkModel& net, Ref on, Setting::What what) {
    std::optional<Real> value;
    with_equipment(net, on, [&](const auto& e) {
        if (const Real* number = number_in(e, what)) value = *number;
    });
    return value;
}

bool in_service(const NetworkModel& net, Ref ref) {
    if (ref.kind == Kind::Bus) return net.bus_index(ref.id).has_value();
    bool in = false;
    with_equipment(net, ref, [&in](const auto& e) { in = e.in_service; });
    return in;
}

void set_in_service(NetworkModel& net, Ref ref, bool in) {
    with_equipment(net, ref, [in](auto& e) { e.in_service = in; });
}

std::string name_of(const NetworkModel& net, Ref ref) {
    const auto in = [&ref](const auto& items, const char* kind) {
        const auto e = std::find_if(items.begin(), items.end(), [&ref](const auto& i) { return i.id == ref.id; });
        return e != items.end() && !e->name.empty() ? e->name : std::string(kind) + " " + std::to_string(ref.id);
    };
    switch (ref.kind) {
        case Kind::Bus: return in(net.buses(), "Bus");
        case Kind::Line: return in(net.lines(), "Line");
        case Kind::Transformer2W: return in(net.transformers_2w(), "Transformer");
        case Kind::Transformer3W: return in(net.transformers_3w(), "Three-winding transformer");
        case Kind::Generator: return in(net.generators(), "Generator");
        case Kind::Inverter: return in(net.ibrs(), "Inverter");
        case Kind::Load: return in(net.loads(), "Load");
        case Kind::Shunt: return in(net.shunts(), "Shunt");
        case Kind::GroundingBank: return in(net.grounding_banks(), "Grounding bank");
    }
    return {};
}

std::optional<std::string> conditions_problem(const NetworkModel& net, const Case& c) {
    const auto there = [&net](Ref ref) { return edit::exists(net, ref); };
    const auto scale_ok = [](Real s) { return std::isfinite(s) && s >= 0.0; };
    if (!scale_ok(c.load_scale) || !scale_ok(c.generation_scale)) return "The load and generation should not be negative.";
    for (const Ref& out : c.outages) {
        if (!can_be_out(out.kind)) return "A bus cannot be taken out of service. Take out what is connected to it.";
        if (!there(out)) return "An outage is not in this study.";
    }
    for (const Ref& in : c.restored) {
        if (!can_be_out(in.kind)) return "A bus is always in service.";
        if (!there(in)) return "Equipment to put in service is not in this study.";
        if (std::find(c.outages.begin(), c.outages.end(), in) != c.outages.end()) return "The same equipment cannot be both taken out and put in service.";
    }
    for (std::size_t i = 0; i < c.settings.size(); ++i) {
        const Setting& s = c.settings[i];
        if (!there(s.on)) return "Equipment with a value of its own is not in this study.";
        const auto allowed = settable(s.on.kind);
        if (std::find(allowed.begin(), allowed.end(), s.what) == allowed.end()) return "This kind of equipment does not have the value that is set.";
        if (!std::isfinite(s.value)) return "A value that is set should be a number.";
        const bool positive = s.what != Setting::What::Mw && s.what != Setting::What::Mvar;
        if (positive && s.value <= 0.0) return "Voltages and taps should be greater than zero.";
        const auto same = [&s](const Setting& o) { return o.on == s.on && o.what == s.what; };
        if (std::any_of(c.settings.begin(), c.settings.begin() + static_cast<std::ptrdiff_t>(i), same)) return "The same value is set twice.";
    }
    return std::nullopt;
}

NetworkModel with_conditions(const NetworkModel& net, const Case& conditions) {
    if (const auto problem = conditions_problem(net, conditions)) throw std::runtime_error(*problem);
    NetworkModel n = net;
    for (auto& l : n.loads_mut()) {
        l.p_mw *= conditions.load_scale;
        l.q_mvar *= conditions.load_scale;
    }
    for (auto& g : n.generators_mut()) g.p_mw *= conditions.generation_scale;
    for (auto& i : n.ibrs_mut()) i.p_mw *= conditions.generation_scale;

    for (const Ref& ref : conditions.restored) set_in_service(n, ref, true);
    for (const Ref& ref : conditions.outages) set_in_service(n, ref, false);
    for (const Setting& s : conditions.settings) {
        with_equipment(n, s.on, [&s](auto& e) {
            if (Real* number = number_in(e, s.what)) *number = s.value;
            if constexpr (requires { e.ultc_enabled; }) e.ultc_enabled = false; // the tap stays where the case puts it
        });
    }
    return n;
}

powerflow::PowerFlowOptions options_of(const FlowSetup& c) {
    powerflow::PowerFlowOptions o;
    o.method = c.method;
    o.flat_start = c.flat_start;
    o.max_iterations = c.max_iterations;
    o.tolerance_pu = c.tolerance_pu;
    o.enforce_q_limits = c.q_limits;
    o.enable_ultc = c.tap_changers;
    return o;
}

shortcircuit::FaultSpec spec_of(const FaultSetup& c) {
    shortcircuit::FaultSpec s{};
    s.location_kind = c.where;
    s.fault_type = c.type;
    s.target_bus_id = c.bus_id;
    s.target_line_id = c.line_id;
    s.line_location_pct = c.percent;
    s.use_physical_ohms = true;
    s.r_fault_ohms = c.r_ohm;
    s.x_fault_ohms = c.x_ohm;
    return s;
}

bool needs_zero_sequence(FaultType t) { return to_ground(t) || shortcircuit::is_open_phase(t); }

bool to_ground(FaultType t) {
    return (t >= FaultType::LG_A && t <= FaultType::LG_C) || (t >= FaultType::LLG_BC && t <= FaultType::LLG_AB);
}

Outcome<powerflow::PowerFlowResult> solve(NetworkModel net, const FlowSetup& setup) {
    Outcome<powerflow::PowerFlowResult> out;
    out.issues = edit::check(net);
    if (blocked(out.issues)) {
        out.problem = "The power flow cannot be solved yet.";
        return out;
    }
    out.result = powerflow::PowerFlowSolver::solve(net, options_of(setup));
    if (setup.q_limits && setup.method != powerflow::PowerFlowMethod::DC) {
        if (auto swing = swing_issue(net, *out.result)) out.issues.push_back(std::move(*swing));
    }
    return out;
}

std::optional<edit::Issue> swing_issue(const NetworkModel& net, const powerflow::PowerFlowResult& result) {
    if (!result.converged) return std::nullopt;
    for (const auto& b : net.buses()) {
        if (b.type != BusType::Slack) continue;
        const auto at = std::find_if(result.bus_results.begin(), result.bus_results.end(), [&b](const auto& r) { return r.bus_id == b.id; });
        Real least = 0.0, most = 0.0;
        std::string names;
        std::vector<Ref> sources;
        const auto add = [&](const auto& all, Kind kind) {
            for (const auto& e : all) {
                if (!e.in_service || e.bus_id != b.id) continue;
                least += e.q_min_mvar;
                most += e.q_max_mvar;
                names += (names.empty() ? "" : " and ") + e.name;
                sources.push_back({kind, e.id});
            }
        };
        add(net.generators(), Kind::Generator);
        add(net.ibrs(), Kind::Inverter);
        if (at == result.bus_results.end() || sources.empty()) return std::nullopt;
        const Real q = at->q_gen_mvar;
        const bool over = q > most + 0.01, under = q < least - 0.01;
        if (!over && !under) return std::nullopt;
        const auto mvar = [](Real v) {
            char text[32];
            std::snprintf(text, sizeof text, "%.1f Mvar", v);
            return std::string(text);
        };
        return edit::Issue{false, "The swing bus needs " + mvar(q) + " from " + names + (over ? ", more than the limit of " : ", less than the limit of ") + mvar(over ? most : least) +
                                      ". The voltage there cannot hold.", sources};
    }
    return std::nullopt;
}

namespace {

/// Solve the faults of `setup` that `solve_with` asks for, once everything they need is there.
template <class Result, class F>
Outcome<Result> solve_faults(const NetworkModel& net, const FaultSetup& setup, F solve_with) {
    Outcome<Result> out;
    const Ref at = setup.at();
    if (!edit::exists(net, at)) {
        out.problem = "The faulted equipment is not in the study.";
        return out;
    }
    if (!in_service(net, at)) {
        out.problem = "This line is out of service.";
        return out;
    }
    if (shortcircuit::is_open_phase(setup.type) != (setup.where == shortcircuit::FaultLocationKind::SeriesLine)) {
        out.problem = "Open conductors need a place along a line, and other faults cannot be in series with it.";
        return out;
    }
    if (shortcircuit::is_open_phase(setup.type) && !setup.from_power_flow) {
        out.problem = "Open conductors change the current that a line carries, so this fault has to start from the power flow.";
        return out;
    }
    out.issues = edit::check_fault_data(net, needs_zero_sequence(setup.type));
    if (blocked(out.issues)) {
        out.problem = "Some data needed for this fault is missing.";
        return out;
    }

    shortcircuit::ShortCircuitOptions options;
    options.include_ibr_contributions = setup.inverters;
    std::optional<NetworkModel> solved; // with the voltages of the power flow
    if (setup.from_power_flow) {
        out.issues = edit::check(net);
        if (blocked(out.issues)) {
            out.problem = "The power flow cannot be solved yet, so there are no pre-fault voltages.";
            return out;
        }
        solved = with_power_flow(net);
        if (!solved) {
            out.problem = "The power flow has no solution, so there are no pre-fault voltages.";
            return out;
        }
        options.pre_fault = shortcircuit::PreFaultCondition::PowerFlow;
    }
    out.result = solve_with(solved ? *solved : net, options);
    if (!out.result) out.problem = "This fault could not be solved.";
    return out;
}

} // namespace

std::optional<NetworkModel> with_power_flow(NetworkModel net) {
    if (blocked(edit::check(net)) || !powerflow::PowerFlowSolver::solve(net).converged) return std::nullopt;
    return net;
}

Outcome<shortcircuit::FaultResult> solve(const NetworkModel& net, const FaultSetup& setup) {
    return solve_faults<shortcircuit::FaultResult>(net, setup, [&](const NetworkModel& with, const auto& options) {
        auto result = shortcircuit::ShortCircuitSolver::simulate_fault(with, spec_of(setup), options);
        return result.success ? std::optional(std::move(result)) : std::nullopt;
    });
}

Outcome<std::vector<shortcircuit::FaultResult>> solve_along(const NetworkModel& net, const FaultSetup& setup, const std::vector<Real>& percents) {
    using Results = std::vector<shortcircuit::FaultResult>;
    if (setup.where == shortcircuit::FaultLocationKind::Bus) return {std::nullopt, "This fault is not on a line.", {}};
    return solve_faults<Results>(net, setup, [&](const NetworkModel& with, const auto& options) {
        Results results(percents.size());
        in_parallel(percents.size(), [&](std::size_t i) {
            FaultSetup f = setup;
            if (!shortcircuit::is_open_phase(f.type)) f.where = shortcircuit::FaultLocationKind::SlidingLine;
            f.percent = percents[i];
            results[i] = shortcircuit::ShortCircuitSolver::simulate_fault(with, spec_of(f), options);
        });
        const bool all = std::all_of(results.begin(), results.end(), [](const auto& r) { return r.success; });
        return all ? std::optional(std::move(results)) : std::nullopt;
    });
}

Outcome<powerflow::PowerFlowResult> run(const NetworkModel& net, const PowerFlowCase& c) {
    return solve(with_conditions(net, c), static_cast<const FlowSetup&>(c));
}
Outcome<shortcircuit::FaultResult> run(const NetworkModel& net, const FaultCase& c) {
    return solve(with_conditions(net, c), static_cast<const FaultSetup&>(c));
}

PowerFlowCase as_case(const CaseStudy& study, const Contingency& contingency) {
    PowerFlowCase c;
    static_cast<Case&>(c) = contingency;
    static_cast<FlowSetup&>(c) = study;
    return c;
}

FaultCase as_case(const PairCase& of_pair) {
    FaultCase c;
    static_cast<Case&>(c) = of_pair;
    static_cast<FaultSetup&>(c) = of_pair;
    return c;
}

} // namespace vail::study
