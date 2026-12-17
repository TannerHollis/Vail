#include "relays_panel.hpp"

#include "cases.hpp"
#include "coordination_panel.hpp"
#include "form_kit.hpp"

#include <vail/edit/coupling.hpp>
#include <vail/edit/relay_edit.hpp>

#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QMenu>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRegularExpression>
#include <QScrollArea>
#include <QSplitter>
#include <QToolButton>
#include <QTreeWidget>
#include <QVBoxLayout>
#include <QWindow>

#include <algorithm>
#include <cmath>
#include <set>
#include <utility>

namespace vail::app {

using protection::DirectionMode;
using protection::DistanceLoopType;
using protection::DistanceZone;
using protection::DistanceZoneShape;
using protection::OCQuantity;
using protection::OvercurrentElement;
using protection::PilotRole;
using protection::RelayGroup;
using protection::TCCCurveType;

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

RelaysPanel::RelaysPanel(QWidget* parent)
    : RelayView(parent), tree_(new QTreeWidget), add_(new QToolButton), add_menu_(new QMenu(this)), delete_(new QToolButton),
      empty_(muted(tr("There are no relays in this study. Right-click a line or transformer next to a bus on the diagram to add a relay group."))), title_(titled({})),
      in_use_(new QCheckBox(tr("In use"))), note_(muted()), form_area_(new QScrollArea), margin_(new QDoubleSpinBox), pairs_title_(titled({})),
      pairs_note_(strip()), pairs_table_(plain_list({tr("Coordination pair"), tr("Result")})), add_pair_(new QToolButton),
      matrix_(new QPushButton(tr("Matrix..."))), remove_(new QPushButton(tr("Delete"))), search_(new QPushButton(tr("Find Worst"))) {
    for (auto* b : {add_, delete_, add_pair_}) {
        b->setProperty("tool", true);
        b->setIconSize({18, 18});
    }
    QHBoxLayout* row = nullptr;

    tree_->setObjectName("relays");
    tree_->setHeaderHidden(true);
    tree_->setIndentation(14);
    tree_->setColumnCount(3); // name, main settings, time in this fault
    tree_->header()->setStretchLastSection(false);
    tree_->header()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    tree_->header()->setSectionResizeMode(1, QHeaderView::Stretch);
    tree_->header()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    tree_->setExpandsOnDoubleClick(false);
    tree_->setContextMenuPolicy(Qt::CustomContextMenu);
    add_->setToolTip(tr("Add an element, or another relay at this breaker"));
    add_->setPopupMode(QToolButton::InstantPopup);
    add_->setMenu(add_menu_);
    delete_->setToolTip(tr("Delete the selected relay or element"));
    const auto add_one = [this](Part part) {
        add_element(part);
        open_settings();
    };
    connect(add_menu_->addAction(tr("Overcurrent Element")), &QAction::triggered, this, [add_one] { add_one(Part::Overcurrent); });
    QAction* zone = add_menu_->addAction(tr("Distance Zone"));
    connect(zone, &QAction::triggered, this, [add_one] { add_one(Part::Zone); });
    connect(add_menu_, &QMenu::aboutToShow, this, [this, zone] {
        const auto* rg = selected_ ? relay(selected_->relay) : nullptr;
        zone->setEnabled(rg && !is_neutral(rg->end)); // it needs a phase current
    });
    QAction* another = add_menu_->addAction(tr("Relay..."));
    another->setObjectName("add relay");
    connect(another, &QAction::triggered, this, [this] { emit device_wanted(selected_->relay, {}); });
    connect(delete_, &QToolButton::clicked, this, &RelaysPanel::delete_selected);
    connect(tree_, &QTreeWidget::itemDoubleClicked, this, [this](QTreeWidgetItem* item) {
        if (selected_ && rows_.at(*selected_) == item) open_settings();
    });
    connect(tree_, &QTreeWidget::customContextMenuRequested, this, [this](const QPoint& at) {
        if (!selected_ || !tree_->itemAt(at) || rows_.at(*selected_) != tree_->itemAt(at)) return;
        QMenu menu(this);
        connect(menu.addAction(selected_->part == Part::Relay ? tr("Relay Group...") : selected_->part == Part::Device ? tr("Relay...") : tr("Settings...")), &QAction::triggered, this, [this] { open_settings(); });
        menu.addSeparator();
        for (QAction* a : add_menu_->actions()) menu.addAction(a);
        menu.addSeparator();
        if (const RelayGroup* rg = relay(selected_->relay); rg && on_element() && !rg->devices.empty()) {
            QMenu* move = menu.addMenu(tr("Move to Relay"));
            for (const auto& d : rg->devices) {
                QAction* to = move->addAction(QString::fromStdString(d.id));
                to->setEnabled(rg->device_of(selected_->element) != &d);
                connect(to, &QAction::triggered, this, [this, ref = *selected_, id = d.id] { emit move_wanted(ref, id); });
            }
        }
        connect(menu.addAction(tr("Delete")), &QAction::triggered, this, &RelaysPanel::delete_selected);
        menu.exec(tree_->viewport()->mapToGlobal(at));
    });

    auto* upper = new QWidget;
    auto* ul = new QVBoxLayout(upper);
    ul->setContentsMargins(0, 0, 0, 0);
    ul->setSpacing(0);
    ul->addWidget(bar(row));
    row->addWidget(titled(tr("By breaker")), 1);
    row->addWidget(add_);
    row->addWidget(delete_);
    ul->addWidget(tree_, 1);
    empty_->setAlignment(Qt::AlignTop | Qt::AlignLeft);
    auto* empty_row = new QHBoxLayout; // margins of the label itself do not survive hiding it
    empty_row->setContentsMargins(12, 10, 12, 10);
    empty_row->addWidget(empty_);
    ul->addLayout(empty_row);

    settings_ = new QWidget(this, Qt::Dialog); // not a QDialog: Enter in a field should only finish that field
    settings_->setWindowTitle(tr("Relay Settings"));
    auto* close = new QAction(settings_);
    close->setShortcut(Qt::Key_Escape);
    settings_->addAction(close);
    connect(close, &QAction::triggered, settings_, &QWidget::close);
    auto* sl = new QVBoxLayout(settings_);
    sl->setContentsMargins(0, 0, 0, 0);
    sl->setSpacing(0);
    sl->addWidget(bar(row));
    title_->setMinimumWidth(40); // a long name is cut off rather than widening the panel
    row->addWidget(title_, 1);
    row->addWidget(in_use_);
    auto* note_row = new QHBoxLayout;
    note_row->setContentsMargins(12, 10, 12, 4);
    note_row->addWidget(note_);
    sl->addLayout(note_row);
    form_area_->setWidgetResizable(true);
    form_area_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    sl->addWidget(form_area_, 1);
    settings_->resize(380, 760);

    // Below: the pairs of the selected relay.
    auto* lower = new QWidget;
    auto* ll = new QVBoxLayout(lower);
    ll->setContentsMargins(0, 0, 0, 0);
    ll->setSpacing(0);
    ll->addWidget(bar(row));
    pairs_title_->setMinimumWidth(40);
    row->addWidget(pairs_title_, 1);
    row->addWidget(muted(tr("Margin")));
    row->addSpacing(4);
    row->addWidget(margin_);
    row->addWidget(add_pair_);
    add_pair_->setToolTip(tr("New pair: two relays that Vail did not pair by itself"));
    margin_->setToolTip(tr("Smallest margin for every pair without one of its own"));
    margin_->setButtonSymbols(QAbstractSpinBox::NoButtons);
    margin_->setRange(0.01, 5.0);
    margin_->setDecimals(2);
    margin_->setSuffix(" s");
    margin_->setKeyboardTracking(false);
    margin_->setMaximumWidth(64);
    pairs_table_->setObjectName("pairs");
    pairs_table_->horizontalHeader()->setStretchLastSection(false);
    pairs_table_->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    ll->addWidget(pairs_table_, 1);
    ll->addWidget(pairs_note_);
    matrix_->setToolTip(tr("Choose which elements of the two relays have to coordinate (double-click)"));
    remove_->setToolTip(tr("Delete this pair, which was made by hand, with its cases"));
    search_->setToolTip(tr("Try nearby outages for every pair listed here"));
    auto* buttons = new QHBoxLayout;
    buttons->setContentsMargins(12, 8, 12, 8);
    buttons->setSpacing(6);
    for (QPushButton* b : {matrix_, remove_, search_}) buttons->addWidget(b, 1);
    ll->addLayout(buttons);

    auto* both = new QSplitter(Qt::Vertical);
    both->setObjectName("panes");
    both->setHandleWidth(1);
    both->addWidget(upper);
    both->addWidget(lower);
    both->setSizes({420, 300});
    both->setStretchFactor(0, 3);
    both->setStretchFactor(1, 2);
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
        for (const auto& [ref, r] : rows_) {
            if (r != item) continue;
            selected_ = ref;
            break;
        }
        follow_selection();
        emit chosen(*selected_);
    });
    connect(margin_, &QDoubleSpinBox::valueChanged, this, &RelaysPanel::margin_changed);
    connect(add_pair_, &QToolButton::clicked, this, [this] { emit new_pair_requested(selected_ ? selected_->relay : 0); });
    connect(matrix_, &QPushButton::clicked, this, [this] {
        if (const auto key = selected_pair()) emit matrix_requested(*key);
    });
    connect(remove_, &QPushButton::clicked, this, [this] {
        if (const auto key = selected_pair()) emit pair_removed(*key);
    });
    connect(search_, &QPushButton::clicked, this, [this] {
        std::vector<study::PairKey> keys;
        for (const auto& p : pairs_) {
            if (p.on()) keys.push_back(p.key());
        }
        emit search_requested(keys);
    });
    connect(pairs_table_, &QTableWidget::itemSelectionChanged, this, &RelaysPanel::update_pair_buttons);
    connect(pairs_table_, &QTableWidget::cellDoubleClicked, this, [this] {
        if (const auto key = selected_pair()) emit matrix_requested(*key);
    });
    pairs_table_->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(pairs_table_, &QTableWidget::customContextMenuRequested, this, [this](const QPoint& at) {
        const auto key = selected_pair();
        if (!key || !pairs_table_->itemAt(at)) return;
        QMenu menu(this);
        connect(menu.addAction(tr("Open in the Coordination Window")), &QAction::triggered, this, [this, key] { emit pair_chosen(*key); });
        connect(menu.addAction(tr("Trip Matrix...")), &QAction::triggered, this, [this, key] { emit matrix_requested(*key); });
        menu.exec(pairs_table_->viewport()->mapToGlobal(at));
    });
    connect(pairs_table_, &QTableWidget::itemChanged, this, [this](QTableWidgetItem* item) {
        if (quiet_ || item->column() != 0) return;
        const study::PairKey key = pairs_[static_cast<std::size_t>(item->row())].key();
        emit pair_switched(key, item->checkState() == Qt::Checked);
    });
    update_icons();
    connect(&ThemeManager::instance(), &ThemeManager::changed, this, [this] {
        update_icons();
        if (!study_) return;
        fill_tree();
        fill_pairs();
    });
}

