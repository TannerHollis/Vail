#include "cases.hpp"

#include "panels.hpp"
#include "theme.hpp"

#include <vail/protection/coordination.hpp>

#include <QAction>
#include <QHeaderView>
#include <QKeyEvent>
#include <QLabel>
#include <QMenu>
#include <QSignalBlocker>
#include <QToolBar>
#include <QToolButton>
#include <QTreeWidget>
#include <QTreeWidgetItemIterator>
#include <QVBoxLayout>

#include <algorithm>
#include <set>

namespace vail::app {

using shortcircuit::FaultLocationKind;
using study::PairKind;
using Type = CaseRef::Type;

namespace {

constexpr int kCaseRole = Qt::UserRole;

QString setting_text(const NetworkModel& net, const study::Setting& s) {
    using W = study::Setting::What;
    const QString value = QString::number(s.value, 'g', 6);
    const QString name = equipment_name(net, s.on);
    switch (s.what) {
        case W::Mw: return QObject::tr("%1 at %2 MW").arg(name, value);
        case W::Mvar: return QObject::tr("%1 at %2 Mvar").arg(name, value);
        case W::VoltagePu: return QObject::tr("%1 at %2 pu").arg(name, value);
        case W::TapPrimary: return QObject::tr("%1 with primary tap %2").arg(name, value);
        case W::TapSecondary: return QObject::tr("%1 with secondary tap %2").arg(name, value);
        case W::TapTertiary: return QObject::tr("%1 with tertiary tap %2").arg(name, value);
    }
    return {};
}

/// The first few, and how many more there are.
QString listed(const QStringList& all) {
    constexpr int kNamed = 3;
    if (all.size() <= kNamed) return all.join(", ");
    return QObject::tr("%1 and %2 more").arg(all.first(kNamed).join(", ")).arg(all.size() - kNamed);
}

QString conditions(const NetworkModel& net, const study::Case& c, bool scales, QStringList parts = {}) {
    const auto scale = [&parts](const QString& text, Real value) {
        if (value != 1.0) parts << text.arg(100.0 * value, 0, 'g', 5);
    };
    if (scales) {
        scale(QObject::tr("load %1%"), c.load_scale);
        scale(QObject::tr("generation %1%"), c.generation_scale);
    }
    const auto names = [&net](const std::vector<Ref>& refs) {
        QStringList all;
        for (const Ref& r : refs) all << equipment_name(net, r);
        return listed(all);
    };
    if (!c.outages.empty()) parts << QObject::tr("out of service: %1").arg(names(c.outages));
    if (!c.restored.empty()) parts << QObject::tr("put in service: %1").arg(names(c.restored));
    if (!c.settings.empty()) {
        QStringList all;
        for (const auto& s : c.settings) all << setting_text(net, s);
        parts << listed(all);
    }
    QString text = parts.join(", ");
    if (!text.isEmpty()) text[0] = text[0].toUpper();
    return text;
}

template <class List, class Id>
const auto* find_by(const List& all, Id id, int wanted) {
    const auto it = std::find_if(all.begin(), all.end(), [&](const auto& e) { return e.*id == wanted; });
    return it == all.end() ? nullptr : &*it;
}

QString changes_text(const std::vector<std::string>& changes) {
    QStringList lines;
    for (const auto& c : changes) lines << QString::fromStdString(c);
    return lines.join("\n");
}

/// Add what is true of every kind of result: whether it changed or was never accepted.
Verdict finish(Verdict v, const std::vector<std::string>& changes, bool accepted) {
    v.details = changes_text(changes);
    const QString also = !changes.empty() ? QObject::tr("Changed") : !accepted ? QObject::tr("New") : QString();
    if (also.isEmpty()) return v;
    if (v.level == Verdict::Level::Good) {
        v.text = also;
        v.level = Verdict::Level::Note;
        v.brief = v.brief.isEmpty() || !changes.empty() ? also : v.brief;
    } else {
        v.text += ", " + also.toLower();
    }
    return v;
}

} // namespace

QString conditions_text(const NetworkModel& net, const study::Case& c) { return conditions(net, c, true); }

QString conditions_text(const NetworkModel& net, const study::FaultCase& c) {
    return conditions(net, c, c.from_power_flow, c.inverters ? QStringList() : QStringList{QObject::tr("without inverters")});
}

QString fault_place(const NetworkModel& net, const study::FaultSetup& c) {
    const QString place = equipment_name(net, c.at());
    switch (c.where) {
        case FaultLocationKind::SlidingLine:
        case FaultLocationKind::SeriesLine: return QObject::tr("%1 at %2%").arg(place).arg(c.percent, 0, 'g', 4);
        case FaultLocationKind::LineEndFrom: return QObject::tr("%1 with its first end open").arg(place);
        case FaultLocationKind::LineEndTo: return QObject::tr("%1 with its second end open").arg(place);
        default: return QObject::tr("bus %1").arg(place);
    }
}

QString fault_type_name(shortcircuit::FaultType type) {
    const char* types[] = {"3LG", "3L", "1LG A", "1LG B", "1LG C", "LL B-C", "LL C-A", "LL A-B", "2LG B-C", "2LG C-A", "2LG A-B",
                           "1 open A", "1 open B", "1 open C", "2 open B-C", "2 open C-A", "2 open A-B"};
    return types[std::clamp(static_cast<int>(type), 0, 16)];
}

QString fault_text(const NetworkModel& net, const study::FaultSetup& c) {
    return QString("%1, %2").arg(fault_type_name(c.type), fault_place(net, c));
}

QString terminal_text(const Study& study, const study::StudyTerminal& terminal) {
    const QString branch = equipment_name(study.network, terminal.branch);
    if (is_neutral(terminal.end)) return QObject::tr("%1, %2").arg(branch, QString::fromStdString(protection::end_name(study.network, terminal.branch, terminal.end)));
    const auto end = protection::terminal_of(study.network, terminal.branch, terminal.end);
    return end ? QObject::tr("%1 at %2").arg(branch, equipment_name(study.network, {Kind::Bus, end->bus})) : branch;
}

QString pair_name(const Study& study, const study::PairKey& key) {
    const auto name = [&study](int id) {
        const auto* rg = find_by(study.relay_groups, &protection::RelayGroup::id, id);
        return rg ? QString::fromStdString(rg->name) : QObject::tr("Relay %1").arg(id);
    };
    if (key.backup_id == 0) return QObject::tr("%1 coverage").arg(name(key.primary_id)); // one relay by itself
    return (key.kind == PairKind::Time ? QObject::tr("%1, then %2") : QObject::tr("%1 blocks %2")).arg(name(key.primary_id), name(key.backup_id));
}

QString margin_text(PairKind kind, const study::ElementPair& check, const study::PairResult& r) {
    if (!r.margin) return "-";
    return protection::in_seconds(kind, check) ? QString("%1 s").arg(*r.margin, 0, 'f', 3) : QObject::tr("%1 x").arg(*r.margin, 0, 'f', 2);
}

Verdict verdict_of(PairKind kind, const study::ElementPair& check, const study::PairResult& r) {
    using V = study::PairVerdict;
    const QString margin = r.margin ? margin_text(kind, check, r) : QString();
    const bool time = kind == PairKind::Time;
    const bool sees = check == protection::kBackupSees;
    switch (r.verdict) {
        case V::PrimarySilent: return {Verdict::Level::Problem, QObject::tr("No trip"), time ? QObject::tr("Primary does not operate") : QObject::tr("Reverse element does not pick up"), {}};
        case V::BothSilent: return {Verdict::Level::Problem, QObject::tr("No trip"), QObject::tr("Neither relay operates"), {}};
        case V::Short: return {Verdict::Level::Problem, margin, time ? QObject::tr("Margin too short") : QObject::tr("Less sensitive than the other end"), {}};
        case V::Overreach: return {Verdict::Level::Problem, margin.isEmpty() ? QObject::tr("Overreach") : margin, QObject::tr("The backup's zone reaches past the primary's"), {}};
        case V::Unseen: return {Verdict::Level::Note, QObject::tr("Not seen"), QObject::tr("The backup does not see the fault"), {}};
        case V::Good: return {Verdict::Level::Good, sees && margin.isEmpty() ? QObject::tr("Seen") : margin, sees ? QObject::tr("The backup sees the fault") : QObject::tr("Good"), {}};
        case V::BackupSilent: return {Verdict::Level::Good, {}, time ? QObject::tr("Backup does not operate") : QObject::tr("The other end does not pick up"), {}};
        case V::NotInvolved: break;
    }
    return {Verdict::Level::Good, {}, QObject::tr("Not involved"), {}};
}

Verdict verdict_of(PairKind kind, const study::PairCaseOutcome& r, bool accepted) {
    if (!r.result) return {Verdict::Level::Problem, QObject::tr("Problem"), QString::fromStdString(r.problem), {}};
    return finish(verdict_of(kind, r.check, *r.result), r.changes, accepted);
}

WorstResult worst_result(const study::PairOutcome& pair, const study::ElementPair* only) {
    WorstResult worst;
    // Whether the backup sees a fault is not a time, so it cannot be ranked among the others.
    const auto wanted = [only](const study::ElementPair& check) { return only ? check == *only : check != protection::kBackupSees; };
    for (const auto& c : pair.cases) {
        if (!c.result || !wanted(c.check) || c.result->verdict == study::PairVerdict::NotInvolved) continue;
        if (!worst.result || protection::worse(*c.result, *worst.result)) worst = {&*c.result, c.check, c.case_id};
    }
    return worst;
}

static QString unsolved_text(int count) {
    return count == 1 ? QObject::tr("but 1 outage was not tried, because its power flow has no solution")
                      : QObject::tr("but %1 outages were not tried, because their power flow has no solution").arg(count);
}

Verdict verdict_of(const study::PairOutcome& pair, const study::ElementPair* check) {
    if (!pair.problem.empty()) return {Verdict::Level::Problem, QObject::tr("Problem"), QString::fromStdString(pair.problem), {}};
    for (const auto& c : pair.cases) {
        if (!c.result && (!check || c.check == *check)) return {Verdict::Level::Problem, QObject::tr("Problem"), QObject::tr("A case cannot be solved"), QString::fromStdString(c.problem)};
    }
    const auto worst = worst_result(pair, check);
    const QString old = pair.search_again ? QObject::tr("The model, a relay, the pair or the types of fault have changed since the search. Another outage may be the worst one now.") : QString();
    if (!worst.result && !pair.searched) return {Verdict::Level::Note, QObject::tr("not searched"), QObject::tr("Find the worst cases to see how it does"), {}};
    if (!worst.result && pair.search_again) return {Verdict::Level::Note, QObject::tr("search again"), QObject::tr("Search again"), old};
    Verdict v = worst.result ? verdict_of(pair.key.kind, worst.check, *worst.result) : Verdict{Verdict::Level::Good, {}, QObject::tr("No fault involves both"), {}};
    const auto note = [&v](const QString& also) {
        v.text += ", " + also;
        if (v.level == Verdict::Level::Good) v.level = Verdict::Level::Note;
    };
    if (!check) {
        const auto seen = worst_result(pair, &protection::kBackupSees);
        if (seen.result && seen.result->verdict == study::PairVerdict::Unseen) note(QObject::tr("the backup does not see every fault"));
    }
    if (pair.unsolved && !check) note(unsolved_text(pair.unsolved));
    if (pair.search_again || !pair.searched) note(pair.search_again ? QObject::tr("search again") : QObject::tr("not searched"));
    v.details = old;
    return v;
}

Verdict verdict_of(const study::CoverageRow& row) {
    using V = study::CoverageVerdict;
    using Level = Verdict::Level;
    if (!row.worst) return {Level::Good, {}, QObject::tr("No type of fault that is on tests it here"), {}};
    const QString percent = QString("%1%").arg(row.worst->percent, 0, 'f', 0);
    const Level short_of = row.good() ? Level::Note : Level::Problem;
    switch (row.worst->verdict) {
        case V::Partly: return {short_of, percent, QObject::tr("Covers only %1 of the line it protects").arg(percent), {}};
        case V::Nothing: return {short_of, percent, QObject::tr("Sees no fault on the line it protects"), {}};
        case V::PastLine: return {Level::Problem, percent, row.line.own ? QObject::tr("Sees all of the line it protects, and trips without a delay for faults past its end") : QObject::tr("Reaches %1 into this line, and trips without a delay").arg(percent), {}};
        case V::Beyond: return {Level::Note, percent, QObject::tr("Reaches past the far end of this line"), {}};
        case V::Good: break;
    }
    if (row.line.own) return {Level::Good, percent, row.worst->percent >= 100.0 ? QObject::tr("Covers the whole line") : QObject::tr("Covers %1 of the line").arg(percent), {}};
    return {Level::Good, percent, row.worst->percent <= 0.0 ? QObject::tr("Does not reach into this line") : QObject::tr("Reaches %1 into this line").arg(percent), {}};
}

Verdict verdict_of(const study::LoadRow& row) {
    if (!row.percent) return {Verdict::Level::Good, QObject::tr("Clear"), QObject::tr("Load never gets near it"), {}};
    const QString percent = QString("%1%").arg(*row.percent, 0, 'f', 0);
    const QString text = QObject::tr("Picks up at %1 of the maximum load, which is %2 A").arg(percent).arg(row.amps, 0, 'f', 0);
    return {row.good() ? Verdict::Level::Good : Verdict::Level::Problem, percent, text, {}};
}

Verdict verdict_of(const study::CoverageOutcome& relay) {
    using Level = Verdict::Level;
    if (!relay.problem.empty()) return {Level::Good, {}, QString::fromStdString(relay.problem), {}};
    QStringList wrong;
    for (const auto& r : relay.rows) {
        const Verdict v = verdict_of(r);
        if (v.level == Level::Problem) wrong << QString::fromStdString(r.element) + ": " + v.text;
    }
    for (const auto& r : relay.load) {
        if (!r.good()) wrong << QString::fromStdString(r.element) + ": " + verdict_of(r).text;
    }
    const QString old = relay.search_again ? QObject::tr("The model, the relay or the types of fault have changed since the search. Another outage may be the worst one now.") : QString();
    if (!wrong.isEmpty()) return {Level::Problem, wrong.size() == 1 ? QObject::tr("1 problem") : QObject::tr("%1 problems").arg(wrong.size()), wrong.join("\n"), old};
    if (!relay.searched) return {Level::Note, QObject::tr("not searched"), QObject::tr("Find the worst cases to see how far it reaches"), {}};
    if (relay.search_again) return {Level::Note, QObject::tr("search again"), QObject::tr("Search again"), old};
    if (relay.unsolved) return {Level::Note, QObject::tr("%1 not tried").arg(relay.unsolved), QObject::tr("Every element reaches as far as it should, ") + unsolved_text(relay.unsolved), {}};
    return {Level::Good, QObject::tr("Good"), QObject::tr("Every element reaches as far as it should"), {}};
}

Verdict verdict_of(const study::FlowOutcome& r, bool accepted) {
    Verdict v;
    if (!r.problem.empty()) {
        v = {Verdict::Level::Problem, QObject::tr("Problem"), QString::fromStdString(r.problem), {}};
        return r.numbers ? finish(std::move(v), r.changes, accepted) : v;
    }
    QStringList parts;
    if (r.low) parts << QObject::tr("%1 low voltage").arg(r.low);
    if (r.high) parts << QObject::tr("%1 high voltage").arg(r.high);
    if (r.overloaded) parts << QObject::tr("%1 overloaded").arg(r.overloaded);
    if (r.swing_over) parts << QObject::tr("swing bus beyond its Mvar limits");
    const int limits = r.low + r.high + r.overloaded + r.swing_over;
    if (parts.isEmpty()) {
        v.text = QObject::tr("Good");
    } else {
        v = {Verdict::Level::Problem, QObject::tr("%1 limits").arg(limits), parts.join(", "), {}};
        if (limits == 1) v.brief = QObject::tr("1 limit");
    }
    return finish(std::move(v), r.changes, accepted);
}

// ---------------------------------------------------------------------------

CaseList::CaseList(QWidget* parent) : QWidget(parent), tree_(new QTreeWidget), empty_(new QLabel), new_(new QToolButton) {
    auto* bar = new QToolBar;
    bar->setIconSize(QSize(16, 16));
    new_->setPopupMode(QToolButton::InstantPopup);
    new_->setToolTip(tr("New study, contingency or case"));
    bar->addWidget(new_);
    const auto add = [&](const QString& text, const QString& tip, void (CaseList::*signal)(CaseRef)) {
        QAction* a = bar->addAction(text);
        a->setToolTip(tip);
        connect(a, &QAction::triggered, this, [this, signal] {
            if (const auto ref = selected()) emit (this->*signal)(*ref);
        });
        return a;
    };
    run_ = add(tr("Show"), tr("Show on the diagram (double-click)"), &CaseList::run_requested);
    edit_ = add(tr("Edit..."), tr("Edit"), &CaseList::edit_requested);
    duplicate_ = add(tr("Duplicate"), tr("Duplicate, with everything in it"), &CaseList::duplicate_requested);
    delete_ = add(tr("Delete"), tr("Delete"), &CaseList::delete_requested);

    empty_->setText(tr("No studies yet.\n\nA coordination study shows the relay pairs of the terminals you choose, with their worst cases.\n\n"
                       "A power flow study solves the model under different contingencies: lines out, other load levels, other taps."));
    empty_->setWordWrap(true);
    empty_->setProperty("role", "muted");
    empty_->setContentsMargins(12, 12, 12, 12);
    empty_->setAlignment(Qt::AlignTop | Qt::AlignLeft);

    tree_->setHeaderHidden(true);
    tree_->setColumnCount(2); // name, result
    tree_->header()->setStretchLastSection(false);
    tree_->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    tree_->header()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    tree_->setIconSize(QSize(16, 16));
    tree_->setIndentation(14);
    tree_->setContextMenuPolicy(Qt::CustomContextMenu);
    tree_->setExpandsOnDoubleClick(false); // it shows the row instead
    tree_->installEventFilter(this);
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    layout->addWidget(bar);
    layout->addWidget(empty_, 1);
    layout->addWidget(tree_, 1);

    connect(tree_, &QTreeWidget::itemSelectionChanged, this, [this] {
        update_buttons();
        emit selection_changed();
    });
    connect(tree_, &QTreeWidget::itemActivated, this, [this] { run_->trigger(); });
    connect(tree_, &QTreeWidget::customContextMenuRequested, this, [this](const QPoint& at) {
        if (!selected() || !tree_->itemAt(at)) return;
        QMenu menu(this);
        menu.addActions({run_, edit_, duplicate_, delete_});
        menu.addSeparator();
        for (QAction* a : more_) {
            if (a->isEnabled()) menu.addAction(a);
        }
        menu.exec(tree_->viewport()->mapToGlobal(at));
    });
    update_buttons();
}

void CaseList::set_new_actions(const QList<QAction*>& actions) {
    auto* menu = new QMenu(new_);
    menu->addActions(actions);
    new_->setMenu(menu);
}

void CaseList::set_more_actions(const QList<QAction*>& actions) { more_ = actions; }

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
    cases_ = study.cases;

