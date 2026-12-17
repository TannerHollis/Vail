#include "panels.hpp"

#include "cases.hpp"
#include "form_kit.hpp"
#include "theme.hpp"

#include <QApplication>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSignalBlocker>
#include <QStandardItemModel>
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
    const auto open_at = [&](int bus, bool open) { if (open) add(QObject::tr("Open breaker"), bus_text(net, bus)); };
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
            for (const auto& m : net.mutuals()) {
                if (m.line1_id != l.id && m.line2_id != l.id) continue;
                const bool first = m.line1_id == l.id;
                const auto* other = find_id(net.lines(), first ? m.line2_id : m.line1_id);
                if (!other) continue;
                const QString name = QString::fromStdString(other->name);
                const Real from = first ? m.from_pct_1 : m.from_pct_2, to = first ? m.to_pct_1 : m.to_pct_2;
                add(QObject::tr("Coupled with"), from <= 0.0 && to >= 100.0 ? name : QObject::tr("%1, %2 to %3%").arg(name, number(from), number(to)));
            }
            open_at(l.bus_from, !l.breaker_from_closed[0] && !l.breaker_from_closed[1] && !l.breaker_from_closed[2]);
            open_at(l.bus_to, !l.breaker_to_closed[0] && !l.breaker_to_closed[1] && !l.breaker_to_closed[2]);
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
            open_at(x.bus_primary, !x.breaker_primary_closed);
            open_at(x.bus_secondary, !x.breaker_secondary_closed);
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
            open_at(x.bus_primary, !x.breaker_primary_closed);
            open_at(x.bus_secondary, !x.breaker_secondary_closed);
            open_at(x.bus_tertiary, !x.breaker_tertiary_closed);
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
            add(QObject::tr("At low voltage"), i.low_voltage_mode == LowVoltageMode::Cease           ? QObject::tr("Stops below %1 pu").arg(number(i.cease_below_pu))
                                               : i.low_voltage_mode == LowVoltageMode::FollowVoltage ? QObject::tr("Follows the voltage")
                                                                                                     : QObject::tr("Keeps its angle"));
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
    : QWidget(parent), form_(new QFormLayout), location_label_(titled({})), case_label_(muted()), save_(new QToolButton),
      where_(new QComboBox), percent_{new QDoubleSpinBox}, types_(new QComboBox), phases_(new QComboBox), resistance_{new QDoubleSpinBox},
      reactance_{new QDoubleSpinBox}, impedance_(new QWidget), pre_fault_(new QComboBox), result_title_(titled({})), headline_(titled({})),
      table_(plain_table({QString(), tr("Current, A"), tr("Voltage, pu")})), note_(strip()) {
    const auto plain = [](QDoubleSpinBox* box, Real low, Real high, int decimals, const QString& suffix) {
        box->setButtonSymbols(QAbstractSpinBox::NoButtons);
        box->setRange(low, high);
        box->setDecimals(decimals);
        box->setSuffix(suffix);
        box->setKeyboardTracking(false);
        box->setMinimumWidth(60);
    };
    plain(percent_.box, 0.1, 99.9, 1, " %");
    percent_.set(50.0);
    plain(resistance_.box, 0.0, 1e5, 3, tr(" Ω"));
    plain(reactance_.box, -1e5, 1e5, 3, tr(" Ω"));
    resistance_.box->setPrefix("R  ");
    reactance_.box->setPrefix("X  ");
    pre_fault_->addItems({tr("1.0 pu everywhere"), tr("The power flow")});
    types_->setObjectName("fault_type");
    types_->addItems({tr("Three-phase (3LG)"), tr("Two phases to ground (2LG)"), tr("One phase to ground (1LG)"), tr("Phase to phase (LL)"),
                      tr("One conductor open"), tr("Two conductors open")});
    for (auto* box : {types_, phases_, where_, pre_fault_}) {
        box->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        box->setMinimumContentsLength(4);
    }

    auto* clear = new QToolButton;
    clear->setIcon(themed_icon("clear"));
    clear->setToolTip(tr("Clear the fault"));
    save_->setIcon(themed_icon("save"));
    for (auto* b : {save_, clear}) b->setProperty("tool", true);
    connect(&ThemeManager::instance(), &ThemeManager::changed, this, [this, clear] {
        save_->setIcon(themed_icon("save"));
        clear->setIcon(themed_icon("clear"));
    });
    location_label_->setMinimumWidth(40);
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    QHBoxLayout* row = nullptr;
    layout->addWidget(bar(row));
    row->addWidget(location_label_, 1);
    row->addWidget(save_);
    row->addWidget(clear);
    case_label_->setContentsMargins(12, 8, 12, 0);
    layout->addWidget(case_label_);

    auto* both = new QHBoxLayout(impedance_);
    both->setContentsMargins(0, 0, 0, 0);
    both->setSpacing(6);
    both->addWidget(resistance_.box, 1);
    both->addWidget(reactance_.box, 1);
    auto* form = form_;
    form->setContentsMargins(12, 10, 12, 12);
    form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    form->setHorizontalSpacing(8);
    form->setVerticalSpacing(6);
    const auto add = [form](const QString& name, QWidget* field) { form->addRow(form_label(name, 72), field); };
    add(tr("Type"), types_);
    add(tr("Phases"), phases_);
    add(tr("Place"), where_);
    add(tr("Distance"), percent_.box);
    add(tr("Impedance"), impedance_);
    add(tr("Starts from"), pre_fault_);
    layout->addLayout(form);

    QHBoxLayout* result = nullptr;
    layout->addWidget(bar(result));
    result->addWidget(result_title_, 1);
    result->addWidget(headline_);
    result->addSpacing(4);
    table_->setSelectionMode(QAbstractItemView::NoSelection);
    table_->setFocusPolicy(Qt::NoFocus);
    table_->verticalHeader()->setDefaultSectionSize(24);
    table_->setObjectName("roomy");
    for (const int column : {1, 2}) table_->horizontalHeaderItem(column)->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
    table_->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    table_->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    layout->addWidget(table_, 1);
    layout->addWidget(note_);

    connect(types_, &QComboBox::activated, this, [this] { update_phases(); update_fields(); touched(); });
    connect(phases_, &QComboBox::currentIndexChanged, this, &FaultPanel::touched);
    connect(where_, &QComboBox::currentIndexChanged, this, [this] {
        update_fields();
        touched();
    });
    for (auto* box : {percent_.box, resistance_.box, reactance_.box}) connect(box, &QDoubleSpinBox::valueChanged, this, &FaultPanel::touched);
    connect(pre_fault_, &QComboBox::currentIndexChanged, this, &FaultPanel::touched);
    connect(clear, &QToolButton::clicked, this, &FaultPanel::clear_requested);
    connect(save_, &QToolButton::clicked, this, &FaultPanel::save_requested);
    update_phases();
    clear_location();
}