void RelaysPanel::update_icons() {
    add_->setIcon(themed_icon("add"));
    add_pair_->setIcon(themed_icon("add"));
    delete_->setIcon(themed_icon("delete"));
}

OvercurrentElement& RelaysPanel::oc() { return *find_element(draft_.oc_elements, selected_->element); }
DistanceZone& RelaysPanel::zone() { return *find_element(draft_.distance_zones, selected_->element); }

// --- Following the window ---------------------------------------------------

void RelaysPanel::set_study(const Document& doc, const shortcircuit::FaultResult* fault, Document::Change change) {
    study_ = doc.shared_study();
    const bool other_network = std::exchange(network_changed_, false);
    if (change == Document::Change::Drawing && !other_network) return; // nothing here depends on that
    {
        const QSignalBlocker quiet(margin_);
        margin_->setValue(study_->cases.coordination.min_margin_sec);
    }
    if (change == Document::Change::Cases && !other_network) {
        fill_pairs();
        return;
    }
    if (std::exchange(opened_, doc.opened()) != doc.opened()) {
        selected_.reset();
        if (!study_->relay_groups.empty()) selected_ = {study_->relay_groups.front().id, Part::Relay, {}};
    }
    if (selected_ && !exists(*selected_)) {
        selected_ = relay(selected_->relay) ? std::optional(RelayRef{selected_->relay, Part::Relay, {}}) : std::nullopt;
    }
    waiting_ = true;
    evaluate(fault);
    fill_tree();
    follow_selection();
}

void RelaysPanel::set_results(const study::StudyResults* results) {
    waiting_ = !results;
    if (results) results_ = *results;
    fill_pairs();
}

void RelaysPanel::set_fault(const shortcircuit::FaultResult* fault) {
    evaluate(fault);
    update_times();
}

