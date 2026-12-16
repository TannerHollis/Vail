#include "case_dialogs.hpp"

#include "cases.hpp"
#include "form_kit.hpp"
#include "panels.hpp"

#include <vale/study/pairs.hpp>
#include <vale/study/run.hpp>

#include <QCheckBox>
#include <QComboBox>
#include <QHeaderView>
#include <QListWidget>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QTableWidget>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

namespace vale::app {

using study::Setting;

namespace {

constexpr int kSet = Qt::UserRole + 1;   // whether the case has a value of its own
constexpr int kValue = Qt::UserRole + 2; // that value
constexpr int kBase = Qt::UserRole + 3;  // the one in the base model
constexpr int kWhats = static_cast<int>(Setting::What::TapTertiary) + 1;

QLineEdit* search_box() {
    auto* edit = new QLineEdit;
    edit->setPlaceholderText(QObject::tr("Search equipment"));
    edit->setClearButtonEnabled(true);
    return edit;
}

/// Call f with every piece of equipment a case can take out.
template <class F>
void each_removable(const NetworkModel& net, F f) {
    const auto all = [&f](Kind kind, const auto& items) {
        for (const auto& e : items) f(Ref{kind, e.id});
    };
    all(Kind::Line, net.lines());
    all(Kind::Transformer2W, net.transformers_2w());
    all(Kind::Transformer3W, net.transformers_3w());
    all(Kind::Generator, net.generators());
    all(Kind::Inverter, net.ibrs());
    all(Kind::Load, net.loads());
    all(Kind::Shunt, net.shunts());
}

/// Put `ref` in the list or take it out, keeping the order of the others.
void put(std::vector<Ref>& list, Ref ref, bool in) {
    const auto at = std::find(list.begin(), list.end(), ref);
    if (in && at == list.end()) list.push_back(ref);
    if (!in && at != list.end()) list.erase(at);
}

template <class List, class F>
std::vector<std::string> names_of(const List& all, F others) {
    std::vector<std::string> names;
    for (const auto& e : all) {
        if (others(e)) names.push_back(e.name);
    }
    return names;
}

} // namespace

// ---------------------------------------------------------------------------

ConditionsTable::ConditionsTable(const NetworkModel& net, const study::Case& c, QWidget* parent)
    : QWidget(parent), title_(new QLabel), search_(search_box()), only_changed_(new QCheckBox(tr("Only changes"))),
      table_(plain_list({tr("Equipment"), tr("In service"), tr("MW"), tr("Mvar"), tr("Voltage (pu)"), tr("Primary tap"), tr("Secondary tap"), tr("Tertiary tap")})) {
    title_->setProperty("role", "heading");
    table_->setEditTriggers(QAbstractItemView::DoubleClicked | QAbstractItemView::SelectedClicked | QAbstractItemView::EditKeyPressed | QAbstractItemView::AnyKeyPressed);
    table_->setSelectionBehavior(QAbstractItemView::SelectItems);
    table_->horizontalHeader()->setStretchLastSection(false);
    table_->horizontalHeader()->setSectionResizeMode(QHeaderView::Interactive);
    table_->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    for (int i = 1; i < table_->columnCount(); ++i) table_->setColumnWidth(i, 92);
    table_->setToolTip(tr("Type a value to use it in place of the base model's. Empty the cell to go back."));

    // What is changed comes first, so that it is seen without scrolling.
    quiet_ = true;
    const auto touched = [&c](Ref ref) {
        return std::find(c.outages.begin(), c.outages.end(), ref) != c.outages.end() || std::find(c.restored.begin(), c.restored.end(), ref) != c.restored.end() ||
               std::any_of(c.settings.begin(), c.settings.end(), [ref](const Setting& s) { return s.on == ref; });
    };
    for (const bool first : {true, false}) {
        each_removable(net, [&](Ref ref) {
            if (touched(ref) == first) add(net, ref, c);
        });
    }
    quiet_ = false;

    auto* top = new QHBoxLayout;
    top->addWidget(title_);
    top->addStretch();
    top->addWidget(only_changed_);
    search_->setFixedWidth(220);
    top->addWidget(search_);
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addLayout(top);
    layout->addWidget(table_, 1);
    connect(search_, &QLineEdit::textChanged, this, &ConditionsTable::update_rows);
    connect(only_changed_, &QCheckBox::toggled, this, &ConditionsTable::update_rows);
    connect(table_, &QTableWidget::itemChanged, this, &ConditionsTable::typed);
    update_rows();
}

void ConditionsTable::add(const NetworkModel& net, Ref ref, const study::Case& c) {
    const int row = table_->rowCount();
    table_->insertRow(row);
    rows_.push_back({ref, study::in_service(net, ref)});
    auto* name = new QTableWidgetItem(themed_icon(kind_icon(ref.kind)), equipment_name(net, ref));
    name->setFlags(Qt::ItemIsEnabled);
    table_->setItem(row, 0, name);

    const bool out = std::find(c.outages.begin(), c.outages.end(), ref) != c.outages.end();
    const bool restored = std::find(c.restored.begin(), c.restored.end(), ref) != c.restored.end();
    auto* service = new QTableWidgetItem;
    service->setFlags(Qt::ItemIsEnabled | Qt::ItemIsUserCheckable);
    service->setCheckState(!out && (rows_.back().base_in || restored) ? Qt::Checked : Qt::Unchecked);
    table_->setItem(row, kService, service);

    const auto allowed = study::settable(ref.kind);
    for (int i = 0; i < kWhats; ++i) {
        const auto what = static_cast<Setting::What>(i);
        auto* item = new QTableWidgetItem;
        if (std::find(allowed.begin(), allowed.end(), what) == allowed.end()) {
            item->setFlags(Qt::NoItemFlags);
        } else {
            item->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
            item->setData(kBase, study::value_of(net, ref, what).value_or(0.0));
            const auto own = std::find_if(c.settings.begin(), c.settings.end(), [&](const Setting& s) { return s.on == ref && s.what == what; });
            item->setData(kSet, own != c.settings.end());
            if (own != c.settings.end()) item->setData(kValue, own->value);
            show_value(item);
        }
        table_->setItem(row, column_of(what), item);
    }
}

void ConditionsTable::show_value(QTableWidgetItem* item) const {
    const Theme& t = ThemeManager::instance().current();
    const bool set = item->data(kSet).toBool();
    item->setText(QString::number(item->data(set ? kValue : kBase).toDouble(), 'g', 8));
    item->setForeground(set ? t.text : t.muted);
    QFont font = table_->font();
    font.setBold(set);
    item->setFont(font);
    item->setToolTip(set ? tr("%1 in the base model").arg(item->data(kBase).toDouble(), 0, 'g', 8) : QString());
}

void ConditionsTable::typed(QTableWidgetItem* item) {
    if (quiet_) return;
    quiet_ = true;
    if (item->column() > kService) {
        const QString text = item->text().trimmed();
        bool ok = false;
        const double value = text.toDouble(&ok);
        if (text.isEmpty()) {
            item->setData(kSet, false);
        } else if (ok && std::isfinite(value)) {
            item->setData(kSet, true);
            item->setData(kValue, value);
        } // else what was there before comes back
        show_value(item);
    }
    quiet_ = false;
    update_rows();
}

bool ConditionsTable::changed(int row) const {
    if ((table_->item(row, kService)->checkState() == Qt::Checked) != rows_[static_cast<std::size_t>(row)].base_in) return true;
    for (int c = kService + 1; c < table_->columnCount(); ++c) {
        if (table_->item(row, c)->data(kSet).toBool()) return true;
    }
    return false;
}

void ConditionsTable::update_rows() {
    quiet_ = true;
    int count = 0;
    const QString wanted = search_->text().trimmed();
    for (int row = 0; row < table_->rowCount(); ++row) {
        const bool differs = changed(row);
        count += differs ? 1 : 0;
        QTableWidgetItem* name = table_->item(row, 0);
        if (QFont font = name->font(); font.bold() != differs) {
            font.setBold(differs);
            name->setFont(font);
        }
        table_->setRowHidden(row, (only_changed_->isChecked() && !differs) || !name->text().contains(wanted, Qt::CaseInsensitive));
    }
    title_->setText(count == 0 ? tr("Changes from the base model") : tr("Changes from the base model (%1)").arg(count));
    quiet_ = false;
}

QTableWidgetItem* ConditionsTable::cell(Ref ref, int column) const {
    for (std::size_t i = 0; i < rows_.size(); ++i) {
        if (rows_[i].ref != ref) continue;
        auto* item = table_->item(static_cast<int>(i), column);
        return item && item->flags() != Qt::NoItemFlags ? item : nullptr;
    }
    return nullptr;
}

void ConditionsTable::store(study::Case& c) const {
    for (int row = 0; row < table_->rowCount(); ++row) {
        const auto& [ref, base_in] = rows_[static_cast<std::size_t>(row)];
        const bool in = table_->item(row, kService)->checkState() == Qt::Checked;
        // An outage of something that is out in the base model anyway is kept: the base model may change.
        if (in) put(c.outages, ref, false);
        else if (base_in) put(c.outages, ref, true);
        if (!in) put(c.restored, ref, false);
        else if (!base_in) put(c.restored, ref, true);
        for (int i = 0; i < kWhats; ++i) {
            const auto what = static_cast<Setting::What>(i);
            const QTableWidgetItem* item = table_->item(row, column_of(what));
            const auto own = std::find_if(c.settings.begin(), c.settings.end(), [&](const Setting& s) { return s.on == ref && s.what == what; });
            if (!item->data(kSet).toBool()) {
                if (own != c.settings.end()) c.settings.erase(own);
            } else if (own != c.settings.end()) {
                own->value = item->data(kValue).toDouble();
            } else {
                c.settings.push_back({ref, what, item->data(kValue).toDouble()});
            }
        }
    }
}

// ---------------------------------------------------------------------------

FormDialog::FormDialog(const QString& title, std::string& name, std::vector<std::string> taken, QWidget* parent)
    : QDialog(parent), body_(new QVBoxLayout), form_(new QFormLayout), problem_(new QLabel), name_(new QLineEdit) {
    setWindowTitle(title);
    name_->setText(QString::fromStdString(name));
    name_->selectAll();
    form_->setHorizontalSpacing(14);
    form_->addRow(form_label(tr("Name")), name_);
    store_.push_back([this, &name] { name = name_->text().trimmed().toStdString(); });
    checks_.push_back([&name, taken = std::move(taken)]() -> QString {
        if (name.empty()) return tr("It needs a name.");
        if (std::find(taken.begin(), taken.end(), name) != taken.end()) return tr("There is already one called \"%1\".").arg(QString::fromStdString(name));
        return {};
    });
    body_->setContentsMargins(16, 16, 16, 16);
    body_->setSpacing(12);
    body_->addLayout(form_);
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    layout->addLayout(body_, 1);
    layout->addWidget(foot(this, problem_));
    setMinimumWidth(440);
}

QLineEdit* FormDialog::number(const QString& label, Real& target, Real factor, const QString& unit) {
    auto* edit = new UnitEdit(unit);
    fields_.push_back(std::make_unique<NumberField>(edit, label, target, factor));
    form_->addRow(form_label(label), edit);
    return edit;
}

QCheckBox* FormDialog::check(const QString& label, bool& target) {
    auto* box = new QCheckBox(label);
    box->setChecked(target);
    form_->addRow(QString(), box);
    store_.push_back([box, &target] { target = box->isChecked(); });
    return box;
}

void FormDialog::notes(std::string& target) {
    auto* edit = new QPlainTextEdit(QString::fromStdString(target));
    edit->setObjectName("notes");
    edit->setFixedHeight(64);
    edit->setTabChangesFocus(true);
    form_->addRow(form_label(tr("Notes")), edit);
    store_.push_back([edit, &target] { target = edit->toPlainText().toStdString(); });
}

void FormDialog::flow_setup(study::FlowSetup& target) {
    auto* method = new QComboBox;
    method->addItems({tr("Newton-Raphson"), tr("Fast decoupled"), tr("DC (MW only)")});
    method->setCurrentIndex(static_cast<int>(target.method));
    form_->addRow(form_label(tr("Method")), method);
    store_.push_back([method, &target] { target.method = static_cast<powerflow::PowerFlowMethod>(method->currentIndex()); });
    auto* iterations = new QSpinBox;
    iterations->setRange(1, 1000000);
    iterations->setValue(target.max_iterations);
    iterations->setButtonSymbols(QAbstractSpinBox::NoButtons);
    form_->addRow(form_label(tr("Most iterations")), iterations);
    store_.push_back([iterations, &target] { target.max_iterations = iterations->value(); });
    number(tr("Tolerance"), target.tolerance_pu, 1.0, tr("pu"));
    checks_.push_back([&target] { return target.tolerance_pu > 0.0 ? QString() : tr("The tolerance must be greater than zero."); });
    check(tr("Keep generators within their Mvar limits"), target.q_limits);
    check(tr("Let transformers change taps"), target.tap_changers);
    check(tr("Start from 1.0 pu everywhere"), target.flat_start);
}

void FormDialog::accept() {
    QString problem;
    for (const auto& f : fields_) {
        if (problem.isEmpty()) problem = f->store();
    }
    if (problem.isEmpty()) {
        for (const auto& s : store_) s();
        for (const auto& c : checks_) {
            if (problem.isEmpty()) problem = c();
        }
    }
    problem_->setText(problem);
    if (problem.isEmpty()) QDialog::accept();
}

// ---------------------------------------------------------------------------

void CaseDialog::conditions(const NetworkModel& net, study::Case& draft) {
    auto* table = new ConditionsTable(net, draft);
    body_->addWidget(table, 1);
    store_.push_back([table, &draft] { table->store(draft); });
    checks_.push_back([&net, &draft] { return QString::fromStdString(study::conditions_problem(net, draft).value_or("")); });
    resize(920, 640);
}

CaseDialog::CaseDialog(const Study& study, study::PowerFlowCase& draft, QWidget* parent)
    : FormDialog(tr("Power Flow Case"), draft.name, names_of(study.cases.power_flow, [&](const auto& c) { return c.id != draft.id; }), parent) {
    number(tr("Load"), draft.load_scale, 0.01, "%");
    number(tr("Generation"), draft.generation_scale, 0.01, tr("% of MW"));
    flow_setup(draft);
    conditions(study.network, draft);
}

CaseDialog::CaseDialog(const Study& study, study::FaultCase& draft, QWidget* parent)
    : FormDialog(tr("Fault Case"), draft.name, names_of(study.cases.fault, [&](const auto& c) { return c.id != draft.id; }), parent) {
    auto* fault = new QLabel(fault_text(study.network, draft));
    fault->setToolTip(tr("Run the case to change this in the Fault panel."));
    form_->addRow(form_label(tr("Fault")), fault);
    check(tr("Include inverters"), draft.inverters);
    auto* load = number(tr("Load"), draft.load_scale, 0.01, "%");
    auto* generation = number(tr("Generation"), draft.generation_scale, 0.01, tr("% of MW"));
    if (!draft.from_power_flow) { // loads and output only set the voltages before the fault
        for (auto* edit : {load, generation}) {
            edit->setEnabled(false);
            edit->setToolTip(tr("Only matters when Pre-fault in the Fault panel is From power flow."));
        }
    }
    conditions(study.network, draft);
}

CaseDialog::CaseDialog(const Study& study, study::Contingency& draft, QWidget* parent)
    : FormDialog(tr("Contingency"), draft.name,
                 names_of(study.cases.contingencies, [&](const auto& c) { return c.id != draft.id && c.study_id == draft.study_id; }), parent) {
    number(tr("Load"), draft.load_scale, 0.01, "%");
    number(tr("Generation"), draft.generation_scale, 0.01, tr("% of MW"));
    notes(draft.notes);
    conditions(study.network, draft);
}

CaseDialog::CaseDialog(const Study& study, study::PairCase& draft, QWidget* parent)
    : FormDialog(tr("Case of a Pair"), draft.name, names_of(study.cases.pair_cases, [&](const auto& c) { return c.custom && c.id != draft.id && c.pair_id == draft.pair_id; }), parent) {
    auto* fault = new QLabel(fault_text(study.network, draft));
    fault->setToolTip(tr("Show the case, then change this on the diagram or in the Fault panel."));
    form_->addRow(form_label(tr("Fault")), fault);
    auto* load = number(tr("Load"), draft.load_scale, 0.01, "%");
    auto* generation = number(tr("Generation"), draft.generation_scale, 0.01, tr("% of MW"));
    for (auto* edit : {load, generation}) edit->setToolTip(tr("Only matters when Pre-fault in the Fault panel is From power flow."));
    check(tr("Include inverters"), draft.inverters);
    notes(draft.notes);
    conditions(study.network, draft);
}

/// Every terminal with a relay, and any other the study has already.
void CaseStudyDialog::pick_terminals(const Study& study, study::CaseStudy& draft) {
    auto all = draft.terminals;
    for (const auto& rg : study.relay_groups) {
        const study::StudyTerminal at{{rg.is_transformer ? Kind::Transformer2W : Kind::Line, rg.branch_id}, rg.at_from_terminal};
        if (std::find(all.begin(), all.end(), at) == all.end()) all.push_back(at);
    }
    std::sort(all.begin(), all.end(), [](const auto& a, const auto& b) { return std::pair(a.branch, b.at_from) < std::pair(b.branch, a.at_from); }); // first end first
    auto* list = new QListWidget;
    list->setObjectName("terminals");
    list->setSpacing(2);
    for (const auto& at : all) {
        QStringList relays;
        for (const int id : study::relays_at(study, at)) {
            const auto rg = std::find_if(study.relay_groups.begin(), study.relay_groups.end(), [id](const auto& r) { return r.id == id; });
            relays << QString::fromStdString(rg->name);
        }
        auto* row = new QListWidgetItem(tr("%1   (%2)").arg(terminal_text(study, at), relays.isEmpty() ? tr("no relay") : relays.join(", ")), list);
        row->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsUserCheckable);
        row->setCheckState(std::find(draft.terminals.begin(), draft.terminals.end(), at) != draft.terminals.end() ? Qt::Checked : Qt::Unchecked);
    }
    auto* search = search_box();
    connect(search, &QLineEdit::textChanged, list, [list](const QString& wanted) {
        for (int i = 0; i < list->count(); ++i) list->item(i)->setHidden(!list->item(i)->text().contains(wanted.trimmed(), Qt::CaseInsensitive));
    });
    body_->addWidget(titled(tr("Terminals")));
    body_->addWidget(muted(all.empty() ? tr("There are no relays yet. Right-click a line or transformer on the diagram to add some.")
                                       : tr("The study shows every pair that has a relay at one of these. For a line, tick both ends.")));
    body_->addWidget(search);
    body_->addWidget(list, 1);
    store_.push_back([list, all, &draft] {
        // Those that stay keep their order, which is the one the study shows them in.
        for (int i = 0; i < list->count(); ++i) {
            const auto& at = all[static_cast<std::size_t>(i)];
            const auto there = std::find(draft.terminals.begin(), draft.terminals.end(), at);
            const bool on = list->item(i)->checkState() == Qt::Checked;
            if (on && there == draft.terminals.end()) draft.terminals.push_back(at);
            if (!on && there != draft.terminals.end()) draft.terminals.erase(there);
        }
    });
    resize(520, 560);
}