bool FaultPanel::open_phase() const { return types_->currentIndex() >= static_cast<int>(Shape::OneOpen); }

/// Open conductors need a place along a line, have no fault impedance, and always start from the power flow.
void FaultPanel::update_fields() {
    const bool line = location_ && location_->kind == Kind::Line;
    auto* choices = qobject_cast<QStandardItemModel*>(types_->model());
    for (const Shape s : {Shape::OneOpen, Shape::TwoOpen}) {
        auto* item = choices->item(static_cast<int>(s));
        item->setEnabled(!location_ || line);
        item->setToolTip(item->isEnabled() ? QString() : tr("Only along a line"));
    }
    const bool open = open_phase();
    form_->setRowVisible(where_, line && !open);
    form_->setRowVisible(percent_.box, line);
    form_->setRowVisible(impedance_, !open);
    percent_.box->setEnabled(open || where_->currentIndex() == 0);
    const QSignalBlocker quiet(pre_fault_);
    if (open == pre_fault_->isEnabled()) {
        if (open) pre_fault_before_ = pre_fault_->currentIndex();
        pre_fault_->setCurrentIndex(open ? 1 : pre_fault_before_);
        pre_fault_->setEnabled(!open);
        pre_fault_->setToolTip(open ? tr("Without a current before the fault, an open conductor changes nothing") : QString());
    }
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
    switch (static_cast<Shape>(types_->currentIndex())) {
        case Shape::ThreePhase: phases_->addItem("A-B-C"); break;
        case Shape::OneOpen:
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
    update_fields();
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
    update_fields();
    resistance_.set(saved.r_ohm);
    reactance_.set(saved.x_ohm);
    if (!open_phase()) pre_fault_->setCurrentIndex(saved.from_power_flow ? 1 : 0);
    set_location(net, saved.at(), saved.percent);
    quiet_ = true;
    if (saved.where == FaultLocationKind::LineEndFrom) where_->setCurrentIndex(1);
    else if (saved.where == FaultLocationKind::LineEndTo) where_->setCurrentIndex(2);
    else if (saved.where == FaultLocationKind::SlidingLine || saved.where == FaultLocationKind::SeriesLine) where_->setCurrentIndex(0);
    update_fields();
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
    save_->setToolTip(saved             ? tr("Update the case with these settings")
                      : pair_.isEmpty() ? tr("Save this fault as a case")
                                        : tr("Add this fault to the pair, with the equipment that is out now"));
    save_->setEnabled(location_ && (!saved || changed));
}

void FaultPanel::show_type(FaultType type) {
    const int code = static_cast<int>(type);
    Shape shape = Shape::ThreePhase;
    int phase = 0;
    if (type >= FaultType::LG_A && type <= FaultType::LG_C) { shape = Shape::OnePhaseGround; phase = code - static_cast<int>(FaultType::LG_A); }
    else if (type >= FaultType::LL_BC && type <= FaultType::LL_AB) { shape = Shape::TwoPhase; phase = code - static_cast<int>(FaultType::LL_BC); }
    else if (type >= FaultType::LLG_BC && type <= FaultType::LLG_AB) { shape = Shape::TwoPhaseGround; phase = code - static_cast<int>(FaultType::LLG_BC); }
    else if (type >= FaultType::Open2Phase_BC) { shape = Shape::TwoOpen; phase = code - static_cast<int>(FaultType::Open2Phase_BC); }
    else if (type >= FaultType::Open1Phase_A) { shape = Shape::OneOpen; phase = code - static_cast<int>(FaultType::Open1Phase_A); }
    types_->setCurrentIndex(static_cast<int>(shape));
    update_phases();
    phases_->setCurrentIndex(phase);
}

void FaultPanel::set_location(const NetworkModel& net, Ref ref, Real percent) {
    quiet_ = true;
    const bool line = ref.kind == Kind::Line;
    const bool same = location_ && *location_ == ref;
    location_ = ref;
    location_label_->setText(equipment_name(net, ref));
    location_label_->setToolTip(equipment_name(net, ref));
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
        if (open_phase()) show_type(FaultType::LLLG);
    }
    update_fields();
    quiet_ = false;
    conditions_ = conditions_text(net, fault());
    update_case();
}

