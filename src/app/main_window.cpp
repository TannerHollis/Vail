#include "main_window.hpp"

#include "equipment_dialog.hpp"

#include <vail/edit/diagram.hpp>
#include <vail/edit/relay_edit.hpp>
#include <vail/core/benchmarks.hpp>
#include <vail/study/run.hpp>

#include <QActionGroup>
#include <QApplication>
#include <QCloseEvent>
#include <QComboBox>
#include <QDir>
#include <QDockWidget>
#include <QFileDialog>
#include <QFileInfo>
#include <QFrame>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLabel>
#include <QListWidget>
#include <QMenuBar>
#include <QMessageBox>
#include <QToolButton>
#include <QPageLayout>
#include <QPainter>
#include <QPdfWriter>
#include <QPointer>
#include <QPushButton>
#include <QSettings>
#include <QStatusBar>
#include <QTabWidget>
#include <QTimer>
#include <QToolBar>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

namespace vail::app {

namespace {

constexpr int kMaxRecent = 8;
constexpr int kLayoutVersion = 10; // raise when panels are added, so an older saved layout does not misplace them
const char* kFilter = QT_TRANSLATE_NOOP("MainWindow", "Vail studies (*.json)");

} // namespace

MainWindow::MainWindow(QWidget* parent) : Window(parent) {
    scene_ = new OneLineScene(doc_, [this](Study& draft, Ref& ref, bool is_new) {
        return EquipmentDialog::edit(draft, ref, is_new, front(), damage_tab_);
    }, this);
    split_ = new SplitView(scene_, this);
    banner_ = new QFrame;
    banner_->setObjectName("banner");
    banner_text_ = new QLabel;
    banner_text_->setTextFormat(Qt::RichText);
    banner_text_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred); // a long one is cut off
    edit_open_ = new QPushButton(tr("Edit..."));
    auto* leave = new QPushButton(tr("Back to Base Model"));
    connect(edit_open_, &QPushButton::clicked, this, [this] {
        if (const auto* c = open_pair_case()) edit_case({CaseRef::Type::PairCase, c->id});
        else edit_case({CaseRef::Type::Contingency, contingency_});
    });
    connect(leave, &QPushButton::clicked, this, [this] { open_contingency(0); });
    auto* across = new QHBoxLayout(banner_);
    across->setContentsMargins(12, 6, 8, 6);
    across->addWidget(banner_text_, 1);
    across->addWidget(edit_open_);
    across->addWidget(leave);
    banner_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    setCentralWidget(split_);
    runner_ = new StudyRunner(this);
    connect(runner_, &StudyRunner::done, this, [this](const study::StudyResults& results) {
        solved_ = results;
        cases_->show_results(&solved_);
        relays_->set_results(&solved_);
        pair_cases_->set_study(doc_.shared_study(), &solved_, searches_);
        show_study_results(study_results_->study_id());
    });
    build_panels();
    build_actions();
    refresh_icons();

    resize(1440, 900);
    default_layout_ = saveState(kLayoutVersion);
    const QSettings settings;
    restore_place(settings.value("window_geometry").toByteArray());
    restoreState(settings.value("window_layout").toByteArray(), kLayoutVersion);
    issues_dock_->hide(); // nothing to show in these yet
    levels_dock_->hide();
    compare_dock_->hide();
    review_dock_->hide();

    connect(split_, &SplitView::context_menu_requested, this, [this](OneLineView* view, const QPoint& at) {
        if (scene_->tool() != OneLineScene::Tool::Select) return;
        if (scene_->picking()) return;
        const auto relay = scene_->terminal_at(view->mapToScene(at));
        if (relay) scene_->select({relay->branch});
        for (QGraphicsItem* it : relay ? QList<QGraphicsItem*>() : view->items(at)) {
            if (auto* e = dynamic_cast<EquipmentItem*>(it->parentItem() ? it->parentItem() : it)) {
                if (!e->isSelected()) scene_->select({e->ref()});
                break;
            }
        }
        const auto selected = scene_->selected();
        QMenu menu(this);
        fill_context_menu(menu, relay, relay || selected.size() != 1 ? relay : scene_->end_near(selected.front(), view->mapToScene(at)));
        menu.exec(view->viewport()->mapToGlobal(at));
    });
    connect(split_, &SplitView::pointer_moved, this, [this](const QPointF& p) {
        position_->setText(QString("%1, %2").arg(p.x(), 0, 'f', 0).arg(p.y(), 0, 'f', 0));
    });
    connect(scene_, &OneLineScene::hint, this, [this](const QString& text) { statusBar()->showMessage(text); });
    connect(scene_, &QGraphicsScene::selectionChanged, this, &MainWindow::update_actions);
    connect(scene_, &OneLineScene::fault_requested, this, [this](Ref at, double percent) {
        fault_panel_->leave_case();
        fault_panel_->set_location(doc_.network(), at, std::clamp(std::round(10.0 * percent) / 10.0, 0.1, 99.9));
        inspector_->setCurrentWidget(fault_panel_);
        run_fault();
    });
    connect(scene_, &OneLineScene::relay_chosen, this, [this](int id, bool open) {
        scene_->set_chosen_relay(id);
        if (open) QTimer::singleShot(0, this, [this, id] { edit_relay_group(id); }); // the mouse event has to end first
        else if (!relays_->selected() || relays_->selected()->relay != id) relays_->select({id, RelayRef::Part::Relay, {}});
    });
    connect(&doc_, &Document::path_changed, this, &MainWindow::update_title);
    connect(&doc_, &Document::path_changed, this, &MainWindow::update_actions);
    connect(&doc_, &Document::path_changed, this, [this] {
        if (theirs_ && doc_.path() != review_path_) stop_review(); // saved as another file
    });
    connect(&doc_.undo_stack(), &QUndoStack::cleanChanged, this, &MainWindow::update_title);
    connect(&doc_, &Document::changed, this, [this](Document::Change change) {
        const bool switched = follow_contingency(change == Document::Change::Network);
        follow_pairs(change);
        if (scene_->picking() && (doc_.opened() != picking_file_ || (picking_for_ && !find_number(doc_.study().cases.studies, picking_for_)))) finish_picking(false);
        coordination_->set_study(doc_, scene_->fault(), change);
        relays_->set_study(doc_, scene_->fault(), change);
        if (compared_ && doc_.opened() != compared_open_) stop_comparing();
        if (compared_) compare_wait_.start();
        if (theirs_ && doc_.opened() != review_open_) stop_review();
        if (theirs_) review_wait_.start();
        if (change != Document::Change::Drawing) {
            cases_->show_cases(doc_.study());
            solve_studies();
        }
        if (change == Document::Change::Cases) follow_cases(switched);
        if (change == Document::Change::Network) {
            shown_flow_.reset(); // the diagram has dropped it too
            follow_cases(false);
            issues_dock_->hide(); // the findings may no longer be true
            issue_refs_.clear();
            issues_->clear();
            levels_dock_->hide();
            fault_levels_->clear();
            equipment_->show_network(doc_.network());
            run_fault(); // keep the fault on screen up to date with the model
            update_shown();
        }
        update_actions();
    });
    connect(&ThemeManager::instance(), &ThemeManager::changed, this, [this] {
        refresh_icons();
        equipment_->show_network(doc_.network());
        cases_->show_cases(doc_.study());
        show_study_results(study_results_->study_id());
        if (compared_) update_comparison();
        if (theirs_) update_review();
        update_actions();
    });
    cases_->show_cases(doc_.study());
    coordination_->set_study(doc_, nullptr, Document::Change::Network);
    relays_->set_study(doc_, nullptr, Document::Change::Network);
    update_title();
    update_actions();
    update_shown();
}

MainWindow::~MainWindow() {
    // The views and scene refer to doc_, which is destroyed before child widgets would be.
    doc_.undo_stack().disconnect(this);
    doc_.disconnect(this);
    delete host_; // ends any script first
    delete assist_;
    delete runner_;
    delete searcher_;
    delete coordination_window_; // a field losing its focus could still report a change
    delete flow_window_;
    delete split_;
    delete scene_;
}

