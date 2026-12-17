#pragma once

#include <vail/edit/study_edit.hpp>
#include <vail/protection/pairs.hpp>
#include <vail/study/cases.hpp>

#include <optional>
#include <string>
#include <vector>

/// When relays trip, by where on a line the fault is.
namespace vail::study {

/// A line, looked at from one end.
struct PathLine {
    int line_id{0};
    bool from_first{true}; // percents count from its first bus
    bool operator==(const PathLine&) const = default;
};
/// The way from a relay to this line: its own line first, if that leads up to the other one. Without a relay, or with one that
/// is somewhere else, only the line itself.
[[nodiscard]] std::vector<PathLine> path_to(const NetworkModel& net, const protection::RelayGroup* relay, int line_id);
/// Lines in this order, each from the end where the one before it arrives. Nothing if they do not follow each other.
[[nodiscard]] std::optional<std::vector<PathLine>> follow(const NetworkModel& net, const std::vector<int>& line_ids);

struct TimedElement {
    int relay_id{0};
    std::string element; // or kAnyElement, or nothing for whatever trips first, pilot schemes included
    bool operator==(const TimedElement&) const = default;
};
/// A check to judge at every place on the primary's line.
struct TimedCheck {
    protection::PairKey key;
    protection::ElementPair check;
    Real min_margin_sec{0.3};
    bool operator==(const TimedCheck&) const = default;
};
struct TimesRequest {
    FaultCase fault; // type, impedance and conditions. Where it is does not matter
    std::vector<PathLine> path;
    std::vector<TimedElement> elements;
    std::optional<TimedCheck> check;
    bool operator==(const TimesRequest&) const = default;
};

struct Trip {
    Real seconds{0.0};   // relay time, without the breaker
    std::string element; // the one that trips
};
struct PlaceTimes {
    Real percent{0.0}; // as its PathLine counts
    std::vector<std::optional<Trip>> trips; // by element of the request
    protection::PairResult judged;          // NotInvolved without a check
};
struct LineTimes {
    PathLine line;
    std::vector<PlaceTimes> places; // closer together where something starts or stops tripping. Empty if it cannot be solved
};
/// One for each line of the path.
[[nodiscard]] std::vector<LineTimes> times_along(const NetworkModel& net, const std::vector<protection::RelayGroup>& relays, const TimesRequest& request);

} // namespace vail::study
