#pragma once

#include <vail/core/equipment_ref.hpp>
#include <vail/core/network.hpp>
#include <vail/protection/relay_models.hpp>
#include <vail/protection/stepped_event.hpp>
#include <vail/shortcircuit/short_circuit_solver.hpp>

#include <optional>
#include <string>
#include <vector>

/// Relays that have to work together, two at a time. See docs/COORDINATION_STUDY.md.
namespace vail::protection {

/// The numbers are stored in study files: add new ones at the end.
enum class PairKind {
    Time,    // the backup has to wait until the primary has had time to clear the fault
    Blocking // the primary looks in reverse, and has to see every fault behind it that the backup sees past it
};

/// Names a pair. The same two relays can be a pair in both directions and of both kinds.
struct PairKey {
    int primary_id{0};
    int backup_id{0};
    PairKind kind{PairKind::Time};
    auto operator<=>(const PairKey&) const = default;
};

/// What an element measures, which decides the faults that test it.
enum class Sees { Phase, Ground, Negative, Everything };

/// One row or column of a pair's trip matrix. Pilot schemes and a trip equation count as elements: they trip too.
struct MatrixElement {
    std::string id;
    bool reverse{false};
    bool overreaches{false};   // looks forward, beyond the far end of the line
    bool needs_channel{false}; // does not work without the other end of the line
    Sees sees{Sees::Everything};
    int zone{0};              // of a distance zone
    bool overcurrent{false};
    std::string device{}; // the relay it is in, if that is recorded
};
/// Those in use. Elements that do not trip have no time to compare, but can be what sends a blocking signal.
[[nodiscard]] std::vector<MatrixElement> matrix_elements(const RelayGroup& relay, PairKind kind);

/// Stands for whichever element of a relay trips first. Those that look in reverse or need a channel do not count: backup
/// has to hold when the channel does not.
inline const std::string kAnyElement = "*";

/// What that comes to in one fault, or null if none of them trips.
[[nodiscard]] const ElementOperation* first_trip(const RelayGroup& relay, const RelayGroupEvaluation& seen);

/// A check: an element of the primary against one of the backup. Either can be kAnyElement.
struct ElementPair {
    std::string primary;
    std::string backup;
    auto operator<=>(const ElementPair&) const = default;
};
/// The first trip of one relay against the first trip of the other.
inline const ElementPair kWholeRelay{kAnyElement, kAnyElement};
/// Not about time: whether the backup operates at all, for every fault that it feeds.
inline const ElementPair kBackupSees{"", kAnyElement};

/// Whether two elements have to coordinate if nobody says otherwise. For times: zones 1 and 2, 2 and 2, 2 and 3, and
/// overcurrents, each phase with phase and ground with ground. Distance against overcurrent is for the user to add.
[[nodiscard]] bool ticked_at_first(PairKind kind, const MatrixElement& primary, const MatrixElement& backup);
[[nodiscard]] bool ticked_at_first(PairKind kind, const ElementPair& with_any);

/// Whether this type of fault says something about a check between elements that see these.
[[nodiscard]] bool tested_with(Sees primary, Sees backup, shortcircuit::FaultType type);

/// Pairs that follow from the network and the relays in service:
/// - Time: a relay, and those on other branches that look towards its bus. A transformer without a relay of its own on
///   the far side is looked through. A relay in a neutral stands behind those on other branches at the buses that it serves.
/// Blocking pairs are only there when the user adds them.
[[nodiscard]] std::vector<PairKey> find_pairs(const NetworkModel& net, const std::vector<RelayGroup>& relays);

/// Where faults test a pair: the primary's line, or the buses behind its transformer. For blocking, everything beyond the
/// primary's bus. A line is given from the end that is nearest to the primary.
struct FaultPlace {
    Ref at;
    bool from_near{true}; // percents count from the line's first bus
};
[[nodiscard]] std::vector<FaultPlace> fault_places(const NetworkModel& net, const std::vector<RelayGroup>& relays, const PairKey& pair);

/// These relays, then every relay they exchange signals with, which is all that their own operation depends on.
[[nodiscard]] std::vector<RelayGroup> with_remotes(const std::vector<RelayGroup>& relays, const std::vector<int>& ids);

/// The numbers are stored in study files: add new ones at the end. See worse() for their order.
enum class PairVerdict {
    PrimarySilent = 0, // the backup operates and the primary does not
    BothSilent = 1,    // although the primary carries fault current
    Short = 2,         // too little time between them, or a primary less sensitive than its backup
    Good = 3,
    BackupSilent = 4, // although it feeds the fault
    NotInvolved = 5,  // this fault says nothing about the pair
    Overreach = 6,    // the backup's zone sees past the primary's, and no other zone of the primary is fast enough
    Unseen = 7        // for kBackupSees: the backup feeds the fault and does not operate
};

struct PairResult {
    PairVerdict verdict{PairVerdict::NotInvolved};
    std::string primary_element;
    std::string backup_element;
    std::optional<Real> primary_sec; // relay time, without the breaker
    std::optional<Real> backup_sec;
    /// Seconds between them. For blocking, how far the primary is above its pickup, compared with the backup. For
    /// kBackupSees, how far the backup is above its own pickup.
    std::optional<Real> margin;
    bool operator==(const PairResult&) const = default;
};
[[nodiscard]] bool worse(const PairResult& a, const PairResult& b);
/// Whether a result is worth keeping as a worst case: it says how the two elements do together.
[[nodiscard]] bool tells_something(PairVerdict verdict);
[[nodiscard]] bool in_seconds(PairKind kind, const ElementPair& check);

/// How a pair does for one fault, for each check. `seen` must hold both relays; without one of them the pair is not
/// involved. The rules are in docs/COORDINATION_STUDY.md:
/// - A zone of the primary is judged only where none of its faster zones trips. Zones of another relay at the same breaker do
///   not count: each has to do without the other.
/// - Overcurrents are judged by themselves, also where a zone trips first.
[[nodiscard]] std::vector<PairResult> judge(
    const PairKey& pair,
    const std::vector<ElementPair>& checks,
    Real min_margin_sec,
    const NetworkModel& net,
    const std::vector<RelayGroup>& relays,
    const shortcircuit::FaultResult& fault,
    const std::vector<RelayGroupEvaluation>& seen);

} // namespace vail::protection
