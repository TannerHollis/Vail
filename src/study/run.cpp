#include <vale/study/run.hpp>

#include <algorithm>
#include <stdexcept>

namespace vale::study {

using shortcircuit::FaultType;

namespace {

bool blocked(const std::vector<edit::Issue>& issues) {
    return std::any_of(issues.begin(), issues.end(), [](const edit::Issue& i) { return i.blocks_solution; });
}

} // namespace

NetworkModel with_conditions(const NetworkModel& net, const Case& conditions) {
    NetworkModel n = net;
    for (auto& l : n.loads_mut()) {
        l.p_mw *= conditions.load_scale;
        l.q_mvar *= conditions.load_scale;
    }
    for (auto& g : n.generators_mut()) g.p_mw *= conditions.generation_scale;
    for (auto& i : n.ibrs_mut()) i.p_mw *= conditions.generation_scale;

    for (const Ref& out : conditions.outages) {
        const auto take_out = [&out](auto& items) {
            const auto it = std::find_if(items.begin(), items.end(), [&out](const auto& e) { return e.id == out.id; });
            if (it == items.end()) throw std::runtime_error("The case takes out equipment that is not in the study.");
            it->in_service = false;
        };
        switch (out.kind) {
            case Kind::Bus: throw std::runtime_error("A bus cannot be taken out of service. Take out what is connected to it.");
            case Kind::Line: take_out(n.lines_mut()); break;
            case Kind::Transformer2W: take_out(n.transformers_2w_mut()); break;
            case Kind::Transformer3W: take_out(n.transformers_3w_mut()); break;
            case Kind::Generator: take_out(n.generators_mut()); break;
            case Kind::Inverter: take_out(n.ibrs_mut()); break;
            case Kind::Load: take_out(n.loads_mut()); break;
            case Kind::Shunt: take_out(n.shunts_mut()); break;
        }
    }
    return n;
}

powerflow::PowerFlowOptions options_of(const PowerFlowCase& c) {
    powerflow::PowerFlowOptions o;
    o.method = c.method;
    o.flat_start = c.flat_start;
    o.max_iterations = c.max_iterations;
    o.tolerance_pu = c.tolerance_pu;
    o.enforce_q_limits = c.q_limits;
    o.enable_ultc = c.tap_changers;
    return o;
}

shortcircuit::FaultSpec spec_of(const FaultCase& c) {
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

bool to_ground(FaultType t) {
    return (t >= FaultType::LG_A && t <= FaultType::LG_C) || (t >= FaultType::LLG_BC && t <= FaultType::LLG_AB);
}

Outcome<powerflow::PowerFlowResult> run(const NetworkModel& net, const PowerFlowCase& c) {
    Outcome<powerflow::PowerFlowResult> out;
    NetworkModel work = with_conditions(net, c);
    out.issues = edit::check(work);
    if (blocked(out.issues)) {
        out.problem = "The power flow cannot be solved yet.";
        return out;
    }
    out.result = powerflow::PowerFlowSolver::solve(work, options_of(c));
    return out;
}

Outcome<shortcircuit::FaultResult> run(const NetworkModel& net, const FaultCase& c) {
    Outcome<shortcircuit::FaultResult> out;
    NetworkModel work = with_conditions(net, c);
    const Ref at = c.at();
    if (!edit::exists(work, at)) {
        out.problem = "The faulted equipment is not in the study.";
        return out;
    }
    if (at.kind == Kind::Line) {
        const auto& lines = work.lines();
        const auto line = std::find_if(lines.begin(), lines.end(), [&at](const auto& l) { return l.id == at.id; });
        if (!line->in_service) {
            out.problem = "This line is out of service.";
            return out;
        }
    }
    out.issues = edit::check_fault_data(work, to_ground(c.type));
    if (blocked(out.issues)) {
        out.problem = "Some data needed for this fault is missing.";
        return out;
    }

    shortcircuit::ShortCircuitOptions options;
    options.include_ibr_contributions = c.inverters;
    if (c.from_power_flow) {
        out.issues = edit::check(work);
        if (blocked(out.issues)) {
            out.problem = "The power flow cannot be solved yet, so there are no pre-fault voltages.";
            return out;
        }
        if (!powerflow::PowerFlowSolver::solve(work).converged) {
            out.problem = "The power flow has no solution, so there are no pre-fault voltages.";
            return out;
        }
        options.pre_fault = shortcircuit::PreFaultCondition::PowerFlow;
    }
    auto result = shortcircuit::ShortCircuitSolver::simulate_fault(work, spec_of(c), options);
    if (result.success) out.result = std::move(result);
    else out.problem = "This fault could not be solved.";
    return out;
}

} // namespace vale::study
