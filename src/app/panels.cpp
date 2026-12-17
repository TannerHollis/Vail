#include "panels.hpp"

#include "cases.hpp"
#include "theme.hpp"

#include <QApplication>
#include <QButtonGroup>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QTableWidget>
#include <QToolButton>
#include <QTreeWidget>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

namespace vail::app {

using shortcircuit::FaultLocationKind;
using shortcircuit::FaultType;

namespace {

constexpr int kRefRole = Qt::UserRole;

template <class T>
const T* find_id(const std::vector<T>& items, int id) {
    const auto it = std::find_if(items.begin(), items.end(), [id](const T& t) { return t.id == id; });
    return it == items.end() ? nullptr : &*it;
}

QString number(Real v, int digits = 5) { return QString::number(v, 'g', digits); }

QString complex_text(Complex z) {
    return QString("%1 %2 j%3").arg(z.real(), 0, 'g', 4).arg(z.imag() < 0.0 ? "-" : "+").arg(std::abs(z.imag()), 0, 'g', 4);
}

QString bus_text(const NetworkModel& net, int id) {
    return QString("%1 %2").arg(id).arg(QString::fromStdString(net.bus_by_id(id).name));
}

QString connection_text(WindingConnection c) {
    switch (c) {
        case WindingConnection::WyeGrounded: return QObject::tr("Wye, grounded");
        case WindingConnection::WyeUngrounded: return QObject::tr("Wye, ungrounded");
        case WindingConnection::DeltaLagging: return QObject::tr("Delta, lags 30°");
        case WindingConnection::DeltaLeading: return QObject::tr("Delta, leads 30°");
        case WindingConnection::Auto: return QObject::tr("Auto");
    }
    return {};
}

using Rows = std::vector<std::pair<QString, QString>>;

Rows describe(const NetworkModel& net, Ref ref) {
    Rows rows;
    const auto add = [&rows](const QString& name, const QString& value) { rows.emplace_back(name, value); };
    const auto status = [&](bool in_service) { add(QObject::tr("Status"), in_service ? QObject::tr("In service") : QObject::tr("Out of service")); };
    switch (ref.kind) {
        case Kind::Bus: {
            const Bus& b = net.bus_by_id(ref.id);
            const QString types[] = {QObject::tr("Load (PQ)"), QObject::tr("Regulated (PV)"), QObject::tr("Swing"), QObject::tr("Isolated")};
            add(QObject::tr("Number"), QString::number(b.id));
            add(QObject::tr("Base voltage"), number(b.base_kv) + " kV");
            add(QObject::tr("Type"), types[static_cast<int>(b.type)]);
            add(QObject::tr("Area / zone"), QString("%1 / %2").arg(b.area).arg(b.zone));
            break;
        }
        case Kind::Line: {
            const auto& l = *find_id(net.lines(), ref.id);
            add(QObject::tr("From"), bus_text(net, l.bus_from));
            add(QObject::tr("To"), bus_text(net, l.bus_to));
            add(QObject::tr("Circuit"), QString::fromStdString(l.circuit_id));
            add(QObject::tr("Z1 (pu)"), complex_text(l.z1_pu()));
            add(QObject::tr("Z0 (pu)"), complex_text(l.z0_pu()));
            add(QObject::tr("Z1 (ohm)"), complex_text(l.z1_pu() * units::base_impedance_ohms(net.base_mva(), net.bus_by_id(l.bus_from).base_kv)));
            add(QObject::tr("Length"), number(l.length_miles) + " mi");
            add(QObject::tr("Rating"), number(l.rate_a_mva) + " MVA");
            if (l.max_load_mva > 0.0) add(QObject::tr("Maximum load"), number(l.max_load_mva) + " MVA");
            status(l.in_service);
            break;
        }
        case Kind::Transformer2W: {
            const auto& x = *find_id(net.transformers_2w(), ref.id);
            add(QObject::tr("Primary"), bus_text(net, x.bus_primary));
            add(QObject::tr("Secondary"), bus_text(net, x.bus_secondary));
            add(QObject::tr("Primary winding"), connection_text(x.conn_primary));
            add(QObject::tr("Secondary winding"), connection_text(x.conn_secondary));
            add(QObject::tr("Z1 (pu)"), complex_text({x.r1_pu, x.x1_pu}));
            add(QObject::tr("Z0 (pu)"), complex_text({x.r0_pu, x.x0_pu}));
            add(QObject::tr("Taps"), QString("%1 : %2").arg(number(x.tap_primary_pu), number(x.tap_secondary_pu)));
            add(QObject::tr("Rating"), number(x.rate_a_mva) + " MVA");
            status(x.in_service);
            break;
        }
        case Kind::Transformer3W: {
            const auto& x = *find_id(net.transformers_3w(), ref.id);
            add(QObject::tr("Primary"), bus_text(net, x.bus_primary));
            add(QObject::tr("Secondary"), bus_text(net, x.bus_secondary));
            add(QObject::tr("Tertiary"), bus_text(net, x.bus_tertiary));
            add(QObject::tr("Primary winding"), connection_text(x.conn_primary));
            add(QObject::tr("Secondary winding"), connection_text(x.conn_secondary));
            add(QObject::tr("Tertiary winding"), connection_text(x.conn_tertiary));
            status(x.in_service);
            break;
        }
        case Kind::Generator: {
            const auto& g = *find_id(net.generators(), ref.id);
            add(QObject::tr("Bus"), bus_text(net, g.bus_id));
            add(QObject::tr("Output"), number(g.p_mw) + " MW");
            add(QObject::tr("Voltage setpoint"), number(g.v_set_pu) + " pu");
            add(QObject::tr("Z1, subtransient (pu)"), complex_text(g.z1_fault_pu()));
            add(QObject::tr("Z2 (pu)"), complex_text(g.z2_fault_pu()));
            add(QObject::tr("Z0 with neutral (pu)"), g.grounded ? complex_text(g.z0_fault_pu()) : QObject::tr("Ungrounded"));
            status(g.in_service);
            break;
        }
        case Kind::Inverter: {
            const auto& i = *find_id(net.ibrs(), ref.id);
            add(QObject::tr("Bus"), bus_text(net, i.bus_id));
            add(QObject::tr("Output"), number(i.p_mw) + " MW");
            add(QObject::tr("Rating"), number(i.mva_rating) + " MVA");
            add(QObject::tr("Current limit"), number(i.i_max_pu) + " pu");
            status(i.in_service);
            break;
        }
        case Kind::Load: {
            const auto& l = *find_id(net.loads(), ref.id);
            add(QObject::tr("Bus"), bus_text(net, l.bus_id));
            add(QObject::tr("Real power"), number(l.p_mw) + " MW");
            add(QObject::tr("Reactive power"), number(l.q_mvar) + " Mvar");
            status(l.in_service);
            break;
        }
        case Kind::Shunt: {
            const auto& s = *find_id(net.shunts(), ref.id);
            add(QObject::tr("Bus"), bus_text(net, s.bus_id));
            add(QObject::tr("Susceptance"), number(s.b_mvar) + " Mvar");
            add(QObject::tr("Conductance"), number(s.g_mw) + " MW");
            status(s.in_service);
            break;
        }
        case Kind::GroundingBank: {
            const auto& g = *find_id(net.grounding_banks(), ref.id);
            add(QObject::tr("Bus"), bus_text(net, g.bus_id));
            add(QObject::tr("Z0 with neutral (pu)"), complex_text(g.z0_fault_pu()));
            status(g.in_service);
            break;
        }
    }
    return rows;
}

QString kind_text(Kind kind) {
    switch (kind) {
        case Kind::Bus: return QObject::tr("Bus");
        case Kind::Line: return QObject::tr("Line");
        case Kind::Transformer2W: return QObject::tr("Two-winding transformer");
        case Kind::Transformer3W: return QObject::tr("Three-winding transformer");
        case Kind::Generator: return QObject::tr("Generator");
        case Kind::Inverter: return QObject::tr("Inverter");
        case Kind::Load: return QObject::tr("Load");
        case Kind::Shunt: return QObject::tr("Shunt");
        case Kind::GroundingBank: return QObject::tr("Grounding bank");
    }
    return {};
}

QLabel* label(const QString& text, const char* role) {
    auto* l = new QLabel(text);
    l->setProperty("role", role);
    l->setWordWrap(true);
    return l;
}

QTableWidget* plain_table(const QStringList& headers) {
    auto* t = new QTableWidget(0, static_cast<int>(headers.size()));
    t->setHorizontalHeaderLabels(headers);
    t->verticalHeader()->hide();
    t->verticalHeader()->setDefaultSectionSize(27);
    t->setEditTriggers(QAbstractItemView::NoEditTriggers);
    t->setSelectionBehavior(QAbstractItemView::SelectRows);
    t->setShowGrid(false);
    t->setAlternatingRowColors(true);
    t->horizontalHeader()->setHighlightSections(false);
    return t;
}

QTableWidgetItem* cell(const QString& text, bool right = false) {
    auto* it = new QTableWidgetItem(text);
    it->setTextAlignment((right ? Qt::AlignRight : Qt::AlignLeft) | Qt::AlignVCenter);
    return it;
}

/// Sorts by value instead of by text.
class NumberCell : public QTableWidgetItem {
public:
    NumberCell(Real value, int decimals) : QTableWidgetItem(QString::number(value, 'f', decimals)), value_(value) {
        setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
    }
    bool operator<(const QTableWidgetItem& other) const override {
        const auto* o = dynamic_cast<const NumberCell*>(&other);
        return o ? value_ < o->value_ : QTableWidgetItem::operator<(other);
    }

private:
    Real value_;
};

} // namespace

QString kind_icon(Kind kind) {
    const char* names[] = {"bus", "line", "transformer", "transformer3", "generator", "inverter", "load", "shunt", "grounding"};
    return names[static_cast<int>(kind)];
}

QString equipment_name(const NetworkModel& net, Ref ref) {
    const auto named = [&ref](const auto& items) {
        const auto* e = find_id(items, ref.id);
        return e ? QString::fromStdString(e->name) : QString();
    };
    QString name;
    switch (ref.kind) {
        case Kind::Bus: return net.bus_index(ref.id) ? bus_text(net, ref.id) : QString();
        case Kind::Line: name = named(net.lines()); break;
        case Kind::Transformer2W: name = named(net.transformers_2w()); break;
        case Kind::Transformer3W: name = named(net.transformers_3w()); break;
        case Kind::Generator: name = named(net.generators()); break;
        case Kind::Inverter: name = named(net.ibrs()); break;
        case Kind::Load: name = named(net.loads()); break;
        case Kind::Shunt: name = named(net.shunts()); break;
        case Kind::GroundingBank: name = named(net.grounding_banks()); break;
    }
    return name.isEmpty() ? QString("%1 %2").arg(kind_text(ref.kind)).arg(ref.id) : name;
}

// ---------------------------------------------------------------------------

EquipmentList::EquipmentList(QWidget* parent) : QWidget(parent), search_(new QLineEdit), tree_(new QTreeWidget) {
    search_->setPlaceholderText(tr("Search equipment"));
    search_->setClearButtonEnabled(true);
    tree_->setHeaderHidden(true);
    tree_->setIconSize(QSize(16, 16));
    tree_->setIndentation(14);
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    auto* top = new QVBoxLayout;
    top->setContentsMargins(8, 8, 8, 8);
    top->addWidget(search_);
    layout->addLayout(top);
    layout->addWidget(tree_);

    const auto ref_of = [](QTreeWidgetItem* it) { return it->data(0, kRefRole).value<Ref>(); };
    connect(search_, &QLineEdit::textChanged, this, &EquipmentList::filter);
    connect(search_, &QLineEdit::returnPressed, this, [this, ref_of] {
        // Go to the first match.
        for (QTreeWidgetItemIterator it(tree_, QTreeWidgetItemIterator::NoChildren | QTreeWidgetItemIterator::NotHidden); *it; ++it) {
            if (!(*it)->parent()) continue;
            emit chosen(ref_of(*it));
            return;
        }
    });
    connect(tree_, &QTreeWidget::itemClicked, this, [this, ref_of](QTreeWidgetItem* it) {
        if (it->parent()) emit chosen(ref_of(it));
    });
    connect(tree_, &QTreeWidget::itemActivated, this, [this, ref_of](QTreeWidgetItem* it) {
        if (it->parent()) emit opened(ref_of(it));
    });
}

void EquipmentList::focus_search() {
    search_->setFocus();
    search_->selectAll();
}

void EquipmentList::show_network(const NetworkModel& net) {
    const QSignalBlocker quiet(tree_);
    std::map<int, bool> was_open;
    for (int i = 0; i < tree_->topLevelItemCount(); ++i) {
        was_open[tree_->topLevelItem(i)->data(0, kRefRole).toInt()] = tree_->topLevelItem(i)->isExpanded();
    }
    tree_->clear();
    rows_.clear();
    const auto group = [&](Kind kind, const QString& title, const auto& items) {
        if (items.empty()) return;
        auto* top = new QTreeWidgetItem(tree_, {QString("%1 (%2)").arg(title).arg(items.size())});
        top->setData(0, kRefRole, static_cast<int>(kind));
        top->setFlags(Qt::ItemIsEnabled);
        const QIcon icon = themed_icon(kind_icon(kind));
        for (const auto& e : items) {
            const Ref ref{kind, e.id};
            auto* row = new QTreeWidgetItem(top, {equipment_name(net, ref)});
            row->setIcon(0, icon);
            row->setData(0, kRefRole, QVariant::fromValue(ref));
            rows_[ref] = row;
        }
        const auto open = was_open.find(static_cast<int>(kind));
        top->setExpanded(open == was_open.end() ? kind == Kind::Bus || kind == Kind::Line : open->second);
    };
    group(Kind::Bus, tr("Buses"), net.buses());
    group(Kind::Line, tr("Lines"), net.lines());
    group(Kind::Transformer2W, tr("Transformers"), net.transformers_2w());
    group(Kind::Transformer3W, tr("Three-Winding Transformers"), net.transformers_3w());
    group(Kind::Generator, tr("Generators"), net.generators());
    group(Kind::Inverter, tr("Inverters"), net.ibrs());
    group(Kind::Load, tr("Loads"), net.loads());
    group(Kind::Shunt, tr("Shunts"), net.shunts());
    group(Kind::GroundingBank, tr("Grounding Banks"), net.grounding_banks());
    if (!search_->text().isEmpty()) filter(search_->text());
}

void EquipmentList::filter(const QString& text) {
    for (int i = 0; i < tree_->topLevelItemCount(); ++i) {
        QTreeWidgetItem* top = tree_->topLevelItem(i);
        bool any = false;
        for (int j = 0; j < top->childCount(); ++j) {
            const bool match = top->child(j)->text(0).contains(text.trimmed(), Qt::CaseInsensitive);
            top->child(j)->setHidden(!match);
            any = any || match;
        }
        top->setHidden(!any);
        if (any && !text.isEmpty()) top->setExpanded(true);
    }
}

void EquipmentList::set_selected(const std::vector<Ref>& refs) {
    const QSignalBlocker quiet(tree_);
    tree_->setCurrentItem(nullptr);
    tree_->clearSelection();
    if (refs.size() != 1) return;
    const auto it = rows_.find(refs.front());
    if (it == rows_.end()) return;
    // Show it only if its group is open; opening groups on every click would keep moving the list.
    if (it->second->parent()->isExpanded()) tree_->setCurrentItem(it->second);
}

// ---------------------------------------------------------------------------

PropertiesPanel::PropertiesPanel(QWidget* parent)
    : QWidget(parent), title_(label({}, "big")), kind_(label({}, "muted")), table_(plain_table({tr("Property"), tr("Value")})),
      edit_(new QPushButton(tr("Edit..."))) {
    table_->horizontalHeader()->hide();
    table_->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    table_->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    table_->setSelectionMode(QAbstractItemView::NoSelection);
    table_->setFocusPolicy(Qt::NoFocus);
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 10);
    auto* top = new QVBoxLayout;
    top->setContentsMargins(12, 12, 12, 8);
    top->setSpacing(2);
    top->addWidget(title_);
    top->addWidget(kind_);
    layout->addLayout(top);
    layout->addWidget(table_, 1);
    auto* bottom = new QHBoxLayout;
    bottom->setContentsMargins(12, 0, 12, 0);
    bottom->addStretch();
    bottom->addWidget(edit_);
    layout->addLayout(bottom);
    connect(edit_, &QPushButton::clicked, this, &PropertiesPanel::edit_requested);
    show_selection({}, {});
}

