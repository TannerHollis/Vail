#pragma once

#include <vail/core/network.hpp>

#include <map>
#include <vector>

/// One-line diagram geometry. Independent of any GUI toolkit.
namespace vail::diagram {

inline constexpr Real kGrid = 10.0;
inline constexpr Real kDefaultBarLength = 100.0;
inline constexpr Real kMinBarLength = 40.0;

[[nodiscard]] Real snap(Real v) noexcept;

/// Point on a bus bar at a signed offset from its center; offsets beyond the bar land on its end.
[[nodiscard]] DiagramPoint bar_point(const Bus& bus, Real offset) noexcept;

/// Snapped offset of the place on the bar nearest to p.
[[nodiscard]] Real offset_near(const Bus& bus, DiagramPoint p) noexcept;

/// Which side of the bar p lies on: +1 right of a vertical bar or below a horizontal one, otherwise -1.
[[nodiscard]] int side_of(const Bus& bus, DiagramPoint p) noexcept;

/// Full path of a branch, including both ends. With no bends, routes at right angles, leaving each bar
/// perpendicular to it. `lane` moves the middle run sideways to keep it clear of other things.
[[nodiscard]] std::vector<DiagramPoint> route(
    DiagramPoint from, bool from_bar_vertical,
    DiagramPoint to, bool to_bar_vertical,
    const std::vector<DiagramPoint>& bends, int lane = 0);

/// Lanes for automatically routed branches, by ID. Branches not listed use lane 0.
struct Lanes {
    std::map<int, int> lines;
    std::map<int, int> transformers;
};

/// Choose lanes so that branches do not run on top of each other, or over buses, equipment and names.
[[nodiscard]] Lanes choose_lanes(const NetworkModel& net);

/// Keep the run next to a terminal at a right angle after that terminal moves.
void follow_terminal(std::vector<DiagramPoint>& bends, bool from_end, DiagramPoint was, DiagramPoint now);

/// Drop bends that repeat a point or lie on a straight run between their neighbors.
[[nodiscard]] std::vector<DiagramPoint> simplified_bends(const std::vector<DiagramPoint>& path);

/// Give a position to everything that has never been drawn. Existing drawing is left alone.
void place_missing(NetworkModel& net);

} // namespace vail::diagram
