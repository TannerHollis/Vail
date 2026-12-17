#pragma once

#include <vail/study/coverage.hpp>
#include <vail/study/pairs.hpp>
#include <vail/study/run.hpp>

#include <atomic>
#include <optional>
#include <string>
#include <vector>

/// Studies: building them, solving them, and what changed since someone accepted their results.
namespace vail::study {

[[nodiscard]] FlowNumbers numbers_of(const NetworkModel& net, const powerflow::PowerFlowResult& result);

/// Of a contingency in a power flow study.
struct FlowOutcome {
    int contingency_id{0};
    std::string problem; // why there is no solution
    std::optional<FlowNumbers> numbers;
    std::vector<std::string> changes; // since the accepted numbers
    int low{0};        // buses below their lowest voltage
    int high{0};       // buses above their highest
    int overloaded{0}; // branches above their rating
    bool swing_over{false}; // the sources at the swing bus give more or less Mvar than they can
};

struct StudyResults {
    std::vector<FlowOutcome> flows;
    std::vector<PairOutcome> pairs;
    std::vector<CoverageOutcome> coverage; // of the relays in coordination studies, and of those asked for
};

/// What to solve: one study, one contingency, or everything: all studies and every pair with cases.
struct Scope {
    int study{0};
    int contingency{0};
    std::vector<int> relays; // the pairs and the coverage of these relays as well
};

/// Stops early, with what it has, once `stop` is set.
[[nodiscard]] StudyResults evaluate(const edit::Study& study, const Scope& scope = {}, const std::atomic<bool>* stop = nullptr);

/// Keep these numbers as the accepted ones. Entries without numbers lose theirs.
void accept(Cases& cases, const StudyResults& results);

/// What is different, in words. Differences too small to matter are left out; see docs/STUDIES.md.
[[nodiscard]] std::vector<std::string> differences(const edit::Study& study, const FlowNumbers& accepted, const FlowNumbers& now);

// --- Building studies -------------------------------------------------------

/// Delete a study with its contingencies, or one contingency. Pairs and their cases stay: they belong to the model.
void remove_study(Cases& cases, int id);
void remove_contingency(Cases& cases, int id);

/// Copy with everything in it. The new name says "copy". Returns the new number, or 0 if there is no such entry.
int duplicate_study(Cases& cases, int id);
int duplicate_contingency(Cases& cases, int id);

/// One contingency for each piece of equipment, named after it: the changes of `from_contingency` plus this outage.
/// Skips equipment that is out of service already. Returns how many were added.
int add_outages(edit::Study& study, int from_contingency, const std::vector<Ref>& equipment);

/// The wanted name, with a number after it if another entry of the same parent has it.
[[nodiscard]] std::string free_study_name(const Cases& cases, const std::string& wanted);
[[nodiscard]] std::string free_contingency_name(const Cases& cases, int study_id, const std::string& wanted);

} // namespace vail::study
