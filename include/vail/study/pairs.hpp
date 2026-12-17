#pragma once

#include <vail/study/run.hpp>

#include <array>
#include <atomic>
#include <optional>
#include <string>
#include <vector>

/// Coordination pairs: which ones there are, how they do, and their worst outages. See docs/COORDINATION_STUDY.md.
namespace vail::study {

using protection::ElementPair;
using protection::PairKey;
using protection::PairKind;
using protection::PairResult;
using protection::PairVerdict;

/// Pairs are tested with these, each check with those that say something about its elements.
inline constexpr ByFault<shortcircuit::FaultType> kPairFaults{
    shortcircuit::FaultType::LLLG, shortcircuit::FaultType::LL_BC, shortcircuit::FaultType::LLG_BC, shortcircuit::FaultType::LG_A};

/// A pair with what was decided about it. The settings have no number if nothing was.
struct Pair {
    PairSettings settings;
    bool found{false}; // Vail finds it by itself
    [[nodiscard]] PairKey key() const { return settings.key(); }
    [[nodiscard]] bool on() const { return !settings.off; }
};

/// All pairs: those found, those added by hand, and any other with cases or other decisions. By their relays.
[[nodiscard]] std::vector<Pair> pairs_of(const edit::Study& study);
[[nodiscard]] std::optional<Pair> pair_of(const edit::Study& study, const PairKey& key);
/// Relays at a terminal, in or out of service.
[[nodiscard]] std::vector<int> relays_at(const edit::Study& study, const StudyTerminal& terminal);
/// Those with a relay at a terminal of the study, once each, under the first terminal they have to do with. Pairs that
/// are turned off are left out.
struct TerminalPairs {
    StudyTerminal terminal;
    std::vector<Pair> pairs;
};
[[nodiscard]] std::vector<TerminalPairs> pairs_in(const edit::Study& study, const CaseStudy& in, const std::vector<Pair>& all);

/// The stored decisions about a pair, made if there are none yet. The reference holds until a pair is added.
PairSettings& settings_for(Cases& cases, const PairKey& key);
/// Delete what is stored about a pair, with its cases. One that Vail finds stays, as it was found.
void remove_pair(Cases& cases, const PairKey& key);
/// Drop settings that say nothing any more.
void tidy_pairs(Cases& cases);
/// Give an element of a relay another name, also wherever else it is named: in its relay, and in the ticks and cases of
/// pairs.
void rename_element(edit::Study& study, int relay_id, const std::string& from, const std::string& to);

/// Record another relay at a breaker. The first one is the one that the elements already there are in, so they get its name in
/// front. False if the name cannot be used.
bool add_device(edit::Study& study, int relay_id, const std::string& name);
/// Give one of them another name. Its elements follow.
bool rename_device(edit::Study& study, int relay_id, const std::string& from, const std::string& to);
/// Put an element in another relay at the same breaker. What enabled it, and what it enabled, stays behind and no longer does.
/// Returns its new name, or nothing if there is no such element or relay.
std::optional<std::string> move_element(edit::Study& study, int relay_id, const std::string& element, const std::string& device);
/// Delete what belongs to relays that are not in the study.
void forget_missing_relays(edit::Study& study);
/// The first thing that cannot be right about a pair, as a sentence, or nothing.
[[nodiscard]] std::optional<std::string> pair_problem(const edit::Study& study, const PairKey& key);

/// The checks of a pair, which are the ticked cells of its trip matrix: the whole relays first, then zones, overcurrents,
/// the user's own, and whether the backup sees the faults. Only changes are stored, so a new element gets a tick where it
/// should.
[[nodiscard]] std::vector<ElementPair> matrix_of(const edit::Study& study, const PairSettings& pair);
/// Such as "Zone 1 / Zone 2, ground".
[[nodiscard]] std::string check_name(const edit::Study& study, const PairKey& key, const ElementPair& check);
/// Which of kPairFaults test a check, without those that are turned off.
[[nodiscard]] ByFault<bool> faults_of(const edit::Study& study, const PairKey& key, const ElementPair& check);
void set_matrix(const edit::Study& study, PairSettings& pair, const std::vector<ElementPair>& ticked);
[[nodiscard]] Real margin_of(const Cases& cases, const PairSettings& pair);

// --- How a pair does --------------------------------------------------------

/// A fault with some equipment out, and how a check came out.
struct Tried {
    std::vector<Ref> outages;
    FaultSetup fault;
    PairResult result;
    /// Percent of the line, from the primary's end, up to which a zone of the check trips under these conditions. For
    /// kBackupSees, up to where the backup operates.
    std::optional<Real> primary_reach;
    std::optional<Real> backup_reach;
    std::optional<Real> share; // the backup's current as part of the primary's: less of it means more infeed between them
};

struct PairCaseOutcome {
    int case_id{0};
    ElementPair check;
    std::string problem; // why there is no result
    std::optional<PairResult> result;
    std::optional<Real> share; // as in Tried
    std::vector<std::string> changes; // since it was accepted
};

struct PairOutcome {
    PairKey key;
    std::string problem; // why nothing can be said about the pair
    /// The worst cases and the user's own. Worst cases of checks that are not ticked, or of types of fault that are off, are
    /// left out.
    std::vector<PairCaseOutcome> cases;
    bool searched{false};
    int unsolved{0};          // outages that the search passed over
    bool search_again{false}; // another outage may have become the worst, or a type of fault was not searched
};
[[nodiscard]] std::vector<PairOutcome> evaluate_pairs(
    const edit::Study& study, const std::vector<Pair>& pairs, const std::atomic<bool>* stop = nullptr);

/// What is different, in words.
[[nodiscard]] std::vector<std::string> differences(PairKind kind, const ElementPair& check, const PairResult& was, const PairResult& now);

// --- Worst outages ----------------------------------------------------------

/// Equipment to take out: everything that touches a bus within this many branches of the primary's line or transformer.
[[nodiscard]] std::vector<Ref> outages_near(const edit::Study& study, const PairKey& key, int buses_out);

/// Every outage that was tried, the worst first, for each of kPairFaults. Those that say nothing about the check are last.
/// No outage at all is one of them.
struct CheckSearch {
    ElementPair check;
    ByFault<std::vector<Tried>> tried;
};
struct PairSearch {
    PairKey key;
    std::string problem;
    ByFault<bool> types{}; // those that were searched
    std::vector<CheckSearch> checks;
    std::vector<std::vector<Ref>> unsolved; // outages whose power flow has no solution, if the faults start from that
    std::string signature;
    [[nodiscard]] const CheckSearch* of(const ElementPair& check) const;
};
struct Progress {
    std::atomic<int> done{0};
    std::atomic<int> total{0};
    std::atomic<bool> stop{false};
};
/// Uses the search settings stored with the study. Empty once progress->stop is set.
[[nodiscard]] std::vector<PairSearch> find_worst(const edit::Study& study, const std::vector<Pair>& pairs, Progress* progress = nullptr);
/// How many network states a search solves, to say beforehand how long it is.
[[nodiscard]] int states_to_try(const edit::Study& study, const std::vector<Pair>& pairs);

/// What a worst case depends on. It changes with the network, the two relays and the pair's settings, but not with the
/// drawing.
[[nodiscard]] std::string signature_of(const edit::Study& study, const PairSettings& pair);

/// Whether the outage, or the same equipment in another order, is ruled out for the pair.
[[nodiscard]] const RuledOut* ruled_out(const PairSettings& pair, const std::vector<Ref>& outages);
/// Keep the worst outage that is not ruled out, for each check and fault type. One that stays the same stays accepted, and
/// those that the user chose stay whatever is found.
void store_worst(edit::Study& study, const PairSearch& search);
/// Use these conditions and this fault as the worst case, instead of what a search finds. The type of fault is `type`.
/// Returns the number of the case.
int choose_worst(edit::Study& study, const PairKey& key, const ElementPair& check, shortcircuit::FaultType type, const Case& conditions, const FaultSetup& fault);
/// Go back to what a search finds. Call store_worst() next, or the pair has to be searched again.
void release_worst(Cases& cases, int case_id);
/// The stored worst case, or null.
[[nodiscard]] const PairCase* worst_of(const Cases& cases, const PairKey& key, const ElementPair& check, shortcircuit::FaultType type);
/// The worst cases with this outage go. Call store_worst() next, or the pair has to be searched again.
void rule_out(Cases& cases, const PairKey& key, const std::vector<Ref>& outages, const std::string& note);
void bring_back(Cases& cases, const PairKey& key, const std::vector<Ref>& outages);

/// Such as "Line 2-3 and GSU out".
[[nodiscard]] std::string outages_name(const NetworkModel& net, const std::vector<Ref>& outages);

} // namespace vail::study
