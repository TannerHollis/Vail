// Drives the one-line editor with real mouse and key events, without showing a window.

#include "../src/app/case_dialogs.hpp"
#include "../src/app/breaker_dialog.hpp"
#include "../src/app/pair_cases.hpp"
#include "../src/app/pair_dialog.hpp"
#include "../src/app/cases.hpp"
#include "../src/app/compare_panel.hpp"
#include "../src/app/local_copies.hpp"
#include "../src/app/coordination_panel.hpp"
#include "../src/app/equipment_dialog.hpp"
#include "../src/app/file_type.hpp"
#include "../src/app/main_window.hpp"
#include "../src/app/one_line_scene.hpp"
#include "../src/app/panels.hpp"
#include "../src/app/results_panel.hpp"
#include "../src/app/script_assist.hpp"
#include "../src/app/script_host.hpp"
#include "../src/app/scripts_panel.hpp"
#include "../src/app/split_view.hpp"
#include "../src/app/study_results.hpp"
#include "../src/app/theme.hpp"

#include <vail/core/benchmarks.hpp>
#include <vail/edit/coupling.hpp>
#include <vail/edit/relay_edit.hpp>
#include <vail/edit/diagram.hpp>
#include <vail/io/model_io.hpp>
#include <vail/study/run.hpp>

#include <QMessageBox>
#include <QVBoxLayout>
#include <QMenuBar>
#include <QAction>
#include <QBuffer>
#include <QCheckBox>
#include <QMouseEvent>
#include <QProcess>
#include <QPushButton>
#include <QStatusBar>
#include <QTableWidget>
#include <QComboBox>
#include <QDialog>
#include <QMenu>
#include <QDockWidget>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QDoubleSpinBox>
#include <QLabel>
#include <QInputDialog>
#include <QLineEdit>
#include <QListWidget>
#include <QTimer>
#include <QToolButton>
#include <QTreeWidget>
#include <QFormLayout>
#include <QSettings>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTableView>
#include <QTemporaryDir>
#include <QTest>
#include <QTextBlock>

#include <functional>
#include <memory>

using namespace vail;
using namespace vail::app;
using Tool = OneLineScene::Tool;

static void trigger(MainWindow& window, const QString& text) {
    for (auto* a : window.findChildren<QAction*>()) {
        if (a->text().remove('&') == text) {
            QVERIFY2(a->isEnabled(), qPrintable(text));
            a->trigger();
            return;
        }
    }
    QFAIL(qPrintable("no action " + text));
}
/// Use a menu action whose dialog is filled in by f and then accepted.
template <class Dialog, class F>
void fill_in(MainWindow& window, const QString& text, F f) {
    bool seen = false;
    QTimer::singleShot(0, &window, [&] {
        auto* dialog = qobject_cast<Dialog*>(QApplication::activeModalWidget());
        if (!dialog) return;
        seen = true;
        f(*dialog);
        dialog->accept();
        if (dialog->isVisible()) dialog->reject();
    });
    trigger(window, text);
    QVERIFY(seen);
}
static void take_out(CaseDialog& dialog, const char* name, Ref ref) {
    dialog.findChildren<QLineEdit*>().first()->setText(name);
    dialog.findChild<ConditionsTable*>()->cell(ref, ConditionsTable::kService)->setCheckState(Qt::Unchecked);
}
/// The same, for a dialog that `open` brings up.
template <class Dialog, class F, class Open>
void fill_in_dialog(MainWindow& window, F f, Open open) {
    bool seen = false;
    QTimer::singleShot(0, &window, [&] {
        auto* dialog = qobject_cast<Dialog*>(QApplication::activeModalWidget());
        if (!dialog) return;
        seen = true;
        f(*dialog);
        dialog->accept();
        if (dialog->isVisible()) dialog->reject();
    });
    open();
    QVERIFY(seen);
}

/// A window with the sample's relays and its coordination pairs.
using What = PairCasesPanel::Row::What;
struct Pairs {
    MainWindow window;
    OneLineScene* scene{window.findChild<OneLineScene*>()};
    FaultPanel* fault{window.findChild<FaultPanel*>()};
    CoordinationPanel* curves{window.coordination_window().findChild<CoordinationPanel*>()};
    RelaysPanel* relays{window.findChild<RelaysPanel*>()};
    PairCasesPanel* panel{window.coordination_window().findChild<PairCasesPanel*>()};

    Pairs() { window.load_sample({benchmarks::create_aspen_benchmark_6bus(), benchmarks::create_aspen_benchmark_relays(), {}}); }
    const Study& study() { return window.document().study(); }
    const study::Cases& cases() { return study().cases; }
    QPushButton* button(const QString& text) {
        for (auto* b : panel->findChildren<QPushButton*>()) {
            if (b->text() == text) return b;
        }
        throw std::runtime_error("no such button");
    }
};

static QString result_of(MainWindow& window, int row) {
    auto* table = window.flow_window().findChild<StudyResultsPanel*>()->findChild<QTableWidget*>();
    auto* item = table->item(row, table->columnCount() - 1);
    return item ? item->text() : QString();
}

/// A window that runs scripts and waits for them.
struct Scripts {
    MainWindow window;
    ScriptHost::Status status{ScriptHost::Status::Died};
    ScriptHost* host{window.findChild<ScriptHost*>()};

    Scripts() { window.load_sample({benchmarks::create_aspen_benchmark_6bus(), {}, {}}); }

    /// False if there is no Python, or the module was not built.
    static bool python() {
        return !ScriptHost::python().isEmpty() && QFile::exists(QDir(QCoreApplication::applicationDirPath()).filePath("python/vail/_host.py"));
    }
    void run(const QString& code, int stop_after = 0) {
        auto* panel = window.findChild<ScriptsPanel*>();
        if (!panel->current()) panel->new_script();
        panel->current()->editor()->setPlainText(code);
        window.findChild<OutputPanel*>()->clear();
        wait([this] {
            for (QAction* a : window.findChildren<QAction*>()) {
                if (a->text() == "&Run Script") a->trigger();
            }
        }, stop_after);
    }
    void console(const QString& code) {
        wait([&] { emit window.findChild<OutputPanel*>()->entered(code); }, 0);
    }
    QString output() { return window.findChild<OutputPanel*>()->text(); }

private:
    template <typename Start>
    void wait(Start start, int stop_after) {
        bool done = false;
        const auto connection = QObject::connect(host, &ScriptHost::finished, &window, [&](ScriptHost::Status s, int) {
            status = s;
            done = true;
        });
        if (stop_after > 0) QTimer::singleShot(stop_after, host, &ScriptHost::stop);
        start();
        const bool in_time = QTest::qWaitFor([&done] { return done; }, 30000);
        QObject::disconnect(connection);
        QVERIFY2(in_time, qPrintable("The script did not end: " + output()));
    }
};

/// A window with the sample's relays, the coordination panel open and a fault on the first line.
struct Coordination {
    MainWindow window;
    CoordinationPanel* panel{window.coordination_window().findChild<CoordinationPanel*>()};
    RelaysPanel* relays{window.findChild<RelaysPanel*>()};
    CurvePlot* plot{window.coordination_window().findChild<CurvePlot*>()};
    OneLineScene* scene{window.findChild<OneLineScene*>()};
    const RelayRef phase{1, RelayRef::Part::Overcurrent, "67P"};

    Coordination() {
        window.load_sample({benchmarks::create_aspen_benchmark_6bus(), benchmarks::create_aspen_benchmark_relays(), {}});
        window.resize(1600, 1000);
        window.show();
        trigger("Relay C&oordination");
        (void)QTest::qWaitFor([this] { return plot->width() > 300; }, 3000);
        emit scene->fault_requested({Kind::Line, 1}, 50.0);
    }
    void trigger(const QString& text) {
        for (QAction* a : window.findChildren<QAction*>()) {
            if (a->text() == text) a->trigger();
        }
        QCoreApplication::processEvents();
    }
    Document& doc() { return window.document(); }
    const protection::OvercurrentElement& element() { return doc().study().relay_groups[0].oc_elements[0]; }
    const Curve& curve() {
        for (const Curve& c : plot->curves()) {
            if (c.ref == phase) return c;
        }
        throw std::runtime_error("curve not shown");
    }
    void mouse(QEvent::Type type, QPointF at, Qt::MouseButton button, Qt::MouseButtons buttons) {
        QMouseEvent e(type, at, plot->mapToGlobal(at), button, buttons, Qt::NoModifier);
        QCoreApplication::sendEvent(plot, &e);
    }
    void drag(QPointF from, QPointF to, bool release = true) {
        mouse(QEvent::MouseButtonPress, from, Qt::LeftButton, Qt::LeftButton);
        mouse(QEvent::MouseMove, 0.5 * (from + to), Qt::NoButton, Qt::LeftButton);
        mouse(QEvent::MouseMove, to, Qt::NoButton, Qt::LeftButton);
        if (release) mouse(QEvent::MouseButtonRelease, to, Qt::LeftButton, Qt::NoButton);
    }
    template <class T>
    T* field(const QString& name) {
        for (T* w : relays->findChildren<T*>(name)) {
            if (!w->signalsBlocked()) return w; // the others are on their way out
        }
        return nullptr;
    }
    void type(const QString& name, const QString& text) {
        auto* edit = field<QLineEdit>(name);
        QVERIFY2(edit, qPrintable(name));
        edit->setText(text);
        emit edit->editingFinished();
    }
};

class AppTest : public QObject {
    Q_OBJECT

private:
    std::unique_ptr<Document> doc_;
    std::unique_ptr<OneLineScene> scene_;
    std::unique_ptr<OneLineView> view_;
    bool accept_{true};

    QPoint at(Real x, Real y) const { return view_->mapFromScene(x, y); }
    void click(Real x, Real y) {
        QTest::mouseMove(view_->viewport(), at(x, y));
        QTest::mouseClick(view_->viewport(), Qt::LeftButton, {}, at(x, y));
        QCoreApplication::processEvents();
    }
    void drag(QPointF from, QPointF to) {
        QWidget* w = view_->viewport();
        const auto send = [&](QEvent::Type type, QPointF p, Qt::MouseButton button, Qt::MouseButtons buttons) {
            const QPoint local = at(p.x(), p.y());
            QMouseEvent e(type, local, w->mapToGlobal(local), button, buttons, Qt::NoModifier);
            QCoreApplication::sendEvent(w, &e);
        };
        send(QEvent::MouseButtonPress, from, Qt::LeftButton, Qt::LeftButton);
        send(QEvent::MouseMove, 0.5 * (from + to), Qt::NoButton, Qt::LeftButton);
        send(QEvent::MouseMove, to, Qt::NoButton, Qt::LeftButton);
        send(QEvent::MouseButtonRelease, to, Qt::LeftButton, Qt::NoButton);
        QCoreApplication::processEvents();
    }
    const NetworkModel& net() const { return doc_->network(); }
    std::string saved() const { return io::JsonModelIO::to_json_string(net(), doc_->study().relay_groups); }

    /// Two 138 kV buses, one above the other, joined by a line.
    void draw_two_buses() {
        scene_->set_tool(Tool::Bus);
        click(0, 0);
        click(0, 200);
        scene_->set_tool(Tool::Line);
        click(0, 0);
        click(0, 200);
        scene_->set_tool(Tool::Select);
    }

private slots:
    void initTestCase() {
        QStandardPaths::setTestModeEnabled(true);
        use_own_title_bars();
    }

    void init() {
        accept_ = true;
        doc_ = std::make_unique<Document>();
        scene_ = std::make_unique<OneLineScene>(*doc_, [this](Study&, Ref&, bool) { return accept_; });
        view_ = std::make_unique<OneLineView>(scene_.get());
        view_->resize(1000, 800);
        view_->show();
        view_->centerOn(0, 100);
        QVERIFY(QTest::qWaitForWindowExposed(view_.get()));
    }
    void cleanup() {
        view_.reset();
        scene_.reset();
        doc_.reset();
    }

    void draws_a_network() {
        draw_two_buses();
        QCOMPARE(net().buses().size(), 2u);
        QCOMPARE(net().buses()[0].type, BusType::Slack);
        QCOMPARE(net().buses()[1].type, BusType::PQ);
        QCOMPARE(net().buses()[1].pos_y, 200.0);
        QCOMPARE(net().lines().size(), 1u);
        QCOMPARE(net().lines()[0].bus_from, 1);
        QCOMPARE(net().lines()[0].bus_to, 2);

        scene_->set_tool(Tool::Generator);
        click(30, -3);
        scene_->set_tool(Tool::Load);
        click(-40, 203);
        scene_->set_tool(Tool::Shunt);
        click(40, 203);
        scene_->set_tool(Tool::Inverter);
        click(0, 197);
        QCOMPARE(net().generators().size(), 1u);
        QCOMPARE(net().generators()[0].graphic.side, -1);
        QCOMPARE(net().loads()[0].bus_id, 2);
        QCOMPARE(net().loads()[0].graphic.side, 1);
        QCOMPARE(net().shunts()[0].graphic.offset, 40.0);
        QCOMPARE(net().ibrs().size(), 1u);
        QCOMPARE(net().buses()[1].type, BusType::PV); // the inverter regulates it

        // Everything can be undone back to an empty diagram, and redone.
        const std::string full = saved();
        while (doc_->undo_stack().canUndo()) doc_->undo_stack().undo();
        QVERIFY(net().buses().empty());
        while (doc_->undo_stack().canRedo()) doc_->undo_stack().redo();
        QCOMPARE(saved(), full);
    }

    void cancelling_a_dialog_adds_nothing() {
        accept_ = false;
        scene_->set_tool(Tool::Bus);
        click(0, 0);
        QVERIFY(net().buses().empty());
        QVERIFY(!doc_->modified());
    }

    void lines_need_matching_voltages() {
        draw_two_buses();
        Study s = doc_->study();
        edit::remove(s, {{Kind::Line, 1}});
        s.network.buses_mut()[1].base_kv = 69.0;
        doc_->commit("setup", s);
        QSignalSpy hints(scene_.get(), &OneLineScene::hint);
        scene_->set_tool(Tool::Line);
        click(0, 0);
        click(0, 200);
        QVERIFY(net().lines().empty());
        QVERIFY(hints.last().first().toString().contains("69"));
        scene_->set_tool(Tool::Transformer2W);
        click(0, 0);
        click(0, 200);
        QCOMPARE(net().transformers_2w().size(), 1u);
    }

    void three_winding_transformer() {
        scene_->set_tool(Tool::Bus);
        click(-200, 0);
        click(200, 0);
        click(0, 300);
        scene_->set_tool(Tool::Transformer3W);
        click(-200, 0);
        click(200, 0);
        click(0, 300);
        QCOMPARE(net().transformers_3w().size(), 1u);
        QCOMPARE(net().transformers_3w()[0].bus_tertiary, 3);
        QVERIFY(scene_->item({Kind::Transformer3W, 1}));
    }

    void line_with_hand_placed_bends() {
        scene_->set_tool(Tool::Bus);
        click(0, 0);
        click(200, 200);
        scene_->set_tool(Tool::Line);
        click(0, 0);
        click(0, 120);
        click(200, 120);
        click(200, 200);
        QCOMPARE(net().lines().size(), 1u);
        const std::vector<DiagramPoint> expected{{0, 120}, {200, 120}};
        QVERIFY(net().lines()[0].graphic.bends == expected);
    }

    void dragging_a_bus_is_one_undo_step() {
        draw_two_buses();
        const int steps = doc_->undo_stack().count();
        const std::string before = saved();
        drag({-30, 0}, {70, -50});
        QCOMPARE(net().buses()[0].pos_x, 100.0);
        QCOMPARE(net().buses()[0].pos_y, -50.0);
        QCOMPARE(doc_->undo_stack().count(), steps + 1);
        doc_->undo_stack().undo();
        QCOMPARE(saved(), before);
    }

    void dragging_a_run_reroutes_the_line() {
        scene_->set_tool(Tool::Bus);
        click(0, 0);
        click(200, 200);
        scene_->set_tool(Tool::Line);
        click(0, 0);
        click(200, 200);
        scene_->set_tool(Tool::Select);
        drag({100, 100}, {100, 60}); // the level run halfway between the buses
        const std::vector<DiagramPoint> expected{{0, 60}, {200, 60}};
        QVERIFY(net().lines()[0].graphic.bends == expected);

        // Moving one end keeps the runs square.
        scene_->clearSelection();
        drag({160, 200}, {260, 200});
        QCOMPARE(net().buses()[1].pos_x, 300.0);
        const std::vector<DiagramPoint> followed{{0, 60}, {300, 60}};
        QVERIFY(net().lines()[0].graphic.bends == followed);
    }

    void moving_both_ends_carries_the_bends() {
        scene_->set_tool(Tool::Bus);
        click(0, 0);
        click(200, 200);
        scene_->set_tool(Tool::Line);
        click(0, 0);
        click(0, 120);
        click(200, 200);
        scene_->set_tool(Tool::Select);
        const auto bends = net().lines()[0].graphic.bends;
        QVERIFY(!bends.empty());
        scene_->select({{Kind::Bus, 1}, {Kind::Bus, 2}});
        drag({-30, 0}, {-10, 40});
        QCOMPARE(net().buses()[1].pos_y, 240.0);
        for (std::size_t i = 0; i < bends.size(); ++i) {
            QCOMPARE(net().lines()[0].graphic.bends[i].x, bends[i].x + 20.0);
            QCOMPARE(net().lines()[0].graphic.bends[i].y, bends[i].y + 40.0);
        }
    }

    void a_grounding_bank_is_drawn_and_grounds_the_bus() {
        draw_two_buses();
        scene_->set_tool(Tool::GroundingBank);
        click(40, 203);
        QCOMPARE(net().grounding_banks().size(), 1u);
        QCOMPARE(net().grounding_banks()[0].bus_id, 2);
        QCOMPARE(net().grounding_banks()[0].graphic.offset, 40.0);
        QCOMPARE(equipment_name(net(), {Kind::GroundingBank, 1}), QString("ZZ1"));
        edit::Study s = doc_->study();
        Ref bank{Kind::GroundingBank, 1};
        EquipmentDialog dialog(s, bank, true);
        dialog.accept();
        QVERIFY(dialog.result() != static_cast<int>(QDialog::Accepted)); // ground faults need its X0
        field(dialog, "Bank", 1)->setText("10");
        dialog.accept();
        QCOMPARE(dialog.result(), static_cast<int>(QDialog::Accepted));
        const Real kv = net().bus_by_id(2).base_kv;
        QCOMPARE(s.network.grounding_banks()[0].x0_pu, 10.0 * net().base_mva() / (kv * kv));
        // A relay in its neutral has a mark there, and goes away with it.
        auto with_relay = s;
        with_relay.relay_groups.push_back(*edit::blank_relay(with_relay.network, {Kind::GroundingBank, 1}, End::FirstNeutral));
        doc_->commit("relay", with_relay, Document::Change::Network);
        QVERIFY(scene_->mark({{Kind::GroundingBank, 1}, End::FirstNeutral}));
        edit::remove(with_relay, {{Kind::GroundingBank, 1}});
        QVERIFY(with_relay.relay_groups.empty());
        doc_->commit("gone", with_relay, Document::Change::Network);
        QVERIFY(!scene_->mark({{Kind::GroundingBank, 1}, End::FirstNeutral}));
    }

    void r_turns_what_is_about_to_be_placed() {
        scene_->set_tool(Tool::Bus);
        QVERIFY(scene_->can_rotate());
        scene_->rotate();
        click(0, 0);
        QVERIFY(net().buses()[0].bar_vertical);
        click(200, 0); // the next one too, until R is pressed again
        QVERIFY(net().buses()[1].bar_vertical);
        scene_->rotate();
        click(0, 200);
        QVERIFY(!net().buses()[2].bar_vertical);

        scene_->set_tool(Tool::Load); // starts unturned
        click(0, 203);
        QCOMPARE(net().loads()[0].graphic.side, 1);
        scene_->rotate();
        click(40, 203);
        QCOMPARE(net().loads()[1].graphic.side, -1);
        scene_->set_tool(Tool::Line);
        QVERIFY(!scene_->can_rotate());

        scene_->set_tool(Tool::Select);
        scene_->select({{Kind::Load, 1}});
        scene_->rotate();
        QCOMPARE(net().loads()[0].graphic.side, -1);
        doc_->undo_stack().undo();
        QCOMPARE(net().loads()[0].graphic.side, 1);
    }

    void sliding_equipment_and_resizing_a_bus() {
        draw_two_buses();
        scene_->set_tool(Tool::Load);
        click(40, 203);
        scene_->set_tool(Tool::Select);
        drag({40, 227}, {-40, 170});
        QCOMPARE(net().loads()[0].graphic.offset, -40.0);
        QCOMPARE(net().loads()[0].graphic.side, -1);

        scene_->select({{Kind::Bus, 2}});
        drag({50, 200}, {150, 200});
        QCOMPARE(net().bus_by_id(2).bar_length, 300.0);
        // It cannot shrink past what is connected to it.
        drag({150, 200}, {5, 200});
        QCOMPARE(net().bus_by_id(2).bar_length, 80.0);
    }