void MainWindow::build_panels() {
    setCorner(Qt::BottomLeftCorner, Qt::LeftDockWidgetArea);
    setCorner(Qt::BottomRightCorner, Qt::BottomDockWidgetArea); // tables with many columns need the width
    const auto dock = [this](const QString& title, const char* name, QWidget* content, Qt::DockWidgetArea area) {
        auto* d = new QDockWidget(title, this);
        d->setObjectName(name);
        d->setWidget(content);
        addDockWidget(area, d);
        return d;
    };

    equipment_ = new EquipmentList;
    equipment_dock_ = dock(tr("Equipment"), "equipment", equipment_, Qt::LeftDockWidgetArea);
    connect(equipment_, &EquipmentList::chosen, this, &MainWindow::show_equipment);
    connect(equipment_, &EquipmentList::opened, this, [this](Ref ref) { scene_->edit_properties(ref); });

    cases_ = new CaseList;
    cases_dock_ = dock(tr("Studies"), "cases", cases_, Qt::LeftDockWidgetArea);
    connect(cases_, &CaseList::selection_changed, this, [this] {
        update_case_actions();
        if (const int id = chosen_study(); id && id != study_results_->study_id()) show_study_results(id);
        const auto ref = cases_->selected();
        if (ref && ref->type == CaseRef::Type::Study && chosen_study() == 0 && ref->id != pair_cases_->study_id()) list_study(ref->id);
    });
    connect(cases_, &CaseList::run_requested, this, [this](CaseRef ref) { run_case(ref); });
    connect(cases_, &CaseList::edit_requested, this, &MainWindow::edit_case);
    connect(cases_, &CaseList::duplicate_requested, this, &MainWindow::duplicate_case);
    connect(cases_, &CaseList::delete_requested, this, &MainWindow::delete_case);

    host_ = new ScriptHost(doc_, [this](const QJsonObject& request) { return answer_script(request); }, this);
    assist_ = new AssistHost(doc_, this);
    scripts_ = new ScriptsPanel;
    output_ = new OutputPanel;
    scripts_->setMinimumWidth(300);

    properties_panel_ = new PropertiesPanel;
    fault_panel_ = new FaultPanel;
    inspector_ = new QTabWidget;
    inspector_->setMinimumWidth(310);
    cases_->setMinimumWidth(210);
    inspector_->setDocumentMode(true);
    inspector_->addTab(properties_panel_, tr("Properties"));
    inspector_->addTab(fault_panel_, tr("Fault"));
    inspector_dock_ = dock(tr("Inspector"), "inspector", inspector_, Qt::RightDockWidgetArea);
    connect(properties_panel_, &PropertiesPanel::edit_requested, this, [this] { properties_->trigger(); });
    connect(fault_panel_, &FaultPanel::changed, this, [this] { run_fault(); });
    connect(fault_panel_, &FaultPanel::clear_requested, this, &MainWindow::clear_fault);
    connect(fault_panel_, &FaultPanel::save_requested, this, &MainWindow::save_fault);

    issues_ = new QListWidget;
    issues_dock_ = dock(tr("Model Check"), "issues", issues_, Qt::BottomDockWidgetArea);
    connect(issues_, &QListWidget::currentRowChanged, this, [this](int row) {
        if (row < 0 || row >= static_cast<int>(issue_refs_.size())) return;
        const auto refs = issue_refs_[static_cast<std::size_t>(row)];
        if (refs.empty()) return;
        show_equipment(refs.front());
        scene_->select(refs);
    });

    scripts_dock_ = dock(tr("Scripts"), "scripts", scripts_, Qt::RightDockWidgetArea);
    splitDockWidget(scripts_dock_, inspector_dock_, Qt::Horizontal);
    output_dock_ = dock(tr("Output"), "output", output_, Qt::BottomDockWidgetArea);
    tabifyDockWidget(issues_dock_, output_dock_);

    fault_levels_ = new FaultSummary;
    levels_dock_ = dock(tr("Fault Levels"), "fault_levels", fault_levels_, Qt::BottomDockWidgetArea);
    tabifyDockWidget(issues_dock_, levels_dock_);
    connect(fault_levels_, &FaultSummary::chosen, this, [this](int bus, shortcircuit::FaultType type) {
        const Ref ref{Kind::Bus, bus};
        show_equipment(ref);
        fault_panel_->set_bolted(type);
        fault_panel_->set_location(doc_.network(), ref, 0.0);
        inspector_->setCurrentWidget(fault_panel_);
        run_fault();
    });
    compare_ = new ComparePanel;
    compare_dock_ = dock(tr("Changes"), "changes", compare_, Qt::BottomDockWidgetArea);
    tabifyDockWidget(issues_dock_, compare_dock_);
    compare_wait_.setSingleShot(true);
    compare_wait_.setInterval(300); // several changes in a row are compared once
    connect(&compare_wait_, &QTimer::timeout, this, &MainWindow::update_comparison);
    connect(compare_, &ComparePanel::chosen, this, &MainWindow::show_change);
    connect(compare_, &ComparePanel::filtered, this, &MainWindow::mark_differences);
    connect(compare_, &ComparePanel::stop_requested, this, &MainWindow::stop_comparing);
    connect(compare_dock_, &QDockWidget::visibilityChanged, this, [this](bool visible) {
        if (!visible && compare_dock_->isHidden()) stop_comparing(); // closed, and not only behind another panel
    });
    review_ = new ReviewPanel;
    review_dock_ = dock(tr("Review"), "review", review_, Qt::BottomDockWidgetArea);
    tabifyDockWidget(compare_dock_, review_dock_);
    review_wait_.setSingleShot(true);
    review_wait_.setInterval(300);
    connect(&review_wait_, &QTimer::timeout, this, &MainWindow::update_review);
    connect(review_, &ReviewPanel::chosen, this, [this](const QStringList& ids, project::Side side) {
        if (!merge_) return;
        for (const QString& id : ids) choices_[id.toStdString()] = side;
        merged_ = merge_->resolve(choices_);
        show_review();
    });
    connect(review_, &ReviewPanel::pointed_at, this, &MainWindow::show_decision);
    connect(review_, &ReviewPanel::save_requested, this, &MainWindow::finish_review);
    connect(review_, &ReviewPanel::save_as_requested, this, &MainWindow::save_as);
    connect(review_, &ReviewPanel::stop_requested, this, &MainWindow::stop_review);
    connect(review_dock_, &QDockWidget::visibilityChanged, this, [this](bool visible) {
        if (!visible && review_dock_->isHidden()) stop_review();
    });
    study_results_ = new StudyResultsPanel;
    connect(study_results_, &StudyResultsPanel::run_requested, this, [this](CaseRef ref) {
        cases_->select(ref);
        flow_window_->statusBar()->showMessage(run_case(ref));
    });
    connect(study_results_, &StudyResultsPanel::accept_requested, this, &MainWindow::accept_results);
    results_ = new ResultsPanel;
    results_dock_ = dock(tr("Results"), "results", results_, Qt::BottomDockWidgetArea);
    splitDockWidget(issues_dock_, results_dock_, Qt::Horizontal);
    coordination_ = new CoordinationPanel;
    splitDockWidget(scripts_dock_, inspector_dock_, Qt::Horizontal);
    relays_ = new RelaysPanel;
    relays_dock_ = dock(tr("Relays"), "relays_dock", relays_, Qt::RightDockWidgetArea);
    tabifyDockWidget(inspector_dock_, relays_dock_);
    inspector_dock_->raise();
    const auto change_relays = [this](const QString& what, const std::vector<protection::RelayGroup>& relays) {
        Study edited = doc_.study();
        edited.relay_groups = relays;
        study::forget_missing_relays(edited);
        doc_.commit(what, std::move(edited), Document::Change::Relays);
    };
    connect(coordination_, &CoordinationPanel::edited, this, change_relays);
    connect(relays_, &RelaysPanel::edited, this, change_relays);
    connect(relays_, &RelaysPanel::chosen, this, [this](const RelayRef& ref) {
        const auto* rg = find_number(doc_.study().relay_groups, ref.relay);
        if (!rg) return;
        show_equipment(rg->branch);
        scene_->set_chosen_relay(ref.relay);
    });
    connect(relays_, &RelaysPanel::renamed, this, [this](const RelayRef& from, const RelayRef& to) {
        coordination_->rename(from, to);
        Study edited = doc_.study();
        study::rename_element(edited, from.relay, from.element, to.element);
        doc_.commit(tr("Rename"), std::move(edited), Document::Change::Relays);
    });
    connect(relays_, &RelaysPanel::notice, this, [this](const QString& text) { statusBar()->showMessage(text, 10000); });
    connect(relays_, &RelaysPanel::added, this, [this](const RelayRef& ref) {
        if (ref.part == RelayRef::Part::Overcurrent) coordination_->show_curve(ref, true);
    });
    connect(coordination_, &CoordinationPanel::chosen, relays_, &RelaysPanel::select);
    connect(coordination_, &CoordinationPanel::settings_wanted, this, [this](const RelayRef& ref) {
        relays_->select(ref);
        relays_->open_settings(coordination_window_);
    });
    connect(coordination_, &CoordinationPanel::damage_data_wanted, this, [this](const Ref& branch) {
        damage_tab_ = true;
        scene_->edit_properties(branch);
        damage_tab_ = false;
    });
    build_study_windows();
    build_pair_panel();
    for (StudyWindow* w : {coordination_window_, flow_window_}) w->restore_layout();
    pair_cases_dock_->hide(); // until there are cases to show
    for (QDockWidget* d : {issues_dock_, levels_dock_, compare_dock_, review_dock_, scripts_dock_, output_dock_, results_dock_}) d->hide();
    resizeDocks({equipment_dock_, scripts_dock_, inspector_dock_}, {230, 520, 320}, Qt::Horizontal);
    resizeDocks({levels_dock_}, {230}, Qt::Vertical);
    resizeDocks({equipment_dock_, cases_dock_}, {400, 380}, Qt::Vertical);

    showing_ = new QLabel;
    statusBar()->addPermanentWidget(showing_);
    position_ = new QLabel;
    counts_ = new QLabel;
    newer_ = new QToolButton;
    newer_->setObjectName("newer");
    newer_->setAutoRaise(true);
    newer_->setToolTip(tr("The file has a newer version than the one that you opened"));
    newer_->hide();
    connect(newer_, &QToolButton::clicked, this, [this] { ask_about_newer(); });
    connect(&doc_, &Document::newer_changed, this, &MainWindow::update_newer);
    statusBar()->addPermanentWidget(newer_);
    statusBar()->addPermanentWidget(position_);
    statusBar()->addPermanentWidget(counts_);
}

QAction* MainWindow::with_icon(QAction* action, const QString& icon) {
    icons_.emplace_back(action, icon);
    const QString text = action->text().remove('&').remove("...");
    const QString key = action->shortcut().toString(QKeySequence::NativeText);
    action->setToolTip(key.isEmpty() ? text : QString("%1 (%2)").arg(text, key));
    return action;
}

void MainWindow::refresh_icons() {
    const Theme& t = ThemeManager::instance().current();
    for (const auto& [action, icon] : icons_) {
        const QColor color = icon == "solve" || icon == "run_part" ? t.diagram.result : (icon == "fault" || icon == "stop" ? t.diagram.fault : t.text);
        action->setIcon(themed_icon(icon, color));
    }
}

