#pragma once

#include <vail/core/network.hpp>
#include <vail/protection/relay_models.hpp>
#include <vail/shortcircuit/short_circuit_solver.hpp>

#include <optional>
#include <string>
#include <vector>

/// What the coordination viewer draws and checks. Independent of any GUI toolkit.
namespace vail::protection {

/// The bus a relay sits at, and the one at the far end of its branch.
struct Terminal {
    int bus{0};
    int remote_bus{0};          // of a three-winding transformer, the next winding's. At a neutral, its winding's own bus
    std::vector<int> looks_at;  // every bus that faults are seen at first: all far ends, or those that a neutral serves
};
/// Nothing if the branch is not in the network, or has no such end.
[[nodiscard]] std::optional<Terminal> terminal_of(const NetworkModel& net, Ref branch, End end);
[[nodiscard]] std::optional<Terminal> terminal_of(const NetworkModel& net, const RelayGroup& relay);

/// The windings whose current flows in a neutral, from 0: one, or all that share the neutral of an autotransformer. Empty if
/// there is no such neutral, because the winding is not a grounded wye or the neutral goes by another winding's name.
[[nodiscard]] std::vector<std::size_t> windings_on(const NetworkModel& net, Ref branch, End neutral);

/// Everywhere that a relay can be: each end, then each neutral that is connected to ground.
[[nodiscard]] std::vector<End> ends_of(const NetworkModel& net, Ref branch);

/// "from", "to", "primary", "secondary", "tertiary", "primary neutral" and so on. Just "neutral" if there can only be one.
[[nodiscard]] std::string end_name(const NetworkModel& net, Ref branch, End end);

[[nodiscard]] bool branch_in_service(const NetworkModel& net, Ref branch);

/// Primary current that a relay at this place has in a fault: into the branch at an end, and up from ground in a neutral, where
/// each phase is given a third of it so that their sum, 3I0, is the current in the wire. Nothing if the branch carries none
/// because it is out of service, or the fault holds its breaker there open.
[[nodiscard]] std::optional<PhaseABC> current_at(const NetworkModel& net, const shortcircuit::FaultResult& fault, Ref branch, End end);

/// Time for a current in secondary amps, from the curve and the instantaneous setting together. Ignores direction.
[[nodiscard]] std::optional<Real> operate_time_sec(const OvercurrentElement& element, Real secondary_amps);

/// The time dial that makes the curve pass through a time at a multiple of pickup. Nothing if no dial above zero does,
/// or if the curve has no dial.
[[nodiscard]] std::optional<Real> dial_for_time(const OvercurrentElement& element, Real multiple, Real seconds);

struct CurvePoint {
    Real amps{0.0}; // primary
    Real seconds{0.0};
};
/// The whole characteristic, from a vertical line at pickup to `to_amps`. Empty if the element cannot operate below that.
[[nodiscard]] std::vector<CurvePoint> curve_points(const OvercurrentElement& element, Real ct_ratio, Real to_amps);

/// Corners of the area where a zone operates, in the zone's own ohms, without the extra reach that memory polarization
/// gives during a fault. What is blocked for load is left out. Empty if the zone has no area.
[[nodiscard]] std::vector<Complex> zone_outline(const DistanceZone& zone);
/// The same as if nothing were blocked for load.
[[nodiscard]] std::vector<Complex> whole_zone_outline(const DistanceZone& zone);
/// The edges of what is blocked for load: a line for each blinder, or the edge of the load area to either side. They go on
/// without end, so they are given to far outside the zone. Empty if nothing is blocked.
[[nodiscard]] std::vector<std::vector<Complex>> load_limits(const DistanceZone& zone);

} // namespace vail::protection
