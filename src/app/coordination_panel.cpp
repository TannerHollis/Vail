#include "coordination_panel.hpp"

#include "cases.hpp"
#include "form_kit.hpp"
#include "panels.hpp"

#include <vale/core/units.hpp>
#include <vale/edit/relay_edit.hpp>
#include <vale/study/run.hpp>

#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QFrame>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMessageBox>
#include <QPageLayout>
#include <QPainter>
#include <QPdfWriter>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRegularExpression>
#include <QScrollArea>
#include <QSettings>
#include <QSplitter>
#include <QSvgGenerator>
#include <QStackedWidget>
#include <QStyledItemDelegate>
#include <QTabBar>
#include <QTableWidget>
#include <QTimer>
#include <QToolButton>
#include <QTreeWidget>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <set>

namespace vale::app {

namespace {

using protection::DirectionMode;
using protection::DistanceLoopType;
using protection::DistanceZone;
using protection::DistanceZoneShape;
using protection::OCQuantity;
using protection::OvercurrentElement;
using protection::PairCheck;
using protection::PilotSchemeType;
using protection::RelayGroup;
using protection::TCCCurveType;
using Part = RelayRef::Part;

constexpr int kMostAtFirst = 8; // curves shown when a study opens
constexpr const char* kBetween = " &nbsp;&middot;&nbsp; ";
enum Page { kCurves, kReach, kFault, kPairs };

template <class List>
auto* find_by(List& items, const std::string& id) {
    const auto it = std::find_if(items.begin(), items.end(), [&id](const auto& e) { return e.id == id; });
    return it == items.end() ? nullptr : &*it;
}

template <class T>
const T* find_id(const std::vector<T>& items, int id) {
    const auto it = std::find_if(items.begin(), items.end(), [id](const T& t) { return t.id == id; });
    return it == items.end() ? nullptr : &*it;
}

QString seconds(Real s) { return QString("%1 s").arg(s, 0, 'f', 3); }
/// Long times need no thousandths.
QString brief(Real s) { return s < 100.0 ? seconds(s) : QString("%1 s").arg(s, 0, 'f', 0); }

QTableWidget* table(const QStringList& headers) {
    auto* t = new QTableWidget(0, static_cast<int>(headers.size()));
    t->setObjectName("roomy");
    t->setHorizontalHeaderLabels(headers);
    t->verticalHeader()->hide();
    t->setShowGrid(false);
    t->setAlternatingRowColors(true);
    t->setEditTriggers(QAbstractItemView::NoEditTriggers);
    t->setSelectionBehavior(QAbstractItemView::SelectRows);
    t->setSelectionMode(QAbstractItemView::SingleSelection);
    t->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    t->horizontalHeader()->setStretchLastSection(true);
    t->horizontalHeader()->setDefaultAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    return t;
}

QLabel* muted(const QString& text = {}) {
    auto* l = new QLabel(text);
    l->setProperty("role", "muted");
    l->setWordWrap(true);
    return l;
}

/// A message below a page.
QLabel* strip(const QString& text = {}) {
    auto* l = new QLabel(text);
    l->setObjectName("strip");
    l->setWordWrap(true);
    l->setTextFormat(Qt::RichText);
    return l;
}

/// A bar along the top of a part of the panel. They all have the same height, so they read as one.
QFrame* bar(QHBoxLayout*& row) {
    auto* frame = new QFrame;
    frame->setObjectName("bar");
    frame->setFixedHeight(40);
    row = new QHBoxLayout(frame);
    row->setContentsMargins(12, 0, 8, 0);
    row->setSpacing(2);
    return frame;
}

QLabel* titled(const QString& text) {
    auto* l = new QLabel(text);
    l->setProperty("role", "title");
    return l;
}

constexpr int kMark = Qt::UserRole + 1; // the color something has on its chart

/// Fills the box of a ticked row with the color on the chart. The list is then also the legend.
class ElementRow : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;