void MainWindow::build_actions() {
    const auto add = [this](QMenu* menu, const QString& text, const QKeySequence& key, auto slot) {
        QAction* a = menu->addAction(text);
        a->setShortcut(key);
        connect(a, &QAction::triggered, this, slot);
        return a;
    };
    QToolBar* bar = addToolBar(tr("Toolbar"));
    bar->setObjectName("toolbar");
    bar->setMovable(false);
    bar->setIconSize(QSize(18, 18));

    QMenu* file = menus()->addMenu(tr("&File"));
    bar->addAction(with_icon(add(file, tr("&New"), QKeySequence::New, [this] {
        if (!ready_to_replace()) return;
        doc_.reset({});
        clear_fault();
    }), "new"));
    bar->addAction(with_icon(add(file, tr("&Open..."), QKeySequence::Open, [this] {
        if (!ready_to_replace()) return;
        const QString path = QFileDialog::getOpenFileName(this, tr("Open Study"), QFileInfo(doc_.path()).path(), tr(kFilter));
        if (!path.isEmpty()) open_file(path);
    }), "open"));
    recent_menu_ = file->addMenu(tr("Open &Recent"));
    QMenu* samples = file->addMenu(tr("Open &Sample"));
    add(samples, tr("6-Bus Protection System"), {}, [this] {
        if (ready_to_replace()) {
            load_sample({benchmarks::create_aspen_benchmark_6bus(), benchmarks::create_aspen_benchmark_relays(), {}});
        }
    });
    add(samples, tr("IEEE 14-Bus System"), {}, [this] {
        if (ready_to_replace()) load_sample({benchmarks::create_ieee14_protection_benchmark(), {}, {}});
    });
    file->addSeparator();
    QAction* save_study = with_icon(add(file, tr("&Save"), QKeySequence::Save, [this] {
        // Saves what is being worked on: a script, or else the study.
        if (scripts_->current() && scripts_->isAncestorOf(QApplication::focusWidget())) {
            if (scripts_->save(scripts_->current())) statusBar()->showMessage(tr("Saved %1.").arg(scripts_->current()->title()), 3000);
        } else {
            save();
        }
    }), "save");
    bar->addAction(save_study);
    add(file, tr("Save &As..."), QKeySequence("Ctrl+Shift+S"), [this] { save_as(); });
    file->addSeparator();
    compare_saved_ = add(file, tr("Compare with Sa&ved Version"), {}, [this] { compare_with(doc_.path()); });
    add(file, tr("Co&mpare with File..."), {}, [this] {
        const QString path = QFileDialog::getOpenFileName(this, tr("Compare with File"), QFileInfo(doc_.path()).path(), tr(kFilter));
        if (!path.isEmpty()) compare_with(path);
    });
    file->addSeparator();
    with_icon(add(file, tr("&Export Diagram as PDF..."), {}, [this] { export_pdf(); }), "pdf");
    file->addSeparator();
    add(file, tr("E&xit"), QKeySequence("Alt+F4"), [this] { close(); });
    update_recent();

    QMenu* edit = menus()->addMenu(tr("&Edit"));
    QAction* undo = doc_.undo_stack().createUndoAction(this, tr("&Undo"));
    QAction* redo = doc_.undo_stack().createRedoAction(this, tr("&Redo"));
    undo->setShortcut(QKeySequence::Undo);
    redo->setShortcuts({QKeySequence("Ctrl+Y"), QKeySequence("Ctrl+Shift+Z")});
    edit->addActions({undo, redo});
    icons_.emplace_back(undo, "undo"); // these two name what they undo, so their tooltips are left alone
    icons_.emplace_back(redo, "redo");
    bar->addSeparator();
    bar->addActions({undo, redo});
    for (StudyWindow* w : {coordination_window_, flow_window_}) w->addActions({save_study, undo, redo}); // for their keys
    edit->addSeparator();
    copy_ = with_icon(add(edit, tr("&Copy"), QKeySequence::Copy, [this] { scene_->copy_selected(); }), "copy");
    with_icon(add(edit, tr("&Paste"), QKeySequence::Paste, [this] { scene_->paste(); }), "paste");
    delete_ = with_icon(add(edit, tr("&Delete"), QKeySequence::Delete, [this] { scene_->delete_selected(); }), "delete");
    add(edit, tr("Select &All"), QKeySequence::SelectAll, [this] {
        scene_->set_tool(OneLineScene::Tool::Select);
        std::vector<Ref> all;
        for (QGraphicsItem* it : scene_->items()) {
            if (auto* e = dynamic_cast<EquipmentItem*>(it)) all.push_back(e->ref());
        }
        scene_->select(all);
    });
    edit->addSeparator();
    rotate_ = with_icon(add(edit, tr("&Rotate"), QKeySequence("R"), [this] { scene_->rotate(); }), "rotate");
    unbend_ = add(edit, tr("Remove &Bends"), {}, [this] { scene_->remove_bends(); });
    switch_service_ = with_icon(add(edit, tr("Take &Out of Service"), QKeySequence("I"), [this] { switch_service(); }), "clear");
    properties_ = with_icon(add(edit, tr("P&roperties..."), QKeySequence("Return"), [this] {
        const auto refs = scene_->selected();
        if (refs.size() == 1) scene_->edit_properties(refs.front());
    }), "properties");
    // Enter means something else while typing in a panel.
    properties_->setShortcutContext(Qt::WidgetWithChildrenShortcut);
    split_->addAction(properties_);
    edit->addSeparator();
    with_icon(add(edit, tr("&Find Equipment"), QKeySequence::Find, [this] {
        equipment_dock_->show();
        equipment_->focus_search();
    }), "search");
    add(edit, tr("&System Settings..."), {}, [this] { edit_system(); });

    QMenu* draw = menus()->addMenu(tr("&Draw"));
    QMenu* view = menus()->addMenu(tr("&View"));
    QMenu* study = menus()->addMenu(tr("&Study"));
    script_menu_ = menus()->addMenu(tr("S&cript"));

    bar->addSeparator();
    bar->addAction(with_icon(add(view, tr("Zoom &In"), QKeySequence::ZoomIn, [this] { split_->active()->zoom_by(1.25); }), "zoom_in"));
    bar->addAction(with_icon(add(view, tr("Zoom &Out"), QKeySequence::ZoomOut, [this] { split_->active()->zoom_by(0.8); }), "zoom_out"));
    bar->addAction(with_icon(add(view, tr("Zoom to &Fit"), QKeySequence("Ctrl+0"), [this] { split_->active()->zoom_to_fit(); }), "zoom_fit"));
    QAction* grid = view->addAction(tr("Show &Grid"));
    grid->setCheckable(true);
    grid->setChecked(true);
    connect(grid, &QAction::toggled, scene_, &OneLineScene::set_grid_visible);
    bar->addAction(with_icon(grid, "grid"));
    view->addSeparator();
    bar->addSeparator();
    QAction* one = add(view, tr("&Single View"), QKeySequence("Ctrl+1"), [this] { split_->unsplit(); });
    bar->addAction(with_icon(one, "unsplit"));
    bar->addAction(with_icon(add(view, tr("Two Views, Side &by Side"), QKeySequence("Ctrl+2"), [this] { split_->split(Qt::Horizontal); }), "split_side"));
    bar->addAction(with_icon(add(view, tr("Two Views, S&tacked"), QKeySequence("Ctrl+3"), [this] { split_->split(Qt::Vertical); }), "split_stack"));
    one->setEnabled(false);
    connect(split_, &SplitView::split_changed, one, [this, one] { one->setEnabled(split_->is_split()); });
    view->addSeparator();
    QMenu* panels = view->addMenu(tr("&Panels"));
    for (QDockWidget* d : {equipment_dock_, cases_dock_, inspector_dock_, relays_dock_, scripts_dock_, output_dock_, results_dock_, issues_dock_, levels_dock_}) panels->addAction(d->toggleViewAction());
    panels->addSeparator();
    add(panels, tr("&Reset Layout"), {}, [this] {
        restoreState(default_layout_, kLayoutVersion);
        coordination_window_->reset_layout(*this);
        flow_window_->reset_layout(*coordination_window_);
    });
    QMenu* themes = view->addMenu(tr("T&heme"));
    auto* theme_group = new QActionGroup(this);
    for (const Theme& t : ThemeManager::instance().themes()) {
        QAction* a = add(themes, t.name, {}, [id = t.id] {
            ThemeManager::instance().apply(id);
            QSettings().setValue("theme", id);
        });
        a->setCheckable(true);
        a->setChecked(t.id == ThemeManager::instance().current().id);
        theme_group->addAction(a);
    }

    bar->addSeparator();
    tool_group_ = new QActionGroup(this);
    using Tool = OneLineScene::Tool;
    const auto add_tool = [&](QMenu* menu, Tool tool, const QString& text, const char* key, const QString& icon) {
        QAction* a = add(menu, text, QKeySequence(key), [this, tool] {
            scene_->set_tool(tool);
            split_->active()->setFocus();
        });
        a->setCheckable(true);
        a->setData(QVariant::fromValue(tool));
        a->setChecked(tool == Tool::Select);
        tool_group_->addAction(a);
        bar->addAction(with_icon(a, icon));
        return a;
    };
    add_tool(draw, Tool::Select, tr("Select"), "S", "select");
    draw->addSeparator();
    add_tool(draw, Tool::Bus, tr("Bus"), "B", "bus");
    add_tool(draw, Tool::Line, tr("Line"), "L", "line");
    add_tool(draw, Tool::Transformer2W, tr("Transformer"), "T", "transformer");
    add_tool(draw, Tool::Transformer3W, tr("Three-Winding Transformer"), "Shift+T", "transformer3");
    add_tool(draw, Tool::Generator, tr("Generator"), "G", "generator");
    add_tool(draw, Tool::Inverter, tr("Inverter"), "V", "inverter");
    add_tool(draw, Tool::Load, tr("Load"), "D", "load");
    add_tool(draw, Tool::Shunt, tr("Shunt"), "H", "shunt");
    add_tool(draw, Tool::GroundingBank, tr("Grounding Bank"), "Z", "grounding");
    connect(scene_, &OneLineScene::tool_changed, this, [this](Tool tool) {
        for (QAction* a : tool_group_->actions()) {
            if (a->data().value<Tool>() == tool) a->setChecked(true);
        }
        rotate_->setEnabled(scene_->can_rotate());
        if (tool != Tool::Fault) return;
        inspector_dock_->show();
        inspector_->setCurrentWidget(fault_panel_);
    });

    bar->addSeparator();
    bar->addAction(with_icon(add(study, tr("&Check Model"), QKeySequence("F4"), [this] { check_model(); }), "check"));
    bar->addAction(with_icon(add(study, tr("&Solve Power Flow"), QKeySequence("F5"), [this] { solve_power_flow(flow_to_solve()); }), "solve"));
    study->addSeparator();
    add_tool(study, Tool::Fault, tr("Place &Fault"), "F", "fault");
    bar->addAction(with_icon(add(study, tr("Fault &Levels at All Buses"), QKeySequence("F6"), [this] { show_fault_levels(); }), "summary"));
    bar->addAction(with_icon(add(study, tr("Relay C&oordination"), QKeySequence("F7"), [this] {
        const auto& studies = doc_.study().cases.studies;
        const auto first = std::find_if(studies.begin(), studies.end(), [](const auto& s) { return s.type == study::StudyType::Coordination; });
        if (pair_cases_->study_id() == 0 && pair_cases_->relay_id() == 0 && first != studies.end()) list_study(first->id);
        pair_cases_dock_->show();
        show_window(coordination_window_);
    }), "coordination"));
    bar->addAction(with_icon(add(study, tr("Power Flow Stud&ies"), QKeySequence("F8"), [this] {
        const auto& studies = doc_.study().cases.studies;
        const auto is_flow = [](const auto& s) { return s.type == study::StudyType::PowerFlow; };
        const bool chosen = std::any_of(studies.begin(), studies.end(), [&](const auto& s) { return is_flow(s) && s.id == study_results_->study_id(); });
        const auto first = std::find_if(studies.begin(), studies.end(), is_flow);
        if (!chosen && first != studies.end()) show_study_results(first->id);
        show_window(flow_window_);
    }), "flow_study"));
    study->addSeparator();
    QAction* new_coordination = with_icon(add(study, tr("New &Coordination Study"), {}, [this] {
        // Equipment selected on the diagram is where the user is working.
        std::vector<study::StudyTerminal> terminals;
        for (const Ref& ref : scene_->selected()) {
            for (const auto& at : terminals_of(ref)) {
                if (!study::relays_at(doc_.study(), at).empty()) terminals.push_back(at);
            }
        }
        pick_relays(0, terminals);
    }), "coordination");
    QAction* new_flows = with_icon(add(study, tr("New Power Flow St&udy..."), {}, [this] { new_flow_study(); }), "solve");
    new_contingency_ = with_icon(add(study, tr("New Contin&gency..."), {}, [this] { new_contingency(); }), "line");
    add_outages_ = with_icon(add(study, tr("Add One Contingency per &Outage..."), {}, [this] { add_outages(); }), "add");
    study->addSeparator();
    QAction* new_flow = with_icon(add(study, tr("&New Power Flow Case..."), {}, [this] { new_power_flow_case(); }), "solve");
    save_fault_ = with_icon(add(study, tr("Save Fault as &Case..."), {}, [this] { save_fault(); }), "fault");
    save_fault_->setToolTip(tr("Place a fault first, then save it as a case"));
    auto* between = new QAction(this);
    between->setSeparator(true);
    cases_->set_new_actions({new_coordination, new_flows, new_contingency_, add_outages_, between, new_flow, save_fault_});
    cases_->set_more_actions({new_contingency_, add_outages_});
    study->addSeparator();
    with_icon(add(study, tr("Clear &Results"), {}, [this] {
        clear_fault();
        scene_->set_results(std::nullopt);
        shown_flow_.reset();
        update_shown();
    }), "clear");

    build_script_actions();
    bar->addSeparator();
    QAction* toggle = scripts_dock_->toggleViewAction();
    toggle->setToolTip(tr("Show or hide the script editor"));
    icons_.emplace_back(toggle, "script");
    bar->addAction(toggle);
    bar->addSeparator();

    bar->addWidget(new QLabel(tr("Show")));
    auto* quantity = new QComboBox;
    quantity->addItems({tr("Phase A"), tr("Phase B"), tr("Phase C"), tr("Ground (3I0)"), tr("Positive sequence"), tr("Negative sequence")});
    quantity->setToolTip(tr("Which fault currents and voltages the diagram shows"));
    quantity->setFocusPolicy(Qt::ClickFocus);
    bar->addWidget(quantity);
    connect(quantity, &QComboBox::currentIndexChanged, this, [this](int i) { scene_->set_quantity(static_cast<FaultQuantity>(i)); });

    // Below the toolbar rather than above the diagram, which can be too narrow to read it.
    const auto message_row = [this](const QString& title, const char* name, QWidget* content) {
        addToolBarBreak();
        auto* row = new QToolBar(title);
        row->setObjectName(name);
        row->setMovable(false);
        row->toggleViewAction()->setVisible(false);
        row->addWidget(content);
        addToolBar(row);
        row->hide();
        return row;
    };
    banner_row_ = message_row(tr("Contingency"), "contingency", banner_);
    auto* picking = new QFrame;
    picking->setObjectName("banner");
    picking->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    picking_text_ = new QLabel;
    picking_text_->setTextFormat(Qt::RichText);
    picking_text_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    picking_done_ = new QPushButton(tr("Done"));
    auto* every = new QPushButton(tr("Add All"));
    auto* none = new QPushButton(tr("Remove All"));
    auto* cancel = new QPushButton(tr("Cancel"));
    auto* across = new QHBoxLayout(picking);
    across->setContentsMargins(12, 6, 8, 6);
    across->addWidget(picking_text_, 1);
    for (QPushButton* b : {every, none, picking_done_, cancel}) across->addWidget(b);
    picking_row_ = message_row(tr("Relays of a Study"), "picking", picking);
    connect(every, &QPushButton::clicked, this, [this] { scene_->pick_all(true); });
    connect(none, &QPushButton::clicked, this, [this] { scene_->pick_all(false); });
    connect(picking_done_, &QPushButton::clicked, this, [this] { finish_picking(true); });
    connect(cancel, &QPushButton::clicked, this, [this] { finish_picking(false); });
    connect(scene_, &OneLineScene::picked_changed, this, &MainWindow::update_picking);
    connect(scene_, &OneLineScene::picking_finished, this, &MainWindow::finish_picking);
}

