#include "cases.hpp"

#include "panels.hpp"
#include "theme.hpp"

#include <QAction>
#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMessageBox>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QToolBar>
#include <QToolButton>
#include <QTreeWidget>
#include <QTreeWidgetItemIterator>
#include <QVBoxLayout>

#include <algorithm>

namespace vale::app {

using shortcircuit::FaultLocationKind;

namespace {

constexpr int kCaseRole = Qt::UserRole;

QStringList common_conditions(const study::Case& c, bool scales) {
    QStringList parts;
    const auto scale = [&parts](const QString& text, Real value) {
        if (value != 1.0) parts << text.arg(100.0 * value, 0, 'g', 5);
    };
    if (scales) {
        scale(QObject::tr("load %1%"), c.load_scale);
        scale(QObject::tr("generation %1%"), c.generation_scale);
    }
    return parts;
}

QString finish(const NetworkModel& net, const study::Case& c, QStringList parts) {
    if (!c.outages.empty()) {
        constexpr std::size_t kNamed = 3;
        QStringList names;
        for (std::size_t i = 0; i < std::min(kNamed, c.outages.size()); ++i) names << equipment_name(net, c.outages[i]);
        QString text = QObject::tr("out of service: %1").arg(names.join(", "));
        if (c.outages.size() > kNamed) text += QObject::tr(" and %1 more").arg(c.outages.size() - kNamed);
        parts << text;
    }
    QString text = parts.join(", ");
    if (!text.isEmpty()) text[0] = text[0].toUpper();
    return text;
}

template <class C>
std::vector<std::string> other_names(const std::vector<C>& all, int id) {
    std::vector<std::string> names;
    for (const C& c : all) {
        if (c.id != id) names.push_back(c.name);
    }
    return names;
}

} // namespace

QString conditions_text(const NetworkModel& net, const study::PowerFlowCase& c) { return finish(net, c, common_conditions(c, true)); }

QString conditions_text(const NetworkModel& net, const study::FaultCase& c) {
    QStringList parts = common_conditions(c, c.from_power_flow);
    if (!c.inverters) parts << QObject::tr("without inverters");
    return finish(net, c, parts);
}

QString fault_text(const NetworkModel& net, const study::FaultCase& c) {
    const char* types[] = {"3LG", "3L", "1LG A", "1LG B", "1LG C", "LL B-C", "LL C-A", "LL A-B", "2LG B-C", "2LG C-A", "2LG A-B"};
    const QString place = equipment_name(net, c.at());
    const QString type = types[std::clamp(static_cast<int>(c.type), 0, 10)];
    switch (c.where) {
        case FaultLocationKind::SlidingLine: return QObject::tr("%1, %2 at %3%").arg(type, place).arg(c.percent, 0, 'g', 4);
        case FaultLocationKind::LineEndFrom: return QObject::tr("%1, %2 with its first end open").arg(type, place);
        case FaultLocationKind::LineEndTo: return QObject::tr("%1, %2 with its second end open").arg(type, place);
        default: return QObject::tr("%1, bus %2").arg(type, place);
    }
}

// ---------------------------------------------------------------------------

CaseList::CaseList(QWidget* parent) : QWidget(parent), tree_(new QTreeWidget), empty_(new QLabel), new_(new QToolButton) {
    auto* bar = new QToolBar;
    bar->setIconSize(QSize(16, 16));
    new_->setPopupMode(QToolButton::InstantPopup);
    new_->setToolTip(tr("New case"));
    bar->addWidget(new_);
    const auto add = [&](const QString& tip, void (CaseList::*signal)(CaseRef)) {
        QAction* a = bar->addAction(tip);
        connect(a, &QAction::triggered, this, [this, signal] {
            if (const auto ref = selected()) emit (this->*signal)(*ref);
        });
        return a;
    };
    run_ = add(tr("Run case"), &CaseList::run_requested);
    edit_ = add(tr("Edit case"), &CaseList::edit_requested);
    duplicate_ = add(tr("Duplicate case"), &CaseList::duplicate_requested);
    delete_ = add(tr("Delete case"), &CaseList::delete_requested);

    empty_->setText(tr("No cases yet. A case keeps a set of conditions, such as load level and outages, so you can run it again."));
    empty_->setWordWrap(true);
    empty_->setProperty("role", "muted");
    empty_->setContentsMargins(12, 12, 12, 12);
    empty_->setAlignment(Qt::AlignTop | Qt::AlignLeft);

    tree_->setHeaderHidden(true);
    tree_->setIconSize(QSize(16, 16));
    tree_->setIndentation(14);
    tree_->setContextMenuPolicy(Qt::CustomContextMenu);
    tree_->installEventFilter(this);
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    layout->addWidget(bar);
    layout->addWidget(empty_, 1);
    layout->addWidget(tree_, 1);

    connect(tree_, &QTreeWidget::itemSelectionChanged, this, &CaseList::update_buttons);
    connect(tree_, &QTreeWidget::itemActivated, this, [this] { run_->trigger(); });
    connect(tree_, &QTreeWidget::customContextMenuRequested, this, [this](const QPoint& at) {
        if (!selected() || !tree_->itemAt(at)) return;
        QMenu menu(this);
        menu.addActions({run_, edit_, duplicate_, delete_});
        menu.exec(tree_->viewport()->mapToGlobal(at));
    });
    update_buttons();
}

void CaseList::set_new_actions(const QList<QAction*>& actions) {
    auto* menu = new QMenu(new_);
    menu->addActions(actions);
    new_->setMenu(menu);
}

/// Delete in this list means the case, not the equipment selected on the diagram.
bool CaseList::eventFilter(QObject* watched, QEvent* event) {
    if (event->type() == QEvent::ShortcutOverride || event->type() == QEvent::KeyPress) {
        if (static_cast<QKeyEvent*>(event)->key() == Qt::Key_Delete) {
            event->accept();
            if (event->type() == QEvent::KeyPress) delete_->trigger();
            return true;
        }
    }
    return QWidget::eventFilter(watched, event);
}

void CaseList::show_cases(const Study& study) {
    new_->setIcon(themed_icon("new"));
    run_->setIcon(themed_icon("solve"));
    edit_->setIcon(themed_icon("properties"));
    duplicate_->setIcon(themed_icon("copy"));
    delete_->setIcon(themed_icon("delete"));

    const auto keep = selected();
    {
        const QSignalBlocker quiet(tree_);
        tree_->clear();
        const auto group = [&](CaseRef::Type type, const QString& title, const QString& icon, const auto& cases, const auto& tip) {
            if (cases.empty()) return;
            auto* top = new QTreeWidgetItem(tree_, {title});
            top->setFlags(Qt::ItemIsEnabled);
            for (const auto& c : cases) {
                auto* row = new QTreeWidgetItem(top, {QString::fromStdString(c.name)});
                row->setIcon(0, themed_icon(icon));
                row->setToolTip(0, tip(c));
                row->setData(0, kCaseRole, QVariant::fromValue(CaseRef{type, c.id}));
            }
            top->setExpanded(true);
        };
        const NetworkModel& net = study.network;
        group(CaseRef::Type::PowerFlow, tr("Power flow"), "solve", study.cases.power_flow, [&net](const study::PowerFlowCase& c) {
            const QString text = conditions_text(net, c);
            return text.isEmpty() ? tr("The study as it is") : text;
        });
        group(CaseRef::Type::Fault, tr("Faults"), "fault", study.cases.fault, [&net](const study::FaultCase& c) {
            const QString text = conditions_text(net, c);
            return text.isEmpty() ? fault_text(net, c) : fault_text(net, c) + "\n" + text;
        });
    }
    const bool any = tree_->topLevelItemCount() > 0;
    tree_->setVisible(any);
    empty_->setVisible(!any);
    if (keep) select(*keep);
    mark_shown();
    update_buttons();
}

void CaseList::set_shown(std::optional<CaseRef> shown, bool changed) {
    shown_ = shown;
    shown_changed_ = changed;
    mark_shown();
}

void CaseList::mark_shown() {
    for (QTreeWidgetItemIterator it(tree_); *it; ++it) {
        if (!(*it)->parent()) continue;
        const bool shown = shown_ && (*it)->data(0, kCaseRole).value<CaseRef>() == *shown_;
        QFont font = tree_->font();
        font.setBold(shown);
        font.setItalic(shown && shown_changed_);
        (*it)->setFont(0, font);
    }
}

void CaseList::select(CaseRef ref) {
    for (QTreeWidgetItemIterator it(tree_); *it; ++it) {
        if ((*it)->parent() && (*it)->data(0, kCaseRole).value<CaseRef>() == ref) tree_->setCurrentItem(*it);
    }
}

std::optional<CaseRef> CaseList::selected() const {
    const auto items = tree_->selectedItems();
    if (items.isEmpty() || !items.first()->parent()) return std::nullopt;
    return items.first()->data(0, kCaseRole).value<CaseRef>();
}

void CaseList::update_buttons() {
    for (QAction* a : {run_, edit_, duplicate_, delete_}) a->setEnabled(selected().has_value());
}

// ---------------------------------------------------------------------------

CaseDialog::CaseDialog(const NetworkModel& net, study::Case& draft, QWidget* parent)
    : QDialog(parent), draft_(draft), form_(new QFormLayout), name_(new QLineEdit), outage_title_(new QLabel), outages_(new QListWidget) {
    name_->setText(QString::fromStdString(draft.name));
    name_->selectAll();
    form_->addRow(tr("Name"), name_);
    store_.push_back([this] { draft_.name = name_->text().trimmed().toStdString(); });
    checks_.push_back([this]() -> QString {
        if (draft_.name.empty()) return tr("The case needs a name.");
        if (std::find(taken_.begin(), taken_.end(), draft_.name) != taken_.end()) {
            return tr("There is already a case called \"%1\".").arg(QString::fromStdString(draft_.name));
        }
        return {};
    });

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    connect(buttons, &QDialogButtonBox::accepted, this, &CaseDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    auto* search = new QLineEdit;
    search->setPlaceholderText(tr("Search equipment"));
    search->setClearButtonEnabled(true);
    connect(search, &QLineEdit::textChanged, this, [this](const QString& text) {
        for (int i = 0; i < outages_->count(); ++i) {
            outages_->item(i)->setHidden(!outages_->item(i)->text().contains(text.trimmed(), Qt::CaseInsensitive));
        }
    });
    auto* layout = new QVBoxLayout(this);
    layout->addLayout(form_);
    layout->addSpacing(6);
    outage_title_->setProperty("role", "heading");
    layout->addWidget(outage_title_);
    layout->addWidget(search);
    layout->addWidget(outages_, 1);
    layout->addWidget(buttons);
    build_outages(net);
    resize(460, 560);
}

CaseDialog::CaseDialog(const Study& study, study::PowerFlowCase& draft, QWidget* parent)
    : CaseDialog(study.network, static_cast<study::Case&>(draft), parent) {
    setWindowTitle(tr("Power Flow Case"));
    taken_ = other_names(study.cases.power_flow, draft.id);
    number(tr("Load (%)"), draft.load_scale, 0.01);
    number(tr("Generation, MW (%)"), draft.generation_scale, 0.01);

    auto* method = new QComboBox;
    method->addItems({tr("Newton-Raphson"), tr("Fast decoupled"), tr("DC (MW only)")});
    method->setCurrentIndex(static_cast<int>(draft.method));
    form_->addRow(tr("Method"), method);
    store_.push_back([method, &draft] { draft.method = static_cast<powerflow::PowerFlowMethod>(method->currentIndex()); });
    auto* iterations = new QSpinBox;
    iterations->setRange(1, 1000000);
    iterations->setValue(draft.max_iterations);
    iterations->setButtonSymbols(QAbstractSpinBox::NoButtons);
    form_->addRow(tr("Most iterations"), iterations);
    store_.push_back([iterations, &draft] { draft.max_iterations = iterations->value(); });
    number(tr("Tolerance (pu)"), draft.tolerance_pu, 1.0);
    checks_.push_back([&draft] { return draft.tolerance_pu > 0.0 ? QString() : tr("The tolerance must be greater than zero."); });
    check(tr("Keep generators within their Mvar limits"), draft.q_limits);
    check(tr("Let transformers change taps"), draft.tap_changers);
    check(tr("Start from 1.0 pu everywhere"), draft.flat_start);
}

CaseDialog::CaseDialog(const Study& study, study::FaultCase& draft, QWidget* parent)
    : CaseDialog(study.network, static_cast<study::Case&>(draft), parent) {
    setWindowTitle(tr("Fault Case"));
    taken_ = other_names(study.cases.fault, draft.id);
    auto* fault = new QLabel(fault_text(study.network, draft));
    fault->setToolTip(tr("Run the case to change this in the Fault panel."));
    form_->addRow(tr("Fault"), fault);
    check(tr("Include inverters"), draft.inverters);
    auto* load = number(tr("Load (%)"), draft.load_scale, 0.01);
    auto* generation = number(tr("Generation, MW (%)"), draft.generation_scale, 0.01);
    if (!draft.from_power_flow) { // loads and output only set the voltages before the fault
        for (auto* edit : {load, generation}) {
            edit->setEnabled(false);
            edit->setToolTip(tr("Only matters when Pre-fault in the Fault panel is From power flow."));
        }
    }
}

QLineEdit* CaseDialog::number(const QString& label, Real& target, Real factor) {
    auto* edit = new QLineEdit;
    fields_.push_back(std::make_unique<NumberField>(edit, label, target, factor));
    form_->addRow(label, edit);
    return edit;
}

QCheckBox* CaseDialog::check(const QString& label, bool& target) {
    auto* box = new QCheckBox(label);
    box->setChecked(target);
    form_->addRow(QString(), box);
    store_.push_back([box, &target] { target = box->isChecked(); });
    return box;
}

void CaseDialog::build_outages(const NetworkModel& net) {
    const auto add = [&](Ref ref, bool out) {
        auto* row = new QListWidgetItem(themed_icon(kind_icon(ref.kind)), equipment_name(net, ref), outages_);
        row->setData(Qt::UserRole, QVariant::fromValue(ref));
        row->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsUserCheckable);
        row->setCheckState(out ? Qt::Checked : Qt::Unchecked);
    };
    const std::vector<Ref>& chosen = draft_.outages;
    for (const Ref& r : chosen) add(r, true); // first, so they are seen without scrolling
    const auto rest = [&](Kind kind, const auto& items) {
        for (const auto& e : items) {
            const Ref ref{kind, e.id};
            if (std::find(chosen.begin(), chosen.end(), ref) == chosen.end()) add(ref, false);
        }
    };
    rest(Kind::Line, net.lines());
    rest(Kind::Transformer2W, net.transformers_2w());
    rest(Kind::Transformer3W, net.transformers_3w());
    rest(Kind::Generator, net.generators());
    rest(Kind::Inverter, net.ibrs());
    rest(Kind::Load, net.loads());
    rest(Kind::Shunt, net.shunts());
    connect(outages_, &QListWidget::itemChanged, this, &CaseDialog::update_outage_title);
    update_outage_title();
    store_.push_back([this] {
        draft_.outages.clear();
        for (int i = 0; i < outages_->count(); ++i) {
            if (outages_->item(i)->checkState() == Qt::Checked) draft_.outages.push_back(outages_->item(i)->data(Qt::UserRole).value<Ref>());
        }
    });
}

void CaseDialog::update_outage_title() {
    int count = 0;
    for (int i = 0; i < outages_->count(); ++i) count += outages_->item(i)->checkState() == Qt::Checked ? 1 : 0;
    outage_title_->setText(tr("Out of service (%1)").arg(count));
}

void CaseDialog::accept() {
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
    if (!problem.isEmpty()) {
        QMessageBox::warning(this, windowTitle(), problem);
        return;
    }
    QDialog::accept();
}

} // namespace vale::app
