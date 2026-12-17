#pragma once

#include <vail/edit/study_edit.hpp>
#include <vail/study/cases.hpp>

#include <optional>
#include <string>
#include <vector>

/// Rules for lines that run side by side. Independent of any GUI toolkit.
namespace vail::edit {

/// Ohms that are one per unit of the impedance between two lines, which may have different voltages.
[[nodiscard]] Real coupling_base_ohms(const NetworkModel& net, const TransmissionLine& a, const TransmissionLine& b);

/// Whether the two lines count from opposite sides, which the sign of the impedance says.
[[nodiscard]] bool runs_opposite(const MutualCouplingPair& m) noexcept;
/// A guess for two lines that are not coupled yet, from the buses that they share.
[[nodiscard]] bool likely_opposite(const TransmissionLine& a, const TransmissionLine& b) noexcept;

/// The impedance between the lines as a share of what they have themselves along the section. It is always below 1 for real
/// lines. Nothing if something it needs is missing.
[[nodiscard]] std::optional<Real> coupling_strength(const NetworkModel& net, const MutualCouplingPair& m);

/// What cannot be right about a coupling, as a sentence, or nothing.
[[nodiscard]] std::optional<std::string> coupling_problem(const NetworkModel& net, const MutualCouplingPair& m);
/// Whether two couplings between the same lines share a part of one of them.
[[nodiscard]] bool couplings_overlap(const MutualCouplingPair& a, const MutualCouplingPair& b) noexcept;

/// The other lines, with those that most likely run next to this one first: the ones it is coupled with, then those between the
/// same buses, then those that share a bus.
[[nodiscard]] std::vector<int> neighbor_lines(const NetworkModel& net, int line);

/// Compensation of a ground zone for the current in a parallel line, Zm0 / 3 Z1, over all couplings between the two. The sign is
/// for currents that leave the bus of the relay. Nothing if the lines are not coupled.
[[nodiscard]] std::optional<Complex> line_k0m(const NetworkModel& net, const study::StudyTerminal& relay, int parallel_line);

} // namespace vail::edit