void PropertiesPanel::show_selection(const NetworkModel& net, const std::vector<Ref>& refs) {
    const bool one = refs.size() == 1;
    edit_->setVisible(one);
    table_->setVisible(one);
    table_->setRowCount(0);
    title_->setVisible(!refs.empty());
    if (!one) {
        title_->setText(tr("%1 items").arg(refs.size()));
        kind_->setText(refs.empty() ? tr("Select something on the diagram to see its data.") : tr("Select one item to see its data."));
        layout()->setAlignment(Qt::AlignTop);
        return;
    }
    layout()->setAlignment({});
    title_->setText(equipment_name(net, refs.front()));
    kind_->setText(kind_text(refs.front().kind));
    for (const auto& [name, value] : describe(net, refs.front())) {
        const int row = table_->rowCount();
        table_->insertRow(row);
        auto* left = cell(name);
        left->setForeground(ThemeManager::instance().current().muted);
        table_->setItem(row, 0, left);
        table_->setItem(row, 1, cell(value, true));
    }
}

// ---------------------------------------------------------------------------

void ExactBox::set(Real value) {
    box->setValue(value);
    exact = value;
    shown = box->value();
}

Real ExactBox::value() const { return box->value() == shown ? exact : box->value(); }

FaultPanel::FaultPanel(QWidget* parent)
    : QWidget(parent), form_(new QFormLayout), location_label_(label({}, "big")), case_label_(label({}, "muted")),
      save_(new QPushButton), where_(new QComboBox), percent_{new QDoubleSpinBox},
      shapes_(new QButtonGroup(this)), phases_(new QComboBox), resistance_{new QDoubleSpinBox}, reactance_{new QDoubleSpinBox},
      pre_fault_(new QComboBox), headline_(label({}, "big")), detail_(label({}, "muted")),
      table_(plain_table({QString(), tr("Current"), tr("Voltage")})) {
    const auto plain = [](QDoubleSpinBox* box, Real low, Real high, int decimals, const QString& suffix) {
        box->setButtonSymbols(QAbstractSpinBox::NoButtons);
        box->setRange(low, high);
        box->setDecimals(decimals);
        box->setSuffix(suffix);
        box->setKeyboardTracking(false);
    };
    plain(percent_.box, 0.1, 99.9, 1, " %");
    percent_.set(50.0);
    plain(resistance_.box, 0.0, 1e5, 3, tr(" ohm"));
    plain(reactance_.box, -1e5, 1e5, 3, tr(" ohm"));
    pre_fault_->addItems({tr("1.0 pu everywhere"), tr("From power flow")});

    auto* body = new QWidget;
    auto* layout = new QVBoxLayout(body);
    layout->setContentsMargins(12, 12, 12, 12);
    layout->setSpacing(8);
    layout->addWidget(location_label_);
    layout->addWidget(case_label_);

    auto* type_row = new QHBoxLayout;
    type_row->setSpacing(4);
    const std::pair<QString, QString> shapes[] = {{tr("3LG"), tr("Three-phase")}, {tr("2LG"), tr("Two-phase to ground")},
                                                  {tr("1LG"), tr("One phase to ground")}, {tr("LL"), tr("Phase to phase")}};
    int id = 0;
    for (const auto& [text, tip] : shapes) {
        auto* b = new QToolButton;
        b->setText(text);
        b->setToolTip(tip);
        b->setCheckable(true);
        b->setProperty("segment", true);
        b->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        shapes_->addButton(b, id++);
        type_row->addWidget(b);
    }
    shapes_->button(0)->setChecked(true);
    layout->addLayout(type_row);

    auto* form = form_;
    form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    form->setHorizontalSpacing(14);
    form->addRow(tr("Phases"), phases_);
    form->addRow(tr("On the line"), where_);
    form->addRow(tr("Distance"), percent_.box);
    form->addRow(tr("Fault R"), resistance_.box);
    form->addRow(tr("Fault X"), reactance_.box);
    form->addRow(tr("Pre-fault"), pre_fault_);
    layout->addLayout(form);

    layout->addSpacing(6);
    layout->addWidget(headline_);
    layout->addWidget(detail_);
    table_->setSelectionMode(QAbstractItemView::NoSelection);
    table_->setFocusPolicy(Qt::NoFocus);
    table_->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    table_->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    table_->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    layout->addWidget(table_);
    auto* buttons = new QHBoxLayout;
    auto* summary = new QPushButton(tr("All Buses"));
    summary->setToolTip(tr("Calculate the fault level at every bus"));
    auto* clear = new QPushButton(tr("Clear"));
    buttons->addWidget(summary);
    buttons->addStretch();
    buttons->addWidget(save_);
    buttons->addWidget(clear);
    layout->addLayout(buttons);
    layout->addStretch();

    auto* scroll = new QScrollArea;
    scroll->setWidgetResizable(true);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setWidget(body);
    auto* outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    outer->addWidget(scroll);

    connect(shapes_, &QButtonGroup::idClicked, this, [this] { update_phases(); touched(); });
    connect(phases_, &QComboBox::currentIndexChanged, this, &FaultPanel::touched);
    connect(where_, &QComboBox::currentIndexChanged, this, [this] {
        percent_.box->setEnabled(where_->currentIndex() == 0);
        touched();
    });
    for (auto* box : {percent_.box, resistance_.box, reactance_.box}) connect(box, &QDoubleSpinBox::valueChanged, this, &FaultPanel::touched);
    connect(pre_fault_, &QComboBox::currentIndexChanged, this, &FaultPanel::touched);
    connect(summary, &QPushButton::clicked, this, &FaultPanel::summary_requested);
    connect(clear, &QPushButton::clicked, this, &FaultPanel::clear_requested);
    connect(save_, &QPushButton::clicked, this, &FaultPanel::save_requested);
    update_phases();
    clear_location();
}