    void paint(QPainter* p, const QStyleOptionViewItem& option, const QModelIndex& index) const override {
        QStyledItemDelegate::paint(p, option, index);
        const QColor mark = index.data(kMark).value<QColor>();
        if (!mark.isValid() || index.data(Qt::CheckStateRole).toInt() != Qt::Checked || !option.widget) return;
        QStyleOptionViewItem row = option;
        initStyleOption(&row, index);
        const QRectF box = option.widget->style()->subElementRect(QStyle::SE_ItemViewItemCheckIndicator, &row, option.widget);
        p->save();
        p->setRenderHint(QPainter::Antialiasing);
        p->setPen(Qt::NoPen);
        p->setBrush(mark);
        p->drawRoundedRect(box, 3.5, 3.5);
        p->setPen(QPen(mark.lightnessF() > 0.7 ? Qt::black : Qt::white, 1.8, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p->drawPolyline(QPolygonF{box.topLeft() + QPointF(0.25 * box.width(), 0.52 * box.height()), box.topLeft() + QPointF(0.43 * box.width(), 0.70 * box.height()),
                                  box.topLeft() + QPointF(0.76 * box.width(), 0.32 * box.height())});
        p->restore();
    }
};

void set_mark(QTreeWidgetItem* row, bool on, const QColor& color) {
    row->setData(0, kMark, color);
    row->setCheckState(0, on ? Qt::Checked : Qt::Unchecked);
}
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

} // namespace

QString curve_name(TCCCurveType type) {
    switch (type) {
        case TCCCurveType::DefiniteTime: return QObject::tr("Definite time");
        case TCCCurveType::IEEE_ModeratelyInverse_U1: return QObject::tr("IEEE moderately inverse");
        case TCCCurveType::IEEE_VeryInverse_U2: return QObject::tr("IEEE very inverse");
        case TCCCurveType::IEEE_ExtremelyInverse_U3: return QObject::tr("IEEE extremely inverse");
        case TCCCurveType::US_CO2_ShortTimeInverse: return QObject::tr("CO2 short-time inverse");
        case TCCCurveType::US_CO8_Duplicate: return QObject::tr("CO8 inverse (older study)");
        case TCCCurveType::IEC_StandardInverse_A: return QObject::tr("IEC standard inverse (C1)");
        case TCCCurveType::IEC_VeryInverse_B: return QObject::tr("IEC very inverse (C2)");
        case TCCCurveType::IEC_ExtremelyInverse_C: return QObject::tr("IEC extremely inverse (C3)");
        case TCCCurveType::IEC_LongTimeInverse: return QObject::tr("IEC long-time inverse (C4)");
        case TCCCurveType::IEC_ShortTimeInverse: return QObject::tr("IEC short-time inverse (C5)");
        case TCCCurveType::US_CO8_Inverse: return QObject::tr("CO8 inverse");
        case TCCCurveType::US_CO9_VeryInverse: return QObject::tr("CO9 very inverse");
        case TCCCurveType::US_U1_ModeratelyInverse: return QObject::tr("US moderately inverse (U1)");
        case TCCCurveType::US_U2_Inverse: return QObject::tr("US inverse (U2)");
        case TCCCurveType::US_U3_VeryInverse: return QObject::tr("US very inverse (U3)");
        case TCCCurveType::US_U4_ExtremelyInverse: return QObject::tr("US extremely inverse (U4)");
        case TCCCurveType::US_U5_ShortTimeInverse: return QObject::tr("US short-time inverse (U5)");
        case TCCCurveType::Fuse_Fast_K: return QObject::tr("Fast fuse (approximate)");
        case TCCCurveType::Fuse_Slow_T: return QObject::tr("Slow fuse (approximate)");
        case TCCCurveType::CustomEquation: return QObject::tr("Own equation");
        case TCCCurveType::CustomTabular: return QObject::tr("Table of points");
    }
    return {};
}

CoordinationPanel::CoordinationPanel(QWidget* parent)
    : QWidget(parent), tree_(new QTreeWidget), add_(new QToolButton), add_menu_(new QMenu(this)), delete_(new QToolButton), title_(titled({})),
      in_use_(new QCheckBox), note_(muted()), form_area_(new QScrollArea), tabs_(new QTabBar), pages_(new QStackedWidget), curves_(new CurvePlot),
      order_(strip()), reach_(new ReachPlot), reach_note_(strip()),
      fault_table_(table({tr("Relay"), tr("Element"), tr("Sees"), tr("Relay time"), tr("Breaker open")})), fault_note_(strip()),
      margin_(new QDoubleSpinBox), pairs_note_(strip()),
      pairs_table_(table({tr("Result"), tr("Primary"), tr("Time"), tr("Backup"), tr("Time"), tr("Margin"), tr("Fault")})),
      voltage_(new QComboBox), fit_(new QToolButton), cursors_(new QToolButton), copy_(new QToolButton), save_(new QToolButton) {
    for (auto* b : {add_, delete_, fit_, copy_, save_, cursors_}) {
        b->setProperty("tool", true);
        b->setIconSize({18, 18});
    }
    QHBoxLayout* row = nullptr;

    // Left: the relays, and the settings of the selected one.
    tree_->setHeaderHidden(true);
    tree_->setIndentation(14);
    tree_->setColumnCount(3); // name, main settings, time in this fault
    tree_->header()->setStretchLastSection(false);
    tree_->header()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    tree_->header()->setSectionResizeMode(1, QHeaderView::Stretch);
    tree_->header()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    tree_->setItemDelegate(new ElementRow(tree_));
    add_->setToolTip(tr("Add a relay, element or damage curve"));
    add_->setPopupMode(QToolButton::InstantPopup);
    add_->setMenu(add_menu_);
    delete_->setToolTip(tr("Delete the selected relay or element"));
    connect(add_menu_, &QMenu::aboutToShow, this, &CoordinationPanel::fill_add_menu);
    fill_add_menu();
    connect(delete_, &QToolButton::clicked, this, &CoordinationPanel::delete_selected);

    auto* left_top = new QWidget;
    auto* lt = new QVBoxLayout(left_top);
    lt->setContentsMargins(0, 0, 0, 0);
    lt->setSpacing(0);
    lt->addWidget(bar(row));
    row->addWidget(titled(tr("Relays")), 1);
    row->addWidget(add_);
    row->addWidget(delete_);
    lt->addWidget(tree_, 1);

    auto* left_bottom = new QWidget;
    auto* lb = new QVBoxLayout(left_bottom);
    lb->setContentsMargins(0, 0, 0, 0);
    lb->setSpacing(0);
    lb->addWidget(bar(row));
    title_->setMinimumWidth(40); // a long name is cut off rather than widening the panel
    row->addWidget(title_, 1);
    row->addWidget(in_use_);
    note_->setContentsMargins(12, 10, 12, 4);
    lb->addWidget(note_);
    form_area_->setWidgetResizable(true);
    form_area_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    lb->addWidget(form_area_, 1);
    auto* left = new QSplitter(Qt::Vertical);
    left->setObjectName("panes");
    left->setHandleWidth(1);
    left->addWidget(left_top);
    left->addWidget(left_bottom);
    left->setSizes({320, 400});
    left->setChildrenCollapsible(false);

    // Right: the pages. Their bar only holds the tools that work on the open page.
    voltage_->setToolTip(tr("Currents on the chart are for this voltage"));
    voltage_->setSizeAdjustPolicy(QComboBox::AdjustToContents);
    fit_->setToolTip(tr("Show everything (double-click an empty place on the chart)"));
    cursors_->setCheckable(true);
    cursors_->setToolTip(tr("Two lines to measure the time between. Drag the labels on the right"));
    copy_->setToolTip(tr("Copy the chart as a picture"));
    save_->setToolTip(tr("Save the chart as PDF, SVG or PNG"));
    auto* run = new QPushButton(tr("Check Pairs"));
    margin_->setButtonSymbols(QAbstractSpinBox::NoButtons);
    margin_->setRange(0.01, 5.0);
    margin_->setDecimals(2);
    margin_->setSuffix(" s");
    margin_->setKeyboardTracking(false);
    margin_->setValue(QSettings().value("coordination_margin", 0.3).toDouble());
    auto* pair_tools = new QWidget;
    auto* pt = new QHBoxLayout(pair_tools);
    pt->setContentsMargins(0, 0, 0, 0);
    pt->setSpacing(8);
    pt->addWidget(muted(tr("Margin")));
    pt->addWidget(margin_);
    pt->addWidget(run);

    auto* right = new QWidget;
    auto* rl = new QVBoxLayout(right);
    rl->setContentsMargins(0, 0, 0, 0);
    rl->setSpacing(0);
    rl->addWidget(bar(row));
    row->setContentsMargins(4, 0, 8, 0);
    tabs_->setDrawBase(false);
    tabs_->setExpanding(false);
    tabs_->setUsesScrollButtons(false); // every page stays in sight
    row->addWidget(tabs_, 0, Qt::AlignBottom);
    row->addStretch();
    row->addWidget(voltage_);
    row->addSpacing(6);
    for (QWidget* w : std::initializer_list<QWidget*>{cursors_, fit_, copy_, save_, pair_tools}) row->addWidget(w);
    rl->addWidget(pages_, 1);
    const std::tuple<QString, QWidget*, QLabel*> pages[] = {{tr("Curves"), curves_, order_},
                                                            {tr("Reach"), reach_, reach_note_},
                                                            {tr("This Fault"), fault_table_, fault_note_},
                                                            {tr("Pairs"), pairs_table_, pairs_note_}};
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

    auto* both = new QSplitter(Qt::Horizontal);
    both->setObjectName("panes");
    both->setHandleWidth(1);
    both->addWidget(left);
    both->addWidget(right);
    both->setStretchFactor(1, 1);
    left->setMinimumWidth(250);
    both->setSizes({310, 560});
    both->setChildrenCollapsible(false);
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(both);

    connect(in_use_, &QCheckBox::toggled, this, [this](bool on) {
        if (quiet_ || !selected_) return;
        in_use() = on;
        commit(tr("Change %1").arg(in_use_->text()));
    });
    connect(tree_, &QTreeWidget::currentItemChanged, this, [this](QTreeWidgetItem* item) {
        if (quiet_ || !item) return;
        for (const auto& [branch, row] : damage_rows_) {
            if (row != item) continue;
            const Ref chosen = branch;
            selected_.reset();
            follow_selection(true);
            tabs_->setCurrentIndex(kCurves);
            emit branch_chosen(chosen);
            return;
        }
        for (const auto& [ref, row] : rows_) {
            if (row != item) continue;
            selected_ = ref;
            break;
        }
        follow_selection(true);
    });
    connect(tree_, &QTreeWidget::itemChanged, this, [this](QTreeWidgetItem* item, int column) {
        if (quiet_ || column != 0) return;
        for (const auto& [branch, row] : damage_rows_) {
            if (row != item) continue;
            const Ref chosen = branch;
            show_damage(chosen, item->checkState(0) == Qt::Checked);
            return;
        }
        for (const auto& [ref, row] : rows_) {
            if (row != item || ref.part == Part::Relay) continue;
            const RelayRef r = ref;
            const bool on = item->checkState(0) == Qt::Checked;
            if (r.part == Part::Overcurrent) show_curve(r, on);
            else show_zone(r, on);
            return;
        }
    });
    connect(curves_, &CurvePlot::chosen, this, &CoordinationPanel::select);
    connect(curves_, &CurvePlot::edited, this, [this](const RelayRef& ref, const OvercurrentElement& element, const QString& what) {
        auto relays = study_->relay_groups;
        for (auto& rg : relays) {
            if (rg.id != ref.relay) continue;
            if (auto* e = find_by(rg.oc_elements, ref.element)) *e = element;
        }
        emit edited(what, relays);
    });
    connect(reach_, &ReachPlot::chosen, this, [this](const std::string& id) {
        if (selected_) select({selected_->relay, Part::Zone, id});
    });
    connect(voltage_, &QComboBox::currentIndexChanged, this, [this] {
        if (!quiet_) update_plots();
    });
    connect(fit_, &QToolButton::clicked, this, [this] { tabs_->currentIndex() == kReach ? reach_->fit() : curves_->fit(); });
    connect(cursors_, &QToolButton::toggled, curves_, &CurvePlot::show_cursors);
    connect(copy_, &QToolButton::clicked, this, &CoordinationPanel::copy_picture);
    connect(save_, &QToolButton::clicked, this, &CoordinationPanel::save_picture);
    connect(run, &QPushButton::clicked, this, &CoordinationPanel::check_pairs);
    connect(margin_, &QDoubleSpinBox::valueChanged, this, [this](double v) {
        QSettings().setValue("coordination_margin", v);
        if (!pairs_.empty()) check_pairs();
        update_order();
    });
    connect(pairs_table_, &QTableWidget::cellClicked, this, [this](int row, int) {
        if (row < 0 || row >= static_cast<int>(pairs_.size())) return;
        const PairCheck c = pairs_[static_cast<std::size_t>(row)];
        // Show the curves of this pair alone.
        shown_.clear();
        for (const int id : {c.primary_id, c.backup_id}) {
            for (const auto& e : relay(id)->oc_elements) {
                const bool ground = e.quantity == OCQuantity::NeutralResidual3I0 || e.quantity == OCQuantity::NegativeSeq3I2;
                if (e.enabled && ground == study::to_ground(c.fault.fault_type)) show_curve({id, Part::Overcurrent, e.id}, true);
            }
        }
        fill_tree();
        update_plots();
        emit fault_chosen(c.fault);
        curves_->fit();
    });
    const auto open_page = [this, pair_tools](int page) {
        pages_->setCurrentIndex(page);
        const bool chart = page == kCurves || page == kReach;
        for (QWidget* w : std::initializer_list<QWidget*>{fit_, copy_, save_}) w->setVisible(chart);
        voltage_->setVisible(page == kCurves);
        cursors_->setVisible(page == kCurves);
        pair_tools->setVisible(page == kPairs);
    };
    connect(tabs_, &QTabBar::currentChanged, this, open_page);
    open_page(kCurves);
    update_icons();
    connect(&ThemeManager::instance(), &ThemeManager::changed, this, [this] {
        update_icons();
        if (!study_) return;
        fill_tree(); // color samples
        update_order();
        fill_pairs();
    });
}

void CoordinationPanel::update_icons() {
    add_->setIcon(themed_icon("add"));
    delete_->setIcon(themed_icon("delete"));
    cursors_->setIcon(themed_icon("cursors"));
    fit_->setIcon(themed_icon("zoom_fit"));
    copy_->setIcon(themed_icon("copy"));
    save_->setIcon(themed_icon("save"));
}

// --- Looking things up ------------------------------------------------------

const RelayGroup* CoordinationPanel::relay(int id) const { return study_ ? find_id(study_->relay_groups, id) : nullptr; }

const Bus* CoordinationPanel::bus_of(const RelayGroup& relay) const {
    const auto end = protection::terminal_of(study_->network, relay);
    return end ? find_id(study_->network.buses(), end->bus) : nullptr;
}

QString CoordinationPanel::place_text(const RelayGroup& relay) const {
    const Bus* bus = bus_of(relay);
    const QString branch = equipment_name(study_->network, {relay.is_transformer ? Kind::Transformer2W : Kind::Line, relay.branch_id});
    return bus ? tr("%1, at %2 %3").arg(branch).arg(bus->id).arg(QString::fromStdString(bus->name)) : branch;
}

bool CoordinationPanel::exists(const RelayRef& ref) const {
    const RelayGroup* rg = relay(ref.relay);
    if (!rg) return false;
    if (ref.part == Part::Overcurrent) return find_by(rg->oc_elements, ref.element) != nullptr;
    if (ref.part == Part::Zone) return find_by(rg->distance_zones, ref.element) != nullptr;
    return true;
}

const protection::RelayGroupEvaluation* CoordinationPanel::seen(int id) const {
    for (const auto& ev : seen_) {
        if (ev.relay_group_id == id) return &ev;
    }
    return nullptr;
}

QString CoordinationPanel::label_of(const RelayRef& ref) const {
    const RelayGroup* rg = relay(ref.relay);
    const QString name = rg ? QString::fromStdString(rg->name) : QString();
    return ref.element.empty() ? name : name + " " + QString::fromStdString(ref.element);
}

OvercurrentElement& CoordinationPanel::oc() { return *find_by(draft_.oc_elements, selected_->element); }
DistanceZone& CoordinationPanel::zone() { return *find_by(draft_.distance_zones, selected_->element); }

// --- Following the window ---------------------------------------------------

void CoordinationPanel::set_study(const Document& doc, const shortcircuit::FaultResult* fault, Document::Change change) {
    study_ = doc.shared_study();
    if (change == Document::Change::Drawing || change == Document::Change::Cases) return; // nothing here depends on those
    const Study& study = *study_;
    const bool new_network = change == Document::Change::Network || opened_ != doc.opened();
    if (opened_ != doc.opened()) {
        opened_ = doc.opened();
        shown_.clear();
        damage_shown_.clear();
        zones_hidden_.clear();
        selected_.reset();
        std::vector<RelayRef> phase;
        for (const auto& rg : study.relay_groups) {
            for (const auto& e : rg.oc_elements) {
                if (e.enabled && e.quantity == OCQuantity::PhaseMaxABC) phase.push_back({rg.id, Part::Overcurrent, e.id});
            }
        }
        if (phase.size() <= kMostAtFirst) {
            for (std::size_t i = 0; i < phase.size(); ++i) shown_[phase[i]] = static_cast<int>(i);
        }
        if (!study.relay_groups.empty()) selected_ = {study.relay_groups.front().id, Part::Relay, {}};
    }
    if (selected_ && !exists(*selected_)) {
        const bool relay_left = relay(selected_->relay) != nullptr;
        selected_ = relay_left ? std::optional(RelayRef{selected_->relay, Part::Relay, {}}) : std::nullopt;
    }
    const bool had_pairs = !pairs_.empty();
    pairs_.clear();
    fill_pairs();
    pairs_note_->setText(had_pairs ? tr("The study has changed. Check again.")
                                   : tr("Places faults along every line and compares each relay with those that back it up."));
    if (new_network) {
        damage_.clear();
        damage_exact_.clear();
        const auto add_damage = [&](Ref branch) {
            if (auto curve = protection::damage_curve(study.network, branch.id, branch.kind == Kind::Transformer2W, false)) damage_.emplace(branch, std::move(*curve));
        };
        for (const auto& x : study.network.transformers_2w()) add_damage({Kind::Transformer2W, x.id});
        for (const auto& l : study.network.lines()) add_damage({Kind::Line, l.id});
    }
    fill_voltages();
    fill_tree();
    set_fault(fault);
    follow_selection(false);
}

void CoordinationPanel::set_fault(const shortcircuit::FaultResult* fault) {
    has_fault_ = fault != nullptr;
    seen_.clear();
    damage_amps_.clear();
    if (fault && study_) {
        seen_ = protection::ProtectionEngine::evaluate_relays(study_->network, study_->relay_groups, *fault);
        for (const auto& [branch, curve] : damage_) {
            if (const auto amps = protection::branch_fault_amps(study_->network, *fault, branch.id, branch.kind == Kind::Transformer2W)) damage_amps_[branch] = *amps;
        }
    }
    update_plots();
    update_reach();
    update_fault_table();
    update_times();
}

void CoordinationPanel::set_branch(const std::optional<Ref>& branch) {
    branch_ = branch;
    if (!branch || !study_) return;
    const auto on_branch = [&](const RelayGroup& rg) { return rg.branch_id == branch->id && rg.is_transformer == (branch->kind == Kind::Transformer2W); };
    if (const RelayGroup* now = selected_ ? relay(selected_->relay) : nullptr; now && on_branch(*now)) return;
    for (const auto& rg : study_->relay_groups) {
        if (!on_branch(rg)) continue;
        select({rg.id, Part::Relay, {}});
        return;
    }
}

void CoordinationPanel::select(const RelayRef& ref) {
    if (!exists(ref)) return;
    selected_ = ref;
    follow_selection(false);
}

void CoordinationPanel::follow_selection(bool from_tree) {
    if (!from_tree) {
        quiet_ = true;
        const auto row = selected_ ? rows_.find(*selected_) : rows_.end();
        tree_->setCurrentItem(row == rows_.end() ? nullptr : row->second);
        quiet_ = false;
    }
    delete_->setEnabled(selected_.has_value());
    const RelayGroup* rg = selected_ ? relay(selected_->relay) : nullptr;
    draft_ = rg ? *rg : RelayGroup{};
    if (form_shape() != shape_) build_form();
    refresh_form();
    curves_->select(selected_);
    reach_->select(selected_ && selected_->part == Part::Zone ? selected_->element : std::string());
    update_reach();
    if (from_tree && rg) {
        if (selected_->part == Part::Zone) tabs_->setCurrentIndex(kReach);
        if (selected_->part == Part::Overcurrent && tabs_->currentIndex() == kReach) tabs_->setCurrentIndex(kCurves);
        emit branch_chosen({rg->is_transformer ? Kind::Transformer2W : Kind::Line, rg->branch_id});
    }
}

void CoordinationPanel::show_page(int page) const { tabs_->setCurrentIndex(page); }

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
    if (const auto row = rows_.find(ref); row != rows_.end()) {
        quiet_ = true;
        set_mark(row->second, on, on ? slot_color(shown_[ref]) : QColor());
        quiet_ = false;
    }
    update_plots();
}

void CoordinationPanel::show_damage(Ref branch, bool on) {
    if (on) damage_shown_.insert(branch);
    else damage_shown_.erase(branch);
    if (const auto row = damage_rows_.find(branch); row != damage_rows_.end()) {
        quiet_ = true;
        set_mark(row->second, on, ThemeManager::instance().current().plot.text);
        quiet_ = false;
    }
    update_plots();
}

void CoordinationPanel::show_zone(const RelayRef& ref, bool on) {
    if (on) zones_hidden_.erase(ref);
    else zones_hidden_.insert(ref);
    if (const auto row = rows_.find(ref); row != rows_.end()) {
        quiet_ = true;
        row->second->setCheckState(0, on ? Qt::Checked : Qt::Unchecked);
        quiet_ = false;
    }
    update_reach();
}

void CoordinationPanel::show_curves(const std::vector<RelayRef>& refs, const std::set<Ref>& damage) {
    shown_.clear();
    damage_shown_ = damage;
    for (const RelayRef& ref : refs) {
        if (exists(ref)) shown_.emplace(ref, static_cast<int>(shown_.size()));
    }
    fill_tree();
    follow_selection(false);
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

// --- The list ---------------------------------------------------------------

void CoordinationPanel::fill_tree() {
    quiet_ = true;
    std::set<int> closed;
    for (const auto& [ref, row] : rows_) {
        if (ref.part == Part::Relay && !row->isExpanded()) closed.insert(ref.relay);
    }
    const bool first = rows_.empty();
    rows_.clear();
    damage_rows_.clear();
    tree_->clear();
    const QColor faint = ThemeManager::instance().current().muted;
    for (const auto& rg : study_->relay_groups) {
        auto* top = new QTreeWidgetItem(tree_, {QString::fromStdString(rg.name)});
        top->setToolTip(0, place_text(rg));
        QFont bold = top->font(0);
        bold.setWeight(QFont::DemiBold);
        top->setFont(0, bold);
        if (const Bus* bus = bus_of(rg)) top->setText(1, QString::fromStdString(bus->name));
        top->setForeground(1, faint);
        if (!rg.in_service) top->setForeground(0, faint);
        rows_[{rg.id, Part::Relay, {}}] = top;
        for (const auto& e : rg.oc_elements) {
            const RelayRef ref{rg.id, Part::Overcurrent, e.id};
            auto* row = new QTreeWidgetItem(top, {QString::fromStdString(e.id)});
            const auto shown = shown_.find(ref);
            set_mark(row, shown != shown_.end(), shown != shown_.end() ? slot_color(shown->second) : QColor());
            const Real pickup = e.pickup_sec_amps * rg.transformers.ct_ratio();
            QStringList about;
            if (pickup > 0.0) about << tr("%1 A").arg(pickup, 0, 'f', 0);
            if (pickup > 0.0 && e.curve != TCCCurveType::CustomTabular) {
                about << (e.curve == TCCCurveType::DefiniteTime ? tr("%1 s") : tr("dial %1")).arg(e.time_dial, 0, 'g', 4);
            }
            row->setText(1, about.join(", "));
            row->setForeground(1, faint);
            row->setToolTip(0, tr("Tick to draw its curve"));
            if (!e.enabled || !rg.in_service) row->setForeground(0, faint);
            rows_[ref] = row;
        }
        const std::vector<int> colors_at = zone_slots(rg);
        for (std::size_t i = 0; i < rg.distance_zones.size(); ++i) {
            const DistanceZone& z = rg.distance_zones[i];
            const QString reach = z.reach_ohms > 0.0 ? tr("%1 Ω%2, %3 s").arg(z.reach_ohms, 0, 'g', 4).arg(z.in_primary_ohms ? "" : tr(" sec")).arg(z.delay_sec, 0, 'g', 3) : QString();
            auto* row = new QTreeWidgetItem(top, {QString::fromStdString(z.id), reach});
            set_mark(row, !zones_hidden_.contains({rg.id, Part::Zone, z.id}), slot_color(colors_at[i]));
            row->setToolTip(0, tr("Tick to draw it on the Reach page"));
            row->setForeground(1, faint);
            if (!z.enabled || !rg.in_service) row->setForeground(0, faint);
            rows_[{rg.id, Part::Zone, z.id}] = row;
        }
        top->setExpanded(first ? study_->relay_groups.size() <= 6 : !closed.contains(rg.id));
    }
    if (!damage_.empty()) {
        auto* top = new QTreeWidgetItem(tree_, {tr("Damage curves")});
        top->setFlags(Qt::ItemIsEnabled);
        for (const auto& [branch, curve] : damage_) {
            auto* row = new QTreeWidgetItem(top, {equipment_name(study_->network, branch)});
            const bool shown = damage_shown_.contains(branch);
            set_mark(row, shown, ThemeManager::instance().current().plot.text);
            row->setToolTip(0, tr("Tick to draw how long it withstands a fault"));
            damage_rows_[branch] = row;
        }
        top->setExpanded(true);
    }
    if (const auto row = selected_ ? rows_.find(*selected_) : rows_.end(); row != rows_.end()) tree_->setCurrentItem(row->second);
    quiet_ = false;
    update_times();
}

void CoordinationPanel::update_times() {
    quiet_ = true;
    for (const auto& [ref, row] : rows_) {
        QString time;
        if (const auto* ev = ref.part == Part::Relay ? nullptr : seen(ref.relay)) {
            for (const auto& op : ev->element_ops) {
                if (op.element_id != ref.element || op.element_type != (ref.part == Part::Zone ? "DIST" : "OC")) continue;
                if (op.picked_up && op.relay_operate_time_sec) time = brief(*op.relay_operate_time_sec);
            }
        }
        row->setText(2, time);
        row->setTextAlignment(2, Qt::AlignRight | Qt::AlignVCenter);
    }
    for (const auto& [branch, row] : damage_rows_) {
        QString time;
        for (const DamageLine& d : curves_->damage()) {
            if (d.branch == branch && d.fault_sec) time = brief(*d.fault_sec);
        }
        row->setText(2, time);
        row->setTextAlignment(2, Qt::AlignRight | Qt::AlignVCenter);
    }
    quiet_ = false;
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

void CoordinationPanel::fill_add_menu() {
    add_menu_->clear();
    if (branch_ && study_ && edit::exists(study_->network, *branch_)) {
        RelayGroup probe;
        probe.branch_id = branch_->id;
        probe.is_transformer = branch_->kind == Kind::Transformer2W;
        for (const bool from : {true, false}) {
            probe.at_from_terminal = from;
            connect(add_menu_->addAction(tr("Relay on %1").arg(place_text(probe))), &QAction::triggered, this,
                    [this, branch = *branch_, from] { add_relay(branch, from); });
        }
        connect(add_menu_->addAction(tr("Damage Curve of %1...").arg(equipment_name(study_->network, *branch_))), &QAction::triggered, this,
                [this, branch = *branch_] {
            damage_shown_.insert(branch);
            emit damage_data_wanted(branch);
            show_damage(branch, damage_.contains(branch)); // nothing may have been entered
            if (damage_.contains(branch)) show_page(kCurves);
        });
    } else {
        add_menu_->addAction(tr("To add a relay or damage curve, first select a line or transformer on the diagram"))->setEnabled(false);
    }
    add_menu_->addSeparator();
    QAction* element = add_menu_->addAction(tr("Overcurrent Element"));
    QAction* zone = add_menu_->addAction(tr("Distance Zone"));
    element->setEnabled(selected_.has_value());
    zone->setEnabled(selected_.has_value());
    connect(element, &QAction::triggered, this, [this] { add_element(Part::Overcurrent); });
    connect(zone, &QAction::triggered, this, [this] { add_element(Part::Zone); });
}

void CoordinationPanel::add_relay(Ref branch, bool at_from) {
    auto relays = study_->relay_groups;
    auto rg = edit::blank_relay(study_->network, branch.id, branch.kind == Kind::Transformer2W, at_from);
    if (!rg) return;
    for (const auto& other : relays) rg->id = std::max(rg->id, other.id);
    ++rg->id;
    rg->name = "Relay " + std::to_string(rg->id);
    selected_ = {rg->id, Part::Relay, {}};
    relays.push_back(std::move(*rg));
    emit edited(tr("Add Relay"), relays);
}

void CoordinationPanel::add_element(Part part) {
    if (!selected_) return;
    auto relays = study_->relay_groups;
    for (auto& rg : relays) {
        if (rg.id != selected_->relay) continue;
        if (part == Part::Overcurrent) {
            OvercurrentElement e = edit::blank_overcurrent();
            e.id = edit::free_element_name(rg, "51P");
            selected_ = {rg.id, part, e.id};
            rg.oc_elements.push_back(std::move(e));
        } else {
            DistanceZone z = edit::blank_zone(study_->network, rg);
            z.id = edit::free_element_name(rg, "Z" + std::to_string(z.zone_number));
            selected_ = {rg.id, part, z.id};
            rg.distance_zones.push_back(std::move(z));
        }
    }
    const RelayRef added = *selected_;
    emit edited(part == Part::Overcurrent ? tr("Add Overcurrent Element") : tr("Add Distance Zone"), relays);
    if (part == Part::Overcurrent) show_curve(added, true);
    show_page(part == Part::Overcurrent ? kCurves : kReach);
}

void CoordinationPanel::delete_selected() {
    if (!selected_) return;
    auto relays = study_->relay_groups;
    const RelayRef gone = *selected_;
    if (gone.part == Part::Relay) {
        edit::remove_relay(relays, gone.relay);
    } else {
        for (auto& rg : relays) {
            if (rg.id != gone.relay) continue;
            if (gone.part == Part::Overcurrent) std::erase_if(rg.oc_elements, [&](const auto& e) { return e.id == gone.element; });
            else std::erase_if(rg.distance_zones, [&](const auto& e) { return e.id == gone.element; });
        }
    }
    emit edited(gone.part == Part::Relay ? tr("Delete Relay") : tr("Delete Relay Element"), relays);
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
        if (!rg->in_service || !bus || kv <= 0.0) continue;
        Curve c;
        c.ref = ref;
        c.name = label_of(ref);
        c.slot = slot;
        c.element = *find_by(rg->oc_elements, ref.element);
        c.ct_ratio = rg->transformers.ct_ratio();
        c.scale = bus->base_kv / kv;
        if (const auto* ev = seen(ref.relay)) {
            for (const auto& op : ev->element_ops) {
                if (op.element_type != "OC" || op.element_id != ref.element) continue;
                c.amps = op.operating_quantity * c.ct_ratio;
                c.looks_away = !op.directional_ok;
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
            auto curve = protection::damage_curve(study_->network, branch.id, branch.kind == Kind::Transformer2W);
            found = damage_exact_.emplace(branch, curve ? std::move(*curve) : damage_.at(branch)).first;
        }
        const Real scale = found->second.base_kv / kv;
        DamageLine d{branch, equipment_name(study_->network, branch), found->second.points, found->second.ground_shift.value_or(0.0)};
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
    update_times();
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
                      .arg(d.name.toHtmlEscaped(), late ? QString("<b style=\"color:%1\">%2</b>").arg(colors.fault.name(), brief(*d.fault_sec)) : QString("<b>%1</b>").arg(brief(*d.fault_sec)),
                           late ? tr(", and no curve here operates before that") : QString());
    }
    if (times.empty()) {
        order_->setText((QStringList{tr("None of these curves operates for this fault.")} + damage).join(kBetween));
        return;
    }
    std::stable_sort(times.begin(), times.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    // Whether one relay stands behind the other. Between any other two, the time apart means nothing.
    const auto backs_up = [this](const Curve& back, const Curve& front) {
        const RelayGroup* b = relay(back.ref.relay);
        const RelayGroup* f = relay(front.ref.relay);
        if (b->branch_id == f->branch_id && b->is_transformer == f->is_transformer) return false;
        const auto tb = protection::terminal_of(study_->network, *b);
        const auto tf = protection::terminal_of(study_->network, *f);
        return tb && tf && tb->remote_bus == tf->bus;
    };
    QStringList parts;
    for (const auto& [t, c] : times) {
        parts << QString("<span style=\"color:%1\">&#9632;</span> %2 <b>%3</b>")
                     .arg(curve_pen(colors, c->slot, 1.0).color().name(), c->name.toHtmlEscaped(), brief(t));
    }
    for (std::size_t i = 0; i < times.size(); ++i) {
        for (std::size_t k = 0; k < times.size(); ++k) {
            if (i == k || !backs_up(*times[k].second, *times[i].second)) continue;
            const Real margin = times[k].first - times[i].first;
            const bool short_one = margin < margin_->value() - 1e-9;
            if (margin < 0.0 && backs_up(*times[i].second, *times[k].second)) continue; // looked at the other way around
            parts << tr("%1 behind %2: %3%4%5")
                         .arg(times[k].second->name.toHtmlEscaped(), times[i].second->name.toHtmlEscaped(),
                              short_one ? QString("<b style=\"color:%1\">").arg(colors.fault.name()) : QString("<b>"), brief(margin),
                              short_one ? tr(", too short</b>") : QString("</b>"));
        }
    }
    order_->setText((parts + damage).join(kBetween));
}

void CoordinationPanel::update_reach() {
    ReachPlot::Contents c;
    const RelayGroup* rg = selected_ ? relay(selected_->relay) : nullptr;
    if (!rg) {
        c.empty = tr("Select a relay in the list to see its distance zones.");
        reach_note_->setText(tr("Distance zones of the selected relay."));
        reach_->set_contents(std::move(c));
        return;
    }
    c.title = QString::fromStdString(rg->name);
    c.empty = tr("%1 has no distance zones to show. Add one, or tick it in the list.").arg(c.title);
    const Bus* bus = bus_of(*rg);
    if (const auto* line = rg->is_transformer ? nullptr : find_id(study_->network.lines(), rg->branch_id); line && bus) {
        c.line = Complex{line->r1_pu, line->x1_pu} * units::base_impedance_ohms(study_->network.base_mva(), bus->base_kv);
    }
    const auto* ev = seen(rg->id);
    const Real to_secondary = rg->transformers.z_ohms_pri_to_sec_factor();
    const std::vector<int> colors_at = zone_slots(*rg);
    QStringList operating;
    for (std::size_t i = 0; i < rg->distance_zones.size(); ++i) {
        const DistanceZone& z = rg->distance_zones[i];
        if (!z.enabled) continue;
        const Real to_primary = z.in_primary_ohms || to_secondary <= 0.0 ? 1.0 : 1.0 / to_secondary;
        ReachPlot::Zone shape{z.id, protection::zone_outline(z), z.loop_type == DistanceLoopType::Ground21G, false, z.delay_sec, colors_at[i]};
        if (shape.outline.empty()) continue;
        for (Complex& p : shape.outline) p *= to_primary;
        if (ev) {
            for (const auto& op : ev->element_ops) {
                if (op.element_type != "DIST" || op.element_id != z.id) continue;
                shape.operates = op.picked_up;
                if (op.picked_up && op.relay_operate_time_sec) {
                    operating << QString("<span style=\"color:%1\">&#9632;</span> %2 <b>%3</b>")
                                     .arg(slot_color(colors_at[i]).name(), QString::fromStdString(z.id).toHtmlEscaped(), brief(*op.relay_operate_time_sec));
                }
                const QString loop = QString::fromStdString(op.active_loop);
                const bool listed = std::any_of(c.loops.begin(), c.loops.end(), [&](const auto& l) { return l.name == loop; });
                if (!loop.isEmpty() && op.operating_quantity < 1e5 && !listed) c.loops.push_back({loop, op.apparent_impedance_ohms * to_primary});
            }
        }
        if (!zones_hidden_.contains({rg->id, Part::Zone, z.id})) c.zones.push_back(std::move(shape));
    }
    if (!has_fault_) {
        reach_note_->setText(tr("Place a fault on the diagram to see what the relay measures."));
    } else {
        if (operating.isEmpty()) operating << tr("No zone of %1 operates for this fault.").arg(c.title.toHtmlEscaped());
        for (const auto& l : c.loops) operating << tr("%1 measures %2 Ω ∠%3°").arg(l.name).arg(std::abs(l.ohms), 0, 'f', 2).arg(angle_deg(l.ohms), 0, 'f', 1);
        reach_note_->setText(operating.join(kBetween));
    }
    reach_->set_contents(std::move(c));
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
                sees = tr("%1 A, %2 × pickup").arg(op.operating_quantity * rg->transformers.ct_ratio(), 0, 'f', 0).arg(op.multiple_of_pickup, 0, 'f', 2);
            } else if (op.element_type == "DIST") {
                const auto* z = find_by(rg->distance_zones, op.element_id);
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

void CoordinationPanel::check_pairs() {
    if (!study_) return;
    protection::PairOptions options;
    options.min_margin_sec = margin_->value();
    const auto issues = edit::check_fault_data(study_->network, true);
    const auto blocking = std::find_if(issues.begin(), issues.end(), [](const auto& i) { return i.blocks_solution; });
    if (blocking != issues.end()) {
        pairs_.clear();
        fill_pairs();
        pairs_note_->setText(tr("Faults cannot be solved yet: %1").arg(QString::fromStdString(blocking->text)));
        return;
    }
    QApplication::setOverrideCursor(Qt::WaitCursor);
    pairs_ = protection::check_pairs(study_->network, study_->relay_groups, options);
    QApplication::restoreOverrideCursor();
    fill_pairs();
    const auto count = [this](PairCheck::Verdict v) { return std::count_if(pairs_.begin(), pairs_.end(), [v](const auto& c) { return c.verdict == v; }); };
    pairs_note_->setText(pairs_.empty() ? tr("No relay backs up another: there is no relay on a neighboring branch that looks towards one of these.")
                                        : tr("%1 checks: %2 too short, %3 where the primary does not operate, %4 where the backup does not, %5 good, "
                                             "%6 where the backup does not feed the fault. Click one to see it.")
                                              .arg(pairs_.size())
                                              .arg(count(PairCheck::Verdict::Short))
                                              .arg(count(PairCheck::Verdict::PrimarySilent))
                                              .arg(count(PairCheck::Verdict::BackupSilent))
                                              .arg(count(PairCheck::Verdict::Good))
                                              .arg(count(PairCheck::Verdict::NotFeeding)));
}

void CoordinationPanel::fill_pairs() {
    pairs_table_->setRowCount(0);
    pairs_table_->setRowCount(static_cast<int>(pairs_.size()));
    const PlotColors& colors = ThemeManager::instance().current().plot;
    for (std::size_t i = 0; i < pairs_.size(); ++i) {
        const PairCheck& c = pairs_[i];
        QString result;
        switch (c.verdict) {
            case PairCheck::Verdict::Short: result = tr("Too short"); break;
            case PairCheck::Verdict::PrimarySilent: result = tr("Primary does not operate"); break;
            case PairCheck::Verdict::BackupSilent: result = tr("Backup does not operate"); break;
            case PairCheck::Verdict::Good: result = tr("Good"); break;
            case PairCheck::Verdict::NotFeeding: result = tr("Backup not involved"); break;
        }
        study::FaultCase f;
        f.where = c.fault.location_kind;
        f.line_id = c.fault.target_line_id;
        f.percent = c.fault.line_location_pct;
        f.type = c.fault.fault_type;
        const auto time = [](const std::optional<Real>& t) { return t ? seconds(*t) : QString("-"); };
        const QString columns[] = {result,
                                   label_of({c.primary_id, Part::Relay, c.primary_element}),
                                   time(c.primary_sec),
                                   label_of({c.backup_id, Part::Relay, c.backup_element}),
                                   time(c.backup_sec),
                                   time(c.margin_sec()),
                                   fault_text(study_->network, f)};
        int column = 0;
        for (const QString& text : columns) {
            auto* item = new QTableWidgetItem(text);
            if (column == 0 && (c.verdict == PairCheck::Verdict::Short || c.verdict == PairCheck::Verdict::PrimarySilent)) item->setForeground(colors.fault);
            pairs_table_->setItem(static_cast<int>(i), column++, item);
        }
    }
}

// --- Settings ---------------------------------------------------------------

QString CoordinationPanel::form_shape() const {
    if (!selected_) return "none";
    QString shape = QString("%1 ").arg(static_cast<int>(selected_->part));
    if (selected_->part == Part::Overcurrent) {
        const auto& e = *find_by(draft_.oc_elements, selected_->element);
        shape += QString("%1 %2 %3").arg(static_cast<int>(e.curve)).arg(e.inst_enabled).arg(e.direction != DirectionMode::NonDirectional);
    } else if (selected_->part == Part::Zone) {
        const auto& z = *find_by(draft_.distance_zones, selected_->element);
        shape += QString("%1 %2 %3 %4").arg(static_cast<int>(z.shape)).arg(static_cast<int>(z.loop_type)).arg(z.load_encroachment_enabled).arg(z.in_primary_ohms);
    } else {
        shape += QString("%1 %2").arg(selected_->relay).arg(static_cast<int>(draft_.pilot_scheme.scheme_type)); // the list of remote relays differs
        for (const auto& rg : study_->relay_groups) shape += QString(" %1 %2").arg(rg.id).arg(QString::fromStdString(rg.name));
    }
    return shape;
}

void CoordinationPanel::build_form() {
    shape_ = form_shape();
    refresh_.clear();
    auto* page = new QWidget;
    auto* form = new QFormLayout(page);
    form->setContentsMargins(12, 6, 12, 12);
    form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    form->setHorizontalSpacing(8);
    form->setVerticalSpacing(8);
    if (selected_) {
        if (selected_->part == Part::Relay) relay_form(form);
        else if (selected_->part == Part::Overcurrent) overcurrent_form(form);
        else zone_form(form);
    }
    // A field of the old form may be the one that asked for this.
    if (QWidget* old = form_area_->takeWidget()) {
        old->hide();
        old->blockSignals(true);
        for (QObject* o : old->findChildren<QObject*>()) o->blockSignals(true);
        old->deleteLater();
    }
    form_area_->setWidget(page);
}

void CoordinationPanel::refresh_form() {
    quiet_ = true;
    for (const auto& r : refresh_) r();
    title_->setText(selected_ ? label_of(*selected_) : tr("Settings"));
    title_->setToolTip(title_->text());
    in_use_->setVisible(selected_.has_value());
    in_use_->setText(selected_ && selected_->part == Part::Relay ? tr("In service") : tr("In use"));
    in_use_->setChecked(selected_ && in_use());
    quiet_ = false;
    update_note();
}

bool& CoordinationPanel::in_use() {
    if (selected_->part == Part::Overcurrent) return oc().enabled;
    if (selected_->part == Part::Zone) return zone().enabled;
    return draft_.in_service;
}

void CoordinationPanel::update_note() {
    if (!study_ || study_->relay_groups.empty()) {
        note_->setText(tr("There are no relays in this study. Select a line or transformer on the diagram, then choose Add."));
        return;
    }
    if (!selected_) {
        note_->setText(tr("Select a relay or element to see its settings."));
        return;
    }
    QString text = place_text(draft_);
    QStringList missing;
    if (draft_.transformers.ct_ratio() <= 0.0 || draft_.transformers.ct_primary_amps <= 0.0) missing << tr("the CT ratio of the relay");
    if (selected_->part == Part::Overcurrent) {
        const auto& e = *find_by(draft_.oc_elements, selected_->element);
        if (e.pickup_sec_amps <= 0.0 && !(e.inst_enabled && e.inst_pickup_sec_amps > 0.0)) missing << tr("a pickup");
        else if (e.pickup_sec_amps > 0.0) text += tr("\nPickup is %1 A primary.").arg(e.pickup_sec_amps * draft_.transformers.ct_ratio(), 0, 'f', 0);
        if (e.curve == TCCCurveType::CustomTabular && e.tabular_points.empty()) missing << tr("the points of the curve");
    }
    if (selected_->part == Part::Zone && find_by(draft_.distance_zones, selected_->element)->reach_ohms <= 0.0) missing << tr("a reach");
    if (!missing.isEmpty()) text += tr("\nStill to enter: %1.").arg(missing.join(", "));
    note_->setText(text);
}

void CoordinationPanel::commit(const QString& what) {
    auto relays = study_->relay_groups;
    for (auto& rg : relays) {
        if (rg.id == draft_.id) rg = draft_;
    }
    emit edited(what, relays);
}

void CoordinationPanel::number(QFormLayout* form, const QString& label, const QString& unit, const Number& value, Real lowest, const QString& tip) {
    auto* edit = new UnitEdit(unit);
    edit->setToolTip(tip);
    edit->setObjectName(label);
    edit->setMinimumWidth(50);
    form->addRow(form_label(label), edit);
    const auto show = [edit, value] {
        const QString text = QString::number(value(), 'g', 7);
        if (edit->text() != text) edit->setText(text);
        edit->setProperty("shown", text);
    };
    refresh_.push_back(show);
    connect(edit, &QLineEdit::editingFinished, this, [this, edit, value, label, lowest, show] {
        if (quiet_ || edit->text() == edit->property("shown").toString()) return;
        bool ok = false;
        const double v = QLocale::c().toDouble(edit->text().trimmed(), &ok);
        if (!ok || !std::isfinite(v) || v < lowest) {
            show();
            note_->setText(!ok || !std::isfinite(v) ? tr("%1 needs a number.").arg(label) : tr("%1 cannot be less than %2.").arg(label).arg(lowest));
            return;
        }
        value() = v;
        commit(tr("Change %1").arg(label));
    });
}

void CoordinationPanel::choice(QFormLayout* form, const QString& label, const std::vector<std::pair<QString, int>>& options,
                               const std::function<int()>& get, const std::function<void(int)>& set) {
    auto* box = new QComboBox;
    box->setObjectName(label);
    box->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    box->setMinimumContentsLength(4);
    for (const auto& [text, value] : options) box->addItem(text, value);
    form->addRow(form_label(label), box);
    refresh_.push_back([box, get] { box->setCurrentIndex(box->findData(get())); });
    connect(box, &QComboBox::activated, this, [this, box, label, get, set] {
        const int v = box->currentData().toInt();
        if (v == get()) return;
        set(v);
        commit(tr("Change %1").arg(label));
    });
}

void CoordinationPanel::check(QFormLayout* form, const QString& label, const std::function<bool&()>& value) {
    auto* box = new QCheckBox(label);
    box->setObjectName(label);
    form->addRow(box);
    refresh_.push_back([box, value] { box->setChecked(value()); });
    connect(box, &QCheckBox::toggled, this, [this, label, value](bool on) {
        if (quiet_) return;
        value() = on;
        commit(tr("Change %1").arg(label));
    });
}

void CoordinationPanel::name(QFormLayout* form, const std::function<std::string&()>& value) {
    auto* edit = new QLineEdit;
    edit->setObjectName("name");
    form->addRow(form_label(tr("Name")), edit);
    if (selected_->part != Part::Relay) edit->setToolTip(tr("Pilot schemes look for Z1, Z2, Z3 and 67 in the names of elements"));
    refresh_.push_back([edit, value] { edit->setText(QString::fromStdString(value())); });
    connect(edit, &QLineEdit::editingFinished, this, [this, edit, value] {
        const std::string text = edit->text().trimmed().toStdString();
        if (quiet_ || text == value()) return;
        QString problem;
        if (text.empty()) problem = tr("A name cannot be empty.");
        else if (selected_->part != Part::Relay && edit::free_element_name(draft_, text) != text) problem = tr("This relay already has an element called %1.").arg(edit->text().trimmed());
        if (!problem.isEmpty()) {
            edit->setText(QString::fromStdString(value()));
            note_->setText(problem);
            return;
        }
        value() = text;
        if (selected_->part != Part::Relay) { // elements go by their names
            const RelayRef old = *selected_;
            selected_->element = text;
            if (const auto shown = shown_.find(old); shown != shown_.end()) {
                const int slot = shown->second;
                shown_.erase(shown);
                shown_[*selected_] = slot;
            }
        }
        commit(tr("Rename"));
    });
}

void CoordinationPanel::relay_form(QFormLayout* form) {
    name(form, [this]() -> std::string& { return draft_.name; });
    form_section(form, tr("Current and voltage transformers"));
    number(form, tr("CT primary"), "A", [this]() -> Real& { return draft_.transformers.ct_primary_amps; }, 0.0);
    number(form, tr("CT secondary"), "A", [this]() -> Real& { return draft_.transformers.ct_secondary_amps; }, 0.001);
    number(form, tr("VT primary"), "kV", [this]() -> Real& { return draft_.transformers.vt_primary_kv_ll; }, 0.001, tr("Between phases"));
    number(form, tr("VT secondary"), "V", [this]() -> Real& { return draft_.transformers.vt_secondary_v_ll; }, 0.001, tr("Between phases"));
    form_section(form, tr("Tripping"));
    number(form, tr("Breaker time"), "s", [this]() -> Real& { return draft_.breaker_interrupt_time_sec; }, 0.0);
    choice(form, tr("Pilot scheme"),
           {{tr("None"), static_cast<int>(PilotSchemeType::StepDistanceAndOC)},
            {tr("Permissive, underreaching (PUTT)"), static_cast<int>(PilotSchemeType::PUTT)},
            {tr("Permissive, overreaching (POTT)"), static_cast<int>(PilotSchemeType::POTT)},
            {tr("Blocking (DCB)"), static_cast<int>(PilotSchemeType::DCB)},
            {tr("Unblocking (DCUB)"), static_cast<int>(PilotSchemeType::DCUB)}},
           [this] { return static_cast<int>(draft_.pilot_scheme.scheme_type); },
           [this](int v) { draft_.pilot_scheme.scheme_type = static_cast<PilotSchemeType>(v); });
    if (draft_.pilot_scheme.scheme_type != PilotSchemeType::StepDistanceAndOC) {
        std::vector<std::pair<QString, int>> others{{tr("None"), -1}};
        for (const auto& rg : study_->relay_groups) {
            if (rg.id != draft_.id) others.emplace_back(QString::fromStdString(rg.name), rg.id);
        }
        choice(form, tr("Other end"), others, [this] { return draft_.pilot_scheme.remote_relay_group_id; },
               [this](int v) { draft_.pilot_scheme.remote_relay_group_id = v; });
        number(form, tr("Channel delay"), "s", [this]() -> Real& { return draft_.pilot_scheme.channel_delay_sec; }, 0.0);
        if (draft_.pilot_scheme.scheme_type == PilotSchemeType::DCB) {
            number(form, tr("Wait for block"), "s", [this]() -> Real& { return draft_.pilot_scheme.dcb_coord_delay_sec; }, 0.0);
        }
    }
}

void CoordinationPanel::overcurrent_form(QFormLayout* form) {
    name(form, [this]() -> std::string& { return oc().id; });
    choice(form, tr("Measures"),
           {{tr("Highest phase current"), static_cast<int>(OCQuantity::PhaseMaxABC)},
            {tr("Ground (3I0)"), static_cast<int>(OCQuantity::NeutralResidual3I0)},
            {tr("Negative sequence (3I2)"), static_cast<int>(OCQuantity::NegativeSeq3I2)},
            {tr("Positive sequence (I1)"), static_cast<int>(OCQuantity::PositiveSeqI1)}},
           [this] { return static_cast<int>(oc().quantity); }, [this](int v) { oc().quantity = static_cast<OCQuantity>(v); });

    const TCCCurveType now = oc().curve;
    std::vector<std::pair<QString, int>> curves;
    for (const auto c : {TCCCurveType::US_U1_ModeratelyInverse, TCCCurveType::US_U2_Inverse, TCCCurveType::US_U3_VeryInverse,
                         TCCCurveType::US_U4_ExtremelyInverse, TCCCurveType::US_U5_ShortTimeInverse, TCCCurveType::IEEE_ModeratelyInverse_U1,
                         TCCCurveType::IEEE_VeryInverse_U2, TCCCurveType::IEEE_ExtremelyInverse_U3, TCCCurveType::IEC_StandardInverse_A,
                         TCCCurveType::IEC_VeryInverse_B, TCCCurveType::IEC_ExtremelyInverse_C, TCCCurveType::IEC_LongTimeInverse,
                         TCCCurveType::IEC_ShortTimeInverse, TCCCurveType::US_CO2_ShortTimeInverse, TCCCurveType::US_CO8_Inverse,
                         TCCCurveType::US_CO9_VeryInverse, TCCCurveType::DefiniteTime, TCCCurveType::CustomTabular, TCCCurveType::CustomEquation,
                         TCCCurveType::Fuse_Fast_K, TCCCurveType::Fuse_Slow_T}) {
        curves.emplace_back(curve_name(c), static_cast<int>(c));
    }
    if (now == TCCCurveType::US_CO8_Duplicate) curves.emplace_back(curve_name(now), static_cast<int>(now));
    form_section(form, tr("Time-current curve"));
    choice(form, tr("Curve"), curves, [this] { return static_cast<int>(oc().curve); }, [this](int v) { oc().curve = static_cast<TCCCurveType>(v); });
    number(form, tr("Pickup"), tr("A sec"), [this]() -> Real& { return oc().pickup_sec_amps; }, 0.0, tr("Secondary amps"));
    if (now == TCCCurveType::CustomTabular) {
        auto* points = new QPlainTextEdit;
        points->setObjectName("points");
        points->setFixedHeight(96);
        points->setPlaceholderText(tr("Multiple of pickup and seconds, one point on each line:\n2  4.0\n8  1.0"));
        auto* apply = new QPushButton(tr("Use These Points"));
        form->addRow(form_label(tr("Points")), points);
        form->addRow(QString(), apply);
        refresh_.push_back([this, points] {
            QStringList lines;
            for (const auto& [m, t] : oc().tabular_points) lines << QString("%1  %2").arg(m, 0, 'g', 7).arg(t, 0, 'g', 7);
            points->setPlainText(lines.join("\n"));
        });
        connect(apply, &QPushButton::clicked, this, [this, points] {
            std::vector<std::pair<Real, Real>> read;
            for (const QString& line : points->toPlainText().split('\n', Qt::SkipEmptyParts)) {
                const QStringList words = line.split(QRegularExpression("[\\s,;]+"), Qt::SkipEmptyParts);
                if (words.isEmpty()) continue;
                bool a = false;
                bool b = false;
                const Real m = QLocale::c().toDouble(words[0], &a);
                const Real t = words.size() == 2 ? QLocale::c().toDouble(words[1], &b) : 0.0;
                if (!a || !b || m < 1.0 || t <= 0.0 || (!read.empty() && m <= read.back().first)) {
                    note_->setText(tr("\"%1\" is not a point. Each line needs a multiple of pickup, 1 or more and rising, and a time in seconds.").arg(line.trimmed()));
                    return;
                }
                read.emplace_back(m, t);
            }
            if (read == oc().tabular_points) return;
            oc().tabular_points = std::move(read);
            commit(tr("Change Points"));
        });
    } else {
        number(form, now == TCCCurveType::DefiniteTime ? tr("Delay") : tr("Time dial"), now == TCCCurveType::DefiniteTime ? "s" : QString(),
               [this]() -> Real& { return oc().time_dial; }, 0.0);
    }
    if (now == TCCCurveType::CustomEquation) {
        const QString tip = tr("Time = dial × (A / (M^P − 1) + B) + C, where M is the multiple of pickup");
        number(form, "A", {}, [this]() -> Real& { return oc().custom_a; }, 0.0, tip);
        number(form, "B", {}, [this]() -> Real& { return oc().custom_b; }, 0.0, tip);
        number(form, "P", {}, [this]() -> Real& { return oc().custom_p; }, 0.001, tip);
        number(form, "C", {}, [this]() -> Real& { return oc().custom_c; }, 0.0, tip);
    }
    if (now != TCCCurveType::DefiniteTime) {
        number(form, tr("Shortest time"), "s", [this]() -> Real& { return oc().min_definite_time_sec; }, 0.0, tr("The curve never operates faster than this"));
    }
    form_section(form, tr("Instantaneous and direction"));
    check(form, tr("Instantaneous"), [this]() -> bool& { return oc().inst_enabled; });
    if (oc().inst_enabled) {
        number(form, tr("Instant pickup"), tr("A sec"), [this]() -> Real& { return oc().inst_pickup_sec_amps; }, 0.0, tr("Secondary amps"));
        number(form, tr("Instant delay"), "s", [this]() -> Real& { return oc().inst_delay_sec; }, 0.0);
    }
    choice(form, tr("Direction"),
           {{tr("Both"), static_cast<int>(DirectionMode::NonDirectional)}, {tr("Forward, into the branch"), static_cast<int>(DirectionMode::Forward)},
            {tr("Reverse"), static_cast<int>(DirectionMode::Reverse)}},
           [this] { return static_cast<int>(oc().direction); }, [this](int v) { oc().direction = static_cast<DirectionMode>(v); });
    if (oc().direction != DirectionMode::NonDirectional) {
        number(form, tr("Torque angle"), "°", [this]() -> Real& { return oc().mta_deg; }, -360.0);
    }
}

void CoordinationPanel::zone_form(QFormLayout* form) {
    const QString ohm = zone().in_primary_ohms ? tr("Ω pri") : tr("Ω sec");
    name(form, [this]() -> std::string& { return zone().id; });
    choice(form, tr("Protects"),
           {{tr("Phase faults (21P)"), static_cast<int>(DistanceLoopType::Phase21P)}, {tr("Ground faults (21G)"), static_cast<int>(DistanceLoopType::Ground21G)}},
           [this] { return static_cast<int>(zone().loop_type); }, [this](int v) { zone().loop_type = static_cast<DistanceLoopType>(v); });
    choice(form, tr("Shape"),
           {{tr("Circle (mho)"), static_cast<int>(DistanceZoneShape::Mho)}, {tr("Quadrilateral"), static_cast<int>(DistanceZoneShape::Quadrilateral)}},
           [this] { return static_cast<int>(zone().shape); }, [this](int v) { zone().shape = static_cast<DistanceZoneShape>(v); });
    number(form, tr("Delay"), "s", [this]() -> Real& { return zone().delay_sec; }, 0.0);
    choice(form, tr("Direction"),
           {{tr("Forward, into the branch"), static_cast<int>(DirectionMode::Forward)}, {tr("Reverse"), static_cast<int>(DirectionMode::Reverse)},
            {tr("Both"), static_cast<int>(DirectionMode::NonDirectional)}},
           [this] { return static_cast<int>(zone().direction); }, [this](int v) { zone().direction = static_cast<DirectionMode>(v); });
    form_section(form, tr("Reach"));
    choice(form, tr("Ohms are"), {{tr("Primary"), 1}, {tr("Secondary"), 0}}, [this] { return zone().in_primary_ohms ? 1 : 0; }, [this](int v) {
        edit::convert_zone_ohms(zone(), draft_.transformers, v == 1); // same zone, other units
    });
    number(form, tr("Reach"), ohm, [this]() -> Real& { return zone().reach_ohms; }, 0.0);
    number(form, tr("Angle"), "°", [this]() -> Real& { return zone().line_angle_deg; }, -360.0);
    number(form, tr("Reach behind"), ohm, [this]() -> Real& { return zone().reverse_offset_ohms; }, 0.0);
    if (zone().shape == DistanceZoneShape::Quadrilateral) {
        number(form, tr("R, right"), ohm, [this]() -> Real& { return zone().quad_r_right_ohms; }, 0.0);
        number(form, tr("R, left"), ohm, [this]() -> Real& { return zone().quad_r_left_ohms; }, 0.0);
        number(form, tr("Tilt of the top"), "°", [this]() -> Real& { return zone().quad_tilt_deg; }, -60.0);
    }
    if (zone().loop_type == DistanceLoopType::Ground21G) {
        form_section(form, tr("Ground compensation"));
        auto* k0 = new QLabel;
        k0->setToolTip(tr("Zero-sequence compensation, taken from the line when the zone was added"));
        form->addRow(form_label("k0"), k0);
        refresh_.push_back([this, k0] { k0->setText(QString("%1 ∠%2°").arg(std::abs(zone().k0_factor), 0, 'f', 3).arg(angle_deg(zone().k0_factor), 0, 'f', 1)); });
        auto* from_line = new QPushButton(tr("k0 from the Line"));
        const auto* line = draft_.is_transformer ? nullptr : find_id(study_->network.lines(), draft_.branch_id);
        from_line->setEnabled(line && line->x1_pu != 0.0 && line->x0_pu != 0.0);
        form->addRow(QString(), from_line);
        connect(from_line, &QPushButton::clicked, this, [this] {
            const auto* l = find_id(study_->network.lines(), draft_.branch_id);
            if (!l) return;
            const auto k = edit::line_k0(*l);
            if (!k || std::abs(*k - zone().k0_factor) < 1e-9) return;
            zone().k0_factor = *k;
            commit(tr("Change k0"));
        });
    }
    form_section(form, tr("Load"));
    check(form, tr("Block for load"), [this]() -> bool& { return zone().load_encroachment_enabled; });
    if (zone().load_encroachment_enabled) {
        number(form, tr("Load above"), ohm, [this]() -> Real& { return zone().min_load_impedance_ohms; }, 0.0);
        number(form, tr("Load angle up to"), "°", [this]() -> Real& { return zone().max_load_angle_deg; }, 0.0);
    }
}

// --- Pictures ---------------------------------------------------------------

void CoordinationPanel::draw_page(QPainter& p, const QRectF& area) const {
    if (tabs_->currentIndex() == kReach) reach_->print(p, area);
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
    const QString path = QFileDialog::getSaveFileName(this, tr("Save Chart"), tabs_->currentIndex() == kReach ? tr("Reach.pdf") : tr("Curves.pdf"),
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

} // namespace vale::app