CaseStudyDialog::CaseStudyDialog(const Study& study, study::CaseStudy& draft, QWidget* parent)
    : FormDialog(draft.type == study::StudyType::Coordination ? tr("Coordination Study") : tr("Power Flow Study"), draft.name,
                 names_of(study.cases.studies, [&](const auto& s) { return s.id != draft.id; }), parent) {
    if (draft.type == study::StudyType::PowerFlow) flow_setup(draft);
    notes(draft.notes);
    if (draft.type == study::StudyType::Coordination) pick_terminals(study, draft);
}

// ---------------------------------------------------------------------------

OutagesDialog::OutagesDialog(const Study& study, const study::Contingency& from, QWidget* parent) : QDialog(parent), list_(new QListWidget), add_(nullptr) {
    setWindowTitle(tr("Add Outages"));
    const NetworkModel net = study::with_conditions(study.network, from);
    each_removable(net, [&](Ref ref) {
        if (!study::in_service(net, ref)) return;
        auto* row = new QListWidgetItem(themed_icon(kind_icon(ref.kind)), equipment_name(net, ref), list_);
        row->setData(Qt::UserRole, QVariant::fromValue(ref));
        row->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsUserCheckable);
        row->setCheckState(Qt::Unchecked);
    });
    auto* text = new QLabel(tr("Adds one contingency for each ticked item: \"%1\" with that item out of service.").arg(QString::fromStdString(from.name)));
    text->setWordWrap(true);
    auto* search = search_box();
    connect(search, &QLineEdit::textChanged, this, [this](const QString& wanted) {
        for (int i = 0; i < list_->count(); ++i) list_->item(i)->setHidden(!list_->item(i)->text().contains(wanted.trimmed(), Qt::CaseInsensitive));
    });
    auto* kinds = new QHBoxLayout;
    const auto tick = [&](const QString& label, std::vector<Kind> wanted) {
        auto* b = new QPushButton(label);
        b->setAutoDefault(false);
        connect(b, &QPushButton::clicked, this, [this, wanted = std::move(wanted)] {
            for (int i = 0; i < list_->count(); ++i) {
                QListWidgetItem* row = list_->item(i);
                const Kind kind = row->data(Qt::UserRole).value<Ref>().kind;
                if (wanted.empty()) row->setCheckState(Qt::Unchecked);
                else if (!row->isHidden() && std::find(wanted.begin(), wanted.end(), kind) != wanted.end()) row->setCheckState(Qt::Checked);
            }
        });
        kinds->addWidget(b);
    };
    tick(tr("Lines"), {Kind::Line});
    tick(tr("Transformers"), {Kind::Transformer2W, Kind::Transformer3W});
    tick(tr("Generators"), {Kind::Generator, Kind::Inverter});
    kinds->addStretch();
    tick(tr("None"), {});

    auto* body = new QVBoxLayout;
    body->setContentsMargins(16, 16, 16, 16);
    body->setSpacing(10);
    body->addWidget(text);
    body->addWidget(search);
    body->addWidget(list_, 1);
    body->addLayout(kinds);
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    layout->addLayout(body, 1);
    auto* buttons = foot(this, new QLabel);
    layout->addWidget(buttons);
    add_ = buttons->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok);
    connect(list_, &QListWidget::itemChanged, this, &OutagesDialog::update_count);
    update_count();
    resize(460, 560);
}

std::vector<Ref> OutagesDialog::chosen() const {
    std::vector<Ref> refs;
    for (int i = 0; i < list_->count(); ++i) {
        if (list_->item(i)->checkState() == Qt::Checked) refs.push_back(list_->item(i)->data(Qt::UserRole).value<Ref>());
    }
    return refs;
}

void OutagesDialog::update_count() {
    const auto count = chosen().size();
    add_->setText(count == 0 ? tr("Add") : tr("Add %1").arg(count));
    add_->setEnabled(count > 0);
}

} // namespace vale::app
