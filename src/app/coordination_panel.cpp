#include "coordination_panel.hpp"

#include "cases.hpp"
#include "form_kit.hpp"

#include <vail/core/units.hpp>
#include <vail/study/coverage.hpp>

#include <QApplication>
#include <QClipboard>
#include <QComboBox>
#include <QFileDialog>
#include <QMenu>
#include <QMessageBox>
#include <QPageLayout>
#include <QPainter>
#include <QPdfWriter>
#include <QStackedWidget>
#include <QSvgGenerator>
#include <QTabBar>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <tuple>
#include <utility>

namespace vail::app {

using protection::DirectionMode;
using protection::DistanceLoopType;
using protection::DistanceZone;
using protection::OCQuantity;
using protection::RelayGroup;

namespace {

constexpr int kMostAtFirst = 8; // curves shown when a study opens
constexpr const char* kBetween = " &nbsp;&middot;&nbsp; ";
enum Page { kCurves, kReach, kTimes, kFault };
/// Somewhere along a line: open conductors are in series with it, any other fault is not.
shortcircuit::FaultLocationKind place_along(shortcircuit::FaultType type) {
    return shortcircuit::is_open_phase(type) ? shortcircuit::FaultLocationKind::SeriesLine : shortcircuit::FaultLocationKind::SlidingLine;
}
bool along_line(shortcircuit::FaultLocationKind where) {
    return where == shortcircuit::FaultLocationKind::SlidingLine || where == shortcircuit::FaultLocationKind::SeriesLine;
}

constexpr std::size_t kMostTimed = 8; // relays on the time page

QString seconds(Real s) { return QString("%1 s").arg(s, 0, 'f', 3); }

QColor slot_color(int slot) { return curve_pen(ThemeManager::instance().current().plot, slot, 1.0).color(); }

/// Colors of a relay's zones. The phase and ground zone with the same number share one.
std::vector<int> zone_slots(const RelayGroup& rg) {
    std::vector<int> colors_at;
    std::vector<bool> paired;
    int next = 0;
    for (const DistanceZone& z : rg.distance_zones) {
        int slot = -1;
        for (std::size_t i = 0; i < colors_at.size() && slot < 0; ++i) {
            const DistanceZone& o = rg.distance_zones[i];
            if (paired[i] || o.zone_number != z.zone_number || o.loop_type == z.loop_type) continue;
            slot = colors_at[i];
            paired[i] = true;
        }
        paired.push_back(slot >= 0);
        colors_at.push_back(slot >= 0 ? slot : next++);
    }
    return colors_at;
}

/// Of one element. 0 for a pilot signal.
Real ct_ratio_of(const RelayGroup& rg, const std::string& element) {
    Real ratio = 0.0;
    const auto look = [&](const auto& all) {
        for (const auto& e : all) {
            if (e.id == element) ratio = e.transformers.ct_ratio();
        }
    };
    look(rg.oc_elements);
    look(rg.distance_zones);
    look(rg.diff_elements);
    return ratio;
}

} // namespace

CoordinationPanel::CoordinationPanel(QWidget* parent)
    : RelayView(parent), tabs_(new QTabBar), pages_(new QStackedWidget), curves_(new CurvePlot), order_(strip()), reach_(new ReachPlot), reach_note_(strip()),
      time_plot_(new TimePlot), time_note_(strip()), timed_box_(new QComboBox),
      fault_table_(plain_list({tr("Relay"), tr("Element"), tr("Sees"), tr("Relay time"), tr("Breaker open")})), fault_note_(strip()), pick_(new QToolButton),
      pick_menu_(new QMenu(this)), voltage_(new QComboBox), whose_(new QComboBox), fit_(new QToolButton), cursors_(new QToolButton), blinders_(new QToolButton), layout_(new QToolButton), path_(new QToolButton), copy_(new QToolButton),
      save_(new QToolButton) {
    for (auto* b : {pick_, fit_, copy_, save_, cursors_, blinders_, layout_, path_}) {
        b->setProperty("tool", true);
        b->setIconSize({18, 18});
    }
    // The bar only holds the tools that work on the open page.
    pick_->setToolTip(tr("Choose which curves are drawn"));
    pick_->setPopupMode(QToolButton::InstantPopup);
    pick_->setMenu(pick_menu_);
    connect(pick_menu_, &QMenu::aboutToShow, this, &CoordinationPanel::fill_curves_menu);
    voltage_->setToolTip(tr("Currents on the chart are for this voltage"));
    voltage_->setSizeAdjustPolicy(QComboBox::AdjustToContents);
    whose_->setObjectName("whose");
    whose_->setToolTip(tr("Whose zones are drawn"));
    whose_->setSizeAdjustPolicy(QComboBox::AdjustToContents);
    timed_box_->setObjectName("timed");
    timed_box_->setToolTip(tr("Whose trip times are drawn"));
    timed_box_->setSizeAdjustPolicy(QComboBox::AdjustToContents);
    timed_box_->setMinimumWidth(120); // long names should not keep the window wide
    fit_->setToolTip(tr("Show everything (double-click an empty place on the chart)"));
    cursors_->setCheckable(true);
    cursors_->setToolTip(tr("Two lines to measure the time between. Drag the labels on the right"));
    blinders_->setObjectName("blinders");
    blinders_->setCheckable(true);
    layout_->setObjectName("layout");
    layout_->setCheckable(true);
    path_->setObjectName("path");
    path_->setCheckable(true);
    copy_->setToolTip(tr("Copy the chart as a picture"));
    save_->setToolTip(tr("Save the chart as PDF, SVG or PNG"));

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    QHBoxLayout* row = nullptr;
    layout->addWidget(bar(row));
    row->setContentsMargins(4, 0, 8, 0);
    tabs_->setDrawBase(false);
    tabs_->setExpanding(false);
    tabs_->setUsesScrollButtons(false); // every page stays in sight
    row->addWidget(tabs_, 0, Qt::AlignBottom);
    row->addStretch();
    row->addWidget(whose_);
    row->addWidget(timed_box_);
    row->addWidget(voltage_);
    row->addSpacing(6);
    for (QWidget* w : std::initializer_list<QWidget*>{pick_, cursors_, layout_, path_, blinders_, fit_, copy_, save_}) row->addWidget(w);
    layout->addWidget(pages_, 1);
    const std::tuple<QString, QWidget*, QLabel*> pages[] = {
        {tr("Curves"), curves_, order_}, {tr("Reach"), reach_, reach_note_}, {tr("Times"), time_plot_, time_note_},
        {tr("This Fault"), fault_table_, fault_note_}};
    for (const auto& [name, contents, message] : pages) {
        auto* page = new QWidget;
        auto* column = new QVBoxLayout(page);
        column->setContentsMargins(0, 0, 0, 0);
        column->setSpacing(0);
        column->addWidget(contents, 1);
        column->addWidget(message);
        pages_->addWidget(page);
        tabs_->addTab(name);
    }
    tabs_->setTabToolTip(kTimes, tr("Trip times by where on the line the fault is"));

    connect(curves_, &CurvePlot::chosen, this, [this](const RelayRef& ref) {
        select(ref);
        emit chosen(ref);
    });
    connect(curves_, &CurvePlot::opened, this, &CoordinationPanel::settings_wanted);
    connect(curves_, &CurvePlot::edited, this, [this](const RelayRef& ref, const protection::OvercurrentElement& element, const QString& what) {
        auto relays = study_->relay_groups;
        for (auto& rg : relays) {
            if (rg.id != ref.relay) continue;
            if (auto* e = find_element(rg.oc_elements, ref.element)) *e = element;
        }
        emit edited(what, relays);
    });
    connect(reach_, &ReachPlot::chosen, this, [this](const std::string& id) {
        if (both_ || !selected_) return;
        const RelayRef ref{selected_->relay, Part::Zone, id};
        select(ref);
        emit chosen(ref);
    });
    connect(voltage_, &QComboBox::currentIndexChanged, this, [this] {
        if (!quiet_) update_plots();
    });
    connect(whose_, &QComboBox::activated, this, [this] {
        const int id = whose_->currentData().toInt();
        both_ = id == 0;
        if (id) selected_ = RelayRef{id, Part::Relay, {}};
        curves_->select(selected_);
        update_reach();
    });
    connect(timed_box_, &QComboBox::activated, this, [this] {
        timed_ = timed_box_->currentData().toInt();
        update_times();
    });
    connect(fit_, &QToolButton::clicked, this, [this] {
        if (tabs_->currentIndex() == kReach) reach_->fit();
        else if (tabs_->currentIndex() == kTimes) time_plot_->fit();
        else curves_->fit();
    });
    connect(cursors_, &QToolButton::toggled, curves_, &CurvePlot::show_cursors);
    connect(blinders_, &QToolButton::toggled, reach_, &ReachPlot::show_blinders);
    connect(path_, &QToolButton::toggled, this, &CoordinationPanel::update_reach);
    connect(layout_, &QToolButton::toggled, this, [this] {
        update_reach();
        reach_->fit();
    });
    connect(copy_, &QToolButton::clicked, this, &CoordinationPanel::copy_picture);
    connect(save_, &QToolButton::clicked, this, &CoordinationPanel::save_picture);
    const auto open_page = [this](int page) {
        pages_->setCurrentIndex(page);
        const bool chart = page != kFault;
        for (QWidget* w : std::initializer_list<QWidget*>{fit_, copy_, save_}) w->setVisible(chart);
        pick_->setVisible(page == kCurves || page == kReach);
        timed_box_->setVisible(page == kTimes);
        for (QWidget* w : std::initializer_list<QWidget*>{voltage_, cursors_}) w->setVisible(page == kCurves);
        for (QWidget* w : std::initializer_list<QWidget*>{whose_, blinders_, path_}) w->setVisible(page == kReach);
        layout_->setVisible(page == kReach && both_);
        if (page == kTimes) update_times();
    };
    connect(tabs_, &QTabBar::currentChanged, this, open_page);
    open_page(kCurves);
    update_icons();
    connect(&ThemeManager::instance(), &ThemeManager::changed, this, [this] {
        update_icons();
        if (study_) update_order();
    });
}

void CoordinationPanel::update_icons() {
    pick_->setIcon(themed_icon("add"));
    cursors_->setIcon(themed_icon("cursors"));
    blinders_->setIcon(themed_icon("blinders"));
    layout_->setIcon(themed_icon("layout"));
    path_->setIcon(themed_icon("path"));
    fit_->setIcon(themed_icon("zoom_fit"));
    copy_->setIcon(themed_icon("copy"));
    save_->setIcon(themed_icon("save"));
}

// --- Following the window ---------------------------------------------------

void CoordinationPanel::set_study(const Document& doc, const shortcircuit::FaultResult* fault, Document::Change change) {
    study_ = doc.shared_study();
    const bool other_network = std::exchange(network_changed_, false);
    if (change == Document::Change::Drawing && !other_network) return; // nothing here depends on that
    if (change == Document::Change::Cases && !other_network) {
        update_order();
        update_times(); // the least time between a pair may have changed
        return;
    }
    const bool new_network = change == Document::Change::Network || other_network || opened_ != doc.opened();
    if (opened_ != doc.opened()) {
        opened_ = doc.opened();
        shown_.clear();
        damage_shown_.clear();
        zones_hidden_.clear();
        selected_.reset();
        check_.reset();
        std::vector<RelayRef> phase;
        for (const auto& rg : study_->relay_groups) {
            for (const auto& e : rg.oc_elements) {
                if (rg.uses(e) && e.trips && e.quantity == OCQuantity::PhaseMaxABC) phase.push_back({rg.id, Part::Overcurrent, e.id});
            }
        }
        if (phase.size() <= kMostAtFirst) {
            for (std::size_t i = 0; i < phase.size(); ++i) shown_[phase[i]] = static_cast<int>(i);
        }
        if (!study_->relay_groups.empty()) selected_ = {study_->relay_groups.front().id, Part::Relay, {}};
    }
    if (check_ && (!relay(check_->key.primary_id) || !relay(check_->key.backup_id))) check_.reset();
    both_ = both_ && check_;
    if (selected_ && !exists(*selected_)) {
        selected_ = relay(selected_->relay) ? std::optional(RelayRef{selected_->relay, Part::Relay, {}}) : std::nullopt;
    }
    if (new_network) {
        damage_.clear();
        damage_exact_.clear();
        const auto add_damage = [&](Ref branch) {
            if (auto curve = protection::damage_curve(net(), branch, false)) damage_.emplace(branch, std::move(*curve));
        };
        for (const auto& x : net().transformers_2w()) add_damage({Kind::Transformer2W, x.id});
        for (const auto& l : net().lines()) add_damage({Kind::Line, l.id});
    }
    slid_.reset(); // the relays or the network may have changed
    times_for_.reset();
    fill_voltages();
    const auto asked = fault_;
    set_fault(fault, asked ? &*asked : nullptr);
}

Real CoordinationPanel::margin_of(const study::PairKey& key) const {
    for (const auto& s : study_->cases.pairs) {
        if (s.key() == key) return study::margin_of(study_->cases, s);
    }
    return study_->cases.coordination.min_margin_sec;
}

void CoordinationPanel::set_fault(const shortcircuit::FaultResult* fault, const study::FaultCase* asked) {
    evaluate(fault);
    fault_ = fault && asked ? std::optional(*asked) : std::nullopt;
    damage_amps_.clear();
    if (fault && study_) {
        for (const auto& [branch, curve] : damage_) {
            if (const auto amps = protection::branch_fault_amps(net(), *fault, branch)) damage_amps_[branch] = *amps;
        }
    }
    update_plots();
    update_reach();
    update_times();
    update_fault_table();
}

void CoordinationPanel::showEvent(QShowEvent* event) {
    RelayView::showEvent(event);
    update_times(); // not followed while it was hidden
}

void CoordinationPanel::select(const RelayRef& ref) {
    if (!exists(ref)) return;
    selected_ = ref;
    if (ref.part == Part::Zone) both_ = false;
    if (timed_ > 0) timed_ = ref.relay;
    curves_->select(selected_);
    update_reach();
    update_times();
}

void CoordinationPanel::rename(const RelayRef& from, const RelayRef& to) {
    if (const auto shown = shown_.find(from); shown != shown_.end()) {
        const int slot = shown->second;
        shown_.erase(shown);
        shown_[to] = slot;
    }
    if (zones_hidden_.erase(from)) zones_hidden_.insert(to);
    if (selected_ == from) selected_ = to;
}

// --- What is drawn ----------------------------------------------------------

void CoordinationPanel::show_page(int page) const { tabs_->setCurrentIndex(page); }

bool CoordinationPanel::has_zone(const Check& c) const {
    return exists({c.key.primary_id, Part::Zone, c.check.primary}) || exists({c.key.backup_id, Part::Zone, c.check.backup});
}

void CoordinationPanel::show_check(const study::PairKey& key, const study::ElementPair& check, bool to_ground) {
    if (key.backup_id == 0) { // one relay by itself
        check_.reset();
        both_ = false;
        for (const Part part : {Part::Zone, Part::Overcurrent}) {
            if (const RelayRef ref{key.primary_id, part, check.primary}; exists(ref)) selected_ = ref;
        }
        if (check.primary == protection::kAnyElement && relay(key.primary_id)) selected_ = {key.primary_id, Part::Relay, {}};
        timed_ = key.primary_id;
    } else {
        check_ = Check{key, check};
        both_ = has_zone(*check_);
        timed_ = kTheCheck;
    }
    const bool zone = both_ || (!check_ && selected_ && selected_->part == Part::Zone);
    std::vector<RelayRef> curves;
    for (const auto& [id, element] : {std::pair{key.primary_id, check.primary}, {key.backup_id, check.backup}}) {
        const RelayGroup* rg = relay(id);
        if (!rg) continue;
        for (const auto& e : rg->oc_elements) {
            const bool ground = e.quantity == OCQuantity::NeutralResidual3I0 || e.quantity == OCQuantity::NegativeSeq3I2;
            const bool any = element.empty() || element == protection::kAnyElement;
            if (any ? rg->uses(e) && e.trips && ground == to_ground && e.direction != DirectionMode::Reverse : e.id == element) curves.push_back({id, Part::Overcurrent, e.id});
        }
    }
    const int page = tabs_->currentIndex(); // these two stay open while one goes through the checks
    show_curves(curves);
    tabs_->setCurrentIndex(page == kFault || page == kTimes ? page : zone && curves.empty() ? static_cast<int>(kReach) : static_cast<int>(kCurves));
    curves_->fit();
    update_reach();
    reach_->fit();
    update_times();
    time_plot_->fit();
}

void CoordinationPanel::show_curve(const RelayRef& ref, bool on) {
    if (!on) {
        shown_.erase(ref);
    } else if (!shown_.contains(ref) && exists(ref)) {
        // The first free slot: curves keep their colors while others come and go.
        std::set<int> used;
        for (const auto& [r, slot] : shown_) used.insert(slot);
        int slot = 0;
        while (used.contains(slot)) ++slot;
        shown_[ref] = slot;
    }
    update_plots();
}

void CoordinationPanel::show_damage(Ref branch, bool on) {
    if (on) damage_shown_.insert(branch);
    else damage_shown_.erase(branch);
    update_plots();
}

void CoordinationPanel::show_zone(const RelayRef& ref, bool on) {
    if (on) zones_hidden_.erase(ref);
    else zones_hidden_.insert(ref);
    update_reach();
}

void CoordinationPanel::show_curves(const std::vector<RelayRef>& refs, const std::set<Ref>& damage) {
    shown_.clear();
    damage_shown_ = damage;
    for (const RelayRef& ref : refs) {
        if (exists(ref)) shown_.emplace(ref, static_cast<int>(shown_.size()));
    }
    update_plots();
    tabs_->setCurrentIndex(kCurves);
}

void CoordinationPanel::show_element(const RelayRef& ref) {
    select(ref);
    if (ref.part == Part::Zone) {
        show_zone(ref, true);
        tabs_->setCurrentIndex(kReach);
    }
    if (ref.part != Part::Overcurrent) return;
    show_curve(ref, true);
    tabs_->setCurrentIndex(kCurves);
}

/// Every curve of the study by relay, and damage curves. On the reach page, the zones instead.
void CoordinationPanel::fill_curves_menu() {
    pick_menu_->clear();
    if (!study_) return;
    const bool zones = tabs_->currentIndex() == kReach;
    const auto tick = [this](QMenu* menu, const QString& text, bool on, auto f) {
        QAction* a = menu->addAction(QString(text).replace("&", "&&"));
        a->setCheckable(true);
        a->setChecked(on);
        connect(a, &QAction::triggered, this, f);
    };
    for (const auto& rg : study_->relay_groups) {
        if (zones ? rg.distance_zones.empty() : rg.oc_elements.empty()) continue;
        QMenu* menu = pick_menu_->addMenu(QString::fromStdString(rg.name).replace("&", "&&"));
        for (const auto& e : rg.oc_elements) {
            const RelayRef ref{rg.id, Part::Overcurrent, e.id};
            if (!zones && e.trips) tick(menu, QString::fromStdString(e.id), shown_.contains(ref), [this, ref](bool on) { show_curve(ref, on); });
        }
        for (const auto& z : rg.distance_zones) {
            const RelayRef ref{rg.id, Part::Zone, z.id};
            if (!zones) continue;
            tick(menu, QString::fromStdString(z.id), !zones_hidden_.contains(ref), [this, ref](bool on) {
                both_ = false;
                selected_ = RelayRef{ref.relay, Part::Relay, {}};
                show_zone(ref, on);
            });
        }
    }
    if (pick_menu_->isEmpty()) pick_menu_->addAction(tr("There are no relays in this study"))->setEnabled(false);
    if (zones) return;
    pick_menu_->addSeparator();
    if (!damage_.empty()) {
        QMenu* menu = pick_menu_->addMenu(tr("Damage Curves"));
        for (const auto& [branch, curve] : damage_) {
            tick(menu, equipment_name(net(), branch), damage_shown_.contains(branch), [this, branch](bool on) { show_damage(branch, on); });
        }
    }
    const bool one = branch_ && edit::exists(net(), *branch_);
    QAction* enter = pick_menu_->addAction(one ? tr("Damage Curve of %1...").arg(equipment_name(net(), *branch_).replace("&", "&&"))
                                               : tr("For another damage curve, select a line or transformer on the diagram"));
    enter->setEnabled(one);
    if (!one) return;
    connect(enter, &QAction::triggered, this, [this, branch = *branch_] {
        damage_shown_.insert(branch);
        emit damage_data_wanted(branch);
        show_damage(branch, damage_.contains(branch)); // nothing may have been entered
        if (damage_.contains(branch)) show_page(kCurves);
    });
}

void CoordinationPanel::fill_voltages() {
    const QVariant now = voltage_->currentData();
    std::set<Real, std::greater<>> levels;
    for (const auto& rg : study_->relay_groups) {
        if (const Bus* b = bus_of(rg)) levels.insert(b->base_kv);
    }
    for (const auto& [branch, curve] : damage_) levels.insert(curve.base_kv);
    quiet_ = true;
    voltage_->clear();
    for (const Real kv : levels) voltage_->addItem(tr("%1 kV").arg(kv, 0, 'g', 6), kv);
    voltage_->setCurrentIndex(std::max(voltage_->findData(now), levels.empty() ? -1 : 0));
    quiet_ = false;
}

void CoordinationPanel::fill_whose() {
    whose_->clear();
    if (check_ && has_zone(*check_)) {
        whose_->addItem(tr("%1 and %2").arg(label_of({check_->key.primary_id, Part::Relay, {}}), label_of({check_->key.backup_id, Part::Relay, {}})), 0);
    }
    for (const auto& rg : study_->relay_groups) {
        if (!rg.distance_zones.empty()) whose_->addItem(QString::fromStdString(rg.name), rg.id);
    }
    whose_->setCurrentIndex(whose_->findData(both_ ? 0 : selected_ ? selected_->relay : -1));
}

// --- Charts and tables ------------------------------------------------------

void CoordinationPanel::update_plots() {
    if (!study_) return;
    const Real kv = voltage_->currentData().toDouble();
    std::vector<Curve> curves;
    for (const auto& [ref, slot] : shown_) {
        if (!exists(ref)) continue; // deleted, but undo may bring it back
        const RelayGroup* rg = relay(ref.relay);
        const Bus* bus = bus_of(*rg);
        const auto* device = rg->device_of(ref.element);
        if (!rg->in_service || (device && !device->in_service) || !bus || kv <= 0.0) continue;
        Curve c;
        c.ref = ref;
        c.name = label_of(ref);
        c.slot = slot;
        c.element = *find_element(rg->oc_elements, ref.element);
        if (!c.element.trips) continue; // it has no time
        c.ct_ratio = c.element.transformers.ct_ratio();
        c.scale = bus->base_kv / kv;
        if (const auto* ev = seen(ref.relay)) {
            for (const auto& op : ev->element_ops) {
                if (op.element_type != "OC" || op.element_id != ref.element) continue;
                c.amps = op.operating_quantity * c.ct_ratio;
                c.looks_away = !op.directional_ok;
                c.held_by = op.held_by;
            }
        }
        curves.push_back(std::move(c));
    }
    std::sort(curves.begin(), curves.end(), [](const Curve& a, const Curve& b) { return a.slot < b.slot; });
    std::vector<DamageLine> damage;
    for (const Ref& branch : damage_shown_) {
        if (!damage_.contains(branch) || kv <= 0.0) continue;
        auto found = damage_exact_.find(branch);
        if (found == damage_exact_.end()) {
            auto curve = protection::damage_curve(net(), branch);
            found = damage_exact_.emplace(branch, curve ? std::move(*curve) : damage_.at(branch)).first;
        }
        const Real scale = found->second.base_kv / kv;
        DamageLine d{branch, equipment_name(net(), branch), found->second.points, found->second.ground_shift.value_or(0.0)};
        for (auto& p : d.points) p.amps *= scale;
        if (const auto amps = damage_amps_.find(branch); amps != damage_amps_.end()) {
            d.amps = amps->second * scale;
            d.fault_sec = protection::damage_time_sec(found->second, amps->second);
        }
        damage.push_back(std::move(d));
    }
    curves_->set_curves(std::move(curves), std::move(damage), kv);
    curves_->select(selected_);
    update_order();
}

void CoordinationPanel::update_order() {
    if (!has_fault_) {
        order_->setText(tr("Place a fault on the diagram to see operating times."));
        return;
    }
    std::vector<std::pair<Real, const Curve*>> times;
    for (const Curve& c : curves_->curves()) {
        if (const auto t = c.fault_sec()) times.emplace_back(*t, &c);
    }
    const PlotColors& colors = ThemeManager::instance().current().plot;
    QStringList damage;
    for (const DamageLine& d : curves_->damage()) {
        if (!d.fault_sec) continue;
        const bool late = std::none_of(times.begin(), times.end(), [&d](const auto& t) { return t.first < *d.fault_sec; });
        damage << tr("%1 is damaged after %2%3")
                      .arg(d.name.toHtmlEscaped(), late ? QString("<b style=\"color:%1\">%2</b>").arg(colors.fault.name(), brief_time(*d.fault_sec)) : QString("<b>%1</b>").arg(brief_time(*d.fault_sec)),
                           late ? tr(", and no curve here operates before that") : QString());
    }
    // Zones are not on this chart, but a check can be between one and a curve.
    QStringList zones;
    std::optional<Real> of_check[2];
    bool mixed = false;
    if (check_) {
        const std::pair<int, std::string> sides[] = {{check_->key.primary_id, check_->check.primary}, {check_->key.backup_id, check_->check.backup}};
        for (int i = 0; i < 2; ++i) {
            const auto* ev = seen(sides[i].first);
            const bool zone = exists({sides[i].first, Part::Zone, sides[i].second});
            mixed = mixed || zone;
            if (!ev) continue;
            for (const auto& op : ev->element_ops) {
                if (op.element_id != sides[i].second || !op.picked_up || !op.relay_operate_time_sec) continue;
                of_check[i] = op.relay_operate_time_sec;
                if (zone) zones << tr("%1 <b>%2</b>").arg(label_of({sides[i].first, Part::Zone, op.element_id}).toHtmlEscaped(), brief_time(*of_check[i]));
            }
        }
        if (mixed && of_check[0] && of_check[1]) {
            const Real margin = *of_check[1] - *of_check[0];
            const bool too_short = margin < margin_of(check_->key) - 1e-9;
            zones << tr("Margin %1%2%3").arg(too_short ? QString("<b style=\"color:%1\">").arg(colors.fault.name()) : QString("<b>"), brief_time(margin), too_short ? tr(", too short</b>") : QString("</b>"));
        }
    }
    if (times.empty()) {
        if (!zones.isEmpty()) order_->setText((zones + damage).join(kBetween));
        else order_->setText((QStringList{tr("None of these curves operates for this fault.")} + damage).join(kBetween));
        return;
    }
    std::stable_sort(times.begin(), times.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    // Whether one relay stands behind the other. Between any other two, the time apart means nothing.
    const auto backs_up = [this](const Curve& back, const Curve& front) {
        const RelayGroup* b = relay(back.ref.relay);
        const RelayGroup* f = relay(front.ref.relay);
        if (b->branch == f->branch) return false;
        const auto tb = protection::terminal_of(net(), *b);
        const auto tf = protection::terminal_of(net(), *f);
        return tb && tf && !is_neutral(f->end) && std::find(tb->looks_at.begin(), tb->looks_at.end(), tf->bus) != tb->looks_at.end();
    };
    QStringList parts;
    for (const auto& [t, c] : times) {
        parts << QString("<span style=\"color:%1\">&#9632;</span> %2 <b>%3</b>")
                     .arg(curve_pen(colors, c->slot, 1.0).color().name(), c->name.toHtmlEscaped(), brief_time(t));
    }
    for (std::size_t i = 0; i < times.size(); ++i) {
        for (std::size_t k = 0; k < times.size(); ++k) {
            if (i == k || !backs_up(*times[k].second, *times[i].second)) continue;
            const Real margin = times[k].first - times[i].first;
            const bool short_one = margin < margin_of({times[i].second->ref.relay, times[k].second->ref.relay, study::PairKind::Time}) - 1e-9;
            if (margin < 0.0 && backs_up(*times[i].second, *times[k].second)) continue; // looked at the other way around
            parts << tr("%1 behind %2: %3%4%5")
                         .arg(times[k].second->name.toHtmlEscaped(), times[i].second->name.toHtmlEscaped(),
                              short_one ? QString("<b style=\"color:%1\">").arg(colors.fault.name()) : QString("<b>"), brief_time(margin),
                              short_one ? tr(", too short</b>") : QString("</b>"));
        }
    }
    order_->setText((parts + zones + damage).join(kBetween));
}

std::optional<Complex> CoordinationPanel::branch_ohms(const RelayGroup& rg) const {
    const Bus* bus = bus_of(rg);
    if (!bus) return std::nullopt;
    const Real base = units::base_impedance_ohms(net().base_mva(), bus->base_kv);
    if (rg.branch.kind == Kind::Transformer2W) {
        const auto* x = find_number(net().transformers_2w(), rg.branch.id);
        return x ? std::optional(Complex{x->r1_pu, x->x1_pu} * base) : std::nullopt;
    }
    if (rg.branch.kind != Kind::Line) return std::nullopt;
    const auto* line = find_number(net().lines(), rg.branch.id);
    return line ? std::optional(Complex{line->r1_pu, line->x1_pu} * base) : std::nullopt;
}

/// Zones of a relay with what they measure, moved by `offset` in primary ohms. All of them, or `only` one.
void CoordinationPanel::add_zones(ReachPlot::Contents& c, const RelayGroup& rg, const std::string& only, Complex offset, Real scale, int slot, QStringList& operating) {
    const auto* ev = seen(rg.id);
    const std::vector<int> colors_at = zone_slots(rg);
    for (std::size_t i = 0; i < rg.distance_zones.size(); ++i) {
        const DistanceZone& z = rg.distance_zones[i];
        if (only.empty() ? !rg.uses(z) : z.id != only) continue;
        const QString name = only.empty() ? QString::fromStdString(z.id) : label_of({rg.id, Part::Zone, z.id});
        const int color = only.empty() ? colors_at[i] : slot;
        const Real to_secondary = z.transformers.z_ohms_pri_to_sec_factor();
        const Real to_primary = (z.in_primary_ohms || to_secondary <= 0.0 ? 1.0 : 1.0 / to_secondary) * scale;
        ReachPlot::Zone shape{name.toStdString(), protection::zone_outline(z), z.loop_type == DistanceLoopType::Ground21G, false, z.trips ? std::optional(z.delay_sec) : std::nullopt, color,
                              protection::whole_zone_outline(z), protection::load_limits(z)};
        if (shape.whole.empty()) continue;
        const auto move = [&](std::vector<Complex>& points) {
            for (Complex& p : points) p = p * to_primary + offset;
        };
        move(shape.outline);
        move(shape.whole);
        for (auto& limit : shape.limits) move(limit);
        if (ev) {
            for (const auto& op : ev->element_ops) {
                if (op.element_type != "DIST" || op.element_id != z.id) continue;
                shape.operates = op.picked_up;
                if (op.picked_up && op.relay_operate_time_sec) {
                    operating << QString("<span style=\"color:%1\">&#9632;</span> %2 <b>%3</b>").arg(slot_color(color).name(), name.toHtmlEscaped(), brief_time(*op.relay_operate_time_sec));
                }
                if (!op.held_by.empty()) operating << tr("%1 is held back, because %2 does not pick up").arg(name.toHtmlEscaped(), QString::fromStdString(op.held_by).toHtmlEscaped());
                const QString loop = only.empty() ? QString::fromStdString(op.active_loop) : label_of({rg.id, Part::Relay, {}}) + " " + QString::fromStdString(op.active_loop);
                const bool listed = std::any_of(c.loops.begin(), c.loops.end(), [&](const auto& l) { return l.name == loop; });
                if (op.active_loop.empty() || op.operating_quantity >= 1e5 || listed) continue;
                c.loops.push_back({loop, op.apparent_impedance_ohms * to_primary + offset});
                if (!slid_) continue;
                for (const auto& piece : study::trajectory(steps_, rg.id, z.id, op.active_loop, from_first_bus_)) {
                    ReachPlot::Path path;
                    for (const auto& point : piece) path.points.push_back({point.percent, point.ohms * scale + offset});
                    const bool drawn = std::any_of(c.paths.begin(), c.paths.end(), [&path](const auto& other) { // as phase and ground loops of a 3LG
                        return std::equal(path.points.begin(), path.points.end(), other.points.begin(), other.points.end(),
                                          [](const auto& x, const auto& y) { return std::abs(x.ohms - y.ohms) < 1e-3 * (1.0 + std::abs(y.ohms)); });
                    });
                    if (!drawn) c.paths.push_back(std::move(path));
                }
            }
        }
        if (!only.empty() || !zones_hidden_.contains({rg.id, Part::Zone, z.id})) c.zones.push_back(std::move(shape));
    }
}

void CoordinationPanel::reach_of_check(ReachPlot::Contents& c, QStringList& note) {
    const RelayGroup& primary = *relay(check_->key.primary_id);
    const RelayGroup& backup = *relay(check_->key.backup_id);
    const auto here = protection::terminal_of(net(), backup);
    const auto there = protection::terminal_of(net(), primary);
    const Bus* at = bus_of(backup);
    const Bus* next = bus_of(primary);
    const auto first = branch_ohms(backup);
    const auto second = branch_ohms(primary);
    c.title = tr("From %1").arg(QString::fromStdString(backup.name));
    Complex offset{0.0, 0.0};
    Real scale = 1.0;
    if (here && there && at && next && here->remote_bus == there->bus && first) {
        scale = std::pow(at->base_kv / next->base_kv, 2); // everything at the backup's voltage
        offset = *first;
        c.lines.push_back({{0.0, 0.0}, offset, tr("%1 %2").arg(next->id).arg(QString::fromStdString(next->name))});
        note << tr("Both from %1. With infeed it measures a fault farther away than it is").arg(QString::fromStdString(backup.name).toHtmlEscaped());
    } else if (!here || !there || here->bus != there->bus) {
        note << tr("Each from its own relay: their lines do not follow each other");
    }
    if (second) c.lines.push_back({offset, offset + *second * scale, tr("line end")});
    if (exists({primary.id, Part::Zone, check_->check.primary})) add_zones(c, primary, check_->check.primary, offset, scale, 0, note);
    if (exists({backup.id, Part::Zone, check_->check.backup})) add_zones(c, backup, check_->check.backup, {0.0, 0.0}, 1.0, 1, note);
}

void CoordinationPanel::slide_fault() {
    const bool on_line = fault_ && fault_->where != shortcircuit::FaultLocationKind::Bus;
    path_->setEnabled(on_line);
    path_->setToolTip(on_line ? tr("Show the path of the fault: what the relay measures as it moves along the line")
                              : tr("Place a fault on a line to see what the relay measures as it moves along"));
    if (!on_line || !path_->isChecked()) {
        slid_.reset();
        return;
    }
    study::FaultCase along = *fault_; // the same wherever on the line it is
    along.id = 0;
    along.name.clear();
    along.where = place_along(along.type);
    along.percent = 50.0;
    if (slid_ != along) {
        steps_ = study::slide_fault(study_->network, study_->relay_groups, along);
        slid_ = std::move(along);
    }
    const RelayGroup* viewer = both_ && check_ ? relay(check_->key.primary_id) : selected_ ? relay(selected_->relay) : nullptr;
    from_first_bus_ = !viewer || study::counts_from_first_bus(net(), *viewer, fault_->line_id);
}

std::optional<CoordinationPanel::Place> CoordinationPanel::place_of_backup() const {
    const RelayGroup* primary = check_ ? relay(check_->key.primary_id) : nullptr;
    const RelayGroup* backup = check_ ? relay(check_->key.backup_id) : nullptr;
    if (!primary || !backup) return std::nullopt;
    const auto here = protection::terminal_of(net(), *primary);
    const auto there = protection::terminal_of(net(), *backup);
    const Bus* origin = bus_of(*primary);
    const Bus* other = bus_of(*backup);
    const auto own = branch_ohms(*primary);
    const auto behind = branch_ohms(*backup);
    if (!here || !there || !origin || !other || !own || !behind || other->base_kv <= 0.0) return std::nullopt;
    const Real scale = std::pow(origin->base_kv / other->base_kv, 2); // everything at the primary's voltage
    if (primary->branch == backup->branch) {
        if (here->bus == there->bus) return Place{{0.0, 0.0}, scale, true};
        return Place{*own, -scale, true}; // from the far end, looking back
    }
    if (there->remote_bus == here->bus) return Place{-*behind * scale, scale}; // its line leads up to the primary
    if (there->bus == here->bus) return Place{{0.0, 0.0}, -scale};            // its line leads away behind the primary
    if (there->bus == here->remote_bus) return Place{*own, scale};             // the next line
    if (there->remote_bus == here->remote_bus) return Place{*own + *behind * scale, -scale}; // from beyond, looking back
    return std::nullopt;
}

void CoordinationPanel::layout_of_check(ReachPlot::Contents& c, QStringList& note) {
    const RelayGroup& primary = *relay(check_->key.primary_id);
    const RelayGroup& backup = *relay(check_->key.backup_id);
    const Place place = *place_of_backup();
    const QString name = QString::fromStdString(primary.name);
    c.title = tr("%1 at the origin").arg(name);
    note << tr("Experimental: drawn as the lines lie, with what %1 measures moved to where it is").arg(QString::fromStdString(backup.name).toHtmlEscaped());
    const Complex own = *branch_ohms(primary);
    if (!place.same_line) c.lines.push_back({place.at, place.at + *branch_ohms(backup) * place.scale, {}});
    c.lines.push_back({{0.0, 0.0}, own, tr("line end")});
    if (std::abs(place.at) < 1e-9) {
        c.relays.push_back({tr("%1, %2").arg(name, QString::fromStdString(backup.name)), {0.0, 0.0}});
    } else {
        c.relays.push_back({name, {0.0, 0.0}});
        c.relays.push_back({QString::fromStdString(backup.name), place.at});
        if (std::abs(place.at - own) < 1e-9) c.lines.back().end.clear(); // the backup is marked there
    }
    if (exists({primary.id, Part::Zone, check_->check.primary})) add_zones(c, primary, check_->check.primary, {0.0, 0.0}, 1.0, 0, note);
    if (exists({backup.id, Part::Zone, check_->check.backup})) add_zones(c, backup, check_->check.backup, place.at, place.scale, 1, note);
    const QString backups = label_of({backup.id, Part::Relay, {}}) + " ";
    for (auto& l : c.loops) {
        if (l.name.startsWith(backups)) l.measured = (l.ohms - place.at) / place.scale;
    }
}

void CoordinationPanel::update_reach() {
    if (!study_) return;
    fill_whose();
    ReachPlot::Contents c;
    QStringList note;
    const RelayGroup* rg = selected_ ? relay(selected_->relay) : nullptr;
    slide_fault();
    const bool two = both_ && check_;
    const bool meet = two && place_of_backup();
    layout_->setVisible(two && tabs_->currentIndex() == kReach);
    layout_->setEnabled(meet);
    layout_->setToolTip(meet ? tr("Experimental: put the primary relay at the origin and the backup's line, zone and fault where they physically are")
                             : tr("Experimental: the lines of these two relays do not meet, so they cannot be drawn as they lie"));
    if (meet && layout_->isChecked()) {
        layout_of_check(c, note);
    } else if (two) {
        reach_of_check(c, note);
    } else if (rg) {
        c.title = QString::fromStdString(rg->name);
        c.empty = tr("%1 has no distance zones to show.").arg(c.title);
        if (const auto line = rg->branch.kind != Kind::Line ? std::nullopt : branch_ohms(*rg)) c.lines.push_back({{0.0, 0.0}, *line, tr("line end")});
        add_zones(c, *rg, {}, {0.0, 0.0}, 1.0, 0, note);
        const auto* line = rg->branch.kind != Kind::Line ? nullptr : find_number(net().lines(), rg->branch.id);
        if (const auto ohms = line && study_->cases.coordination.check_load ? study::max_load_ohms(net(), *line) : std::nullopt) c.load = {*ohms, line->max_load_angle_deg};
        if (has_fault_ && note.isEmpty()) note << tr("No zone of %1 operates for this fault.").arg(c.title.toHtmlEscaped());
    } else {
        c.empty = tr("There are no relays in this study.");
    }
    if (!has_fault_) note << tr("Place a fault on the diagram to see what the relay measures.");
    for (const auto& l : c.loops) {
        if (!both_) note << tr("%1 measures %2 Ω ∠%3°").arg(l.name).arg(std::abs(l.ohms), 0, 'f', 2).arg(angle_deg(l.ohms), 0, 'f', 1);
    }
    if (!c.paths.empty()) {
        const auto* line = find_number(net().lines(), fault_->line_id);
        const Bus* start = line ? find_number(net().buses(), from_first_bus_ ? line->bus_from : line->bus_to) : nullptr;
        if (start) {
            note << tr("Dots: the fault every 10% of %1, from %2 %3").arg(equipment_name(net(), {Kind::Line, line->id}).toHtmlEscaped()).arg(start->id)
                        .arg(QString::fromStdString(start->name).toHtmlEscaped()) +
                        (along_line(fault_->where) ? QString() : tr(", with the breakers at both ends closed"));
        }
    }
    reach_note_->setText(note.join(kBetween));
    const bool blocked = std::any_of(c.zones.begin(), c.zones.end(), [](const auto& z) { return !z.limits.empty(); });
    blinders_->setEnabled(blocked);
    blinders_->setToolTip(blocked ? tr("Show the blinders and what they block, or only the true shape of the zones")
                                  : tr("None of these zones is blocked for load. Set blinders in the settings of a zone"));
    reach_->set_contents(std::move(c));
    reach_->select(!both_ && selected_ && selected_->part == Part::Zone ? selected_->element : std::string());
}

study::TimesRequest CoordinationPanel::times_request(const NetworkModel*& base) const {
    study::TimesRequest r;
    base = fault_ ? &study_->network : &net(); // a fault brings its own conditions
    if (fault_) r.fault = *fault_;
    r.fault.id = 0;
    r.fault.name.clear();
    r.fault.where = place_along(r.fault.type);
    r.fault.bus_id = r.fault.line_id = 0;
    r.fault.percent = 50.0;

    const RelayGroup* from = selected_ ? relay(selected_->relay) : nullptr;
    int line = fault_ && fault_->where != shortcircuit::FaultLocationKind::Bus ? fault_->line_id : 0;
    if (timed_ == kTheCheck && check_) {
        const RelayGroup* primary = relay(check_->key.primary_id);
        from = relay(check_->key.backup_id);
        if (primary->branch.kind == Kind::Line) line = primary->branch.id;
        for (const auto& [id, element] : {std::pair{check_->key.primary_id, check_->check.primary}, {check_->key.backup_id, check_->check.backup}}) {
            r.elements.push_back({id, element.empty() ? protection::kAnyElement : element});
        }
        if (protection::in_seconds(check_->key.kind, check_->check)) r.check = study::TimedCheck{check_->key, check_->check, margin_of(check_->key)};
        r.path = study::path_to(net(), from, line);
        // Percents count from the primary, whatever the backup is.
        if (!r.path.empty() && primary->branch.kind == Kind::Line) r.path.back().from_first = primary->end == End::First;
        const auto there = protection::terminal_of(net(), *primary);
        const auto here = protection::terminal_of(net(), *from);
        if (r.path.size() == 2 && here && there && here->remote_bus != there->bus) r.path.erase(r.path.begin());
        return r;
    }
    if (timed_ > 0) {
        from = relay(timed_);
        if (!from) return r;
        for (const auto& z : from->distance_zones) if (from->uses(z) && z.trips) r.elements.push_back({from->id, z.id});
        for (const auto& e : from->oc_elements) if (from->uses(e) && e.trips) r.elements.push_back({from->id, e.id});
        if (from->pilot_scheme.scheme_type != protection::PilotSchemeType::StepDistanceAndOC || !from->diff_elements.empty()) r.elements.push_back({from->id, {}});
    } else {
        for (const auto& rg : study_->relay_groups) if (rg.in_service) r.elements.push_back({rg.id, {}});
    }
    if (line == 0 && from && from->branch.kind == Kind::Line) line = from->branch.id;
    r.path = study::path_to(net(), from, line);
    return r;
}

void CoordinationPanel::update_times() {
    if (!study_ || tabs_->currentIndex() != kTimes || !isVisible()) return;
    if ((timed_ == kTheCheck && !check_) || (timed_ > 0 && !relay(timed_))) timed_ = kEveryRelay;
    timed_box_->clear();
    if (check_) timed_box_->addItem(tr("%1, then %2").arg(label_of({check_->key.primary_id, Part::Relay, check_->check.primary == protection::kAnyElement ? std::string() : check_->check.primary}),
                                                         label_of({check_->key.backup_id, Part::Relay, check_->check.backup == protection::kAnyElement ? std::string() : check_->check.backup})),
                                    static_cast<int>(kTheCheck));
    timed_box_->addItem(tr("Every relay that trips"), static_cast<int>(kEveryRelay));
    for (const auto& rg : study_->relay_groups) timed_box_->addItem(QString::fromStdString(rg.name), rg.id);
    timed_box_->setCurrentIndex(timed_box_->findData(timed_));

    const NetworkModel* base = nullptr;
    const study::TimesRequest wanted = times_request(base);
    if (times_for_ != wanted) {
        times_ = study::times_along(*base, study_->relay_groups, wanted);
        times_for_ = wanted;
    }

    TimePlot::Contents c;
    const QString type = fault_type_name(wanted.fault.type);
    c.title = timed_ == kTheCheck ? tr("Check, %1").arg(type) : timed_ > 0 ? tr("%1, %2").arg(label_of({timed_, Part::Relay, {}}), type) : tr("First trip, %1").arg(type);
    bool solved = false;
    for (const auto& line : times_) {
        const auto* l = find_number(net().lines(), line.line.line_id);
        const auto bus = [&](bool first) {
            const Bus* b = l ? find_number(net().buses(), first == line.line.from_first ? l->bus_from : l->bus_to) : nullptr;
            return b ? tr("%1 %2").arg(b->id).arg(QString::fromStdString(b->name)) : QString();
        };
        c.stretches.push_back({equipment_name(net(), {Kind::Line, line.line.line_id}), l ? std::abs(Complex{l->r1_pu, l->x1_pu}) : 1.0, bus(true), bus(false)});
        solved = solved || !line.places.empty();
    }

    // One curve for each element that trips anywhere on the way.
    struct Found {
        std::size_t element;
        bool on_path;
        Real least;
    };
    std::vector<Found> found;
    for (std::size_t e = 0; e < wanted.elements.size(); ++e) {
        std::optional<Real> least;
        for (const auto& line : times_) {
            for (const auto& place : line.places) {
                if (place.trips[e]) least = std::min(least.value_or(place.trips[e]->seconds), place.trips[e]->seconds);
            }
        }
        if (!least) continue;
        const RelayGroup* rg = relay(wanted.elements[e].relay_id);
        const bool on_path = std::any_of(wanted.path.begin(), wanted.path.end(), [rg](const auto& l) { return rg->branch == Ref{Kind::Line, l.line_id}; });
        found.push_back({e, on_path, *least});
    }
    std::size_t left_out = 0;
    if (timed_ == kEveryRelay) {
        std::stable_sort(found.begin(), found.end(), [](const Found& a, const Found& b) { return std::tuple(!a.on_path, a.least) < std::tuple(!b.on_path, b.least); });
        left_out = found.size() - std::min(found.size(), kMostTimed);
        found.resize(found.size() - left_out);
    }
    for (std::size_t i = 0; i < found.size(); ++i) {
        const auto& e = wanted.elements[found[i].element];
        TimePlot::Series s;
        const bool whole = e.element.empty() || e.element == protection::kAnyElement;
        s.name = timed_ > 0 ? whole ? tr("first trip") : QString::fromStdString(e.element) : label_of({e.relay_id, Part::Relay, whole ? std::string() : e.element});
        s.slot = timed_ == kTheCheck ? static_cast<int>(found[i].element) : static_cast<int>(i);
        s.strong = timed_ != kTheCheck && selected_ && selected_->relay == e.relay_id && (timed_ == kEveryRelay || selected_->element == e.element);
        for (std::size_t l = 0; l < times_.size(); ++l) {
            for (const auto& place : times_[l].places) {
                const auto& trip = place.trips[found[i].element];
                s.points.push_back({{static_cast<int>(l), place.percent}, trip ? std::optional(trip->seconds) : std::nullopt, trip ? QString::fromStdString(trip->element) : QString()});
            }
        }
        c.series.push_back(std::move(s));
    }

    QStringList note;
    if (wanted.check) {
        using protection::PairVerdict;
        const Real least = wanted.check->min_margin_sec;
        protection::PairResult worst;
        Real worst_at = 0.0;
        QString worst_line;
        for (std::size_t l = 0; l < times_.size(); ++l) {
            for (const auto& place : times_[l].places) {
                const auto& r = place.judged;
                const bool good = r.verdict == PairVerdict::Good;
                if (r.margin) {
                    c.gaps.push_back({{static_cast<int>(l), place.percent}, *r.primary_sec, *r.backup_sec, good, {}});
                }
                if (!protection::tells_something(r.verdict) || (protection::tells_something(worst.verdict) && protection::worse(worst, r))) continue;
                worst = r;
                worst_at = place.percent;
                worst_line = c.stretches[l].name;
                if (r.margin) {
                    c.worst = c.gaps.back();
                    c.worst->text = good ? tr("%1 at %2%").arg(seconds(*r.margin)).arg(place.percent, 0, 'f', 0)
                                         : tr("%1 at %2%, needs %3").arg(seconds(*r.margin)).arg(place.percent, 0, 'f', 0).arg(seconds(least));
                } else {
                    c.worst.reset();
                }
            }
        }
        const QString where = tr("at %1% of %2").arg(worst_at, 0, 'f', 0).arg(worst_line.toHtmlEscaped());
        switch (worst.verdict) {
            case PairVerdict::Good:
            case PairVerdict::Short:
            case PairVerdict::Overreach:
                note << (worst.margin ? tr("Least time between them: <b>%1</b> %2, with %3 needed").arg(seconds(*worst.margin), where, seconds(least))
                                      : tr("Only the backup trips, %1").arg(where));
                break;
            case PairVerdict::PrimarySilent: note << tr("The backup trips and the primary does not, %1").arg(where); break;
            case PairVerdict::BothSilent: note << tr("Neither trips, %1").arg(where); break;
            default: note << tr("Nowhere on this line do both trip"); break;
        }
        if (worst.verdict == PairVerdict::Overreach) {
            note << (worst.primary_element.empty() ? tr("Beyond %1 of the primary").arg(QString::fromStdString(wanted.check->check.primary))
                                                   : tr("Beyond %1 of the primary, so its %2 counts").arg(QString::fromStdString(wanted.check->check.primary), QString::fromStdString(worst.primary_element)));
        }
    }
    if (c.series.empty()) {
        c.empty = wanted.path.empty() ? tr("Place a fault on a line, or select the relay of a line, to see trip times along it.")
                  : solved            ? tr("None of these trip for a %1 on this line.").arg(type)
                                      : tr("This fault cannot be solved here. The line may be out of service, or data may be missing.");
    }
    if (fault_ && along_line(fault_->where)) {
        for (std::size_t l = 0; l < wanted.path.size(); ++l) {
            if (wanted.path[l].line_id == fault_->line_id) c.fault = TimePlot::At{static_cast<int>(l), wanted.path[l].from_first ? fault_->percent : 100.0 - fault_->percent};
        }
    }
    note << (fault_ ? tr("%1 under the conditions on screen").arg(type) : tr("%1. Place a fault for another type").arg(type));
    if (left_out) note << tr("%1 more trip").arg(left_out);
    time_note_->setText(note.join(kBetween));
    time_plot_->set_contents(std::move(c));
}

void CoordinationPanel::update_fault_table() {
    struct Row {
        QString relay, element, sees;
        Real time, clear;
    };
    std::vector<Row> rows;
    for (const auto& ev : seen_) {
        const RelayGroup* rg = relay(ev.relay_group_id);
        if (!rg) continue;
        for (const auto& op : ev.element_ops) {
            if (!op.picked_up || !op.relay_operate_time_sec) continue;
            QString sees;
            if (op.element_type == "OC" || op.element_type == "DIFF") {
                sees = tr("%1 A, %2 × pickup").arg(op.operating_quantity * ct_ratio_of(*rg, op.element_id), 0, 'f', 0).arg(op.multiple_of_pickup, 0, 'f', 2);
            } else if (op.element_type == "DIST") {
                const auto* z = find_element(rg->distance_zones, op.element_id);
                sees = QString(z && z->in_primary_ohms ? "%1 %2 Ω ∠%3°" : "%1 %2 Ω ∠%3° secondary")
                           .arg(QString::fromStdString(op.active_loop)).arg(std::abs(op.apparent_impedance_ohms), 0, 'f', 2)
                           .arg(angle_deg(op.apparent_impedance_ohms), 0, 'f', 1);
            } else {
                sees = tr("pilot signal");
            }
            rows.push_back({QString::fromStdString(rg->name), QString::fromStdString(op.element_id), sees, *op.relay_operate_time_sec,
                            op.breaker_clear_time_sec.value_or(*op.relay_operate_time_sec)});
        }
    }
    std::stable_sort(rows.begin(), rows.end(), [](const Row& a, const Row& b) { return a.time < b.time; });
    fault_table_->setRowCount(0);
    for (const Row& r : rows) {
        const int at = fault_table_->rowCount();
        fault_table_->insertRow(at);
        int column = 0;
        for (const QString& text : {r.relay, r.element, r.sees, seconds(r.time), seconds(r.clear)}) {
            fault_table_->setItem(at, column++, new QTableWidgetItem(text));
        }
    }
    fault_note_->setText(!has_fault_    ? tr("Place a fault on the diagram to see which relays operate.")
                         : rows.empty() ? tr("No relay operates for this fault.")
                                        : tr("Everything that operates, fastest first, with all breakers still closed."));
}

// --- Pictures ---------------------------------------------------------------

void CoordinationPanel::draw_page(QPainter& p, const QRectF& area) const {
    if (tabs_->currentIndex() == kReach) reach_->print(p, area);
    else if (tabs_->currentIndex() == kTimes) time_plot_->print(p, area);
    else curves_->print(p, area);
}

void CoordinationPanel::copy_picture() const {
    QImage image(1800, 1800, QImage::Format_RGB32);
    image.setDevicePixelRatio(2.0);
    QPainter p(&image);
    draw_page(p, QRectF(0, 0, 900, 900));
    p.end();
    QApplication::clipboard()->setImage(image);
}

void CoordinationPanel::save_picture() {
    const QString path = QFileDialog::getSaveFileName(this, tr("Save Chart"), tabs_->currentIndex() == kReach ? tr("Reach.pdf") : tabs_->currentIndex() == kTimes ? tr("Time by Distance.pdf") : tr("Curves.pdf"),
                                                      tr("PDF files (*.pdf);;SVG pictures (*.svg);;PNG pictures (*.png)"));
    if (path.isEmpty()) return;
    bool saved = false;
    QPainter p;
    if (path.endsWith(".svg", Qt::CaseInsensitive)) {
        QSvgGenerator svg;
        svg.setFileName(path);
        svg.setSize({900, 900});
        svg.setViewBox(QRect(0, 0, 900, 900));
        saved = p.begin(&svg);
        if (saved) draw_page(p, QRectF(0, 0, 900, 900));
        p.end();
    } else if (path.endsWith(".png", Qt::CaseInsensitive)) {
        QImage image(1800, 1800, QImage::Format_RGB32);
        image.setDevicePixelRatio(2.0);
        p.begin(&image);
        draw_page(p, QRectF(0, 0, 900, 900));
        p.end();
        saved = image.save(path);
    } else {
        QPdfWriter pdf(path);
        pdf.setPageSize(QPageSize(QPageSize::Letter));
        saved = p.begin(&pdf);
        if (saved) {
            // Text sizes are in pixels of a page 800 wide.
            const qreal k = pdf.width() / 800.0;
            p.scale(k, k);
            draw_page(p, QRectF(0, 0, 800, pdf.height() / k));
        }
        p.end();
    }
    if (!saved) QMessageBox::warning(this, tr("Save Chart"), tr("The file could not be written. Is it open in another program?"));
}

} // namespace vail::app