    void escape_abandons_a_drag() {
        draw_two_buses();
        const std::string before = saved();
        QWidget* w = view_->viewport();
        QTest::mousePress(w, Qt::LeftButton, {}, at(-30, 0));
        QMouseEvent move(QEvent::MouseMove, at(100, 50), w->mapToGlobal(at(100, 50)), Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
        QCoreApplication::sendEvent(w, &move);
        QTest::keyClick(view_.get(), Qt::Key_Escape);
        QTest::mouseRelease(w, Qt::LeftButton, {}, at(100, 50));
        QCOMPARE(saved(), before);
    }

    void delete_copy_and_paste() {
        draw_two_buses();
        scene_->select({{Kind::Bus, 1}, {Kind::Bus, 2}});
        scene_->copy_selected();
        scene_->paste();
        scene_->paste();
        QCOMPARE(net().buses().size(), 6u);
        QCOMPARE(net().lines().size(), 3u);
        QVERIFY(net().buses()[2].pos_x != net().buses()[4].pos_x);
        QCOMPARE(scene_->selected().size(), 3u); // the newest copy
        scene_->delete_selected();
        QCOMPARE(net().buses().size(), 4u);
        scene_->select({{Kind::Bus, 1}});
        scene_->delete_selected();
        QCOMPARE(net().lines().size(), 1u);
    }

    void every_sample_item_draws_and_survives_rotation() {
        doc_->reset({benchmarks::create_aspen_benchmark_6bus(), benchmarks::create_aspen_benchmark_relays(), {}});
        view_->zoom_to_fit();
        QVERIFY(!view_->grab().isNull());
        std::vector<Ref> buses;
        for (const auto& b : net().buses()) buses.push_back({Kind::Bus, b.id});
        scene_->select(buses);
        scene_->rotate();
        QVERIFY(!net().buses()[0].bar_vertical);
        QVERIFY(!view_->grab().isNull());
    }

    void closing_with_a_selection() {
        auto window = std::make_unique<MainWindow>();
        window->load_sample({benchmarks::create_aspen_benchmark_6bus(), {}, {}});
        auto* scene = window->findChild<OneLineScene*>();
        QVERIFY(scene);
        scene->select({{Kind::Line, 1}, {Kind::Bus, 2}});
        QCOMPARE(scene->selected().size(), std::size_t{2});
        window.reset(); // must not react to items being deselected on the way out
    }

    void pulling_a_handle_opens_a_second_view() {
        SplitView split(scene_.get());
        split.resize(900, 700);
        split.show();
        QVERIFY(QTest::qWaitForWindowExposed(&split));
        for (const char* name : {"pull_side", "pull_down"}) {
            const bool side = std::string(name) == "pull_side";
            auto* handle = split.findChild<QWidget*>(name);
            QVERIFY(handle && handle->isVisible());
            const auto pull_to = [&](QPoint in_split) {
                const QPoint from = handle->rect().center();
                QTest::mousePress(handle, Qt::LeftButton, {}, from);
                for (const QPoint to : {split.rect().center() / 2, in_split}) {
                    const QPoint local = handle->mapFrom(&split, to);
                    QMouseEvent move(QEvent::MouseMove, local, handle->mapToGlobal(local), Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
                    QCoreApplication::sendEvent(handle, &move);
                }
                QTest::mouseRelease(handle, Qt::LeftButton, {}, handle->mapFrom(&split, in_split));
                QCoreApplication::processEvents();
            };
            pull_to({450, 350});
            QCOMPARE(split.views().size(), std::size_t{2});
            QVERIFY(side ? std::abs(split.views()[0]->width() - 450) < 20 : std::abs(split.views()[0]->height() - 350) < 20);
            QVERIFY(!handle->isVisible());

            // A tool chosen before or after the split works in both views, and each view keeps its own zoom.
            scene_->set_tool(Tool::Bus);
            QCOMPARE(split.views()[1]->dragMode(), QGraphicsView::NoDrag);
            scene_->set_tool(Tool::Select);
            split.views()[1]->zoom_by(2.0);
            QVERIFY(split.views()[0]->transform() != split.views()[1]->transform());
            QTest::mouseClick(split.views()[1]->viewport(), Qt::LeftButton);
            QCOMPARE(split.active(), split.views()[1]);
            const Real zoom = split.active()->transform().m11();
            split.unsplit();
            QCoreApplication::processEvents();
            QCOMPARE(split.views().size(), std::size_t{1});
            QCOMPARE(split.active()->transform().m11(), zoom); // what the user was working in stays
            QVERIFY(handle->isVisible());

            pull_to(side ? QPoint(10, 350) : QPoint(450, 10)); // let go at the edge: nothing opens
            QCOMPARE(split.views().size(), std::size_t{1});
        }
    }

    void fault_tool_reports_where_it_was_used() {
        draw_two_buses();
        QSignalSpy faults(scene_.get(), &OneLineScene::fault_requested);
        scene_->set_tool(Tool::Fault);
        click(-30, 2);
        QCOMPARE(faults.last()[0].value<Ref>(), (Ref{Kind::Bus, 1}));
        click(0, 50);
        QCOMPARE(faults.last()[0].value<Ref>(), (Ref{Kind::Line, 1}));
        QVERIFY(std::abs(faults.last()[1].toDouble() - 25.0) < 1.0);
        click(300, 100);
        QCOMPARE(faults.count(), 2);
    }

    void faults_follow_the_panel_and_the_model() {
        MainWindow window;
        window.load_sample({benchmarks::create_aspen_benchmark_6bus(), {}, {}});
        auto* scene = window.findChild<OneLineScene*>();
        auto* panel = window.findChild<FaultPanel*>();
        emit scene->fault_requested({Kind::Line, 1}, 30.0);
        QVERIFY(scene->fault());
        QCOMPARE(scene->fault()->spec.line_location_pct, 30.0);
        const Real bolted = scene->fault()->max_phase_fault_amps;
        for (auto* box : panel->findChildren<QDoubleSpinBox*>()) {
            if (box->suffix().contains(QChar(0x03a9))) { box->setValue(20.0); break; }
        }
        QVERIFY(scene->fault()->max_phase_fault_amps < bolted);

        // At either end, moving the fault along the line approaches the fault on that bus.
        panel->set_bolted(shortcircuit::FaultType::LG_A);
        emit scene->fault_requested({Kind::Bus, 2}, 0.0);
        const Real at_bus = scene->fault()->max_phase_fault_amps;
        emit scene->fault_requested({Kind::Line, 1}, 0.1);
        QVERIFY(std::abs(scene->fault()->max_phase_fault_amps / at_bus - 1.0) < 0.01);

        // Deleting what is faulted clears the fault, and undo does not bring back a stale one.
        scene->set_tool(Tool::Select);
        scene->select({{Kind::Line, 1}});
        scene->delete_selected();
        QVERIFY(!scene->fault());
        QVERIFY(!panel->has_location());
    }

    void fault_labels_survive_every_quantity_and_type() {
        MainWindow window;
        Study s{benchmarks::create_aspen_benchmark_6bus(), {}, {}};
        Transformer3W x3{};
        x3.bus_primary = 4; x3.bus_secondary = 3; x3.bus_tertiary = 1;
        s.network.add_transformer_3w(x3);
        diagram::place_missing(s.network);
        window.load_sample(std::move(s));
        auto* scene = window.findChild<OneLineScene*>();
        auto* panel = window.findChild<FaultPanel*>();
        for (int type = 0; type <= static_cast<int>(shortcircuit::FaultType::LLG_AB); ++type) {
            panel->set_bolted(static_cast<shortcircuit::FaultType>(type));
            emit scene->fault_requested({Kind::Bus, 3}, 0.0);
            QVERIFY(scene->fault());
            if (type != static_cast<int>(shortcircuit::FaultType::LLL)) QCOMPARE(static_cast<int>(scene->fault()->spec.fault_type), type);
            for (int q = 0; q < 6; ++q) scene->set_quantity(static_cast<FaultQuantity>(q));
        }
        QVERIFY(!window.grab().isNull());
    }

    void windows_open_where_they_were() {
        // In a format of its own, so that Qt doesn't move the window down by a frame that it doesn't have.
        const WindowPlace was{{1280, 0, 2560, 1392}, true};
        const auto read = read_place(place_bytes(was));
        QVERIFY(read && read->normal == was.normal && read->maximized);
        QVERIFY(!read_place(QWidget().saveGeometry())); // what earlier versions saved
        QVERIFY(!read_place("place 1 2 0 4 0"));

        // On the screens, it stays where it was, also at the top edge and across two screens.
        const QList<QRect> wide{{0, 0, 5120, 1392}};
        QCOMPARE(fit_on_screens(was.normal, wide), was.normal);
        const QList<QRect> two{{0, 0, 1920, 1040}, {1920, 0, 1920, 1040}};
        QCOMPARE(fit_on_screens({1500, 0, 1000, 800}, two), QRect(1500, 0, 1000, 800));
        // Off them, as after a screen is gone, it comes back to the screen with the most of it.
        QCOMPARE(fit_on_screens({3000, 100, 1200, 700}, {{0, 0, 1920, 1040}}), QRect(720, 100, 1200, 700));
        QCOMPARE(fit_on_screens({1700, -50, 1000, 800}, two), QRect(1920, 0, 1000, 800));
        QCOMPARE(fit_on_screens({100, 100, 3000, 2000}, {{0, 0, 1920, 1040}}), QRect(0, 0, 1920, 1040));
    }

    void windows_have_a_bar_of_their_own() {
#ifndef Q_OS_WIN
        QSKIP("Only on Windows");
#else
        Window window;
        window.setWindowTitle("Study[*] - Vail");
        window.setWindowIcon(QIcon(":/icons/vail.svg"));
        auto* bar = window.title_bar();
        QVERIFY(bar);
        QCOMPARE(window.menuWidget(), static_cast<QWidget*>(bar));
        auto* menu = window.menus()->addMenu("&File");
        menu->addAction("Open");
        window.resize(700, 400);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        QCOMPARE(bar->width(), window.width());

        // The icon has the menu of the window, the menus are controls, and the rest moves the window.
        QCOMPARE(bar->part_at({19, 17}), TitleBar::Part::Icon);
        QCOMPARE(bar->part_at(window.menus()->geometry().topLeft() + window.menus()->actionGeometry(menu->menuAction()).center()), TitleBar::Part::Control);
        QCOMPARE(bar->part_at({500, 17}), TitleBar::Part::Empty);
        QCOMPARE(bar->part_at({690, 17}), TitleBar::Part::Control);

        const QSize size = window.size();
        bar->maximize_button()->click();
        QTRY_VERIFY(window.isMaximized());
        QCOMPARE(bar->maximize_button()->accessibleName(), QString("Restore"));
        const QByteArray place = window.save_place();
        bar->maximize_button()->click();
        QTRY_VERIFY(!window.isMaximized());
        QTRY_COMPARE(window.size(), size);

        // A window that was maximized opens maximized, and goes back to the size from before that.
        Window again;
        again.restore_place(place);
        again.show();
        QTRY_VERIFY(again.isMaximized());
        again.set_maximized(false);
        QTRY_COMPARE(again.size(), size);
        if (qEnvironmentVariableIsSet("VAIL_SHOTS")) again.grab().save(qEnvironmentVariable("VAIL_SHOTS") + "/bar.png");

        for (auto* button : bar->findChildren<CaptionButton*>()) {
            if (button->accessibleName() == "Close") button->click();
        }
        QVERIFY(!window.isVisible());
#endif
    }

    void dialogs_have_a_bar_of_their_own() {
#ifndef Q_OS_WIN
        QSKIP("Only on Windows");
#else
        // Also one that Qt makes.
        QDialog plain;
        plain.setWindowTitle("Plain");
        auto* field = new QLineEdit;
        (new QVBoxLayout(&plain))->addWidget(field);
        plain.resize(300, 200);
        QMessageBox box(QMessageBox::Question, "Unsaved Changes", "Save your changes to this study first?", QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel);
        for (QDialog* d : {&plain, static_cast<QDialog*>(&box)}) {
            for (int twice = 0; twice < 2; ++twice) {
                d->show();
                QVERIFY(QTest::qWaitForWindowExposed(d));
                const auto bars = d->findChildren<TitleBar*>();
                QCOMPARE(bars.size(), 1);
                QCOMPARE(bars[0]->geometry(), QRect(0, 0, d->width(), bars[0]->height()));
                QVERIFY(!bars[0]->maximize_button() && bars[0]->part_at({150, 17}) == TitleBar::Part::Empty);
                for (QWidget* child : d->findChildren<QWidget*>(Qt::FindDirectChildrenOnly)) {
                    if (child != bars[0] && child->isVisible()) QVERIFY(child->y() >= bars[0]->height());
                }
                if (qEnvironmentVariableIsSet("VAIL_SHOTS")) d->grab().save(qEnvironmentVariable("VAIL_SHOTS") + (d == &box ? "/box.png" : "/plain.png"));
                if (d == &plain) QCOMPARE(d->height(), 200 + bars[0]->height());
                bars[0]->findChild<CaptionButton*>()->click();
                QVERIFY(!d->isVisible());
            }
        }
        QCOMPARE(plain.result(), static_cast<int>(QDialog::Rejected));
#endif
    }

    void conductors_of_a_line_can_open() {
        MainWindow window;
        window.load_sample({benchmarks::create_aspen_benchmark_6bus(), benchmarks::create_aspen_benchmark_relays(), {}});
        window.resize(1500, 950);
        auto* scene = window.findChild<OneLineScene*>();
        auto* panel = window.findChild<FaultPanel*>();
        auto* types = panel->findChild<QComboBox*>("fault_type");
        const auto choose = [types](int i) {
            types->setCurrentIndex(i);
            emit types->activated(i);
        };
        const auto shot = [&](const QString& name) {
            if (!qEnvironmentVariableIsSet("VAIL_SHOTS")) return;
            window.show();
            QApplication::processEvents();
            window.grab().save(qEnvironmentVariable("VAIL_SHOTS") + "/" + name);
        };
        shot("panel_empty.png");
        emit scene->fault_requested({Kind::Line, 1}, 30.0);
        shot("panel_fault.png");
        choose(4);
        QVERIFY(scene->fault());
        QVERIFY(scene->fault()->spec.fault_type == shortcircuit::FaultType::Open1Phase_A);
        QVERIFY(std::abs(scene->fault()->i_fault_abc_pu.a) < 1e-9 && std::abs(scene->fault()->i_fault_abc_pu.b) > 0.1);
        const auto fault = panel->fault();
        QVERIFY(fault.from_power_flow && fault.where == shortcircuit::FaultLocationKind::SeriesLine && fault.percent == 30.0 && fault.r_ohm == 0.0);
        shot("panel_open.png");
        for (int q = 0; q < 6; ++q) scene->set_quantity(static_cast<FaultQuantity>(q));
        choose(5);
        QVERIFY(scene->fault()->spec.fault_type == shortcircuit::FaultType::Open2Phase_BC);
        QVERIFY(std::abs(scene->fault()->i_fault_abc_pu.b) < 1e-9);

        // A saved case comes back as it was.
        panel->load(window.document().network(), fault);
        QVERIFY(panel->fault() == fault);

        // A short circuit starts where it did before, and a bus has no conductors to open.
        choose(2);
        QVERIFY(!panel->fault().from_power_flow && panel->fault().where == shortcircuit::FaultLocationKind::SlidingLine);
        choose(4);
        emit scene->fault_requested({Kind::Bus, 3}, 0.0);
        QVERIFY(scene->fault() && scene->fault()->spec.fault_type == shortcircuit::FaultType::LLLG);
        QVERIFY(!panel->fault().from_power_flow);
        QVERIFY(!(types->model()->flags(types->model()->index(4, 0)) & Qt::ItemIsEnabled));
    }

    static Study study_with_cases() {
        Study s{benchmarks::create_aspen_benchmark_6bus(), {}, {}};
        study::PowerFlowCase peak;
        peak.id = 1;
        peak.name = "Peak";
        peak.load_scale = 1.1;
        peak.outages = {{Kind::Line, 2}};
        s.cases.power_flow.push_back(peak);
        study::FaultCase mid;
        mid.id = 1;
        mid.name = "Mid-line";
        mid.where = shortcircuit::FaultLocationKind::SlidingLine;
        mid.line_id = 1;
        mid.percent = 100.0 / 3.0; // finer than the panel shows
        mid.type = shortcircuit::FaultType::LG_B;
        mid.r_ohm = 1.23456;
        mid.outages = {{Kind::Line, 2}};
        s.cases.fault.push_back(mid);
        return s;
    }

    void cases_run_from_the_list() {
        MainWindow window;
        window.load_sample(study_with_cases());
        auto* scene = window.findChild<OneLineScene*>();
        auto* panel = window.findChild<FaultPanel*>();
        auto* list = window.findChild<CaseList*>();
        const Study& s = window.document().study();

        emit list->run_requested({CaseRef::Type::PowerFlow, 1});
        QVERIFY(scene->results());
        QCOMPARE(scene->results()->total_loss_mw, study::run(s.network, s.cases.power_flow[0]).result->total_loss_mw);

        emit list->run_requested({CaseRef::Type::Fault, 1});
        QVERIFY(scene->fault() && !scene->results());
        QCOMPARE(scene->fault()->max_phase_fault_amps, study::run(s.network, s.cases.fault[0]).result->max_phase_fault_amps);
        QVERIFY(!panel->case_changed()); // showing a case rounds nothing

        // Changing the panel leaves the saved case alone until it is stored.
        const auto before = s.cases.fault[0];
        for (auto* box : panel->findChildren<QDoubleSpinBox*>()) {
            if (box->suffix().contains(QChar(0x03a9))) { box->setValue(20.0); break; }
        }
        QVERIFY(panel->case_changed());
        QVERIFY(window.document().study().cases.fault[0] == before);
        emit panel->save_requested();
        QCOMPARE(window.document().study().cases.fault[0].r_ohm, 20.0);
        QVERIFY(!panel->case_changed());
        window.document().undo_stack().undo();
        QCOMPARE(panel->fault().r_ohm, 1.23456); // and the fault on screen follows
        QCOMPARE(scene->fault()->max_phase_fault_amps, study::run(s.network, before).result->max_phase_fault_amps);

        // A fault placed by hand starts without the outages of the case shown before it.
        emit scene->fault_requested({Kind::Bus, 2}, 0.0);
        QCOMPARE(panel->fault().id, 0);
        QVERIFY(panel->fault().outages.empty());
    }

    void cases_follow_the_study() {
        MainWindow window;
        window.load_sample(study_with_cases());
        auto* scene = window.findChild<OneLineScene*>();
        auto* panel = window.findChild<FaultPanel*>();
        auto* list = window.findChild<CaseList*>();
        emit list->run_requested({CaseRef::Type::Fault, 1});

        emit list->duplicate_requested({CaseRef::Type::Fault, 1});
        QCOMPARE(window.document().study().cases.fault.back().name, std::string("Mid-line copy"));
        QCOMPARE(list->selected()->id, 2);
        QVERIFY(scene->fault()); // results survive changes to other cases

        scene->select({{Kind::Line, 2}});
        scene->delete_selected();
        QVERIFY(window.document().study().cases.fault[0].outages.empty());
        QVERIFY(panel->fault().outages.empty() && !panel->case_changed());
        scene->select({{Kind::Line, 1}});
        scene->delete_selected();
        QVERIFY(window.document().study().cases.fault.empty() && !scene->fault());
        window.document().undo_stack().undo();
        QCOMPARE(window.document().study().cases.fault.size(), std::size_t{2});

        emit list->run_requested({CaseRef::Type::PowerFlow, 1});
        QVERIFY(scene->results());
        emit list->delete_requested({CaseRef::Type::PowerFlow, 1});
        QVERIFY(window.document().study().cases.power_flow.empty() && !scene->results());
    }

    void delete_key_in_the_case_list_spares_the_diagram() {
        MainWindow window;
        window.load_sample(study_with_cases());
        window.show();
        window.findChild<OneLineScene*>()->select({{Kind::Line, 1}});
        auto* list = window.findChild<CaseList*>();
        list->select({CaseRef::Type::PowerFlow, 1});
        auto* tree = list->findChild<QTreeWidget*>();
        tree->setFocus();
        QTest::keyClick(tree, Qt::Key_Delete);
        QVERIFY(window.document().study().cases.power_flow.empty());
        QCOMPARE(window.document().network().lines().size(), study_with_cases().network.lines().size());
    }

    void case_dialog() {
        const Study s = study_with_cases();
        auto flow = s.cases.power_flow[0];
        auto fault = s.cases.fault[0];
        CaseDialog(s, flow).accept();
        CaseDialog(s, fault).accept();
        QVERIFY(flow == s.cases.power_flow[0] && fault == s.cases.fault[0]); // accepting an untouched dialog changes nothing

        CaseDialog dialog(s, flow);
        dialog.findChildren<QLineEdit*>().first()->setText("Light");
        auto* table = dialog.findChild<ConditionsTable*>();
        QCOMPARE(table->cell({Kind::Line, 2}, ConditionsTable::kService)->checkState(), Qt::Unchecked);
        QCOMPARE(table->cell({Kind::Line, 2}, ConditionsTable::kService)->row(), 0); // what is changed comes first
        table->cell({Kind::Line, 2}, ConditionsTable::kService)->setCheckState(Qt::Checked);
        table->cell({Kind::Line, 1}, ConditionsTable::kService)->setCheckState(Qt::Unchecked);
        const Ref load{Kind::Load, s.network.loads().front().id};
        const int mw = ConditionsTable::column_of(study::Setting::What::Mw);
        const QString base = table->cell(load, mw)->text();
        QVERIFY(!table->cell({Kind::Line, 1}, mw)); // a line has no MW to set
        table->cell(load, mw)->setText("nonsense");
        QCOMPARE(table->cell(load, mw)->text(), base);
        table->cell(load, mw)->setText("12.5");
        const int mvar = ConditionsTable::column_of(study::Setting::What::Mvar);
        table->cell(load, mvar)->setText("3");
        table->cell(load, mvar)->setText(""); // back to the base model
        dialog.accept();
        QCOMPARE(dialog.result(), static_cast<int>(QDialog::Accepted));
        QCOMPARE(flow.name, std::string("Light"));
        QCOMPARE(flow.outages, (std::vector<Ref>{{Kind::Line, 1}}));
        QVERIFY(flow.settings == (std::vector<study::Setting>{{load, study::Setting::What::Mw, 12.5}}));

        // A name already in use is refused.
        Study two = s;
        flow.id = 2;
        flow.name = "Peak";
        CaseDialog refused(two, flow);
        refused.accept();
        QVERIFY(refused.result() != static_cast<int>(QDialog::Accepted));
    }

    /// The whole flow: pairs, a trip matrix, worst cases, ruling out, a study of terminals, and a case of one's own.
    void coordination_study() {
        Pairs w;
        // Every pair of the selected relay is listed with its result.
        w.relays->select({1, RelayRef::Part::Relay, {}});
        auto* list = w.window.findChild<QTableWidget*>("pairs");
        const auto all = study::pairs_of(w.study());
        QCOMPARE(list->rowCount(), static_cast<int>(std::count_if(all.begin(), all.end(), [](const auto& p) { return p.settings.primary_id == 1 || p.settings.backup_id == 1; })));
        QVERIFY(list->rowCount() > 1);
        QTRY_VERIFY(!list->item(0, 1)->text().isEmpty() && list->item(0, 1)->text() != "...");

        // Before a search there is no result. Opening one shows the curves of both.
        QCOMPARE(list->item(0, 1)->text(), QString("not searched"));
        list->selectRow(0);
        const auto key = *w.relays->selected_pair();
        emit w.relays->pair_chosen(key);
        QVERIFY(!w.scene->fault());
        for (const Curve& c : w.window.coordination_window().findChild<CurvePlot*>()->curves()) QVERIFY(c.ref.relay == key.primary_id || c.ref.relay == key.backup_id);
        QCOMPARE(w.window.document().undo_stack().count(), 0); // looking changes nothing

        // Turned off, and on again.
        list->item(0, 0)->setCheckState(Qt::Unchecked);
        QVERIFY(!study::pair_of(w.study(), key)->on());
        list->item(0, 0)->setCheckState(Qt::Checked);
        QVERIFY(w.cases().pairs.empty()); // nothing left to remember

        // Find the worst outages of this pair.
        emit w.panel->find_requested({key});
        QTRY_VERIFY_WITH_TIMEOUT(!w.cases().pair_cases.empty(), 20000);
        const auto first = w.cases().pair_cases.front();
        QVERIFY(!first.outages.empty() && !first.custom && !first.accepted);
        std::size_t type = 0;
        while (study::kPairFaults[type] != first.type) ++type;
        w.panel->show_relay(1);
        const PairCasesPanel::Row row{What::Worst, key, first.check, type, 0};
        w.panel->select(row);
        const auto by_hand = study::run(w.study().network, study::as_case(first));
        QCOMPARE(w.scene->fault()->max_phase_fault_amps, by_hand.result->max_phase_fault_amps);
        QVERIFY(study::in_service(w.study().network, first.outages.front())); // the base model is as it was

        // Rule it out: the next one takes its place and is on the diagram.
        QTimer::singleShot(0, &w.window, [] {
            auto* ask = qobject_cast<QInputDialog*>(QApplication::activeModalWidget());
            ask->setTextValue("Never switched alone");
            ask->accept();
        });
        emit w.panel->rule_out_requested(row, first.outages);
        QCOMPARE(w.cases().pairs.front().ruled_out.front().note, std::string("Never switched alone"));
        for (const auto& c : w.cases().pair_cases) QVERIFY(c.outages != first.outages);
        emit w.panel->bring_back_requested(row, first.outages);
        QVERIFY(w.cases().pairs.front().ruled_out.empty());
        QVERIFY(w.cases().pair_cases.front().outages == first.outages || w.cases().pair_cases.size() > 1);

        // Accept, change a relay, and the pair says what is different and that it has to be searched again.
        QTRY_VERIFY(w.button("Accept All")->isEnabled());
        w.button("Accept All")->click();
        for (const auto& c : w.cases().pair_cases) QVERIFY(c.accepted);
        QTRY_VERIFY(!w.button("Accept All")->isEnabled());
        Study slower = w.study();
        for (auto& rg : slower.relay_groups) {
            if (rg.id != key.backup_id) continue;
            for (auto& e : rg.oc_elements) e.time_dial *= 1.5;
            for (auto& z : rg.distance_zones) z.delay_sec += 0.2;
        }
        w.window.document().commit("Slower", slower, Document::Change::Relays);
        QTRY_VERIFY(w.button("Accept All")->isEnabled());
        QTRY_VERIFY(list->item(0, 1)->toolTip().contains("search again"));

        // A study of the first line: both terminals, each with its pairs.
        w.scene->select({{Kind::Line, 1}});
        trigger(w.window, "New Coordination Study");
        QVERIFY(w.scene->picking());
        emit w.scene->picking_finished(true);
        QVERIFY(!w.scene->picking());
        QCOMPARE(w.cases().studies.size(), std::size_t{1});
        QCOMPARE(w.cases().studies[0].terminals.size(), std::size_t{2});
        QCOMPARE(w.cases().contingencies.size(), std::size_t{0});
        QVERIFY(w.window.coordination_window().findChild<QDockWidget*>("pair_cases")->isVisible());
        std::size_t pairs = 0;
        for (const auto& at : study::pairs_in(w.study(), w.cases().studies[0], study::pairs_of(w.study()))) pairs += at.pairs.size();
        QCOMPARE(w.panel->pairs().size(), pairs);

        // A case of the user's own starts from what is on screen, and is changed from the diagram.
        fill_in_dialog<CaseDialog>(w.window, [](CaseDialog& d) { take_out(d, "Two out", {Kind::Line, 2}); }, [&] { emit w.panel->new_case_requested(key, first.check); });
        const auto own = w.cases().pair_cases.back();
        QVERIFY(own.custom && own.accepted && own.name == "Two out" && own.check == first.check);
        QVERIFY(std::find(own.outages.begin(), own.outages.end(), Ref{Kind::Line, 2}) != own.outages.end());
        w.panel->select({What::Custom, key, own.check, 0, own.id});
        QCOMPARE(w.fault->loaded().id, own.id);
        emit w.scene->fault_requested(own.at(), 33.0);
        emit w.fault->save_requested(); // moving the fault starts a new case
        QCOMPARE(w.cases().pair_cases.back().percent, 33.0);
        QVERIFY(w.cases().pair_cases.back().outages == own.outages);

        // Deleting what is open goes back to the base model.
        emit w.panel->delete_requested(w.cases().pair_cases.back().id);
        QVERIFY(!w.scene->fault());
        emit w.scene->fault_requested({Kind::Line, 1}, 20.0);
        study::FaultCase plain;
        static_cast<study::FaultSetup&>(plain) = w.fault->fault();
        QCOMPARE(w.scene->fault()->max_phase_fault_amps, study::run(w.study().network, plain).result->max_phase_fault_amps);

        // A relay takes its pairs along.
        Study fewer = w.study();
        std::erase_if(fewer.relay_groups, [&key](const auto& rg) { return rg.id == key.primary_id; });
        emit w.curves->edited("Delete relay", fewer.relay_groups);
        QVERIFY(w.cases().pair_cases.empty() && w.cases().pairs.empty());
        w.window.document().undo_stack().undo();
        QVERIFY(!w.cases().pair_cases.empty());
    }

    /// Each type of study has a window that can be arranged, put on another monitor and closed by itself.
    void studies_have_their_own_windows() {
        // The other tests run without settings. This one needs some, but not the user's.
        const QTemporaryDir folder;
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, folder.path());
        QCoreApplication::setOrganizationName("VailTest");
        const auto reset = qScopeGuard([] {
            QCoreApplication::setOrganizationName({});
            QSettings::setDefaultFormat(QSettings::NativeFormat);
        });
        Pairs w;
        w.window.show();
        StudyWindow& coordination = w.window.coordination_window();
        StudyWindow& flows = w.window.flow_window();
        QVERIFY(!coordination.isVisible() && !flows.isVisible());
        QAction *open_coordination = nullptr, *open_flows = nullptr, *undo = nullptr;
        for (auto* a : w.window.findChildren<QAction*>()) {
            if (a->shortcut() == QKeySequence("F7")) open_coordination = a;
            if (a->shortcut() == QKeySequence("F8")) open_flows = a;
            if (a->shortcut() == QKeySequence(QKeySequence::Undo)) undo = a;
        }
        QVERIFY(open_coordination && open_flows && undo);
        open_coordination->trigger();
        open_flows->trigger();
        for (StudyWindow* s : {&coordination, &flows}) {
            QVERIFY(s->isVisible() && s->isWindow());
            QVERIFY(!s->parentWidget() && !s->windowHandle()->transientParent()); // or it would stay above the main window
            QVERIFY(s->actions().contains(undo));
            QVERIFY(s->minimumSizeHint().height() <= 520); // half of a common monitor. The width depends on the font.
        }

        coordination.resize(1300, 640);
        coordination.close();
        QVERIFY(!coordination.isVisible() && flows.isVisible() && w.window.isVisible());
        open_coordination->trigger();
        QCOMPARE(coordination.size(), QSize(1300, 640));
        coordination.showMinimized();
        open_coordination->trigger();
        QVERIFY(!coordination.isMinimized());

        flows.setGeometry(60, 50, 620, 410); // fits the small screen of the tests, or Qt makes it fit
        const QRect place = flows.geometry();
        w.window.close();
        QVERIFY(!coordination.isVisible() && !flows.isVisible());
        MainWindow again;
        again.flow_window().present();
        QCOMPARE(again.flow_window().geometry(), place);
    }

    /// How far one relay sees by itself, and how close load comes to it.
    void relay_coverage() {
        Pairs w;
        Study loaded = w.study();
        loaded.network.lines_mut()[0].max_load_mva = 1e5; // far more than anything lets through
        w.window.document().commit("Load", loaded, Document::Change::Network);
        w.panel->show_relay(1);
        const auto& rg = w.study().relay_groups[0];
        const auto elements = study::covering_elements(rg);
        const auto lines = study::covered_lines(w.study(), 1);
        QVERIFY(elements.size() > 1 && lines.size() > 1);
        const auto key = PairCasesPanel::alone(1);
        const PairCasesPanel::Row row{What::Line, key, {elements[0].id, {}}, 0, 0, lines[1].line};
        auto* tree = w.panel->findChild<QTreeWidget*>();
        auto* table = w.panel->findChild<QTableWidget*>();
        w.panel->select(row);
        QCOMPARE(w.panel->selected()->line, row.line);
        QTRY_COMPARE(tree->currentItem()->text(1), QString("not searched"));
        QVERIFY(!w.scene->fault());

        emit w.panel->find_requested({}, {1});
        QTRY_VERIFY_WITH_TIMEOUT(!w.cases().coverage.empty(), 20000);
        QTRY_VERIFY(tree->currentItem()->text(1).endsWith("%"));
        QVERIFY(table->rowCount() > 1 && w.button("Use as Worst") && !w.button("Use as Worst")->isVisibleTo(w.panel));
        // The fault where the reach ends is on the diagram, with those conditions. The study is as it was.
        const auto now = study::evaluate_coverage(w.study(), {1}).front();
        const auto own = std::find_if(now.rows.begin(), now.rows.end(), [&](const auto& r) { return r.line.own && r.element == elements[0].id; });
        w.panel->select({What::Line, key, row.check, 0, 0, lines[0].line});
        QVERIFY(w.scene->fault());
        QCOMPARE(w.window.findChild<FaultPanel*>()->fault().percent, own->worst->fault.percent);
        QCOMPARE(w.window.findChild<FaultPanel*>()->fault().outages, own->worst->outages);

        // An element opens on the line that needs a look the most, and the details say with what out.
        for (const auto& r : now.rows) {
            if (r.high_set || !r.worst || r.worst->outages.empty()) continue;
            w.panel->select({What::Line, key, {r.element, {}}, 0, 0, r.line.line});
            QVERIFY(tree->currentItem()->toolTip(0).contains("ut of service: "));
            QCOMPARE(w.window.findChild<FaultPanel*>()->fault().outages, r.worst->outages);
        }
        w.panel->select({What::Line, key, row.check, 0, 0, lines[0].line});

        // Rule one out and bring it back.
        int at = 0;
        while (at < table->rowCount() && table->item(at, 0)->text() == "Nothing") ++at;
        table->selectRow(at);
        QTimer::singleShot(0, &w.window, [] { qobject_cast<QInputDialog*>(QApplication::activeModalWidget())->accept(); });
        w.button("Rule Out...")->click();
        QCOMPARE(w.cases().coverage[0].ruled_out.size(), std::size_t(1));
        QVERIFY(!study::evaluate_coverage(w.study(), {1}).front().search_again);
        QVERIFY(w.cases().pairs.empty()); // it says nothing about pairs
        w.window.document().undo_stack().undo();
        QVERIFY(w.cases().coverage[0].ruled_out.empty());

        // Load reaches every phase element. Switched off it is gone from the list.
        const auto shows_load = [&] {
            for (QTreeWidgetItemIterator it(tree); *it; ++it) {
                if ((*it)->text(0) == "Maximum load") return (*it)->childCount() > 0 && !(*it)->text(1).isEmpty();
            }
            return false;
        };
        QTRY_VERIFY(shows_load());
        w.panel->select({What::LoadElement, key, {elements[0].id, "load"}});
        QVERIFY(w.window.coordination_window().findChild<ReachPlot*>()->contents().load);
        w.panel->findChild<QCheckBox*>("check_load")->click();
        QTRY_VERIFY(!shows_load());
        QVERIFY(!w.window.coordination_window().findChild<ReachPlot*>()->contents().load);
    }

    void trip_matrix() {
        Pairs w;
        const auto all = study::pairs_of(w.study());
        const auto pair = *std::find_if(all.begin(), all.end(), [](const auto& p) { return p.key().kind == study::PairKind::Time; });
        const auto before = study::matrix_of(w.study(), pair.settings);
        QVERIFY(!before.empty());

        // An untouched dialog changes nothing; one tick changes one cell.
        fill_in_dialog<PairDialog>(w.window, [](PairDialog&) {}, [&] { emit w.panel->matrix_requested(pair.key()); });
        QCOMPARE(w.window.document().undo_stack().count(), 0);
        fill_in_dialog<PairDialog>(w.window, [&](PairDialog& d) {
            for (const auto& cell : before) QVERIFY(d.cell(cell.primary, cell.backup)->isChecked());
            d.cell(before[0].primary, before[0].backup)->setChecked(false);
        }, [&] { emit w.panel->matrix_requested(pair.key()); });
        QCOMPARE(w.cases().pairs.size(), std::size_t{1});
        QCOMPARE(w.cases().pairs[0].matrix.size(), std::size_t{1});
        QCOMPARE(study::matrix_of(w.study(), w.cases().pairs[0]).size(), before.size() - 1);
        w.window.document().undo_stack().undo();

        // Two relays that Vail does not pair.
        study::PairKey own;
        for (const auto& a : w.study().relay_groups) {
            for (const auto& b : w.study().relay_groups) {
                const study::PairKey key{a.id, b.id, study::PairKind::Time};
                if (a.id != b.id && !study::pair_of(w.study(), key) && !study::pair_problem(w.study(), key)) own = key;
            }
        }
        QVERIFY(own.primary_id);
        fill_in_dialog<PairDialog>(w.window, [&](PairDialog& d) { d.choose(own); }, [&] { emit w.relays->new_pair_requested(1); });
        const auto added = study::pair_of(w.study(), own);
        QVERIFY(added && added->settings.added && !added->found);
        emit w.relays->pair_removed(own);
        QVERIFY(!study::pair_of(w.study(), own));
    }

    void stopping_a_search() {
        Pairs w;
        std::vector<study::PairKey> keys;
        for (const auto& p : study::pairs_of(w.study())) keys.push_back(p.key());
        study::CoordinationSetup setup;
        setup.buses_out = 3;
        setup.two_out = true;
        emit w.panel->search_setup_changed(setup);
        auto* runner = w.window.findChild<SearchRunner*>();
        QSignalSpy done(runner, &SearchRunner::done);
        emit w.panel->find_requested(keys);
        QVERIFY(runner->busy());
        emit w.panel->stop_requested();
        QTRY_COMPARE_WITH_TIMEOUT(done.count(), 1, 20000);
        QVERIFY(!runner->busy());
        QVERIFY(w.cases().pair_cases.empty());
    }

    void arrows_show_where_fault_current_flows() {
        Coordination c; // a fault in the middle of line 1
        const auto arrows = [&](Ref r) {
            for (QGraphicsItem* i : c.scene->items()) {
                if (auto* e = dynamic_cast<EquipmentItem*>(i); e && e->ref() == r) return e->arrows();
            }
            return std::vector<EquipmentItem::Arrow>{};
        };
        const auto apart = [&](Ref r) { // whether the two arrows point at each other
            const auto a = arrows(r);
            return QPointF::dotProduct(a.at(0).direction, a.at(1).at - a.at(0).at) > 0.0 && QPointF::dotProduct(a.at(1).direction, a.at(0).at - a.at(1).at) > 0.0;
        };
        for (const auto quantity : {FaultQuantity::PhaseA, FaultQuantity::Positive}) {
            c.scene->set_quantity(quantity);
            QCOMPARE(arrows({Kind::Line, 1}).size(), std::size_t{2}); // both ends feed the fault
            QVERIFY(apart({Kind::Line, 1}));
            const auto through = arrows({Kind::Transformer2W, 1}); // what passes through keeps its direction
            QCOMPARE(through.size(), std::size_t{2});
            QVERIFY(QPointF::dotProduct(through[0].direction, through[1].direction) > 0.0);
        }
        // From the generator into its bus, and on through its transformer.
        const auto source = arrows({Kind::Generator, 1});
        QCOMPARE(source.size(), std::size_t{1});
        const auto& g = c.doc().network().generators().front();
        const Bus& bus = c.doc().network().bus_by_id(g.bus_id);
        QVERIFY(QPointF::dotProduct(source[0].direction, to_qt(diagram::bar_point(bus, g.graphic.offset)) - source[0].at) > 0.0);
        c.scene->set_fault(std::nullopt, nullptr);
        QVERIFY(arrows({Kind::Line, 1}).empty());
    }

    void service_is_switched_on_the_diagram() {
        Coordination c;
        const auto in = [&](Ref r) { return study::in_service(c.doc().network(), r); };
        const Ref line{Kind::Line, 1}, load{Kind::Load, 1};
        const auto item = [&](Ref r) {
            for (QGraphicsItem* i : c.scene->items()) {
                if (auto* e = dynamic_cast<EquipmentItem*>(i); e && e->ref() == r) return e;
            }
            return static_cast<EquipmentItem*>(nullptr);
        };
        const QRectF whole = item(line)->shape().boundingRect();
        c.scene->select({line, load});
        QAction* action = nullptr;
        for (auto* a : c.window.findChildren<QAction*>()) {
            if (a->shortcut() != QKeySequence("I")) continue;
            QVERIFY(!action); // the only one with this key
            action = a;
        }
        QVERIFY(action && action->isEnabled());
        QVERIFY(c.scene->fault());
        action->trigger();
        QVERIFY(!in(line) && !in(load));
        QVERIFY(item(line)->opacity() < 1.0);
        QVERIFY(item(line)->shape().boundingRect().width() < whole.width() - 30.0); // clear of both buses
        c.scene->select({line});
        action->trigger();
        QVERIFY(in(line) && !in(load));
        QCOMPARE(item(line)->opacity(), 1.0);
        QCOMPARE(item(line)->shape().boundingRect(), whole);
        c.doc().undo_stack().undo();
        c.doc().undo_stack().undo();
        QVERIFY(in(line) && in(load));
        c.scene->select({{Kind::Bus, 1}});
        QVERIFY(!action->isEnabled());
    }

    void power_flow_study() {
        MainWindow window;
        window.load_sample({benchmarks::create_aspen_benchmark_6bus(), {}, {}});
        auto* scene = window.findChild<OneLineScene*>();
        auto* list = window.findChild<CaseList*>();
        const auto cases = [&]() -> const study::Cases& { return window.document().study().cases; };
        fill_in<CaseStudyDialog>(window, "New Power Flow Study...", [](auto&) {});
        QVERIFY(scene->results());
        const double normal = scene->results()->total_loss_mw;
        QVERIFY(cases().contingencies[0].accepted);

        // Taking a line out in the contingency solves it again and leaves the base model alone.
        fill_in<CaseDialog>(window, "New Contingency...", [](auto&) {});
        scene->select({{Kind::Line, 2}});
        trigger(window, "Take Out in \"Contingency\"");
        QCOMPARE(cases().contingencies[1].outages, (std::vector<Ref>{{Kind::Line, 2}}));
        QVERIFY(study::in_service(window.document().network(), {Kind::Line, 2}));
        QVERIFY(scene->results() && scene->results()->total_loss_mw != normal);
        QCOMPARE(scene->results()->total_loss_mw, cases().contingencies[1].accepted->loss_mw);
        trigger(window, "Put in Service in \"Contingency\"");
        QVERIFY(cases().contingencies[1].outages.empty());
        QCOMPARE(scene->results()->total_loss_mw, normal);

        // A change to the base model reaches every contingency.
        list->select({CaseRef::Type::Contingency, 1});
        fill_in<OutagesDialog>(window, "Add One Contingency per Outage...", [](OutagesDialog& d) {
            auto* rows = d.findChild<QListWidget*>();
            rows->item(0)->setCheckState(Qt::Checked);
            rows->item(1)->setCheckState(Qt::Checked);
        });
        QCOMPARE(cases().contingencies.size(), std::size_t{4});
        QTRY_VERIFY(result_of(window, 2).contains("new", Qt::CaseInsensitive));
        Study heavier = window.document().study();
        heavier.network.loads_mut()[0].p_mw *= 1.2;
        window.document().commit("Heavier", heavier, Document::Change::Network);
        QTRY_VERIFY(result_of(window, 0).contains("changed", Qt::CaseInsensitive));

        // The base model is a click away, and another file has no contingency open.
        emit list->run_requested({CaseRef::Type::Contingency, 2});
        emit list->run_requested({CaseRef::Type::Base, 0});
        QVERIFY(!scene->results());
        emit list->run_requested({CaseRef::Type::Contingency, 2});
        window.load_sample({benchmarks::create_aspen_benchmark_6bus(), {}, {}});
        trigger(window, "Solve Power Flow");
        QCOMPARE(scene->results()->total_loss_mw, study::run(window.document().network(), study::PowerFlowCase{}).result->total_loss_mw);
    }

    void saves_and_reopens() {
        draw_two_buses();
        QTemporaryDir dir;
        const QString path = dir.filePath(QString::fromUtf8("st\xC3\xBC""dy.vail"));
        QVERIFY(doc_->modified());
        doc_->save(path);
        QVERIFY(!doc_->modified());
        const std::string text = saved();
        doc_->reset({});
        doc_->open(path);
        QCOMPARE(saved(), text);

        // A bad file leaves the open study alone.
        QFile bad(dir.filePath("bad.vail"));
        QVERIFY(bad.open(QIODevice::WriteOnly));
        bad.write("{\"buses\": [");
        bad.close();
        QVERIFY_THROWS_EXCEPTION(std::runtime_error, doc_->open(bad.fileName()));
        QCOMPARE(saved(), text);
    }

    // --- Dialogs ---------------------------------------------------------

    static QLineEdit* field(QDialog& dialog, const QString& label, int nth = 0) {
        for (auto* form : dialog.findChildren<QFormLayout*>()) {
            for (int row = 0; row < form->rowCount(); ++row) {
                auto* l = form->itemAt(row, QFormLayout::LabelRole);
                auto* f = form->itemAt(row, QFormLayout::FieldRole);
                auto* text = l ? qobject_cast<QLabel*>(l->widget()) : nullptr;
                if (!text || !f || !text->text().startsWith(label)) continue;
                if (auto* e = qobject_cast<QLineEdit*>(f->widget())) return e;
                if (!f->layout()) continue;
                for (int i = 0, seen = 0; i < f->layout()->count(); ++i) {
                    if (auto* e = qobject_cast<QLineEdit*>(f->layout()->itemAt(i)->widget()); e && seen++ == nth) return e;
                }
            }
        }
        return nullptr;
    }

    void breakers_of_a_transformer_and_inverters_at_low_voltage() {
        Study s{benchmarks::create_aspen_benchmark_6bus(), {}, {}};
        {
            Ref r{Kind::Transformer2W, 1};
            EquipmentDialog dialog(s, r, false);
            QList<QCheckBox*> closed;
            for (auto* box : dialog.findChildren<QCheckBox*>()) if (box->text() == "Closed") closed << box;
            QCOMPARE(closed.size(), 2);
            closed[1]->setChecked(false);
            if (qEnvironmentVariableIsSet("VAIL_SHOTS")) dialog.grab().save(qEnvironmentVariable("VAIL_SHOTS") + "/transformer.png");
            dialog.accept();
            const auto& x = s.network.transformers_2w()[0];
            QVERIFY(x.breaker_primary_closed && !x.breaker_secondary_closed);
            MainWindow window; // draws it with a gap
            window.load_sample(s);
            QVERIFY(!window.grab().isNull());
        }
        Ref r{Kind::Inverter, 1};
        EquipmentDialog dialog(s, r, false);
        auto* low = dialog.findChild<QComboBox*>("low_voltage_mode");
        auto* stops = field(dialog, "Stops below");
        QVERIFY(low && stops && !stops->isEnabled());
        low->setCurrentIndex(low->findData(static_cast<int>(LowVoltageMode::Cease)));
        QVERIFY(stops->isEnabled());
        stops->setText("0.4");
        dialog.accept();
        QVERIFY(s.network.ibrs()[0].low_voltage_mode == LowVoltageMode::Cease);
        QCOMPARE(s.network.ibrs()[0].cease_below_pu, 0.4);
    }

    void accepting_an_untouched_dialog_changes_nothing() {
        Study s{benchmarks::create_aspen_benchmark_6bus(), benchmarks::create_aspen_benchmark_relays(), {}};
        s.network.lines_mut()[0].r1_pu = 0.1 + 0.2;
        s.network.transformers_2w_mut()[0].controlled_bus = 1;
        s.network.transformers_2w_mut()[1].controlled_bus = 3;
        Transformer3W x3{};
        x3.bus_primary = 4; x3.bus_secondary = 3; x3.bus_tertiary = 1;
        x3.z1_p_pu = {0.0011, 0.0333};
        s.network.add_transformer_3w(x3);
        const std::string before = io::JsonModelIO::to_json_string(s.network, s.relay_groups);
        for (const int units : {0, 1}) {
            QSettings().setValue("line_units", units);
            for (Ref r : {Ref{Kind::Bus, 3}, Ref{Kind::Line, 1}, Ref{Kind::Transformer2W, 1}, Ref{Kind::Transformer2W, 2},
                          Ref{Kind::Transformer3W, 1}, Ref{Kind::Generator, 1}, Ref{Kind::Inverter, 1}, Ref{Kind::Load, 1},
                          Ref{Kind::Shunt, 1}}) {
                EquipmentDialog dialog(s, r, false);
                dialog.accept();
                QCOMPARE(dialog.result(), static_cast<int>(QDialog::Accepted));
                QCOMPARE(io::JsonModelIO::to_json_string(s.network, s.relay_groups), before);
            }
        }
    }

    void mutual_couplings_in_a_table() {
        using Editor = CouplingEditor;
        QSettings().setValue("coupling_units", 0);
        Study s{benchmarks::create_aspen_benchmark_6bus(), {}, {}};
        s.network.lines_mut()[0].length_miles = 40.0;
        const auto first = s.network.mutuals()[0];
        const Real base = 190.44; // ohms per unit at 138 kV
        Ref r{Kind::Line, 1};
        EquipmentDialog dialog(s, r, false);
        auto* tabs = dialog.findChild<QTabWidget*>();
        auto* editor = dialog.findChild<CouplingEditor*>();
        tabs->setCurrentWidget(editor);
        dialog.show();
        auto* table = editor->findChild<QTableWidget*>("couplings");
        const auto text = [table](int row, int column) { return table->item(row, column)->text(); };
        const auto type = [table](int row, int column, const QString& what) {
            table->item(row, column)->setText(what);
            QCoreApplication::processEvents();
        };
        const auto shot = [&dialog](const char* name) {
            QCoreApplication::processEvents();
            if (qEnvironmentVariableIsSet("VAIL_SHOTS")) dialog.grab().save(qEnvironmentVariable("VAIL_SHOTS") + "/" + name);
        };

        // One row for what is there, and an empty one for the next.
        QCOMPARE(table->rowCount(), 2);
        QCOMPARE(text(0, Editor::Line), QString("LINE_2_3_CKT2"));
        QVERIFY(std::abs(text(0, Editor::X).toDouble() - 0.14 * base) < 1e-3);
        type(0, Editor::To, "40");
        type(0, Editor::OtherTo, "40%");
        type(0, Editor::R, "1");
        type(0, Editor::X, "8");
        type(0, Editor::X, "oops"); // what isn't a number goes away again
        QCOMPARE(text(0, Editor::X), QString("8"));

        // The same line again takes the part that is free. It can't be stored without an impedance.
        editor->choose_line(1, 2);
        QCOMPARE(text(1, Editor::From), QString("40"));
        QCOMPARE(text(1, Editor::OtherTo), QString("100"));
        tabs->setCurrentIndex(0);
        dialog.accept();
        QVERIFY(dialog.result() != QDialog::Accepted && editor->isVisible());
        QCOMPARE(table->currentRow(), 1);

        // 0.5 ohms per mile along 8 of the 40 miles. It stays so when the section gets longer.
        auto* units = dialog.findChild<QComboBox*>("coupling_units");
        type(1, Editor::From, "80");
        type(1, Editor::OtherFrom, "80");
        units->setCurrentIndex(1);
        emit units->activated(1);
        type(1, Editor::X, "0.5");
        type(1, Editor::From, "60");
        type(1, Editor::OtherFrom, "60");
        QCOMPARE(text(1, Editor::X), QString("0.5"));

        // Other lines in the same table, one of them of another voltage.
        units->setCurrentIndex(0);
        emit units->activated(0);
        editor->choose_line(2, 3);
        type(2, Editor::X, "5");
        table->setCurrentCell(3, 0);
        editor->paste("SOLAR_TIE_6_3\tOpposite\t50\t100\t0\t60\t0.5\t3\r\n");
        QCOMPARE(table->rowCount(), 5);
        QCOMPARE(text(3, Editor::Runs), QString("Opposite"));
        QCOMPARE(text(3, Editor::X), QString("3")); // still positive
        shot("table.png");
        dialog.accept();
        QCOMPARE(dialog.result(), static_cast<int>(QDialog::Accepted));
        const auto& all = s.network.mutuals();
        QCOMPARE(all.size(), 4u);
        QVERIFY(all[0].id == first.id && all[0].uid == first.uid && all[1].id != first.id);
        QVERIFY(all[0].to_pct_1 == 40.0 && all[0].to_pct_2 == 40.0 && std::abs(all[0].xm0_pu - 8.0 / base) < 1e-9);
        QVERIFY(std::abs(all[1].xm0_pu - 0.5 * 16.0 / base) < 1e-9);
        QVERIFY(std::abs(std::abs(all[2].xm0_pu) - 5.0 / (138.0 * 230.0 / 100.0)) < 1e-9);
        QVERIFY(all[3].line2_id == 4 && std::abs(all[3].xm0_pu + 3.0 / base) < 1e-9 && all[3].to_pct_2 == 60.0);
        for (const auto& m : all) QVERIFY(!edit::coupling_problem(s.network, m));

        // From the other line it looks the same. Removing its rows leaves those of the other lines.
        Ref other{Kind::Line, 2};
        EquipmentDialog back(s, other, false);
        auto* rows = back.findChild<QTableWidget*>("couplings");
        QCOMPARE(rows->rowCount(), 3);
        QCOMPARE(rows->item(0, Editor::Line)->text(), QString("LINE_2_3_CKT1"));
        rows->setRangeSelected(QTableWidgetSelectionRange(0, 0, 1, 2), true);
        rows->setCurrentCell(1, 0, QItemSelectionModel::NoUpdate);
        back.findChild<CouplingEditor*>()->remove_rows();
        QCOMPARE(rows->rowCount(), 1);
        back.accept();
        QCOMPARE(s.network.mutuals().size(), 2u);
    }

    void choosing_a_line_with_the_mouse() {
        Study s{benchmarks::create_aspen_benchmark_6bus(), {}, {}};
        s.network.mutuals_mut().clear();
        Ref r{Kind::Line, 1};
        EquipmentDialog dialog(s, r, false);
        dialog.findChild<QTabWidget*>()->setCurrentWidget(dialog.findChild<CouplingEditor*>());
        dialog.show();
        auto* table = dialog.findChild<QTableWidget*>("couplings");
        QTest::mouseClick(table->viewport(), Qt::LeftButton, {}, table->visualItemRect(table->item(0, 0)).center());
        QComboBox* box = nullptr;
        QTRY_VERIFY((box = table->viewport()->findChild<QComboBox*>()) != nullptr);
        QCOMPARE(box->itemData(0).toInt(), 2); // the line between the same buses comes first
        box->hidePopup();
        box->setCurrentIndex(0);
        emit box->activated(0);
        QTRY_COMPARE(table->rowCount(), 2);
        QCOMPARE(table->item(0, 0)->text(), QString("LINE_2_3_CKT2"));
        QTest::keyClicks(table, "1");
        QTRY_VERIFY(table->viewport()->findChild<QLineEdit*>()); // the cell for R is ready to type
    }

    void drawing_a_coupling_on_the_diagram() {
        draw_two_buses();
        scene_->set_tool(Tool::Line);
        click(20, 0);
        click(20, 200);
        QCOMPARE(net().lines().size(), 2u);
        const int one = net().lines()[0].id, two = net().lines()[1].id;
        const Real x1 = net().lines()[0].graphic.from_offset, x2 = net().lines()[1].graphic.from_offset;
        QVERIFY(std::abs(x1 - x2) > 5.0);
        std::optional<DrawnCoupling> got;
        connect(scene_.get(), &OneLineScene::coupling_drawn, this, [&got](const DrawnCoupling& c) { got = c; });

        // With a line selected, one drag along the other is enough.
        scene_->set_tool(Tool::Select);
        scene_->select({{Kind::Line, one}});
        scene_->set_tool(Tool::MutualCoupling);
        drag({x2, 60}, {x2, 160});
        QTRY_VERIFY(got.has_value());
        QVERIFY(got->line == one && got->other == two && !got->opposite && got->mine == got->facing);
        QVERIFY(std::abs(got->facing[0] - 30.0) < 3.0 && std::abs(got->facing[1] - 80.0) < 3.0);
        QCOMPARE(scene_->tool(), Tool::Select);

        // The second line is drawn the other way, so the two run opposite to each other.
        got.reset();
        scene_->clearSelection();
        scene_->set_tool(Tool::MutualCoupling);
        drag({x1, 50}, {x1, 150});
        QVERIFY(!got);
        drag({x2, 160}, {x2, 60});
        QTRY_VERIFY(got.has_value());
        QVERIFY(got->line == one && got->other == two && got->opposite);
        QVERIFY(std::abs(got->mine[0] - 25.0) < 3.0 && std::abs(got->mine[1] - 75.0) < 3.0);

        // Clicks take whole lines. Both start at the same bus, so they run the same way.
        got.reset();
        scene_->set_tool(Tool::MutualCoupling);
        click(x2, 100);
        QTest::keyClick(view_->viewport(), Qt::Key_Escape); // start over, but keep the tool
        QCOMPARE(scene_->tool(), Tool::MutualCoupling);
        click(x1, 100);
        click(x2, 100);
        QTRY_VERIFY(got.has_value());
        QVERIFY(got->line == one && !got->opposite && got->mine[1] == 100.0 && got->facing[0] == 0.0);

        // A selected line shows the impedance on the other one, and on nothing else.
        const auto labels = [this] {
            QStringList texts;
            for (auto* it : scene_->items()) {
                if (auto* l = dynamic_cast<CouplingLabel*>(it)) texts << l->text();
            }
            return texts;
        };
        Study s = doc_->study();
        MutualCouplingPair m;
        m.line1_id = one; m.line2_id = two;
        m.from_pct_1 = m.from_pct_2 = 40.0;
        m.xm0_pu = 10.0 / 190.44;
        s.network.add_mutual_coupling(m);
        doc_->commit("Test", s);
        scene_->clearSelection();
        QVERIFY(labels().isEmpty());
        scene_->select({{Kind::Line, two}});
        QCOMPARE(labels(), QStringList("10.0 Ω, 40 to 100%"));
        scene_->select({{Kind::Line, one}});
        QCOMPARE(labels().size(), 1);
    }

    void coupling_from_the_diagram_to_a_zone() {
        Coordination c;
        Study without = c.doc().study();
        without.network.mutuals_mut().clear();
        c.doc().commit("Test", without);
        const auto with_dialog = [&](const std::function<void(EquipmentDialog*)>& use, const std::function<void()>& open) {
            bool seen = false;
            QTimer::singleShot(200, [&] {
                auto* d = dynamic_cast<EquipmentDialog*>(QApplication::activeModalWidget());
                if (!d) return;
                seen = true;
                use(d);
            });
            open();
            QVERIFY(seen);
        };
        with_dialog([](EquipmentDialog* d) {
            auto* table = d->findChild<QTableWidget*>("couplings");
            QVERIFY(table->isVisible());
            QCOMPARE(table->item(0, CouplingEditor::From)->text(), QString("20"));
            table->item(0, CouplingEditor::X)->setText("12");
            d->accept();
        }, [&] { emit c.scene->coupling_drawn({1, 2, {20.0, 90.0}, {25.0, 95.0}, false}); });
        QCOMPARE(c.doc().network().mutuals().size(), 1u);
        QCOMPARE(c.doc().network().mutuals()[0].from_pct_2, 25.0);
        QCOMPARE(c.scene->selected(), std::vector<Ref>({{Kind::Line, 1}}));
        if (qEnvironmentVariableIsSet("VAIL_SHOTS")) {
            QCoreApplication::processEvents();
            c.window.grab().save(qEnvironmentVariable("VAIL_SHOTS") + "/coupling_window.png");
        }

        // The zone still has the factor of the old coupling, and a button takes the new one.
        c.relays->select({1, RelayRef::Part::Zone, "Z1G"});
        auto* button = c.field<QPushButton>("k0m_from_coupling");
        QVERIFY(button && button->isEnabled());
        button->click();
        const auto zone = [&] { return *std::find_if(c.doc().study().relay_groups[0].distance_zones.begin(), c.doc().study().relay_groups[0].distance_zones.end(), [](const auto& z) { return z.id == "Z1G"; }); };
        const auto& l = c.doc().network().lines()[0];
        const Complex want = Complex{0.0, 12.0 / 190.44} / (3.0 * l.z1_pu());
        QVERIFY(std::abs(zone().k0m_factor - want) < 1e-9);
        auto* box = c.field<QComboBox>("Parallel line");
        QCOMPARE(box->count(), 2);
        box->setCurrentIndex(0);
        emit box->activated(0);
        QVERIFY(zone().mutual_parallel_line_id == -1 && zone().k0m_factor == Complex{});
        if (qEnvironmentVariableIsSet("VAIL_SHOTS")) c.window.grab().save(qEnvironmentVariable("VAIL_SHOTS") + "/coupling_zone.png");
    }

    void line_impedance_in_ohms() {
        QSettings().setValue("line_units", 0);
        Study s{benchmarks::create_aspen_benchmark_6bus(), {}, {}};
        Ref r{Kind::Line, 1};
        EquipmentDialog dialog(s, r, false);
        dialog.findChild<QComboBox*>("units")->setCurrentIndex(1);
        field(dialog, "Positive sequence", 1)->setText("19.044"); // 0.1 pu at 138 kV, 100 MVA
        dialog.accept();
        QVERIFY(std::abs(s.network.lines()[0].x1_pu - 0.1) < 1e-12);
        QCOMPARE(s.network.lines()[0].x2_pu, s.network.lines()[0].x1_pu);
        QCOMPARE(s.network.lines()[0].r1_pu, 0.012);
    }

    void nameplate_impedance_follows_its_base() {
        Study s{benchmarks::create_aspen_benchmark_6bus(), {}, {}};
        Ref r{Kind::Transformer2W, 1};
        EquipmentDialog dialog(s, r, false);
        field(dialog, "Nameplate base")->setText("50");
        field(dialog, "Positive sequence", 1)->setText("0.08");
        dialog.accept();
        const auto& x = s.network.transformers_2w()[0];
        QVERIFY(std::abs(x.x1_pu - 0.16) < 1e-12); // typed on 50 MVA, stored on 100
        QVERIFY(std::abs(x.x0_pu - 0.13) < 1e-12); // left alone, so its nameplate value now means twice as much
    }

    void sketches_have_no_gaps() {
        // From the bus to the symbol, the conductor never stops.
        for (const Kind kind : {Kind::Generator, Kind::Inverter, Kind::Load, Kind::Shunt, Kind::GroundingBank}) {
            for (const bool reactor : {false, true}) {
                EquipmentSketch sketch;
                sketch.resize(460, 116);
                sketch.set_contents({kind, {}, {}, {{"BUS", 138.0, {}}}, true, reactor});
                const QImage image = sketch.grab().toImage();
                if (qEnvironmentVariableIsSet("VAIL_SHOTS")) image.save(qEnvironmentVariable("VAIL_SHOTS") + QString("/k%1%2.png").arg(static_cast<int>(kind)).arg(reactor));
                const QRgb page = image.pixel(5, 5);
                const int y = image.height() / 2;
                for (int x = 460 / 2 - 58; x <= 460 / 2 + 20; ++x) QVERIFY2(image.pixel(x, y) != page, qPrintable(QString("kind %1, x %2").arg(static_cast<int>(kind)).arg(x)));
            }
        }
    }

    void dialogs_show_what_they_edit() {
        Study s{benchmarks::create_aspen_benchmark_6bus(), {}, {}};
        Ref r{Kind::Line, 1};
        QSettings().setValue("line_units", 0);
        EquipmentDialog dialog(s, r, false);
        auto* sketch = dynamic_cast<EquipmentSketch*>(dialog.layout()->itemAt(0)->widget());
        QVERIFY(sketch);
        QCOMPARE(sketch->contents().ends.size(), 2u);
        QVERIFY(!sketch->contents().ends[1].breaker_open);
        field(dialog, "Name")->setText("Tie");
        field(dialog, "Length")->setText("12.5");
        QCOMPARE(sketch->contents().name, QString("Tie"));
        QCOMPARE(sketch->contents().note, QString("12.5 miles"));
        int poles = 0;
        for (auto* box : dialog.findChildren<QCheckBox*>()) {
            if (box->text() == "Closed" && ++poles == 2) box->setChecked(false);
            if (box->text() == "In service") box->setChecked(false);
        }
        QVERIFY(!sketch->contents().ends[0].breaker_open && sketch->contents().ends[1].breaker_open && !sketch->contents().in_service);

        // A mistake is named in the dialog, on the page where it is. Nothing is stored until it is put right.
        auto* tabs = dialog.findChild<QTabWidget*>();
        tabs->setCurrentIndex(2);
        auto* x = field(dialog, "Zero sequence", 1);
        const QString good = x->text();
        x->setText("abc");
        dialog.accept();
        QVERIFY(dialog.result() != QDialog::Accepted);
        QCOMPARE(tabs->currentIndex(), 1);
        const auto problem = [&dialog] {
            for (auto* l : dialog.findChildren<QLabel*>()) {
                if (l->property("role") == "problem") return l->text();
            }
            return QString("no label");
        };
        QCOMPARE(problem(), QString("Zero sequence X needs a number."));
        x->setText(good);
        QVERIFY(problem().isEmpty());
        dialog.accept();
        QCOMPARE(dialog.result(), static_cast<int>(QDialog::Accepted));
        QCOMPARE(s.network.lines()[0].name, std::string("Tie"));
        QVERIFY(!s.network.lines()[0].in_service && !s.network.lines()[0].breaker_to_closed[2] && s.network.lines()[0].breaker_from_closed[2]);
    }

    // --- Scripts ---

    void editor_keys() {
        ScriptEditor e;
        const auto type = [&e](const char* keys) { QTest::keyClicks(&e, keys); };
        type("for b in x");
        type(":");
        QTest::keyClick(&e, Qt::Key_Return);
        type("print(b");
        QCOMPARE(e.toPlainText(), QString("for b in x:\n    print(b)"));
        type(")"); // steps over the one already there
        QTest::keyClick(&e, Qt::Key_Return);
        type("return");
        QTest::keyClick(&e, Qt::Key_Return);
        type("s[\"a");
        QCOMPARE(e.toPlainText(), QString("for b in x:\n    print(b)\n    return\ns[\"a\"]"));
        e.selectAll();
        QTest::keyClick(&e, Qt::Key_Tab);
        QVERIFY(e.toPlainText().startsWith("    for"));
        QTest::keyClick(&e, Qt::Key_Backtab);
        QVERIFY(e.toPlainText().startsWith("for"));
        const QString before = e.toPlainText();
        e.selectAll();
        e.toggle_comment();
        QCOMPARE(e.toPlainText(), QString("# for b in x:\n#     print(b)\n#     return\n# s[\"a\"]"));
        e.selectAll();
        e.toggle_comment();
        QCOMPARE(e.toPlainText(), before);
        e.undo();
        e.undo(); // each of the two is one step
        QCOMPARE(e.toPlainText(), before);

        e.setPlainText("it"); // an apostrophe is not a pair
        e.moveCursor(QTextCursor::End);
        type("'");
        QCOMPARE(e.toPlainText(), QString("it'"));
        e.setPlainText("()");
        e.moveCursor(QTextCursor::Right);
        QTest::keyClick(&e, Qt::Key_Backspace);
        QCOMPARE(e.toPlainText(), QString());

        e.setPlainText("if x:\n    a = 1\n    b = 2\n");
        QTextCursor c(e.document()->findBlockByNumber(1));
        c.setPosition(e.document()->findBlockByNumber(3).position(), QTextCursor::KeepAnchor);
        e.setTextCursor(c);
        QCOMPARE(e.selected_code().first, QString("a = 1\nb = 2"));
        QCOMPARE(e.selected_code().second, 2);
    }

    void find_and_replace() {
        ScriptEditor e;
        FindBar bar(&e);
        e.setPlainText("bus = 1\nBus = bus_2\n");
        bar.open(FindBar::Mode::Replace);
        const auto edits = bar.findChildren<QLineEdit*>();
        edits[0]->setText("bus");
        edits[1]->setText("busbar"); // contains what is looked for, so it must not be found again
        QCOMPARE(bar.replace_all(), 3);
        QCOMPARE(e.toPlainText(), QString("busbar = 1\nbusbar = busbar_2\n"));
        e.undo();
        QCOMPARE(e.toPlainText(), QString("bus = 1\nBus = bus_2\n"));
        edits[1]->clear();
        QCOMPARE(bar.replace_all(), 3);
    }

    void script_files() {
        QTemporaryDir folder;
        const QString path = folder.filePath("a.py");
        const auto write = [&path](const QByteArray& bytes) {
            QFile f(path);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write(bytes);
        };
        write("x = 1\r\n");
        ScriptsPanel panel;
        ScriptTab* tab = panel.open(path);
        QVERIFY(tab);
        QCOMPARE(panel.open(path), tab); // not a second tab
        tab->editor()->setPlainText("x = 2");
        QVERIFY(panel.save(tab));
        QFile f(path);
        QVERIFY(f.open(QIODevice::ReadOnly));
        QCOMPARE(f.readAll(), QByteArray("x = 2\r\n")); // keeps its line endings
        f.close();
        QTest::qWait(20);
        write("x = 3\n");
        panel.reload_changed();
        QCOMPARE(tab->editor()->toPlainText(), QString("x = 3\n"));
        write(QByteArray("\xff\xfe\0x", 4));
        QVERIFY(!ScriptsPanel().open(path, true));
    }

    void scripts_change_the_study() {
        Scripts s;
        if (!s.python()) QSKIP("No Python to run scripts with");
        Document& doc = s.window.document();
        s.run("import vail\n"
              "with vail.study.edit('Uprate'):\n"
              "    vail.study.lines[1].x1_pu = 0.5\n"
              "    vail.study.loads[1].p_mw = 12\n"
              "print('done', vail.study.lines[1].x1_pu)\n");
        QCOMPARE(s.status, ScriptHost::Status::Finished);
        QVERIFY2(s.output().contains("done 0.5\n"), qPrintable(s.output()));
        QCOMPARE(doc.network().lines()[0].x1_pu, 0.5);
        QCOMPARE(doc.undo_stack().count(), 1);
        QCOMPARE(doc.undo_stack().undoText(), QString("Uprate"));
        doc.undo_stack().undo();
        QVERIFY(doc.network().lines()[0].x1_pu != 0.5);
        // The console has the script's variables, and sees the undo.
        s.console("print(vail.study.lines[1].x1_pu == 0.5)");
        QVERIFY2(s.output().endsWith("False\n"), qPrintable(s.output()));

        // A script that only reads makes no undo step, nor does one that puts everything back.
        const int steps = doc.undo_stack().count();
        s.run("import vail\nl = vail.study.loads[1]\np = l.p_mw\nl.p_mw = 1\nl.p_mw = p\n");
        QCOMPARE(s.status, ScriptHost::Status::Finished);
        QCOMPARE(doc.undo_stack().count(), steps);
        s.run("import vail\nvail.study.power_flow_cases.add('Peak', load_scale=1.1)\nvail.study.buses.add(138)\n");
        QCOMPARE(doc.study().cases.power_flow.size(), 1u);
        QVERIFY(doc.network().buses().back().has_position);
    }

    void scripts_and_hand_edits() {
        Scripts s;
        if (!s.python()) QSKIP("No Python to run scripts with");
        // The study changes in the window after the script has started.
        QTimer::singleShot(0, &s.window, [&s] {
            Study edited = s.window.document().study();
            edited.network.loads_mut()[0].p_mw = 77;
            s.window.document().commit("By hand", std::move(edited));
        });
        s.run("import vail, time\ntime.sleep(0.3)\nvail.study.loads[1].p_mw = 1\n");
        QCOMPARE(s.status, ScriptHost::Status::Failed);
        QVERIFY2(s.output().contains("changed in the window"), qPrintable(s.output()));
        QCOMPARE(s.window.document().network().loads()[0].p_mw, 77.0);

        // A request waits while a dialog is open, because the dialog holds a copy of the study.
        QDialog dialog;
        dialog.setModal(true);
        dialog.show();
        bool early = false;
        QTimer::singleShot(1500, &s.window, [&] {
            early = s.window.document().network().loads()[0].p_mw == 5.0;
            dialog.close();
        });
        s.run("import vail\nvail.study.loads[1].p_mw = 5\n");
        QVERIFY(!early);
        QCOMPARE(s.window.document().network().loads()[0].p_mw, 5.0);
    }

    void scripts_control_the_diagram() {
        Scripts s;
        if (!s.python()) QSKIP("No Python to run scripts with");
        auto* scene = s.window.findChild<OneLineScene*>();
        s.run("import vail\n"
              "s, v = vail.study, vail.view\n"
              "v.select(s.lines[1], s.buses[2])\n"
              "print(v.selected)\n"
              "v.zoom_to(s.lines[1])\n"
              "v.split('below')\n"
              "f = s.fault(s.lines[1].point(50), '1LG', r_ohm=5, outages=[s.lines[2]])\n"
              "v.show(f)\n"
              "print(round(f.amps, 6))\n");
        QVERIFY2(s.status == ScriptHost::Status::Finished, qPrintable(s.output()));
        QCOMPARE(scene->selected().size(), 2u);
        QCOMPARE(s.window.findChild<SplitView*>()->views().size(), 2u);
        const auto fault = s.window.findChild<FaultPanel*>()->fault();
        QCOMPARE(fault.percent, 50.0);
        QCOMPARE(fault.r_ohm, 5.0);
        QCOMPARE(fault.outages.size(), 1u);
        // What the window shows is what the script worked out.
        const double amps = s.output().section('\n', -2, -2).toDouble();
        QVERIFY(amps > 0.0 && std::abs(scene->fault()->max_phase_fault_amps - amps) < 1e-5);

        s.run("import vail\ns = vail.study\nvail.view.show(s.power_flow(load_scale=0.9))\n"
              "vail.view.show(s.fault_cases.add('F', at=s.buses[3], type='3LG'))\n"
              "f = s.fault(s.buses[2])\ns.loads[1].p_mw = 3\nvail.view.show(f)\n");
        QCOMPARE(s.status, ScriptHost::Status::Failed);
        QVERIFY2(s.output().contains("Solve it again"), qPrintable(s.output()));
        QCOMPARE(s.window.findChild<FaultPanel*>()->fault().bus_id, 3);
    }

    void scripts_make_studies() {
        Scripts s;
        if (!s.python()) QSKIP("No Python to run scripts with");
        s.window.load_sample({benchmarks::create_aspen_benchmark_6bus(), benchmarks::create_aspen_benchmark_relays(), {}});
        s.run("import vail\n"
              "s, v = vail.study, vail.view\n"
              "with s.edit('Study'):\n"
              "    s.case_studies.add('Tie', terminals=s.lines[1])\n"
              "    f = s.pairs[1, 4].add_case('Line 2 out', s.lines[1].point(50), '1LG', outages=s.lines[3])\n"
              "v.show(f)\n"
              "print(repr(f.run().amps))\n");
        QVERIFY2(s.status == ScriptHost::Status::Finished, qPrintable(s.output()));
        const auto& cases = s.window.document().study().cases;
        QCOMPARE(cases.studies.size(), std::size_t{1});
        QCOMPARE(cases.pair_cases.size(), std::size_t{1});
        auto* scene = s.window.findChild<OneLineScene*>();
        QVERIFY(scene->fault());
        const double amps = s.output().section('\n', -2, -2).toDouble();
        QVERIFY(std::abs(scene->fault()->max_phase_fault_amps - amps) < 1e-6 * amps);
    }

    void scripts_show_relays() {
        Scripts s;
        if (!s.python()) QSKIP("No Python to run scripts with");
        s.window.load_sample({benchmarks::create_aspen_benchmark_6bus(), benchmarks::create_aspen_benchmark_relays(), {}});
        auto* panel = s.window.coordination_window().findChild<CoordinationPanel*>();
        auto* plot = s.window.coordination_window().findChild<CurvePlot*>();
        s.run("import vail\n"
              "s, v = vail.study, vail.view\n"
              "r = s.relays[1]\n"
              "e = r.overcurrent.add('51N', quantity='3I0', curve='U3', pickup_sec_amps=1, time_dial=2, ct_primary_amps=800)\n"
              "v.show_curves(e, s.relays[3])\n"
              "v.show(r.zones['Z2P'])\n");
        QVERIFY2(s.status == ScriptHost::Status::Finished, qPrintable(s.output()));
        QVERIFY(panel->isVisible());
        QCOMPARE(plot->curves().size(), 3u);
        QVERIFY(panel->selected() == RelayRef({1, RelayRef::Part::Zone, "Z2P"}));
        QVERIFY(s.window.findChild<RelaysPanel*>()->selected() == panel->selected());
        QCOMPARE(s.window.document().study().relay_groups[0].oc_elements.size(), 3u);

        // The window and the script give the same time for the same fault.
        s.run("import vail\ns = vail.study\nf = s.fault(s.lines[1].point(40), '1LG')\nvail.view.show(f)\n"
              "vail.view.show(s.relays[1].overcurrent['51N'])\nprint(round(f.relays[1]['51N'].time_sec, 9))\n");
        QVERIFY2(s.status == ScriptHost::Status::Finished, qPrintable(s.output()));
        const double seconds = s.output().section('\n', -2, -2).toDouble();
        bool found = false;
        for (const Curve& c : plot->curves()) {
            if (c.ref != RelayRef{1, RelayRef::Part::Overcurrent, "51N"}) continue;
            found = true;
            QVERIFY(seconds > 0.0 && c.fault_sec() && std::abs(*c.fault_sec() - seconds) < 1e-6);
        }
        QVERIFY(found);
        s.window.document().undo_stack().undo();
        QCOMPARE(s.window.document().study().relay_groups[0].oc_elements.size(), 2u);
    }

    void stopping_scripts() {
        Scripts s;
        if (!s.python()) QSKIP("No Python to run scripts with");
        s.run("x = 5\nprint('going', flush=True)\nwhile True: pass\n", 1000);
        QCOMPARE(s.status, ScriptHost::Status::Stopped);
        s.console("x"); // a script that stops when asked keeps its variables
        QVERIFY2(s.output().endsWith("5\n"), qPrintable(s.output()));
        s.run("import time\nwhile True:\n    try:\n        while True: time.sleep(0.01)\n    except KeyboardInterrupt: pass\n", 1000);
        QCOMPARE(s.status, ScriptHost::Status::Stopped);
        QVERIFY2(s.output().contains("did not respond"), qPrintable(s.output()));
        s.run("import os\nos._exit(3)\n");
        QCOMPARE(s.status, ScriptHost::Status::Died);
        s.run("n = 0\nwhile True:\n    print(n, 'x' * 100)\n    n += 1\n", 1500); // the window keeps up
        QCOMPARE(s.status, ScriptHost::Status::Stopped);
    }

    void script_errors_are_marked() {
        Scripts s;
        if (!s.python()) QSKIP("No Python to run scripts with");
        s.run("import vail\n\nvail.study.buses[99]\n");
        QCOMPARE(s.status, ScriptHost::Status::Failed);
        ScriptTab* tab = s.window.findChild<ScriptsPanel*>()->current();
        QCOMPARE(tab->editor()->error_line(), 3);
        QTest::keyClicks(tab->editor(), "x");
        QCOMPARE(tab->editor()->error_line(), 0);
        // Clicking the traceback goes to the line.
        emit s.window.findChild<OutputPanel*>()->location_chosen(tab->python_name(), 2);
        QCOMPARE(tab->editor()->textCursor().blockNumber(), 1);
    }

    void script_shortcuts() {
        Scripts s;
        if (!s.python()) QSKIP("No Python to run scripts with");
        s.window.findChild<QDockWidget*>("scripts")->show();
        s.window.show();
        s.window.activateWindow();
        QVERIFY(QTest::qWaitForWindowActive(&s.window));
        s.run("x = 3\nprint('whole')\n");
        ScriptTab* tab = s.window.findChild<ScriptsPanel*>()->current();
        tab->editor()->setFocus();
        QSignalSpy ended(s.host, &ScriptHost::finished);
        const auto press = [&](int key, Qt::KeyboardModifiers with) {
            s.window.findChild<OutputPanel*>()->clear();
            QTest::keyClick(tab->editor(), static_cast<Qt::Key>(key), with);
        };
        press(Qt::Key_Return, Qt::ControlModifier);
        QTRY_COMPARE_WITH_TIMEOUT(ended.count(), 1, 20000);
        QVERIFY(s.output().contains("whole\n"));
        tab->editor()->setPlainText("if True:\n    x * 2\n");
        tab->editor()->go_to_line(2);
        press(Qt::Key_Return, Qt::ShiftModifier);
        QTRY_COMPARE_WITH_TIMEOUT(ended.count(), 2, 20000);
        QVERIFY2(s.output().endsWith("6\n"), qPrintable(s.output()));
        QCOMPARE(tab->editor()->toPlainText(), QString("if True:\n    x * 2\n"));
        QVERIFY(!tab->find_bar()->isVisible());
        press(Qt::Key_F, Qt::ControlModifier);
        QVERIFY(tab->find_bar()->isVisible());

        // Ctrl+S saves the script while it is being edited, and the study otherwise.
        QTemporaryDir folder;
        tab->store(folder.filePath("a.py"));
        tab->editor()->setFocus();
        tab->editor()->setPlainText("y = 1\n");
        press(Qt::Key_S, Qt::ControlModifier);
        QFile f(folder.filePath("a.py"));
        QVERIFY(f.open(QIODevice::ReadOnly));
        QCOMPARE(f.readAll(), QByteArray("y = 1\n"));
    }

    void results_from_scripts() {
        if (!Scripts::python()) QSKIP("No Python to run scripts with");
        Scripts s;
        s.run("import vail\nt = vail.Table(('name', 'amps'), [('b, 1', 2.5), ('a', None), ('c', 1234.56789), ('d', 10)])\n"
              "vail.view.show(t, 'Mine')\nvail.view.show(t, 'Mine')\n");
        QCOMPARE(s.status, ScriptHost::Status::Finished);
        auto* results = s.window.findChild<ResultsPanel*>();
        QCOMPARE(results->names(), (QStringList{"Mine", "Mine"})); // two from one script are both kept
        s.run("import vail\nvail.view.show(vail.Table(('name', 'amps'), [('b, 1', 2.5), ('a', None), ('c', 1234.56789), ('d', 10)]), 'Mine')\n");
        QCOMPARE(results->names().size(), 2); // the next script replaces the first

        auto* table = qobject_cast<TableView*>(results->current());
        QVERIFY(table);
        auto* view = table->findChild<QTableView*>();
        const auto order = [&] {
            QString all;
            for (int r = 0; r < view->model()->rowCount(); ++r) all += view->model()->index(r, 0).data().toString().left(1);
            return all;
        };
        QCOMPARE(order(), "bacd");
        view->sortByColumn(1, Qt::AscendingOrder);
        QCOMPARE(order(), "bdca"); // by number, and the empty one last
        view->sortByColumn(1, Qt::DescendingOrder);
        QCOMPARE(order(), "cdba");
        QCOMPARE(view->model()->index(0, 1).data().toString(), "1234.6");
        QCOMPARE(table->copied_text(), "name\tamps\nc\t1234.56789\nd\t10\nb, 1\t2.5\na\t\n");
        QTemporaryDir folder;
        table->set_filter("B,");
        QCOMPARE(table->rows_shown(), 1);
        table->save(folder.filePath("t.csv"));
        QFile file(folder.filePath("t.csv"));
        QVERIFY(file.open(QIODevice::ReadOnly));
        QCOMPARE(file.readAll(), QByteArray("\xEF\xBB\xBFname,amps\r\n\"b, 1\",2.5\r\n"));

        QPixmap picture(400, 200);
        picture.fill(Qt::red);
        QByteArray png;
        QBuffer buffer(&png);
        QVERIFY(buffer.open(QIODevice::WriteOnly) && picture.save(&buffer, "PNG"));
        results->show_plot("Red", png, "<svg/>");
        auto* plot = qobject_cast<PlotView*>(results->current());
        QVERIFY(plot && plot->fitted());
        plot->zoom_by(2.0);
        QVERIFY(!plot->fitted());
        plot->zoom_by(0.01);
        QVERIFY(plot->fitted());
        plot->save(folder.filePath("p.svg"));
        QCOMPARE(QFileInfo(folder.filePath("p.svg")).size(), 6);
    }

    void completion() {
        Scripts s;
        if (!s.python() || !QFile::exists(QDir(ScriptHost::package_folder()).filePath("_libraries/unpacked"))) QSKIP("Completion was not built");
        s.window.findChild<QDockWidget*>("scripts")->show();
        s.window.show();
        s.window.activateWindow();
        QVERIFY(QTest::qWaitForWindowActive(&s.window));
        ScriptTab* tab = s.window.findChild<ScriptsPanel*>()->new_script(); // import vail, study = vail.study
        ScriptEditor* e = tab->editor();
        auto* assist = e->findChild<ScriptAssist*>();
        e->setFocus();
        const auto last_line = [e] { return e->toPlainText().section('\n', -1); };
        const auto wait_for = [assist](const QStringList& wanted) {
            if (QTest::qWaitFor([&] { return assist->listed() == wanted; }, 20000)) return true;
            qWarning() << "listed" << assist->listed();
            return false;
        };

        QTest::keyClicks(e, "study.fault_c");
        QVERIFY(QTest::qWaitFor([&] { return e->toPlainText().endsWith("fault_c") && assist->listed() == QStringList{"fault_cases"}; }, 20000));
        QTest::keyClick(e, Qt::Key_Tab);
        QCOMPARE(last_line(), QString("study.fault_cases"));
        QVERIFY(!assist->list_visible());
        e->undo(); // one step
        QCOMPARE(last_line(), QString("study.fault_c"));

        // Names in the open study, found by any part of them. The closing quote and bracket stay.
        e->setPlainText("import vail\nstudy = vail.study\n");
        e->moveCursor(QTextCursor::End);
        QTest::keyClicks(e, "study.lines[\"ckt");
        QVERIFY(wait_for({"LINE_2_3_CKT1", "LINE_2_3_CKT2"}));
        QTest::keyClick(e, Qt::Key_Down);
        QTest::keyClick(e, Qt::Key_Return);
        QCOMPARE(last_line(), QString("study.lines[\"LINE_2_3_CKT2\"]"));
        // After a change in the window, the new name is offered.
        Study renamed = s.window.document().study();
        renamed.network.lines_mut()[0].name = "North tie";
        s.window.document().commit("Rename", std::move(renamed));
        e->setPlainText("import vail\nstudy = vail.study\n");
        e->moveCursor(QTextCursor::End);
        QTest::keyClicks(e, "study.lines[\"nort");
        QVERIFY(wait_for({"North tie"}));
        QTest::keyClick(e, Qt::Key_Escape);
        QVERIFY(!assist->list_visible());

        // Enter after a complete word is a new line, not a completion.
        e->setPlainText("import vail\n");
        e->moveCursor(QTextCursor::End);
        QTest::keyClicks(e, "vail.view.select");
        QVERIFY(wait_for({"select", "selected"}));
        QTest::keyClick(e, Qt::Key_Return);
        QCOMPARE(e->toPlainText(), QString("import vail\nvail.view.select\n"));

        QTest::keyClicks(e, "vail.study.fault(1, ");
        QVERIFY(QTest::qWaitFor([&] { return assist->hint_text().contains("<b>type: FaultType"); }, 20000));
        QTest::keyClick(e, Qt::Key_Escape);
        QVERIFY(assist->hint_text().isEmpty());

        // Mistakes are underlined, and the marks go away when they are put right.
        e->setPlainText("import vail\nvail.study.buses[1].base_kvv\n");
        QVERIFY(QTest::qWaitFor([&] { return e->problem_at(36).contains("'base_kv'"); }, 20000));
        QVERIFY(e->problem_at(20).isEmpty());
        e->setPlainText("import vail\nvail.study.buses[1].base_kv\n");
        QTest::qWait(1200);
        QVERIFY(e->problem_at(36).isEmpty());

        // Go to a definition in this script, then one in vail, which opens for reading only.
        e->setPlainText("import vail\ndef mine(): pass\nmine()\nvail.study.copy()\n");
        e->go_to_line(3);
        e->moveCursor(QTextCursor::StartOfLine);
        QTest::keyClick(e, Qt::Key_F12);
        QVERIFY(QTest::qWaitFor([&] { return e->textCursor().blockNumber() == 1; }, 20000));
        e->go_to_line(4);
        QTextCursor c = e->textCursor();
        c.setPosition(e->document()->findBlockByNumber(3).position() + 12);
        e->setTextCursor(c);
        QTest::keyClick(e, Qt::Key_F12);
        auto* panel = s.window.findChild<ScriptsPanel*>();
        QVERIFY(QTest::qWaitFor([&] { return panel->current() != tab; }, 20000));
        QCOMPARE(panel->current()->title(), QString("_study.py"));
        QVERIFY(panel->current()->editor()->isReadOnly());
        const QString source = panel->current()->editor()->toPlainText();
        QTest::keyClicks(panel->current()->editor(), "x(");
        QTest::keyClick(panel->current()->editor(), Qt::Key_Return);
        QCOMPARE(panel->current()->editor()->toPlainText(), source);

        // The console knows what the script defined.
        panel->close(panel->current());
        auto* console = s.window.findChild<OutputPanel*>()->console();
        s.window.findChild<QDockWidget*>("output")->show();
        console->setFocus();
        QTest::keyClicks(console, "min");
        auto* help = console->findChild<ScriptAssist*>();
        QVERIFY(QTest::qWaitFor([&] { return help->listed() == QStringList({"min", "mine"}); }, 20000));
        QTest::keyClick(console, Qt::Key_Down);
        QTest::keyClick(console, Qt::Key_Tab);
        QCOMPARE(console->toPlainText(), QString("mine"));
    }

    void renumbering_a_bus() {
        Study s{benchmarks::create_aspen_benchmark_6bus(), {}, {}};
        Ref r{Kind::Bus, 6};
        EquipmentDialog dialog(s, r, false);
        field(dialog, "Number")->setText("600");
        dialog.accept();
        QCOMPARE(r.id, 600);
        QCOMPARE(s.network.lines()[3].bus_from, 600);
    }

    void coordination_shows_the_engines_times() {
        Coordination c;
        QCOMPARE(c.plot->curves().size(), 4u); // the phase element of every relay
        const auto& study = c.doc().study();
        for (const double percent : {10.0, 50.0, 90.0}) {
            emit c.scene->fault_requested({Kind::Line, 1}, percent);
            const auto seen = protection::ProtectionEngine::evaluate_relays(study.network, study.relay_groups, *c.scene->fault());
            int operating = 0;
            for (const Curve& curve : c.plot->curves()) {
                const auto& ev = seen[static_cast<std::size_t>(curve.ref.relay - 1)];
                const auto op = std::find_if(ev.element_ops.begin(), ev.element_ops.end(), [&](const auto& o) { return o.element_id == curve.ref.element; });
                QVERIFY(op != ev.element_ops.end());
                QCOMPARE(curve.fault_sec().has_value(), op->relay_operate_time_sec.has_value());
                if (!curve.fault_sec()) continue;
                ++operating;
                QVERIFY(std::abs(*curve.fault_sec() - *op->relay_operate_time_sec) < 1e-9);
            }
            QVERIFY(operating >= 2);
        }
        c.trigger("Clear &Results");
        QVERIFY(!c.curve().fault_sec());
    }

    void damage_curves_on_the_chart() {
        Coordination c;
        QVERIFY(c.plot->damage().empty());
        // Entering the data through the menu opens the dialog at the right page, and the curve is drawn.
        const auto enter = [&](std::vector<QString> values) {
            QTimer::singleShot(0, &c.window, [values] {
                auto* dialog = dynamic_cast<EquipmentDialog*>(QApplication::activeModalWidget());
                if (!dialog) return;
                auto* tabs = dialog->findChild<QTabWidget*>();
                std::size_t i = 0;
                if (tabs->tabText(tabs->currentIndex()) == "Damage Curve") {
                    for (QLineEdit* e : tabs->currentWidget()->findChildren<QLineEdit*>()) {
                        if (e->objectName() != "qt_spinbox_lineedit" && i < values.size()) e->setText(values[i++]);
                    }
                }
                dialog->accept();
            });
        };
        const Ref gsu{Kind::Transformer2W, 1}, line{Kind::Line, 1};
        enter({"60"});
        c.panel->show_damage(gsu, true);
        emit c.panel->damage_data_wanted(gsu);
        QCOMPARE(c.doc().study().network.transformers_2w()[0].self_cooled_mva, 60.0);
        QCOMPARE(c.plot->damage().size(), 1u);

        enter({"336.4", "75", "200"});
        c.panel->show_damage(line, true);
        emit c.panel->damage_data_wanted(line);
        QCOMPARE(c.doc().study().network.lines()[0].conductor_limit_c, 200.0);
        QCOMPARE(c.plot->damage().size(), 2u);

        // The time is for the solver's own current, at whatever voltage the chart has.
        emit c.scene->fault_requested(line, 5.0);
        const auto& net = c.doc().network();
        const auto amps = protection::branch_fault_amps(net, *c.scene->fault(), {Kind::Line, 1});
        const auto curve = protection::damage_curve(net, {Kind::Line, 1});
        bool found = false;
        for (const DamageLine& d : c.plot->damage()) {
            if (d.branch != line) continue;
            found = true;
            QVERIFY(d.amps && amps);
            QCOMPARE(d.fault_sec, protection::damage_time_sec(*curve, *amps));
        }
        QVERIFY(found);
        c.panel->show_damage(line, false);
        QCOMPARE(c.plot->damage().size(), 1u);
        c.doc().undo_stack().undo();
        c.doc().undo_stack().undo();
        QVERIFY(c.plot->damage().empty());
    }

    void dragging_a_curve_changes_the_relay() {
        Coordination c;
        const auto power = [&] { return c.scene->fault() != nullptr; };
        const Real dial = c.element().time_dial;
        const Real amps = 5.0 * c.element().pickup_sec_amps * c.curve().ct_ratio;
        const Real now = *c.element().compute_curve_time_sec(5.0);
        const QPointF on = c.plot->to_screen(amps, now);
        const auto back = c.plot->from_screen(on);
        QVERIFY(std::abs(back.amps / amps - 1.0) < 1e-9 && std::abs(back.seconds / now - 1.0) < 1e-9);

        // All four curves lie on top of each other, so choose one first. Then drag it to twice the time.
        c.panel->select(c.phase);
        c.relays->select(c.phase);
        c.drag(on, c.plot->to_screen(amps, 2.0 * now));
        QVERIFY(std::abs(c.element().time_dial - 2.0 * dial) < 0.02);
        QVERIFY(power()); // the fault stays on screen
        QCOMPARE(c.doc().undo_stack().undoText(), QString("Change Time Dial"));
        QVERIFY(std::abs(*c.curve().fault_sec() - *protection::operate_time_sec(c.element(), *c.curve().amps / c.curve().ct_ratio)) < 1e-12);
        QCOMPARE(c.field<QLineEdit>("Time dial")->text().toDouble(), c.element().time_dial);

        // The grip on the axis moves the pickup.
        const Real pickup = c.element().pickup_sec_amps;
        const QPointF grip = c.plot->pickup_grip(c.curve()) - QPointF(0, 5);
        c.drag(grip, {c.plot->to_screen(1.5 * pickup * c.curve().ct_ratio, 1.0).x(), grip.y()});
        QVERIFY(std::abs(c.element().pickup_sec_amps - 1.5 * pickup) < 0.02);

        // Escape gives up a drag, and undo takes back the others.
        c.drag(c.plot->pickup_grip(c.curve()) - QPointF(0, 5), grip, false);
        QTest::keyClick(c.plot, Qt::Key_Escape);
        c.mouse(QEvent::MouseButtonRelease, grip, Qt::LeftButton, Qt::NoButton);
        QCOMPARE(c.doc().undo_stack().count(), 2);
        QVERIFY(std::abs(c.curve().element.pickup_sec_amps - 1.5 * pickup) < 0.02);
        c.doc().undo_stack().undo();
        c.doc().undo_stack().undo();
        QCOMPARE(c.element().time_dial, dial);
        QCOMPARE(c.element().pickup_sec_amps, pickup);
        QVERIFY(!c.doc().modified());
    }

    void relay_settings_can_be_typed() {
        Coordination c;
        c.relays->select(c.phase);
        c.type("Pickup", "6.25");
        QCOMPARE(c.element().pickup_sec_amps, 6.25);
        for (const char* bad : {"abc", "-1", ""}) c.type("Pickup", bad);
        QCOMPARE(c.element().pickup_sec_amps, 6.25);
        QCOMPARE(c.field<QLineEdit>("Pickup")->text(), QString("6.25"));
        QCOMPARE(c.doc().undo_stack().count(), 1);
        emit c.field<QLineEdit>("Time dial")->editingFinished(); // leaving a field alone changes nothing
        QCOMPARE(c.doc().undo_stack().count(), 1);

        // Rows come and go with what they belong to.
        QVERIFY(!c.field<QLineEdit>("Instant pickup"));
        c.field<QCheckBox>("Instantaneous")->setChecked(true);
        QCoreApplication::processEvents();
        c.type("Instant pickup", "30");
        QVERIFY(c.element().inst_enabled);
        QCOMPARE(c.element().inst_pickup_sec_amps, 30.0);

        // An element keeps its curve when it is renamed, and no two share a name.
        c.type("name", "67N");
        QCOMPARE(c.element().id, std::string("67P"));
        c.type("name", "51P");
        QCOMPARE(c.element().id, std::string("51P"));
        QCOMPARE(c.plot->curves().size(), 4u);
        QCOMPARE(c.relays->selected()->element, std::string("51P"));

        // Ohms change with their unit, the zone does not.
        c.relays->select({1, RelayRef::Part::Zone, "Z1P"});
        c.panel->select({1, RelayRef::Part::Zone, "Z1P"});
        const auto zone = [&] { return c.doc().study().relay_groups[0].distance_zones[0]; };
        const Real reach = zone().reach_ohms;
        const auto before = c.window.coordination_window().findChild<ReachPlot*>()->contents().zones[0].outline[0];
        auto* units = c.field<QComboBox>("Ohms are");
        units->setCurrentIndex(1);
        emit units->activated(1);
        QVERIFY(!zone().in_primary_ohms);
        QVERIFY(std::abs(zone().reach_ohms - reach * 160.0 / 1200.0) < 1e-9);
        QVERIFY(std::abs(c.window.coordination_window().findChild<ReachPlot*>()->contents().zones[0].outline[0] - before) < 1e-9);
    }

    void blinders_keep_load_out() {
        Coordination c;
        const auto zones = [&] { return c.doc().study().relay_groups[0].distance_zones; };
        const auto reach = [&] { return c.window.coordination_window().findChild<ReachPlot*>()->contents().zones[0].outline; };
        c.relays->select({1, RelayRef::Part::Zone, "Z1P"});
        c.panel->select({1, RelayRef::Part::Zone, "Z1P"});
        const auto widest = [&] {
            Real most = 0.0;
            for (const Complex z : reach()) most = std::max(most, z.real());
            return most;
        };
        const Real before = widest();
        const auto pick = [&](const char* text) {
            auto* box = c.field<QComboBox>("Block load with");
            box->setCurrentText(text);
            emit box->activated(box->currentIndex());
            QCoreApplication::processEvents();
        };
        auto* plot = c.window.coordination_window().findChild<ReachPlot*>();
        auto* button = c.window.coordination_window().findChild<QToolButton*>("blinders");
        QVERIFY(!button->isEnabled()); // nothing is blocked yet
        QVERIFY(!c.field<QLineEdit>("Right blinder") && !c.field<QLineEdit>("Load above"));
        pick("Blinders");
        QVERIFY(zones()[0].load_encroachment_enabled && zones()[0].load_blocking == protection::LoadBlocking::Blinders);
        QCOMPARE(widest(), before); // nothing is cut off until there are ohms
        c.type("Right blinder", "2");
        c.type("Left blinder", "3");
        c.type("Blinder angle", "90");
        QVERIFY(std::abs(widest() - 2.0) < 1e-9 && before > 2.0); // and the chart shows it

        // The button switches between that and the whole zone with its blinders.
        QVERIFY(button->isEnabled() && !plot->blinders_shown());
        const auto& z1 = plot->contents().zones[0];
        QCOMPARE(z1.limits.size(), 2u);
        QCOMPARE(std::max_element(z1.whole.begin(), z1.whole.end(), [](Complex a, Complex b) { return a.real() < b.real(); })->real(), before);
        plot->resize(600, 600);
        const QImage shape = plot->grab().toImage();
        const QPointF at = plot->to_screen({0.0, 5.0});
        button->click();
        QVERIFY(plot->blinders_shown());
        QVERIFY(plot->grab().toImage() != shape);
        QCOMPARE(plot->to_screen({0.0, 5.0}), at); // without moving the view
        button->click();
        QCOMPARE(plot->grab().toImage(), shape);

        // The same for every zone, in one step.
        const int steps = c.doc().undo_stack().count();
        c.window.findChild<QPushButton*>("share_load_blocking")->click();
        for (const auto& z : zones()) QVERIFY(z.load_encroachment_enabled && z.blinder_right_ohms == 2.0 && z.blinder_left_ohms == 3.0 && z.blinder_angle_deg == 90.0);
        QCOMPARE(c.doc().undo_stack().count(), steps + 1);

        pick("Load area");
        QVERIFY(c.field<QLineEdit>("Load above") && !c.field<QLineEdit>("Right blinder"));
        pick("Nothing");
        QVERIFY(!zones()[0].load_encroachment_enabled && zones()[0].blinder_right_ohms == 2.0); // kept for later
        QCOMPARE(widest(), before);
    }

    void elements_enable_each_other() {
        Coordination c;
        const auto relay = [&]() -> const protection::RelayGroup& { return c.doc().study().relay_groups[0]; };
        const auto zone = [&](const std::string& id) { return *find_element(relay().distance_zones, id); };
        const RelayRef z2{1, RelayRef::Part::Zone, "Z2P"};
        const auto choose = [&](const QString& name) {
            auto* box = c.field<QComboBox>("Enabled by");
            const int at = box->findText(name);
            if (at < 0) return false;
            box->setCurrentIndex(at);
            emit box->activated(at);
            QCoreApplication::processEvents();
            return true;
        };
        c.relays->select(z2);
        QCOMPARE(c.field<QComboBox>("Enabled by")->currentText(), QString("Always on"));
        QCOMPARE(c.field<QComboBox>("Enabled by")->itemText(1), QString("67P")); // currents first for a zone
        QVERIFY(choose("67P"));
        QCOMPARE(zone("Z2P").enabled_by, std::string("67P"));
        QCOMPARE(c.doc().undo_stack().count(), 1);

        // The other way around would be a ring, so it is not in the list. An overcurrent has the zones first.
        c.relays->select(c.phase);
        QCOMPARE(c.field<QComboBox>("Enabled by")->itemText(1), QString("Z1P"));
        QVERIFY(!choose("Z2P"));

        // Without a trip there is no curve to set or draw, only a pickup.
        const auto drawn = c.plot->curves().size();
        c.field<QCheckBox>("Trips the breaker")->setChecked(false);
        QCoreApplication::processEvents();
        QVERIFY(!c.element().trips);
        QVERIFY(c.field<QLineEdit>("Pickup") && !c.field<QComboBox>("Curve") && !c.field<QLineEdit>("Time dial"));
        QCOMPARE(c.plot->curves().size(), drawn - 1);

        // With a pickup above the fault, the zone is held back. The list says so.
        auto* tree = c.relays->findChild<QTreeWidget*>("relays");
        const auto row = [&](const QString& name) {
            QTreeWidgetItem* top = tree->topLevelItem(0);
            for (int i = 0; i < top->childCount(); ++i) {
                if (top->child(i)->text(0) == name) return top->child(i);
            }
            return top;
        };
        c.type("Pickup", "0.1");
        QCOMPARE(row("67P")->text(2), QString("picks up"));
        c.type("Pickup", "900");
        QVERIFY(row("67P")->text(2).isEmpty());
        for (const auto& z : relay().distance_zones) {
            if (z.enabled_by.empty()) QVERIFY(row(QString::fromStdString(z.id))->text(2) != "held back");
        }
        QVERIFY(row("Z2P")->text(1).contains("with 67P"));

        // Names are followed, and deleting what enables releases the rest.
        c.type("name", "FD");
        QCOMPARE(zone("Z2P").enabled_by, std::string("FD"));
        QCOMPARE(c.relays->selected()->element, std::string("FD"));
        c.relays->delete_selected();
        QVERIFY(zone("Z2P").enabled_by.empty());
        QVERIFY(c.window.statusBar()->currentMessage().contains("Z2P"));
        c.doc().undo_stack().undo();
        QCOMPARE(zone("Z2P").enabled_by, std::string("FD"));
    }

    void settings_without_effect_are_locked() {
        Coordination c;
        const auto choose = [&](const QString& label, const QString& name) {
            auto* box = c.field<QComboBox>(label);
            const int at = box ? box->findText(name) : -1;
            if (at < 0) return false;
            box->setCurrentIndex(at);
            emit box->activated(at);
            QCoreApplication::processEvents();
            return true;
        };
        // Reach behind is only for a circle that looks both ways. One that is set can always be taken out.
        c.relays->select({1, RelayRef::Part::Zone, "Z1P"});
        QVERIFY(!c.field<QLineEdit>("Reach behind")->isEnabled() && c.field<QLineEdit>("Reach behind")->toolTip().contains("Both"));
        QVERIFY(choose("Direction", "Both"));
        auto* behind = c.field<QLineEdit>("Reach behind");
        QVERIFY(behind->isEnabled());
        behind->setText("2");
        emit behind->editingFinished();
        QCoreApplication::processEvents();
        QVERIFY(choose("Direction", "Forward, into the branch"));
        QVERIFY(c.field<QLineEdit>("Reach behind")->isEnabled());

        // A ground element can compare with the current in a neutral.
        const Ref t1{Kind::Transformer2W, 1};
        End neutral = End::First;
        for (const End end : protection::ends_of(c.doc().network(), t1)) if (is_neutral(end)) neutral = end;
        QVERIFY(is_neutral(neutral));
        c.relays->add_relay(t1, neutral);
        const auto& groups = c.doc().study().relay_groups;
        const int in_neutral = groups.back().id;
        const QString name = "Current in " + QString::fromStdString(groups.back().name);
        c.relays->select({1, RelayRef::Part::Overcurrent, "67N"});
        QVERIFY(choose("Compares with", name));
        const auto ground = [&] { return *find_element(c.doc().study().relay_groups[0].oc_elements, "67N"); };
        QVERIFY(ground().polarization == protection::PolarizationMethod::DualPolarized && ground().polarizing_relay_group_id == in_neutral);
        QVERIFY(choose("Compares with", "Voltage (3V0)"));
        QVERIFY(ground().polarization == protection::PolarizationMethod::ZeroSeqVoltage && ground().polarizing_relay_group_id == -1);
        c.relays->select(c.phase);
        QVERIFY(!c.field<QComboBox>("Compares with"));
    }

    void relays_in_a_neutral_and_on_three_windings() {
        Coordination c;
        auto s = c.doc().study();
        Transformer3W x;
        x.name = "T3";
        x.bus_primary = 4;
        x.bus_secondary = 3;
        x.bus_tertiary = 1;
        const int id = s.network.add_transformer_3w(x);
        vail::diagram::place_missing(s.network);
        c.doc().commit("3W", s, Document::Change::Network);
        const Ref t3{Kind::Transformer3W, id};
        for (const End end : protection::ends_of(c.doc().network(), t3)) c.relays->add_relay(t3, end);
        const auto& groups = c.doc().study().relay_groups;
        QCOMPARE(groups.size(), 9u); // three windings, two of them grounded
        std::set<std::pair<int, int>> places;
        for (const End end : protection::ends_of(c.doc().network(), t3)) {
            const auto* mark = c.scene->mark({t3, end});
            QVERIFY(mark && mark->isVisible());
            places.insert({qRound(mark->pos().x()), qRound(mark->pos().y())});
        }
        QCOMPARE(places.size(), 5u);

        // The last one is in a neutral, where an element measures 3I0 and there are no zones.
        QVERIFY(is_neutral(groups.back().end));
        QVERIFY(terminal_text(c.doc().study(), {t3, groups.back().end}).contains("neutral"));
        c.relays->add_element(RelayRef::Part::Overcurrent);
        const auto& e = c.doc().study().relay_groups.back().oc_elements.at(0);
        QCOMPARE(e.id, std::string("51N"));
        QCOMPARE(e.quantity, protection::OCQuantity::NeutralResidual3I0);
    }

    void each_winding_has_the_color_of_its_voltage() {
        // A picture of the scene at a zoom, and whether a color is somewhere near a place.
        const auto near = [](QGraphicsScene& scene, QPointF at, Real half, Real zoom, const QColor& color) {
            QImage image(QSize(qRound(2.0 * half * zoom), qRound(2.0 * half * zoom)), QImage::Format_RGB32);
            image.fill(Qt::white);
            QPainter p(&image);
            p.scale(zoom, zoom);
            p.translate(QPointF(half, half) - at);
            for (QGraphicsItem* it : scene.items()) {
                if (!dynamic_cast<EquipmentItem*>(it)) continue;
                p.save();
                p.translate(it->pos());
                it->paint(&p, nullptr, nullptr);
                p.restore();
            }
            p.end();
            for (int y = 0; y < image.height(); ++y) {
                for (int x = 0; x < image.width(); ++x) {
                    const QColor c = image.pixelColor(x, y);
                    if (std::abs(c.red() - color.red()) + std::abs(c.green() - color.green()) + std::abs(c.blue() - color.blue()) < 12) return true;
                }
            }
            return false;
        };
        Coordination c;
        c.scene->clearSelection();
        const auto& colors = ThemeManager::instance().current().diagram;
        const Ref gsu{Kind::Transformer2W, 1}; // grounded wye at 138 kV, delta at 13.8 kV
        const auto& x = c.doc().network().transformers_2w()[0];
        const QColor high = colors.voltage_color(c.doc().network().bus_by_id(x.bus_primary).base_kv);
        const QColor low = colors.voltage_color(c.doc().network().bus_by_id(x.bus_secondary).base_kv);
        QVERIFY(low != high);
        const study::StudyTerminal neutral{gsu, End::FirstNeutral};
        DrawContext ctx;
        ctx.network = &c.doc().network();
        for (const auto& [id, lane] : diagram::choose_lanes(*ctx.network).transformers) ctx.lanes[{Kind::Transformer2W, id}] = lane;
        const auto first = mark_place(ctx, {gsu, End::First}), second = mark_place(ctx, {gsu, End::Second}), ground = mark_place(ctx, neutral);
        QVERIFY(first && second && ground);
        for (const auto& [end, own, other] : {std::tuple{first, high, low}, {second, low, high}}) {
            const QPointF at = end->at + end->out * 8.0; // clear of the bus
            QVERIFY(near(*c.scene, at, 4.0, 4.0, own) && !near(*c.scene, at, 4.0, 4.0, other));
        }

        // The neutral is there without a relay, and hidden from far away. With a relay, it stays.
        QVERIFY(near(*c.scene, ground->at, 3.0, 4.0, high));
        QVERIFY(c.scene->item(gsu)->contains(ground->at));
        const auto at_it = c.scene->end_near(gsu, ground->at);
        QVERIFY(at_it && *at_it == neutral);
        QVERIFY(!near(*c.scene, ground->at, 4.0, 0.5, high));
        c.relays->add_relay(gsu, End::FirstNeutral);
        c.scene->clearSelection();
        QVERIFY(c.scene->mark(neutral));
        QImage far(8, 8, QImage::Format_RGB32);
        far.fill(Qt::white);
        QPainter p(&far);
        p.scale(0.5, 0.5);
        p.translate(QPointF(8, 8) - ground->at);
        c.scene->item(gsu)->paint(&p, nullptr, nullptr);
        p.end();
        bool drawn = false;
        for (int i = 0; i < 64; ++i) drawn = drawn || far.pixelColor(i % 8, i / 8) != QColor(Qt::white);
        QVERIFY(drawn);
    }

    void relays_can_be_added_and_deleted() {
        Coordination c;
        const auto& groups = [&]() -> const std::vector<protection::RelayGroup>& { return c.doc().study().relay_groups; };
        c.scene->select({{Kind::Line, 4}});
        c.relays->add_relay({Kind::Line, 4}, End::Second);
        QCOMPARE(groups().size(), 5u);
        c.relays->add_element(RelayRef::Part::Overcurrent);
        const auto& ratios = groups().back().oc_elements[0].transformers;
        QCOMPARE(ratios.vt_primary_kv_ll, 138.0); // known from the bus
        QCOMPARE(ratios.ct_primary_amps, 0.0);    // not known
        c.type("CT primary", "1200");
        c.relays->add_element(RelayRef::Part::Zone);
        const auto& added = groups().back();
        QCOMPARE(added.oc_elements[0].pickup_sec_amps, 0.0);
        QCOMPARE(added.distance_zones[0].transformers.ct_primary_amps, 1200.0); // like the element before it
        QCOMPARE(added.distance_zones[0].reach_ohms, 0.0);
        QVERIFY(std::abs(added.distance_zones[0].line_angle_deg - 81.87) < 0.01);
        QVERIFY(std::abs(added.distance_zones[0].k0_factor - Complex(2.0 / 3.0, 0.0)) < 1e-9);
        (void)io::JsonModelIO::from_json_string(io::JsonModelIO::to_json_string(c.doc().study())); // can be saved and read

        c.relays->delete_selected(); // the zone
        QVERIFY(groups().back().distance_zones.empty());
        c.relays->select({4, RelayRef::Part::Relay, {}});
        c.relays->delete_selected();
        QCOMPARE(groups().size(), 4u);
        QCOMPARE(groups()[2].pilot_scheme.remote_relay_group_id, -1); // it was the other end of this one
        while (c.doc().undo_stack().canUndo()) c.doc().undo_stack().undo();
        QCOMPARE(groups().size(), 4u);
        QCOMPARE(groups()[2].pilot_scheme.remote_relay_group_id, 4);

        // Deleting the line deletes its relays and their curves.
        c.scene->select({{Kind::Line, 1}});
        c.scene->delete_selected();
        QCOMPARE(groups().size(), 2u);
        QCOMPARE(c.plot->curves().size(), 2u);
        c.window.load_sample({benchmarks::create_ieee14_protection_benchmark(), {}, {}});
        QVERIFY(c.plot->curves().empty());
        QVERIFY(!c.relays->selected() && !c.panel->selected());
    }

    void every_relay_has_its_own_ratios() {
        Coordination c;
        const auto rg = [&]() -> const protection::RelayGroup& { return c.doc().study().relay_groups[0]; };
        c.relays->select(c.phase);
        const Real before = c.curve().ct_ratio;
        c.type("CT primary", "1600");
        QCOMPARE(c.curve().ct_ratio, 2.0 * before);
        QCOMPARE(rg().oc_elements[1].transformers.ct_primary_amps, 800.0);
        QCOMPARE(rg().distance_zones[0].transformers.ct_primary_amps, 800.0);
        for (auto* b : c.relays->findChildren<QPushButton*>()) {
            if (b->text() == "Use for All at This Breaker" && !b->signalsBlocked()) {
                b->click();
                break;
            }
        }
        QCOMPARE(rg().oc_elements[1].transformers.ct_primary_amps, 1600.0);
        QCOMPARE(rg().distance_zones[3].transformers.ct_primary_amps, 1600.0);
        QCOMPARE(c.doc().study().relay_groups[1].oc_elements[0].transformers.ct_primary_amps, 800.0); // another breaker

        // Settings are in a window of their own, which goes away with the element.
        QWidget* settings = c.field<QLineEdit>("CT primary")->window();
        QVERIFY(settings != &c.window && !settings->isVisible());
        auto* tree = c.relays->findChild<QTreeWidget*>();
        emit tree->itemDoubleClicked(tree->currentItem(), 0);
        QVERIFY(settings->isVisible());
        settings->close();
        emit c.plot->opened(c.phase); // a curve opens them too, in front of its own window
        QVERIFY(settings->isVisible() && settings->windowHandle()->transientParent() == c.window.coordination_window().windowHandle());
        const Real dial = rg().oc_elements[0].time_dial;
        auto* edit = c.field<QLineEdit>("Time dial");
        edit->setFocus();
        edit->selectAll();
        QTest::keyClicks(edit, "2.5");
        QTest::keyClick(edit, Qt::Key_Return);
        QVERIFY(dial != 2.5);
        QCOMPARE(rg().oc_elements[0].time_dial, 2.5);
        QVERIFY(settings->isVisible());

        // The breaker has a dialog of its own.
        c.relays->select({1, RelayRef::Part::Relay, {}});
        QVERIFY(!settings->isVisible() && !c.field<QLineEdit>("CT primary") && !c.field<QLineEdit>("Breaker time"));
        const int steps = c.doc().undo_stack().count();
        fill_in_dialog<RelayGroupDialog>(c.window, [](RelayGroupDialog&) {}, [&] { emit c.relays->group_wanted(1); });
        QCOMPARE(c.doc().undo_stack().count(), steps); // nothing was changed
        fill_in_dialog<RelayGroupDialog>(c.window, [](RelayGroupDialog& d) {
            for (QLineEdit* e : d.findChildren<QLineEdit*>()) {
                if (e->text() == "0.05") e->setText("0.033");
            }
            auto* scheme = d.findChild<QComboBox*>("scheme");
            scheme->setCurrentIndex(scheme->findData(static_cast<int>(protection::PilotSchemeType::DCB)));
        }, [&] { emit c.relays->group_wanted(1); });
        QCOMPARE(rg().breaker_interrupt_time_sec, 0.033);
        QVERIFY(rg().pilot_scheme.scheme_type == protection::PilotSchemeType::DCB);
        QCOMPARE(rg().pilot_scheme.remote_relay_group_id, 2);
        // What an element does in the scheme.
        const auto zone2 = [&]() -> const protection::DistanceZone& {
            return *std::ranges::find_if(rg().distance_zones, [](const auto& z) { return z.id.find("Z2") != std::string::npos; });
        };
        c.relays->select({1, RelayRef::Part::Zone, zone2().id});
        auto* role = c.field<QComboBox>("In the scheme");
        QVERIFY(role && role->itemText(0).contains("overreaching"));
        role->setCurrentIndex(role->findData(static_cast<int>(protection::PilotRole::Blocking)));
        emit role->activated(role->currentIndex());
        QVERIFY(zone2().pilot_role == protection::PilotRole::Blocking);
        c.doc().undo_stack().undo();
        c.doc().undo_stack().undo();
        QCOMPARE(rg().breaker_interrupt_time_sec, 0.05);
    }

    void relay_groups_are_added_and_opened_on_the_diagram() {
        Coordination c;
        const auto& groups = [&]() -> const std::vector<protection::RelayGroup>& { return c.doc().study().relay_groups; };
        c.window.resize(1400, 900);
        c.window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&c.window));
        auto* split = c.window.findChild<SplitView*>();
        auto* view = split->active();
        view->zoom_to_fit();
        // Right-click a point of the diagram, and choose an entry of the menu. Returns all entries.
        const auto menu_at = [&](QPointF at, const QString& choose) {
            QStringList texts;
            QTimer::singleShot(0, &c.window, [&] {
                auto* menu = qobject_cast<QMenu*>(QApplication::activePopupWidget());
                if (!menu) return;
                QAction* chosen = nullptr;
                for (QAction* a : menu->actions()) {
                    texts << a->text();
                    if (!choose.isEmpty() && a->text().startsWith(choose)) chosen = a;
                }
                menu->close();
                if (chosen) chosen->trigger();
            });
            emit split->context_menu_requested(view, view->mapFromScene(at));
            return texts;
        };

