#pragma once

#include <vail/edit/study_edit.hpp>
#include <vail/protection/coordination.hpp>
#include <vail/protection/relay_models.hpp>
#include <vail/shortcircuit/short_circuit_solver.hpp>
#include <vail/study/cases.hpp>

#include <optional>
#include <set>
#include <string>
#include <vector>

/// What the searches for pairs and for coverage share.
namespace vail::study {

[[nodiscard]] Ref branch_of(const protection::RelayGroup& relay);
/// The bus that a relay is at, and those that it looks at.
[[nodiscard]] std::set<int> buses_of(const protection::Terminal& at);
[[nodiscard]] bool same_outage(std::vector<Ref> a, std::vector<Ref> b);

/// Whether the network lacks what this type of fault needs.
[[nodiscard]] bool data_missing(const NetworkModel& net, shortcircuit::FaultType type);

/// Everything that touches a bus within this many branches of some buses, except `keep`.
[[nodiscard]] std::vector<Ref> equipment_near(const NetworkModel& net, std::set<int> buses, const std::set<Ref>& keep, int buses_out);
/// Nothing out, then one at a time, and two if that is asked for.
[[nodiscard]] std::vector<std::vector<Ref>> outage_sets(const std::vector<Ref>& near, bool two_out);
[[nodiscard]] std::size_t count_sets(std::size_t near, bool two_out);
/// The network that faults are tried in. Nothing if they should start from a power flow that has no solution.
[[nodiscard]] std::optional<NetworkModel> with_outages(const NetworkModel& net, const std::vector<Ref>& outages, bool from_power_flow);
/// Solve a fault in such a network.
[[nodiscard]] shortcircuit::FaultResult solve_in(const NetworkModel& net, const FaultSetup& fault);
inline constexpr const char* kNoPowerFlow = "The power flow has no solution, so there are no pre-fault voltages.";

/// Part of every signature. Raise it when the solver or the relays calculate something differently, so that a search from before
/// counts as out of date.
inline constexpr const char* kSearchVersion = "v4|";

/// The same on every computer.
[[nodiscard]] std::string hash_of(const std::string& text);
/// The network without what only matters for the drawing.
[[nodiscard]] std::string network_text(const NetworkModel& net);
[[nodiscard]] std::string relays_text(const edit::Study& study, const std::vector<int>& relays);

} // namespace vail::study
