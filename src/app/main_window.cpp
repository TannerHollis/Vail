#include "main_window.hpp"

#include "equipment_dialog.hpp"

#include <vale/core/benchmarks.hpp>

#include <QActionGroup>
#include <QCloseEvent>
#include <QComboBox>
#include <QCompleter>
#include <QDockWidget>
#include <QFileDialog>
#include <QFileInfo>
#include <QInputDialog>
#include <QLabel>
#include <QListWidget>
#include <QMenuBar>
#include <QMessageBox>
#include <QPageLayout>
#include <QPainter>
#include <QPdfWriter>
#include <QSettings>
#include <QStatusBar>
#include <QToolBar>

namespace vale::app {

namespace {

constexpr int kMaxRecent = 8;
const char* kFilter = QT_TRANSLATE_NOOP("MainWindow", "Vale studies (*.json)");

} // namespace

MainWindow::MainWindow(QWidget* parent) : QMainWindow(parent) {
    scene_ = new OneLineScene(doc_, [this](Study& draft, Ref& ref, bool is_new) {
        return EquipmentDialog::edit(draft, ref, is_new, this);
    }, this);
    view_ = new OneLineView(scene_, this);
    setCentralWidget(view_);

    issues_ = new QListWidget;
    issues_dock_ = new QDockWidget(tr("Model Check"), this);
    issues_dock_->setObjectName("issues");
    issues_dock_->setWidget(issues_);
    addDockWidget(Qt::BottomDockWidgetArea, issues_dock_);
    issues_dock_->hide();
    connect(issues_, &QListWidget::currentRowChanged, this, [this](int row) {
        if (row < 0 || row >= static_cast<int>(issue_refs_.size())) return;
        const auto& refs = issue_refs_[static_cast<std::size_t>(row)];
        if (refs.empty()) return;
        scene_->set_tool(OneLineScene::Tool::Select);
        scene_->select(refs);
        if (auto* it = scene_->item(refs.front())) view_->ensureVisible(it, 100, 100);
    });

    counts_ = new QLabel;
    statusBar()->addPermanentWidget(counts_);

    build_actions();
    resize(1280, 800);
    restoreGeometry(QSettings().value("window_geometry").toByteArray());

    view_->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(view_, &QWidget::customContextMenuRequested, this, [this](const QPoint& at) {
        if (scene_->tool() != OneLineScene::Tool::Select) return;
        for (QGraphicsItem* it : view_->items(at)) {
            if (auto* e = dynamic_cast<EquipmentItem*>(it->parentItem() ? it->parentItem() : it)) {
                if (!e->isSelected()) scene_->select({e->ref()});
                break;
            }
        }
        show_context_menu(view_->viewport()->mapToGlobal(at));
    });
    connect(scene_, &OneLineScene::hint, this, [this](const QString& text) { statusBar()->showMessage(text); });
    connect(scene_, &QGraphicsScene::selectionChanged, this, &MainWindow::update_actions);
    connect(&doc_, &Document::path_changed, this, &MainWindow::update_title);
    connect(&doc_.undo_stack(), &QUndoStack::cleanChanged, this, &MainWindow::update_title);
    connect(&doc_, &Document::changed, this, [this](Document::Change change) {
        if (change == Document::Change::Network) {
            issues_dock_->hide(); // the findings may no longer be true
            issue_refs_.clear();
            issues_->clear();
        }
        update_actions();
    });
    update_title();
    update_actions();
}

MainWindow::~MainWindow() {
    // The view and scene refer to doc_, which is destroyed before child widgets would be.
    doc_.undo_stack().disconnect(this);
    doc_.disconnect(this);
    delete view_;
    delete scene_;
}

void MainWindow::build_actions() {
    const auto add = [this](QMenu* menu, const QString& text, const QKeySequence& key, auto slot) {
        QAction* a = menu->addAction(text);
        a->setShortcut(key);
        connect(a, &QAction::triggered, this, slot);
        return a;
    };

    QMenu* file = menuBar()->addMenu(tr("&File"));
    add(file, tr("&New"), QKeySequence::New, [this] {
        if (ready_to_replace()) doc_.reset({});
    });
    add(file, tr("&Open..."), QKeySequence::Open, [this] {
        if (!ready_to_replace()) return;
        const QString path = QFileDialog::getOpenFileName(this, tr("Open Study"), QFileInfo(doc_.path()).path(), tr(kFilter));
        if (!path.isEmpty()) open_file(path);
    });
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
    add(file, tr("&Save"), QKeySequence::Save, [this] { save(); });
    add(file, tr("Save &As..."), QKeySequence("Ctrl+Shift+S"), [this] { save_as(); });
    add(file, tr("&Export Diagram as PDF..."), {}, [this] { export_pdf(); });
    file->addSeparator();
    add(file, tr("E&xit"), QKeySequence("Alt+F4"), [this] { close(); });
    update_recent();

    QMenu* edit = menuBar()->addMenu(tr("&Edit"));
    QAction* undo = doc_.undo_stack().createUndoAction(this, tr("&Undo"));
    QAction* redo = doc_.undo_stack().createRedoAction(this, tr("&Redo"));
    undo->setShortcut(QKeySequence::Undo);
    redo->setShortcuts({QKeySequence("Ctrl+Y"), QKeySequence("Ctrl+Shift+Z")});
    edit->addActions({undo, redo});
    edit->addSeparator();
    copy_ = add(edit, tr("&Copy"), QKeySequence::Copy, [this] { scene_->copy_selected(); });
    add(edit, tr("&Paste"), QKeySequence::Paste, [this] { scene_->paste(); });
    delete_ = add(edit, tr("&Delete"), QKeySequence::Delete, [this] { scene_->delete_selected(); });
    add(edit, tr("Select &All"), QKeySequence::SelectAll, [this] {
        scene_->set_tool(OneLineScene::Tool::Select);
        std::vector<Ref> all;
        for (QGraphicsItem* it : scene_->items()) {
            if (auto* e = dynamic_cast<EquipmentItem*>(it)) all.push_back(e->ref());
        }
        scene_->select(all);
    });
    edit->addSeparator();
    rotate_ = add(edit, tr("&Rotate Bus"), QKeySequence("R"), [this] { scene_->rotate_selected(); });
    unbend_ = add(edit, tr("Remove &Bends"), {}, [this] { scene_->remove_bends(); });
    properties_ = add(edit, tr("P&roperties..."), QKeySequence("Return"), [this] {
        const auto refs = scene_->selected();
        if (refs.size() == 1) scene_->edit_properties(refs.front());
    });
    edit->addSeparator();
    add(edit, tr("&Find Bus..."), QKeySequence::Find, [this] { find_bus(); });
    add(edit, tr("&System Settings..."), {}, [this] { edit_system(); });

    QMenu* draw = menuBar()->addMenu(tr("&Draw"));
    QToolBar* tools = addToolBar(tr("Drawing Tools"));
    tools->setObjectName("tools");
    tools->setMovable(false);
    tool_group_ = new QActionGroup(this);
    using Tool = OneLineScene::Tool;
    const std::pair<Tool, std::pair<QString, QString>> all_tools[] = {
        {Tool::Select, {tr("Select"), "S"}},
        {Tool::Bus, {tr("Bus"), "B"}},
        {Tool::Line, {tr("Line"), "L"}},
        {Tool::Transformer2W, {tr("Transformer"), "T"}},
        {Tool::Transformer3W, {tr("Three-Winding"), "Shift+T"}},
        {Tool::Generator, {tr("Generator"), "G"}},
        {Tool::Inverter, {tr("Inverter"), "I"}},
        {Tool::Load, {tr("Load"), "D"}},
        {Tool::Shunt, {tr("Shunt"), "H"}},
    };
    for (const auto& [tool, label] : all_tools) {
        QAction* a = draw->addAction(label.first);
        a->setCheckable(true);
        a->setShortcut(QKeySequence(label.second));
        a->setToolTip(QString("%1 (%2)").arg(label.first, label.second));
        a->setData(QVariant::fromValue(tool));
        a->setChecked(tool == Tool::Select);
        tool_group_->addAction(a);
        tools->addAction(a);
        connect(a, &QAction::triggered, this, [this, t = tool] {
            scene_->set_tool(t);
            view_->setFocus();
        });
        if (tool == Tool::Select) {
            draw->addSeparator();
            tools->addSeparator();
        }
    }
    connect(scene_, &OneLineScene::tool_changed, this, [this](Tool tool) {
        for (QAction* a : tool_group_->actions()) {
            if (a->data().value<Tool>() == tool) a->setChecked(true);
        }
    });

    QMenu* view = menuBar()->addMenu(tr("&View"));
    add(view, tr("Zoom &In"), QKeySequence::ZoomIn, [this] { view_->zoom_by(1.25); });
    add(view, tr("Zoom &Out"), QKeySequence::ZoomOut, [this] { view_->zoom_by(0.8); });
    QAction* fit = add(view, tr("Zoom to &Fit"), QKeySequence("Ctrl+0"), [this] { view_->zoom_to_fit(); });
    view->addSeparator();
    QAction* grid = view->addAction(tr("Show &Grid"));
    grid->setCheckable(true);
    grid->setChecked(true);
    connect(grid, &QAction::toggled, scene_, &OneLineScene::set_grid_visible);

    QMenu* study = menuBar()->addMenu(tr("&Study"));
    add(study, tr("&Check Model"), QKeySequence("F4"), [this] { check_model(true); });
    QAction* solve = add(study, tr("&Solve Power Flow"), QKeySequence("F5"), [this] { solve_power_flow(); });
    add(study, tr("Clear &Results"), {}, [this] { scene_->set_results(std::nullopt); });

    tools->addSeparator();
    tools->addAction(fit);
    tools->addAction(solve);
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
    counts_->setText(tr("%1 buses, %2 lines, %3 transformers")
                         .arg(net.buses().size())
                         .arg(net.lines().size())
                         .arg(net.transformers_2w().size() + net.transformers_3w().size()));
}

void MainWindow::show_context_menu(const QPoint& global) {
    QMenu menu(this);
    if (scene_->selected().empty()) {
        for (QAction* a : tool_group_->actions()) {
            if (a->data().value<OneLineScene::Tool>() != OneLineScene::Tool::Select) menu.addAction(a);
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
    view_->zoom_to_fit();
    for (const auto& w : doc_.study().warnings) QMessageBox::warning(this, tr("Open Study"), QString::fromStdString(w));
    return true;
}

void MainWindow::load_sample(Study study) {
    doc_.reset(std::move(study));
    view_->zoom_to_fit();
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
    scene_->render(&painter, QRectF(), area, Qt::KeepAspectRatio);
    scene_->set_grid_visible(grid_was_on);
    painter.end();
    statusBar()->showMessage(tr("Exported."), 3000);
}

void MainWindow::find_bus() {
    QStringList names;
    std::vector<int> ids;
    for (const Bus& b : doc_.network().buses()) {
        names << QString("%1 %2 (%3 kV)").arg(b.id).arg(QString::fromStdString(b.name)).arg(b.base_kv, 0, 'g', 6);
        ids.push_back(b.id);
    }
    if (names.isEmpty()) return;
    QInputDialog dialog(this);
    dialog.setWindowTitle(tr("Find Bus"));
    dialog.setLabelText(tr("Bus number or name:"));
    dialog.setComboBoxItems(names);
    dialog.setComboBoxEditable(true);
    if (auto* box = dialog.findChild<QComboBox*>()) {
        box->completer()->setFilterMode(Qt::MatchContains);
        box->completer()->setCompletionMode(QCompleter::PopupCompletion);
        box->clearEditText();
    }
    if (dialog.exec() != QDialog::Accepted) return;
    const QString wanted = dialog.textValue().trimmed();
    if (wanted.isEmpty()) return;

    // An exact entry or number wins over a partial name.
    int found = static_cast<int>(names.indexOf(wanted));
    for (int i = 0; found < 0 && i < names.size(); ++i) {
        if (QString::number(ids[static_cast<std::size_t>(i)]) == wanted) found = i;
    }
    for (int i = 0; found < 0 && i < names.size(); ++i) {
        if (names[i].contains(wanted, Qt::CaseInsensitive)) found = i;
    }
    if (found < 0) {
        statusBar()->showMessage(tr("No bus matches \"%1\".").arg(wanted), 5000);
        return;
    }
    const Ref ref{Kind::Bus, ids[static_cast<std::size_t>(found)]};
    scene_->set_tool(OneLineScene::Tool::Select);
    scene_->select({ref});
    view_->centerOn(scene_->item(ref));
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

bool MainWindow::check_model(bool report_success) {
    const auto found = edit::check(doc_.network());
    issue_refs_.clear();
    issues_->clear();
    bool blocked = false;
    for (const auto& issue : found) {
        blocked = blocked || issue.blocks_solution;
        issue_refs_.push_back(issue.refs);
        issues_->addItem((issue.blocks_solution ? tr("Problem: ") : tr("Warning: ")) + QString::fromStdString(issue.text));
    }
    issues_dock_->setVisible(!found.empty());
    if (found.empty() && report_success) statusBar()->showMessage(tr("No problems found."), 5000);
    return !blocked;
}

void MainWindow::solve_power_flow() {
    if (!check_model(false)) {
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
    scene_->set_results(std::move(result));
}

} // namespace vale::app