        // Line 4 has no relays. Beside bus 3, the menu offers a relay group for that end only.
        const Ref line{Kind::Line, 4};
        c.scene->select({line});
        std::optional<QPointF> beside;
        study::StudyTerminal here;
        auto* item = c.scene->item(line);
        const QRectF area = item->sceneBoundingRect();
        for (Real x = area.left(); x <= area.right() && !beside; x += 2.0) {
            for (Real y = area.top(); y <= area.bottom() && !beside; y += 2.0) {
                const auto near = c.scene->end_near(line, {x, y});
                if (!near || near->end != End::Second || !c.scene->items(QPointF(x, y)).contains(item)) continue;
                beside = QPointF(x, y);
                here = *near;
            }
        }
        QVERIFY(beside);
        QStringList texts = menu_at(*beside, {});
        QCOMPARE(texts.filter("Add Relay Group to").size(), 1);
        QVERIFY(texts.filter("Add Relay Group to").first().contains(terminal_text(c.doc().study(), here)));

        // It opens like new equipment does, and cancelling adds nothing.
        const int steps = c.doc().undo_stack().count();
        const auto in_group = [&](auto f, bool ok) {
            QTimer::singleShot(0, &c.window, [&c, f, ok] {
                QTimer::singleShot(0, &c.window, [f, ok] {
                    auto* d = qobject_cast<RelayGroupDialog*>(QApplication::activeModalWidget());
                    QVERIFY(d);
                    f(*d);
                    if (ok) d->accept();
                    if (d->isVisible()) d->reject();
                });
            });
        };
        in_group([](RelayGroupDialog&) {}, false);
        (void)menu_at(*beside, "Add Relay Group to");
        QCOMPARE(c.doc().undo_stack().count(), steps);
        QCOMPARE(groups().size(), 4u);

