#pragma once

#include <vale/edit/study_edit.hpp>
#include <vale/study/cases.hpp>

#include <optional>

namespace vale::study {

[[nodiscard]] inline bool can_be_out(Kind kind) { return kind != Kind::Bus; }

/// A copy of the network with a case's outages and scales applied. Throws std::runtime_error for an outage that is not there.
[[nodiscard]] NetworkModel with_conditions(const NetworkModel& net, const Case& conditions);

[[nodiscard]] powerflow::PowerFlowOptions options_of(const PowerFlowCase& c);
[[nodiscard]] shortcircuit::FaultSpec spec_of(const FaultCase& c);

/// Whether a fault type involves the ground, and so needs zero-sequence data.
[[nodiscard]] bool to_ground(shortcircuit::FaultType type);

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

} // namespace vale::study