    const auto keep = selected();
    std::set<std::pair<Type, int>> closed;
    for (QTreeWidgetItemIterator it(tree_); *it; ++it) {
        const QVariant ref = (*it)->data(0, kCaseRole);
        if (ref.isValid() && (*it)->childCount() > 0 && !(*it)->isExpanded()) closed.insert({ref.value<CaseRef>().type, ref.value<CaseRef>().id});
    }
    {
        const QSignalBlocker quiet(tree_);
        tree_->clear();
        const NetworkModel& net = study.network;
        const auto add = [&](auto* parent, CaseRef ref, const QString& name, const QString& icon, const QString& tip) {
            auto* row = new QTreeWidgetItem(parent, {name});
            row->setIcon(0, themed_icon(icon));
            row->setToolTip(0, tip);
            row->setData(0, kCaseRole, QVariant::fromValue(ref));
            return row;
        };
        const auto with_notes = [](QString text, const std::string& notes) { return notes.empty() ? text : text + "\n\n" + QString::fromStdString(notes); };
        const auto conditions_tip = [&net](const study::Case& c) {
            const QString text = conditions_text(net, c);
            return text.isEmpty() ? tr("The base model as it is") : text;
        };
        if (!study.cases.studies.empty()) add(tree_, {Type::Base, 0}, tr("Base model"), "bus", tr("The model without any contingency"));
        const auto pairs = study::pairs_of(study);
        pairs_in_.clear();
        relays_in_.clear();
        for (const auto& s : study.cases.studies) {
            const bool coordination = s.type == study::StudyType::Coordination;
            QStringList about{coordination ? tr("Coordination study") : tr("Power flow study")};
            if (coordination) {
                auto& keys = pairs_in_[s.id];
                for (const auto& at : study::pairs_in(study, s, pairs)) {
                    about << terminal_text(study, at.terminal);
                    for (const auto& p : at.pairs) keys.push_back(p.key());
                    for (const int id : study::relays_at(study, at.terminal)) relays_in_[s.id].push_back(id);
                }
            }
            auto* top = add(tree_, {Type::Study, s.id}, QString::fromStdString(s.name), coordination ? "coordination" : "solve", with_notes(about.join("\n"), s.notes));
            for (const auto& c : study.cases.contingencies) {
                if (c.study_id == s.id) add(top, {Type::Contingency, c.id}, QString::fromStdString(c.name), "line", with_notes(conditions_tip(c), c.notes));
            }
            top->setExpanded(!closed.contains({Type::Study, s.id}));
        }
        const auto group = [&](Type type, const QString& title, const QString& icon, const auto& cases, const auto& tip) {
            if (cases.empty()) return;
            auto* top = new QTreeWidgetItem(tree_, {title});
            top->setFlags(Qt::ItemIsEnabled);
            for (const auto& c : cases) add(top, {type, c.id}, QString::fromStdString(c.name), icon, tip(c));
            top->setExpanded(true);
        };
        group(Type::PowerFlow, tr("Single power flow cases"), "solve", study.cases.power_flow, conditions_tip);
        group(Type::Fault, tr("Single fault cases"), "fault", study.cases.fault, [&net](const study::FaultCase& c) {
            const QString text = conditions_text(net, c);
            return text.isEmpty() ? fault_text(net, c) : fault_text(net, c) + "\n" + text;
        });
    }
    const bool any = tree_->topLevelItemCount() > 0;
    tree_->setVisible(any);
    empty_->setVisible(!any);
    if (keep) select(*keep);
    mark_results();
    mark_shown();
    update_buttons();
}