void RelaysPanel::select(const RelayRef& ref) {
    if (!exists(ref)) return;
    selected_ = ref;
    quiet_ = true;
    if (const auto row = rows_.find(ref); row != rows_.end()) {
        tree_->setCurrentItem(row->second);
        if (ref.part == Part::Relay) row->second->setExpanded(true);
        tree_->scrollToItem(row->second);
    }
    quiet_ = false;
    follow_selection();
}

void RelaysPanel::follow_selection() {
    delete_->setEnabled(selected_.has_value());
    add_->setEnabled(selected_.has_value());
    const RelayGroup* rg = selected_ ? relay(selected_->relay) : nullptr;
    draft_ = rg ? *rg : RelayGroup{};
    if (form_shape() != shape_) build_form();
    refresh_form();
    fill_pairs();
}

// --- The list ---------------------------------------------------------------

void RelaysPanel::fill_tree() {
    quiet_ = true;
    std::set<RelayRef> closed;
    for (const auto& [ref, row] : rows_) {
        if ((ref.part == Part::Relay || ref.part == Part::Device) && !row->isExpanded()) closed.insert(ref);
    }
    const bool first = rows_.empty();
    rows_.clear();
    tree_->clear();
    const QColor faint = ThemeManager::instance().current().muted;
    for (const auto& rg : study_->relay_groups) {
        auto* top = new QTreeWidgetItem(tree_, {QString::fromStdString(rg.name)});
        top->setToolTip(0, tr("%1\nBreaker time %2 s. Double-click for its breaker and relays").arg(place_text(rg)).arg(rg.breaker_interrupt_time_sec, 0, 'g', 4));
        QFont bold = top->font(0);
        bold.setWeight(QFont::DemiBold);
        top->setFont(0, bold);
        if (const Bus* bus = bus_of(rg)) top->setText(1, QString::fromStdString(bus->name));
        top->setForeground(1, faint);
        if (!rg.in_service) top->setForeground(0, faint);
        rows_[{rg.id, Part::Relay, {}}] = top;
        for (const auto& d : rg.devices) {
            QStringList about;
            for (const auto& text : {d.role, d.manufacturer, d.model}) if (!text.empty()) about << QString::fromStdString(text);
            if (!d.in_service) about << tr("out of service");
            auto* row = new QTreeWidgetItem(top, {QString::fromStdString(d.id), about.join(", ")});
            row->setForeground(1, faint);
            row->setToolTip(0, tr("One of the relays at this breaker. Double-click for its records"));
            if (!d.in_service || !rg.in_service) row->setForeground(0, faint);
            rows_[{rg.id, Part::Device, d.id}] = row;
        }
        const auto add = [&](const RelayRef& ref, const QString& about, bool in_use) {
            const auto* d = rg.device_of(ref.element);
            auto* row = new QTreeWidgetItem(d ? rows_.at({rg.id, Part::Device, d->id}) : top, {QString::fromStdString(rg.short_name(ref.element)), about});
            row->setForeground(1, faint);
            row->setToolTip(0, tr("Double-click for its settings"));
            if (!in_use || !rg.in_service) row->setForeground(0, faint);
            rows_[ref] = row;
        };
        const auto conditions = [&rg](const auto& e, QStringList& about) {
            if (!e.trips) about << tr("no trip");
            if (!e.enabled_by.empty()) about << tr("with %1").arg(QString::fromStdString(rg.short_name(e.enabled_by)));
        };
        for (const auto& e : rg.oc_elements) {
            const Real pickup = e.pickup_sec_amps * e.transformers.ct_ratio();
            QStringList about;
            if (!e.transformers.known()) about << tr("no CT ratio");
            if (pickup > 0.0) about << tr("%1 A").arg(pickup, 0, 'f', 0);
            if (pickup > 0.0 && e.trips && e.curve != TCCCurveType::CustomTabular) {
                about << (e.curve == TCCCurveType::DefiniteTime ? tr("%1 s") : tr("dial %1")).arg(e.time_dial, 0, 'g', 4);
            }
            conditions(e, about);
            add({rg.id, Part::Overcurrent, e.id}, about.join(", "), rg.uses(e));
        }
        for (const auto& z : rg.distance_zones) {
            QStringList about;
            if (!z.transformers.known()) about << tr("no CT ratio");
            else if (z.reach_ohms > 0.0) about << tr("%1 Ω%2").arg(z.reach_ohms, 0, 'g', 4).arg(z.in_primary_ohms ? "" : tr(" sec"));
            if (z.transformers.known() && z.reach_ohms > 0.0 && z.trips) about << tr("%1 s").arg(z.delay_sec, 0, 'g', 3);
            conditions(z, about);
            add({rg.id, Part::Zone, z.id}, about.join(", "), rg.uses(z));
        }
        top->setExpanded(first ? study_->relay_groups.size() <= 2 : !closed.contains({rg.id, Part::Relay, {}}));
        for (const auto& d : rg.devices) rows_.at({rg.id, Part::Device, d.id})->setExpanded(!closed.contains({rg.id, Part::Device, d.id}));
    }
    if (const auto row = selected_ ? rows_.find(*selected_) : rows_.end(); row != rows_.end()) tree_->setCurrentItem(row->second);
    quiet_ = false;
    update_times();
}

void RelaysPanel::update_times() {
    const QColor faint = ThemeManager::instance().current().muted;
    for (const auto& [ref, row] : rows_) {
        QString time;
        QString tip;
        if (const auto* ev = seen(ref.relay)) {
            if (ref.part == Part::Relay && ev->will_trip) time = brief_time(ev->fastest_relay_time_sec);
            if (ref.part == Part::Device) {
                const RelayGroup* rg = relay(ref.relay);
                std::optional<Real> first;
                for (const auto& op : ev->element_ops) {
                    const auto* d = rg->device_of(op.element_id);
                    if (d && d->id == ref.element && op.picked_up && op.relay_operate_time_sec) first = std::min(first.value_or(1e9), *op.relay_operate_time_sec);
                }
                if (first) time = brief_time(*first);
            }
            for (const auto& op : ev->element_ops) {
                if (ref.part == Part::Relay || ref.part == Part::Device || op.element_id != ref.element || op.element_type != (ref.part == Part::Zone ? "DIST" : "OC")) continue;
                if (op.picked_up) {
                    time = op.relay_operate_time_sec ? brief_time(*op.relay_operate_time_sec) : tr("picks up");
                    if (!op.relay_operate_time_sec) tip = tr("It sees the fault, but does not trip the breaker itself");
                } else if (!op.held_by.empty()) {
                    time = tr("held back");
                    tip = tr("It sees the fault, but %1, which enables it, does not").arg(QString::fromStdString(op.held_by));
                }
            }
        }
        row->setText(2, time);
        row->setToolTip(2, tip);
        row->setData(2, Qt::ForegroundRole, tip.isEmpty() ? QVariant() : QVariant(faint));
        row->setTextAlignment(2, Qt::AlignRight | Qt::AlignVCenter);
    }
}