void MainWindow::update_title() {
    const QString name = doc_.path().isEmpty() ? tr("Untitled") : QFileInfo(doc_.path()).completeBaseName();
    setWindowTitle(QString("%1[*] - Vail").arg(name));
    setWindowModified(doc_.modified());
    coordination_window_->setWindowTitle(tr("Coordination Study - %1 - Vail").arg(name));
    flow_window_->setWindowTitle(tr("Power Flow Study - %1 - Vail").arg(name));
}

void MainWindow::update_actions() {
    compare_saved_->setEnabled(!doc_.path().isEmpty());
    const auto refs = scene_->selected();
    bool bus = false;
    bool branch = false;
    for (const Ref& r : refs) {
        bus = bus || r.kind == Kind::Bus;
        branch = branch || r.kind == Kind::Line || r.kind == Kind::Transformer2W;
    }
    copy_->setEnabled(bus);
    delete_->setEnabled(!refs.empty());
    rotate_->setEnabled(scene_->can_rotate());
    unbend_->setEnabled(branch);
    properties_->setEnabled(refs.size() == 1);

    const NetworkModel& net = doc_.network();
    const bool one_branch = refs.size() == 1 && branch;
    coordination_->set_branch(one_branch ? std::optional(refs.front()) : std::nullopt);
    properties_panel_->show_selection(net, refs);
    update_case_actions();
    equipment_->set_selected(refs);
    counts_->setText(tr("%1 buses, %2 lines, %3 transformers")
                         .arg(net.buses().size())
                         .arg(net.lines().size())
                         .arg(net.transformers_2w().size() + net.transformers_3w().size()));
}

