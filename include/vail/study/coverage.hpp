#pragma once

#include <vail/study/pairs.hpp>

#include <atomic>
#include <optional>
#include <string>
#include <vector>

/// How far the elements of one relay see: along the line they protect, and along every line that leaves its far end. It takes
/// no second relay. See docs/COORDINATION_STUDY.md.
namespace vail::study {

/// An element that looks into its line. The instantaneous part of an overcurrent element is listed by itself.
struct CoveringElement {
    std::string id;
    bool high_set{false};
    bool zone{false};
    bool stays_on_line{false}; // zone 1 and anything else without a delay: it should not trip beyond the far end
    protection::Sees sees{protection::Sees::Everything};
};
[[nodiscard]] std::vector<CoveringElement> covering_elements(const protection::RelayGroup& relay);

/// A line that is looked at, from one of its ends.
struct CoveredLine {
    Ref line;
    bool from_near{true}; // whether bus_from is the end towards the relay
    bool own{false};      // the one the relay protects
};
/// The relay's own line first, then those out of its far end. The relay of a transformer only has the latter.
[[nodiscard]] std::vector<CoveredLine> covered_lines(const edit::Study& study, int relay_id);

enum class CoverageVerdict {
    Good,
    Partly,   // sees only a part of the line it protects
    Nothing,  // sees no fault on the line it protects
    PastLine, // trips without a delay, and reaches past the line it protects
    Beyond    // sees all of the next line too
};

/// How far it is with some equipment out.
struct Reach {
    std::vector<Ref> outages;
    Real percent{0.0}; // of the line, from the end towards the relay
    FaultSetup fault;  // where the reach ends, with the type of fault that gives this reach
    CoverageVerdict verdict{CoverageVerdict::Good};
};

/// One element on one line. Of the types of fault that are on and test the element, the worst counts: the least of the line
/// it protects, and the farthest into the lines beyond.
struct CoverageRow {
    std::string element;
    bool high_set{false};
    CoveredLine line;
    std::optional<Reach> worst;
    bool zone{false};
    /// False if it needs a look. An overcurrent element need not see all of its line.
    [[nodiscard]] bool good() const;
    [[nodiscard]] bool is(const CoverageCase& c) const { return element == c.element && high_set == c.high_set && line.line == c.line; }
};
/// How close the most that the line may carry comes to an element that measures phases and trips.
struct LoadRow {
    std::string element;
    std::optional<Real> percent; // of the maximum load, at which the element picks up. Nothing if load never gets near it
    Real amps{0.0};              // of the maximum load
    [[nodiscard]] bool good() const { return !percent || *percent > 100.0; }
};
/// The impedance of that load in primary ohms, or nothing if the line has none. It can be at any angle up to max_load_angle_deg.
[[nodiscard]] std::optional<Real> max_load_ohms(const NetworkModel& net, const TransmissionLine& line);

struct CoverageOutcome {
    int relay_id{0};
    std::string problem; // why nothing can be said
    std::vector<CoverageRow> rows;
    std::vector<LoadRow> load; // empty if the line has no maximum load, or if this is not checked
    bool searched{false};
    int unsolved{0}; // outages that the search passed over
    bool search_again{false};
};
[[nodiscard]] std::vector<CoverageOutcome> evaluate_coverage(
    const edit::Study& study, const std::vector<int>& relays, const std::atomic<bool>* stop = nullptr);

/// Every outage that was tried for each row, the worst first.
struct CoverageSearch {
    struct Row {
        CoverageRow row; // without a worst one
        std::vector<Reach> tried;
    };
    int relay_id{0};
    std::string problem;
    std::string signature;
    std::vector<Row> rows;
    std::vector<std::vector<Ref>> unsolved; // as for pairs
};
/// Uses the same settings as find_worst(). Outages that leave no source behind the relay are passed over: it has nothing to
/// clear then. Empty once progress->stop is set.
[[nodiscard]] std::vector<CoverageSearch> find_coverage(const edit::Study& study, const std::vector<int>& relays, Progress* progress = nullptr);
[[nodiscard]] int coverage_states(const edit::Study& study, const std::vector<int>& relays);

/// What the worst outages depend on.
[[nodiscard]] std::string coverage_signature(const edit::Study& study, int relay_id);
[[nodiscard]] const CoverageSettings* coverage_of(const Cases& cases, int relay_id);
[[nodiscard]] const RuledOut* ruled_out(const CoverageSettings& coverage, const std::vector<Ref>& outages);
/// Keep the worst outage of each row that is not ruled out.
void store_coverage(edit::Study& study, const CoverageSearch& search);
/// Follow both with store_coverage(), or the relay has to be searched again.
void rule_out(Cases& cases, int relay_id, const std::vector<Ref>& outages, const std::string& note);
void bring_back(Cases& cases, int relay_id, const std::vector<Ref>& outages);

} // namespace vail::study
