#pragma once

#include "one_line_items.hpp"

#include <vale/shortcircuit/short_circuit_solver.hpp>

#include <QWidget>

#include <optional>
#include <vector>

class QButtonGroup;
class QComboBox;
class QDoubleSpinBox;
class QFormLayout;
class QLabel;
class QLineEdit;
class QPushButton;
class QTableWidget;
class QTreeWidget;
class QTreeWidgetItem;

namespace vale::app {

/// Name for a piece of equipment, such as "Line 2-3 Ckt 1".
[[nodiscard]] QString equipment_name(const NetworkModel& net, Ref ref);

/// Searchable list of everything in the study, grouped by kind.
class EquipmentList : public QWidget {
    Q_OBJECT

public:
    explicit EquipmentList(QWidget* parent = nullptr);
    void show_network(const NetworkModel& net);
    void set_selected(const std::vector<Ref>& refs);
    void focus_search();

signals:
    void chosen(vale::edit::Ref ref);
    void opened(vale::edit::Ref ref); // double-clicked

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

    [[nodiscard]] shortcircuit::FaultSpec spec() const;
    [[nodiscard]] bool from_power_flow() const;
    /// Set up the plain kind of fault the summary table lists: no fault impedance, 1.0 pu everywhere.
    void set_bolted(shortcircuit::FaultType type);

    /// Pass null to blank the result.
    void show_result(const NetworkModel& net, const shortcircuit::FaultResult* result, const QString& problem = {});

signals:
    void changed();
    void summary_requested();
    void clear_requested();

private:
    enum class Shape { ThreePhase, TwoPhaseGround, OnePhaseGround, TwoPhase };
    void update_phases();
    void show_line_fields(bool line);
    void touched();

    std::optional<Ref> location_;
    QFormLayout* form_;
    QLabel* location_label_;
    QComboBox* where_;
    QDoubleSpinBox* percent_;
    QButtonGroup* shapes_;
    QComboBox* phases_;
    QDoubleSpinBox* resistance_;
    QDoubleSpinBox* reactance_;
    QComboBox* pre_fault_;
    QLabel* headline_;
    QLabel* detail_;
    QTableWidget* table_;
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
    void chosen(int bus, vale::shortcircuit::FaultType type);

private:
    QTableWidget* table_;
};

} // namespace vale::app