void FaultPanel::clear_location() {
    location_.reset();
    base_ = blank_;
    conditions_.clear();
    location_label_->setText(tr("No fault placed"));
    location_label_->setToolTip({});
    quiet_ = true;
    where_->clear();
    update_fields();
    quiet_ = false;
    update_case();
    show_result({}, nullptr);
}

study::FaultCase FaultPanel::fault() const {
    study::FaultCase c = base_;
    const FaultType first[] = {FaultType::LLLG, FaultType::LLG_BC, FaultType::LG_A, FaultType::LL_BC, FaultType::Open1Phase_A, FaultType::Open2Phase_BC};
    const int shape = types_->currentIndex();
    if (shape != 0) c.type = static_cast<FaultType>(static_cast<int>(first[shape]) + std::max(0, phases_->currentIndex()));
    else if (c.type != FaultType::LLL) c.type = FaultType::LLLG; // the panel does not tell these two apart
    c.r_ohm = open_phase() ? 0.0 : resistance_.value();
    c.x_ohm = open_phase() ? 0.0 : reactance_.value();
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
    if (open_phase()) {
        c.where = FaultLocationKind::SeriesLine;
        c.percent = percent_.value();
        return c;
    }
    if (c.where == FaultLocationKind::SlidingLine) c.percent = percent_.value();
    else if (c.where != base_.where) c.percent = c.where == FaultLocationKind::LineEndFrom ? 0.0 : 100.0;
    return c;
}

