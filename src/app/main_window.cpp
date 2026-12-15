#include "main_window.hpp"

#include "equipment_dialog.hpp"

#include <vale/core/benchmarks.hpp>

#include <QActionGroup>
#include <QCloseEvent>
#include <QComboBox>
#include <QDockWidget>
#include <QFileDialog>
#include <QFileInfo>
#include <QLabel>
#include <QListWidget>
#include <QMenuBar>
#include <QMessageBox>
#include <QPageLayout>
#include <QPainter>
#include <QPdfWriter>
#include <QSettings>
#include <QStatusBar>
#include <QTabWidget>
#include <QToolBar>

#include <algorithm>

namespace vale::app {

namespace {

constexpr int kMaxRecent = 8;
const char* kFilter = QT_TRANSLATE_NOOP("MainWindow", "Vale studies (*.json)");

} // namespace

MainWindow::MainWindow(QWidget* parent) : QMainWindow(parent) {
    scene_ = new OneLineScene(doc_, [this](Study& draft, Ref& ref, bool is_new) {
        return EquipmentDialog::edit(draft, ref, is_new, this);
    }, this);
    split_ = new SplitView(scene_, this);
    setCentralWidget(split_);
    build_panels();
    build_actions();
    refresh_icons();

    resize(1440, 900);
    default_layout_ = saveState();
    const QSettings settings;
    restoreGeometry(settings.value("window_geometry").toByteArray());
    restoreState(settings.value("window_layout").toByteArray());
    issues_dock_->hide(); // nothing to show in these yet
    levels_dock_->hide();

    connect(split_, &SplitView::context_menu_requested, this, [this](OneLineView* view, const QPoint& at) {
        if (scene_->tool() != OneLineScene::Tool::Select) return;
        for (QGraphicsItem* it : view->items(at)) {
            if (auto* e = dynamic_cast<EquipmentItem*>(it->parentItem() ? it->parentItem() : it)) {
                if (!e->isSelected()) scene_->select({e->ref()});
                break;
            }
        }
        show_context_menu(view->viewport()->mapToGlobal(at));
    });
    connect(split_, &SplitView::pointer_moved, this, [this](const QPointF& p) {
        position_->setText(QString("%1, %2").arg(p.x(), 0, 'f', 0).arg(p.y(), 0, 'f', 0));
    });
    connect(scene_, &OneLineScene::hint, this, [this](const QString& text) { statusBar()->showMessage(text); });
    connect(scene_, &QGraphicsScene::selectionChanged, this, &MainWindow::update_actions);
    connect(scene_, &OneLineScene::fault_requested, this, [this](Ref at, double percent) {
        fault_panel_->set_location(doc_.network(), at, percent);
        inspector_->setCurrentWidget(fault_panel_);
        run_fault();
    });
    connect(&doc_, &Document::path_changed, this, &MainWindow::update_title);
    connect(&doc_.undo_stack(), &QUndoStack::cleanChanged, this, &MainWindow::update_title);
    connect(&doc_, &Document::changed, this, [this](Document::Change change) {
        if (change == Document::Change::Network) {
            issues_dock_->hide(); // the findings may no longer be true
            issue_refs_.clear();
            issues_->clear();
            levels_dock_->hide();
            fault_levels_->clear();
            equipment_->show_network(doc_.network());
            run_fault(); // keep the fault on screen up to date with the model
        }
        update_actions();
    });
    connect(&ThemeManager::instance(), &ThemeManager::changed, this, [this] {
        refresh_icons();
        equipment_->show_network(doc_.network());
        update_actions();
    });
    update_title();
    update_actions();
}

MainWindow::~MainWindow() {
    // The views and scene refer to doc_, which is destroyed before child widgets would be.
    doc_.undo_stack().disconnect(this);
    doc_.disconnect(this);
    delete split_;
    delete scene_;
}

void MainWindow::build_panels() {
    setCorner(Qt::BottomLeftCorner, Qt::LeftDockWidgetArea);
    setCorner(Qt::BottomRightCorner, Qt::RightDockWidgetArea);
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

    properties_panel_ = new PropertiesPanel;
    fault_panel_ = new FaultPanel;
    inspector_ = new QTabWidget;
    inspector_->setDocumentMode(true);
    inspector_->addTab(properties_panel_, tr("Properties"));
    inspector_->addTab(fault_panel_, tr("Fault"));
    inspector_dock_ = dock(tr("Inspector"), "inspector", inspector_, Qt::RightDockWidgetArea);
    connect(properties_panel_, &PropertiesPanel::edit_requested, this, [this] { properties_->trigger(); });
    connect(fault_panel_, &FaultPanel::changed, this, &MainWindow::run_fault);
    connect(fault_panel_, &FaultPanel::clear_requested, this, &MainWindow::clear_fault);
    connect(fault_panel_, &FaultPanel::summary_requested, this, &MainWindow::show_fault_levels);

    issues_ = new QListWidget;
    issues_dock_ = dock(tr("Model Check"), "issues", issues_, Qt::BottomDockWidgetArea);
    connect(issues_, &QListWidget::currentRowChanged, this, [this](int row) {
        if (row < 0 || row >= static_cast<int>(issue_refs_.size())) return;
        const auto refs = issue_refs_[static_cast<std::size_t>(row)];
        if (refs.empty()) return;
        show_equipment(refs.front());
        scene_->select(refs);
    });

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
    issues_dock_->hide();
    levels_dock_->hide();
    resizeDocks({equipment_dock_, inspector_dock_}, {230, 320}, Qt::Horizontal);
    resizeDocks({levels_dock_}, {230}, Qt::Vertical);

    position_ = new QLabel;
    counts_ = new QLabel;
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
        const QColor color = icon == "solve" ? t.diagram.result : (icon == "fault" ? t.diagram.fault : t.text);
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

    QMenu* file = menuBar()->addMenu(tr("&File"));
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
    bar->addAction(with_icon(add(file, tr("&Save"), QKeySequence::Save, [this] { save(); }), "save"));
    add(file, tr("Save &As..."), QKeySequence("Ctrl+Shift+S"), [this] { save_as(); });
    with_icon(add(file, tr("&Export Diagram as PDF..."), {}, [this] { export_pdf(); }), "pdf");
    file->addSeparator();
    add(file, tr("E&xit"), QKeySequence("Alt+F4"), [this] { close(); });
    update_recent();

    QMenu* edit = menuBar()->addMenu(tr("&Edit"));
    QAction* undo = doc_.undo_stack().createUndoAction(this, tr("&Undo"));
    QAction* redo = doc_.undo_stack().createRedoAction(this, tr("&Redo"));
    undo->setShortcut(QKeySequence::Undo);
    redo->setShortcuts({QKeySequence("Ctrl+Y"), QKeySequence("Ctrl+Shift+Z")});
    edit->addActions({undo, redo});
    icons_.emplace_back(undo, "undo"); // these two name what they undo, so their tooltips are left alone
    icons_.emplace_back(redo, "redo");
    bar->addSeparator();
    bar->addActions({undo, redo});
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
    rotate_ = with_icon(add(edit, tr("&Rotate Bus"), QKeySequence("R"), [this] { scene_->rotate_selected(); }), "rotate");
    unbend_ = add(edit, tr("Remove &Bends"), {}, [this] { scene_->remove_bends(); });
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

    QMenu* draw = menuBar()->addMenu(tr("&Draw"));
    QMenu* view = menuBar()->addMenu(tr("&View"));
    QMenu* study = menuBar()->addMenu(tr("&Study"));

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
    for (QDockWidget* d : {equipment_dock_, inspector_dock_, issues_dock_, levels_dock_}) panels->addAction(d->toggleViewAction());
    panels->addSeparator();
    add(panels, tr("&Reset Layout"), {}, [this] { restoreState(default_layout_); });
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
    add_tool(draw, Tool::Inverter, tr("Inverter"), "I", "inverter");
    add_tool(draw, Tool::Load, tr("Load"), "D", "load");
    add_tool(draw, Tool::Shunt, tr("Shunt"), "H", "shunt");
    connect(scene_, &OneLineScene::tool_changed, this, [this](Tool tool) {
        for (QAction* a : tool_group_->actions()) {
            if (a->data().value<Tool>() == tool) a->setChecked(true);
        }
        if (tool != Tool::Fault) return;
        inspector_dock_->show();
        inspector_->setCurrentWidget(fault_panel_);
    });

    bar->addSeparator();
    bar->addAction(with_icon(add(study, tr("&Check Model"), QKeySequence("F4"), [this] { check_model(); }), "check"));
    bar->addAction(with_icon(add(study, tr("&Solve Power Flow"), QKeySequence("F5"), [this] { solve_power_flow(); }), "solve"));
    study->addSeparator();
    add_tool(study, Tool::Fault, tr("Place &Fault"), "F", "fault");
    bar->addAction(with_icon(add(study, tr("Fault &Levels at All Buses"), QKeySequence("F6"), [this] { show_fault_levels(); }), "summary"));
    study->addSeparator();
    with_icon(add(study, tr("Clear &Results"), {}, [this] {
        clear_fault();
        scene_->set_results(std::nullopt);
    }), "clear");

    bar->addWidget(new QLabel(tr("Show")));
    auto* quantity = new QComboBox;
    quantity->addItems({tr("Phase A"), tr("Phase B"), tr("Phase C"), tr("Ground (3I0)"), tr("Positive sequence"), tr("Negative sequence")});
    quantity->setToolTip(tr("Which fault currents and voltages the diagram shows"));
    quantity->setFocusPolicy(Qt::ClickFocus);
    bar->addWidget(quantity);
    connect(quantity, &QComboBox::currentIndexChanged, this, [this](int i) { scene_->set_quantity(static_cast<FaultQuantity>(i)); });
}

void MainWindow::update_title() {
    const QString name = doc_.path().isEmpty() ? tr("Untitled") : QFileInfo(doc_.path()).completeBaseName();
    setWindowTitle(QString("%1[*] - Vale").arg(name));
    setWindowModified(doc_.modified());
}

void MainWindow::update_actions() {
    const auto refs = scene_->selected();
    bool bus = false;
    bool branch = false;
    for (const Ref& r : refs) {
        bus = bus || r.kind == Kind::Bus;
        branch = branch || r.kind == Kind::Line || r.kind == Kind::Transformer2W;
    }
    copy_->setEnabled(bus);
    delete_->setEnabled(!refs.empty());
    rotate_->setEnabled(bus);
    unbend_->setEnabled(branch);
    properties_->setEnabled(refs.size() == 1);

    const NetworkModel& net = doc_.network();
    properties_panel_->show_selection(net, refs);
    equipment_->set_selected(refs);
    counts_->setText(tr("%1 buses, %2 lines, %3 transformers")
                         .arg(net.buses().size())
                         .arg(net.lines().size())
                         .arg(net.transformers_2w().size() + net.transformers_3w().size()));
}

void MainWindow::show_context_menu(const QPoint& global) {
    QMenu menu(this);
    if (scene_->selected().empty()) {
        for (QAction* a : tool_group_->actions()) {
            const auto tool = a->data().value<OneLineScene::Tool>();
            if (tool != OneLineScene::Tool::Select && tool != OneLineScene::Tool::Fault) menu.addAction(a);
        }
    } else {
        menu.addAction(properties_);
        menu.addSeparator();
        if (rotate_->isEnabled()) menu.addAction(rotate_);
        if (unbend_->isEnabled()) menu.addAction(unbend_);
        if (copy_->isEnabled()) menu.addAction(copy_);
        menu.addAction(delete_);
    }
    menu.exec(global);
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

bool MainWindow::save() {
    if (doc_.path().isEmpty()) return save_as();
    try {
        doc_.save(doc_.path());
    } catch (const std::exception& e) {
        QMessageBox::warning(this, tr("Save Study"), tr("The study was not saved.\n\n%1").arg(QString::fromUtf8(e.what())));
        return false;
    }
    update_recent(QFileInfo(doc_.path()).absoluteFilePath());
    statusBar()->showMessage(tr("Saved."), 3000);
    return true;
}

bool MainWindow::save_as() {
    const QString path = QFileDialog::getSaveFileName(
        this, tr("Save Study"), doc_.path().isEmpty() ? tr("Untitled.json") : doc_.path(), tr(kFilter));
    if (path.isEmpty()) return false;
    try {
        doc_.save(path);
    } catch (const std::exception& e) {
        QMessageBox::warning(this, tr("Save Study"), tr("The study was not saved.\n\n%1").arg(QString::fromUtf8(e.what())));
        return false;
    }
    update_recent(QFileInfo(path).absoluteFilePath());
    return true;
}

void MainWindow::closeEvent(QCloseEvent* event) {
    if (!ready_to_replace()) {
        event->ignore();
        return;
    }
    QSettings().setValue("window_geometry", saveGeometry());
    QSettings().setValue("window_layout", saveState());
    event->accept();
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
    const auto found = edit::check(doc_.network());
    show_issues(found);
    if (found.empty()) statusBar()->showMessage(tr("No problems found."), 5000);
}

void MainWindow::clear_fault() {
    fault_panel_->clear_location();
    scene_->set_fault(std::nullopt);
}

void MainWindow::run_fault() {
    if (!fault_panel_->has_location()) return;
    const NetworkModel& net = doc_.network();
    const Ref at = fault_panel_->location();
    if (!edit::exists(net, at)) {
        clear_fault();
        return;
    }
    const auto spec = fault_panel_->spec();
    fault_panel_->set_location(net, at, spec.line_location_pct); // its name may have changed
    const auto fail = [&](const QString& why) {
        scene_->set_fault(std::nullopt);
        fault_panel_->show_result(net, nullptr, why);
    };
    if (at.kind == Kind::Line) {
        const auto& lines = net.lines();
        const auto it = std::find_if(lines.begin(), lines.end(), [&](const auto& l) { return l.id == at.id; });
        if (!it->in_service) return fail(tr("This line is out of service."));
    }
    const bool ground = spec.fault_type != shortcircuit::FaultType::LLLG && spec.fault_type != shortcircuit::FaultType::LL_BC &&
                        spec.fault_type != shortcircuit::FaultType::LL_CA && spec.fault_type != shortcircuit::FaultType::LL_AB;
    if (!show_issues(edit::check_fault_data(net, ground))) return fail(tr("Some data is missing. See the list below the diagram."));

    NetworkModel copy = net;
    shortcircuit::ShortCircuitOptions options;
    if (fault_panel_->from_power_flow()) {
        if (!show_issues(edit::check(net))) return fail(tr("The power flow cannot be solved. See the list below the diagram."));
        if (!powerflow::PowerFlowSolver::solve(copy).converged) return fail(tr("The power flow has no solution, so there are no pre-fault voltages."));
        options.pre_fault = shortcircuit::PreFaultCondition::PowerFlow;
    }
    auto result = shortcircuit::ShortCircuitSolver::simulate_fault(copy, spec, options);
    if (!result.success) return fail(tr("This fault could not be solved."));
    fault_panel_->show_result(net, &result);
    scene_->set_fault(std::move(result));
    statusBar()->showMessage(tr("Currents are those leaving each bus."));
}

void MainWindow::show_fault_levels() {
    if (!show_issues(edit::check_fault_data(doc_.network(), true))) {
        statusBar()->showMessage(tr("Fix the problems listed below, then try again."));
        return;
    }
    fault_levels_->calculate(doc_.network());
    levels_dock_->show();
    levels_dock_->raise();
}

void MainWindow::solve_power_flow() {
    if (!show_issues(edit::check(doc_.network()))) {
        scene_->set_results(std::nullopt);
        statusBar()->showMessage(tr("Fix the problems listed below, then solve again."));
        return;
    }
    NetworkModel copy = doc_.network();
    auto result = powerflow::PowerFlowSolver::solve(copy);
    if (!result.converged) {
        scene_->set_results(std::nullopt);
        QMessageBox::warning(this, tr("Power Flow"),
                             tr("No solution was found after %1 iterations. The largest mismatch was %2 MW and %3 Mvar.\n\n"
                                "Check for loads that are too large for the network, or wrong impedances.")
                                 .arg(result.iterations)
                                 .arg(result.max_p_mismatch_mw, 0, 'g', 4)
                                 .arg(result.max_q_mismatch_mvar, 0, 'g', 4));
        return;
    }
    statusBar()->showMessage(tr("Solved in %1 iterations. Load %2 MW, losses %3 MW. Flows show MW and Mvar leaving each bus.")
                                 .arg(result.iterations)
                                 .arg(result.total_load_mw, 0, 'f', 1)
                                 .arg(result.total_loss_mw, 0, 'f', 2));
    clear_fault();
    scene_->set_results(std::move(result));
}

} // namespace vale::app
