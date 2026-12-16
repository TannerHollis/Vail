#pragma once

#include <vale/core/network.hpp>
#include <vale/protection/relay_models.hpp>
#include <vale/shortcircuit/short_circuit_solver.hpp>

#include <optional>
#include <string>
#include <vector>

/// What the coordination viewer draws and checks. Independent of any GUI toolkit.
namespace vale::protection {

/// The bus a relay sits at, and the one at the far end of its branch.
struct Terminal {
    int bus{0};
    int remote_bus{0};
};
/// Nothing if the branch is not in the network.
[[nodiscard]] std::optional<Terminal> terminal_of(const NetworkModel& net, const RelayGroup& relay);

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

} // namespace vale::protection