void FaultPanel::show_line_fields(bool line) {
    form_->setRowVisible(where_, line);
    form_->setRowVisible(percent_.box, line);
}

void FaultPanel::touched() {
    if (quiet_) return;
    update_case();
    if (location_) emit changed();
}

void FaultPanel::update_phases() {
    const QSignalBlocker quiet(phases_);
    const int keep = std::max(0, phases_->currentIndex());
    phases_->clear();
    switch (static_cast<Shape>(shapes_->checkedId())) {
        case Shape::ThreePhase: phases_->addItem("A-B-C"); break;
        case Shape::OnePhaseGround: phases_->addItems({"A", "B", "C"}); break;
        default: phases_->addItems({"B-C", "C-A", "A-B"}); break;
    }
    phases_->setEnabled(phases_->count() > 1);
    phases_->setCurrentIndex(std::min(keep, phases_->count() - 1));
}

void FaultPanel::set_bolted(FaultType type) {
    quiet_ = true;
    base_ = blank_;
    conditions_.clear();
    show_type(type);
    resistance_.set(0.0);
    reactance_.set(0.0);
    pre_fault_->setCurrentIndex(0);
    quiet_ = false;
    update_case();
}

void FaultPanel::set_conditions(const study::Case* conditions, const QString& pair) {
    blank_ = {};
    if (conditions) static_cast<study::Case&>(blank_) = *conditions;
    blank_.id = 0;
    blank_.name.clear();
    pair_ = pair;
    if (base_.id == 0) static_cast<study::Case&>(base_) = blank_;
    update_case();
}

