#pragma once

#include "document.hpp"

#include <vail/study/results.hpp>

#include <QWidget>

#include <map>
#include <optional>
#include <vector>

class QAction;
class QLabel;
class QMenu;
class QToolButton;
class QTreeWidget;
class QTreeWidgetItem;

namespace vail::app {

/// Names something in the study list.
struct CaseRef {
    /// PowerFlow and Fault are single cases, outside any study. Base is the model without any changes, and has no id.
    /// PairCase belongs to a coordination pair, and is in the panel of those rather than in the list.
    enum class Type { PowerFlow, Fault, Base, Study, Contingency, PairCase };
    Type type{Type::PowerFlow};
    int id{0};
    bool operator==(const CaseRef&) const = default;
};

/// What a case changes about the network, such as "Load 115%, out of service: Line 2-3". Empty if nothing.
[[nodiscard]] QString fault_type_name(shortcircuit::FaultType type);
[[nodiscard]] QString conditions_text(const NetworkModel& net, const study::Case& c);
[[nodiscard]] QString conditions_text(const NetworkModel& net, const study::FaultCase& c);
/// The fault itself, such as "1LG A, Line 2-3 at 50%".
[[nodiscard]] QString fault_text(const NetworkModel& net, const study::FaultSetup& c);
/// Only where it is, such as "Line 2-3 at 50%".
[[nodiscard]] QString fault_place(const NetworkModel& net, const study::FaultSetup& c);
/// Such as "Line 2-3 at 2 SUBA".
[[nodiscard]] QString terminal_text(const Study& study, const study::StudyTerminal& terminal);
/// Such as "SUBA 2-3, then NORTH 1-2": the one that operates first comes first.
[[nodiscard]] QString pair_name(const Study& study, const study::PairKey& key);
[[nodiscard]] QString margin_text(study::PairKind kind, const study::ElementPair& check, const study::PairResult& result);

/// A result in a word or two, and whether it needs a look.
struct Verdict {
    enum class Level { Good, Note, Problem };
    Level level{Level::Good};
    QString brief;    // for the list, such as "0.31 s"
    QString text;     // "Margin too short"
    QString details;  // what has changed, one sentence per line
};
[[nodiscard]] Verdict verdict_of(study::PairKind kind, const study::ElementPair& check, const study::PairResult& result);
[[nodiscard]] Verdict verdict_of(study::PairKind kind, const study::PairCaseOutcome& result, bool accepted);
/// The whole pair, or one of its checks: the worst result, and whether its worst cases are known.
[[nodiscard]] Verdict verdict_of(const study::PairOutcome& pair, const study::ElementPair* check = nullptr);

/// The worst of the cases of a pair, or of one of its checks.
struct WorstResult {
    const study::PairResult* result{nullptr}; // null if there is none, or if no fault says anything
    study::ElementPair check;
    int case_id{0};
};
[[nodiscard]] WorstResult worst_result(const study::PairOutcome& pair, const study::ElementPair* check = nullptr);
[[nodiscard]] Verdict verdict_of(const study::FlowOutcome& result, bool accepted);
/// How far one element sees along one line, and whether load stays clear of it.
[[nodiscard]] Verdict verdict_of(const study::CoverageRow& row);
[[nodiscard]] Verdict verdict_of(const study::LoadRow& row);
[[nodiscard]] Verdict verdict_of(const study::CoverageOutcome& relay);

/// The studies with their contingencies, then the single cases. It changes nothing itself: the signals ask
/// the window to.
class CaseList : public QWidget {
    Q_OBJECT

public:
    explicit CaseList(QWidget* parent = nullptr);
    void set_new_actions(const QList<QAction*>& actions);
    /// Also in the menu of a row, if they apply to it.
    void set_more_actions(const QList<QAction*>& actions);
    void show_cases(const Study& study);
    /// Null while they are being calculated: those on show are then out of date.
    void show_results(const study::StudyResults* results);
    /// Mark what is on the diagram: the open contingency, the base model with 0 or neither with -1, and the case whose result is shown.
    /// `changed` means it no longer matches the saved one.
    void set_shown(int contingency, std::optional<CaseRef> shown, bool changed = false);
    void select(CaseRef ref);
    [[nodiscard]] std::optional<CaseRef> selected() const;

signals:
    void selection_changed();
    void run_requested(vail::app::CaseRef ref);
    void edit_requested(vail::app::CaseRef ref);
    void duplicate_requested(vail::app::CaseRef ref);
    void delete_requested(vail::app::CaseRef ref);

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    void mark_shown();
    void mark_results();
    void update_buttons();

    QTreeWidget* tree_;
    QLabel* empty_;
    QToolButton* new_;
    QAction* run_;
    QAction* edit_;
    QAction* duplicate_;
    QAction* delete_;
    QList<QAction*> more_;
    study::Cases cases_;
    std::map<int, std::vector<study::PairKey>> pairs_in_; // of each coordination study
    std::map<int, std::vector<int>> relays_in_;
    study::StudyResults results_;
    bool waiting_{false};
    int opened_{0}; // the open contingency
    std::optional<CaseRef> shown_;
    bool shown_changed_{false};
};

} // namespace vail::app