void RelaysPanel::add_relay(Ref branch, End end) {
    auto relays = study_->relay_groups;
    const int id = edit::add_relay(net(), relays, branch, end);
    if (id == 0) return;
    selected_ = {id, Part::Relay, {}};
    emit edited(tr("Add Relay Group"), relays);
}

void RelaysPanel::add_element(Part part) {
    if (!selected_) return;
    auto relays = study_->relay_groups;
    for (auto& rg : relays) {
        if (rg.id != selected_->relay) continue;
        // It goes into the selected relay, or that of the selected element.
        const auto* d = selected_->part == Part::Device ? find_element(rg.devices, selected_->element) : rg.device_of(selected_->element);
        if (!d && selected_->part == Part::Relay && !rg.devices.empty()) d = &rg.devices.front();
        const std::string in = d ? d->id + "." : "";
        // Most elements are in the same device as the one before them.
        std::optional<protection::InstrumentTransformers> like;
        if (selected_->part == Part::Overcurrent) like = find_element(rg.oc_elements, selected_->element)->transformers;
        if (selected_->part == Part::Zone) like = find_element(rg.distance_zones, selected_->element)->transformers;
        if (part == Part::Overcurrent) {
            OvercurrentElement e = edit::blank_overcurrent(net(), rg);
            if (like) e.transformers = *like;
            e.id = edit::free_element_name(rg, in + (is_neutral(rg.end) ? "51N" : "51P"));
            selected_ = {rg.id, part, e.id};
            rg.oc_elements.push_back(std::move(e));
        } else {
            DistanceZone z = edit::blank_zone(net(), rg);
            if (like) z.transformers = *like;
            z.zone_number = 1 + static_cast<int>(std::count_if(rg.distance_zones.begin(), rg.distance_zones.end(), [&](const auto& other) { return rg.device_of(other.id) == d; }));
            z.id = edit::free_element_name(rg, in + "Z" + std::to_string(z.zone_number));
            selected_ = {rg.id, part, z.id};
            rg.distance_zones.push_back(std::move(z));
        }
    }
    const RelayRef made = *selected_;
    emit edited(part == Part::Overcurrent ? tr("Add Overcurrent Element") : tr("Add Distance Zone"), relays);
    emit added(made);
}

void RelaysPanel::open_settings(QWidget* over) {
    if (!selected_) return;
    if (selected_->part == Part::Relay) {
        emit group_wanted(selected_->relay);
        return;
    }
    if (selected_->part == Part::Device) {
        emit device_wanted(selected_->relay, selected_->element);
        return;
    }
    if (!over) over = window();
    settings_->addActions(over->actions()); // undo and redo work here as well
    settings_->winId();                     // it has to exist to be put in front of another window
    settings_->windowHandle()->setTransientParent(over->windowHandle());
    settings_->show();
    settings_->raise();
    settings_->activateWindow();
}

void RelaysPanel::delete_selected() {
    if (!selected_) return;
    auto relays = study_->relay_groups;
    const RelayRef gone = *selected_;
    QStringList released;
    if (gone.part == Part::Relay) {
        edit::remove_relay(relays, gone.relay);
    } else if (gone.part == Part::Device) {
        for (auto& rg : relays) if (rg.id == gone.relay) edit::remove_device(rg, gone.element);
    } else {
        for (auto& rg : relays) {
            if (rg.id != gone.relay) continue;
            for (const auto& e : rg.oc_elements) {
                if (e.enabled_by == gone.element) released << QString::fromStdString(e.id);
            }
            for (const auto& z : rg.distance_zones) {
                if (z.enabled_by == gone.element) released << QString::fromStdString(z.id);
            }
            edit::remove_element(rg, gone.element);
        }
    }
    emit edited(gone.part == Part::Relay ? tr("Delete Relay Group") : gone.part == Part::Device ? tr("Delete Relay") : tr("Delete Relay Element"), relays);
    if (!released.isEmpty()) emit notice(tr("%1 enabled %2, which now works without a condition.").arg(QString::fromStdString(gone.element), released.join(", ")));
}

// --- Pairs ------------------------------------------------------------------

std::optional<study::PairKey> RelaysPanel::selected_pair() const {
    const auto rows = pairs_table_->selectedItems();
    const int row = rows.isEmpty() ? -1 : rows.first()->row();
    return row >= 0 && row < static_cast<int>(pairs_.size()) ? std::optional(pairs_[static_cast<std::size_t>(row)].key()) : std::nullopt;
}

/// The pairs of the selected relay, whichever of the two it is.
void RelaysPanel::fill_pairs() {
    if (!study_) return;
    const auto keep = selected_pair();
    const Theme& theme = ThemeManager::instance().current();
    const int relay_id = selected_ ? selected_->relay : 0;
    if (std::exchange(wanted_, relay_id) != relay_id) emit pairs_wanted(relay_id);
    pairs_ = study::pairs_of(*study_);
    std::erase_if(pairs_, [relay_id](const auto& p) { return p.settings.primary_id != relay_id && p.settings.backup_id != relay_id; });
    const bool was_quiet = std::exchange(quiet_, true);
    pairs_table_->setRowCount(0);
    pairs_table_->setRowCount(static_cast<int>(pairs_.size()));
    int problems = 0;
    for (std::size_t i = 0; i < pairs_.size(); ++i) {
        const auto& p = pairs_[i];
        const int row = static_cast<int>(i);
        const study::PairKey key = p.key();
        const auto r = std::find_if(results_.pairs.begin(), results_.pairs.end(), [&key](const auto& o) { return o.key == key; });
        std::optional<Verdict> v;
        if (r != results_.pairs.end() && p.on()) {
            v = verdict_of(*r);
            problems += v->level == Verdict::Level::Problem;
        }
        auto* on = new QTableWidgetItem(pair_name(*study_, key));
        on->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsUserCheckable);
        on->setCheckState(p.on() ? Qt::Checked : Qt::Unchecked);
        auto* result = new QTableWidgetItem(!p.on() ? tr("Off") : v ? (v->brief.isEmpty() ? QString("-") : v->brief) : waiting_ ? "..." : QString());
        QStringList about{pair_name(*study_, key), p.on() ? tr("Clear the tick if these two need not coordinate") : tr("Off: these two need not coordinate")};
        if (v) about << v->text;
        if (!p.found) about << tr("Added by you");
        if (!p.settings.matrix.empty()) about << tr("With its own trip matrix");
        if (!p.settings.notes.empty()) about << QString::fromStdString(p.settings.notes);
        for (auto* item : {on, result}) {
            item->setToolTip(about.join("\n"));
            if (!p.on() || waiting_) item->setForeground(theme.muted);
        }
        if (!waiting_ && v && v->level == Verdict::Level::Problem) result->setForeground(theme.diagram.fault);
        pairs_table_->setItem(row, 0, on);
        pairs_table_->setItem(row, 1, result);
        if (keep && *keep == key) pairs_table_->selectRow(row);
    }
    quiet_ = was_quiet;
    const QString whose = relay_id ? label_of({relay_id, Part::Relay, {}}) : QString();
    pairs_title_->setText(relay_id ? tr("Pairs of %1").arg(whose) : tr("Pairs"));
    pairs_title_->setToolTip(pairs_title_->text());
    pairs_note_->setVisible(relay_id && (pairs_.empty() || problems > 0));
    pairs_note_->setText(pairs_.empty() ? tr("Vail found no relay that this one has to coordinate with. You can make a pair yourself.")
                                        : problems == 1 ? tr("1 pair needs attention.") : tr("%1 pairs need attention.").arg(problems));
    update_pair_buttons();
}