void FaultPanel::show_result(const NetworkModel& net, const shortcircuit::FaultResult* r, const QString& problem) {
    QStringList notes;
    if (!problem.isEmpty()) notes << problem;
    else if (!r) notes << tr("Select the fault tool, then click a bus or a line.");
    const bool open = r && shortcircuit::is_open_phase(r->spec.fault_type);
    if (open) notes << tr("Voltages are on the side of the first bus. Z1, Z2, and Z0 are across the opening.");
    if (r && !r->inverters_settled) notes << tr("The inverters did not settle, so the currents are only approximate.");
    note_->setText(notes.join("<br>"));
    note_->setVisible(!notes.isEmpty());
    result_title_->setText(open ? tr("Still through the line") : tr("Fault current"));
    headline_->setText(r ? tr("%1 A").arg(QLocale().toString(r->max_phase_fault_amps, 'f', 0)) : QString("-"));
    headline_->setToolTip(tr("Largest phase current"));

    // The rows are there without a fault too, so that nothing moves when one is placed.
    table_->setRowCount(0);
    table_->clearSpans();
    const auto add = [this](const QString& name, const QString& left, const std::optional<QString>& right) {
        const int n = table_->rowCount();
        table_->insertRow(n);
        table_->setItem(n, 0, cell(name));
        table_->setItem(n, 1, cell(left, true));
        if (right) table_->setItem(n, 2, cell(*right, true));
        else table_->setSpan(n, 1, 1, 2);
    };
    const auto polar = [](Complex c, Real scale, int decimals) {
        const Real m = std::abs(c) * scale;
        const QString text = QString::number(m, 'f', decimals);
        return m * std::pow(10.0, decimals) < 0.5 ? text : text + QString(" ∠%1°").arg(angle_deg(c), 0, 'f', 0);
    };
    const shortcircuit::FaultResult none{};
    const auto& f = r ? *r : none;
    const Real base = r ? units::base_current_amps(net.base_mva(), f.fault_base_kv) : 0.0;
    const Seq012 &i = f.i_fault_012_pu, &v = f.v_fault_012_pu;
    const struct { QString name; Complex current, voltage; } rows[] = {
        {tr("Phase A"), f.i_fault_abc_pu.a, f.v_fault_abc_pu.a}, {tr("Phase B"), f.i_fault_abc_pu.b, f.v_fault_abc_pu.b},
        {tr("Phase C"), f.i_fault_abc_pu.c, f.v_fault_abc_pu.c}, {tr("Positive"), i.v1, v.v1},
        {tr("Negative"), i.v2, v.v2}, {tr("3 x Zero"), 3.0 * i.v0, 3.0 * v.v0},
    };
    for (const auto& row : rows) add(row.name, r ? polar(row.current, base, 0) : "-", r ? polar(row.voltage, 1.0, 3) : "-");
    const auto ohms = [r](Complex z) { return !r ? QString("-") : std::abs(z) > 1e5 ? tr("open") : complex_text(z) + " pu"; };
    add("Z1", ohms(f.z1_thevenin_pu), {});
    add("Z2", ohms(f.z2_thevenin_pu), {});
    add("Z0", ohms(f.z0_thevenin_pu), {});
    if (!open) add("X/R", !r ? "-" : f.xr_ratio > 900.0 ? tr("no resistance") : number(f.xr_ratio, 3), {});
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
