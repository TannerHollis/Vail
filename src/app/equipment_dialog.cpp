#include "equipment_dialog.hpp"

#include "form_kit.hpp"

#include <vail/core/units.hpp>
#include <vail/edit/diagram.hpp>

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QMessageBox>
#include <QPushButton>
#include <QSettings>
#include <QSpinBox>
#include <QTabBar>
#include <QTabWidget>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

namespace vail::app {

namespace {

template <class T>
T& by_id(std::vector<T>& items, int id) {
    return *std::find_if(items.begin(), items.end(), [id](const T& t) { return t.id == id; });
}

std::optional<double> parse(const QString& text) {
    bool ok = false;
    const double v = QLocale::c().toDouble(text.trimmed(), &ok);
    if (!ok || !std::isfinite(v)) return std::nullopt;
    return v;
}

constexpr int kLabels = 150; // width of the labels, the same on every page

QString quantity(const NumberField& field, const QString& unit) { return QString("%1 %2").arg(field.value(), 0, 'g', 6).arg(unit); }

} // namespace

NumberField::NumberField(QLineEdit* edit, QString name, Real& target, Real factor)
    : edit_(edit), name_(std::move(name)), target_(&target), factor_(factor), model_(target) {
    show();
}

void NumberField::show() {
    shown_ = QString::number(model_ / factor_, 'g', 8);
    edit_->setText(shown_);
    edit_->setCursorPosition(0);
}

Real NumberField::value() const {
    if (edit_->text() == shown_) return model_;
    return parse(edit_->text()).value_or(0.0) * factor_;
}

void NumberField::change_units(Real factor) {
    if (edit_->text() != shown_) {
        const auto v = parse(edit_->text());
        if (!v) { // leave unreadable text for store() to report
            factor_ = factor;
            return;
        }
        model_ = *v * factor_;
        changed_ = true;
    }
    factor_ = factor;
    show();
}

void NumberField::change_base(Real factor) {
    if (factor == factor_) return;
    if (edit_->text() == shown_) {
        model_ = model_ / factor_ * factor;
        changed_ = true;
    }
    factor_ = factor;
}

QString NumberField::store() {
    if (edit_->text() != shown_) {
        const auto v = parse(edit_->text());
        if (!v) {
            edit_->setFocus();
            edit_->selectAll();
            return QObject::tr("%1 needs a number.").arg(name_);
        }
        model_ = *v * factor_;
        shown_ = edit_->text();
        changed_ = true;
    }
    if (changed_) *target_ = model_;
    return {};
}

// ---------------------------------------------------------------------------

EquipmentDialog::EquipmentDialog(Study& draft, Ref& ref, bool is_new, QWidget* parent)
    : QDialog(parent), draft_(draft), ref_(ref), is_new_(is_new), sketch_(new EquipmentSketch), tabs_(new QTabWidget), problem_(new QLabel) {
    NetworkModel& net = draft_.network;
    switch (ref.kind) {
        case Kind::Bus: build_bus(net.bus_by_id(ref.id)); break;
        case Kind::Line: build_line(by_id(net.lines_mut(), ref.id)); break;
        case Kind::Transformer2W: build_transformer2(by_id(net.transformers_2w_mut(), ref.id)); break;
        case Kind::Transformer3W: build_transformer3(by_id(net.transformers_3w_mut(), ref.id)); break;
        case Kind::Generator: build_generator(by_id(net.generators_mut(), ref.id)); break;
        case Kind::Inverter: build_inverter(by_id(net.ibrs_mut(), ref.id)); break;
        case Kind::Load: build_load(by_id(net.loads_mut(), ref.id)); break;
        case Kind::Shunt: build_shunt(by_id(net.shunts_mut(), ref.id)); break;
        case Kind::GroundingBank: build_grounding_bank(by_id(net.grounding_banks_mut(), ref.id)); break;
    }
    tabs_->setObjectName("sheet");
    tabs_->setAttribute(Qt::WA_StyledBackground);
    tabs_->setDocumentMode(true);
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    layout->addWidget(sketch_);
    layout->addWidget(tabs_, 1);
    layout->addWidget(foot(this, problem_));
    setMinimumWidth(580);

    // Whatever is typed or chosen shows at once.
    for (auto* e : findChildren<QLineEdit*>()) connect(e, &QLineEdit::textChanged, this, &EquipmentDialog::update_sketch);
    for (auto* c : findChildren<QComboBox*>()) connect(c, &QComboBox::currentIndexChanged, this, &EquipmentDialog::update_sketch);
    for (auto* c : findChildren<QCheckBox*>()) connect(c, &QCheckBox::toggled, this, &EquipmentDialog::update_sketch);
    update_sketch();
}

void EquipmentDialog::resizeEvent(QResizeEvent* event) {
    QDialog::resizeEvent(event);
    if (!in_service_) return;
    // At the right end of the row of tabs. A corner widget of the tabs would not line up with them.
    const QSize size = in_service_->sizeHint();
    const int row = tabs_->tabBar()->sizeHint().height();
    in_service_->setGeometry(QRect(QPoint(width() - size.width() - 16, tabs_->y() + 1 + (row - size.height()) / 2), size));
    in_service_->raise();
}

void EquipmentDialog::update_sketch() {
    problem_->clear();
    EquipmentSketch::Contents c;
    c.kind = ref_.kind;
    c.in_service = !in_service_ || in_service_->isChecked();
    describe_(c);
    sketch_->set_contents(std::move(c));
}

void EquipmentDialog::show_problem(const QString& text, QWidget* field) {
    problem_->setText(text);
    if (!field) return;
    for (int i = 0; i < tabs_->count(); ++i) {
        if (tabs_->widget(i)->isAncestorOf(field)) tabs_->setCurrentIndex(i);
    }
    field->setFocus();
}

bool EquipmentDialog::edit(Study& draft, Ref& ref, bool is_new, QWidget* parent, const DialogStart& start) {
    const auto snapshot = [&draft] { return io::JsonModelIO::to_json_string(draft); };
    const std::string before = is_new ? std::string() : snapshot();
    EquipmentDialog dialog(draft, ref, is_new, parent);
    if (start.damage) dialog.tabs_->setCurrentIndex(dialog.tabs_->count() - 1);
    if (start.mutual && dialog.coupling_) dialog.tabs_->setCurrentWidget(dialog.coupling_);
    if (start.coupling) dialog.add_coupling(*start.coupling);
    if (dialog.exec() != QDialog::Accepted) return false;
    return is_new || snapshot() != before;
}

void EquipmentDialog::add_coupling(const DrawnCoupling& drawn) {
    tabs_->setCurrentWidget(coupling_);
    coupling_->add(drawn);
}

void EquipmentDialog::accept() {
    for (const auto& f : fields_) {
        if (const QString problem = f->store(); !problem.isEmpty()) {
            show_problem(problem, f->edit());
            return;
        }
    }
    for (const auto& s : store_) s();
    for (const auto& c : checks_) {
        if (const QString problem = c(); !problem.isEmpty()) {
            show_problem(problem.trimmed()); // a space means the user said no to a question
            return;
        }
    }
    QDialog::accept();
}

// ---------------------------------------------------------------------------
// Field helpers
// ---------------------------------------------------------------------------

QFormLayout* EquipmentDialog::add_tab(const QString& title) {
    auto* page = new QWidget;
    auto* form = new QFormLayout(page);
    form->setContentsMargins(16, 14, 16, 16);
    form->setHorizontalSpacing(12);
    form->setVerticalSpacing(8);
    form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    tabs_->addTab(page, title);
    return form;
}

QLineEdit* EquipmentDialog::make_edit(QFormLayout* form, const QString& unit) { return new UnitEdit(unit, form->parentWidget()); }

NumberField& EquipmentDialog::number(QFormLayout* form, const QString& label, Real& target, const QString& unit, Real factor) {
    auto* edit = make_edit(form, unit);
    form->addRow(form_label(label, kLabels), edit);
    fields_.push_back(std::make_unique<NumberField>(edit, label, target, factor));
    return *fields_.back();
}

void EquipmentDialog::columns(QFormLayout* form, const QStringList& names) {
    auto* row = new QHBoxLayout;
    row->setSpacing(8);
    for (const QString& name : names) {
        auto* l = new QLabel(name);
        l->setProperty("role", "muted");
        l->setMinimumWidth(1); // the fields decide how wide a column is
        row->addWidget(l, 1);
    }
    form->addRow(form_label({}, kLabels), row);
}

void EquipmentDialog::numbers(QFormLayout* form, const QString& label, const std::vector<Cell>& cells, const QString& called) {
    auto* row = new QHBoxLayout;
    row->setSpacing(8);
    for (const Cell& c : cells) {
        if (!c.target) {
            auto* empty = new QWidget;
            empty->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
            row->addWidget(empty, 1);
            continue;
        }
        auto* edit = make_edit(form, c.unit);
        edit->setMinimumWidth(60);
        row->addWidget(edit, 1);
        const QString name = (called.isEmpty() ? label : called) + (c.name.isEmpty() ? QString() : " " + c.name);
        fields_.push_back(std::make_unique<NumberField>(edit, name, *c.target, c.factor));
    }
    form->addRow(form_label(label, kLabels), row);
}

void EquipmentDialog::impedance(QFormLayout* form, const QString& label, Real& r, Real& x, Real factor, const QString& called) {
    numbers(form, label, {{"R", &r, {}, factor}, {"X", &x, {}, factor}}, called);
}

void EquipmentDialog::in_service(bool& target) {
    in_service_ = new QCheckBox(tr("In service"), this); // placed by resizeEvent()
    in_service_->setChecked(target);
    store_.push_back([this, &target] { target = in_service_->isChecked(); });
}

QLabel* EquipmentDialog::note(QFormLayout* form, const QString& text) {
    auto* l = new QLabel(text);
    l->setProperty("role", "muted");
    l->setWordWrap(true);
    form->addRow(l);
    return l;
}

QLineEdit* EquipmentDialog::text(QFormLayout* form, const QString& label, std::string& target) {
    auto* edit = make_edit(form);
    edit->setText(QString::fromStdString(target));
    form->addRow(form_label(label, kLabels), edit);
    store_.push_back([edit, &target] { target = edit->text().trimmed().toStdString(); });
    return edit;
}

QCheckBox* EquipmentDialog::check(QFormLayout* form, const QString& label, bool& target) {
    auto* box = new QCheckBox(label);
    box->setChecked(target);
    form->addRow(form_label({}, kLabels), box);
    store_.push_back([box, &target] { target = box->isChecked(); });
    return box;
}

QCheckBox* EquipmentDialog::breaker(QFormLayout* form, const QString& label, std::array<bool, 3>& closed) {
    auto* box = new QCheckBox(tr("Closed"));
    box->setChecked(closed[0] && closed[1] && closed[2]);
    form->addRow(form_label(label, kLabels), box);
    store_.push_back([box, &closed] { closed.fill(box->isChecked()); });
    return box;
}

QCheckBox* EquipmentDialog::breaker(QFormLayout* form, const QString& label, bool& closed) {
    auto* box = new QCheckBox(tr("Closed"));
    box->setChecked(closed);
    form->addRow(form_label(label, kLabels), box);
    store_.push_back([box, &closed] { closed = box->isChecked(); });
    return box;
}

QComboBox* EquipmentDialog::connection(QFormLayout* form, const QString& label, WindingConnection& target) {
    auto* box = new QComboBox;
    box->addItem(tr("Wye, grounded"), static_cast<int>(WindingConnection::WyeGrounded));
    box->addItem(tr("Wye, ungrounded"), static_cast<int>(WindingConnection::WyeUngrounded));
    box->addItem(tr("Delta, lagging 30°"), static_cast<int>(WindingConnection::DeltaLagging));
    box->addItem(tr("Delta, leading 30°"), static_cast<int>(WindingConnection::DeltaLeading));
    box->addItem(tr("Autotransformer"), static_cast<int>(WindingConnection::Auto));
    box->setCurrentIndex(box->findData(static_cast<int>(target)));
    form->addRow(form_label(label, kLabels), box);
    store_.push_back([box, &target] { target = static_cast<WindingConnection>(box->currentData().toInt()); });
    return box;
}

EquipmentSketch::End EquipmentDialog::end_at(int bus) const {
    const Bus& b = draft_.network.bus_by_id(bus);
    return {QString("%1 %2").arg(b.id).arg(QString::fromStdString(b.name)), b.base_kv, {}, false};
}

QString EquipmentDialog::bus_name(int id) const {
    const Bus& b = draft_.network.bus_by_id(id);
    return QString("%1 %2 (%3 kV)").arg(b.id).arg(QString::fromStdString(b.name)).arg(b.base_kv, 0, 'g', 6);
}

QComboBox* EquipmentDialog::bus_choice(QFormLayout* form, const QString& label, int& target, const std::vector<int>& offered) {
    auto* box = new QComboBox;
    for (const int id : offered) box->addItem(bus_name(id), id);
    if (target && box->findData(target) < 0 && draft_.network.bus_index(target)) box->addItem(bus_name(target), target);
    const int at = box->findData(target);
    box->setCurrentIndex(std::max(at, 0));
    form->addRow(form_label(label, kLabels), box);
    // An unset choice stays unset unless the user picks one.
    store_.push_back([box, &target, unset = at < 0, first = box->currentIndex()] {
        if (!unset || box->currentIndex() != first) target = box->currentData().toInt();
    });
    return box;
}

// ---------------------------------------------------------------------------
// One page set per kind of equipment
// ---------------------------------------------------------------------------

void EquipmentDialog::build_bus(Bus& bus) {
    setWindowTitle(is_new_ ? tr("Add Bus") : tr("Bus %1").arg(bus.id));
    auto* f = add_tab(tr("General"));
    auto* number_edit = make_edit(f);
    number_edit->setText(QString::number(bus.id));
    f->addRow(form_label(tr("Number"), kLabels), number_edit);
    auto* name = text(f, tr("Name"), bus.name);
    name->selectAll();
    name->setFocus();
    const Real old_kv = bus.base_kv;
    const NumberField& kv = number(f, tr("Nominal voltage"), bus.base_kv, "kV");

    auto* type = new QComboBox;
    type->addItem(tr("Load (PQ)"), static_cast<int>(BusType::PQ));
    type->addItem(tr("Regulated (PV)"), static_cast<int>(BusType::PV));
    type->addItem(tr("Swing (slack)"), static_cast<int>(BusType::Slack));
    if (bus.type == BusType::Isolated) type->addItem(tr("Isolated"), static_cast<int>(BusType::Isolated));
    type->setCurrentIndex(type->findData(static_cast<int>(bus.type)));
    f->addRow(form_label(tr("Type"), kLabels), type);
    store_.push_back([type, &bus] { bus.type = static_cast<BusType>(type->currentData().toInt()); });

    describe_ = [number_edit, name, &kv, type](EquipmentSketch::Contents& c) {
        c.ends = {{QString("%1 %2").arg(number_edit->text(), name->text()), kv.value()}};
        c.note = type->currentText();
    };

    form_section(f, tr("Where it belongs"));
    auto* substation = new QComboBox;
    substation->addItem(tr("None"), 0);
    for (const auto& s : draft_.network.substations()) substation->addItem(QString::fromStdString(s.name), s.id);
    substation->setCurrentIndex(std::max(0, substation->findData(bus.substation_id)));
    f->addRow(form_label(tr("Substation"), kLabels), substation);
    store_.push_back([substation, &bus] { bus.substation_id = substation->currentData().toInt(); });

    const auto whole = [&](const QString& label, int& target) {
        auto* edit = make_edit(f);
        edit->setText(QString::number(target));
        f->addRow(form_label(label, kLabels), edit);
        checks_.push_back([edit, &target, label]() -> QString {
            bool ok = false;
            const int v = edit->text().trimmed().toInt(&ok);
            if (!ok) return tr("%1 needs a whole number.").arg(label);
            target = v;
            return {};
        });
    };
    whole(tr("Area"), bus.area);
    whole(tr("Zone"), bus.zone);

    auto* v = add_tab(tr("Voltage"));
    form_section(v, tr("Where the power flow starts"));
    number(v, tr("Voltage"), bus.v_mag_pu, "pu");
    number(v, tr("Angle"), bus.v_ang_deg, "°");
    form_section(v, tr("Acceptable voltage"));
    number(v, tr("Lowest"), bus.v_min_pu, "pu");
    number(v, tr("Highest"), bus.v_max_pu, "pu");

    checks_.push_back([this, &bus]() -> QString {
        if (bus.base_kv <= 0.0) return tr("The nominal voltage must be greater than zero.");
        if (bus.v_mag_pu <= 0.0) return tr("The starting voltage must be greater than zero.");
        if (bus.v_min_pu > bus.v_max_pu) return tr("The lowest acceptable voltage is above the highest.");
        if (bus.type == BusType::Slack) {
            for (auto& other : draft_.network.buses_mut()) {
                if (other.id == bus.id || other.type != BusType::Slack) continue;
                if (QMessageBox::question(this, windowTitle(),
                        tr("%1 is the swing bus now. Make this bus the swing bus instead?").arg(bus_name(other.id))) != QMessageBox::Yes) {
                    return " ";
                }
                other.type = BusType::PV;
            }
        }
        return {};
    });
    checks_.push_back([this, &bus, old_kv]() -> QString {
        if (bus.base_kv == old_kv) return {};
        const auto joined = edit::line_connected(draft_.network, bus.id);
        if (joined.size() < 2) return {};
        if (QMessageBox::question(this, windowTitle(),
                tr("Lines join this bus to %n other bus(es), which must have the same nominal voltage.\n\n"
                   "Change them all to %1 kV? Line impedances keep their per-unit values, so their ohms will change.",
                   nullptr, static_cast<int>(joined.size()) - 1).arg(bus.base_kv)) != QMessageBox::Yes) {
            return " ";
        }
        for (const int id : joined) draft_.network.bus_by_id(id).base_kv = bus.base_kv;
        return {};
    });
    // Last, because renumbering changes what ref_ points at.
    checks_.push_back([this, number_edit, &bus]() -> QString {
        bool ok = false;
        const int id = number_edit->text().trimmed().toInt(&ok);
        if (!ok || id < 1) return tr("The bus number must be a whole number, 1 or higher.");
        if (id == bus.id) return {};
        if (!edit::renumber_bus(draft_, bus.id, id)) return tr("Bus number %1 is already in use.").arg(id);
        ref_.id = id;
        return {};
    });
}

void EquipmentDialog::build_line(TransmissionLine& line) {
    setWindowTitle(is_new_ ? tr("Add Line") : tr("Line"));
    const Real kv = draft_.network.bus_by_id(line.bus_from).base_kv;
    const Real z_base = kv * kv / draft_.network.base_mva();

    auto* f = add_tab(tr("General"));
    in_service(line.in_service);
    auto* name = text(f, tr("Name"), line.name);
    text(f, tr("Circuit"), line.circuit_id);
    const NumberField& length = number(f, tr("Length"), line.length_miles, tr("miles"));
    form_section(f, tr("Ratings"));
    columns(f, {tr("Normal"), tr("Emergency"), tr("Short-time")});
    numbers(f, tr("Rating"), {{tr("normal"), &line.rate_a_mva, "MVA"}, {tr("emergency"), &line.rate_b_mva, "MVA"}, {tr("short-time"), &line.rate_c_mva, "MVA"}});
    form_section(f, tr("Maximum load"));
    columns(f, {tr("Load"), tr("Angle up to"), tr("Voltage down to")});
    numbers(f, tr("Relays let through"), {{{}, &line.max_load_mva, "MVA"}, {tr("angle"), &line.max_load_angle_deg, "°"}, {tr("voltage"), &line.max_load_v_pu, "pu"}}, tr("Maximum load"));
    checks_.push_back([&line]() -> QString {
        if (line.max_load_mva < 0.0) return tr("The maximum load cannot be negative.");
        if (line.max_load_angle_deg < 0.0 || line.max_load_angle_deg > 89.0) return tr("The angle of the maximum load must be between 0 and 89 degrees.");
        return line.max_load_v_pu > 0.0 ? QString() : tr("The voltage at the maximum load must be above 0.");
    });
    form_section(f, tr("Breakers"));
    const EquipmentSketch::End from = end_at(line.bus_from);
    const EquipmentSketch::End to = end_at(line.bus_to);
    auto* from_closed = breaker(f, tr("At %1").arg(from.bus), line.breaker_from_closed);
    auto* to_closed = breaker(f, tr("At %1").arg(to.bus), line.breaker_to_closed);
    describe_ = [=, &length](EquipmentSketch::Contents& c) {
        c.name = name->text();
        if (length.value() > 0.0) c.note = quantity(length, tr("miles"));
        c.ends = {from, to};
        c.ends[0].breaker_open = !from_closed->isChecked();
        c.ends[1].breaker_open = !to_closed->isChecked();
    };

    auto* z = add_tab(tr("Impedance"));
    auto* units = new QComboBox;
    units->setObjectName("units");
    units->addItem(tr("Per unit on %1 MVA, %2 kV").arg(draft_.network.base_mva()).arg(kv));
    units->addItem(tr("Ohms and microsiemens"));
    z->addRow(form_label(tr("Units"), kLabels), units);
    form_section(z, tr("Sequence impedances"));
    columns(z, {"R", "X", tr("B, charging")});

    const std::size_t first = fields_.size();
    const auto sequence = [&](const QString& label, Real& r, Real& x, Real& b) { numbers(z, label, {{"R", &r}, {"X", &x}, {"B", &b}}); };
    sequence(tr("Positive sequence"), line.r1_pu, line.x1_pu, line.b1_pu);
    sequence(tr("Zero sequence"), line.r0_pu, line.x0_pu, line.b0_pu);

    const bool same = line.r1_pu == line.r2_pu && line.x1_pu == line.x2_pu && line.b1_pu == line.b2_pu;
    auto* equal = new QCheckBox(tr("Negative sequence same as positive"));
    equal->setChecked(same);
    sequence(tr("Negative sequence"), line.r2_pu, line.x2_pu, line.b2_pu);
    z->addRow(form_label({}, kLabels), equal);
    const auto enable_negative = [this, equal, first] {
        for (std::size_t i = first + 6; i < first + 9; ++i) fields_[i]->edit()->setEnabled(!equal->isChecked());
    };
    connect(equal, &QCheckBox::toggled, this, enable_negative);
    enable_negative();
    store_.push_back([equal, &line] {
        if (!equal->isChecked()) return;
        line.r2_pu = line.r1_pu;
        line.x2_pu = line.x1_pu;
        line.b2_pu = line.b1_pu;
    });
    check(z, tr("Apply long-line correction"), line.use_long_line_correction);

    const auto apply_units = [this, first, z_base](int choice) {
        for (std::size_t i = first; i < first + 9; ++i) {
            const bool charging = (i - first) % 3 == 2;
            fields_[i]->change_units(choice == 0 ? 1.0 : (charging ? 1e-6 * z_base : 1.0 / z_base));
        }
        QSettings().setValue("line_units", choice);
    };
    connect(units, &QComboBox::currentIndexChanged, this, apply_units);
    units->setCurrentIndex(QSettings().value("line_units", 0).toInt() == 1 ? 1 : 0);

    coupling_ = new CouplingEditor(draft_.network, line.id, [&length] { return length.value(); });
    tabs_->addTab(coupling_, tr("Mutual Coupling"));

    auto* d = add_tab(tr("Damage Curve"));
    auto* metal = new QComboBox;
    metal->addItem(tr("Aluminum, also with a steel core"), static_cast<int>(ConductorMetal::Aluminum));
    metal->addItem(tr("Copper"), static_cast<int>(ConductorMetal::Copper));
    metal->setCurrentIndex(metal->findData(static_cast<int>(line.conductor_metal)));
    form_section(d, tr("Conductor"));
    d->addRow(form_label(tr("Metal"), kLabels), metal);
    store_.push_back([metal, &line] { line.conductor_metal = static_cast<ConductorMetal>(metal->currentData().toInt()); });
    number(d, tr("Size, without steel"), line.conductor_kcmil, "kcmil");
    auto* bundle = new QSpinBox;
    bundle->setRange(1, 12);
    bundle->setButtonSymbols(QAbstractSpinBox::NoButtons);
    bundle->setValue(line.conductors_per_phase);
    d->addRow(form_label(tr("Conductors per phase"), kLabels), bundle);
    store_.push_back([bundle, &line] { line.conductors_per_phase = bundle->value(); });
    form_section(d, tr("Temperature"));
    number(d, tr("Before the fault"), line.conductor_start_c, "°C");
    number(d, tr("Highest allowed"), line.conductor_limit_c, "°C");
    note(d, tr("Optional. With a size and both temperatures, the coordination window can show how long the conductor withstands a fault."));
    checks_.push_back([&line]() -> QString {
        if (line.conductor_kcmil < 0.0) return tr("The conductor size cannot be negative.");
        if (line.conductor_kcmil > 0.0 && line.conductor_limit_c <= line.conductor_start_c) {
            return tr("The highest temperature allowed must be above the one before the fault.");
        }
        return {};
    });

    checks_.push_back([this, &line]() -> QString {
        if (line.x1_pu == 0.0) return tr("Enter the positive-sequence reactance.");
        if (line.in_service && line.x0_pu == 0.0) return tr("Enter the zero-sequence reactance. Ground faults depend on it.");
        if (line.length_miles < 0.0) return tr("The length cannot be negative.");
        return {};
    });
    checks_.push_back([this]() -> QString {
        const QString wrong = coupling_->problem(draft_.network);
        if (wrong.isEmpty()) coupling_->store(draft_.network);
        else tabs_->setCurrentWidget(coupling_);
        return wrong;
    });
    if (is_new_) tabs_->setCurrentIndex(1);
}

void EquipmentDialog::build_transformer2(Transformer2W& x) {
    setWindowTitle(is_new_ ? tr("Add Transformer") : tr("Transformer"));
    const Real system = draft_.network.base_mva();

    auto* f = add_tab(tr("General"));
    in_service(x.in_service);
    auto* name = text(f, tr("Name"), x.name);
    text(f, tr("Circuit"), x.circuit_id);
    form_section(f, tr("Nameplate"));
    const NumberField& nameplate = number(f, tr("Nameplate base"), x.mva_base, "MVA");
    const std::size_t base_field = fields_.size() - 1;
    number(f, tr("Rating"), x.rate_a_mva, "MVA");
    form_section(f, tr("Connections"));
    auto* primary = connection(f, tr("Primary"), x.conn_primary);
    auto* secondary = connection(f, tr("Secondary"), x.conn_secondary);
    form_section(f, tr("Breakers"));
    auto* primary_closed = breaker(f, tr("At %1").arg(end_at(x.bus_primary).bus), x.breaker_primary_closed);
    auto* secondary_closed = breaker(f, tr("At %1").arg(end_at(x.bus_secondary).bus), x.breaker_secondary_closed);
    describe_ = [=, this, &x, &nameplate](EquipmentSketch::Contents& c) {
        c.name = name->text();
        c.note = quantity(nameplate, "MVA");
        c.ends = {end_at(x.bus_primary), end_at(x.bus_secondary)};
        c.ends[0].note = primary->currentText();
        c.ends[0].winding = static_cast<WindingConnection>(primary->currentData().toInt());
        c.ends[1].note = secondary->currentText();
        c.ends[1].winding = static_cast<WindingConnection>(secondary->currentData().toInt());
        c.ends[0].breaker_open = !primary_closed->isChecked();
        c.ends[1].breaker_open = !secondary_closed->isChecked();
    };

    const Real k = system / x.mva_base;
    auto* z = add_tab(tr("Impedance"));
    const std::size_t first = fields_.size();
    form_section(z, tr("Windings, per unit on the nameplate base"));
    columns(z, {"R", "X"});
    impedance(z, tr("Positive sequence"), x.r1_pu, x.x1_pu, k);
    impedance(z, tr("Zero sequence"), x.r0_pu, x.x0_pu, k);
    form_section(z, tr("Neutral to ground"));
    impedance(z, tr("Primary"), x.rg_primary_pu, x.xg_primary_pu, k, tr("Primary neutral"));
    impedance(z, tr("Secondary"), x.rg_secondary_pu, x.xg_secondary_pu, k, tr("Secondary neutral"));
    const std::size_t other = fields_.size() - 2;
    auto* one = note(z, tr("The windings of an autotransformer share one neutral. Enter it for the primary."));
    const auto share = [this, &x, primary, secondary, one, other] {
        const bool both = primary->currentText() == secondary->currentText() && primary->currentData().toInt() == static_cast<int>(WindingConnection::Auto);
        one->setVisible(both);
        // What an older file has there still counts if the primary's is empty.
        const bool used = x.rg_secondary_pu != 0.0 || x.xg_secondary_pu != 0.0;
        for (const std::size_t i : {other, other + 1}) fields_[i]->edit()->setEnabled(!both || used);
    };
    for (auto* c : {primary, secondary}) connect(c, &QComboBox::currentIndexChanged, this, share);
    share();
    form_section(z, tr("Buried delta tertiary"));
    auto* tertiary = check(z, tr("Has one"), x.has_buried_tertiary_delta);
    impedance(z, tr("Zero sequence"), x.r0_tertiary_pu, x.x0_tertiary_pu, k, tr("Tertiary zero sequence"));
    const std::size_t admittances = fields_.size();
    form_section(z, tr("Magnetizing branch"));
    columns(z, {"G", "B"});
    numbers(z, tr("Admittance"), {{"G", &x.g_mag_pu, {}, 1.0 / k}, {"B", &x.b_mag_pu, {}, 1.0 / k}}, tr("Magnetizing"));
    const auto enable_tertiary = [this, tertiary, admittances] {
        fields_[admittances - 2]->edit()->setEnabled(tertiary->isChecked());
        fields_[admittances - 1]->edit()->setEnabled(tertiary->isChecked());
    };
    connect(tertiary, &QCheckBox::toggled, this, enable_tertiary);
    enable_tertiary();
    // Nameplate per-unit values belong to the nameplate base, so they are reinterpreted when it changes.
    connect(fields_[base_field]->edit(), &QLineEdit::textChanged, this, [=, this] {
        const Real mva = fields_[base_field]->value();
        if (mva <= 0.0) return;
        for (std::size_t i = first; i < admittances; ++i) fields_[i]->change_base(system / mva);
        for (std::size_t i = admittances; i < admittances + 2; ++i) fields_[i]->change_base(mva / system);
    });

    auto* t = add_tab(tr("Taps"));
    form_section(t, tr("Fixed"));
    number(t, tr("Primary tap"), x.tap_primary_pu, "pu");
    number(t, tr("Secondary tap"), x.tap_secondary_pu, "pu");
    number(t, tr("Extra phase shift"), x.phase_shift_deg, tr("°, primary leads"));
    note(t, tr("Added to the shift that the winding connections cause."));
    form_section(t, tr("Under load"));
    auto* automatic = check(t, tr("Adjusts its tap automatically"), x.ultc_enabled);
    std::vector<int> all;
    for (const auto& b : draft_.network.buses()) all.push_back(b.id);
    if (x.controlled_bus == 0) x.controlled_bus = x.bus_secondary;
    auto* controlled = bus_choice(t, tr("Controlled bus"), x.controlled_bus, all);
    const std::size_t regulation = fields_.size();
    number(t, tr("Target voltage"), x.v_target_pu, "pu");
    number(t, tr("Deadband"), x.v_deadband_pu, "pu");
    columns(t, {tr("Lowest"), tr("Highest"), tr("Step")});
    numbers(t, tr("Tap range"), {{tr("lowest"), &x.tap_min_pu, "pu"}, {tr("highest"), &x.tap_max_pu, "pu"}, {tr("step"), &x.tap_step_pu, "pu"}});
    const auto enable_regulation = [this, automatic, controlled, regulation] {
        controlled->setEnabled(automatic->isChecked());
        for (std::size_t i = regulation; i < regulation + 5; ++i) fields_[i]->edit()->setEnabled(automatic->isChecked());
    };
    connect(automatic, &QCheckBox::toggled, this, enable_regulation);
    enable_regulation();

    auto* d = add_tab(tr("Damage Curve"));
    number(d, tr("Self-cooled rating"), x.self_cooled_mva, "MVA");
    check(d, tr("Through faults are frequent, so mechanical\ndamage counts"), x.frequent_faults);
    note(d, tr("Optional. With a rating, the coordination window can show how long the transformer withstands a fault. "
                              "The curve is for liquid-immersed three-phase transformers. Above 30 MVA mechanical damage always counts, up to 0.5 MVA never."));

    checks_.push_back([&x]() -> QString {
        if (x.self_cooled_mva < 0.0) return tr("The self-cooled rating cannot be negative.");
        if (x.mva_base <= 0.0) return tr("The nameplate base must be greater than zero.");
        if (x.x1_pu == 0.0) return tr("Enter the positive-sequence reactance.");
        if (x.x0_pu == 0.0) return tr("Enter the zero-sequence reactance. Ground faults depend on it.");
        if (x.tap_primary_pu <= 0.0 || x.tap_secondary_pu <= 0.0) return tr("Taps must be greater than zero.");
        if (x.ultc_enabled && (x.tap_step_pu <= 0.0 || x.tap_min_pu > x.tap_max_pu)) {
            return tr("Check the automatic tap range and step.");
        }
        return {};
    });
}

void EquipmentDialog::build_transformer3(Transformer3W& x) {
    setWindowTitle(is_new_ ? tr("Add Three-Winding Transformer") : tr("Three-Winding Transformer"));
    auto* f = add_tab(tr("General"));
    in_service(x.in_service);
    auto* name = text(f, tr("Name"), x.name);
    form_section(f, tr("Connections"));
    auto* primary = connection(f, tr("Primary"), x.conn_primary);
    auto* secondary = connection(f, tr("Secondary"), x.conn_secondary);
    auto* tertiary = connection(f, tr("Tertiary"), x.conn_tertiary);
    form_section(f, tr("Taps"));
    columns(f, {tr("Primary"), tr("Secondary"), tr("Tertiary")});
    numbers(f, tr("Tap"), {{tr("primary"), &x.tap_primary_pu, "pu"}, {tr("secondary"), &x.tap_secondary_pu, "pu"}, {tr("tertiary"), &x.tap_tertiary_pu, "pu"}});
    form_section(f, tr("Breakers"));
    auto* primary_closed = breaker(f, tr("At %1").arg(end_at(x.bus_primary).bus), x.breaker_primary_closed);
    auto* secondary_closed = breaker(f, tr("At %1").arg(end_at(x.bus_secondary).bus), x.breaker_secondary_closed);
    auto* tertiary_closed = breaker(f, tr("At %1").arg(end_at(x.bus_tertiary).bus), x.breaker_tertiary_closed);
    describe_ = [=, this, &x](EquipmentSketch::Contents& c) {
        c.name = name->text();
        c.ends = {end_at(x.bus_primary), end_at(x.bus_secondary), end_at(x.bus_tertiary)};
        c.ends[0].breaker_open = !primary_closed->isChecked();
        c.ends[1].breaker_open = !secondary_closed->isChecked();
        c.ends[2].breaker_open = !tertiary_closed->isChecked();
        c.ends[0].note = primary->currentText();
        c.ends[0].winding = static_cast<WindingConnection>(primary->currentData().toInt());
        c.ends[1].note = secondary->currentText();
        c.ends[1].winding = static_cast<WindingConnection>(secondary->currentData().toInt());
        c.ends[2].note = tertiary->currentText();
        c.ends[2].winding = static_cast<WindingConnection>(tertiary->currentData().toInt());
    };

    // Test reports give impedances between pairs of windings; the model stores the equivalent star.
    const QString unit = tr("per unit on %1 MVA").arg(draft_.network.base_mva());
    auto* z = add_tab(tr("Impedance"));
    const auto between_windings = [&](const QString& sequence, Complex& p, Complex& s, Complex& t) {
        auto pairs = std::make_shared<std::array<Real, 6>>();
        const Complex ps = p + s, pt = p + t, st = s + t;
        *pairs = {ps.real(), ps.imag(), pt.real(), pt.imag(), st.real(), st.imag()};
        const std::size_t first = fields_.size();
        form_section(z, tr("%1, %2").arg(sequence, unit));
        columns(z, {"R", "X"});
        impedance(z, tr("Primary to secondary"), (*pairs)[0], (*pairs)[1], 1.0, sequence + tr(", primary to secondary"));
        impedance(z, tr("Primary to tertiary"), (*pairs)[2], (*pairs)[3], 1.0, sequence + tr(", primary to tertiary"));
        impedance(z, tr("Secondary to tertiary"), (*pairs)[4], (*pairs)[5], 1.0, sequence + tr(", secondary to tertiary"));
        store_.push_back([this, first, pairs, &p, &s, &t] {
            bool changed = false;
            for (std::size_t i = first; i < first + 6; ++i) changed = changed || fields_[i]->changed();
            if (!changed) return;
            const auto& v = *pairs;
            const Complex a{v[0], v[1]}, b{v[2], v[3]}, c{v[4], v[5]};
            p = 0.5 * (a + b - c);
            s = 0.5 * (a + c - b);
            t = 0.5 * (b + c - a);
        });
        checks_.push_back([pairs]() -> QString {
            const auto& v = *pairs;
            if (v[1] == 0.0 || v[3] == 0.0 || v[5] == 0.0) return tr("Enter the reactance between every pair of windings.");
            return {};
        });
    };
    between_windings(tr("Positive sequence"), x.z1_p_pu, x.z1_s_pu, x.z1_t_pu);
    between_windings(tr("Zero sequence"), x.z0_p_pu, x.z0_s_pu, x.z0_t_pu);

    auto* g = add_tab(tr("Grounding"));
    form_section(g, tr("Neutral to ground, %1").arg(unit));
    columns(g, {"R", "X"});
    const auto neutral = [&](const QString& label, Complex& zg) {
        auto parts = std::make_shared<std::array<Real, 2>>(std::array<Real, 2>{zg.real(), zg.imag()});
        impedance(g, label, (*parts)[0], (*parts)[1], 1.0, tr("%1 neutral").arg(label));
        store_.push_back([parts, &zg] { zg = {(*parts)[0], (*parts)[1]}; });
    };
    neutral(tr("Primary"), x.zg_primary_pu);
    neutral(tr("Secondary"), x.zg_secondary_pu);
    neutral(tr("Tertiary"), x.zg_tertiary_pu);
    note(g, tr("The windings of an autotransformer share one neutral. Enter it for the primary."));

    checks_.push_back([&x]() -> QString {
        if (x.tap_primary_pu <= 0.0 || x.tap_secondary_pu <= 0.0 || x.tap_tertiary_pu <= 0.0) {
            return tr("Taps must be greater than zero.");
        }
        return {};
    });
}

void EquipmentDialog::build_generator(Generator& g) {
    setWindowTitle(is_new_ ? tr("Add Generator") : tr("Generator"));
    const Real system = draft_.network.base_mva();

    auto* f = add_tab(tr("General"));
    in_service(g.in_service);
    auto* name = text(f, tr("Name"), g.name);
    const NumberField& machine = number(f, tr("Machine base"), g.mva_base, "MVA");
    const std::size_t base_field = fields_.size() - 1;
    form_section(f, tr("Output"));
    const NumberField& power = number(f, tr("Real power"), g.p_mw, "MW");
    number(f, tr("Reactive power"), g.q_mvar, "Mvar");
    form_section(f, tr("Voltage control"));
    number(f, tr("Holds its bus at"), g.v_set_pu, "pu");
    columns(f, {tr("Lowest"), tr("Highest")});
    numbers(f, tr("Reactive power limits"), {{tr("lowest"), &g.q_min_mvar, "Mvar"}, {tr("highest"), &g.q_max_mvar, "Mvar"}});
    describe_ = [=, this, &g, &machine, &power](EquipmentSketch::Contents& c) {
        c.name = name->text();
        c.note = tr("%1, %2 base").arg(quantity(power, "MW"), quantity(machine, "MVA"));
        c.ends = {end_at(g.bus_id)};
    };

    const Real k = system / g.mva_base;
    auto* z = add_tab(tr("Impedance"));
    const std::size_t first = fields_.size();
    form_section(z, tr("Positive sequence, per unit on the machine base"));
    columns(z, {"R", "X"});
    impedance(z, tr("Subtransient"), g.ra_pu, g.xd_sub_pu, k);
    numbers(z, tr("Transient"), {{}, {"X", &g.xd_tran_pu, {}, k}});
    numbers(z, tr("Synchronous"), {{}, {"X", &g.xd_sync_pu, {}, k}});
    form_section(z, tr("Other sequences"));
    impedance(z, tr("Negative sequence"), g.r2_pu, g.x2_pu, k);
    impedance(z, tr("Zero sequence"), g.r0_pu, g.x0_pu, k);
    form_section(z, tr("Neutral"));
    check(z, tr("Neutral is grounded"), g.grounded);
    impedance(z, tr("Neutral to ground"), g.rn_pu, g.xn_pu, k);
    const std::size_t end = fields_.size();
    connect(fields_[base_field]->edit(), &QLineEdit::textChanged, this, [=, this] {
        const Real mva = fields_[base_field]->value();
        if (mva <= 0.0) return;
        for (std::size_t i = first; i < end; ++i) fields_[i]->change_base(system / mva);
    });

    checks_.push_back([&g]() -> QString {
        if (g.mva_base <= 0.0) return tr("The machine base must be greater than zero.");
        if (g.v_set_pu <= 0.0) return tr("The voltage it holds must be greater than zero.");
        if (g.q_min_mvar > g.q_max_mvar) return tr("The lowest reactive power is above the highest.");
        if (g.xd_sub_pu <= 0.0) return tr("Enter the subtransient reactance. Fault currents depend on it.");
        if (g.x2_pu <= 0.0) return tr("Enter the negative-sequence reactance.");
        if (g.grounded && g.x0_pu <= 0.0) return tr("Enter the zero-sequence reactance, or clear \"Neutral is grounded\".");
        return {};
    });
}

void EquipmentDialog::build_inverter(InverterBasedResource& i) {
    setWindowTitle(is_new_ ? tr("Add Inverter") : tr("Inverter"));
    auto* f = add_tab(tr("General"));
    in_service(i.in_service);
    auto* name = text(f, tr("Name"), i.name);
    const NumberField& rating = number(f, tr("Rating"), i.mva_rating, "MVA");
    form_section(f, tr("Output"));
    const NumberField& power = number(f, tr("Real power"), i.p_mw, "MW");
    number(f, tr("Reactive power"), i.q_mvar, "Mvar");
    form_section(f, tr("Voltage control"));
    number(f, tr("Holds its bus at"), i.v_set_pu, "pu");
    columns(f, {tr("Lowest"), tr("Highest")});
    numbers(f, tr("Reactive power limits"), {{tr("lowest"), &i.q_min_mvar, "Mvar"}, {tr("highest"), &i.q_max_mvar, "Mvar"}});
    describe_ = [=, this, &i, &rating, &power](EquipmentSketch::Contents& c) {
        c.name = name->text();
        c.note = tr("%1, rated %2").arg(quantity(power, "MW"), quantity(rating, "MVA"));
        c.ends = {end_at(i.bus_id)};
    };

    auto* s = add_tab(tr("Fault Response"));
    number(s, tr("Current limit"), i.i_max_pu, tr("pu of rating"));
    check(s, tr("Gives reactive current priority"), i.reactive_priority);
    form_section(s, tr("Support for the voltage"));
    number(s, tr("Positive-sequence gain"), i.k_v1);
    number(s, tr("Negative-sequence gain"), i.k_v2);
    check(s, tr("Injects negative-sequence current"), i.inject_negative_sequence);
    form_section(s, tr("When its voltage nearly disappears"));
    auto* low = new QComboBox;
    low->setObjectName("low_voltage_mode");
    low->addItem(tr("Keeps the angle of before the fault"), static_cast<int>(LowVoltageMode::HoldAngle));
    low->addItem(tr("Follows the voltage that is left"), static_cast<int>(LowVoltageMode::FollowVoltage));
    low->addItem(tr("Stops its current"), static_cast<int>(LowVoltageMode::Cease));
    low->setCurrentIndex(low->findData(static_cast<int>(i.low_voltage_mode)));
    s->addRow(form_label(tr("The inverter"), kLabels), low);
    store_.push_back([low, &i] { i.low_voltage_mode = static_cast<LowVoltageMode>(low->currentData().toInt()); });
    const std::size_t stops = fields_.size();
    number(s, tr("Stops below"), i.cease_below_pu, "pu");
    const auto enable_stops = [this, low, stops] { fields_[stops]->edit()->setEnabled(low->currentData().toInt() == static_cast<int>(LowVoltageMode::Cease)); };
    connect(low, &QComboBox::currentIndexChanged, this, enable_stops);
    enable_stops();

    checks_.push_back([&i]() -> QString {
        if (i.mva_rating <= 0.0) return tr("The rating must be greater than zero.");
        if (i.v_set_pu <= 0.0) return tr("The voltage it holds must be greater than zero.");
        if (i.q_min_mvar > i.q_max_mvar) return tr("The lowest reactive power is above the highest.");
        if (i.i_max_pu <= 0.0) return tr("The current limit must be greater than zero.");
        if (i.cease_below_pu < 0.0) return tr("The voltage at which it stops cannot be negative.");
        return {};
    });
}

void EquipmentDialog::build_load(Load& l) {
    setWindowTitle(is_new_ ? tr("Add Load") : tr("Load"));
    auto* f = add_tab(tr("General"));
    in_service(l.in_service);
    auto* name = text(f, tr("Name"), l.name);
    const NumberField& power = number(f, tr("Real power"), l.p_mw, "MW");
    const NumberField& reactive = number(f, tr("Reactive power"), l.q_mvar, "Mvar");
    form_section(f, tr("How it follows the voltage"));
    columns(f, {tr("Impedance"), tr("Current"), tr("Power")});
    numbers(f, tr("Constant"), {{tr("impedance"), &l.zip_z_frac, "%", 0.01}, {tr("current"), &l.zip_i_frac, "%", 0.01}, {tr("power"), &l.zip_p_frac, "%", 0.01}});
    form_section(f, tr("In fault studies"));
    check(f, tr("Include in short-circuit studies"), l.include_in_short_circuit);
    check(f, tr("Grounded wye"), l.grounded_wye);
    describe_ = [=, this, &l, &power, &reactive](EquipmentSketch::Contents& c) {
        c.name = name->text();
        c.note = quantity(power, "MW") + ", " + quantity(reactive, "Mvar");
        c.ends = {end_at(l.bus_id)};
    };
    checks_.push_back([&l]() -> QString {
        if (std::abs(l.zip_z_frac + l.zip_i_frac + l.zip_p_frac - 1.0) > 1e-6) {
            return tr("Constant impedance, current and power must add up to 100%.");
        }
        return {};
    });
}

void EquipmentDialog::build_shunt(Shunt& s) {
    setWindowTitle(is_new_ ? tr("Add Shunt") : tr("Shunt"));
    auto* f = add_tab(tr("General"));
    in_service(s.in_service);
    auto* name = text(f, tr("Name"), s.name);
    form_section(f, tr("At 1.0 pu voltage"));
    const NumberField& reactive = number(f, tr("Reactive power"), s.b_mvar, "Mvar");
    number(f, tr("Losses"), s.g_mw, "MW");
    note(f, tr("A capacitor is positive, a reactor negative."));
    form_section(f, tr("Connection"));
    check(f, tr("Grounded wye"), s.grounded_wye);
    describe_ = [=, this, &s, &reactive](EquipmentSketch::Contents& c) {
        c.name = name->text();
        c.note = quantity(reactive, "Mvar") + (reactive.value() < 0.0 ? tr(", reactor") : tr(", capacitor"));
        c.reactor = reactive.value() < 0.0;
        c.ends = {end_at(s.bus_id)};
    };
}

void EquipmentDialog::build_grounding_bank(GroundingBank& g) {
    setWindowTitle(is_new_ ? tr("Add Grounding Bank") : tr("Grounding Bank"));
    auto* f = add_tab(tr("General"));
    in_service(g.in_service);
    auto* name = text(f, tr("Name"), g.name);
    const Real kv = draft_.network.bus_by_id(g.bus_id).base_kv;
    const Real per_ohm = kv > 0.0 ? draft_.network.base_mva() / (kv * kv) : 1.0;
    form_section(f, tr("Zero sequence, ohms per phase"));
    columns(f, {"R", "X"});
    impedance(f, tr("Bank"), g.r0_pu, g.x0_pu, per_ohm);
    form_section(f, tr("Neutral to ground, ohms"));
    impedance(f, tr("Neutral"), g.rn_pu, g.xn_pu, per_ohm);
    note(f, tr("A zigzag or other grounding transformer. It gives ground fault current a way back, and carries nothing else."));
    describe_ = [=, this, &g](EquipmentSketch::Contents& c) {
        c.name = name->text();
        c.note = tr("Grounding bank");
        c.ends = {end_at(g.bus_id)};
    };
    checks_.push_back([&g]() -> QString {
        if (g.x0_pu == 0.0) return tr("Enter the zero-sequence reactance. Ground faults depend on it.");
        return {};
    });
}

// ---------------------------------------------------------------------------

StudyDialog::StudyDialog(Real base_mva, Real frequency_hz, QWidget* parent)
    : QDialog(parent), base_(base_mva), frequency_(frequency_hz) {
    setWindowTitle(tr("System Settings"));
    auto* base = new UnitEdit("MVA");
    auto* frequency = new UnitEdit("Hz");
    base_field_ = std::make_unique<NumberField>(base, tr("System base"), base_, 1.0);
    frequency_field_ = std::make_unique<NumberField>(frequency, tr("Frequency"), frequency_, 1.0);
    auto* form = new QFormLayout;
    form->setContentsMargins(16, 16, 16, 16);
    form->setHorizontalSpacing(12);
    form->setVerticalSpacing(8);
    form->addRow(form_label(tr("System base")), base);
    form->addRow(form_label(tr("Frequency")), frequency);
    auto* why = new QLabel(tr("Changing the base converts every per-unit value, so the network stays the same."));
    why->setProperty("role", "muted");
    why->setWordWrap(true);
    form->addRow(why);
    problem_ = new QLabel;
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    layout->addLayout(form);
    layout->addWidget(foot(this, problem_));
    setMinimumWidth(380);
}

void StudyDialog::accept() {
    QString problem = base_field_->store();
    if (problem.isEmpty()) problem = frequency_field_->store();
    if (problem.isEmpty() && (base_ <= 0.0 || frequency_ <= 0.0)) problem = tr("Both values must be greater than zero.");
    if (!problem.isEmpty()) {
        problem_->setText(problem);
        return;
    }
    QDialog::accept();
}

} // namespace vail::app