void RelaysPanel::update_pair_buttons() {
    const auto key = selected_pair();
    const auto pair = key ? std::find_if(pairs_.begin(), pairs_.end(), [&key](const auto& p) { return p.key() == *key; }) : pairs_.end();
    matrix_->setEnabled(key.has_value());
    remove_->setVisible(pair != pairs_.end() && !pair->found);
    search_->setEnabled(std::any_of(pairs_.begin(), pairs_.end(), [](const auto& p) { return p.on(); }));
    add_pair_->setEnabled(study_ && study_->relay_groups.size() > 1);
}

// --- Settings ---------------------------------------------------------------

std::vector<std::pair<QString, int>> RelaysPanel::parallel_lines(const DistanceZone& z) const {
    std::vector<std::pair<QString, int>> lines{{tr("None"), -1}};
    for (const auto& l : net().lines()) {
        if (l.id == z.mutual_parallel_line_id || edit::line_k0m(net(), {draft_.branch, draft_.end}, l.id)) lines.emplace_back(QString::fromStdString(l.name), l.id);
    }
    return lines;
}

QString RelaysPanel::form_shape() const {
    if (!selected_) return "none";
    QString shape = QString("%1 ").arg(static_cast<int>(selected_->part));
    if (!on_element()) return shape;
    for (const auto& name : edit::possible_enablers(draft_, selected_->element)) shape += QString::fromStdString(name) + "\n"; // a list in the form
    if (selected_->part == Part::Overcurrent) {
        const auto& e = *find_element(draft_.oc_elements, selected_->element);
        shape += e.trips ? "trips " : "";
        shape += QString("%1 %2 %3").arg(static_cast<int>(e.curve)).arg(e.inst_enabled).arg(e.direction != DirectionMode::NonDirectional);
    } else if (selected_->part == Part::Zone) {
        const auto& z = *find_element(draft_.distance_zones, selected_->element);
        shape += z.trips ? "trips " : "";
        for (const auto& [name, id] : parallel_lines(z)) shape += QString("%1 %2\n").arg(id).arg(name); // another list
        shape += QString("%1 %2 %3 %4").arg(static_cast<int>(z.shape)).arg(static_cast<int>(z.loop_type)).arg(z.load_encroachment_enabled ? 1 + static_cast<int>(z.load_blocking) : 0).arg(z.in_primary_ohms);
    }
    return shape;
}

void RelaysPanel::build_form() {
    shape_ = form_shape();
    refresh_.clear();
    auto* page = new QWidget;
    auto* form = new QFormLayout(page);
    form->setContentsMargins(12, 6, 12, 12);
    form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    form->setHorizontalSpacing(8);
    form->setVerticalSpacing(8);
    if (selected_ && selected_->part == Part::Overcurrent) overcurrent_form(form);
    if (selected_ && selected_->part == Part::Zone) zone_form(form);
    // A field of the old form may be the one that asked for this.
    if (QWidget* old = form_area_->takeWidget()) {
        old->hide();
        old->blockSignals(true);
        for (QObject* o : old->findChildren<QObject*>()) o->blockSignals(true);
        old->deleteLater();
    }
    form_area_->setWidget(page);
}

void RelaysPanel::refresh_form() {
    quiet_ = true;
    for (const auto& r : refresh_) r();
    const bool element = on_element();
    if (!element) settings_->hide();
    empty_->setVisible(!study_ || study_->relay_groups.empty());
    title_->setText(element ? label_of(*selected_) : tr("Settings"));
    title_->setToolTip(title_->text());
    in_use_->setVisible(element);
    in_use_->setChecked(element && in_use());
    quiet_ = false;
    update_note();
}

bool& RelaysPanel::in_use() {
    return selected_->part == Part::Overcurrent ? oc().enabled : zone().enabled;
}

void RelaysPanel::update_note() {
    if (!on_element()) return; // no form to say anything about
    QString text = place_text(draft_);
    QStringList missing;
    const auto& transformers = selected_->part == Part::Overcurrent ? oc().transformers : zone().transformers;
    if (!transformers.known()) missing << tr("a CT ratio");
    if (selected_->part == Part::Overcurrent) {
        const auto& e = *find_element(draft_.oc_elements, selected_->element);
        if (e.pickup_sec_amps <= 0.0 && !(e.trips && e.inst_enabled && e.inst_pickup_sec_amps > 0.0)) missing << tr("a pickup");
        else if (e.pickup_sec_amps > 0.0) text += tr("\nPickup is %1 A primary.").arg(e.pickup_sec_amps * transformers.ct_ratio(), 0, 'f', 0);
        if (e.trips && e.curve == TCCCurveType::CustomTabular && e.tabular_points.empty()) missing << tr("the points of the curve");
    }
    if (selected_->part == Part::Zone && find_element(draft_.distance_zones, selected_->element)->reach_ohms <= 0.0) missing << tr("a reach");
    const std::string& enabler = selected_->part == Part::Overcurrent ? oc().enabled_by : zone().enabled_by;
    if (!enabler.empty()) {
        const auto* e = find_element(draft_.oc_elements, enabler);
        const auto* z = find_element(draft_.distance_zones, enabler);
        const QString name = QString::fromStdString(enabler);
        const bool used = (e && draft_.uses(*e)) || (z && draft_.uses(*z));
        const bool set = (e && (e->pickup_sec_amps > 0.0 || e->inst_enabled) && e->transformers.known()) || (z && z->reach_ohms > 0.0 && z->transformers.known());
        text += !used  ? tr("\nIt never operates, because %1 is not in use.").arg(name)
                : !set ? tr("\nIt never operates until the settings of %1 are entered.").arg(name)
                       : tr("\nOnly operates while %1 picks up.").arg(name);
    }
    if (const auto* d = draft_.device_of(selected_->element); d && !d->in_service) text += tr("\nIts relay, %1, is out of service.").arg(QString::fromStdString(d->id));
    if (!missing.isEmpty()) text += tr("\nStill to enter: %1.").arg(missing.join(", "));
    note_->setText(text);
}