void MainWindow::fill_context_menu(QMenu& menu, const std::optional<study::StudyTerminal>& relay, const std::optional<study::StudyTerminal>& near) {
    const auto groups = [this, &menu](const study::StudyTerminal& at) {
        const auto ids = study::relays_at(doc_.study(), at);
        const QString place = terminal_text(doc_.study(), at).replace("&", "&&");
        for (const int id : ids) {
            const QString name = QString::fromStdString(find_number(doc_.study().relay_groups, id)->name).replace("&", "&&");
            menu.addAction(tr("Relay Group %1...").arg(name), this, [this, id] { edit_relay_group(id); });
            menu.addAction(tr("Settings and Pairs of %1").arg(name), this, [this, id] { open_relay(id); });
        }
        if (ids.empty()) menu.addAction(tr("Add Relay Group to %1...").arg(place), this, [this, at] { add_relay_group(at); });
        else if (const auto closed = edit::breaker_closed(doc_.network(), at.branch, at.end)) {
            menu.addAction(*closed ? tr("Open Breaker") : tr("Close Breaker"), this, [this, at, on = !*closed] { switch_breaker(at, on); });
        }
        return !ids.empty();
    };
    if (relay) {
        groups(*relay);
        menu.addSeparator();
        const int in_tree = pair_cases_->study_id();
        if (const auto* open = find_number(doc_.study().cases.studies, in_tree)) {
            const QString name = QString::fromStdString(open->name).replace("&", "&&");
            const bool in = std::find(open->terminals.begin(), open->terminals.end(), *relay) != open->terminals.end();
            if (in) menu.addAction(tr("Remove from \"%1\"").arg(name), this, [this, in_tree, at = *relay] { remove_terminal(in_tree, at); });
            else menu.addAction(tr("Add to \"%1\"").arg(name), this, [this, in_tree, at = *relay] { add_terminals(in_tree, {at}); });
        }
        menu.addAction(tr("New Coordination Study Here"), this, [this, branch = relay->branch] { pick_relays(0, terminals_of(branch)); });
        menu.addSeparator();
        for (const int id : study::relays_at(doc_.study(), *relay)) {
            menu.addAction(tr("Delete %1").arg(QString::fromStdString(find_number(doc_.study().relay_groups, id)->name).replace("&", "&&")), this, [this, id] {
                relays_->select({id, RelayRef::Part::Relay, {}});
                relays_->delete_selected();
            });
        }
        return;
    }
    if (scene_->selected().empty()) {
        for (QAction* a : tool_group_->actions()) {
            const auto tool = a->data().value<OneLineScene::Tool>();
            if (tool != OneLineScene::Tool::Select && tool != OneLineScene::Tool::Fault) menu.addAction(a);
        }
    } else {
        menu.addAction(properties_);
        if (near) { // what is at this end comes first
            menu.addSeparator();
            groups(*near);
        }
        menu.addSeparator();
        if (rotate_->isEnabled()) menu.addAction(rotate_);
        if (unbend_->isEnabled()) menu.addAction(unbend_);
        if (copy_->isEnabled()) menu.addAction(copy_);
        menu.addAction(delete_);
        if (switch_service_->isEnabled()) {
            menu.addSeparator();
            menu.addAction(switch_service_);
        }
        const auto refs = scene_->selected();
        if (refs.size() == 1 && !terminals_of(refs.front()).empty()) {
            menu.addSeparator();
            const Ref branch = refs.front();
            const auto name = [](const std::string& text) { return QString::fromStdString(text).replace("&", "&&"); };
            const int in_tree = pair_cases_->study_id();
            const auto* open = find_number(doc_.study().cases.studies, in_tree);
            for (const auto& at : terminals_of(branch)) {
                if (near) break;
                if (groups(at)) menu.addSeparator();
            }
            menu.addSeparator();
            menu.addAction(tr("New Coordination Study Here"), this, [this, branch] { pick_relays(0, terminals_of(branch)); });
            auto ends = terminals_of(branch);
            std::erase_if(ends, [this](const auto& at) { return is_neutral(at.end) && study::relays_at(doc_.study(), at).empty(); });
            if (open && !ends.empty()) menu.addAction((ends.size() == 1 ? tr("Add to \"%1\"") : ends.size() == 2 ? tr("Add Both Ends to \"%1\"") : tr("Add All Ends to \"%1\"")).arg(name(open->name)), this, [this, in_tree, ends] { add_terminals(in_tree, ends); });
        }
    }
}

void MainWindow::update_recent(const QString& added) {
    QSettings settings;
    QStringList recent = settings.value("recent_files").toStringList();
    if (!added.isEmpty()) {
        recent.removeAll(added);
        recent.prepend(added);
        while (recent.size() > kMaxRecent) recent.removeLast();
        settings.setValue("recent_files", recent);
    }
    recent_menu_->clear();
    recent_menu_->setEnabled(!recent.isEmpty());
    for (const QString& path : recent) {
        connect(recent_menu_->addAction(QString(path).replace("&", "&&")), &QAction::triggered, this, [this, path] {
            if (ready_to_replace()) open_file(path);
        });
    }
}

bool MainWindow::open_file(const QString& path) {
    try {
        doc_.open(path);
    } catch (const std::exception& e) {
        QMessageBox::warning(this, tr("Open Study"),
                             tr("%1 could not be opened.\n\n%2").arg(QFileInfo(path).fileName(), QString::fromUtf8(e.what())));
        return false;
    }
    update_recent(QFileInfo(path).absoluteFilePath());
    clear_fault();
    split_->active()->zoom_to_fit();
    for (const auto& w : doc_.study().warnings) QMessageBox::warning(this, tr("Open Study"), QString::fromStdString(w));
    return true;
}

void MainWindow::load_sample(Study study) {
    doc_.reset(std::move(study));
    clear_fault();
    split_->active()->zoom_to_fit();
}

bool MainWindow::ready_to_replace() {
    if (!doc_.modified()) return true;
    const auto choice = QMessageBox::question(this, tr("Unsaved Changes"), tr("Save your changes to this study first?"),
                                              QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel);
    if (choice == QMessageBox::Save) return save();
    return choice == QMessageBox::Discard;
}

bool MainWindow::save() { return doc_.path().isEmpty() ? save_as() : save_to(doc_.path()); }

bool MainWindow::save_as() {
    const QString path = QFileDialog::getSaveFileName(
        this, tr("Save Study"), doc_.path().isEmpty() ? tr("Untitled.json") : doc_.path(), tr(kFilter));
    return !path.isEmpty() && save_to(path);
}

bool MainWindow::save_to(const QString& path) {
    try {
        doc_.save(path);
    } catch (const project::FileChanged&) {
        return ask_about_newer();
    } catch (const std::exception& e) {
        QMessageBox::warning(this, tr("Save Study"), tr("The study was not saved.\n\n%1").arg(QString::fromUtf8(e.what())));
        return false;
    }
    update_recent(QFileInfo(doc_.path()).absoluteFilePath());
    statusBar()->showMessage(tr("Saved."), 3000);
    return true;
}

namespace {

/// Such as "Ana saved this file at 10:32".
QString who_saved(const project::Stamp& stamp) {
    const QString by = QString::fromStdString(stamp.by);
    const QDateTime at = QDateTime::fromString(QString::fromStdString(stamp.at), Qt::ISODate).toLocalTime();
    if (by.isEmpty() || !at.isValid()) return MainWindow::tr("Someone else changed this file");
    const bool today = at.date() == QDate::currentDate();
    return MainWindow::tr("%1 saved this file %2").arg(by, today ? MainWindow::tr("at %1").arg(QLocale().toString(at.time(), QLocale::ShortFormat))
                                                                 : MainWindow::tr("on %1").arg(QLocale().toString(at, QLocale::ShortFormat)));
}

} // namespace

bool MainWindow::ask_about_newer() {
    if (!doc_.newer()) return false;
    if (theirs_) { // already decided to review
        start_review();
        return false;
    }
    const bool mine = doc_.modified();
    const bool can_review = mine && doc_.base();
    QMessageBox box(QMessageBox::Information, tr("Newer Version"), tr("%1, after you opened it.").arg(who_saved(doc_.newer()->stamp)), QMessageBox::Cancel, this);
    box.setInformativeText(!mine        ? tr("You have no unsaved changes, so you can go on with the newer version.")
                           : can_review ? tr("Review the changes to keep both versions in one file, or save yours as another file.")
                                        : tr("You have unsaved changes. Save them as another file, so that neither version is lost."));
    auto* review = can_review ? box.addButton(tr("Review Changes"), QMessageBox::AcceptRole) : nullptr;
    auto* newest = mine ? nullptr : box.addButton(tr("Open Newer Version"), QMessageBox::AcceptRole);
    auto* other = mine ? box.addButton(tr("Save As..."), can_review ? QMessageBox::ActionRole : QMessageBox::AcceptRole) : nullptr;
    auto* differences = can_review ? nullptr : box.addButton(tr("Show Differences"), QMessageBox::ActionRole);
    box.setDefaultButton(review ? review : newest ? newest : other);
    box.exec();
    const auto* clicked = box.clickedButton();
    if (!clicked) return false;
    if (clicked == review) start_review();
    else if (clicked == newest) open_file(doc_.path());
    else if (clicked == differences) compare_with(doc_.path());
    else if (clicked == other) return save_as();
    return false;
}

bool MainWindow::start_review() {
    try {
        const auto file = project::read_model(doc_.path().toStdString());
        Study study = io::JsonModelIO::from_json_string(file.text);
        diagram::place_missing(study.network);
        theirs_ = std::make_shared<const Study>(std::move(study));
        theirs_file_ = file.state;
    } catch (const std::exception& e) {
        QMessageBox::warning(this, tr("Review Changes"), tr("%1 could not be opened.\n\n%2").arg(QFileInfo(doc_.path()).fileName(), QString::fromUtf8(e.what())));
        return false;
    }
    stop_comparing();
    review_open_ = doc_.opened();
    review_path_ = doc_.path();
    update_review();
    if (!theirs_) return false;
    const bool first = review_dock_->isHidden();
    review_dock_->show();
    review_dock_->raise();
    if (first && !review_dock_->isFloating()) resizeDocks({review_dock_}, {std::max(review_dock_->height(), height() * 40 / 100)}, Qt::Vertical);
    return true;
}

void MainWindow::update_review() {
    review_wait_.stop();
    if (!theirs_) return;
    try {
        auto merge = std::make_unique<const project::Merge>(*doc_.base(), doc_.study(), *theirs_);
        merged_ = merge->resolve(choices_);
        std::swap(merge_, merge); // the panel still looks at the old one until the next line
        show_review();
    } catch (const std::exception& e) {
        stop_review();
        QMessageBox::warning(this, tr("Review Changes"), tr("The two versions could not be brought together. Nothing was changed.\n\n%1").arg(QString::fromUtf8(e.what())));
    }
}

void MainWindow::show_review() {
    const QString who = QString::fromStdString(theirs_file_.stamp.by);
    const bool self = theirs_file_.stamp.by == project::user_name(); // on another computer, or in another window
    review_->show_review(who_saved(theirs_file_.stamp), self ? QString() : who, *merge_, merged_);
    scene_->set_differences(differences_to_come(doc_.study(), std::make_shared<const Study>(merged_.study)));
}