void FaultPanel::load(const NetworkModel& net, const study::FaultCase& saved) {
    base_ = saved;
    quiet_ = true;
    show_type(saved.type);
    resistance_.set(saved.r_ohm);
    reactance_.set(saved.x_ohm);
    pre_fault_->setCurrentIndex(saved.from_power_flow ? 1 : 0);
    set_location(net, saved.at(), saved.percent);
    quiet_ = true;
    if (saved.where == FaultLocationKind::LineEndFrom) where_->setCurrentIndex(1);
    else if (saved.where == FaultLocationKind::LineEndTo) where_->setCurrentIndex(2);
    else if (saved.where == FaultLocationKind::SlidingLine) where_->setCurrentIndex(0);
    percent_.box->setEnabled(where_->currentIndex() == 0);
    quiet_ = false;
    update_case();
}

void FaultPanel::leave_case() {
    base_ = blank_;
    conditions_.clear();
    update_case();
}

void FaultPanel::update_case() {
    const bool saved = base_.id != 0;
    const bool changed = case_changed();
    QString text;
    if (saved) text = (changed ? tr("Case %1, changed") : tr("Case %1")).arg(QString::fromStdString(base_.name));
    if (!pair_.isEmpty()) text = tr("Pair %1").arg(pair_) + (saved ? "\n" : "") + text;
    if (!conditions_.isEmpty()) text += (text.isEmpty() ? "" : "\n") + conditions_;
    case_label_->setText(text);
    case_label_->setVisible(!text.isEmpty());
    save_->setText(saved ? tr("Update Case") : pair_.isEmpty() ? tr("Save Case...") : tr("Add to Pair"));
    save_->setToolTip(saved             ? tr("Store these settings in the case")
                      : pair_.isEmpty() ? tr("Keep this fault so you can run it again")
                                        : tr("Keep this fault, with the equipment now out, as a case of the pair"));
    save_->setEnabled(location_ && (!saved || changed));
}