void RelaysPanel::commit(const QString& what) {
    auto relays = study_->relay_groups;
    for (auto& rg : relays) {
        if (rg.id == draft_.id) rg = draft_;
    }
    emit edited(what, relays);
}

UnitEdit* RelaysPanel::number(QFormLayout* form, const QString& label, const QString& unit, const Number& value, Real lowest, const QString& tip) {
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
    return edit;
}

QComboBox* RelaysPanel::choice(QFormLayout* form, const QString& label, const std::vector<std::pair<QString, int>>& options,
                               const std::function<int()>& get, const std::function<void(int)>& set, const QString& tip) {
    auto* box = new QComboBox;
    box->setToolTip(tip);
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
    return box;
}

void RelaysPanel::check(QFormLayout* form, const QString& label, const std::function<bool&()>& value, const QString& tip) {
    auto* box = new QCheckBox(label);
    box->setToolTip(tip);
    box->setObjectName(label);
    form->addRow(box);
    refresh_.push_back([box, value] { box->setChecked(value()); });
    connect(box, &QCheckBox::toggled, this, [this, label, value](bool on) {
        if (quiet_) return;
        value() = on;
        commit(tr("Change %1").arg(label));
    });
}

void RelaysPanel::name(QFormLayout* form, const std::function<std::string&()>& value) {
    auto* edit = new QLineEdit;
    edit->setObjectName("name");
    form->addRow(form_label(tr("Name")), edit);
    refresh_.push_back([this, edit, value] { edit->setText(QString::fromStdString(draft_.short_name(value()))); });
    connect(edit, &QLineEdit::editingFinished, this, [this, edit, value] {
        const auto* d = draft_.device_of(value());
        const std::string typed = edit->text().trimmed().toStdString();
        const std::string text = d && !typed.empty() ? d->id + "." + typed : typed;
        if (quiet_ || text == value()) return;
        QString problem;
        if (text.empty()) problem = tr("A name cannot be empty.");
        else if (edit::free_element_name(draft_, text) != text) problem = tr("This relay already has an element called %1.").arg(edit->text().trimmed());
        if (!problem.isEmpty()) {
            edit->setText(QString::fromStdString(draft_.short_name(value())));
            note_->setText(problem);
            return;
        }
        const RelayRef old = *selected_; // elements go by their names
        edit::rename_element(draft_, old.element, text);
        selected_->element = text;
        emit renamed(old, *selected_);
    });
}

void RelaysPanel::ratios(QFormLayout* form, const std::function<protection::InstrumentTransformers&()>& value) {
    form_section(form, tr("Current and voltage transformers"));
    number(form, tr("CT primary"), "A", [value]() -> Real& { return value().ct_primary_amps; }, 0.0);
    number(form, tr("CT secondary"), "A", [value]() -> Real& { return value().ct_secondary_amps; }, 0.001);
    number(form, tr("VT primary"), "kV", [value]() -> Real& { return value().vt_primary_kv_ll; }, 0.001, tr("Between phases"));
    number(form, tr("VT secondary"), "V", [value]() -> Real& { return value().vt_secondary_v_ll; }, 0.001, tr("Between phases"));
    auto* all = new QPushButton(draft_.devices.empty() ? tr("Use for All at This Breaker") : tr("Use for All in This Relay"));
    all->setToolTip(tr("Give the others the same CT and VT ratio as this one"));
    form->addRow(all);
    connect(all, &QPushButton::clicked, this, [this, value] {
        edit::set_transformers(draft_, protection::InstrumentTransformers(value()), selected_->element);
        commit(tr("Change CT and VT Ratios"));
    });
}

void RelaysPanel::condition(QFormLayout* form, const std::function<std::string&()>& enabled_by, const std::function<bool&()>& trips) {
    form_section(form, tr("Condition"));
    // What measures something else comes first: a zone usually waits for a current, and an overcurrent for a zone.
    auto names = edit::possible_enablers(draft_, selected_->element);
    const bool zone_form = selected_->part == Part::Zone;
    std::stable_partition(names.begin(), names.end(), [&](const std::string& n) { return (find_element(draft_.distance_zones, n) != nullptr) != zone_form; });
    std::vector<std::pair<QString, int>> options{{tr("Always on"), 0}};
    for (const auto& n : names) options.emplace_back(QString::fromStdString(n), static_cast<int>(options.size()));
    choice(form, tr("Enabled by"), options,
           [names, enabled_by] {
               const auto at = std::find(names.begin(), names.end(), enabled_by());
               return at == names.end() ? 0 : static_cast<int>(at - names.begin()) + 1;
           },
           [names, enabled_by](int v) { enabled_by() = v == 0 ? std::string() : names[static_cast<std::size_t>(v - 1)]; },
           tr("It only operates while this other element of the same relay picks up. The other's delay does not count."));
    check(form, tr("Trips the breaker"), trips,
          tr("Clear this for an element that only enables others, or only works in a pilot scheme or trip equation"));
}