void CaseList::show_results(const study::StudyResults* results) {
    waiting_ = !results;
    if (results) results_ = *results;
    mark_results();
}

void CaseList::mark_results() {
    const Theme& theme = ThemeManager::instance().current();
    const QSignalBlocker quiet(tree_);
    for (QTreeWidgetItemIterator it(tree_); *it; ++it) {
        const QVariant entry = (*it)->data(0, kCaseRole);
        if (!entry.isValid()) continue;
        const auto ref = entry.value<CaseRef>();
        std::optional<Verdict> v;
        if (const auto keys = pairs_in_.find(ref.id); ref.type == Type::Study && keys != pairs_in_.end()) {
            int problems = 0;
            int known = 0;
            int unsearched = 0;
            for (const auto& key : keys->second) {
                const auto r = std::find_if(results_.pairs.begin(), results_.pairs.end(), [&key](const auto& o) { return o.key == key; });
                if (r == results_.pairs.end()) continue;
                ++known;
                problems += verdict_of(*r).level == Verdict::Level::Problem;
                unsearched += r->problem.empty() && (!r->searched || r->search_again);
            }
            for (const int id : relays_in_[ref.id]) {
                const auto r = std::find_if(results_.coverage.begin(), results_.coverage.end(), [id](const auto& o) { return o.relay_id == id; });
                if (r == results_.coverage.end() || !r->problem.empty()) continue;
                ++known;
                problems += verdict_of(*r).level == Verdict::Level::Problem;
                unsearched += !r->searched || r->search_again;
            }
            if (problems) v = Verdict{Verdict::Level::Problem, problems == 1 ? tr("1 problem") : tr("%1 problems").arg(problems), tr("%1 of %2 pairs and relays need attention").arg(problems).arg(known), {}};
            else if (unsearched) v = Verdict{Verdict::Level::Note, tr("to search"), tr("%1 of %2 pairs and relays have to be searched for their worst cases").arg(unsearched).arg(known), {}};
            else if (known) v = Verdict{Verdict::Level::Good, tr("Good"), tr("%1 pairs and relays without problems").arg(known), {}};
        } else if (ref.type == Type::Contingency) {
            const auto* c = find_by(cases_.contingencies, &study::Contingency::id, ref.id);
            if (const auto* r = find_by(results_.flows, &study::FlowOutcome::contingency_id, ref.id); r && c) v = verdict_of(*r, c->accepted.has_value());
        } else {
            continue;
        }
        (*it)->setText(1, v ? v->brief : QString());
        if (!v) continue;
        const bool problem = v->level == Verdict::Level::Problem;
        (*it)->setForeground(1, waiting_ || !problem ? theme.muted : theme.diagram.fault);
        (*it)->setToolTip(1, v->details.isEmpty() ? v->text : v->text + "\n" + v->details);
    }
}