void FaultPanel::show_type(FaultType type) {
    const int code = static_cast<int>(type);
    Shape shape = Shape::ThreePhase;
    int phase = 0;
    if (type >= FaultType::LG_A && type <= FaultType::LG_C) { shape = Shape::OnePhaseGround; phase = code - static_cast<int>(FaultType::LG_A); }
    else if (type >= FaultType::LL_BC && type <= FaultType::LL_AB) { shape = Shape::TwoPhase; phase = code - static_cast<int>(FaultType::LL_BC); }
    else if (type >= FaultType::LLG_BC && type <= FaultType::LLG_AB) { shape = Shape::TwoPhaseGround; phase = code - static_cast<int>(FaultType::LLG_BC); }
    shapes_->button(static_cast<int>(shape))->setChecked(true);
    update_phases();
    phases_->setCurrentIndex(phase);
}

void FaultPanel::set_location(const NetworkModel& net, Ref ref, Real percent) {
    quiet_ = true;
    const bool line = ref.kind == Kind::Line;
    const bool same = location_ && *location_ == ref;
    location_ = ref;
    location_label_->setText(equipment_name(net, ref));
    if (line) {
        const auto& l = *find_id(net.lines(), ref.id);
        const int keep = same ? std::max(0, where_->currentIndex()) : 0;
        where_->clear();
        where_->addItem(tr("Between the ends"));
        where_->addItem(tr("At %1, breaker there open").arg(bus_text(net, l.bus_from)));
        where_->addItem(tr("At %1, breaker there open").arg(bus_text(net, l.bus_to)));
        where_->setCurrentIndex(keep);
        percent_.box->setToolTip(tr("Measured from bus %1").arg(bus_text(net, l.bus_from)));
        percent_.set(percent);
    } else {
        where_->clear();
    }
    show_line_fields(line);
    percent_.box->setEnabled(where_->currentIndex() == 0);
    quiet_ = false;
    conditions_ = conditions_text(net, fault());
    update_case();
}