void MainWindow::stop_review() {
    if (!theirs_) return;
    theirs_.reset();
    review_wait_.stop();
    review_->clear();
    merge_.reset();
    merged_ = {};
    choices_.clear();
    scene_->set_differences({});
    review_dock_->hide();
}

void MainWindow::finish_review() {
    if (review_wait_.isActive()) update_review(); // an edit of a moment ago
    if (!merge_ || merged_.open) return;
    // Each version can be fine, and both together not, such as two swing buses.
    const auto texts = [](const Study& s) {
        std::set<std::string> all;
        for (const auto& i : edit::check(s.network)) all.insert(i.text);
        return all;
    };
    const auto mine = texts(doc_.study()), theirs = texts(*theirs_);
    QStringList found;
    for (const auto& t : texts(merged_.study)) if (!mine.contains(t) && !theirs.contains(t)) found << QString::fromStdString(t);
    if (!found.isEmpty()) {
        QMessageBox box(QMessageBox::Warning, tr("Save Both"), tr("Both versions together have a problem that neither of them has."), QMessageBox::Cancel, this);
        const int more = static_cast<int>(found.size()) - 5;
        box.setInformativeText(QStringList(found.mid(0, 5)).join("\n") + (more > 0 ? tr("\nand %1 more").arg(more) : QString()));
        auto* anyway = box.addButton(tr("Save Anyway"), QMessageBox::AcceptRole);
        box.setDefaultButton(QMessageBox::Cancel);
        box.exec();
        if (box.clickedButton() != anyway) return;
    }
    // The file can have changed again. Then this version stays as it is here, and the next review starts from it.
    try {
        if (project::changed_since(doc_.path().toStdString(), theirs_file_)) {
            QMessageBox::information(this, tr("Save Both"), tr("The file was saved again in the meantime. The list now shows its newest version, and keeps what you chose."));
            start_review();
            return;
        }
    } catch (const std::exception& e) {
        QMessageBox::warning(this, tr("Save Both"), tr("The study was not saved.\n\n%1").arg(QString::fromUtf8(e.what())));
        return;
    }
    Study result = merged_.study;
    const auto theirs_study = theirs_;
    const auto file = theirs_file_;
    stop_review();
    doc_.bring_in(std::move(result), theirs_study, file);
    save();
}

void MainWindow::show_decision(const project::Decision& decision) {
    if (decision.system) return;
    // Numbers can differ between the versions, so look for the item by its identity.
    const auto find = [&decision](const Study& in) -> std::optional<Ref> {
        Study s = in;
        std::optional<Ref> found;
        int number = 0;
        edit::for_each_identity(s, [&](edit::RecordKind kind, int n, const std::string&, Identity& uid) {
            if (kind == decision.kind && uid.text == decision.key) number = n;
        });
        if (!number) return found;
        for (int k = 0; k <= static_cast<int>(Kind::GroundingBank); ++k) {
            if (edit::record_kind(static_cast<Kind>(k)) == decision.kind) found = Ref{static_cast<Kind>(k), number};
        }
        if (decision.relay) {
            if (const auto* rg = find_number(s.relay_groups, number)) found = rg->branch;
        }
        return found;
    };
    if (const auto here = find(doc_.study())) {
        show_equipment(*here);
    } else if (const auto there = find(merged_.study)) {
        scene_->clearSelection();
        if (const auto place = scene_->place_of_gone(*there)) split_->active()->ensureVisible(*place, 100, 100);
    }
}

void MainWindow::update_newer() {
    newer_->setVisible(doc_.newer().has_value());
    if (doc_.newer()) newer_->setText(who_saved(doc_.newer()->stamp));
}

bool MainWindow::offer_recovery() {
    for (const auto& left : WorkCopy::left_behind()) {
        const QString name = left.path.isEmpty() ? tr("a study without a file") : QFileInfo(left.path).fileName();
        QMessageBox box(QMessageBox::Question, tr("Unsaved Work"), tr("Vail closed without saving %1.").arg(name), QMessageBox::NoButton, this);
        box.setInformativeText(tr("There is a copy of your work from %1. Opening it does not change the file until you save.").arg(QLocale().toString(left.when, QLocale::ShortFormat)));
        auto* open = box.addButton(tr("Open My Work"), QMessageBox::AcceptRole);
        auto* remove = box.addButton(tr("Delete It"), QMessageBox::DestructiveRole);
        box.setEscapeButton(box.addButton(tr("Ask Me Later"), QMessageBox::RejectRole));
        box.setDefaultButton(open);
        box.exec();
        if (box.clickedButton() == remove) {
            WorkCopy::remove(left);
        } else if (box.clickedButton() == open) {
            try {
                doc_.recover(left);
            } catch (const std::exception& e) {
                QMessageBox::warning(this, tr("Unsaved Work"), tr("The copy could not be opened.\n\n%1").arg(QString::fromUtf8(e.what())));
                continue;
            }
            clear_fault();
            split_->active()->zoom_to_fit();
            return true;
        } else {
            return false;
        }
    }
    return false;
}

void MainWindow::closeEvent(QCloseEvent* event) {
    if (!ready_to_replace() || !scripts_->ready_to_close()) {
        event->ignore();
        return;
    }
    QSettings().setValue("window_geometry", save_place());
    QSettings().setValue("window_layout", saveState(kLayoutVersion));
    QStringList open;
    for (const ScriptTab* t : scripts_->tabs()) {
        if (!t->path().isEmpty()) open << t->path();
    }
    QSettings().setValue("open_scripts", open);
    for (StudyWindow* w : {coordination_window_, flow_window_}) {
        w->save_layout();
        w->hide(); // the program ends with its last window
    }
    event->accept();
}

void MainWindow::changeEvent(QEvent* event) {
    if (event->type() == QEvent::ActivationChange && isActiveWindow()) scripts_->reload_changed();
    Window::changeEvent(event);
}

void MainWindow::export_pdf() {
    const QString path = QFileDialog::getSaveFileName(this, tr("Export Diagram"), tr("Diagram.pdf"), tr("PDF files (*.pdf)"));
    if (path.isEmpty()) return;
    scene_->clearSelection();
    const QRectF area = scene_->itemsBoundingRect().adjusted(-20, -20, 20, 20);
    QPdfWriter writer(path);
    writer.setPageSize(QPageSize(QPageSize::Tabloid));
    writer.setPageOrientation(area.width() >= area.height() ? QPageLayout::Landscape : QPageLayout::Portrait);
    QPainter painter;
    if (!painter.begin(&writer)) {
        QMessageBox::warning(this, tr("Export Diagram"), tr("The PDF could not be written. Is it open in another program?"));
        return;
    }
    const bool grid_was_on = scene_->grid_visible();
    scene_->set_grid_visible(false);
    scene_->set_colors(DiagramColors::print());
    scene_->render(&painter, QRectF(), area, Qt::KeepAspectRatio);
    scene_->set_colors(ThemeManager::instance().current().diagram);
    scene_->set_grid_visible(grid_was_on);
    painter.end();
    statusBar()->showMessage(tr("Exported."), 3000);
}

void MainWindow::show_equipment(Ref ref) {
    auto* it = scene_->item(ref);
    if (!it) return;
    scene_->set_tool(OneLineScene::Tool::Select);
    scene_->select({ref});
    split_->active()->ensureVisible(it, 100, 100);
}

void MainWindow::edit_system() {
    const NetworkModel& net = doc_.network();
    StudyDialog dialog(net.base_mva(), net.frequency_hz(), this);
    if (dialog.exec() != QDialog::Accepted) return;
    if (dialog.base_mva() == net.base_mva() && dialog.frequency_hz() == net.frequency_hz()) return;
    Study edited = doc_.study();
    edit::rebase_mva(edited.network, dialog.base_mva());
    edited.network.set_frequency_hz(dialog.frequency_hz());
    doc_.commit(tr("Change System Settings"), std::move(edited));
}

bool MainWindow::show_issues(const std::vector<edit::Issue>& found) {
    issue_refs_.clear();
    issues_->clear();
    bool blocked = false;
    for (const auto& issue : found) {
        blocked = blocked || issue.blocks_solution;
        issue_refs_.push_back(issue.refs);
        issues_->addItem((issue.blocks_solution ? tr("Problem: ") : tr("Warning: ")) + QString::fromStdString(issue.text));
    }
    issues_dock_->setVisible(!found.empty());
    if (!found.empty()) issues_dock_->raise();
    return !blocked;
}

void MainWindow::check_model() {
    const auto found = edit::check(network());
    show_issues(found);
    if (found.empty()) statusBar()->showMessage(tr("No problems found."), 5000);
}

void MainWindow::compare_with(const QString& path) {
    Study other;
    try {
        other = Document::read(path);
    } catch (const std::exception& e) {
        QMessageBox::warning(this, tr("Compare"), tr("%1 could not be opened.\n\n%2").arg(QFileInfo(path).fileName(), QString::fromUtf8(e.what())));
        return;
    }
    stop_review();
    const QFileInfo file(path);
    compared_ = std::make_shared<const Study>(std::move(other));
    compared_file_ = file != QFileInfo(doc_.path());
    compared_open_ = doc_.opened();
    // The time, because saving the open study does not change what it is compared with.
    compared_name_ = tr("%1, saved %2").arg(file.fileName(), QLocale().toString(file.lastModified(), QLocale::ShortFormat));
    update_comparison();
    compare_dock_->show();
    compare_dock_->raise();
}

void MainWindow::update_comparison() {
    compare_wait_.stop();
    if (!compared_) return;
    compare_->show_changes(compared_name_, project::compare(*compared_, doc_.study()), compared_file_);
    mark_differences();
}

void MainWindow::mark_differences() {
    if (compared_) scene_->set_differences(differences_of(compare_->shown(), compared_, doc_.study()));
}

void MainWindow::stop_comparing() {
    if (!compared_) return;
    compared_.reset();
    compare_wait_.stop();
    compare_->clear();
    scene_->set_differences({});
    compare_dock_->hide();
}