        const auto add = [&](RelayGroupDialog& d, const QString& name) {
            QTimer::singleShot(0, &d, [name] {
                auto* r = qobject_cast<RelayDialog*>(QApplication::activeModalWidget());
                QVERIFY(r);
                if (!name.isEmpty()) r->findChildren<QLineEdit*>().first()->setText(name);
                r->accept();
                if (r->isVisible()) r->reject();
            });
            d.add();
        };
        in_group([&](RelayGroupDialog& d) {
            QCOMPARE(d.relays()->rowCount(), 0);
            add(d, "Main");
            add(d, "Spare");
            QCOMPARE(d.relays()->rowCount(), 2);
            d.relays()->item(1, 0)->setCheckState(Qt::Unchecked);
            if (qEnvironmentVariableIsSet("VAIL_SHOTS")) d.grab().save(qEnvironmentVariable("VAIL_SHOTS") + "/group_new.png");
        }, true);
        (void)menu_at(*beside, "Add Relay Group to");
        QCOMPARE(groups().size(), 5u);
        QCOMPARE(c.doc().undo_stack().count(), steps + 1); // one step for all of it
        QVERIFY(groups().back().branch == line && groups().back().end == End::Second);
        QVERIFY(groups().back().name.starts_with("RG5_"));
        QCOMPARE(groups().back().devices.size(), 2u);
        QVERIFY(groups().back().devices[0].in_service && !groups().back().devices[1].in_service);

