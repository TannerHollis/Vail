#pragma once

#include <vail/edit/study_edit.hpp>
#include <vail/study/cases.hpp>

#include <optional>

namespace vail::study {

[[nodiscard]] inline bool can_be_out(Kind kind) { return kind != Kind::Bus; }

/// The numbers a case can set on this kind of equipment.
[[nodiscard]] std::vector<Setting::What> settable(Kind kind);

/// Its name, or such as "Line 3" without one.
[[nodiscard]] std::string name_of(const NetworkModel& net, Ref ref);

/// The value in the network, or nothing if the equipment is not there or has no such number.
[[nodiscard]] std::optional<Real> value_of(const NetworkModel& net, Ref on, Setting::What what);

/// Whether the equipment is there and in service. A bus always is.
[[nodiscard]] bool in_service(const NetworkModel& net, Ref ref);
/// Not for a bus.
void set_in_service(NetworkModel& net, Ref ref, bool in);

/// The first thing that cannot be right about the conditions of a case, as a sentence, or nothing.
[[nodiscard]] std::optional<std::string> conditions_problem(const NetworkModel& net, const Case& conditions);

/// A copy of the network with a case's changes applied. Throws std::runtime_error if conditions_problem() finds one.
[[nodiscard]] NetworkModel with_conditions(const NetworkModel& net, const Case& conditions);

[[nodiscard]] powerflow::PowerFlowOptions options_of(const FlowSetup& c);
[[nodiscard]] shortcircuit::FaultSpec spec_of(const FaultSetup& c);

/// Whether a fault type involves the ground.
[[nodiscard]] bool to_ground(shortcircuit::FaultType type);
[[nodiscard]] bool needs_zero_sequence(shortcircuit::FaultType type); // the same, or open conductors

/// Result of running a case. Without a result, `problem` says why in one sentence and `issues` has any details.
/// `issues` can also hold warnings about a case that was solved.
template <class Result>
struct Outcome {
    std::optional<Result> result;
    std::string problem;
    std::vector<edit::Issue> issues;
};

/// A power flow that does not converge is still a result.
[[nodiscard]] Outcome<powerflow::PowerFlowResult> run(const NetworkModel& net, const PowerFlowCase& c);
[[nodiscard]] Outcome<shortcircuit::FaultResult> run(const NetworkModel& net, const FaultCase& c);

/// The same on a network that has the conditions already.
[[nodiscard]] Outcome<powerflow::PowerFlowResult> solve(NetworkModel net, const FlowSetup& setup);

/// A warning when the sources at the swing bus would have to give more or less Mvar than their limits allow. The solver has nothing else
/// that can hold the reference voltage, so it does not enforce these limits.
[[nodiscard]] std::optional<edit::Issue> swing_issue(const NetworkModel& net, const powerflow::PowerFlowResult& result);
/// The network with the voltages of its power flow, for faults that start from it. Nothing if that has no solution.
[[nodiscard]] std::optional<NetworkModel> with_power_flow(NetworkModel net);
[[nodiscard]] Outcome<shortcircuit::FaultResult> solve(const NetworkModel& net, const FaultSetup& setup);

/// The same fault at each of these percents of its line, with the breakers at both ends closed.
[[nodiscard]] Outcome<std::vector<shortcircuit::FaultResult>> solve_along(const NetworkModel& net, const FaultSetup& setup, const std::vector<Real>& percents);

/// A contingency or a pair's case as one that can be run by itself, with the same number and name.
[[nodiscard]] PowerFlowCase as_case(const CaseStudy& study, const Contingency& contingency);
[[nodiscard]] FaultCase as_case(const PairCase& of_pair);

} // namespace vail::study