void MainWindow::show_change(const project::ItemChange& change) {
    if (change.after_place) {
        show_equipment(*change.after_place);
        const bool of_relay = change.kind >= edit::RecordKind::RelayGroup && change.kind <= edit::RecordKind::Differential;
        if (of_relay && find_number(doc_.study().relay_groups, change.after_number)) relays_->select({change.after_number, RelayRef::Part::Relay, {}});
    } else if (change.before_place) {
        scene_->clearSelection();
        if (const auto place = scene_->place_of_gone(*change.before_place)) split_->active()->ensureVisible(*place, 100, 100);
    }
}

void MainWindow::clear_fault() {
    fault_panel_->clear_location();
    if (scene_->fault() || !scene_->results()) scene_->set_fault(std::nullopt);
    update_shown();
}

QString MainWindow::run_fault() {
    if (!fault_panel_->has_location()) return {};
    const NetworkModel& net = doc_.network();
    const Ref at = fault_panel_->location();
    if (!edit::exists(net, at)) {
        clear_fault();
        return tr("The faulted equipment is not in the study.");
    }
    const auto fault = fault_panel_->fault();
    fault_panel_->set_location(net, at, fault.percent); // its name may have changed
    auto solved = study::run(net, fault);
    show_issues(solved.issues);
    shown_flow_.reset();
    if (solved.result) {
        fault_panel_->show_result(net, &*solved.result);
        scene_->set_fault(std::move(solved.result), &fault);
        statusBar()->showMessage(tr("Currents are those leaving each bus. Arrows point the way it flows to the fault."));
    } else {
        QString why = QString::fromStdString(solved.problem);
        if (!solved.issues.empty()) why += tr(" See the list below the diagram.");
        scene_->set_results(std::nullopt);
        scene_->set_fault(std::nullopt, &fault);
        fault_panel_->show_result(net, nullptr, why);
    }
    update_shown();
    return QString::fromStdString(solved.problem);
}

void MainWindow::build_study_windows() {
    coordination_window_ = new StudyWindow("coordination_window", {1280, 900});
    coordination_window_->setCentralWidget(coordination_);
    flow_window_ = new StudyWindow("flow_window", {1000, 480});
    flow_window_->setCentralWidget(study_results_);
}

void MainWindow::show_window(StudyWindow* window) {
    window->present(!host_->running()); // a script leaves the focus where the user is typing
}

QWidget* MainWindow::front() {
    for (StudyWindow* w : {coordination_window_, flow_window_}) {
        if (w->isActiveWindow()) return w;
    }
    return this;
}

void MainWindow::tell(const QString& text) {
    statusBar()->showMessage(text);
    coordination_window_->statusBar()->showMessage(text);
}

void MainWindow::show_fault_levels() {
    if (!show_issues(edit::check_fault_data(network(), true))) {
        statusBar()->showMessage(tr("Fix the problems listed below, then try again."));
        return;
    }
    fault_levels_->calculate(network());
    levels_dock_->show();
    levels_dock_->raise();
}

QString MainWindow::solve_power_flow(const study::PowerFlowCase& c, bool quiet) {
    auto solved = study::run(doc_.network(), c);
    show_issues(solved.issues);
    clear_fault();
    shown_flow_.reset();
    if (!solved.result || !solved.result->converged) {
        scene_->set_results(std::nullopt);
        update_shown();
        if (!solved.result) {
            statusBar()->showMessage(tr("Fix the problems listed below, then solve again."));
            return QString::fromStdString(solved.problem);
        }
        if (quiet) return tr("The power flow has no solution.");
        QMessageBox::warning(this, tr("Power Flow"),
                             tr("No solution was found after %1 iterations. The largest mismatch was %2 MW and %3 Mvar.\n\n"
                                "Check for loads that are too large for the network, or wrong impedances.")
                                 .arg(solved.result->iterations)
                                 .arg(solved.result->max_p_mismatch_mw, 0, 'g', 4)
                                 .arg(solved.result->max_q_mismatch_mvar, 0, 'g', 4));
        return tr("The power flow has no solution.");
    }
    statusBar()->showMessage(tr("Solved in %1 iterations. Load %2 MW, losses %3 MW. Flows show MW and Mvar leaving each bus.")
                                 .arg(solved.result->iterations)
                                 .arg(solved.result->total_load_mw, 0, 'f', 1)
                                 .arg(solved.result->total_loss_mw, 0, 'f', 2));
    scene_->set_results(std::move(solved.result), &c);
    shown_flow_ = c;
    update_shown();
    return {};
}

// ---------------------------------------------------------------------------
// Scripts
// ---------------------------------------------------------------------------

void MainWindow::build_script_actions() {
    const auto add = [this](const QString& text, const QString& key, const QString& icon, auto slot) {
        QAction* a = script_menu_->addAction(text);
        a->setShortcut(QKeySequence(key));
        connect(a, &QAction::triggered, this, slot);
        return icon.isEmpty() ? a : with_icon(a, icon);
    };
    QAction* new_script = add(tr("&New Script"), "Ctrl+Shift+N", "new", [this] {
        scripts_dock_->show();
        scripts_->new_script();
    });
    QAction* open_script = add(tr("&Open Script..."), "Ctrl+Shift+O", "open", [this] {
        const QString near_by = scripts_->current() ? scripts_->current()->path() : doc_.path();
        const QString path = QFileDialog::getOpenFileName(this, tr("Open Script"), QFileInfo(near_by).path(), tr("Python scripts (*.py)"));
        if (path.isEmpty()) return;
        scripts_dock_->show();
        scripts_->open(path);
    });
    save_script_as_ = add(tr("Save Script &As..."), {}, {}, [this] {
        if (scripts_->current()) scripts_->save_as(scripts_->current());
    });
    script_menu_->addSeparator();
    run_script_ = add(tr("&Run Script"), "Ctrl+Return", "solve", [this] { run_script(); });
    run_selection_ = add(tr("Run Se&lection"), "Shift+Return", "run_part", [this] { run_selection(); });
    run_selection_->setToolTip(tr("Run the selected lines, or the current one, with the variables of the last run (Shift+Enter)"));
    run_selection_->setShortcutContext(Qt::WidgetWithChildrenShortcut);
    scripts_->addAction(run_selection_);
    stop_script_ = add(tr("&Stop"), "Ctrl+.", "stop", [this] { host_->stop(); });
    script_menu_->addSeparator();
    python_menu_ = script_menu_->addMenu(tr("&Python"));
    connect(python_menu_, &QMenu::aboutToShow, this, &MainWindow::list_pythons);
    scripts_->set_actions({new_script, open_script, nullptr, run_script_, run_selection_, stop_script_});

    connect(scripts_, &ScriptsPanel::current_changed, this, &MainWindow::update_script_actions);
    connect(scripts_, &ScriptsPanel::run_requested, this, &MainWindow::run_script);
    connect(scripts_, &ScriptsPanel::run_selection_requested, this, &MainWindow::run_selection);
    connect(scripts_, &ScriptsPanel::added, this, &MainWindow::add_assist);
    // The console carries on from the script, so that is what it is completed from.
    auto* console = new ScriptAssist(output_->console(), *assist_, [this] {
        const ScriptTab* tab = scripts_->current();
        return tab ? ScriptAssist::Context{tab->editor()->toPlainText() + "\n", tab->path()} : ScriptAssist::Context{"import vail\n", {}};
    });
    connect(console, &ScriptAssist::definition_found, this, [this](const QString& file, int line, bool) {
        if (!file.isEmpty()) show_script(file, line);
        else if (scripts_->current()) show_script(scripts_->current()->python_name(), line);
    });
    connect(output_, &OutputPanel::entered, this, [this](const QString& code) { host_->run_more("<console>", code); });
    connect(output_, &OutputPanel::location_chosen, this, &MainWindow::show_script);
    connect(host_, &ScriptHost::started, this, [this] {
        script_time_.start();
        results_->begin_run();
        update_script_actions();
        statusBar()->showMessage(tr("Running..."));
    });
    connect(host_, &ScriptHost::output, this, [this](const QString& text, bool error) {
        output_->append(text, error ? OutputPanel::Style::Error : OutputPanel::Style::Normal);
    });
    connect(host_, &ScriptHost::finished, this, [this](ScriptHost::Status status, int) {
        update_script_actions();
        const QString time = tr("%1 s").arg(0.001 * static_cast<double>(script_time_.isValid() ? script_time_.elapsed() : 0), 0, 'f', 1);
        if (status == ScriptHost::Status::Finished) {
            statusBar()->showMessage(tr("Finished in %1.").arg(time), 5000);
        } else if (status == ScriptHost::Status::Stopped) {
            output_->append(tr("Stopped.\n"), OutputPanel::Style::Note);
            statusBar()->showMessage(tr("Stopped after %1.").arg(time), 5000);
        } else {
            output_dock_->show();
            output_dock_->raise();
            statusBar()->showMessage(tr("The script ended with an error."), 5000);
        }
    });
    // A panel that was hidden comes back as narrow as it can be. Give this one a useful width.
    connect(scripts_dock_, &QDockWidget::visibilityChanged, this, [this](bool visible) {
        if (!visible || scripts_dock_->isFloating()) return;
        QTimer::singleShot(0, this, [this] {
            if (scripts_dock_->isFloating() || scripts_dock_->width() > scripts_->minimumWidth() + 20) return;
            resizeDocks({scripts_dock_, inspector_dock_}, {std::clamp(width() * 32 / 100, 360, 640), 300}, Qt::Horizontal);
        });
    });
    update_script_actions();
}

void MainWindow::update_script_actions() {
    const bool tab = scripts_->current() != nullptr;
    const bool running = host_->running();
    run_script_->setEnabled(tab && !running);
    run_selection_->setEnabled(tab && !running);
    save_script_as_->setEnabled(tab);
    stop_script_->setEnabled(running);
    output_->set_running(running);
}

