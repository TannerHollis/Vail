#pragma once

#include "curve_plot.hpp"
#include "document.hpp"
#include "reach_plot.hpp"

#include <vale/protection/stepped_event.hpp>

#include <QWidget>

#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <vector>

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QFormLayout;
class QLabel;
class QMenu;
class QPushButton;
class QScrollArea;
class QTableWidget;
class QStackedWidget;
class QTabBar;
class QToolButton;
class QTreeWidget;
class QTreeWidgetItem;

namespace vale::app {

/// What a curve is called in lists.
[[nodiscard]] QString curve_name(protection::TCCCurveType type);

/// Relays of the study: their settings, curves, reach and how they work together. It changes nothing itself:
/// edited() hands the new relays to the window.
class CoordinationPanel : public QWidget {
    Q_OBJECT

public:
    explicit CoordinationPanel(QWidget* parent = nullptr);

    /// Follow the document after a change.
    void set_study(const Document& doc, const shortcircuit::FaultResult* fault, Document::Change change);
    /// Null when there is no fault on screen.
    void set_fault(const shortcircuit::FaultResult* fault);
    /// The line or transformer selected on the diagram, if any.
    void set_branch(const std::optional<Ref>& branch);

    void select(const RelayRef& ref);
    [[nodiscard]] const std::optional<RelayRef>& selected() const { return selected_; }
    /// Draw a curve, or stop drawing it.
    void show_curve(const RelayRef& ref, bool on);
    /// Draw these curves and damage curves, and no others.
    void show_curves(const std::vector<RelayRef>& refs, const std::set<Ref>& damage = {});
    /// Draw the damage curve of a line or transformer, or stop drawing it.
    void show_damage(Ref branch, bool on);
    /// Draw a distance zone on the reach page, or stop drawing it. All are drawn at first.
    void show_zone(const RelayRef& ref, bool on);
    /// Select an element and open the page that shows it.
    void show_element(const RelayRef& ref);
    void show_page(int page) const;
    void add_relay(Ref branch, bool at_from);
    void add_element(RelayRef::Part part);
    void delete_selected();
    void check_pairs();

signals:
    void edited(const QString& what, const std::vector<vale::protection::RelayGroup>& relays);
    void branch_chosen(vale::edit::Ref branch);
    void fault_chosen(const vale::shortcircuit::FaultSpec& fault);
    /// The user wants to enter what the damage curve of this branch needs.
    void damage_data_wanted(vale::edit::Ref branch);

private:
    using Number = std::function<Real&()>;

    [[nodiscard]] const protection::RelayGroup* relay(int id) const;
    [[nodiscard]] const Bus* bus_of(const protection::RelayGroup& relay) const;
    [[nodiscard]] QString place_text(const protection::RelayGroup& relay) const;
    [[nodiscard]] bool exists(const RelayRef& ref) const;
    [[nodiscard]] const protection::RelayGroupEvaluation* seen(int id) const;
    [[nodiscard]] QString label_of(const RelayRef& ref) const;

    void fill_tree();
    void update_times();
    void update_icons();
    void fill_voltages();
    void fill_add_menu();
    void update_plots();
    void update_reach();
    void update_order();
    void update_fault_table();
    void fill_pairs();
    void follow_selection(bool from_tree);

    void build_form();
    void refresh_form();
    [[nodiscard]] bool& in_use(); // of the selected relay or element
    [[nodiscard]] QString form_shape() const; // the rows of the form depend on this
    void relay_form(QFormLayout* form);
    void overcurrent_form(QFormLayout* form);
    void zone_form(QFormLayout* form);
    void update_note();
    void number(QFormLayout* form, const QString& label, const QString& unit, const Number& value, Real lowest, const QString& tip = {});
    void choice(QFormLayout* form, const QString& label, const std::vector<std::pair<QString, int>>& options,
                const std::function<int()>& get, const std::function<void(int)>& set);
    void check(QFormLayout* form, const QString& label, const std::function<bool&()>& value);
    void name(QFormLayout* form, const std::function<std::string&()>& value);
    /// Hand over the draft as one change.
    void commit(const QString& what);
    [[nodiscard]] protection::OvercurrentElement& oc();
    [[nodiscard]] protection::DistanceZone& zone();

    void copy_picture() const;
    void save_picture();
    void draw_page(QPainter& p, const QRectF& area) const;

    std::shared_ptr<const Study> study_;
    int opened_{-1}; // which study it is; see Document::opened()
    bool has_fault_{false};
    std::vector<protection::RelayGroupEvaluation> seen_;
    std::optional<Ref> branch_;
    std::optional<RelayRef> selected_;
    std::map<RelayRef, int> shown_; // curves on the chart, with their color slots
    std::map<Ref, protection::DamageCurve> damage_;       // of every branch with the data for one, without the system's impedance
    std::map<Ref, protection::DamageCurve> damage_exact_; // of those on the chart, as they take fault solutions
    std::map<Ref, Real> damage_amps_;               // in the fault on screen
    std::set<Ref> damage_shown_;
    std::set<RelayRef> zones_hidden_;
    std::vector<protection::PairCheck> pairs_;

    protection::RelayGroup draft_; // the selected relay, as the form edits it
    std::vector<std::function<void()>> refresh_;
    QString shape_;
    bool quiet_{false};

    QTreeWidget* tree_;
    std::map<RelayRef, QTreeWidgetItem*> rows_;
    std::map<Ref, QTreeWidgetItem*> damage_rows_;
    QToolButton* add_;
    QMenu* add_menu_;
    QToolButton* delete_;
    QLabel* title_;
    QCheckBox* in_use_;
    QLabel* note_;
    QScrollArea* form_area_;
    QTabBar* tabs_;
    QStackedWidget* pages_;
    CurvePlot* curves_;
    QLabel* order_;
    ReachPlot* reach_;
    QLabel* reach_note_;
    QTableWidget* fault_table_;
    QLabel* fault_note_;
    QDoubleSpinBox* margin_;
    QLabel* pairs_note_;
    QTableWidget* pairs_table_;
    QComboBox* voltage_;
    QToolButton* fit_;
    QToolButton* cursors_;
    QToolButton* copy_;
    QToolButton* save_;
};

} // namespace vale::app
