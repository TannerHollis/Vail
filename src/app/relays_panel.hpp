#pragma once

#include "relay_view.hpp"

#include <vail/study/results.hpp>

#include <functional>
#include <map>

class QCheckBox;
class QDoubleSpinBox;
class QFormLayout;
class QLabel;
class QMenu;
class QPushButton;
class QScrollArea;
class QTableWidget;
class QToolButton;
class QTreeWidget;
class QTreeWidgetItem;

namespace vail::app {

class UnitEdit;

/// The relays of the model in the main window: their settings, operating times and coordination pairs. It changes nothing
/// itself: the signals ask the window to.
class RelaysPanel : public RelayView {
    Q_OBJECT

public:
    explicit RelaysPanel(QWidget* parent = nullptr);

    /// Follow the document after a change.
    void set_study(const Document& doc, const shortcircuit::FaultResult* fault, Document::Change change);
    /// How the pairs do. Null while that is being calculated.
    void set_results(const study::StudyResults* results);
    /// Null when there is no fault on screen.
    void set_fault(const shortcircuit::FaultResult* fault);

    void select(const RelayRef& ref);
    void add_relay(Ref branch, End end);
    void add_element(RelayRef::Part part);
    void delete_selected();
    /// Open the settings of the selected element in a small window in front of `over`, or ask for the relay group.
    void open_settings(QWidget* over = nullptr);
    [[nodiscard]] std::optional<study::PairKey> selected_pair() const;

signals:
    /// The user selected something here.
    void chosen(const vail::app::RelayRef& ref);
    /// The user gave an element another name. Elements go by their names, so whoever commits this has to follow it everywhere.
    void renamed(const vail::app::RelayRef& from, const vail::app::RelayRef& to);
    void added(const vail::app::RelayRef& ref);
    /// The user wants to open a relay group: its breaker, its relays, and its pilot scheme.
    void group_wanted(int relay_id);
    /// The user wants to change one of the relays at a breaker, or with an empty name to add one.
    void device_wanted(int relay_id, const std::string& device);
    void move_wanted(const vail::app::RelayRef& element, const std::string& device);
    void edited(const QString& what, const std::vector<vail::protection::RelayGroup>& relays);
    /// The list of pairs depends on those of this relay being evaluated.
    void pairs_wanted(int relay_id);
    void pair_chosen(const vail::study::PairKey& key);
    void pair_switched(const vail::study::PairKey& key, bool on);
    void new_pair_requested(int relay_id);
    void matrix_requested(const vail::study::PairKey& key);
    void pair_removed(const vail::study::PairKey& key);
    void search_requested(const std::vector<vail::study::PairKey>& keys);
    void margin_changed(double seconds);
    /// Something the user should know about a change.
    void notice(const QString& text);

private:
    using Number = std::function<Real&()>;

    void fill_tree();
    void update_times();
    void update_icons();
    void fill_pairs();
    void update_pair_buttons();
    void follow_selection();

    void build_form();
    void refresh_form();
    [[nodiscard]] bool on_element() const { return selected_ && (selected_->part == Part::Overcurrent || selected_->part == Part::Zone); }
    [[nodiscard]] bool& in_use(); // of the selected element
    /// What a zone can take the current of, for a list: the lines that are coupled with the one of the relay.
    [[nodiscard]] std::vector<std::pair<QString, int>> parallel_lines(const protection::DistanceZone& z) const;
    [[nodiscard]] QString form_shape() const; // the rows of the form depend on this
    void ratios(QFormLayout* form, const std::function<protection::InstrumentTransformers&()>& value);
    void condition(QFormLayout* form, const std::function<std::string&()>& enabled_by, const std::function<bool&()>& trips);
    void overcurrent_form(QFormLayout* form);
    void curve_form(QFormLayout* form);
    void zone_form(QFormLayout* form);
    void update_note();
    UnitEdit* number(QFormLayout* form, const QString& label, const QString& unit, const Number& value, Real lowest, const QString& tip = {});
    QComboBox* choice(QFormLayout* form, const QString& label, const std::vector<std::pair<QString, int>>& options,
                const std::function<int()>& get, const std::function<void(int)>& set, const QString& tip = {});
    void pilot(QFormLayout* form, const std::function<protection::PilotRole&()>& role, const std::function<protection::PilotRole()>& comes_to);
    void check(QFormLayout* form, const QString& label, const std::function<bool&()>& value, const QString& tip = {});
    void name(QFormLayout* form, const std::function<std::string&()>& value);
    /// Hand over the draft as one change.
    void commit(const QString& what);
    [[nodiscard]] protection::OvercurrentElement& oc();
    [[nodiscard]] protection::DistanceZone& zone();

    std::vector<study::Pair> pairs_; // in the list
    study::StudyResults results_;
    bool waiting_{true};
    int wanted_{0}; // the relay of the last pairs_wanted()

    protection::RelayGroup draft_; // the selected relay, as the form edits it
    std::vector<std::function<void()>> refresh_;
    QString shape_;

    QTreeWidget* tree_;
    std::map<RelayRef, QTreeWidgetItem*> rows_;
    QToolButton* add_;
    QMenu* add_menu_;
    QToolButton* delete_;
    QLabel* empty_;
    QWidget* settings_; // a small window with those of the selected element; a breaker has its own dialog
    QLabel* title_;
    QCheckBox* in_use_;
    QLabel* note_;
    QScrollArea* form_area_;
    QDoubleSpinBox* margin_;
    QLabel* pairs_title_;
    QLabel* pairs_note_;
    QTableWidget* pairs_table_;
    QToolButton* add_pair_;
    QPushButton* matrix_;
    QPushButton* remove_;
    QPushButton* search_;
};

} // namespace vail::app
