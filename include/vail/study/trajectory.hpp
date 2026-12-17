#pragma once

#include <vail/edit/study_edit.hpp>
#include <vail/study/cases.hpp>

#include <string>
#include <vector>

/// What relays measure while a fault moves along its line.
namespace vail::study {

struct FaultStep {
    Real percent{0.0}; // of the line, from its first bus
    std::vector<protection::RelayGroupEvaluation> seen;
};
/// The fault at places from 1 % to 99 % of its line, every ten percent among them, under its own conditions. At a line end
/// that was opened, the breaker is closed here. Empty for a fault on a bus or one that cannot be solved.
[[nodiscard]] std::vector<FaultStep> slide_fault(const NetworkModel& net, const std::vector<protection::RelayGroup>& relays, const FaultCase& fault);

/// Whether percents of this line count from its first bus when a relay looks at it: from the relay on its own line, from the
/// near end on a line beyond.
[[nodiscard]] bool counts_from_first_bus(const NetworkModel& net, const protection::RelayGroup& relay, int line_id);

struct TrajectoryPoint {
    Real percent{0.0};
    Complex ohms; // primary
};
/// One loop of a zone, such as "AB", in unbroken pieces. It breaks where the relay has less current than the zone needs, and where
/// the current turns around: the impedance goes through infinity there.
[[nodiscard]] std::vector<std::vector<TrajectoryPoint>> trajectory(
    const std::vector<FaultStep>& steps, int relay_id, const std::string& zone, const std::string& loop, bool from_first_bus);

} // namespace vail::study
