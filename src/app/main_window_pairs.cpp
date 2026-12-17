// The part of MainWindow that deals with coordination pairs and their cases. See docs/COORDINATION_STUDY.md.

#include "main_window.hpp"

#include "breaker_dialog.hpp"
#include "case_dialogs.hpp"
#include "case_tools.hpp"
#include "pair_dialog.hpp"

#include <vail/edit/relay_edit.hpp>
#include <vail/io/model_io.hpp>
#include <vail/study/pairs.hpp>

#include <QApplication>
#include <QDockWidget>
#include <QInputDialog>
#include <QLabel>
#include <QPushButton>
#include <QStatusBar>
#include <QToolBar>

#include <set>

namespace vail::app {

using study::PairKey;
using What = PairCasesPanel::Row::What;

void accept_pair_case(Study& edited, int case_id) {
    const auto* c = find_case(edited.cases.pair_cases, case_id);
    const auto* settings = c ? find_case(edited.cases.pairs, c->pair_id) : nullptr;
    const auto pair = settings ? study::pair_of(edited, settings->key()) : std::nullopt;
    if (!pair) return;
    QApplication::setOverrideCursor(Qt::WaitCursor);
    study::StudyResults one;
    one.pairs = study::evaluate_pairs(edited, {*pair});
    QApplication::restoreOverrideCursor();
    for (auto& p : one.pairs) std::erase_if(p.cases, [case_id](const auto& o) { return o.case_id != case_id; });
    study::accept(edited.cases, one);
}

void MainWindow::build_pair_panel() {
    searcher_ = new SearchRunner(this);
    pair_cases_ = new PairCasesPanel;
    pair_cases_dock_ = new QDockWidget(tr("Study"), coordination_window_);
    pair_cases_dock_->setObjectName("pair_cases");
    pair_cases_dock_->setWidget(pair_cases_);
    coordination_window_->addDockWidget(Qt::LeftDockWidgetArea, pair_cases_dock_);
    connect(pair_cases_dock_, &QDockWidget::visibilityChanged, this, [this](bool visible) {
        // A panel that was hidden comes back as small as it can be.
        if (!visible || pair_cases_dock_->isFloating()) return;
        QTimer::singleShot(0, this, [this] {
            const int wanted = std::min(340, coordination_window_->width() * 3 / 10);
            if (pair_cases_dock_->width() < wanted) coordination_window_->resizeDocks({pair_cases_dock_}, {wanted}, Qt::Horizontal);
        });
    });

    connect(searcher_, &SearchRunner::progress, pair_cases_, &PairCasesPanel::show_progress);
    connect(searcher_, &SearchRunner::done, this, &MainWindow::worst_found);

    connect(pair_cases_, &PairCasesPanel::look_requested, this, [this](const PairKey& key, const study::PairCase& entry) {
        if (const QString problem = look_at(key, entry); !problem.isEmpty()) tell(problem);
    });
    connect(pair_cases_, &PairCasesPanel::check_chosen, coordination_, &CoordinationPanel::show_check);
    connect(pair_cases_, &PairCasesPanel::matrix_requested, this, &MainWindow::edit_matrix);
    connect(pair_cases_, &PairCasesPanel::find_requested, this, &MainWindow::find_worst);
    connect(pair_cases_, &PairCasesPanel::stop_requested, searcher_, &SearchRunner::stop);
    connect(pair_cases_, &PairCasesPanel::search_setup_changed, this, [this](const study::CoordinationSetup& setup) {
        Study edited = doc_.study();
        edited.cases.coordination = setup;
        doc_.commit(tr("Change Search"), std::move(edited), Document::Change::Cases);
    });
    connect(pair_cases_, &PairCasesPanel::relays_requested, this, [this](int id) { pick_relays(id); });
    connect(pair_cases_, &PairCasesPanel::settings_requested, this, [this](int relay_id, const std::string& element) {
        const auto* rg = find_number(doc_.study().relay_groups, relay_id);
        if (!rg) return;
        const bool zone = find_element(rg->distance_zones, element) != nullptr;
        if (!zone && !find_element(rg->oc_elements, element)) { // a pilot signal is set at the breaker
            edit_breaker(relay_id);
            return;
        }
        relays_->select({relay_id, zone ? RelayRef::Part::Zone : RelayRef::Part::Overcurrent, element});
        relays_->open_settings(coordination_window_);
    });
    connect(pair_cases_, &PairCasesPanel::worst_chosen, this, &MainWindow::choose_worst);
    connect(pair_cases_, &PairCasesPanel::worst_wanted, this, &MainWindow::set_worst);
    connect(pair_cases_, &PairCasesPanel::worst_released, this, &MainWindow::release_worst);
    connect(pair_cases_, &PairCasesPanel::untick_requested, this, &MainWindow::untick);
    connect(pair_cases_, &PairCasesPanel::rule_out_requested, this, &MainWindow::rule_out);
    connect(pair_cases_, &PairCasesPanel::bring_back_requested, this, &MainWindow::bring_back);
    connect(pair_cases_, &PairCasesPanel::accept_requested, this, &MainWindow::accept_pair_cases);
    connect(pair_cases_, &PairCasesPanel::new_case_requested, this, &MainWindow::new_pair_case);
    connect(pair_cases_, &PairCasesPanel::edit_requested, this, [this](int id) { edit_case({CaseRef::Type::PairCase, id}); });
    connect(pair_cases_, &PairCasesPanel::delete_requested, this, [this](int id) { delete_case({CaseRef::Type::PairCase, id}); });

    connect(relays_, &RelaysPanel::breaker_wanted, this, &MainWindow::edit_breaker);
    connect(relays_, &RelaysPanel::device_wanted, this, &MainWindow::edit_device);
    connect(relays_, &RelaysPanel::move_wanted, this, [this](const RelayRef& ref, const std::string& device) {
        Study edited = doc_.study();
        const auto name = study::move_element(edited, ref.relay, ref.element, device);
        if (!name) return;
        commit_renamed(tr("Move to Another Relay"), std::move(edited), ref.relay);
        relays_->select({ref.relay, ref.part, *name});
    });
    connect(relays_, &RelaysPanel::pairs_wanted, this, [this](int relay_id) {
        pairs_relay_ = relay_id;
        solve_studies();
    });
    connect(relays_, &RelaysPanel::pair_chosen, this, &MainWindow::show_pair_cases);
    connect(relays_, &RelaysPanel::pair_switched, this, [this](const PairKey& key, bool on) {
        change_pair(on ? tr("Turn Pair On") : tr("Turn Pair Off"), key, [on](study::PairSettings& s) { s.off = !on; });
    });
    connect(relays_, &RelaysPanel::new_pair_requested, this, &MainWindow::new_pair);
    connect(relays_, &RelaysPanel::matrix_requested, this, &MainWindow::edit_matrix);
    connect(relays_, &RelaysPanel::pair_removed, this, [this](const PairKey& key) {
        Study edited = doc_.study();
        study::remove_pair(edited.cases, key);
        doc_.commit(tr("Delete Pair"), std::move(edited), Document::Change::Cases);
    });
    connect(relays_, &RelaysPanel::search_requested, this, [this](const std::vector<PairKey>& keys) {
        if (keys.empty()) return;
        show_pair_cases(keys.front());
        find_worst(keys, {});
    });
    connect(relays_, &RelaysPanel::margin_changed, this, [this](double seconds) {
        Study edited = doc_.study();
        edited.cases.coordination.min_margin_sec = seconds;
        doc_.commit(tr("Change Margin"), std::move(edited), Document::Change::Cases);
    });
}

/// Drop searches that no longer say how the pairs do.
void MainWindow::follow_pairs(Document::Change change) {
    if (change == Document::Change::Drawing) return;
    const Study& study = doc_.study();
    std::erase_if(searches_.coverage, [&study](const auto& entry) { return study::coverage_signature(study, entry.first) != entry.second.signature; });
    std::erase_if(searches_.pairs, [&study](const auto& entry) {
        const auto pair = study::pair_of(study, entry.first);
        return !pair || study::signature_of(study, pair->settings) != entry.second.signature;
    });
}

// --- Looking at a case ------------------------------------------------------

const study::PairCase* MainWindow::open_pair_case() const {
    return look_ && look_->entry.custom ? find_case(doc_.study().cases.pair_cases, look_->entry.id) : nullptr;
}

QString MainWindow::look_at(const PairKey& key, const study::PairCase& entry) {
    const bool same = look_ && look_->key == key && look_->entry == entry;
    if (same && scene_->fault() && static_cast<const study::FaultSetup&>(fault_panel_->fault()) == static_cast<const study::FaultSetup&>(entry)) return {};
    if (const auto problem = study::conditions_problem(doc_.network(), entry)) return QString::fromStdString(*problem);
    leave_conditions();
    look_ = PairLook{key, entry};
    apply_conditions();
    coordination_->set_study(doc_, nullptr, Document::Change::Relays);
    relays_->set_study(doc_, nullptr, Document::Change::Relays);
    study::FaultCase fault = study::as_case(entry);
    if (!entry.custom) fault.id = 0; // only the user's own cases are changed from the diagram
    const QString problem = show_fault_case(fault);
    if (coordination_window_->isHidden()) show_window(coordination_window_);
    coordination_->show_check(key, entry.check, study::to_ground(entry.type));
    relays_->set_results(runner_->busy() ? nullptr : &solved_);
    return problem;
}

void MainWindow::show_pair_cases(const PairKey& key) {
    const auto keys = pair_cases_->pairs();
    if (std::find(keys.begin(), keys.end(), key) == keys.end()) {
        pair_cases_->show_relay(pairs_relay_ == key.backup_id ? key.backup_id : key.primary_id);
        mark_study();
    }
    if (std::none_of(solved_.pairs.begin(), solved_.pairs.end(), [&key](const auto& o) { return o.key == key; })) solve_studies();
    pair_cases_dock_->show();
    pair_cases_dock_->raise();
    show_window(coordination_window_);
    pair_cases_->select({What::Pair, key});
}

void MainWindow::edit_breaker(int relay_id) {
    Study edited = doc_.study();
    const auto rg = std::find_if(edited.relay_groups.begin(), edited.relay_groups.end(), [relay_id](const auto& r) { return r.id == relay_id; });
    if (rg == edited.relay_groups.end()) return;
    const QString place = terminal_text(edited, {rg->branch, rg->end});
    BreakerDialog dialog(doc_.study(), *rg, place, front());
    if (dialog.exec() != QDialog::Accepted) return;
    if (io::JsonModelIO::to_json_string({}, edited.relay_groups) == io::JsonModelIO::to_json_string({}, doc_.study().relay_groups)) return;
    doc_.commit(tr("Change Breaker"), std::move(edited), Document::Change::Relays);
}

void MainWindow::edit_device(int relay_id, const std::string& device) {
    Study edited = doc_.study();
    const auto group = [&]() -> protection::RelayGroup& {
        return *std::find_if(edited.relay_groups.begin(), edited.relay_groups.end(), [relay_id](const auto& r) { return r.id == relay_id; });
    };
    if (!find_number(edited.relay_groups, relay_id)) return;
    const protection::RelayGroup& before = *find_number(doc_.study().relay_groups, relay_id);
    const auto elements = before.oc_elements.size() + before.distance_zones.size() + before.diff_elements.size();
    const bool first = device.empty() && before.devices.empty() && elements > 0;
    const std::string name = device.empty() ? edit::free_device_name(before) : device;
    if (device.empty() && !study::add_device(edited, relay_id, name)) return;

    protection::RelayDevice draft = *find_element(group().devices, name);
    std::vector<std::string> taken;
    for (const auto& d : before.devices) if (d.id != device) taken.push_back(d.id);
    QString place = tr("At %1").arg(QString::fromStdString(before.name));
    if (first) place += tr(". The %n element(s) already there will be in this relay", nullptr, static_cast<int>(elements));
    RelayDialog dialog(draft, place, taken, front());
    if (dialog.exec() != QDialog::Accepted) return;
    if (!study::rename_device(edited, relay_id, name, draft.id)) {
        tell(tr("The name \"%1\" is in use at this breaker.").arg(QString::fromStdString(draft.id)));
        return;
    }
    *find_element(group().devices, draft.id) = draft;
    if (io::JsonModelIO::to_json_string({}, edited.relay_groups) == io::JsonModelIO::to_json_string({}, doc_.study().relay_groups)) return;
    commit_renamed(device.empty() ? tr("Add Relay") : tr("Change Relay"), std::move(edited), relay_id);
    relays_->select({relay_id, RelayRef::Part::Device, draft.id});
}

void MainWindow::commit_renamed(const QString& what, Study edited, int relay_id) {
    const auto* from = find_number(doc_.study().relay_groups, relay_id);
    const auto* to = find_number(edited.relay_groups, relay_id);
    const auto follow = [&](const auto& old, const auto& now, RelayRef::Part part) {
        for (std::size_t i = 0; i < std::min(old.size(), now.size()); ++i) {
            if (old[i].id != now[i].id) coordination_->rename({relay_id, part, old[i].id}, {relay_id, part, now[i].id});
        }
    };
    follow(from->oc_elements, to->oc_elements, RelayRef::Part::Overcurrent); // they keep their order
    follow(from->distance_zones, to->distance_zones, RelayRef::Part::Zone);
    doc_.commit(what, std::move(edited), Document::Change::Relays);
}

// --- Pairs ------------------------------------------------------------------

void MainWindow::change_pair(const QString& what, const PairKey& key, const std::function<void(study::PairSettings&)>& change) {
    Study edited = doc_.study();
    change(study::settings_for(edited.cases, key));
    study::tidy_pairs(edited.cases);
    doc_.commit(what, std::move(edited), Document::Change::Cases);
}

void MainWindow::new_pair(int relay_id) {
    if (doc_.study().relay_groups.size() < 2) {
        tell(tr("A pair needs two relays. Add them first."));
        return;
    }
    study::PairSettings draft;
    draft.primary_id = relay_id;
    if (PairDialog(doc_.study(), draft, true, front()).exec() != QDialog::Accepted) return;
    change_pair(tr("Add Pair"), draft.key(), [&draft](study::PairSettings& s) {
        draft.id = s.id;
        s = draft;
    });
}

void MainWindow::edit_matrix(const PairKey& key) {
    const auto pair = study::pair_of(doc_.study(), key);
    if (!pair) return;
    study::PairSettings draft = pair->settings;
    if (PairDialog(doc_.study(), draft, false, front()).exec() != QDialog::Accepted || draft == pair->settings) return;
    change_pair(tr("Change Pair"), key, [&draft](study::PairSettings& s) {
        draft.id = s.id;
        s = draft;
    });
}

// --- Worst cases ------------------------------------------------------------

void MainWindow::find_worst(const std::vector<PairKey>& keys, const std::vector<int>& relays) {
    if (searcher_->busy()) return;
    std::vector<study::Pair> pairs;
    for (const auto& key : keys) {
        if (auto pair = study::pair_of(doc_.study(), key)) pairs.push_back(std::move(*pair));
    }
    if (pairs.empty() && relays.empty()) return;
    pair_cases_->set_searching(true);
    searcher_->start(doc_.shared_study(), std::move(pairs), relays);
}

void MainWindow::worst_found(const std::vector<study::PairSearch>& found, const std::vector<study::CoverageSearch>& coverage) {
    pair_cases_->set_searching(false);
    Study edited = doc_.study();
    int outdated = 0;
    QString problem;
    bool any = false;
    for (const auto& search : found) {
        const auto pair = study::pair_of(edited, search.key);
        if (!search.problem.empty()) problem = QString::fromStdString(search.problem);
        else if (!pair || study::signature_of(edited, pair->settings) != search.signature) ++outdated; // changed while it ran
        else {
            searches_.pairs[search.key] = search;
            study::store_worst(edited, search);
            any = true;
        }
    }
    for (const auto& search : coverage) {
        if (!search.problem.empty()) {
            if (found.empty()) problem = QString::fromStdString(search.problem);
            continue;
        }
        if (study::coverage_signature(edited, search.relay_id) != search.signature) {
            ++outdated;
            continue;
        }
        searches_.coverage[search.relay_id] = search;
        study::store_coverage(edited, search);
        any = true;
    }
    if (any) doc_.commit(tr("Find Worst Cases"), std::move(edited), Document::Change::Cases);
    tell(found.empty() && coverage.empty() ? tr("The search was stopped. Nothing was changed.")
                             : !problem.isEmpty()   ? problem
                             : found.empty()        ? tr("Found how far it reaches. Rule out what cannot happen.")
                             : outdated > 0         ? tr("The model changed during the search. Search again for %1 pairs or relays.").arg(outdated)
                                                    : tr("Found the worst cases. Rule out what cannot happen, then accept the rest."));
}

void MainWindow::rule_out(const PairCasesPanel::Row& row, const std::vector<Ref>& outages) {
    const PairKey key = row.key;
    const bool alone = row.what == What::Line;
    bool ok = false;
    const QString note = QInputDialog::getText(front(), tr("Rule Out"),
                                               (alone ? tr("%1\n\nThis no longer counts for how far this relay reaches, for any element.\nWhy not? (optional)") : tr("%1\n\nThis no longer counts for this pair, for any check or type of fault.\nWhy not? (optional)")).arg(QString::fromStdString(study::outages_name(doc_.network(), outages))),
                                               QLineEdit::Normal, {}, &ok);
    if (!ok) return;
    Study edited = doc_.study();
    if (alone) {
        study::rule_out(edited.cases, key.primary_id, outages, note.trimmed().toStdString());
        if (const auto search = searches_.coverage.find(key.primary_id); search != searches_.coverage.end()) study::store_coverage(edited, search->second);
    } else {
        study::rule_out(edited.cases, key, outages, note.trimmed().toStdString());
        if (const auto search = searches_.pairs.find(key); search != searches_.pairs.end()) study::store_worst(edited, search->second);
    }
    doc_.commit(tr("Rule Out"), std::move(edited), Document::Change::Cases);
    pair_cases_->select(row); // the next worst one
}

void MainWindow::bring_back(const PairCasesPanel::Row& row, const std::vector<Ref>& outages) {
    const PairKey key = row.key;
    Study edited = doc_.study();
    if (row.what == What::Line) {
        study::bring_back(edited.cases, key.primary_id, outages);
        if (const auto search = searches_.coverage.find(key.primary_id); search != searches_.coverage.end()) study::store_coverage(edited, search->second);
    } else {
        study::bring_back(edited.cases, key, outages);
        if (const auto search = searches_.pairs.find(key); search != searches_.pairs.end()) study::store_worst(edited, search->second);
    }
    study::tidy_pairs(edited.cases);
    doc_.commit(tr("Bring Back"), std::move(edited), Document::Change::Cases);
    pair_cases_->select(row);
}

void MainWindow::choose_worst(const PairCasesPanel::Row& row, const study::PairCase& entry) {
    Study edited = doc_.study();
    const int id = study::choose_worst(edited, row.key, row.check, study::kPairFaults[row.type], entry, entry);
    accept_pair_case(edited, id);
    doc_.commit(tr("Choose Worst Case"), std::move(edited), Document::Change::Cases);
    pair_cases_->select(row);
    tell(tr("This stays the worst case, whatever a search finds."));
}

/// Starts from what is on screen. Where the fault is can be changed there first.
void MainWindow::set_worst(const PairCasesPanel::Row& row) {
    auto c = started_case(row.key);
    if (!c) return;
    const auto* now = study::worst_of(doc_.study().cases, row.key, row.check, study::kPairFaults[row.type]);
    c->id = now ? now->id : 0;
    c->check = row.check;
    c->custom = false;
    c->type = study::kPairFaults[row.type];
    if (c->name.empty() || (look_ && !look_->entry.custom)) c->name = tr("My worst case").toStdString();
    if (CaseDialog(doc_.study(), *c, front()).exec() == QDialog::Accepted) choose_worst(row, *c);
}

void MainWindow::release_worst(const PairCasesPanel::Row& row, int case_id) {
    Study edited = doc_.study();
    study::release_worst(edited.cases, case_id);
    if (const auto search = searches_.pairs.find(row.key); search != searches_.pairs.end()) study::store_worst(edited, search->second);
    study::tidy_pairs(edited.cases);
    doc_.commit(tr("Use the Worst Case Found"), std::move(edited), Document::Change::Cases);
    pair_cases_->select(row);
}

void MainWindow::untick(const PairKey& key, const study::ElementPair& check) {
    const auto pair = study::pair_of(doc_.study(), key);
    if (!pair) return;
    auto ticked = study::matrix_of(doc_.study(), pair->settings);
    std::erase(ticked, check);
    if (ticked.empty()) {
        tell(tr("A pair needs at least one check. Turn the pair off in the Relays panel instead."));
        return;
    }
    Study edited = doc_.study();
    study::set_matrix(edited, study::settings_for(edited.cases, key), ticked);
    study::tidy_pairs(edited.cases);
    doc_.commit(tr("Remove Check"), std::move(edited), Document::Change::Cases);
}

void MainWindow::accept_pair_cases(const std::vector<int>& ids) {
    if (runner_->busy()) return;
    study::StudyResults mine;
    mine.pairs = solved_.pairs;
    for (auto& p : mine.pairs) {
        std::erase_if(p.cases, [&ids](const auto& c) { return std::find(ids.begin(), ids.end(), c.case_id) == ids.end(); });
    }
    Study edited = doc_.study();
    study::accept(edited.cases, mine);
    doc_.commit(tr("Accept Results"), std::move(edited), Document::Change::Cases);
}

// --- The user's own cases ---------------------------------------------------

std::optional<study::PairCase> MainWindow::started_case(const PairKey& key) const {
    study::PairCase c;
    if (look_ && look_->key == key) {
        c = look_->entry;
        if (fault_panel_->has_location()) static_cast<study::FaultSetup&>(c) = fault_panel_->fault();
    } else {
        const auto places = protection::fault_places(doc_.network(), doc_.study().relay_groups, key);
        if (places.empty()) return std::nullopt;
        const Ref at = places.front().at;
        c.where = at.kind == Kind::Bus ? shortcircuit::FaultLocationKind::Bus : shortcircuit::FaultLocationKind::SlidingLine;
        (at.kind == Kind::Bus ? c.bus_id : c.line_id) = at.id;
    }
    c.fixed = false;
    c.accepted.reset();
    c.notes.clear();
    return c;
}

void MainWindow::new_pair_case(const PairKey& key, const study::ElementPair& check) {
    const auto start = started_case(key);
    if (!start) return;
    Study edited = doc_.study();
    study::PairCase c = *start;
    c.check = check;
    auto& pair = study::settings_for(edited.cases, key);
    c.id = next_id(edited.cases.pair_cases);
    c.pair_id = pair.id;
    c.custom = true;
    c.name = free_name(edited.cases.pair_cases, tr("Case").toStdString());
    if (CaseDialog(edited, c, front()).exec() != QDialog::Accepted) return;
    edited.cases.pair_cases.push_back(c);
    accept_pair_case(edited, c.id);
    doc_.commit(tr("Add Case"), std::move(edited), Document::Change::Cases);
    pair_cases_->select({What::Custom, key, check, 0, c.id});
}

/// Store the fault on screen in the open case, or as a new case with the conditions on screen.
void MainWindow::save_pair_case() {
    const PairKey key = look_->key;
    const study::ElementPair check = look_->entry.check;
    const study::FaultCase now = fault_panel_->fault();
    Study edited = doc_.study();
    const auto* open = open_pair_case();
    int id = open ? open->id : 0;
    if (open) {
        static_cast<study::FaultSetup&>(*find_case(edited.cases.pair_cases, id)) = now;
    } else {
        study::PairCase c;
        static_cast<study::Case&>(c) = now;
        static_cast<study::FaultSetup&>(c) = now;
        c.id = id = next_id(edited.cases.pair_cases);
        c.pair_id = study::settings_for(edited.cases, key).id;
        c.custom = true;
        c.check = check;
        c.name = free_name(edited.cases.pair_cases, fault_text(edited.network, now).toStdString());
        edited.cases.pair_cases.push_back(std::move(c));
    }
    accept_pair_case(edited, id);
    doc_.commit(open ? tr("Change Case") : tr("Add Case"), std::move(edited), Document::Change::Cases);
    show_pair_cases(key);
    pair_cases_->select({What::Custom, key, check, 0, id});
}

// --- Terminals --------------------------------------------------------------

std::vector<study::StudyTerminal> MainWindow::terminals_of(Ref branch) const {
    std::vector<study::StudyTerminal> out;
    for (const End end : protection::ends_of(doc_.network(), branch)) out.push_back({branch, end});
    return out;
}

void MainWindow::add_terminals(int study_id, const std::vector<study::StudyTerminal>& terminals) {
    Study edited = doc_.study();
    auto* s = find_case(edited.cases.studies, study_id);
    if (!s) return;
    for (const auto& at : terminals) {
        if (std::find(s->terminals.begin(), s->terminals.end(), at) == s->terminals.end()) s->terminals.push_back(at);
    }
    if (*s == *find_case(doc_.study().cases.studies, study_id)) return;
    commit_cases(tr("Add Terminals"), std::move(edited), CaseRef{CaseRef::Type::Study, study_id});
    run_case({CaseRef::Type::Study, study_id});
}

void MainWindow::remove_terminal(int study_id, const study::StudyTerminal& terminal) {
    Study edited = doc_.study();
    auto* s = find_case(edited.cases.studies, study_id);
    if (!s || std::erase(s->terminals, terminal) == 0) return;
    commit_cases(tr("Remove Relay from Study"), std::move(edited), CaseRef{CaseRef::Type::Study, study_id});
}

void MainWindow::list_study(int study_id) {
    pair_cases_->show_study(study_id);
    mark_study();
}

void MainWindow::mark_study() {
    const auto* s = find_case(doc_.study().cases.studies, pair_cases_->study_id());
    scene_->set_study(s ? s->terminals : std::vector<study::StudyTerminal>());
}

void MainWindow::open_relay(int relay_id) {
    relays_->select({relay_id, RelayRef::Part::Relay, {}});
    const auto* rg = find_case(doc_.study().relay_groups, relay_id);
    if (!rg) return;
    show_equipment(rg->branch);
    scene_->set_chosen_relay(relay_id);
    relays_dock_->show();
    relays_dock_->raise();
}

// --- Choosing relays on the diagram -----------------------------------------

void MainWindow::pick_relays(int study_id, const std::vector<study::StudyTerminal>& start) {
    if (doc_.study().relay_groups.empty()) {
        tell(tr("There are no relays yet. Right-click a line or transformer on the diagram to add one."));
        return;
    }
    const auto* s = find_case(doc_.study().cases.studies, study_id);
    picking_for_ = s ? study_id : 0;
    picking_file_ = doc_.opened();
    auto terminals = s ? s->terminals : start;
    if (!s) std::erase_if(terminals, [this](const auto& at) { return study::relays_at(doc_.study(), at).empty(); });
    scene_->begin_picking(std::move(terminals));
    picking_row_->show();
    if (isMinimized()) showNormal();
    raise();
    activateWindow();
    split_->active()->setFocus(); // for Enter and Esc
}

void MainWindow::update_picking() {
    const auto* s = find_case(doc_.study().cases.studies, picking_for_);
    study::CaseStudy draft;
    draft.type = study::StudyType::Coordination;
    draft.terminals = scene_->picked();
    std::set<PairKey> pairs;
    for (const auto& group : study::pairs_in(doc_.study(), draft, study::pairs_of(doc_.study()))) {
        for (const auto& p : group.pairs) pairs.insert(p.key());
    }
    const auto relays = std::count_if(draft.terminals.begin(), draft.terminals.end(), [this](const auto& at) { return !study::relays_at(doc_.study(), at).empty(); });
    const QStringList parts{"<b>" + (s ? QString::fromStdString(s->name).toHtmlEscaped() : tr("New coordination study")) + "</b>", tr("Click the relays it is about"),
                            tr("%1 chosen, %2 pairs").arg(relays).arg(pairs.size())};
    picking_text_->setText(parts.join(" &nbsp;&middot;&nbsp; "));
    picking_done_->setEnabled(s || relays > 0);
}

void MainWindow::finish_picking(bool accepted) {
    if (!scene_->picking() || (accepted && !picking_done_->isEnabled())) return;
    const auto terminals = scene_->picked();
    scene_->end_picking();
    picking_row_->hide();
    if (!accepted) return;
    Study edited = doc_.study();
    int id = picking_for_;
    if (auto* s = find_case(edited.cases.studies, id)) {
        if (s->terminals != terminals) {
            s->terminals = terminals;
            commit_cases(tr("Change Relays of Study"), std::move(edited), CaseRef{CaseRef::Type::Study, id});
        }
    } else {
        study::CaseStudy made;
        made.id = id = next_id(edited.cases.studies);
        made.type = study::StudyType::Coordination;
        made.terminals = terminals;
        made.name = study::free_study_name(edited.cases, tr("Coordination study").toStdString());
        edited.cases.studies.push_back(made);
        commit_cases(tr("Add Study"), std::move(edited), CaseRef{CaseRef::Type::Study, id});
    }
    run_case({CaseRef::Type::Study, id});
}

} // namespace vail::app
