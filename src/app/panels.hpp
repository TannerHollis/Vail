#pragma once

#include "one_line_items.hpp"

#include <vail/shortcircuit/short_circuit_solver.hpp>
#include <vail/study/cases.hpp>

#include <QWidget>

#include <optional>
#include <vector>

class QComboBox;
class QDoubleSpinBox;
class QFormLayout;
class QLabel;
class QLineEdit;
class QPushButton;
class QTableWidget;
class QToolButton;
class QTreeWidget;
class QTreeWidgetItem;

namespace vail::app {

/// Name for a piece of equipment, such as "Line 2-3 Ckt 1".
[[nodiscard]] QString equipment_name(const NetworkModel& net, Ref ref);

[[nodiscard]] QString kind_icon(Kind kind);

/// Searchable list of everything in the study, grouped by kind.
class EquipmentList : public QWidget {
    Q_OBJECT

public:
    explicit EquipmentList(QWidget* parent = nullptr);
    void show_network(const NetworkModel& net);
    void set_selected(const std::vector<Ref>& refs);
    void focus_search();

signals:
    void chosen(vail::edit::Ref ref);
    void opened(vail::edit::Ref ref); // double-clicked

private:
    void filter(const QString& text);

    QLineEdit* search_;
    QTreeWidget* tree_;
    std::map<Ref, QTreeWidgetItem*> rows_;
};

/// Main data of the selected equipment.
class PropertiesPanel : public QWidget {
    Q_OBJECT

public:
    explicit PropertiesPanel(QWidget* parent = nullptr);
    void show_selection(const NetworkModel& net, const std::vector<Ref>& refs);

signals:
    void edit_requested();

private:
    QLabel* title_;
    QLabel* kind_;
    QTableWidget* table_;
    QPushButton* edit_;
};

/// A number box that keeps the exact value it was given until the user types another.
struct ExactBox {
    QDoubleSpinBox* box;
    Real exact{0.0};
    Real shown{0.0};
    void set(Real value);
    [[nodiscard]] Real value() const;
};

/// Sets up a fault and shows its result. It does not solve: changed() asks the window to.
class FaultPanel : public QWidget {
    Q_OBJECT

public:
    explicit FaultPanel(QWidget* parent = nullptr);

    /// Fault a bus, or a line at a percentage from its first bus.
    void set_location(const NetworkModel& net, Ref ref, Real percent);
    void clear_location();
    [[nodiscard]] bool has_location() const { return location_.has_value(); }
    [[nodiscard]] Ref location() const { return location_.value_or(Ref{}); }

    /// From now on every fault has these conditions; null for the base model. With a pair open, `pair` is its name and
    /// the fault can be added to it.
    void set_conditions(const study::Case* conditions, const QString& pair);

    /// Show a saved case, with its conditions.
    void load(const NetworkModel& net, const study::FaultCase& saved);
    /// Drop the saved case and its conditions, keeping what the panel itself shows.
    void leave_case();
    /// The case as it was loaded. Its id is 0 when there is none.
    [[nodiscard]] const study::FaultCase& loaded() const { return base_; }
    /// The fault now set up, with the conditions of the loaded case.
    [[nodiscard]] study::FaultCase fault() const;
    [[nodiscard]] bool case_changed() const { return base_.id != 0 && fault() != base_; }

    /// Set up the plain kind of fault the summary table lists: no fault impedance, 1.0 pu everywhere.
    void set_bolted(shortcircuit::FaultType type);

    /// Pass null to blank the result.
    void show_result(const NetworkModel& net, const shortcircuit::FaultResult* result, const QString& problem = {});

signals:
    void changed();
    void clear_requested();
    void save_requested();

private:
    enum class Shape { ThreePhase, TwoPhaseGround, OnePhaseGround, TwoPhase, OneOpen, TwoOpen };
    void show_type(shortcircuit::FaultType type);
    void update_case();
    void update_phases();
    void update_fields();
    [[nodiscard]] bool open_phase() const;
    void touched();

    std::optional<Ref> location_;
    study::FaultCase base_;
    study::FaultCase blank_; // what a new fault starts from: the conditions now open
    QString pair_;           // its name, if one is open
    QString conditions_; // of base_, in words
    QFormLayout* form_;
    QLabel* location_label_;
    QLabel* case_label_;
    QToolButton* save_;
    QComboBox* where_;
    ExactBox percent_;
    QComboBox* types_; // in the order of Shape
    QComboBox* phases_;
    ExactBox resistance_;
    ExactBox reactance_;
    QWidget* impedance_; // both of them
    QComboBox* pre_fault_;
    QLabel* result_title_;
    QLabel* headline_;
    QTableWidget* table_;
    QLabel* note_;
    int pre_fault_before_{0}; // open conductors set it to the power flow
    bool quiet_{false};
};

/// Fault levels at every bus.
class FaultSummary : public QWidget {
    Q_OBJECT

public:
    explicit FaultSummary(QWidget* parent = nullptr);
    void calculate(const NetworkModel& net);
    void clear();

signals:
    void chosen(int bus, vail::shortcircuit::FaultType type);

private:
    QTableWidget* table_;
};

} // namespace vail::app
