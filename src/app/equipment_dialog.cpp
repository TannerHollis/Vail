#include "equipment_dialog.hpp"

#include <vale/core/units.hpp>
#include <vale/edit/diagram.hpp>

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QMessageBox>
#include <QSettings>
#include <QSpinBox>
#include <QTabWidget>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

namespace vale::app {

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
    : QDialog(parent), draft_(draft), ref_(ref), is_new_(is_new), tabs_(new QTabWidget) {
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
    }
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    buttons->button(QDialogButtonBox::Ok);
    connect(buttons, &QDialogButtonBox::accepted, this, &EquipmentDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    auto* layout = new QVBoxLayout(this);
    layout->addWidget(tabs_);
    layout->addWidget(buttons);
    setMinimumWidth(440);
}

bool EquipmentDialog::edit(Study& draft, Ref& ref, bool is_new, QWidget* parent, bool damage) {
    const auto snapshot = [&draft] { return io::JsonModelIO::to_json_string(draft); };
    const std::string before = is_new ? std::string() : snapshot();
    EquipmentDialog dialog(draft, ref, is_new, parent);
    if (damage) dialog.tabs_->setCurrentIndex(dialog.tabs_->count() - 1);
    if (dialog.exec() != QDialog::Accepted) return false;
    return is_new || snapshot() != before;
}

void EquipmentDialog::accept() {
    for (const auto& f : fields_) {
        if (const QString problem = f->store(); !problem.isEmpty()) {
            QMessageBox::warning(this, windowTitle(), problem);
            return;
        }
    }
    for (const auto& s : store_) s();
    for (const auto& c : checks_) {
        if (const QString problem = c(); !problem.isEmpty()) {
            if (problem != " ") QMessageBox::warning(this, windowTitle(), problem);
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
    form->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);
    tabs_->addTab(page, title);
    return form;
}

QLineEdit* EquipmentDialog::make_edit(QFormLayout* form) { return new QLineEdit(form->parentWidget()); }

NumberField& EquipmentDialog::number(QFormLayout* form, const QString& label, Real& target, const QString& unit, Real factor) {
    auto* edit = make_edit(form);
    form->addRow(unit.isEmpty() ? label : QString("%1 (%2)").arg(label, unit), edit);
    fields_.push_back(std::make_unique<NumberField>(edit, label, target, factor));
    return *fields_.back();
}

std::pair<std::size_t, std::size_t> EquipmentDialog::impedance(
    QFormLayout* form, const QString& label, Real& r, Real& x, const QString& unit, Real factor) {
    auto* row = new QHBoxLayout;
    auto* re = make_edit(form);
    auto* xe = make_edit(form);
    row->addWidget(new QLabel("R"));
    row->addWidget(re);
    row->addWidget(new QLabel("X"));
    row->addWidget(xe);
    form->addRow(unit.isEmpty() ? label : QString("%1 (%2)").arg(label, unit), row);
    fields_.push_back(std::make_unique<NumberField>(re, label + " R", r, factor));
    fields_.push_back(std::make_unique<NumberField>(xe, label + " X", x, factor));
    return {fields_.size() - 2, fields_.size() - 1};
}

QLineEdit* EquipmentDialog::text(QFormLayout* form, const QString& label, std::string& target) {
    auto* edit = make_edit(form);
    edit->setText(QString::fromStdString(target));
    form->addRow(label, edit);
    store_.push_back([edit, &target] { target = edit->text().trimmed().toStdString(); });
    return edit;
}

QCheckBox* EquipmentDialog::check(QFormLayout* form, const QString& label, bool& target) {
    auto* box = new QCheckBox(label);
    box->setChecked(target);
    form->addRow(QString(), box);
    store_.push_back([box, &target] { target = box->isChecked(); });
    return box;
}

void EquipmentDialog::poles(QFormLayout* form, const QString& label, std::array<bool, 3>& closed) {
    auto* row = new QHBoxLayout;
    for (std::size_t i = 0; i < 3; ++i) {
        auto* box = new QCheckBox(QString(QChar('A' + static_cast<int>(i))));
        box->setChecked(closed[i]);
        row->addWidget(box);
        store_.push_back([box, &closed, i] { closed[i] = box->isChecked(); });
    }
    row->addStretch();
    form->addRow(label, row);
}

void EquipmentDialog::connection(QFormLayout* form, const QString& label, WindingConnection& target) {
    auto* box = new QComboBox;
    box->addItem(tr("Wye, grounded"), static_cast<int>(WindingConnection::WyeGrounded));
    box->addItem(tr("Wye, ungrounded"), static_cast<int>(WindingConnection::WyeUngrounded));
    box->addItem(tr("Delta, lagging 30°"), static_cast<int>(WindingConnection::DeltaLagging));
    box->addItem(tr("Delta, leading 30°"), static_cast<int>(WindingConnection::DeltaLeading));
    box->addItem(tr("Autotransformer"), static_cast<int>(WindingConnection::Auto));
    box->setCurrentIndex(box->findData(static_cast<int>(target)));
    form->addRow(label, box);
    store_.push_back([box, &target] { target = static_cast<WindingConnection>(box->currentData().toInt()); });
}

void EquipmentDialog::fixed(QFormLayout* form, const QString& label, const QString& value) {
    form->addRow(label, new QLabel(value));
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
    form->addRow(label, box);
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
    f->addRow(tr("Number"), number_edit);
    auto* name = text(f, tr("Name"), bus.name);
    name->selectAll();
    name->setFocus();
    const Real old_kv = bus.base_kv;
    number(f, tr("Nominal voltage"), bus.base_kv, "kV");

    auto* type = new QComboBox;
    type->addItem(tr("Load (PQ)"), static_cast<int>(BusType::PQ));
    type->addItem(tr("Regulated (PV)"), static_cast<int>(BusType::PV));
    type->addItem(tr("Swing (slack)"), static_cast<int>(BusType::Slack));
    if (bus.type == BusType::Isolated) type->addItem(tr("Isolated"), static_cast<int>(BusType::Isolated));
    type->setCurrentIndex(type->findData(static_cast<int>(bus.type)));
    f->addRow(tr("Type"), type);
    store_.push_back([type, &bus] { bus.type = static_cast<BusType>(type->currentData().toInt()); });

    auto* substation = new QComboBox;
    substation->addItem(tr("None"), 0);
    for (const auto& s : draft_.network.substations()) substation->addItem(QString::fromStdString(s.name), s.id);
    substation->setCurrentIndex(std::max(0, substation->findData(bus.substation_id)));
    f->addRow(tr("Substation"), substation);
    store_.push_back([substation, &bus] { bus.substation_id = substation->currentData().toInt(); });

    const auto whole = [&](const QString& label, int& target) {
        auto* edit = make_edit(f);
        edit->setText(QString::number(target));
        f->addRow(label, edit);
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
    number(v, tr("Starting voltage"), bus.v_mag_pu, "pu");
    number(v, tr("Starting angle"), bus.v_ang_deg, tr("degrees"));
    number(v, tr("Lowest acceptable voltage"), bus.v_min_pu, "pu");
    number(v, tr("Highest acceptable voltage"), bus.v_max_pu, "pu");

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
    fixed(f, tr("From bus"), bus_name(line.bus_from));
    fixed(f, tr("To bus"), bus_name(line.bus_to));
    text(f, tr("Name"), line.name);
    text(f, tr("Circuit"), line.circuit_id);
    number(f, tr("Length"), line.length_miles, tr("miles"));
    number(f, tr("Normal rating"), line.rate_a_mva, "MVA");
    number(f, tr("Emergency rating"), line.rate_b_mva, "MVA");
    number(f, tr("Short-time rating"), line.rate_c_mva, "MVA");
    check(f, tr("In service"), line.in_service);
    poles(f, tr("Breaker poles closed, from end"), line.breaker_from_closed);
    poles(f, tr("Breaker poles closed, to end"), line.breaker_to_closed);

    auto* z = add_tab(tr("Impedance"));
    auto* units = new QComboBox;
    units->setObjectName("units");
    units->addItem(tr("Per unit on %1 MVA, %2 kV").arg(draft_.network.base_mva()).arg(kv));
    units->addItem(tr("Ohms and microsiemens"));
    z->addRow(tr("Units"), units);

    const std::size_t first = fields_.size();
    impedance(z, tr("Positive sequence"), line.r1_pu, line.x1_pu, {});
    number(z, tr("Positive-sequence charging B"), line.b1_pu);
    impedance(z, tr("Zero sequence"), line.r0_pu, line.x0_pu, {});
    number(z, tr("Zero-sequence charging B"), line.b0_pu);

    const bool same = line.r1_pu == line.r2_pu && line.x1_pu == line.x2_pu && line.b1_pu == line.b2_pu;
    auto* equal = new QCheckBox(tr("Negative sequence same as positive"));
    equal->setChecked(same);
    z->addRow(QString(), equal);
    impedance(z, tr("Negative sequence"), line.r2_pu, line.x2_pu, {});
    number(z, tr("Negative-sequence charging B"), line.b2_pu);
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

    auto* d = add_tab(tr("Damage Curve"));
    auto* metal = new QComboBox;
    metal->addItem(tr("Aluminum, also with a steel core"), static_cast<int>(ConductorMetal::Aluminum));
    metal->addItem(tr("Copper"), static_cast<int>(ConductorMetal::Copper));
    metal->setCurrentIndex(metal->findData(static_cast<int>(line.conductor_metal)));
    d->addRow(tr("Conductor"), metal);
    store_.push_back([metal, &line] { line.conductor_metal = static_cast<ConductorMetal>(metal->currentData().toInt()); });
    number(d, tr("Size, without any steel"), line.conductor_kcmil, "kcmil");
    auto* bundle = new QSpinBox;
    bundle->setRange(1, 12);
    bundle->setValue(line.conductors_per_phase);
    d->addRow(tr("Conductors per phase"), bundle);
    store_.push_back([bundle, &line] { line.conductors_per_phase = bundle->value(); });
    number(d, tr("Temperature before the fault"), line.conductor_start_c, "°C");
    number(d, tr("Highest temperature allowed"), line.conductor_limit_c, "°C");
    auto* why = new QLabel(tr("Optional. With a size and both temperatures, the Coordination panel can show how long the conductor withstands a fault."));
    why->setProperty("role", "muted");
    why->setWordWrap(true);
    d->addRow(why);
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
    if (is_new_) tabs_->setCurrentIndex(1);
}

void EquipmentDialog::build_transformer2(Transformer2W& x) {
    setWindowTitle(is_new_ ? tr("Add Transformer") : tr("Transformer"));
    const Real system = draft_.network.base_mva();

    auto* f = add_tab(tr("General"));
    fixed(f, tr("Primary bus"), bus_name(x.bus_primary));
    fixed(f, tr("Secondary bus"), bus_name(x.bus_secondary));
    text(f, tr("Name"), x.name);
    text(f, tr("Circuit"), x.circuit_id);
    number(f, tr("Nameplate base"), x.mva_base, "MVA");
    const std::size_t base_field = fields_.size() - 1;
    number(f, tr("Rating"), x.rate_a_mva, "MVA");
    connection(f, tr("Primary connection"), x.conn_primary);
    connection(f, tr("Secondary connection"), x.conn_secondary);
    check(f, tr("In service"), x.in_service);

    const QString unit = tr("pu on nameplate");
    const Real k = system / x.mva_base;
    auto* z = add_tab(tr("Impedance"));
    const std::size_t first = fields_.size();
    impedance(z, tr("Positive sequence"), x.r1_pu, x.x1_pu, unit, k);
    impedance(z, tr("Zero sequence"), x.r0_pu, x.x0_pu, unit, k);
    impedance(z, tr("Primary neutral to ground"), x.rg_primary_pu, x.xg_primary_pu, unit, k);
    impedance(z, tr("Secondary neutral to ground"), x.rg_secondary_pu, x.xg_secondary_pu, unit, k);
    auto* tertiary = check(z, tr("Has a buried delta tertiary"), x.has_buried_tertiary_delta);
    impedance(z, tr("Tertiary zero sequence"), x.r0_tertiary_pu, x.x0_tertiary_pu, unit, k);
    const std::size_t admittances = fields_.size();
    number(z, tr("Magnetizing conductance"), x.g_mag_pu, unit, 1.0 / k);
    number(z, tr("Magnetizing susceptance"), x.b_mag_pu, unit, 1.0 / k);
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
    number(t, tr("Primary tap"), x.tap_primary_pu, "pu");
    number(t, tr("Secondary tap"), x.tap_secondary_pu, "pu");
    number(t, tr("Extra phase shift"), x.phase_shift_deg, tr("degrees, primary leads"));
    check(t, tr("Adjusts its tap automatically under load"), x.ultc_enabled);
    std::vector<int> all;
    for (const auto& b : draft_.network.buses()) all.push_back(b.id);
    if (x.controlled_bus == 0) x.controlled_bus = x.bus_secondary;
    bus_choice(t, tr("Controlled bus"), x.controlled_bus, all);
    number(t, tr("Target voltage"), x.v_target_pu, "pu");
    number(t, tr("Deadband"), x.v_deadband_pu, "pu");
    number(t, tr("Lowest tap"), x.tap_min_pu, "pu");
    number(t, tr("Highest tap"), x.tap_max_pu, "pu");
    number(t, tr("Tap step"), x.tap_step_pu, "pu");

    auto* d = add_tab(tr("Damage Curve"));
    number(d, tr("Self-cooled rating"), x.self_cooled_mva, "MVA");
    check(d, tr("Through faults are frequent, so mechanical damage counts"), x.frequent_faults);
    auto* why = new QLabel(tr("Optional. With a rating, the Coordination panel can show how long the transformer withstands a fault. "
                              "The curve is for liquid-immersed three-phase transformers. Above 30 MVA mechanical damage always counts, up to 0.5 MVA never."));
    why->setProperty("role", "muted");
    why->setWordWrap(true);
    d->addRow(why);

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
    if (is_new_) tabs_->setCurrentIndex(0);
}

void EquipmentDialog::build_transformer3(Transformer3W& x) {
    setWindowTitle(is_new_ ? tr("Add Three-Winding Transformer") : tr("Three-Winding Transformer"));
    auto* f = add_tab(tr("General"));
    fixed(f, tr("Primary bus"), bus_name(x.bus_primary));
    fixed(f, tr("Secondary bus"), bus_name(x.bus_secondary));
    fixed(f, tr("Tertiary bus"), bus_name(x.bus_tertiary));
    text(f, tr("Name"), x.name);
    connection(f, tr("Primary connection"), x.conn_primary);
    connection(f, tr("Secondary connection"), x.conn_secondary);
    connection(f, tr("Tertiary connection"), x.conn_tertiary);
    number(f, tr("Primary tap"), x.tap_primary_pu, "pu");
    number(f, tr("Secondary tap"), x.tap_secondary_pu, "pu");
    number(f, tr("Tertiary tap"), x.tap_tertiary_pu, "pu");
    check(f, tr("In service"), x.in_service);

    // Test reports give impedances between pairs of windings; the model stores the equivalent star.
    const QString unit = tr("pu on %1 MVA").arg(draft_.network.base_mva());
    auto* z = add_tab(tr("Impedance"));
    const auto between_windings = [&](const QString& sequence, Complex& p, Complex& s, Complex& t) {
        auto pairs = std::make_shared<std::array<Real, 6>>();
        const Complex ps = p + s, pt = p + t, st = s + t;
        *pairs = {ps.real(), ps.imag(), pt.real(), pt.imag(), st.real(), st.imag()};
        const std::size_t first = fields_.size();
        impedance(z, sequence + tr(", primary to secondary"), (*pairs)[0], (*pairs)[1], unit);
        impedance(z, sequence + tr(", primary to tertiary"), (*pairs)[2], (*pairs)[3], unit);
        impedance(z, sequence + tr(", secondary to tertiary"), (*pairs)[4], (*pairs)[5], unit);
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
    between_windings(tr("Positive"), x.z1_p_pu, x.z1_s_pu, x.z1_t_pu);
    between_windings(tr("Zero"), x.z0_p_pu, x.z0_s_pu, x.z0_t_pu);

    auto* g = add_tab(tr("Grounding"));
    const auto neutral = [&](const QString& label, Complex& zg) {
        auto parts = std::make_shared<std::array<Real, 2>>(std::array<Real, 2>{zg.real(), zg.imag()});
        impedance(g, label, (*parts)[0], (*parts)[1], unit);
        store_.push_back([parts, &zg] { zg = {(*parts)[0], (*parts)[1]}; });
    };
    neutral(tr("Primary neutral to ground"), x.zg_primary_pu);
    neutral(tr("Secondary neutral to ground"), x.zg_secondary_pu);
    neutral(tr("Tertiary neutral to ground"), x.zg_tertiary_pu);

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
    fixed(f, tr("Bus"), bus_name(g.bus_id));
    text(f, tr("Name"), g.name);
    number(f, tr("Machine base"), g.mva_base, "MVA");
    const std::size_t base_field = fields_.size() - 1;
    number(f, tr("Real power"), g.p_mw, "MW");
    number(f, tr("Reactive power"), g.q_mvar, "Mvar");
    number(f, tr("Lowest reactive power"), g.q_min_mvar, "Mvar");
    number(f, tr("Highest reactive power"), g.q_max_mvar, "Mvar");
    number(f, tr("Holds its bus at"), g.v_set_pu, "pu");
    check(f, tr("In service"), g.in_service);

    const QString unit = tr("pu on machine base");
    const Real k = system / g.mva_base;
    auto* z = add_tab(tr("Impedance"));
    const std::size_t first = fields_.size();
    impedance(z, tr("Subtransient"), g.ra_pu, g.xd_sub_pu, unit, k);
    number(z, tr("Transient reactance"), g.xd_tran_pu, unit, k);
    number(z, tr("Synchronous reactance"), g.xd_sync_pu, unit, k);
    impedance(z, tr("Negative sequence"), g.r2_pu, g.x2_pu, unit, k);
    impedance(z, tr("Zero sequence"), g.r0_pu, g.x0_pu, unit, k);
    check(z, tr("Neutral is grounded"), g.grounded);
    impedance(z, tr("Neutral to ground"), g.rn_pu, g.xn_pu, unit, k);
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
    fixed(f, tr("Bus"), bus_name(i.bus_id));
    text(f, tr("Name"), i.name);
    number(f, tr("Rating"), i.mva_rating, "MVA");
    number(f, tr("Real power"), i.p_mw, "MW");
    number(f, tr("Reactive power"), i.q_mvar, "Mvar");
    number(f, tr("Lowest reactive power"), i.q_min_mvar, "Mvar");
    number(f, tr("Highest reactive power"), i.q_max_mvar, "Mvar");
    number(f, tr("Holds its bus at"), i.v_set_pu, "pu");
    check(f, tr("In service"), i.in_service);

    auto* s = add_tab(tr("Fault response"));
    number(s, tr("Current limit"), i.i_max_pu, tr("pu of rating"));
    number(s, tr("Positive-sequence reactive gain"), i.k_v1);
    number(s, tr("Negative-sequence gain"), i.k_v2);
    check(s, tr("Injects negative-sequence current"), i.inject_negative_sequence);
    check(s, tr("Gives reactive current priority"), i.reactive_priority);

    checks_.push_back([&i]() -> QString {
        if (i.mva_rating <= 0.0) return tr("The rating must be greater than zero.");
        if (i.v_set_pu <= 0.0) return tr("The voltage it holds must be greater than zero.");
        if (i.q_min_mvar > i.q_max_mvar) return tr("The lowest reactive power is above the highest.");
        if (i.i_max_pu <= 0.0) return tr("The current limit must be greater than zero.");
        return {};
    });
}

void EquipmentDialog::build_load(Load& l) {
    setWindowTitle(is_new_ ? tr("Add Load") : tr("Load"));
    auto* f = add_tab(tr("General"));
    fixed(f, tr("Bus"), bus_name(l.bus_id));
    text(f, tr("Name"), l.name);
    number(f, tr("Real power"), l.p_mw, "MW");
    number(f, tr("Reactive power"), l.q_mvar, "Mvar");
    number(f, tr("Constant impedance"), l.zip_z_frac, "%", 0.01);
    number(f, tr("Constant current"), l.zip_i_frac, "%", 0.01);
    number(f, tr("Constant power"), l.zip_p_frac, "%", 0.01);
    check(f, tr("Include in short-circuit studies"), l.include_in_short_circuit);
    check(f, tr("Grounded wye"), l.grounded_wye);
    check(f, tr("In service"), l.in_service);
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
    fixed(f, tr("Bus"), bus_name(s.bus_id));
    text(f, tr("Name"), s.name);
    number(f, tr("Reactive power at 1.0 pu"), s.b_mvar, tr("Mvar, negative for a reactor"));
    number(f, tr("Losses at 1.0 pu"), s.g_mw, "MW");
    check(f, tr("Grounded wye"), s.grounded_wye);
    check(f, tr("In service"), s.in_service);
}

// ---------------------------------------------------------------------------

StudyDialog::StudyDialog(Real base_mva, Real frequency_hz, QWidget* parent)
    : QDialog(parent), base_(base_mva), frequency_(frequency_hz) {
    setWindowTitle(tr("System Settings"));
    auto* base = new QLineEdit;
    auto* frequency = new QLineEdit;
    base_field_ = std::make_unique<NumberField>(base, tr("System base"), base_, 1.0);
    frequency_field_ = std::make_unique<NumberField>(frequency, tr("Frequency"), frequency_, 1.0);
    auto* form = new QFormLayout;
    form->addRow(tr("System base (MVA)"), base);
    form->addRow(tr("Frequency (Hz)"), frequency);
    auto* note = new QLabel(tr("Changing the base converts every per-unit value, so the network stays the same."));
    note->setWordWrap(true);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    connect(buttons, &QDialogButtonBox::accepted, this, &StudyDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    auto* layout = new QVBoxLayout(this);
    layout->addLayout(form);
    layout->addWidget(note);
    layout->addWidget(buttons);
}

void StudyDialog::accept() {
    QString problem = base_field_->store();
    if (problem.isEmpty()) problem = frequency_field_->store();
    if (problem.isEmpty() && (base_ <= 0.0 || frequency_ <= 0.0)) problem = tr("Both values must be greater than zero.");
    if (!problem.isEmpty()) {
        QMessageBox::warning(this, windowTitle(), problem);
        return;
    }
    QDialog::accept();
}

} // namespace vale::app