        // Its mark has a menu of its own. Double-clicking it opens the group, where the breaker can open.
        const auto* mark = c.scene->mark(here);
        QVERIFY(mark);
        texts = menu_at(mark->pos(), {});
        QVERIFY(!texts.filter("Relay Group RG5_").isEmpty() && texts.contains("Open Breaker") && !texts.filter("Delete RG5_").isEmpty());
        QVERIFY(!texts.contains("Rotate"));
        bool opened = false;
        in_group([&](RelayGroupDialog& d) {
            opened = true;
            d.findChild<QCheckBox*>("breaker closed")->setChecked(false);
        }, true);
        QTest::mouseDClick(view->viewport(), Qt::LeftButton, {}, view->mapFromScene(mark->pos()));
        QTRY_VERIFY(opened);
        QCOMPARE(edit::breaker_closed(c.doc().network(), line, End::Second), std::optional(false));
        QCOMPARE(edit::breaker_closed(c.doc().network(), line, End::First), std::optional(true));
        texts = menu_at(c.scene->mark(here)->pos(), "Close Breaker");
        QCOMPARE(edit::breaker_closed(c.doc().network(), line, End::Second), std::optional(true));
        (void)menu_at(c.scene->mark(here)->pos(), "Delete RG5_");
        QCOMPARE(groups().size(), 4u);

