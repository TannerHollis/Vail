// The part of MainWindow that deals with studies, contingencies and single cases. See docs/STUDIES.md.

#include "main_window.hpp"

#include "case_dialogs.hpp"
#include "case_tools.hpp"
#include "theme.hpp"

#include <QApplication>
#include <QDockWidget>
#include <QFrame>
#include <QLabel>
#include <QPushButton>
#include <QStatusBar>
#include <QToolBar>

#include <algorithm>

namespace vail::app {

using study::StudyType;
using Type = CaseRef::Type;

namespace {

/// Call f with the list that holds this type of entry.
template <class Cases, class F>
auto with_list(Cases& cases, Type type, F f) {
    switch (type) {
        case Type::PowerFlow: return f(cases.power_flow);
        case Type::Fault: return f(cases.fault);
        case Type::Study: return f(cases.studies);
        case Type::Contingency: return f(cases.contingencies);
        default: return f(cases.pair_cases);
    }
}

/// What was just made or changed on purpose is what later results are compared with.
void accept_now(Study& edited, const study::Scope& scope) {
    QApplication::setOverrideCursor(Qt::WaitCursor);
    study::accept(edited.cases, study::evaluate(edited, scope));
    QApplication::restoreOverrideCursor();
}

} // namespace

// --- The open contingency ---------------------------------------------------

const study::Contingency* MainWindow::contingency() const { return find_case(doc_.study().cases.contingencies, contingency_); }

const study::CaseStudy* MainWindow::open_study() const {
    const auto* c = contingency();
    return c ? find_case(doc_.study().cases.studies, c->study_id) : nullptr;
}

const study::Case* MainWindow::conditions() const {
    if (look_) return &look_->entry;
    return contingency();
}

/// The network everything on screen is solved for: the base model, or a copy with the open contingency applied.
const NetworkModel& MainWindow::network() const { return working_ ? *working_ : doc_.network(); }

void MainWindow::apply_conditions() {
    const study::Case* c = conditions();
    applied_ = c ? *c : study::Case{};
    working_ = c ? std::make_shared<const NetworkModel>(study::with_conditions(doc_.network(), *c)) : nullptr;
    fault_panel_->set_conditions(c, look_ ? pair_name(doc_.study(), look_->key) : QString());
    scene_->set_contingency(c);
    coordination_->set_conditions(working_);
    relays_->set_conditions(working_);
}

void MainWindow::leave_conditions() {
    fault_panel_->clear_location();
    scene_->set_results(std::nullopt);
    scene_->set_fault(std::nullopt);
    shown_flow_.reset();
    contingency_ = 0;
    look_.reset();
}

void MainWindow::open_contingency(int id) {
    leave_conditions();
    contingency_ = id;
    apply_conditions();
    coordination_->set_study(doc_, nullptr, Document::Change::Relays);
    relays_->set_study(doc_, nullptr, Document::Change::Relays);
    update_shown();
}

bool MainWindow::follow_contingency(bool network_changed) {
    const bool had_any = working_ != nullptr;
    const bool other_file = opened_study_file_ != doc_.opened();
    if (std::exchange(opened_study_file_, doc_.opened()) != doc_.opened()) contingency_ = 0;
    if (look_) {
        const auto& cases = doc_.study().cases;
        const auto* stored = look_->entry.custom ? find_case(cases.pair_cases, look_->entry.id) : nullptr;
        if (stored) look_->entry = *stored;
        const bool there = look_->key.backup_id == 0 ? find_number(doc_.study().relay_groups, look_->key.primary_id) != nullptr : study::pair_of(doc_.study(), look_->key).has_value();
        const bool gone = other_file || (look_->entry.custom && !stored) || !there ||
                          study::conditions_problem(doc_.network(), look_->entry) || !edit::exists(doc_.network(), look_->entry.at());
        if (gone) look_.reset();
    }
    if (!contingency()) contingency_ = 0;
    const study::Case* c = conditions();
    const bool left = !c && had_any; // deleted, or another file
    const bool conditions_changed = c && *c != applied_;
    if (left) leave_conditions();
    if (left || conditions_changed || (c && network_changed)) apply_conditions();
    return left || conditions_changed;
}

void MainWindow::switch_service() {
    const bool of_pair = open_pair_case() != nullptr;
    const study::Case* c = of_pair ? static_cast<const study::Case*>(open_pair_case()) : contingency();
    const auto refs = scene_->selected();
    // All of them go the way of the first that can.
    const auto first = std::find_if(refs.begin(), refs.end(), [](Ref r) { return study::can_be_out(r.kind); });
    if (first == refs.end()) return;
    if (!c && look_) {
        statusBar()->showMessage(tr("Vail found this case. Go back to the base model, or make a case of your own, to change what is in service."), 10000);
        return;
    }
    if (!c && std::any_of(refs.begin(), refs.end(), [this](Ref r) { return scene_->switched_by_case(r); })) {
        statusBar()->showMessage(tr("The case on the diagram decides whether this is in service. Edit that case to change it."), 10000);
        return;
    }
    const bool to_service = !study::in_service(network(), *first);
    Study edited = doc_.study();
    if (!c) { // the base model
        for (const Ref& ref : refs) {
            if (study::can_be_out(ref.kind)) study::set_in_service(edited.network, ref, to_service);
        }
        doc_.commit(to_service ? tr("Put in Service") : tr("Take Out of Service"), std::move(edited), Document::Change::Network);
        return;
    }
    study::Case& draft = of_pair ? static_cast<study::Case&>(*find_case(edited.cases.pair_cases, c->id)) : *find_case(edited.cases.contingencies, c->id);
    for (const Ref& ref : refs) {
        if (!study::can_be_out(ref.kind)) continue;
        std::erase(draft.outages, ref);
        std::erase(draft.restored, ref);
        if (study::in_service(doc_.network(), ref) != to_service) (to_service ? draft.restored : draft.outages).push_back(ref);
    }
    if (of_pair) accept_pair_case(edited, draft.id);
    else accept_now(edited, {.contingency = draft.id});
    const QString name = QString::fromStdString(draft.name);
    doc_.commit((to_service ? tr("Put in Service in %1") : tr("Take Out in %1")).arg(name), std::move(edited), Document::Change::Cases);
}

// --- Showing ----------------------------------------------------------------

std::optional<study::FaultCase> MainWindow::saved_fault(int id) const {
    const auto& cases = doc_.study().cases;
    if (look_) {
        const auto* c = find_case(cases.pair_cases, id);
        return c && c->custom ? std::optional(study::as_case(*c)) : std::nullopt;
    }
    const auto* c = find_case(cases.fault, id);
    return c ? std::optional(*c) : std::nullopt;
}

std::optional<study::PowerFlowCase> MainWindow::saved_flow(int id) const {
    if (contingency_) return id == contingency_ && contingency() && open_study() ? std::optional(study::as_case(*open_study(), *contingency())) : std::nullopt;
    const auto* c = find_case(doc_.study().cases.power_flow, id);
    return c ? std::optional(*c) : std::nullopt;
}

study::PowerFlowCase MainWindow::flow_to_solve() const {
    if (const auto* c = contingency()) return study::as_case(*open_study(), *c);
    study::PowerFlowCase flow;
    if (look_) static_cast<study::Case&>(flow) = look_->entry;
    flow.id = 0; // nothing keeps this one
    return flow;
}

QString MainWindow::run_case(CaseRef ref, bool quiet) {
    const auto& cases = doc_.study().cases;
    switch (ref.type) {
        case Type::Base: open_contingency(0); return {};
        case Type::PowerFlow:
        case Type::Fault: {
            if (conditions()) open_contingency(0);
            if (ref.type == Type::Fault) {
                const auto* c = find_case(cases.fault, ref.id);
                return c ? show_fault_case(*c) : tr("There is no such case.");
            }
            const auto* c = find_case(cases.power_flow, ref.id);
            return c ? solve_power_flow(*c, quiet) : tr("There is no such case.");
        }
        case Type::Study: {
            const auto* s = find_case(cases.studies, ref.id);
            if (!s) return tr("There is no such study.");
            const bool pairs = s->type == StudyType::Coordination;
            if (pairs) list_study(ref.id);
            else show_study_results(ref.id);
            if (pairs) pair_cases_dock_->show();
            show_window(pairs ? coordination_window_ : flow_window_);
            return {};
        }
        case Type::Contingency:
            if (!find_case(cases.contingencies, ref.id)) return tr("There is no such contingency.");
            open_contingency(ref.id);
            return solve_power_flow(flow_to_solve(), quiet);
        case Type::PairCase: {
            const auto* c = find_case(cases.pair_cases, ref.id);
            const auto* pair = c ? find_case(cases.pairs, c->pair_id) : nullptr;
            if (!pair) return tr("There is no such case.");
            show_pair_cases(pair->key());
            return look_at(pair->key(), study::PairCase(*c));
        }
    }
    return {};
}

QString MainWindow::show_fault_case(const study::FaultCase& c) {
    fault_panel_->load(doc_.network(), c);
    inspector_->setCurrentWidget(fault_panel_);
    return run_fault();
}

void MainWindow::show_study_results(int study_id) {
    study_results_->show_study(doc_.shared_study(), study_id, runner_->busy() ? nullptr : &solved_);
}

void MainWindow::solve_studies() {
    const auto& cases = doc_.study().cases;
    const bool any = !cases.studies.empty() || !cases.pair_cases.empty() || pairs_relay_ != 0 || pair_cases_->relay_id() != 0;
    // The relay whose pairs are listed in its panel, and the one in the coordination window.
    if (any) runner_->request(doc_.shared_study(), {.relays = {pairs_relay_, pair_cases_->relay_id()}});
    else solved_ = {};
    const auto* results = any ? nullptr : &solved_;
    cases_->show_results(results);
    relays_->set_results(results);
    pair_cases_->set_study(doc_.shared_study(), results, searches_);
    mark_study();
    show_study_results(study_results_->study_id());
}

/// Keep what is on screen in step with the saved entries after a change.
void MainWindow::follow_cases(bool conditions_changed) {
    if (const int id = fault_panel_->loaded().id; id != 0) {
        const auto saved = saved_fault(id);
        if (!saved) {
            clear_fault();
        } else if (*saved != fault_panel_->loaded()) {
            fault_panel_->load(doc_.network(), *saved);
            run_fault();
        }
    } else if (conditions_changed && fault_panel_->has_location()) {
        run_fault();
    }
    if (shown_flow_ && shown_flow_->id != 0) {
        const auto saved = saved_flow(shown_flow_->id);
        if (saved) shown_flow_->name = saved->name;
        if (saved && contingency_ && *saved != *shown_flow_) {
            solve_power_flow(*saved, true);
        } else if (!saved || *saved != *shown_flow_) {
            shown_flow_.reset();
            scene_->set_results(std::nullopt);
        }
    } else if (conditions_changed && shown_flow_) {
        solve_power_flow(flow_to_solve(), true);
    }
    update_shown();
}

void MainWindow::update_shown() {
    std::optional<CaseRef> shown;
    bool changed = false;
    QString name;
    QString conditions;
    const auto* open = contingency();
    const study::Case* conditions_open = this->conditions();
    if (fault_panel_->has_location()) {
        const auto& c = fault_panel_->loaded();
        changed = fault_panel_->case_changed();
        if (c.id != 0) {
            shown = {look_ ? Type::PairCase : Type::Fault, c.id};
            name = QString::fromStdString(c.name);
        }
        conditions = conditions_text(doc_.network(), fault_panel_->fault());
    } else if (shown_flow_) {
        if (shown_flow_->id != 0 && !open) shown = {Type::PowerFlow, shown_flow_->id};
        name = QString::fromStdString(shown_flow_->name);
        conditions = conditions_text(doc_.network(), *shown_flow_);
    }
    cases_->set_shown(look_ ? -1 : contingency_, shown, changed);
    const auto asked = fault_panel_->has_location() ? std::optional(fault_panel_->fault()) : std::nullopt;
    coordination_->set_fault(scene_->fault(), asked ? &*asked : nullptr);
    relays_->set_fault(scene_->fault());
    save_fault_->setEnabled(fault_panel_->has_location());
    save_fault_->setText(look_ && look_->key.backup_id != 0 ? tr("Add &Fault to Pair") : tr("Save Fault as &Case..."));
    if (changed) name += tr(" (changed)");

    // With other conditions open the banner says all this.
    banner_row_->setVisible(conditions_open != nullptr);
    edit_open_->setVisible(open || open_pair_case());
    if (conditions_open) {
        // What is open, then what that changes.
        const QString changes = conditions_text(doc_.network(), *conditions_open);
        QStringList parts{"<b>" + (open ? QString::fromStdString(open->name) : pair_name(doc_.study(), look_->key)).toHtmlEscaped() + "</b>"};
        if (open) parts[0] += " " + tr("in %1").arg(QString::fromStdString(open_study()->name).toHtmlEscaped());
        if (look_ && look_->entry.custom) parts << QString::fromStdString(look_->entry.name).toHtmlEscaped();
        parts << (changes.isEmpty() ? tr("The base model as it is") : changes.toHtmlEscaped());
        banner_text_->setText(parts.join(" &nbsp;&middot;&nbsp; "));
        showing_->setText(look_ && fault_panel_->has_location() ? fault_text(doc_.network(), fault_panel_->fault()) : QString());
    } else {
        showing_->setText(name.isEmpty() ? conditions : conditions.isEmpty() ? tr("Case: %1").arg(name) : tr("Case: %1. %2").arg(name, conditions));
    }
    update_case_actions();
}

/// The power flow study that a new contingency goes into: that of the selected row, or else the open one.
int MainWindow::chosen_study() const {
    const auto& cases = doc_.study().cases;
    if (const auto ref = cases_->selected()) {
        if (ref->type == Type::Study) {
            const auto* s = find_case(cases.studies, ref->id);
            return s && s->type == StudyType::PowerFlow ? ref->id : 0;
        }
        if (const int c = chosen_contingency(); c && ref->type != Type::Base) return find_case(cases.contingencies, c)->study_id;
    }
    return open_study() ? open_study()->id : 0;
}

/// The contingency of the selected row, or the first one of the selected study, or else the open one.
int MainWindow::chosen_contingency() const {
    const auto& cases = doc_.study().cases;
    if (const auto ref = cases_->selected()) {
        if (ref->type == Type::Contingency && find_case(cases.contingencies, ref->id)) return ref->id;
        if (ref->type == Type::Study) {
            for (const auto& c : cases.contingencies) {
                if (c.study_id == ref->id) return c.id;
            }
            return 0;
        }
    }
    return contingency() ? contingency_ : 0;
}

void MainWindow::update_case_actions() {
    const auto ref = cases_->selected();
    new_contingency_->setEnabled(chosen_study() != 0);
    add_outages_->setEnabled(chosen_contingency() != 0);
    const study::Case* c = contingency();
    if (!c) c = open_pair_case();
    const auto refs = scene_->selected();
    const auto first = std::find_if(refs.begin(), refs.end(), [](Ref r) { return study::can_be_out(r.kind); });
    switch_service_->setEnabled(first != refs.end());
    const bool in = first == refs.end() || study::in_service(network(), *first);
    const QString name = c ? QString::fromStdString(c->name).replace("&", "&&") : QString();
    switch_service_->setText(!c ? (in ? tr("Take &Out of Service") : tr("&Put in Service")) : in ? tr("Take &Out in \"%1\"").arg(name) : tr("&Put in Service in \"%1\"").arg(name));
}

// --- Making and changing ----------------------------------------------------

void MainWindow::commit_cases(const QString& what, Study edited, std::optional<CaseRef> select) {
    doc_.commit(what, std::move(edited), Document::Change::Cases);
    cases_dock_->show();
    if (select) cases_->select(*select);
}

void MainWindow::new_flow_study() {
    Study edited = doc_.study();
    study::CaseStudy s;
    s.id = next_id(edited.cases.studies);
    s.type = StudyType::PowerFlow;
    s.name = study::free_study_name(edited.cases, tr("Power flow study").toStdString());
    if (CaseStudyDialog(edited, s, front()).exec() != QDialog::Accepted) return;
    study::Contingency normal;
    normal.id = next_id(edited.cases.contingencies);
    normal.study_id = s.id;
    normal.name = tr("Normal").toStdString();
    edited.cases.studies.push_back(s);
    edited.cases.contingencies.push_back(normal);
    accept_now(edited, {.study = s.id});
    const CaseRef ref{Type::Contingency, normal.id};
    commit_cases(tr("Add Study"), std::move(edited), ref);
    run_case({Type::Study, s.id});
    run_case(ref);
}

void MainWindow::new_contingency() {
    const int in = chosen_study();
    if (!in) return;
    Study edited = doc_.study();
    study::Contingency c;
    c.id = next_id(edited.cases.contingencies);
    c.study_id = in;
    c.name = study::free_contingency_name(edited.cases, in, tr("Contingency").toStdString());
    if (CaseDialog(edited, c, front()).exec() != QDialog::Accepted) return;
    edited.cases.contingencies.push_back(c);
    accept_now(edited, {.contingency = c.id});
    const CaseRef ref{Type::Contingency, c.id};
    commit_cases(tr("Add Contingency"), std::move(edited), ref);
    run_case(ref);
}

void MainWindow::add_outages() {
    const auto* from = find_case(doc_.study().cases.contingencies, chosen_contingency());
    if (!from) return;
    OutagesDialog dialog(doc_.study(), *from, front());
    if (dialog.exec() != QDialog::Accepted) return;
    Study edited = doc_.study();
    const int study_id = from->study_id;
    if (study::add_outages(edited, from->id, dialog.chosen()) == 0) return;
    commit_cases(tr("Add Outages"), std::move(edited));
    run_case({Type::Study, study_id});
}

void MainWindow::accept_results(int study_id) {
    if (runner_->busy()) return;
    Study edited = doc_.study();
    study::StudyResults mine;
    for (const auto& r : solved_.flows) {
        const auto* c = find_case(edited.cases.contingencies, r.contingency_id);
        if (c && c->study_id == study_id) mine.flows.push_back(r);
    }
    study::accept(edited.cases, mine);
    doc_.commit(tr("Accept Results"), std::move(edited), Document::Change::Cases);
}

void MainWindow::new_power_flow_case() {
    Study edited = doc_.study();
    study::PowerFlowCase c;
    c.id = next_id(edited.cases.power_flow);
    c.name = free_name(edited.cases.power_flow, tr("Power flow").toStdString());
    if (CaseDialog(edited, c, front()).exec() != QDialog::Accepted) return;
    edited.cases.power_flow.push_back(c);
    commit_cases(tr("Add Case"), std::move(edited), CaseRef{Type::PowerFlow, c.id});
    statusBar()->showMessage(tr("Double-click a case to run it."));
}

void MainWindow::save_fault() {
    if (!fault_panel_->has_location()) return;
    if (look_ && look_->key.backup_id != 0) save_pair_case();
    else save_fault_case();
}

void MainWindow::save_fault_case() {
    Study edited = doc_.study();
    auto c = fault_panel_->fault();
    if (auto* saved = contingency_ ? nullptr : find_case(edited.cases.fault, c.id)) {
        if (*saved == c) return;
        *saved = c;
        doc_.commit(tr("Change Case"), std::move(edited), Document::Change::Cases);
        return;
    }
    c.id = next_id(edited.cases.fault);
    c.name = free_name(edited.cases.fault, fault_text(edited.network, c).toStdString());
    if (CaseDialog(edited, c, front()).exec() != QDialog::Accepted) return;
    edited.cases.fault.push_back(c);
    const CaseRef ref{Type::Fault, c.id};
    commit_cases(tr("Add Case"), std::move(edited), ref);
    run_case(ref);
}

void MainWindow::edit_case(CaseRef ref) {
    if (ref.type == Type::Base) return;
    Study edited = doc_.study();
    // The dialog reads the study as it is, and writes into a draft of one entry.
    const auto edit = [&](auto& all, auto make_dialog) {
        auto* saved = find_case(all, ref.id);
        if (!saved) return false;
        auto draft = *saved;
        if (make_dialog(draft).exec() != QDialog::Accepted || draft == *saved) return false;
        *saved = draft;
        return true;
    };
    auto& cases = edited.cases;
    bool changed = false;
    switch (ref.type) {
        case Type::PowerFlow: changed = edit(cases.power_flow, [&](auto& d) { return CaseDialog(edited, d, front()); }); break;
        case Type::Fault: changed = edit(cases.fault, [&](auto& d) { return CaseDialog(edited, d, front()); }); break;
        case Type::Study: changed = edit(cases.studies, [&](auto& d) { return CaseStudyDialog(edited, d, front()); }); break;
        case Type::PairCase:
            changed = edit(cases.pair_cases, [&](auto& d) { return CaseDialog(edited, d, front()); });
            if (changed) accept_pair_case(edited, ref.id);
            break;
        case Type::Contingency: {
            const auto* before = find_case(doc_.study().cases.contingencies, ref.id);
            changed = edit(cases.contingencies, [&](auto& d) { return CaseDialog(edited, d, front()); });
            // Other conditions were chosen on purpose, so their results are the ones to compare with.
            auto same = *find_case(cases.contingencies, ref.id);
            same.name = before->name;
            if (changed && static_cast<const study::Case&>(same) != static_cast<const study::Case&>(*before)) accept_now(edited, {.contingency = ref.id});
            break;
        }
        case Type::Base: break;
    }
    if (!changed) return;
    const bool on_screen = ref.type == Type::PowerFlow && !contingency_ && shown_flow_ && shown_flow_->id == ref.id;
    const QString what = ref.type == Type::Study ? tr("Change Study") : ref.type == Type::Contingency ? tr("Change Contingency") : tr("Change Case");
    doc_.commit(what, std::move(edited), Document::Change::Cases);
    if (on_screen && !shown_flow_) run_case(ref); // its result was dropped
}

void MainWindow::duplicate_case(CaseRef ref) {
    Study edited = doc_.study();
    auto& cases = edited.cases;
    int id = 0;
    if (ref.type == Type::Study) id = study::duplicate_study(cases, ref.id);
    else if (ref.type == Type::Contingency) id = study::duplicate_contingency(cases, ref.id);
    else if (ref.type != Type::Base) {
        id = with_list(cases, ref.type, [&](auto& all) {
            const auto* saved = find_case(all, ref.id);
            if (!saved) return 0;
            auto copy = *saved;
            copy.id = next_id(all);
            copy.uid = new_identity();
            const std::string wanted = tr("%1 copy").arg(QString::fromStdString(copy.name)).toStdString();
            copy.name = free_name(all, wanted);
            all.push_back(copy);
            return copy.id;
        });
    }
    if (id == 0) return;
    const QString what = ref.type == Type::Study ? tr("Duplicate Study") : ref.type == Type::Contingency ? tr("Duplicate Contingency") : tr("Duplicate Case");
    commit_cases(what, std::move(edited), CaseRef{ref.type, id});
}

void MainWindow::delete_case(CaseRef ref) {
    if (ref.type == Type::Base) return;
    Study edited = doc_.study();
    const bool there = with_list(edited.cases, ref.type, [&](auto& all) { return find_case(all, ref.id) != nullptr; });
    if (!there) return;
    QString what = tr("Delete Case");
    if (ref.type == Type::Study) {
        study::remove_study(edited.cases, ref.id);
        what = tr("Delete Study");
    } else if (ref.type == Type::Contingency) {
        study::remove_contingency(edited.cases, ref.id);
        what = tr("Delete Contingency");
    } else {
        with_list(edited.cases, ref.type, [&](auto& all) { return std::erase_if(all, [&](const auto& c) { return c.id == ref.id; }); });
    }
    doc_.commit(what, std::move(edited), Document::Change::Cases);
}

} // namespace vail::app