void FaultPanel::clear_location() {
    location_.reset();
    base_ = blank_;
    conditions_.clear();
    location_label_->setText(tr("No fault placed"));
    quiet_ = true;
    where_->clear();
    show_line_fields(false);
    quiet_ = false;
    update_case();
    show_result({}, nullptr);
}

study::FaultCase FaultPanel::fault() const {
    study::FaultCase c = base_;
    const FaultType first[] = {FaultType::LLLG, FaultType::LLG_BC, FaultType::LG_A, FaultType::LL_BC};
    const int shape = shapes_->checkedId();
    if (shape != 0) c.type = static_cast<FaultType>(static_cast<int>(first[shape]) + std::max(0, phases_->currentIndex()));
    else if (c.type != FaultType::LLL) c.type = FaultType::LLLG; // the panel does not tell these two apart
    c.r_ohm = resistance_.value();
    c.x_ohm = reactance_.value();
    c.from_power_flow = pre_fault_->currentIndex() == 1;
    if (!location_) return c;
    if (location_->kind == Kind::Bus) {
        c.where = FaultLocationKind::Bus;
        c.bus_id = location_->id;
        return c;
    }
    const FaultLocationKind kinds[] = {FaultLocationKind::SlidingLine, FaultLocationKind::LineEndFrom, FaultLocationKind::LineEndTo};
    c.where = kinds[std::clamp(where_->currentIndex(), 0, 2)];
    c.line_id = location_->id;
    if (c.where == FaultLocationKind::SlidingLine) c.percent = percent_.value();
    else if (c.where != base_.where) c.percent = c.where == FaultLocationKind::LineEndFrom ? 0.0 : 100.0;
    return c;
}

