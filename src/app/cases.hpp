#pragma once

#include "document.hpp"
#include "equipment_dialog.hpp"

#include <vale/study/cases.hpp>

#include <QDialog>
#include <QWidget>

#include <optional>
#include <string>
#include <vector>

class QAction;
class QListWidget;
class QToolButton;
class QTreeWidget;
class QTreeWidgetItem;

namespace vale::app {

/// Names a saved case.
struct CaseRef {
    enum class Type { PowerFlow, Fault };
    Type type{Type::PowerFlow};
    int id{0};
    bool operator==(const CaseRef&) const = default;
};

/// What a case changes about the network, such as "Load 115%, out of service: Line 2-3". Empty if nothing.
[[nodiscard]] QString conditions_text(const NetworkModel& net, const study::PowerFlowCase& c);
[[nodiscard]] QString conditions_text(const NetworkModel& net, const study::FaultCase& c);
/// The fault itself, such as "1LG A, Line 2-3 at 50%".
[[nodiscard]] QString fault_text(const NetworkModel& net, const study::FaultCase& c);

/// The study's saved cases. It changes nothing itself: the signals ask the window to.
class CaseList : public QWidget {
    Q_OBJECT

public:
    explicit CaseList(QWidget* parent = nullptr);
    void set_new_actions(const QList<QAction*>& actions);
    void show_cases(const Study& study);
    /// Mark the case whose result is on the diagram. `changed` means it no longer matches the saved one.
    void set_shown(std::optional<CaseRef> shown, bool changed = false);
    void select(CaseRef ref);
    [[nodiscard]] std::optional<CaseRef> selected() const;

signals:
    void run_requested(vale::app::CaseRef ref);
    void edit_requested(vale::app::CaseRef ref);
    void duplicate_requested(vale::app::CaseRef ref);
    void delete_requested(vale::app::CaseRef ref);

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    void mark_shown();
    void update_buttons();

    QTreeWidget* tree_;
    QLabel* empty_;
    QToolButton* new_;
    QAction* run_;
    QAction* edit_;
    QAction* duplicate_;
    QAction* delete_;
    std::optional<CaseRef> shown_;
    bool shown_changed_{false};
};

/// Edits the name and conditions of a case. Where a fault is and its type are set in the fault panel instead.
class CaseDialog : public QDialog {
    Q_OBJECT

public:
    CaseDialog(const Study& study, study::PowerFlowCase& draft, QWidget* parent = nullptr);
    CaseDialog(const Study& study, study::FaultCase& draft, QWidget* parent = nullptr);
    void accept() override;

private:
    CaseDialog(const NetworkModel& net, study::Case& draft, QWidget* parent);
    QLineEdit* number(const QString& label, Real& target, Real factor);
    QCheckBox* check(const QString& label, bool& target);
    void build_outages(const NetworkModel& net);
    void update_outage_title();

    study::Case& draft_;
    std::vector<std::string> taken_; // names of the other cases
    QFormLayout* form_;
    QLineEdit* name_;
    QLabel* outage_title_;
    QListWidget* outages_;
    std::vector<std::unique_ptr<NumberField>> fields_;
    std::vector<std::function<void()>> store_;
    std::vector<std::function<QString()>> checks_;
};

} // namespace vale::app
