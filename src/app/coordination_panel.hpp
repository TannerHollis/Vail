#pragma once

#include "reach_plot.hpp"
#include "relay_view.hpp"
#include "time_plot.hpp"

#include <vail/study/pairs.hpp>
#include <vail/study/trajectory.hpp>
#include <vail/study/trip_times.hpp>

#include <map>
#include <set>

class QComboBox;
class QLabel;
class QMenu;
class QStackedWidget;
class QTabBar;
class QTableWidget;
class QToolButton;

namespace vail::app {

/// What a curve is called in lists.
[[nodiscard]] QString curve_name(protection::TCCCurveType type);

/// The charts of the coordination window: time-current curves, reach, and what operates in the fault on screen. Settings
/// change by dragging a curve, or in the relay list of the main window. It changes nothing itself: edited() hands the new
/// relays to the window.
class CoordinationPanel : public RelayView {
    Q_OBJECT

public:
    explicit CoordinationPanel(QWidget* parent = nullptr);

    /// Follow the document after a change.
    void set_study(const Document& doc, const shortcircuit::FaultResult* fault, Document::Change change);
    /// Null when there is no fault on screen.
    void set_fault(const shortcircuit::FaultResult* fault, const study::FaultCase* asked);
    /// The line or transformer selected on the diagram, if any.
    void set_branch(const std::optional<Ref>& branch) { branch_ = branch; }

    void select(const RelayRef& ref);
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
    /// Draw the two elements of a check and no others. For any element of a relay, its overcurrents that work for faults to
    /// ground or between phases.
    void show_check(const study::PairKey& key, const study::ElementPair& check, bool to_ground);
    /// An element goes by another name from now on.
    void rename(const RelayRef& from, const RelayRef& to);

signals:
    void edited(const QString& what, const std::vector<vail::protection::RelayGroup>& relays);
    /// The user selected an element on a chart, or wants to see its settings.
    void chosen(const vail::app::RelayRef& ref);
    void settings_wanted(const vail::app::RelayRef& ref);
    /// The user wants to enter what the damage curve of this branch needs.
    void damage_data_wanted(vail::edit::Ref branch);

private:
    struct Check {
        study::PairKey key;
        study::ElementPair check;
    };

    void update_icons();
    void fill_voltages();
    void fill_whose();
    void fill_curves_menu();
    void update_plots();
    void update_reach();
    /// Both zones of the check on screen, as seen from the backup.
    void reach_of_check(ReachPlot::Contents& c, QStringList& note);
    /// The same as the lines lie, with the primary at the origin.
    void layout_of_check(ReachPlot::Contents& c, QStringList& note);
    /// Where a backup is on a chart that has the primary at the origin and its line ahead. An impedance z that the backup
    /// measures belongs at `at + z * scale`.
    struct Place {
        Complex at;
        Real scale{1.0}; // for the voltage, and negative if the backup looks the other way
        bool same_line{false};
    };
    /// Nothing if their lines do not meet.
    [[nodiscard]] std::optional<Place> place_of_backup() const;
    /// Solve the fault along its line if that is wanted and has not been done.
    void slide_fault();
    /// Trip times by where the fault is. They take many fault solutions, so only while that page is open.
    void update_times();
    [[nodiscard]] study::TimesRequest times_request(const NetworkModel*& base) const;
    void add_zones(ReachPlot::Contents& c, const protection::RelayGroup& rg, const std::string& only, Complex offset, Real scale, int slot, QStringList& operating);
    void update_order();
    void update_fault_table();
    [[nodiscard]] Real margin_of(const study::PairKey& key) const;
    /// Positive-sequence impedance of a relay's line or transformer, in ohms at its voltage.
    [[nodiscard]] std::optional<Complex> branch_ohms(const protection::RelayGroup& rg) const;
    [[nodiscard]] bool has_zone(const Check& c) const;

    void showEvent(QShowEvent* event) override;
    void copy_picture() const;
    void save_picture();
    void draw_page(QPainter& p, const QRectF& area) const;

    std::optional<Ref> branch_;
    std::optional<Check> check_; // on screen
    bool both_{false};           // the reach page shows the two zones of that check rather than one relay
    std::map<RelayRef, int> shown_; // curves on the chart, with their color slots
    std::map<Ref, protection::DamageCurve> damage_;       // of every branch with the data for one, without the system's impedance
    std::map<Ref, protection::DamageCurve> damage_exact_; // of those on the chart, as they take fault solutions
    std::map<Ref, Real> damage_amps_;               // in the fault on screen
    std::set<Ref> damage_shown_;
    std::set<RelayRef> zones_hidden_;
    std::optional<study::FaultCase> fault_; // on screen
    std::optional<study::FaultCase> slid_;  // what steps_ are for, wherever it is on the line
    std::vector<study::FaultStep> steps_;
    bool from_first_bus_{true};             // how their percents count
    enum Timed { kTheCheck = 0, kEveryRelay = -1 };
    int timed_{kEveryRelay}; // what the time page shows, or the number of a relay
    std::optional<study::TimesRequest> times_for_; // what times_ are
    std::vector<study::LineTimes> times_;

    QTabBar* tabs_;
    QStackedWidget* pages_;
    CurvePlot* curves_;
    QLabel* order_;
    ReachPlot* reach_;
    QLabel* reach_note_;
    TimePlot* time_plot_;
    QLabel* time_note_;
    QComboBox* timed_box_;
    QTableWidget* fault_table_;
    QLabel* fault_note_;
    QToolButton* pick_;
    QMenu* pick_menu_;
    QComboBox* voltage_;
    QComboBox* whose_;
    QToolButton* fit_;
    QToolButton* cursors_;
    QToolButton* blinders_;
    QToolButton* layout_; // experimental
    QToolButton* path_;
    QToolButton* copy_;
    QToolButton* save_;
};

} // namespace vail::app