        // The neutral of a grounded winding is on the diagram, and has a menu before there is a relay.
        DrawContext drawn;
        drawn.network = &c.doc().network();
        for (const auto& [id, lane] : diagram::choose_lanes(*drawn.network).transformers) drawn.lanes[{Kind::Transformer2W, id}] = lane;
        const Ref gsu{Kind::Transformer2W, 1};
        const auto neutral = mark_place(drawn, {gsu, End::FirstNeutral});
        QVERIFY(neutral && view->items(view->mapFromScene(neutral->at)).contains(c.scene->item(gsu)));
        in_group([&](RelayGroupDialog& d) { add(d, "Ground"); }, true);
        texts = menu_at(neutral->at, "Add Relay Group to");
        QCOMPARE(texts.filter("Add Relay Group to").size(), 1);
        QVERIFY(texts.filter("Add Relay Group to").first().contains("neutral"));
        QCOMPARE(groups().size(), 5u);
        QVERIFY(groups().back().branch == gsu && groups().back().end == End::FirstNeutral);
    }

    void relays_of_a_group_are_switched_and_removed() {
        Coordination c;
        const auto rg = [&]() -> const protection::RelayGroup& { return c.doc().study().relay_groups[0]; };
        const auto before = rg();
        const auto open = [&](auto f) { fill_in_dialog<RelayGroupDialog>(c.window, f, [&] { emit c.relays->group_wanted(1); }); };
        const auto add = [&](RelayGroupDialog& d) {
            QTimer::singleShot(0, &d, [] { qobject_cast<QDialog*>(QApplication::activeModalWidget())->accept(); });
            d.add();
        };
        // The sample says nothing about its relays. What is there is one relay without a name.
        open([&](RelayGroupDialog& d) {
            QCOMPARE(d.relays()->rowCount(), 1);
            QCOMPARE(d.relays()->item(0, 1)->text(), QString("No name yet"));
            d.relays()->item(0, 0)->setCheckState(Qt::Unchecked);
        });
        QVERIFY(!rg().in_service);

        // Another relay is another one: those elements get a relay of their own, still out of service.
        const auto curves = c.plot->curves().size();
        open([&](RelayGroupDialog& d) {
            add(d);
            QCOMPARE(d.relays()->rowCount(), 2);
            if (qEnvironmentVariableIsSet("VAIL_SHOTS")) d.grab().save(qEnvironmentVariable("VAIL_SHOTS") + "/group.png");
        });
        QCOMPARE(rg().devices.size(), 2u);
        QVERIFY(rg().in_service && !rg().devices[0].in_service && rg().devices[1].in_service);
        QCOMPARE(rg().oc_elements[0].id, std::string("A.67P"));
        QCOMPARE(c.plot->curves().size(), curves);
        open([](RelayGroupDialog& d) { d.relays()->item(0, 0)->setCheckState(Qt::Checked); });
        QVERIFY(rg().devices[0].in_service);

        // Remove the one with the elements. The other stays.
        open([](RelayGroupDialog& d) {
            d.relays()->selectRow(0);
            d.remove();
            QCOMPARE(d.relays()->rowCount(), 1);
        });
        QCOMPARE(rg().devices.size(), 1u);
        QCOMPARE(rg().devices[0].id, std::string("B"));
        QVERIFY(rg().oc_elements.empty() && rg().distance_zones.empty());
        while (c.doc().undo_stack().canUndo()) c.doc().undo_stack().undo();
        QCOMPARE(rg().oc_elements.size(), before.oc_elements.size());
        QVERIFY(rg().in_service && rg().devices.empty());

        // Go on with the elements of a relay.
        c.window.show();
        open([](RelayGroupDialog& d) { d.findChild<QPushButton*>("settings")->click(); });
        QVERIFY(c.relays->selected() && c.relays->selected()->relay == 1);
        QVERIFY(c.relays->isVisible());
    }

    void a_breaker_can_have_several_relays() {
        Coordination c;
        const auto rg = [&]() -> const protection::RelayGroup& { return c.doc().study().relay_groups[0]; };
        auto* tree = c.relays->findChild<QTreeWidget*>();
        const auto before = rg();
        c.relays->select(c.phase);
        const auto curves = c.plot->curves().size();
        fill_in_dialog<RelayDialog>(c.window, [](RelayDialog& d) {
            d.findChild<QComboBox*>("role")->setCurrentText("Primary");
            d.findChild<QLineEdit*>("model")->setText("SEL-421");
            d.findChild<QLineEdit*>("serial")->setText("1234");
        }, [&] { emit c.relays->device_wanted(1, {}); });
        QCOMPARE(rg().devices.size(), 1u);
        QCOMPARE(rg().devices[0].serial_number, std::string("1234"));
        QCOMPARE(rg().oc_elements[0].id, std::string("A.67P"));
        QCOMPARE(c.plot->curves().size(), curves); // they follow the new names
        QTreeWidgetItem* row = tree->topLevelItem(0)->child(0);
        QCOMPARE(row->text(0), QString("A"));
        QCOMPARE(row->text(1), QString("Primary, SEL-421"));
        QCOMPARE(row->childCount(), static_cast<int>(before.oc_elements.size() + before.distance_zones.size()));
        QCOMPARE(row->child(0)->text(0), QString("67P"));
        QVERIFY(c.relays->selected()->part == RelayRef::Part::Device);
        QVERIFY(!c.field<QLineEdit>("CT primary"));

        // A second one is empty, and what is added while it is selected goes into it.
        fill_in_dialog<RelayDialog>(c.window, [](RelayDialog& d) { d.findChildren<QLineEdit*>().first()->setText("B"); },
                                    [&] { emit c.relays->device_wanted(1, {}); });
        QCOMPARE(rg().devices.size(), 2u);
        QCOMPARE(c.relays->selected()->element, std::string("B"));
        for (auto* a : c.relays->findChildren<QMenu*>().first()->actions()) if (a->text() == "Distance Zone") a->trigger();
        QCOMPARE(rg().distance_zones.back().id, std::string("B.Z1"));
        QCOMPARE(rg().distance_zones.back().zone_number, 1);
        c.type("name", "Z1P"); // each relay can have one
        QCOMPARE(rg().distance_zones.back().id, std::string("B.Z1P"));
        QCOMPARE(c.field<QLineEdit>("name")->text(), QString("Z1P"));
        emit c.relays->move_wanted({1, RelayRef::Part::Zone, "B.Z1P"}, "A");
        QCOMPARE(rg().distance_zones.back().id, std::string("A.Z1P_2"));
        c.doc().undo_stack().undo();

        // A name that cannot be used leaves everything as it was.
        const int steps = c.doc().undo_stack().count();
        for (const char* bad : {"", "A", "B 2"}) {
            fill_in_dialog<RelayDialog>(c.window, [&](RelayDialog& d) { d.findChildren<QLineEdit*>().first()->setText(bad); },
                                        [&] { emit c.relays->device_wanted(1, "B"); });
        }
        QCOMPARE(c.doc().undo_stack().count(), steps);
        fill_in_dialog<RelayDialog>(c.window, [](RelayDialog& d) {
            d.findChildren<QLineEdit*>().first()->setText("Main");
            for (auto* box : d.findChildren<QCheckBox*>()) box->setChecked(false);
        }, [&] { emit c.relays->device_wanted(1, "A"); });
        QVERIFY(!rg().devices[0].in_service);
        QCOMPARE(rg().oc_elements[0].id, std::string("Main.67P"));
        QVERIFY(tree->topLevelItem(0)->child(0)->text(1).endsWith("out of service"));
        c.relays->select({1, RelayRef::Part::Device, "Main"});
        c.relays->findChild<QTreeWidget*>()->setFocus();
        for (auto* b : c.relays->findChildren<QToolButton*>()) if (b->toolTip() == "Delete the selected relay or element") b->click();
        QCOMPARE(rg().devices.size(), 1u);
        QVERIFY(rg().oc_elements.empty());
        for (int i = c.doc().undo_stack().count(); i > 0; --i) c.doc().undo_stack().undo();
        QCOMPARE(rg().oc_elements.size(), before.oc_elements.size());
        QVERIFY(rg().devices.empty());
    }

    void the_relay_list_follows_the_fault() {
        Coordination c;
        auto* tree = c.relays->findChild<QTreeWidget*>();
        const auto row = [&](const QString& name) {
            QTreeWidgetItem* relay = tree->topLevelItem(0);
            int i = 0;
            while (i + 1 < relay->childCount() && relay->child(i)->text(0) != name) ++i;
            return relay->child(i);
        };
        // The time beside an element is that of its curve, and goes when the fault does.
        QCOMPARE(row("67P")->text(2), QString("%1 s").arg(*c.curve().fault_sec(), 0, 'f', 3));
        c.trigger("Clear &Results");
        QVERIFY(row("67P")->text(2).isEmpty());

        // The switch in the settings acts on what is selected.
        c.relays->select(c.phase);
        QCheckBox* in_use = nullptr;
        for (auto* box : c.relays->findChildren<QCheckBox*>()) {
            if (box->text() == "In use") in_use = box;
        }
        QVERIFY(in_use && in_use->isChecked());
        in_use->setChecked(false);
        QVERIFY(!c.element().enabled);
        QCOMPARE(c.doc().undo_stack().count(), 1);
        c.doc().undo_stack().undo();
        QVERIFY(c.element().enabled && in_use->isChecked());
    }

    void zones_on_the_reach_page() {
        Coordination c;
        auto* reach = c.window.coordination_window().findChild<ReachPlot*>();
        c.panel->select({1, RelayRef::Part::Zone, "Z1P"});
        const auto zones = reach->contents().zones.size();
        QCOMPARE(reach->contents().zones[0].slot, reach->contents().zones[1].slot); // Z1P and Z1G
        c.panel->show_zone({1, RelayRef::Part::Zone, "Z1P"}, false);
        QCOMPARE(reach->contents().zones.size(), zones - 1);
        QVERIFY(reach->contents().zones[0].id != "Z1P");
        c.panel->show_element({1, RelayRef::Part::Zone, "Z1P"});
        QCOMPARE(reach->contents().zones.size(), zones);

        // A check between zones shows only those two, the primary's at the end of the backup's line.
        const auto& groups = c.doc().study().relay_groups;
        for (const auto& pair : study::pairs_of(c.doc().study())) {
            if (pair.key().kind != study::PairKind::Time) continue;
            const study::ElementPair check{"Z1P", "Z2P"};
            c.panel->show_check(pair.key(), check, false);
            const auto& now = reach->contents();
            QCOMPARE(now.zones.size(), 2u);
            QVERIFY(c.plot->curves().empty());
            const auto& primary = *std::find_if(groups.begin(), groups.end(), [&](const auto& g) { return g.id == pair.key().primary_id; });
            const auto& backup = *std::find_if(groups.begin(), groups.end(), [&](const auto& g) { return g.id == pair.key().backup_id; });
            const auto ahead = protection::terminal_of(c.doc().network(), backup);
            const auto there = protection::terminal_of(c.doc().network(), primary);
            QCOMPARE(now.lines.size(), ahead->remote_bus == there->bus ? 2u : 1u);
            if (now.lines.size() == 2) QCOMPARE(now.lines[1].from, now.lines[0].to);
        }
    }

    void the_path_of_a_fault() {
        Coordination c;
        auto& window = c.window.coordination_window();
        auto* reach = window.findChild<ReachPlot*>();
        auto* button = window.findChild<QToolButton*>("path");
        c.panel->select({1, RelayRef::Part::Zone, "Z1P"});
        QVERIFY(button->isEnabled() && reach->contents().paths.empty());
        button->setChecked(true);
        const auto point = [&](Real percent) {
            for (const auto& path : reach->contents().paths) {
                for (const auto& p : path.points) if (std::abs(p.percent - percent) < 1e-9) return p.ohms;
            }
            return Complex{};
        };
        const auto mark = [&] { return reach->contents().loops.at(0).ohms; };
        QVERIFY(reach->contents().paths.size() >= 1);
        QVERIFY(reach->contents().paths[0].points.front().percent > 0.0 && reach->contents().paths[0].points.back().percent < 100.0);
        QVERIFY(std::abs(point(50.0) - mark()) < 1e-9); // the fault is at 50 %
        const Complex at_30 = point(30.0);
        emit c.scene->fault_requested({Kind::Line, 1}, 30.0); // the path stays, and the mark moves on it
        QVERIFY(std::abs(point(30.0) - at_30) < 1e-9 && std::abs(at_30 - mark()) < 1e-9);

        // The relay at the other end counts from its own end.
        const auto& groups = c.doc().study().relay_groups;
        const auto far = std::find_if(groups.begin(), groups.end(), [](const auto& g) { return g.branch == Ref{Kind::Line, 1} && g.end == End::Second; });
        QVERIFY(far != groups.end());
        c.panel->select({far->id, RelayRef::Part::Zone, far->distance_zones[0].id});
        QVERIFY(std::abs(point(70.0) - mark()) < 1e-9);

        // It needs a line.
        emit c.scene->fault_requested({Kind::Bus, 2}, 50.0);
        QVERIFY(!button->isEnabled() && reach->contents().paths.empty());
        emit c.scene->fault_requested({Kind::Line, 1}, 50.0);
        QVERIFY(button->isEnabled() && !reach->contents().paths.empty());
        button->setChecked(false);
        QVERIFY(reach->contents().paths.empty());
    }

    void trip_times_by_distance() {
        Coordination c;
        auto& window = c.window.coordination_window();
        auto* plot = window.findChild<TimePlot*>();
        auto* box = window.findChild<QComboBox*>("timed");
        auto* tabs = c.panel->findChild<QTabBar*>();
        QVERIFY(plot->contents().series.empty()); // nothing is solved until the page is open
        tabs->setCurrentIndex(2);
        QVERIFY(!plot->isHidden() && !box->isHidden());
        const auto choose = [&](int id) {
            box->setCurrentIndex(box->findData(id));
            emit box->activated(box->currentIndex());
        };
        choose(1);
        const auto& groups = c.doc().study().relay_groups;
        const auto has = [&](const QString& name) { return std::any_of(plot->contents().series.begin(), plot->contents().series.end(), [&](const auto& s) { return s.name == name; }); };
        QVERIFY(has("Z1P") && has("Z2P"));
        QCOMPARE(plot->contents().stretches.size(), 1u);
        QVERIFY(plot->contents().fault && std::abs(plot->contents().fault->percent - 50.0) < 1e-9);
        emit c.scene->fault_requested({Kind::Line, 1}, 30.0);
        QVERIFY(std::abs(plot->contents().fault->percent - 30.0) < 1e-9);

        // Decades are equally high, and zero has a place under them.
        const auto height = [&](Real seconds) { return plot->to_screen({0, 50.0}, seconds).y(); };
        QVERIFY(std::abs((height(0.01) - height(0.1)) - (height(0.1) - height(1.0))) < 1e-6 && height(0.1) < height(0.01) && height(0.01) < height(0.0));

        // Other settings give other times.
        const auto time_of = [&](const QString& name) {
            for (const auto& s : plot->contents().series) if (s.name == name) return s.points.front().seconds.value_or(-1.0);
            return -1.0;
        };
        Study changed = c.doc().study();
        for (auto& z : changed.relay_groups[0].distance_zones) if (z.id == "Z2P") z.delay_sec = 0.7;
        c.window.document().commit("delay", changed, Document::Change::Relays);
        QVERIFY(std::abs(time_of("Z2P") - 0.7) < 1e-9);

        // A check: two lines from the backup, and the worst place by the study's own rules.
        int judged = 0, two = 0;
        for (const auto& pair : protection::find_pairs(c.doc().network(), groups)) {
            c.panel->show_check(pair, protection::kWholeRelay, false);
            QCOMPARE(tabs->currentIndex(), 2); // it stays open
            const auto& now = plot->contents();
            two += now.stretches.size() == 2;
            if (now.stretches.size() == 2) QCOMPARE(now.stretches[1].from, now.stretches[0].to);
            QVERIFY(now.series.size() <= 2);
            if (!now.worst) continue;
            ++judged;
            for (const auto& g : now.gaps) QVERIFY(now.worst->backup - now.worst->primary <= g.backup - g.primary + 1e-6);
        }
        QVERIFY(judged > 0 && two > 0);

        // Nothing to draw for a bus, unless a relay says which line.
        choose(-1);
        emit c.scene->fault_requested({Kind::Bus, 2}, 50.0);
        QVERIFY(!plot->contents().fault);
        QImage image(600, 500, QImage::Format_RGB32);
        QPainter painter(&image);
        plot->print(painter, QRectF(0, 0, 600, 500));
        painter.end();
        const QColor paper = image.pixelColor(2, 2);
        QVERIFY(paper.lightness() > 240); // pictures are on white
    }

    /// The experimental view has the primary at the origin and puts the backup where its line leaves it.
    void a_check_drawn_as_the_lines_lie() {
        Coordination c;
        auto& window = c.window.coordination_window();
        auto* reach = window.findChild<ReachPlot*>();
        auto* button = window.findChild<QToolButton*>("layout");
        c.panel->select({1, RelayRef::Part::Zone, "Z1P"});
        QVERIFY(button->isHidden()); // for pairs only
        const auto& groups = c.doc().study().relay_groups;
        const auto& net = c.doc().network();
        const auto near = [](Complex a, Complex b) { return std::abs(a - b) < 1e-9; };
        const auto all_near = [&](const std::vector<Complex>& a, const std::vector<Complex>& b, auto move) {
            return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [&](Complex x, Complex y) { return near(x, move(y)); });
        };
        int behind = 0, facing = 0, back_to_back = 0, faults = 0;
        for (const auto& primary : groups) {
            for (const auto& backup : groups) {
                if (primary.id == backup.id || primary.distance_zones.empty() || backup.distance_zones.empty()) continue;
                const auto here = *protection::terminal_of(net, primary);
                const auto there = *protection::terminal_of(net, backup);
                const std::string own = primary.distance_zones[0].id;
                const std::string other = backup.distance_zones[1].id;
                button->setChecked(false);
                c.panel->show_check({primary.id, backup.id, study::PairKind::Time}, {own, other}, false);
                QVERIFY(!button->isHidden());
                const auto before = reach->contents();
                QVERIFY(before.relays.empty());
                button->setChecked(true);
                const auto& now = reach->contents();
                QCOMPARE(now.zones.size(), 2u);
                const bool one_line = primary.branch == backup.branch;
                if (!button->isEnabled()) {
                    QVERIFY(now.relays.empty());
                    continue;
                }
                const auto own_zone = protection::zone_outline(primary.distance_zones[0]);
                const auto other_zone = protection::zone_outline(backup.distance_zones[1]);
                QVERIFY(all_near(now.zones[0].outline, own_zone, [](Complex z) { return z; })); // like normal
                QVERIFY(near(now.lines.back().from, 0.0));
                const Complex line = now.lines.back().to;
                if (one_line) {
                    ++facing;
                    QCOMPARE(now.lines.size(), 1u);
                    QVERIFY(near(now.relays[1].at, line));
                    QVERIFY(all_near(now.zones[1].outline, other_zone, [&](Complex z) { return line - z; }));
                } else if (there.remote_bus == here.bus) {
                    ++behind;
                    const Complex up_to = before.lines[0].to; // the backup's line
                    QVERIFY(near(now.lines[0].from, -up_to) && near(now.lines[0].to, 0.0));
                    QVERIFY(near(now.relays[1].at, -up_to));
                    QVERIFY(all_near(now.zones[1].outline, other_zone, [&](Complex z) { return z - up_to; }));
                    for (const auto& loop : now.loops) { // the fault moves, and its label keeps what the relay measures
                        if (!loop.measured) continue;
                        ++faults;
                        QVERIFY(near(loop.ohms, *loop.measured - up_to));
                    }
                } else if (there.bus == here.bus) {
                    ++back_to_back;
                    QCOMPARE(now.relays.size(), 1u);
                    QVERIFY(all_near(now.zones[1].outline, other_zone, [](Complex z) { return -z; }));
                }
            }
        }
        QVERIFY(behind > 0 && facing > 0 && back_to_back > 0 && faults > 0);
        QVERIFY(button->isChecked()); // it stays on from pair to pair
    }

    /// The tree goes from a pair to its checks, and from a check to the types of fault that test it.
    void checks_and_the_users_worst_case() {
        Pairs w;
        const auto all = study::pairs_of(w.study());
        const auto pair = *std::find_if(all.begin(), all.end(), [](const auto& p) { return p.key().kind == study::PairKind::Time; });
        const auto key = pair.key();
        w.panel->show_relay(key.primary_id);
        const auto checks = study::matrix_of(w.study(), pair.settings);
        QVERIFY(checks.size() > 2);
        for (const auto& check : checks) {
            const PairCasesPanel::Row row{What::Check, key, check};
            w.panel->select(row);
            QVERIFY(w.panel->selected() && *w.panel->selected() == row);
            const auto wanted = study::faults_of(w.study(), key, check);
            for (std::size_t type = 0; type < wanted.size(); ++type) {
                const PairCasesPanel::Row worst{What::Worst, key, check, type, 0};
                w.panel->select(worst);
                QCOMPARE(*w.panel->selected() == worst, wanted[type]);
            }
            // Never the zones of the check before it.
            const bool zones = check.primary.starts_with("Z") && check.backup.starts_with("Z");
            if (!zones) continue;
            const auto& drawn = w.window.coordination_window().findChild<ReachPlot*>()->contents().zones;
            QCOMPARE(drawn.size(), 2u);
            QVERIFY(QString::fromStdString(drawn[0].id).endsWith(QString::fromStdString(" " + check.primary)));
            QVERIFY(QString::fromStdString(drawn[1].id).endsWith(QString::fromStdString(" " + check.backup)));
        }

        // Search, then take another outage than the worst one found.
        emit w.panel->find_requested({key});
        QTRY_VERIFY_WITH_TIMEOUT(!w.cases().pair_cases.empty(), 20000);

        // Each check has one row for a type of fault. A type that is turned off has none, and comes back as it was.
        const auto has_row = [&](std::size_t type) {
            const PairCasesPanel::Row row{What::Worst, key, protection::kWholeRelay, type, 0};
            w.panel->select({What::Check, key, protection::kWholeRelay});
            w.panel->select(row);
            return *w.panel->selected() == row;
        };
        const auto stored = w.cases().pair_cases;
        auto* ground = w.panel->findChild<QCheckBox*>("fault_type_2LG");
        QVERIFY(has_row(2) && ground->isChecked());
        auto* tree = w.panel->findChild<QTreeWidget*>();
        QCOMPARE(tree->currentItem()->text(0), QString("2LG"));
        QCOMPARE(tree->currentItem()->parent()->childCount(), 4);
        ground->click();
        QVERIFY(!w.cases().coordination.fault_types[2] && !has_row(2) && has_row(3));
        QVERIFY(w.cases().pair_cases == stored);
        ground->click();
        QVERIFY(has_row(2));
        QTRY_VERIFY(tree->currentItem()->text(1) != "search again" && !tree->currentItem()->text(1).isEmpty());
        for (const char* name : {"3LG", "LL", "2LG"}) w.panel->findChild<QCheckBox*>(QString("fault_type_") + name)->click();
        QVERIFY(!w.panel->findChild<QCheckBox*>("fault_type_1LG")->isEnabled()); // one has to stay
        for (int i = 0; i < 3; ++i) w.window.document().undo_stack().undo();
        QVERIFY(w.panel->findChild<QCheckBox*>("fault_type_1LG")->isEnabled());

        const auto found = w.cases().pair_cases.front();
        std::size_t type = 0;
        while (study::kPairFaults[type] != found.type) ++type;
        const PairCasesPanel::Row row{What::Worst, key, found.check, type, 0};
        w.panel->select(row);
        auto* table = w.panel->findChild<QTableWidget*>();
        QVERIFY(table->rowCount() > 1);
        int other = 0;
        while (other < table->rowCount() && table->item(other, 0)->text().startsWith(QString::fromStdString(found.name).remove(" out"))) ++other;
        QVERIFY(other < table->rowCount());
        table->selectRow(other);
        w.button("Use as Worst")->click();
        const auto* mine = study::worst_of(w.cases(), key, found.check, found.type);
        QVERIFY(mine && mine->fixed && mine->accepted && mine->outages != found.outages);
        const auto chosen = mine->outages;

        // A new search leaves it alone, and "Use the Found" goes back.
        const int steps = w.window.document().undo_stack().count();
        emit w.panel->find_requested({key});
        QTRY_VERIFY_WITH_TIMEOUT(!w.window.findChild<SearchRunner*>()->busy() && w.window.document().undo_stack().count() >= steps, 20000);
        QCOMPARE(study::worst_of(w.cases(), key, found.check, found.type)->outages, chosen);
        w.panel->select(row);
        table->clearSelection();
        w.button("Use the Found")->click();
        QVERIFY(!study::worst_of(w.cases(), key, found.check, found.type)->fixed);
        QCOMPARE(study::worst_of(w.cases(), key, found.check, found.type)->outages, found.outages);

        // Conditions of the user's own.
        fill_in_dialog<CaseDialog>(w.window, [](CaseDialog& d) { take_out(d, "Maintenance", {Kind::Line, 2}); }, [&] { emit w.panel->worst_wanted(row); });
        mine = study::worst_of(w.cases(), key, found.check, found.type);
        QVERIFY(mine->fixed && mine->name == "Maintenance" && mine->type == found.type);

        // A check that does not matter is taken away with its cases.
        emit w.panel->untick_requested(key, found.check);
        const auto left = study::matrix_of(w.study(), study::pair_of(w.study(), key)->settings);
        QCOMPARE(left.size(), checks.size() - 1);
        QVERIFY(std::find(left.begin(), left.end(), found.check) == left.end());
    }

    void relays_are_chosen_on_the_diagram() {
        Pairs w;
        w.window.resize(1500, 1000);
        w.window.show();
        auto* view = w.window.findChild<OneLineView*>();
        QVERIFY(QTest::qWaitForWindowExposed(&w.window));
        view->zoom_to_fit();
        QCoreApplication::processEvents();
        const study::StudyTerminal first{{Kind::Line, 1}, End::First}, second{{Kind::Line, 1}, End::Second};
        const auto click = [&](const study::StudyTerminal& at, bool twice = false) {
            const QPoint p = view->mapFromScene(w.scene->mark(at)->pos());
            if (twice) QTest::mouseDClick(view->viewport(), Qt::LeftButton, {}, p);
            else QTest::mouseClick(view->viewport(), Qt::LeftButton, {}, p);
            QCoreApplication::processEvents();
        };
        for (const auto& rg : w.study().relay_groups) QVERIFY(w.scene->mark({rg.branch, rg.end}));

        // A double-click opens the relay group, and from there its settings.
        bool opened = false;
        QTimer::singleShot(0, &w.window, [&] { // after the double-click
            QTimer::singleShot(0, &w.window, [&] {
                auto* d = qobject_cast<RelayGroupDialog*>(QApplication::activeModalWidget());
                if (!d) return;
                opened = true;
                d->findChild<QPushButton*>("settings")->click();
                if (d->isVisible()) d->reject();
            });
        });
        click(second, true);
        QTRY_VERIFY(opened);
        QCOMPARE(w.relays->selected()->relay, study::relays_at(w.study(), second).front());
        QVERIFY(w.relays->isVisible());

        // Clicks choose, a second click leaves out again, and Escape gives up.
        w.scene->clearSelection();
        trigger(w.window, "New Coordination Study");
        QVERIFY(w.scene->picking() && w.scene->picked().empty());
        click(first);
        click(second);
        QCOMPARE(w.scene->picked().size(), 2u);
        QVERIFY(w.scene->mark(first)->look() == RelayMark::Look::Picked);
        QVERIFY(w.scene->selected().empty()); // equipment does not react meanwhile
        QTest::keyClick(view->viewport(), Qt::Key_Escape);
        QVERIFY(!w.scene->picking() && w.cases().studies.empty());

        trigger(w.window, "New Coordination Study");
        click(first);
        click(second);
        click(second);
        QTest::keyClick(view->viewport(), Qt::Key_Return);
        QCOMPARE(w.cases().studies.size(), 1u);
        QVERIFY(w.cases().studies[0].terminals == std::vector{first});
        QVERIFY(w.window.coordination_window().isVisible());
        QVERIFY(w.scene->mark(first)->look() == RelayMark::Look::InStudy);
        QVERIFY(w.scene->mark(second)->look() == RelayMark::Look::Plain);

        // The study can be changed the same way, from its own window.
        w.panel->findChild<QPushButton*>("study_relays")->click();
        QVERIFY(w.scene->picking());
        click(second);
        emit w.scene->picking_finished(true);
        QCOMPARE(w.cases().studies[0].terminals.size(), 2u);
        QCOMPARE(w.cases().studies.size(), 1u);
        w.window.document().undo_stack().undo();
        QVERIFY(w.scene->mark(second)->look() == RelayMark::Look::Plain);

        // Another file ends it.
        w.panel->findChild<QPushButton*>("study_relays")->click();
        w.window.load_sample({benchmarks::create_ieee14_protection_benchmark(), {}, {}});
        QVERIFY(!w.scene->picking());
    }

    void saves_beside_others() {
        QTemporaryDir folder;
        const QString path = folder.filePath("north.json");
        Pairs w;
        w.window.show();
        auto& doc = w.window.document();
        doc.watch().set_interval(50);
        doc.save(path);
        auto* newer = w.window.findChild<QToolButton*>("newer");
        const auto change = [&](const QString& name) {
            Study s = w.study();
            s.network.buses_mut()[0].name = name.toStdString();
            doc.commit("Rename", s);
        };
        const auto someone_saves = [&](const char* name) {
            Study s = Document::read(path);
            s.network.buses_mut()[1].name = name;
            project::save_model(path.toStdString(), io::JsonModelIO::to_json_string(s));
        };
        const auto name_in = [](const QString& file) { return Document::read(file).network.buses()[1].name; };

        // Its own saves are no news.
        change("A");
        trigger(w.window, "Save");
        QVERIFY(!doc.modified());
        QTest::qWait(300);
        QVERIFY(newer->isHidden() && !doc.newer());

        // Someone else saves. The window says so, and saving doesn't overwrite it.
        change("B");
        someone_saves("THEIRS");
        QTRY_VERIFY(!newer->isHidden());
        QVERIFY(newer->text().contains("saved this file at"));
        const auto answer = [&](const char* button, const std::function<void()>& act) {
            bool asked = false;
            QTimer::singleShot(0, &w.window, [&] {
                auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
                if (!box) return;
                for (auto* b : box->buttons()) {
                    if (b->text().remove('&') != button) continue;
                    asked = true;
                    b->click();
                    return;
                }
                box->reject();
            });
            act();
            return asked;
        };
        if (qEnvironmentVariableIsSet("VAIL_SHOTS")) {
            QTimer::singleShot(400, &w.window, [] {
                if (auto* box = QApplication::activeModalWidget()) box->window()->grab().save(qEnvironmentVariable("VAIL_SHOTS") + "/newer.png");
                if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) box->reject();
            });
            trigger(w.window, "Save");
        }
        QVERIFY(answer("Cancel", [&] { trigger(w.window, "Save"); }));
        QVERIFY(doc.modified() && name_in(path) == "THEIRS");
        QVERIFY(answer("Review Changes", [&] { trigger(w.window, "Save"); }));
        QVERIFY(!w.window.findChild<QDockWidget*>("review")->isHidden() && doc.modified());
        const QString mine = folder.filePath("mine.vail");
        doc.save(mine); // what Save As does after its file dialog
        QVERIFY(!doc.modified() && newer->isHidden() && doc.path() == mine && name_in(path) == "THEIRS");
        QVERIFY(w.window.findChild<QDockWidget*>("review")->isHidden()); // nothing left to review

        // Without changes of your own, the newer version can replace the open one.
        QVERIFY(w.window.open_file(path));
        someone_saves("AGAIN");
        QTRY_VERIFY(!newer->isHidden());
        QVERIFY(answer("Open Newer Version", [&] { newer->click(); }));
        QVERIFY(newer->isHidden() && w.study().network.buses()[1].name == "AGAIN");
        someone_saves("LATER");
        QTRY_VERIFY(!newer->isHidden()); // also the next one
        // A copy on this computer that no longer fits is noticed, even if the file looks the same.
        QVERIFY(w.window.open_file(path) && newer->isHidden());
        const auto before = QFileInfo(path).lastModified();
        QFile file(path);
        QVERIFY(file.open(QIODevice::ReadWrite));
        QByteArray bytes = file.readAll().replace("LATER", "LATES");
        file.seek(0);
        file.write(bytes);
        file.flush();
        QVERIFY(file.setFileTime(before, QFileDevice::FileModificationTime));
        file.close();
        QVERIFY(w.window.open_file(path));
        if (w.study().network.buses()[1].name == "LATER") QTRY_VERIFY(!newer->isHidden());
    }

    void reviews_both_versions() {
        QTemporaryDir folder;
        const QString path = folder.filePath("north.vail");
        Pairs w;
        w.window.resize(1500, 950);
        w.window.show();
        auto& doc = w.window.document();
        doc.watch().set_interval(50);
        doc.save(path);
        auto* dock = w.window.findChild<QDockWidget*>("review");
        auto* panel = w.window.findChild<ReviewPanel*>();
        auto* tree = panel->findChild<QTreeWidget*>();
        auto* save_both = panel->save_button();
        const auto someone_saves = [&](const std::function<void(Study&)>& edit) {
            Study s = Document::read(path);
            edit(s);
            diagram::place_missing(s.network);
            project::save_model(path.toStdString(), io::JsonModelIO::to_json_string(s));
            QFile file(path); // as another person, and not the one who runs this test
            QVERIFY(file.open(QIODevice::ReadWrite));
            const QByteArray text = file.readAll().replace("\"by\": \"" + QByteArray::fromStdString(project::user_name()) + "\"", "\"by\": \"Ana\"");
            file.resize(0);
            file.seek(0);
            file.write(text);
            file.close();
            QTRY_VERIFY(doc.newer() && doc.newer()->stamp.by == "Ana" && doc.newer()->size == static_cast<std::uint64_t>(text.size()));
        };
        const auto change = [&](const std::function<void(Study&)>& edit) {
            Study s = w.study();
            edit(s);
            diagram::place_missing(s.network);
            doc.commit("Edit", s);
        };
        const auto review = [&] {
            QTimer::singleShot(0, &w.window, [] {
                if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) box->defaultButton()->click();
            });
            trigger(w.window, "Save");
        };
        const auto row = [&](const QString& text) -> QTreeWidgetItem* {
            for (QTreeWidgetItemIterator it(tree); *it; ++it) if ((*it)->parent() && ((*it)->text(0) + "|" + (*it)->text(2) + "|" + (*it)->text(3)).contains(text)) return *it;
            return nullptr;
        };
        const auto load = [](const char* name, int bus) {
            Load l;
            l.id = 77;
            l.name = name;
            l.bus_id = bus;
            return l;
        };

        // Different things fit together. The same value of both is a question.
        change([&](Study& s) {
            s.network.buses_mut()[0].name = "MINE";
            s.network.lines_mut()[0].x1_pu *= 1.5;
            s.network.loads_mut().push_back(load("MY LOAD", 2));
        });
        someone_saves([&](Study& s) {
            s.network.buses_mut()[1].name = "THEIRS";
            s.network.lines_mut()[0].x1_pu *= 2.0;
            s.network.loads_mut().push_back(load("THEIR LOAD", 6));
            edit::remove(s, {{Kind::Line, 3}});
        });
        const double x = Document::read(path).network.lines()[0].x1_pu;
        review();
        QVERIFY(!dock->isHidden() && doc.modified() && !save_both->isEnabled());
        if (qEnvironmentVariableIsSet("VAIL_SHOTS")) {
            QTest::qWait(100);
            w.window.grab().save(qEnvironmentVariable("VAIL_SHOTS") + "/review.png");
        }
        auto* asked = row(QString::fromStdString(w.study().network.lines()[0].name) + ",");
        QCOMPARE(tree->headerItem()->text(3), QString("Ana"));
        QVERIFY(asked && asked->parent() == tree->topLevelItem(0));
        QVERIFY(asked->checkState(2) == Qt::Unchecked && asked->checkState(3) == Qt::Unchecked);
        QVERIFY(row("MINE")->checkState(2) == Qt::Checked && row("THEIRS")->checkState(3) == Qt::Checked);
        QVERIFY(w.scene->place_of_gone({Kind::Load, 77}) || !w.scene->differences().gone.empty()); // their load will arrive
        QVERIFY(w.scene->differences().equipment.at({Kind::Line, 3}) == Difference::Deleted);
        for (QTreeWidgetItemIterator it(tree); *it; ++it) tree->setCurrentItem(*it); // every row can be shown on the diagram
        row(QString::fromStdString(w.study().network.lines()[0].name) + ",")->setCheckState(3, Qt::Checked);
        QTRY_VERIFY(save_both->isEnabled());

        // An edit during the review is part of it, and so is another save of the file. The choice stays.
        change([](Study& s) { s.network.buses_mut()[2].name = "LATE"; });
        someone_saves([](Study& s) { s.network.buses_mut()[3].name = "AGAIN"; });
        QTimer::singleShot(0, &w.window, [] {
            if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) box->accept();
        });
        save_both->click();
        QVERIFY(!dock->isHidden() && doc.modified() && row("AGAIN") && row("LATE") && save_both->isEnabled());
        save_both->click();
        QVERIFY(dock->isHidden() && !doc.modified() && !doc.newer() && w.scene->differences().equipment.empty());
        const Study saved = Document::read(path);
        const auto& buses = saved.network.buses();
        QVERIFY(buses[0].name == "MINE" && buses[1].name == "THEIRS" && buses[2].name == "LATE" && buses[3].name == "AGAIN");
        QCOMPARE(saved.network.lines()[0].x1_pu, x);
        QVERIFY(!find_number(saved.network.lines(), 3));
        for (const char* name : {"MY LOAD", "THEIR LOAD"}) {
            QVERIFY(std::count_if(saved.network.loads().begin(), saved.network.loads().end(), [&](const Load& l) { return l.name == name; }) == 1);
        }
        QVERIFY(project::compare(saved, w.study()).empty());

        // The next review starts from what was saved, so nothing is asked twice. Stopping changes nothing.
        change([](Study& s) { s.network.buses_mut()[0].name = "MINE 2"; });
        someone_saves([](Study& s) { s.network.buses_mut()[0].name = "THEIRS 2"; });
        review();
        QVERIFY(!dock->isHidden() && !save_both->isEnabled());
        QCOMPARE(tree->topLevelItemCount(), 1);
        QCOMPARE(tree->topLevelItem(0)->childCount(), 1);
        dock->close();
        QVERIFY(dock->isHidden() && doc.modified() && w.study().network.buses()[0].name == "MINE 2");
        QVERIFY(Document::read(path).network.buses()[0].name == "THEIRS 2");
    }

    void issued_studies() {
        QTemporaryDir folder;
        const QString path = folder.filePath("north.vail"), sent = folder.filePath("north - issued.vail");
        Pairs w;
        w.window.resize(1500, 950);
        w.window.show();
        auto& doc = w.window.document();
        auto* panel = w.window.findChild<IssuedPanel*>();
        auto* runner = w.window.findChild<IssuedRunner*>();
        auto* dock = w.window.findChild<QDockWidget*>("issued");
        auto* tree = panel->findChild<QTreeWidget*>();
        const auto button = [&](const QString& text) -> QPushButton* {
            for (auto* b : panel->findChildren<QPushButton*>()) if (b->text() == text) return b;
            return nullptr;
        };
        const auto note = [&] { return panel->findChild<QLabel*>("strip")->text(); };
        QString said;
        const auto answer = [&](const QString& text) {
            said.clear();
            QTimer::singleShot(0, &w.window, [&said, text] {
                auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
                if (!box) return;
                said = box->text() + "\n" + box->informativeText();
                for (auto* b : box->buttons()) if (b->text().remove('&') == text) return b->click();
                box->reject();
            });
        };

        Study s = w.study();
        study::CaseStudy relays, flows;
        relays.id = 1;
        relays.name = "Line 1 upgrade";
        for (const auto& rg : s.relay_groups) relays.terminals.push_back({rg.branch, rg.end});
        flows.id = 2;
        flows.name = "Summer";
        flows.type = study::StudyType::PowerFlow;
        study::Contingency normal;
        normal.id = 1;
        normal.study_id = 2;
        normal.name = "Normal";
        s.cases.studies = {relays, flows};
        s.cases.contingencies = {normal};
        for (const auto& f : study::find_worst(s, study::pairs_of(s))) study::store_worst(s, f);
        doc.commit("Studies", s);
        doc.save(path);

        // It says what isn't ready. Nothing is written unless that is fine.
        answer("Cancel");
        QVERIFY(!w.window.issue_study(sent) && said.contains("Nobody accepted") && !QFileInfo::exists(sent));
        s = w.study();
        study::accept(s.cases, study::evaluate(s));
        std::vector<int> ids;
        for (const auto& rg : s.relay_groups) ids.push_back(rg.id);
        for (const auto& f : study::find_coverage(s, ids)) if (f.problem.empty()) study::store_coverage(s, f);
        doc.commit("Accept", s);
        answer("Save"); // only a saved version can be issued
        QVERIFY(w.window.issue_study(sent) && said.contains("Save the study first") && !doc.modified());
        answer("OK");
        QVERIFY(!w.window.issue_study(sent) && said.contains("stays as it is"));
        answer("OK");
        QVERIFY(!w.window.issue_study(path) && said.contains("file that is open"));
        QVERIFY(dock->isHidden());

        // The model goes on.
        s = w.study();
        for (auto& g : s.network.generators_mut()) g.xd_sub_pu *= 1.6, g.x2_pu *= 1.6;
        doc.commit("Weaker", s);
        doc.save(path);

        // The issued study shows what was sent out, and that it still comes out the same.
        QVERIFY(w.window.open_file(sent) && w.window.windowTitle().contains("(issued"));
        QVERIFY(!dock->isHidden() && tree->topLevelItemCount() > 2);
        QTRY_VERIFY_WITH_TIMEOUT(!runner->busy(), 60000);
        QVERIFY(note().contains("gives the same results"));
        QVERIFY(!button("Search Again")->isVisible() && button("Save Report...")->isEnabled());
        answer("OK");
        QVERIFY(!w.window.issue_study(folder.filePath("again.vail")) && said.contains("issued already"));

        // Against the model of today, first as it was solved, then with a new search.
        QVERIFY(w.window.check_issued(path));
        QTRY_VERIFY_WITH_TIMEOUT(!runner->busy(), 60000);
        QVERIFY(note().contains("different in north.vail") && note().contains("search again"));
        QVERIFY(tree->headerItem()->text(2).contains("north.vail"));
        auto* only = panel->findChild<QCheckBox*>();
        const auto shown = [&] {
            int n = 0;
            for (QTreeWidgetItemIterator it(tree, QTreeWidgetItemIterator::NotHidden); *it; ++it) n += (*it)->parent() != nullptr;
            return n;
        };
        const int all = shown();
        only->setChecked(true);
        QVERIFY(shown() > 0 && shown() < all);
        if (qEnvironmentVariableIsSet("VAIL_SHOTS")) {
            QTest::qWait(100);
            w.window.grab().save(qEnvironmentVariable("VAIL_SHOTS") + "/issued.png");
        }
        for (QTreeWidgetItemIterator it(tree); *it; ++it) tree->setCurrentItem(*it);
        button("Search Again")->click();
        QVERIFY(button("Stop")->isVisible());
        QTRY_VERIFY_WITH_TIMEOUT(!runner->busy(), 120000);
        QVERIFY(note().contains("searched for again") && !button("Search Again")->isEnabled());
        button("Show Differences")->click();
        QVERIFY(!w.window.findChild<QDockWidget*>("changes")->isHidden());

        // The report has the issued numbers.
        const QString pdf = qEnvironmentVariableIsSet("VAIL_SHOTS") ? qEnvironmentVariable("VAIL_SHOTS") + "/report.pdf" : folder.filePath("report.pdf");
        QVERIFY(w.window.save_report(pdf) && QFileInfo(pdf).size() > 5000);
        QVERIFY(panel->report("North").contains("Line 1 upgrade") && panel->report("North").contains("In north.vail"));

        // It stays as it was, and work goes on in another file.
        s = w.study();
        s.network.buses_mut()[0].name = "LATER";
        doc.commit("Edit", s);
        answer("Cancel");
        trigger(w.window, "Save");
        QVERIFY(said.contains("issued study") && doc.modified());
        doc.save(folder.filePath("next.vail"));
        QVERIFY(dock->isHidden() && !w.window.windowTitle().contains("issued") && Document::read(sent).network.buses()[0].name != "LATER");

        // Stopping a check, and closing in the middle of one.
        QVERIFY(w.window.open_file(sent));
        QVERIFY(w.window.check_issued(path, true));
        button("Stop")->click();
        QTRY_VERIFY_WITH_TIMEOUT(!runner->busy(), 60000);
        QVERIFY(!button("Stop")->isVisible() && button("Save Report...")->isEnabled());

        // Damaged results don't keep the study from opening.
        QFile file(sent);
        QVERIFY(file.open(QIODevice::ReadOnly));
        const QByteArray bytes = file.readAll();
        file.close();
        QFile cut(folder.filePath("cut.vail"));
        QVERIFY(cut.open(QIODevice::WriteOnly));
        cut.write(bytes.left(bytes.size() - 100));
        cut.close();
        QVERIFY(w.window.open_file(cut.fileName()) && note().contains("damaged") && w.study().network.buses().size() == 6);
        QVERIFY(!button("Check Against a Model...")->isEnabled());
        QVERIFY(w.window.open_file(sent));
        QVERIFY(w.window.check_issued(path, true));
    }

    void vail_files() {
#ifdef Q_OS_WIN
        // Windows opens .vail files with this program, unless the user decided otherwise.
        const QString root = "HKEY_CURRENT_USER\\Software\\Vail\\Test classes", here = QCoreApplication::applicationFilePath();
        QSettings classes(root, QSettings::NativeFormat);
        classes.clear();
        const auto command = [&] {
            classes.sync();
            return classes.value("Vail.Study/shell/open/command/.").toString();
        };
        QVERIFY(take_file_type(root, "C:/gone/vail_studio.exe") && command() == "\"C:\\gone\\vail_studio.exe\" \"%1\"");
        QVERIFY(classes.value(".vail/.").toString() == "Vail.Study");
        QVERIFY(take_file_type(root, here) && command().contains(QDir::toNativeSeparators(here))); // the other one is gone
        QVERIFY(!take_file_type(root, here));
        QVERIFY(!take_file_type(root, "C:/other/vail_studio.exe") && command().contains(QDir::toNativeSeparators(here))); // this one is still there
        classes.setValue(".vail/.", "Another.Program");
        classes.sync();
        QVERIFY(!take_file_type(root, here) && classes.value(".vail/.").toString() == "Another.Program");
        classes.clear();
#endif
        // A study from before opens, stays text when it is saved, and keeps its history in a compressed copy.
        QTemporaryDir folder;
        Pairs w;
        auto& doc = w.window.document();
        const QString old = folder.filePath("north.json"), now = folder.filePath("north.vail");
        doc.save(old);
        const auto start = [](const QString& path) {
            QFile file(path);
            return file.open(QIODevice::ReadOnly) ? file.read(2) : QByteArray();
        };
        QVERIFY(w.window.open_file(old));
        Study s = w.study();
        s.network.loads_mut()[0].p_mw += 5.0;
        doc.commit("Edit", s);
        trigger(w.window, "Save");
        QVERIFY(!doc.modified() && start(old).startsWith("{"));
        doc.save(now);
        QVERIFY(start(now) == QByteArray("\x1F\x8B") && QFileInfo(now).size() * 4 < QFileInfo(old).size());
        QVERIFY(w.window.open_file(now) && doc.history().versions().size() >= 2 && io::JsonModelIO::to_json_string(w.study()) == io::JsonModelIO::to_json_string(s));
    }

    void version_history() {
        QTemporaryDir folder;
        const QString path = folder.filePath("north.vail");
        Pairs w;
        w.window.resize(1500, 950);
        w.window.show();
        auto& doc = w.window.document();
        doc.watch().set_interval(50);
        auto* panel = w.window.findChild<HistoryPanel*>();
        auto* tree = panel->findChild<QTreeWidget*>();
        const auto button = [&](const QString& text) -> QPushButton* {
            for (auto* b : panel->findChildren<QPushButton*>()) if (b->text() == text) return b;
            return nullptr;
        };
        const auto rename = [&](int bus, const char* name) {
            Study s = w.study();
            s.network.buses_mut()[static_cast<std::size_t>(bus)].name = name;
            doc.commit("Edit", s);
        };
        // Answers the next message box, and keeps what it said.
        QString said;
        const auto answer = [&](const QString& text) {
            said.clear();
            QTimer::singleShot(0, &w.window, [&said, text] {
                auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
                if (!box) return;
                said = box->text() + "\n" + box->informativeText();
                for (auto* b : box->buttons()) if (b->text().remove('&') == text) return b->click();
                box->reject();
            });
        };
        const std::string first_name = w.study().network.buses()[0].name;

        // Each save is a version, unless nothing changed.
        doc.save(path);
        for (const char* name : {"ONE", "TWO", "THREE"}) {
            rename(0, name);
            trigger(w.window, "Save");
        }
        trigger(w.window, "Save");
        trigger(w.window, "Version History");
        QCOMPARE(tree->topLevelItemCount(), 4);
        QVERIFY(tree->topLevelItem(0)->text(3).contains("THREE"));
        QVERIFY(tree->topLevelItem(3)->text(3) == "First version" && !button("Open")->isEnabled());

        // A name waits for the next save, which adds no version for it.
        tree->setCurrentItem(tree->topLevelItem(2));
        QTimer::singleShot(0, &w.window, [] {
            auto* ask = qobject_cast<QInputDialog*>(QApplication::activeModalWidget());
            ask->setTextValue("As sent out");
            ask->accept();
        });
        button("Name...")->click();
        QVERIFY(doc.modified() && tree->topLevelItem(2)->text(2) == "As sent out");
        doc.undo_stack().undo();
        QVERIFY(!doc.modified() && tree->topLevelItem(2)->text(2).isEmpty());
        doc.undo_stack().redo();
        trigger(w.window, "Save");
        QVERIFY(!doc.modified() && tree->topLevelItemCount() == 4 && tree->topLevelItem(2)->text(2) == "As sent out");
        auto* named = panel->findChild<QCheckBox*>();
        named->setChecked(true);
        QVERIFY(tree->topLevelItem(0)->isHidden() && !tree->topLevelItem(2)->isHidden());
        named->setChecked(false);

        // Compare, export, and go back.
        tree->setCurrentItem(tree->topLevelItem(2));
        if (qEnvironmentVariableIsSet("VAIL_SHOTS")) {
            QTest::qWait(100);
            w.window.grab().save(qEnvironmentVariable("VAIL_SHOTS") + "/history.png");
        }
        button("Compare")->click();
        QVERIFY(!w.window.findChild<QDockWidget*>("changes")->isHidden() && !w.scene->differences().equipment.empty());
        const QString sent = folder.filePath("sent.vail");
        const QString id = QString::fromStdString(doc.history().versions()[2].stamp.id);
        QVERIFY(w.window.export_version(id, sent));
        answer("OK");
        QVERIFY(!w.window.export_version(id, path)); // not over the study itself
        QVERIFY(said.contains("file that is open"));
        QVERIFY(Document::read(sent).network.buses()[0].name == "ONE");
        QVERIFY(project::History(project::read_model(sent.toStdString()).text).versions().size() == 1);
        button("Open")->click();
        QVERIFY(doc.modified() && w.study().network.buses()[0].name == "ONE");
        doc.undo_stack().undo();
        QVERIFY(w.study().network.buses()[0].name == "THREE");
        doc.undo_stack().redo();
        trigger(w.window, "Save");
        QCOMPARE(tree->topLevelItemCount(), 5);

        // Clearing asks first, can be undone until the save, and leaves a note.
        const auto size = QFileInfo(path).size();
        answer("Cancel");
        button("Clear History...")->click();
        QVERIFY(said.contains("5 versions") && !doc.modified());
        answer("Clear History");
        button("Clear History...")->click();
        QVERIFY(doc.modified() && !button("Clear History...")->isEnabled() && QFileInfo(path).size() == size);
        doc.undo_stack().undo();
        QVERIFY(!doc.modified() && button("Clear History...")->isEnabled());
        doc.undo_stack().redo();
        trigger(w.window, "Save");
        QCOMPARE(tree->topLevelItemCount(), 2);
        QVERIFY(tree->topLevelItem(1)->text(3).contains("History cleared: 5 versions"));
        QFile file(path);
        QVERIFY(file.open(QIODevice::ReadOnly) && !file.readAll().contains("As sent out"));
        file.close();
        QVERIFY(w.window.open_file(path) && w.study().network.buses()[0].name == "ONE" && first_name != "ONE");

        // An exported file says what it is, and stays as it is.
        QVERIFY(w.window.open_file(sent) && w.window.windowTitle().contains("exported"));
        rename(1, "EDITED");
        answer("Cancel");
        trigger(w.window, "Save");
        QVERIFY(said.contains("exported version") && doc.modified());
        QVERIFY(Document::read(sent).network.buses()[1].name != "EDITED");
        doc.save(folder.filePath("edited.vail"));
        QVERIFY(!doc.modified() && !w.window.windowTitle().contains("exported"));
    }

    void brings_in_changes() {
        QTemporaryDir folder;
        const QString path = folder.filePath("north.vail"), copy = folder.filePath("north - line 5.vail");
        Pairs w;
        w.window.resize(1500, 950);
        w.window.show();
        auto& doc = w.window.document();
        doc.watch().set_interval(20);
        auto* review = w.window.findChild<ReviewPanel*>();
        auto* dock = w.window.findChild<QDockWidget*>("review");
        const auto rename = [&](std::size_t bus, const char* name) {
            Study s = w.study();
            s.network.buses_mut()[bus].name = name;
            doc.commit("Edit", s);
        };
        QString said;
        const auto answer = [&] {
            said.clear();
            QTimer::singleShot(0, &w.window, [&said] {
                if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) said = box->text(), box->reject();
            });
        };
        // A copy from Save As goes its own way.
        doc.save(path);
        rename(0, "COPY");
        doc.save(copy);
        rename(1, "COPY 2");
        doc.save(copy);
        QVERIFY(w.window.open_file(path));
        rename(2, "HERE");
        doc.save(path);

        QVERIFY(w.window.start_bringing_in(copy));
        QVERIFY(!dock->isHidden() && review->save_button()->text() == "Bring In" && review->save_button()->isEnabled());
        if (qEnvironmentVariableIsSet("VAIL_SHOTS")) {
            QTest::qWait(100);
            w.window.grab().save(qEnvironmentVariable("VAIL_SHOTS") + "/bring_in.png");
        }
        review->save_button()->click();
        const auto names = [&](const Study& s) { return s.network.buses()[0].name + "," + s.network.buses()[1].name + "," + s.network.buses()[2].name; };
        QVERIFY(dock->isHidden() && doc.modified() && names(w.study()) == "COPY,COPY 2,HERE");
        answer(); // it was brought in, though it isn't saved yet
        QVERIFY(!w.window.start_bringing_in(copy) && said.contains("no changes"));
        doc.undo_stack().undo();
        QVERIFY(!doc.modified() && names(w.study()) != "COPY,COPY 2,HERE");
        doc.undo_stack().redo();
        doc.save(path);
        QVERIFY(names(Document::read(path)) == "COPY,COPY 2,HERE");
        QVERIFY(doc.history().versions()[0].brought.size() == 1 && doc.history().versions()[0].brought[0].file == "north - line 5.vail");
        answer();
        QVERIFY(!w.window.start_bringing_in(copy) && said.contains("no changes"));

        // The copy goes on. Only what is new is asked for, and the next time starts from there.
        QVERIFY(w.window.open_file(copy));
        rename(3, "COPY 3");
        doc.save(copy);
        QVERIFY(w.window.open_file(path));
        rename(0, "CHANGED BACK");
        QVERIFY(w.window.start_bringing_in(copy) && review->save_button()->isEnabled());
        review->save_button()->click();
        QVERIFY(w.study().network.buses()[0].name == "CHANGED BACK" && w.study().network.buses()[3].name == "COPY 3");
        doc.save(path);

        // A file that has nothing to do with this one can only be compared.
        {
            Document other;
            other.reset({benchmarks::create_ieee14_protection_benchmark(), {}, {}});
            other.save(folder.filePath("other.vail"));
        }
        answer();
        QVERIFY(!w.window.start_bringing_in(folder.filePath("other.vail")) && said.contains("no version in common"));

        // OneDrive renames the file of the one who was later. It is found, and offered.
        auto* offer = w.window.findChild<QToolButton*>("copies");
        QVERIFY(offer->isHidden());
        const QString renamed = folder.filePath("north-LAPTOP.vail");
        QVERIFY(QFile::copy(path, renamed));
        {
            Document laptop;
            laptop.open(path);
            Study s = laptop.study();
            s.network.buses_mut()[4].name = "LAPTOP";
            laptop.commit("Edit", s);
            laptop.save(path); // named north.vail when it was saved
        }
        QVERIFY(QFile::remove(folder.filePath("swap.vail")) || true);
        QVERIFY(QFile::rename(path, folder.filePath("swap.vail")) && QFile::rename(renamed, path) && QFile::rename(folder.filePath("swap.vail"), renamed));
        QVERIFY(w.window.open_file(path));
        QTRY_VERIFY(!offer->isHidden());
        QVERIFY(offer->text().contains("north-LAPTOP.vail"));
        offer->click();
        QVERIFY(!dock->isHidden());
        review->save_button()->click();
        QVERIFY(w.study().network.buses()[4].name == "LAPTOP" && offer->isHidden());
        doc.undo_stack().undo();
        QVERIFY(!offer->isHidden());
        doc.undo_stack().redo();
        doc.save(path);
        QVERIFY(offer->isHidden());
    }

    void keeps_unsaved_work() {
        const auto clear = [] {
            for (const auto& left : WorkCopy::left_behind()) WorkCopy::remove(left);
        };
        clear();
        QTemporaryDir folder;
        const QString path = folder.filePath("north.vail");
        const QString kept = local_folder("unsaved");
        const auto folders = [&] { return QDir(kept).entryList(QDir::Dirs | QDir::NoDotAndDotDot); };
        const auto rename = [](Document& doc, const char* name) {
            Study s = doc.study();
            s.network.buses_mut()[0].name = name;
            doc.commit("Rename", s);
        };
        const auto crash = [&] { // as a program that ended leaves it, with the lock of a process that is gone
            const QString from = kept + "/" + folders().value(0), to = kept + "/crashed";
            QDir().mkpath(to);
            for (const char* f : {"/about.json", "/study.json", "/base.json"}) QFile::copy(from + f, to + f);
            QProcess gone;
            gone.start(QApplication::applicationFilePath(), {"-functions"});
            const auto id = gone.processId();
            gone.waitForFinished();
            QFile lock(to + "/open");
            if (lock.open(QIODevice::WriteOnly)) {
                lock.write(QString("%1\nvail_app_tests\n%2\n%3\n%4\n").arg(id).arg(QSysInfo::machineHostName(), QString(QSysInfo::machineUniqueId()), QString(QSysInfo::bootUniqueId())).toUtf8());
            }
        };
        {
            Document doc;
            doc.work_copy().set_interval(20);
            doc.reset({benchmarks::create_aspen_benchmark_6bus(), {}, {}});
            QTest::qWait(150);
            QVERIFY(folders().isEmpty()); // nothing to lose
            doc.save(path);
            rename(doc, "FIRST"); // the first change counts too
            QTRY_VERIFY(folders().size() == 1 && QFile::exists(kept + "/" + folders()[0] + "/study.json"));
            QVERIFY(WorkCopy::left_behind().empty()); // it is open
            doc.undo_stack().undo();
            QVERIFY(folders().isEmpty());
            doc.undo_stack().redo();
            project::Pending pending; // what the next save has to do comes back too
            pending.clear = true;
            pending.names["v"] = "Sent";
            pending.brought.push_back({"copy.vail", "a", {"b", "c"}});
            doc.commit("Clear History", doc.study(), pending, Document::Change::Drawing);
            QTRY_VERIFY(folders().size() == 1 && QFile::exists(kept + "/" + folders()[0] + "/study.json"));
            crash();
            doc.save(path);
            QCOMPARE(folders(), QStringList{"crashed"});
        }
        QCOMPARE(WorkCopy::left_behind().size(), 1u);
        QCOMPARE(WorkCopy::left_behind()[0].path, path);

        // The work comes back as unsaved, and still belongs to the version that it started from, so it can't overwrite the newer file.
        MainWindow window;
        window.show();
        QTimer::singleShot(0, &window, [] {
            auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
            if (box) box->defaultButton()->click();
        });
        QVERIFY(window.offer_recovery());
        auto& doc = window.document();
        QVERIFY(doc.modified() && doc.path() == path && doc.study().network.buses()[0].name == "FIRST");
        QVERIFY(doc.base() && doc.base()->network.buses()[0].name != "FIRST"); // so it can be reviewed
        const auto& pending = doc.pending();
        QVERIFY(pending.clear && pending.names.at("v") == "Sent" && pending.brought.size() == 1 && pending.brought[0].with.size() == 2);
        QVERIFY(doc.history().versions().size() == 1);
        QVERIFY_THROWS_EXCEPTION(project::FileChanged, doc.save(path));
        QVERIFY(WorkCopy::left_behind().empty() && folders().size() == 1); // kept on until it is saved
        doc.save(folder.filePath("mine.vail"));
        QVERIFY(folders().isEmpty() && !doc.modified());
    }

    void compares_with_a_file() {
        QTemporaryDir folder;
        const QString path = folder.filePath("north.vail");
        Pairs w;
        w.window.resize(1500, 950);
        w.window.show();
        auto& doc = w.window.document();
        doc.save(path);
        auto* panel = w.window.findChild<ComparePanel*>();
        auto* tree = panel->findChild<QTreeWidget*>();
        auto* dock = w.window.findChild<QDockWidget*>("changes");
        QVERIFY(dock->isHidden());

        trigger(w.window, "Compare with Saved Version");
        QVERIFY(!dock->isHidden() && panel->changes().empty() && tree->topLevelItemCount() == 0);

        // It follows every change, and marks what differs.
        Study s = w.study();
        s.network.lines_mut()[0].x1_pu *= 1.2;
        s.relay_groups[1].distance_zones[0].reach_ohms *= 0.9;
        s.network.buses_mut()[5].pos_x += 40.0;
        Generator g;
        g.id = 9;
        g.name = "NEW";
        g.bus_id = 2;
        s.network.generators_mut().push_back(g);
        edit::remove(s, {{Kind::Load, s.network.loads()[0].id}, {Kind::Line, 3}});
        diagram::place_missing(s.network);
        doc.commit("Several", s);
        QTRY_VERIFY(!panel->changes().empty());
        const auto& marks = w.scene->differences();
        QVERIFY(marks.equipment.at({Kind::Line, 1}) == Difference::Changed);
        QVERIFY(marks.equipment.at({Kind::Generator, 9}) == Difference::Added);
        QCOMPARE(marks.gone.size(), 2u);
        QVERIFY(w.scene->place_of_gone({Kind::Line, 3}) && !w.scene->item({Kind::Line, 3}));
        QVERIFY(!marks.relays.empty());
        QVERIFY(!marks.equipment.contains({Kind::Bus, s.network.buses()[5].id})); // it only moved
        panel->findChildren<QCheckBox*>()[0]->setChecked(true);
        QVERIFY(w.scene->differences().equipment.contains({Kind::Bus, s.network.buses()[5].id}));
        if (qEnvironmentVariableIsSet("VAIL_SHOTS")) w.window.grab().save(qEnvironmentVariable("VAIL_SHOTS") + "/changes.png");

        // A row leads to what it is about.
        const auto find = [&](const QString& text) -> QTreeWidgetItem* {
            for (QTreeWidgetItemIterator it(tree); *it; ++it) {
                if ((*it)->text(0).contains(text)) return *it;
            }
            return nullptr;
        };
        QVERIFY(find("X1"));
        tree->setCurrentItem(find("X1"));
        QCOMPARE(w.scene->selected(), (std::vector<Ref>{{Kind::Line, 1}}));
        auto* zone = find("Distance zone");
        QVERIFY(zone && zone->parent()->text(0) == QString::fromStdString(s.relay_groups[1].name));
        tree->setCurrentItem(zone);
        QCOMPARE(w.relays->selected()->relay, s.relay_groups[1].id);
        tree->setCurrentItem(find(QString::fromStdString(w.study().network.generators().back().name)));
        zone->setExpanded(false);

        // What the user chose to see stays through the next change. Nothing that is drawn as deleted can be clicked.
        doc.undo_stack().undo();
        QTRY_VERIFY(panel->changes().empty());
        QVERIFY(w.scene->differences().equipment.empty() && !w.scene->place_of_gone({Kind::Line, 3}));
        doc.undo_stack().redo();
        QTRY_VERIFY(!panel->changes().empty());
        QVERIFY(!find("Distance zone")->isExpanded() && find("Distance zone")->parent()->isExpanded());
        panel->findChild<QLineEdit*>()->setText("x1");
        QCOMPARE(panel->shown().size(), 2u); // the deleted line had one too
        QCOMPARE(panel->rows().size(), 3);
        panel->findChild<QLineEdit*>()->clear();
        QVERIFY(panel->rows().size() > 5);
        save_csv(folder.filePath("changes.csv"), panel->rows());
        QFile csv(folder.filePath("changes.csv"));
        QVERIFY(csv.open(QIODevice::ReadOnly) && csv.readAll().startsWith("\xEF\xBB\xBFType,Name,Part of,Change,Value,Before,Now\r\n"));

        // Colors follow the theme, also of what is gone.
        ThemeManager::instance().apply("light");
        QVERIFY(w.scene->place_of_gone({Kind::Line, 3}));
        if (qEnvironmentVariableIsSet("VAIL_SHOTS")) w.window.grab().save(qEnvironmentVariable("VAIL_SHOTS") + "/changes_light.png");
        ThemeManager::instance().apply("dark");

        // Saving does not change what it is compared with. Closing the panel or opening another study ends it.
        doc.save(path);
        QVERIFY(!panel->changes().empty());
        dock->close();
        QTRY_VERIFY(w.scene->differences().gone.empty() && w.scene->differences().equipment.empty());
        trigger(w.window, "Compare with Saved Version");
        QVERIFY(!dock->isHidden() && panel->changes().empty());
        w.window.load_sample({benchmarks::create_ieee14_protection_benchmark(), {}, {}});
        QVERIFY(dock->isHidden());
    }

};

QTEST_MAIN(AppTest)
#include "test_app.moc"