void FaultPanel::show_result(const NetworkModel& net, const shortcircuit::FaultResult* r, const QString& problem) {
    table_->setVisible(r != nullptr);
    headline_->setVisible(r != nullptr);
    if (!r) {
        detail_->setText(!problem.isEmpty() ? problem : tr("Pick the fault tool, then click a bus or anywhere along a line."));
        return;
    }
    const Seq012& i = r->i_fault_012_pu;
    const Real base = units::base_current_amps(net.base_mva(), r->fault_base_kv);
    headline_->setText(tr("%1 A").arg(QLocale().toString(r->max_phase_fault_amps, 'f', 0)));
    headline_->setToolTip(tr("Largest phase current"));
    const auto ohms = [](Complex z) { return std::abs(z) > 1e5 ? QObject::tr("open") : complex_text(z); };
    detail_->setText(tr("Z1 %1 pu\nZ2 %2 pu\nZ0 %3 pu\nX/R %4")
                         .arg(ohms(r->z1_thevenin_pu), ohms(r->z2_thevenin_pu), ohms(r->z0_thevenin_pu),
                              r->xr_ratio > 900.0 ? tr("no resistance") : number(r->xr_ratio, 3)) +
                     (r->inverters_settled ? QString() : tr("\nThe inverters did not settle, so the currents are only approximate.")));

    const Seq012& v = r->v_fault_012_pu;
    const struct { QString name; Complex current, voltage; } rows[] = {
        {tr("Phase A"), r->i_fault_abc_pu.a, r->v_fault_abc_pu.a}, {tr("Phase B"), r->i_fault_abc_pu.b, r->v_fault_abc_pu.b},
        {tr("Phase C"), r->i_fault_abc_pu.c, r->v_fault_abc_pu.c}, {tr("Positive"), i.v1, v.v1},
        {tr("Negative"), i.v2, v.v2}, {tr("3 x Zero"), 3.0 * i.v0, 3.0 * v.v0},
    };
    table_->setRowCount(0);
    const auto polar = [](Complex c, Real scale, int decimals, const QString& unit) {
        const Real m = std::abs(c) * scale;
        const QString text = QString("%1 %2").arg(m, 0, 'f', decimals).arg(unit);
        return m * std::pow(10.0, decimals) < 0.5 ? text : text + QString(" ∠%1°").arg(angle_deg(c), 0, 'f', 0);
    };
    for (const auto& row : rows) {
        const int n = table_->rowCount();
        table_->insertRow(n);
        table_->setItem(n, 0, cell(row.name));
        table_->setItem(n, 1, cell(polar(row.current, base, 0, "A"), true));
        table_->setItem(n, 2, cell(polar(row.voltage, 1.0, 3, "pu"), true));
    }
    table_->setFixedHeight(table_->horizontalHeader()->sizeHint().height() + 6 * 27 + 2);
}

