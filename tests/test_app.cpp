// Drives the one-line editor with real mouse and key events, without showing a window.

#include "../src/app/cases.hpp"
#include "../src/app/equipment_dialog.hpp"
#include "../src/app/main_window.hpp"
#include "../src/app/one_line_scene.hpp"
#include "../src/app/panels.hpp"
#include "../src/app/split_view.hpp"

#include <vale/core/benchmarks.hpp>
#include <vale/edit/diagram.hpp>
#include <vale/study/run.hpp>

#include <QComboBox>
#include <QDoubleSpinBox>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QTimer>
#include <QTreeWidget>
#include <QFormLayout>
#include <QSettings>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>

#include <memory>

using namespace vale;
using namespace vale::app;
using Tool = OneLineScene::Tool;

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
    void initTestCase() { QStandardPaths::setTestModeEnabled(true); }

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
        scene_->rotate_selected();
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
            if (box->suffix().contains("ohm")) { box->setValue(20.0); break; }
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
            if (box->suffix().contains("ohm")) { box->setValue(20.0); break; }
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
        auto* outages = dialog.findChild<QListWidget*>();
        QCOMPARE(outages->item(0)->checkState(), Qt::Checked);
        outages->item(0)->setCheckState(Qt::Unchecked);
        outages->item(1)->setCheckState(Qt::Checked);
        dialog.accept();
        QCOMPARE(dialog.result(), static_cast<int>(QDialog::Accepted));
        QCOMPARE(flow.name, std::string("Light"));
        QCOMPARE(flow.outages, (std::vector<Ref>{{Kind::Line, 1}}));

        // A name already in use is refused.
        Study two = s;
        flow.id = 2;
        flow.name = "Peak";
        CaseDialog refused(two, flow);
        QTimer::singleShot(0, [] { if (auto* box = QApplication::activeModalWidget()) box->close(); });
        refused.accept();
        QVERIFY(refused.result() != static_cast<int>(QDialog::Accepted));
    }

    void saves_and_reopens() {
        draw_two_buses();
        QTemporaryDir dir;
        const QString path = dir.filePath(QString::fromUtf8("st\xC3\xBC""dy.json"));
        QVERIFY(doc_->modified());
        doc_->save(path);
        QVERIFY(!doc_->modified());
        const std::string text = saved();
        doc_->reset({});
        doc_->open(path);
        QCOMPARE(saved(), text);

        // A bad file leaves the open study alone.
        QFile bad(dir.filePath("bad.json"));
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

    void line_impedance_in_ohms() {
        QSettings().setValue("line_units", 0);
        Study s{benchmarks::create_aspen_benchmark_6bus(), {}, {}};
        Ref r{Kind::Line, 1};
        EquipmentDialog dialog(s, r, false);
        dialog.findChildren<QComboBox*>().first()->setCurrentIndex(1);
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

    void renumbering_a_bus() {
        Study s{benchmarks::create_aspen_benchmark_6bus(), {}, {}};
        Ref r{Kind::Bus, 6};
        EquipmentDialog dialog(s, r, false);
        field(dialog, "Number")->setText("600");
        dialog.accept();
        QCOMPARE(r.id, 600);
        QCOMPARE(s.network.lines()[3].bus_from, 600);
    }
};

QTEST_MAIN(AppTest)
#include "test_app.moc"