void MainWindow::add_assist(ScriptTab* tab) {
    assist_->warm_up();
    auto* assist = new ScriptAssist(tab->editor(), *assist_, [tab] { return ScriptAssist::Context{{}, tab->path()}; });
    connect(assist, &ScriptAssist::definition_found, this, [this, tab](const QString& file, int line, bool library) {
        const bool open = file.isEmpty() || scripts_->find(QDir::toNativeSeparators(file));
        show_script(file.isEmpty() ? tab->python_name() : QDir::toNativeSeparators(file), line);
        if (library && !open && scripts_->current() != tab) scripts_->current()->editor()->setReadOnly(true);
    });
}

void MainWindow::list_pythons() {
    python_menu_->clear();
    const QString current = ScriptHost::python();
    bool listed = false;
    const auto add = [&](const QString& text, const QString& path) {
        QAction* a = python_menu_->addAction(text);
        a->setCheckable(true);
        a->setChecked(path.compare(current, Qt::CaseInsensitive) == 0);
        a->setToolTip(path);
        listed = listed || a->isChecked();
        connect(a, &QAction::triggered, this, [this, path] {
            ScriptHost::choose(path);
            assist_->restart();
        });
    };
    for (const auto& p : ScriptHost::installed()) add(p.name, p.path);
    if (!listed && !current.isEmpty()) add(QDir::toNativeSeparators(current), current);
    python_menu_->addSeparator();
    connect(python_menu_->addAction(tr("&Browse...")), &QAction::triggered, this, [this] {
#ifdef Q_OS_WIN
        const QString path = QFileDialog::getOpenFileName(this, tr("Choose Python"), {}, tr("Python (python.exe)"));
#else
        const QString path = QFileDialog::getOpenFileName(this, tr("Choose Python"));
#endif
        if (path.isEmpty()) return;
        ScriptHost::choose(QDir::toNativeSeparators(path));
        assist_->restart();
    });
}

void MainWindow::restore_scripts() {
    for (const QString& path : QSettings().value("open_scripts").toStringList()) scripts_->open(path, true);
}

void MainWindow::run_script() {
    ScriptTab* tab = scripts_->current();
    if (!tab || host_->running()) return;
    if (!tab->path().isEmpty() && tab->modified() && !scripts_->save(tab)) return;
    tab->editor()->set_error_line(0);
    output_dock_->show();
    output_dock_->raise();
    output_->append(tr("Run %1\n").arg(tab->title()), OutputPanel::Style::Note);
    const QPointer<ScriptTab> ran = tab;
    connect(host_, &ScriptHost::finished, this, [ran](ScriptHost::Status, int line) {
        if (ran && line > 0) ran->editor()->set_error_line(line);
    }, Qt::SingleShotConnection);
    host_->run(tab->python_name(), tab->path(), tab->editor()->toPlainText());
}

void MainWindow::run_selection() {
    ScriptTab* tab = scripts_->current();
    if (!tab || host_->running()) return;
    const auto [code, line] = tab->editor()->selected_code();
    if (code.trimmed().isEmpty()) return;
    output_dock_->show();
    output_dock_->raise();
    output_->append(">>> " + QString(code).replace("\n", "\n... ") + "\n", OutputPanel::Style::Note);
    host_->run_more(tab->python_name(), code, line);
}

void MainWindow::show_script(const QString& file, int line) {
    ScriptTab* tab = scripts_->find(file);
    if (!tab && QFileInfo(file).isFile()) tab = scripts_->open(file);
    if (!tab) return;
    scripts_dock_->show();
    for (QWidget* w = tab->parentWidget(); w; w = w->parentWidget()) {
        if (auto* tabs = qobject_cast<QTabWidget*>(w)) {
            tabs->setCurrentWidget(tab);
            break;
        }
    }
    tab->editor()->go_to_line(line);
    tab->editor()->setFocus();
}

QJsonObject MainWindow::answer_script(const QJsonObject& request) {
    const QString what = request["what"].toString();
    const auto refs = [&request] {
        std::vector<Ref> all;
        for (const QJsonValue& v : request["refs"].toArray()) all.push_back({static_cast<Kind>(v[0].toInt()), v[1].toInt()});
        return all;
    };
    const auto require = [](const QString& problem) {
        if (!problem.isEmpty()) throw std::runtime_error(problem.toStdString());
    };

    if (what == "commit") {
        if (request["base"].toInt() != doc_.revision()) {
            const QJsonObject mine = host_->study_message();
            return {{"refused", true}, {"study", mine["text"]}, {"revision", mine["revision"]}};
        }
        const Study& now = doc_.study();
        Study edited = io::JsonModelIO::from_json_string(request["study"].toString().toStdString());
        edited.warnings = now.warnings;
        const bool same_cases = edited.cases == now.cases;
        const bool same_network = io::JsonModelIO::to_json_string(edited.network) == io::JsonModelIO::to_json_string(now.network);
        const bool same_relays = io::JsonModelIO::to_json_string({}, edited.relay_groups) == io::JsonModelIO::to_json_string({}, now.relay_groups);
        if (!same_network || !same_relays || !same_cases) {
            const auto change = same_network && same_relays   ? Document::Change::Cases
                                : same_network && same_cases ? Document::Change::Relays
                                                             : Document::Change::Network;
            doc_.commit(request["name"].toString(), std::move(edited), change);
        }
        return {{"revision", doc_.revision()}};
    }
    if (what == "plot" || what == "table") {
        const QString name = request["name"].toString();
        if (what == "plot") {
            results_->show_plot(name, QByteArray::fromBase64(request["png"].toString().toLatin1()),
                                QByteArray::fromBase64(request["svg"].toString().toLatin1()));
        } else {
            results_->show_table(name, request["columns"].toVariant().toStringList(), request["rows"].toArray());
        }
        if (results_dock_->isHidden()) { // not just behind another tab
            results_dock_->show();
            // A panel that was hidden comes back as small as it can be.
            if (!results_dock_->isFloating()) resizeDocks({results_dock_}, {std::max(results_dock_->height(), height() * 45 / 100)}, Qt::Vertical);
        }
        results_dock_->raise();
        return {};
    }
    if (request.contains("base") && request["base"].toInt() != doc_.revision()) {
        throw std::runtime_error("The study was changed in the window while the script was running. Run the script again.");
    }
    if (what == "save") {
        const QString path = request["path"].isString() ? request["path"].toString() : doc_.path();
        if (path.isEmpty()) throw std::runtime_error("This study has no file yet. Give save() a path.");
        doc_.save(path);
        update_recent(QFileInfo(doc_.path()).absoluteFilePath());
        return {{"path", doc_.path()}};
    }
    if (what == "selected") {
        QJsonArray all;
        for (const Ref& r : scene_->selected()) all.append(QJsonArray{static_cast<int>(r.kind), r.id});
        return {{"refs", all}};
    }
    if (what == "select") {
        scene_->set_tool(OneLineScene::Tool::Select);
        scene_->select(refs());
        return {};
    }
    if (what == "zoom") {
        QRectF area;
        for (const Ref& r : refs()) {
            if (const auto* item = scene_->item(r)) area = area.united(item->sceneBoundingRect());
        }
        if (area.isEmpty()) split_->active()->zoom_to_fit();
        else split_->active()->zoom_to(area);
        return {};
    }
    if (what == "split") {
        const QString how = request["how"].toString();
        if (how.isEmpty()) split_->unsplit();
        else split_->split(how == "below" ? Qt::Vertical : Qt::Horizontal);
        return {};
    }
    if (what == "show relay") {
        const QString part = request["part"].toString();
        const bool curve = part == "oc_elements", zone = part == "distance_zones"; // the panel has no rows for other elements
        const RelayRef ref{request["relay"].toInt(), curve ? RelayRef::Part::Overcurrent : zone ? RelayRef::Part::Zone : RelayRef::Part::Relay,
                           curve || zone ? request["element"].toString().toStdString() : std::string()};
        open_relay(ref.relay);
        relays_->select(ref);
        if (!curve && !zone) return {};
        show_window(coordination_window_);
        coordination_->show_element(ref);
        return {};
    }
    if (what == "show curves") {
        std::vector<RelayRef> curves;
        for (const QJsonValue& v : request["curves"].toArray()) curves.push_back({v[0].toInt(), RelayRef::Part::Overcurrent, v[1].toString().toStdString()});
        const auto damage = refs();
        show_window(coordination_window_);
        coordination_->show_curves(curves, {damage.begin(), damage.end()});
        return {};
    }
    // Showing a result can bring the list of warnings to the front. Put the output back.
    const bool output_was_shown = output_dock_->isVisible();
    if (what == "show case") {
        const QString kind = request["kind"].toString();
        const auto type = kind == "fault_case"          ? CaseRef::Type::Fault
                          : kind == "case_study"        ? CaseRef::Type::Study
                          : kind == "contingency"       ? CaseRef::Type::Contingency
                          : kind == "pair_case"         ? CaseRef::Type::PairCase
                                                        : CaseRef::Type::PowerFlow;
        require(run_case({type, request["case"].toInt()}, true));
    } else if (what == "show") {
        if (conditions()) open_contingency(0);
        const auto cases = io::JsonModelIO::cases_from_json_string(
            QJsonDocument(request["case"].toObject()).toJson(QJsonDocument::Compact).toStdString());
        if (!cases.fault.empty()) require(show_fault_case(cases.fault.front()));
        else if (!cases.power_flow.empty()) require(solve_power_flow(cases.power_flow.front(), true));
    } else {
        throw std::runtime_error("This version of the window does not know \"" + what.toStdString() + "\".");
    }
    if (output_was_shown) output_dock_->raise();
    return {};
}

} // namespace vail::app