void CaseList::set_shown(int contingency, std::optional<CaseRef> shown, bool changed) {
    opened_ = contingency;
    shown_ = shown;
    shown_changed_ = changed;
    mark_shown();
}

void CaseList::mark_shown() {
    for (QTreeWidgetItemIterator it(tree_); *it; ++it) {
        const QVariant entry = (*it)->data(0, kCaseRole);
        if (!entry.isValid()) continue;
        const auto ref = entry.value<CaseRef>();
        const bool shown = shown_ && ref == *shown_;
        const bool open = ref.type == Type::Contingency ? ref.id == opened_ : ref.type == Type::Base && opened_ == 0;
        QFont font = tree_->font();
        font.setBold(shown || open);
        font.setItalic(shown && shown_changed_);
        (*it)->setFont(0, font);
    }
}

void CaseList::select(CaseRef ref) {
    for (QTreeWidgetItemIterator it(tree_); *it; ++it) {
        const QVariant entry = (*it)->data(0, kCaseRole);
        if (entry.isValid() && entry.value<CaseRef>() == ref) tree_->setCurrentItem(*it);
    }
}

std::optional<CaseRef> CaseList::selected() const {
    const auto items = tree_->selectedItems();
    if (items.isEmpty() || !items.first()->data(0, kCaseRole).isValid()) return std::nullopt;
    return items.first()->data(0, kCaseRole).value<CaseRef>();
}

void CaseList::update_buttons() {
    const auto ref = selected();
    run_->setEnabled(ref.has_value());
    for (QAction* a : {edit_, duplicate_, delete_}) a->setEnabled(ref && ref->type != Type::Base);
}

} // namespace vail::app
