#pragma once

#include "document.hpp"
#include "equipment_dialog.hpp"

#include <vail/study/cases.hpp>

#include <QDialog>

#include <functional>
#include <memory>
#include <string>
#include <vector>

class QCheckBox;
class QFormLayout;
class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;
class QTableWidget;
class QTableWidgetItem;
class QVBoxLayout;

namespace vail::app {

/// All equipment with the values a case can change. A value typed here takes the place of the one in the base model,
/// and an emptied cell goes back to it.
class ConditionsTable : public QWidget {
    Q_OBJECT

public:
    ConditionsTable(const NetworkModel& net, const study::Case& c, QWidget* parent = nullptr);

    /// Only writes what was changed, so that an untouched table leaves the case as it was.
    void store(study::Case& c) const;
    [[nodiscard]] QTableWidget* table() const { return table_; }
    /// The cell of a value, or of the service status for a column of 1. Null if the equipment has no such value.
    [[nodiscard]] QTableWidgetItem* cell(Ref ref, int column) const;
    static constexpr int kService = 1;
    [[nodiscard]] static int column_of(study::Setting::What what) { return 2 + static_cast<int>(what); }

private:
    struct Row {
        Ref ref;
        bool base_in{true};
    };
    void add(const NetworkModel& net, Ref ref, const study::Case& c);
    void show_value(QTableWidgetItem* item) const;
    void typed(QTableWidgetItem* item);
    void update_rows();
    [[nodiscard]] bool changed(int row) const;

    QLabel* title_;
    QLineEdit* search_;
    QCheckBox* only_changed_;
    QTableWidget* table_;
    std::vector<Row> rows_;
    bool quiet_{false};
};

/// A dialog with a name and some fields, which writes into a draft when the user presses OK.
class FormDialog : public QDialog {
    Q_OBJECT

public:
    void accept() override;

protected:
    /// `taken` are names that others have already.
    FormDialog(const QString& title, std::string& name, std::vector<std::string> taken, QWidget* parent);
    QLineEdit* number(const QString& label, Real& target, Real factor, const QString& unit = {});
    QCheckBox* check(const QString& label, bool& target);
    void notes(std::string& target);
    void flow_setup(study::FlowSetup& target);

    QVBoxLayout* body_; // the form comes first
    QFormLayout* form_;
    std::vector<std::function<void()>> store_;
    std::vector<std::function<QString()>> checks_;

private:
    QLabel* problem_;
    QLineEdit* name_;
    std::vector<std::unique_ptr<NumberField>> fields_;
};

/// Name and conditions of a case or contingency. Where a fault is and its type are set in the fault panel instead.
class CaseDialog : public FormDialog {
    Q_OBJECT

public:
    CaseDialog(const Study& study, study::PowerFlowCase& draft, QWidget* parent = nullptr);
    CaseDialog(const Study& study, study::FaultCase& draft, QWidget* parent = nullptr);
    CaseDialog(const Study& study, study::Contingency& draft, QWidget* parent = nullptr);
    CaseDialog(const Study& study, study::PairCase& draft, QWidget* parent = nullptr);

private:
    void conditions(const NetworkModel& net, study::Case& draft);
};

/// Name, notes and settings of a whole study. For coordination, the settings are its terminals.
class CaseStudyDialog : public FormDialog {
    Q_OBJECT

public:
    CaseStudyDialog(const Study& study, study::CaseStudy& draft, QWidget* parent = nullptr);

private:
    void pick_terminals(const Study& study, study::CaseStudy& draft);
};

/// Picks equipment to take out, one contingency for each.
class OutagesDialog : public QDialog {
    Q_OBJECT

public:
    OutagesDialog(const Study& study, const study::Contingency& from, QWidget* parent = nullptr);
    [[nodiscard]] std::vector<Ref> chosen() const;

private:
    void update_count();

    QListWidget* list_;
    QPushButton* add_;
};

} // namespace vail::app