// ---------------------------------------------------------------------------

FaultSummary::FaultSummary(QWidget* parent)
    : QWidget(parent),
      table_(plain_table({tr("Bus"), tr("Name"), tr("kV"), tr("3LG (A)"), tr("2LG (A)"), tr("1LG (A)"), tr("LL (A)"), tr("X/R"), tr("3LG MVA")})) {
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(table_);
    table_->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    table_->setToolTip(tr("Double-click a value to show that fault on the diagram"));
    connect(table_, &QTableWidget::cellDoubleClicked, this, [this](int row, int column) {
        const FaultType types[] = {FaultType::LLLG, FaultType::LLG_BC, FaultType::LG_A, FaultType::LL_BC};
        emit chosen(table_->item(row, 0)->data(Qt::UserRole).toInt(), column >= 3 && column <= 6 ? types[column - 3] : FaultType::LLLG);
    });
}

void FaultSummary::clear() { table_->setRowCount(0); }

void FaultSummary::calculate(const NetworkModel& net) {
    QApplication::setOverrideCursor(Qt::WaitCursor);
    table_->setSortingEnabled(false);
    table_->setRowCount(0);
    for (const Bus& b : net.buses()) {
        const int row = table_->rowCount();
        table_->insertRow(row);
        auto* id = new NumberCell(b.id, 0);
        id->setData(Qt::UserRole, b.id);
        table_->setItem(row, 0, id);
        table_->setItem(row, 1, cell(QString::fromStdString(b.name)));
        table_->setItem(row, 2, new NumberCell(b.base_kv, 1));
        int column = 3;
        for (const FaultType t : {FaultType::LLLG, FaultType::LLG_BC, FaultType::LG_A, FaultType::LL_BC}) {
            const auto r = shortcircuit::ShortCircuitSolver::simulate_fault(net, shortcircuit::FaultSpec::bus_fault(b.id, t));
            table_->setItem(row, column++, new NumberCell(r.max_phase_fault_amps, 0));
            if (t == FaultType::LLLG) {
                table_->setItem(row, 7, new NumberCell(r.xr_ratio, 1));
                table_->setItem(row, 8, new NumberCell(kSqrt3 * b.base_kv * r.max_phase_fault_amps / 1000.0, 0));
            }
        }
    }
    table_->setSortingEnabled(true);
    table_->sortByColumn(0, Qt::AscendingOrder);
    QApplication::restoreOverrideCursor();
}

} // namespace vail::app