/// What the element does in the pilot scheme, if there is one.
void RelaysPanel::pilot(QFormLayout* form, const std::function<PilotRole&()>& role, const std::function<PilotRole()>& comes_to) {
    if (draft_.pilot_scheme.scheme_type == protection::PilotSchemeType::StepDistanceAndOC && role() == PilotRole::Automatic) return;
    const auto word = [](PilotRole r) {
        return r == PilotRole::Underreaching ? tr("underreaching") : r == PilotRole::Overreaching ? tr("overreaching") : r == PilotRole::Blocking ? tr("blocking") : tr("nothing");
    };
    auto* box = choice(form, tr("In the scheme"),
                       {{tr("Automatic"), static_cast<int>(PilotRole::Automatic)}, {tr("Nothing"), static_cast<int>(PilotRole::None)},
                        {tr("Underreaching"), static_cast<int>(PilotRole::Underreaching)}, {tr("Overreaching"), static_cast<int>(PilotRole::Overreaching)},
                        {tr("Blocking"), static_cast<int>(PilotRole::Blocking)}},
                       [role] { return static_cast<int>(role()); }, [role](int v) { role() = static_cast<PilotRole>(v); },
                       tr("What the element does in the pilot scheme of this breaker. An underreaching element sees only this line, an overreaching one also "
                          "past its end, and a blocking one faults behind the relay"));
    refresh_.push_back([box, word, comes_to] { box->setItemText(0, tr("Automatic, %1").arg(word(comes_to()))); });
}

void RelaysPanel::overcurrent_form(QFormLayout* form) {
    name(form, [this]() -> std::string& { return oc().id; });
    // A neutral carries nothing but ground current.
    if (is_neutral(draft_.end)) choice(form, tr("Measures"), {{tr("Current in the neutral (3I0)"), static_cast<int>(OCQuantity::NeutralResidual3I0)}},
                                       [this] { return static_cast<int>(oc().quantity); }, [this](int v) { oc().quantity = static_cast<OCQuantity>(v); });
    else choice(form, tr("Measures"),
           {{tr("Highest phase current"), static_cast<int>(OCQuantity::PhaseMaxABC)},
            {tr("Ground (3I0)"), static_cast<int>(OCQuantity::NeutralResidual3I0)},
            {tr("Negative sequence (3I2)"), static_cast<int>(OCQuantity::NegativeSeq3I2)},
            {tr("Positive sequence (I1)"), static_cast<int>(OCQuantity::PositiveSeqI1)}},
           [this] { return static_cast<int>(oc().quantity); }, [this](int v) { oc().quantity = static_cast<OCQuantity>(v); });

    condition(form, [this]() -> std::string& { return oc().enabled_by; }, [this]() -> bool& { return oc().trips; });
    pilot(form, [this]() -> PilotRole& { return oc().pilot_role; }, [this] {
        auto e = oc();
        e.pilot_role = PilotRole::Automatic;
        return protection::role_in_scheme(e);
    });

    const bool trips = oc().trips; // without a trip there is no time to set
    if (!trips) {
        form_section(form, tr("Pickup"));
        number(form, tr("Pickup"), tr("A sec"), [this]() -> Real& { return oc().pickup_sec_amps; }, 0.0, tr("Secondary amps"));
    } else {
        curve_form(form);
    }
    form_section(form, trips ? tr("Instantaneous and direction") : tr("Direction"));
    if (trips) check(form, tr("Instantaneous"), [this]() -> bool& { return oc().inst_enabled; });
    if (trips && oc().inst_enabled) {
        number(form, tr("Instant pickup"), tr("A sec"), [this]() -> Real& { return oc().inst_pickup_sec_amps; }, 0.0, tr("Secondary amps"));
        number(form, tr("Instant delay"), "s", [this]() -> Real& { return oc().inst_delay_sec; }, 0.0);
    }
    choice(form, tr("Direction"),
           {{tr("Both"), static_cast<int>(DirectionMode::NonDirectional)}, {tr("Forward, into the branch"), static_cast<int>(DirectionMode::Forward)},
            {tr("Reverse"), static_cast<int>(DirectionMode::Reverse)}},
           [this] { return static_cast<int>(oc().direction); }, [this](int v) { oc().direction = static_cast<DirectionMode>(v); });
    if (oc().direction != DirectionMode::NonDirectional) {
        if (oc().quantity == OCQuantity::NeutralResidual3I0 && !is_neutral(draft_.end)) {
            std::vector<std::pair<QString, int>> references{{tr("Voltage (3V0)"), -1}};
            for (const auto& rg : study_->relay_groups) {
                if (is_neutral(rg.end)) references.emplace_back(tr("Current in %1").arg(QString::fromStdString(rg.name)), rg.id);
            }
            choice(form, tr("Compares with"), references,
                   [this] { return oc().polarization == protection::PolarizationMethod::DualPolarized ? oc().polarizing_relay_group_id : -1; },
                   [this](int v) {
                       oc().polarization = v == -1 ? protection::PolarizationMethod::ZeroSeqVoltage : protection::PolarizationMethod::DualPolarized;
                       oc().polarizing_relay_group_id = v;
                   },
                   tr("What tells the direction of the ground current. The list has every relay in a neutral. While a neutral has no current, the voltage decides"));
        }
        number(form, tr("Torque angle"), "°", [this]() -> Real& { return oc().mta_deg; }, -360.0);
    }
    ratios(form, [this]() -> protection::InstrumentTransformers& { return oc().transformers; });
}

void RelaysPanel::curve_form(QFormLayout* form) {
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
}

void RelaysPanel::zone_form(QFormLayout* form) {
    const QString ohm = zone().in_primary_ohms ? tr("Ω pri") : tr("Ω sec");
    name(form, [this]() -> std::string& { return zone().id; });
    choice(form, tr("Protects"),
           {{tr("Phase faults (21P)"), static_cast<int>(DistanceLoopType::Phase21P)}, {tr("Ground faults (21G)"), static_cast<int>(DistanceLoopType::Ground21G)}},
           [this] { return static_cast<int>(zone().loop_type); }, [this](int v) { zone().loop_type = static_cast<DistanceLoopType>(v); });
    choice(form, tr("Shape"),
           {{tr("Circle (mho)"), static_cast<int>(DistanceZoneShape::Mho)}, {tr("Quadrilateral"), static_cast<int>(DistanceZoneShape::Quadrilateral)}},
           [this] { return static_cast<int>(zone().shape); }, [this](int v) { zone().shape = static_cast<DistanceZoneShape>(v); });
    if (zone().trips) number(form, tr("Delay"), "s", [this]() -> Real& { return zone().delay_sec; }, 0.0);
    choice(form, tr("Direction"),
           {{tr("Forward, into the branch"), static_cast<int>(DirectionMode::Forward)}, {tr("Reverse"), static_cast<int>(DirectionMode::Reverse)},
            {tr("Both"), static_cast<int>(DirectionMode::NonDirectional)}},
           [this] { return static_cast<int>(zone().direction); }, [this](int v) { zone().direction = static_cast<DirectionMode>(v); });
    condition(form, [this]() -> std::string& { return zone().enabled_by; }, [this]() -> bool& { return zone().trips; });
    pilot(form, [this]() -> PilotRole& { return zone().pilot_role; }, [this] {
        auto z = zone();
        z.pilot_role = PilotRole::Automatic;
        return protection::role_in_scheme(z);
    });
    form_section(form, tr("Reach"));
    choice(form, tr("Ohms are"), {{tr("Primary"), 1}, {tr("Secondary"), 0}}, [this] { return zone().in_primary_ohms ? 1 : 0; }, [this](int v) {
        edit::convert_zone_ohms(zone(), v == 1); // same zone, other units
    });
    number(form, tr("Reach"), ohm, [this]() -> Real& { return zone().reach_ohms; }, 0.0);
    number(form, tr("Angle"), "°", [this]() -> Real& { return zone().line_angle_deg; }, -360.0);
    number(form, tr("Least current"), tr("% of CT"), [this]() -> Real& { return zone().min_current_pct; }, 0.0,
           tr("With less current than this, the impedance is not reliable and the zone does not trip"));
    auto* behind = number(form, tr("Reach behind"), ohm, [this]() -> Real& { return zone().reverse_offset_ohms; }, 0.0);
    refresh_.push_back([this, behind] {
        const bool both = zone().direction == DirectionMode::NonDirectional;
        const bool circle = zone().shape == DistanceZoneShape::Mho;
        behind->setEnabled((both && circle) || zone().reverse_offset_ohms > 0.0); // one that is there can still be taken out
        behind->setToolTip(!both ? tr("Only for a zone that looks both ways. This one never trips for a fault on the other side of the relay. To use it, set Direction to Both")
                           : circle ? tr("How far the circle reaches on the other side of the relay")
                                    : tr("Only for a circle. A quadrilateral that looks both ways reaches as far behind as ahead"));
    });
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
        const auto* line = draft_.branch.kind != Kind::Line ? nullptr : find_number(net().lines(), draft_.branch.id);
        from_line->setEnabled(line && line->x1_pu != 0.0 && line->x0_pu != 0.0);
        form->addRow(QString(), from_line);
        connect(from_line, &QPushButton::clicked, this, [this] {
            const auto* l = find_number(net().lines(), draft_.branch.id);
            if (!l) return;
            const auto k = edit::line_k0(*l);
            if (!k || std::abs(*k - zone().k0_factor) < 1e-9) return;
            zone().k0_factor = *k;
            commit(tr("Change k0"));
        });

        // The current of a line next to this one also raises or lowers the voltage at the relay.
        const study::StudyTerminal here{draft_.branch, draft_.end};
        const auto parallel = parallel_lines(zone());
        auto* box = choice(form, tr("Parallel line"), parallel, [this] { return zone().mutual_parallel_line_id; }, [this, here](int v) {
            zone().mutual_parallel_line_id = v;
            zone().k0m_factor = edit::line_k0m(net(), here, v).value_or(Complex{});
        });
        box->setToolTip(parallel.size() > 1 ? tr("The zone also measures the zero-sequence current of this line")
                                            : tr("Only lines with a mutual coupling are listed. Add it in the properties of the line"));
        auto* k0m = new QLabel;
        k0m->setObjectName("k0m");
        k0m->setToolTip(tr("Compensation for the current in the parallel line, taken from the mutual coupling"));
        form->addRow(form_label("k0m"), k0m);
        auto* from_coupling = new QPushButton(tr("k0m from the Coupling"));
        from_coupling->setObjectName("k0m_from_coupling");
        form->addRow(QString(), from_coupling);
        refresh_.push_back([this, here, k0m, from_coupling] {
            const bool used = zone().mutual_parallel_line_id >= 0;
            k0m->setText(used ? QString("%1 ∠%2°").arg(std::abs(zone().k0m_factor), 0, 'f', 3).arg(angle_deg(zone().k0m_factor), 0, 'f', 1) : tr("Not used"));
            const auto k = edit::line_k0m(net(), here, zone().mutual_parallel_line_id);
            from_coupling->setEnabled(k && std::abs(*k - zone().k0m_factor) > 1e-9);
        });
        connect(from_coupling, &QPushButton::clicked, this, [this, here] {
            const auto k = edit::line_k0m(net(), here, zone().mutual_parallel_line_id);
            if (!k) return;
            zone().k0m_factor = *k;
            commit(tr("Change k0m"));
        });
    }
    form_section(form, tr("Load encroachment"));
    using protection::LoadBlocking;
    choice(form, tr("Block load with"),
           {{tr("Nothing"), -1}, {tr("Blinders"), static_cast<int>(LoadBlocking::Blinders)}, {tr("Load area"), static_cast<int>(LoadBlocking::Area)}},
           [this] { return zone().load_encroachment_enabled ? static_cast<int>(zone().load_blocking) : -1; }, [this](int v) {
               zone().load_encroachment_enabled = v >= 0;
               if (v >= 0) zone().load_blocking = static_cast<LoadBlocking>(v);
           });
    if (zone().load_encroachment_enabled && zone().load_blocking == LoadBlocking::Blinders) {
        const QString tip = tr("Where it crosses the R axis. The zone does not trip beyond it. 0 leaves this side open");
        number(form, tr("Right blinder"), ohm, [this]() -> Real& { return zone().blinder_right_ohms; }, 0.0, tip);
        number(form, tr("Left blinder"), ohm, [this]() -> Real& { return zone().blinder_left_ohms; }, 0.0, tip);
        number(form, tr("Blinder angle"), "°", [this]() -> Real& { return zone().blinder_angle_deg; }, 0.0, tr("0 makes them parallel to the reach"));
    } else if (zone().load_encroachment_enabled) {
        number(form, tr("Load above"), ohm, [this]() -> Real& { return zone().min_load_impedance_ohms; }, 0.0);
        number(form, tr("Load angle up to"), "°", [this]() -> Real& { return zone().max_load_angle_deg; }, 0.0);
    }
    if (draft_.distance_zones.size() > 1) {
        auto* share = new QPushButton(tr("Use in All Zones"));
        share->setObjectName("share_load_blocking");
        share->setToolTip(tr("Give every zone of this relay the same load encroachment settings"));
        form->addRow(QString(), share);
        connect(share, &QPushButton::clicked, this, [this] {
            if (edit::share_load_blocking(draft_, zone().id)) commit(tr("Change Load Encroachment"));
            else note_->setText(tr("Enter the CT and VT ratios first. The zones are not all in the same ohms."));
        });
    }
    ratios(form, [this]() -> protection::InstrumentTransformers& { return zone().transformers; });
}

} // namespace vail::app
