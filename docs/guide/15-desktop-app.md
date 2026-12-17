# The desktop application

This chapter explains how the window that you work in is built. You don't need to know Qt, the library that draws it: the chapter
introduces each Qt idea where Vail uses it. After that, you follow one edit and one fault click through the code, from the mouse to the
numbers on the diagram.

> **In this chapter:** You learn how to do the following:
>
> - Name the parts of the window, and find the class behind each of them.
> - Explain why every change can be undone, and what a *snapshot* of a study is.
> - Follow an edit and a fault click step by step through the code.
> - Predict how the diagram routes a line, and which way a fault arrow points.
> - Say which calculations run in the background, and which ones hold the window.

## Three layers {#layers}

The application is three parts on top of each other, and each part knows only the ones below it:

- `vail_core` holds the model, the solvers, the studies, and the geometry of the diagram. It contains no Qt.
- `vail_app` is a library with every window, panel, and dialog. It uses `vail_core` and Qt 6.
- `vail_studio` is the program that you start. Its source is one short file, `main.cpp`.

This split has two benefits. Python scripts and the tests use the same calculations as the window, because the calculations don't
live in the window. The tests can also build the whole window without the program, as
[Test the application without a person](#testing) explains.

## The window and its parts {#window}

The following picture shows the main window with the sample network, two studies, and a fault from a coverage check.

![The main window. Numbered marks show the title bar with the menus, the toolbar, the banner, the Equipment and Studies panels, the diagram, the Relays panel with its pairs, and the status bar.](images/15-window.png "The main window in the **Light** theme, with nine numbered parts.")

The following table names each part and the class that implements it. A *class* is a piece of a C++ program that keeps some data
together with the functions that work on it.

| Part | What it is | Class |
| --- | --- | --- |
| 1 | Title bar, with the menus **File**, **Edit**, **Draw**, **View**, **Study**, and **Script** | `TitleBar`, `MainWindow` |
| 2 | Toolbar. Every button is also in a menu. **Show** picks the quantity written on the diagram | `MainWindow` |
| 3 | Banner. It appears while the diagram shows other conditions than the base model | `MainWindow` |
| 4 | **Equipment**: everything in the study, with a search box | `EquipmentList` |
| 5 | **Studies**: studies, contingencies, and single cases | `CaseList` |
| 6 | The one-line diagram | `OneLineScene`, `OneLineView` |
| 7 | **Relays**: the relays by breaker. The **Inspector** is behind it, on the other tab | `RelaysPanel` |
| 8 | Coordination pairs of the selected relay | `RelaysPanel` |
| 9 | Status bar: hints, the case on screen, and the size of the network | `MainWindow` |

Some panels stay closed until they have something to show: **Model Check**, **Fault Levels**, **Changes**, **Scripts**, **Output**,
and **Results**. Two more windows open beside the main one. The coordination window has the relay charts, and the power flow window has a
table for each power flow study. They have no parent window, so each has its own button in the taskbar and can sit on another monitor.

## Five Qt ideas {#qt}

Qt is a C++ library for desktop applications. The following five ideas explain most of the code in `src/app`:

- **Widget.** A rectangle on the screen that draws itself and reacts to the mouse and keyboard: a button, a table, or a whole window.
  Widgets sit inside other widgets, and a *layout* decides where each one goes.
- **Event loop.** The last line of `main.cpp` calls `exec()`, which waits for events: a mouse move, a key, a timer. It hands each event
  to one function, waits until that function returns, and takes the next event. Nothing on the screen moves while a function runs. That
  is why a long calculation must not run there.
- **Signal and slot.** A *signal* is an announcement by one object, such as "a fault was requested at line 1, at 20%". A *slot* is a
  function that runs when the signal is sent. `connect` joins the two. The sender doesn't know who listens, so a panel can be built and
  tested without the window.
- **Graphics scene and view.** A *scene* is a large plane with items on it, in coordinates of its own. A *view* is a widget that shows a
  part of the scene at some zoom. Two views can show the same scene.
- **Model and view.** A *model* answers questions such as "what is in row 5, column 2?", and a table view draws the answers. The view
  asks only for the rows that are visible. Vail uses this for tables that scripts send, which can be long.

## Start-up {#start-up}

The following excerpt is most of the program's main function.

```cpp src/app/main.cpp
int main(int argc, char** argv) {
    QApplication app(argc, argv);
    QApplication::setOrganizationName("Vail");
    QApplication::setApplicationName("Vail");
    // ...
    vail::app::ThemeManager::instance().apply(QSettings().value("theme").toString());
    QApplication::setWindowIcon(QIcon(":/icons/vail.svg"));
    vail::app::use_own_title_bars();
    vail::app::take_file_type();

    vail::app::MainWindow window;
    window.show();
    window.restore_scripts();
    const QStringList args = QApplication::arguments();
    if (!window.offer_recovery() && args.size() > 1) window.open_file(args.at(1));
    return QApplication::exec();
}
```

It runs in this order:

1. `QApplication` starts Qt. The two names decide where Qt keeps your settings.
2. The theme is applied before any window exists, so the window never appears in the wrong colors.
3. On Windows, `take_file_type()` makes the system open `.vail` files with this program. It writes only under the keys of the current user, and leaves the choice
   alone if you gave these files to another program, or if another copy of Vail has them and still exists.
4. The constructor of `MainWindow` builds the document, the diagram, every panel, the menus, and the two study windows, and connects
   them. It then restores the size and layout from the last session.
5. `restore_scripts()` opens the scripts that were open last time. It never runs them.
6. If Vail stopped with unsaved work the last time, `offer_recovery()` [offers it](14-study-files.md#local-copies). Otherwise, if the command line has a
   file name, Vail opens that study. The system passes the name this way when you double-click a file.
7. `exec()` starts the event loop, and returns when you close the window.

The omitted lines copy settings that were saved under the name "Vale", if there are none under "Vail".

## The document owns the study {#document}

A *study* is one value: the network, the relays, and the saved cases. [The network model](06-network-model.md) describes what is in it.
The window has exactly one open study, and one object owns it: the `Document`. Every panel reads from it. Nobody changes it in place.

### Snapshots and undo {#undo}

To change the study, code makes a copy, edits the copy, and hands it to `commit`. The document never edits its own study. It puts the
edited copy in the place of the old one, and keeps the old one for undo. The following excerpt is the undo command and the two
functions around it.

```cpp src/app/document.cpp
/// Holds the study before and after a change. Neighboring commands share the copy between them.
class StudyCommand : public QUndoCommand {
public:
    // ...
    void undo() override { doc_.show(before_, change_); }
    void redo() override { doc_.show(after_, change_); }

private:
    // ...
    std::shared_ptr<const Study> before_;
    std::shared_ptr<const Study> after_;
};
// ...
void Document::show(std::shared_ptr<const Study> study, Change change) {
    study_ = std::move(study);
    ++revision_;
    emit changed(change);
}

void Document::commit(const QString& description, Study edited, Change change) {
    undo_.push(new StudyCommand(/* ... */ std::make_shared<const Study>(std::move(edited)), change));
}
```

`std::shared_ptr<const Study>` is a pointer that counts its users. The study stays in memory while someone still points at it, and
`const` means that no one can change it. `push` puts the command on the undo stack and calls its `redo()`, so a first change, an undo,
and a redo all take the same path through `show()`.

![Four copies of a study with three commands above them. Each command points at the copy before it and the copy after it, so neighbors share one.](figures/15-undo.svg "Undo is a change of pointer. Three commands need four copies of the study, not six.")

> **Key idea:** Undo in Vail doesn't reverse an operation. It shows an earlier copy of the whole study. Any change that can be committed
> can be undone, without code for that particular change.

The method costs memory: one copy of the study for each step, with a limit of 200 steps. A copy is only numbers and names, without
results or pictures. In return, background work gets a free benefit. A thread can keep the pointer to a study and read it for as long as
it needs, while you keep editing.

The document also keeps two counters, and it saves the study safely:

- `revision` goes up with every change, undo and redo included. Scripts use it to find out whether their copy is out of date.
- `opened` goes up when another study takes the place of this one, so a panel knows when to forget its selection.
- Saving writes a temporary file and swaps it into place, so a failed save keeps the previous version.
- If someone else saved the file since you opened it, saving is refused. The document also keeps the study
  as it was in the file, and the [review](14-study-files.md#review) starts from that.

Two helpers work beside the document. `WorkCopy` writes unsaved work to your computer in the background. `FileWatch` looks every 30 seconds
whether the file has a newer version. A server that doesn't answer can block a program for minutes, so each look runs in a thread
that the window never waits for.

The undo stack remembers which step was saved. If you undo back to that step, the study counts as saved again.

### The four kinds of change {#change-kinds}

A commit says what it changed. The following table shows how the listeners use that to do only the work that is needed.

| Kind | What changed | What happens to results |
| --- | --- | --- |
| `Network` | Equipment or its data | Power flow results go away. The fault on screen is solved again |
| `Drawing` | Only positions | Everything stays |
| `Relays` | Only relays | Currents and voltages stay. Operating times are worked out again |
| `Cases` | Only saved cases and studies | The fault stays, unless its saved case or the open conditions changed |

After every kind except `Drawing`, the saved studies are solved again in the background. The following excerpt is the window's answer to
the signal.

```cpp src/app/main_window.cpp
connect(&doc_, &Document::changed, this, [this](Document::Change change) {
    const bool switched = follow_contingency(change == Document::Change::Network);
    follow_pairs(change);
    // ...
    coordination_->set_study(doc_, scene_->fault(), change);
    relays_->set_study(doc_, scene_->fault(), change);
    if (change != Document::Change::Drawing) {
        cases_->show_cases(doc_.study());
        solve_studies();
    }
    if (change == Document::Change::Cases) follow_cases(switched);
    if (change == Document::Change::Network) {
        shown_flow_.reset(); // the diagram has dropped it too
        // ...
        equipment_->show_network(doc_.network());
        run_fault(); // keep the fault on screen up to date with the model
        update_shown();
    }
    update_actions();
});
```

The text from `[this](...)` to the closing brace is a *lambda*: a function without a name. It runs each time that the document sends
`changed`.

## Panels emit signals, the window commits {#signals}

A panel never changes the study. It shows data, and it sends a signal when you ask for something: `edited`, `delete_requested`,
`pair_switched`. `MainWindow` receives the signal, makes the copy, edits it, and commits. The diagram is the one exception. It commits
its own changes, because a drag or a placed bus is a change that only the diagram understands. The following figure shows both ways.

![The diagram commits to the document directly. Panels send signals to the main window, which commits. Scripts send requests to the main window. The document announces each change to the diagram, the window, and the panels.](figures/15-owners.svg "Changes flow to the right, into the document. News flows back to the left.")

The following excerpt shows the pattern in full. Two panels can change relays: the **Relays** panel through its settings, and the
coordination window when you drag a curve. Both are connected to the same function.

```cpp src/app/main_window.cpp
const auto change_relays = [this](const QString& what, const /* ... */& relays) {
    Study edited = doc_.study();
    edited.relay_groups = relays;
    study::forget_missing_relays(edited);
    doc_.commit(what, std::move(edited), Document::Change::Relays);
};
connect(coordination_, &CoordinationPanel::edited, this, change_relays);
connect(relays_, &RelaysPanel::edited, this, change_relays);
```

To find out who can change the study, search the code for `commit(`. There is no other way in, except for opening another study.

Work that keeps several parts of the study consistent isn't in the window at all. When you delete a bus, the lines on it must go, with
their relays, pairs, and cases. The functions in `src/edit/study_edit.cpp` and `src/edit/relay_edit.cpp` do this. The window and the
Python module call the same ones.

## The life of one edit {#life-of-an-edit}

Suppose that you change the reactance of `LINE_2_3_CKT1` from 0.08 to 0.1 per unit while a fault is on screen. The following diagram
shows who calls whom, from top to bottom.

![Sequence diagram with twelve steps between you, the scene, the equipment dialog, the document, and the main window.](figures/15-edit.svg "The life of one edit. The study changes at one moment only, in step 8.")

The following excerpt is steps 2 to 7.

```cpp src/app/one_line_scene.cpp
void OneLineScene::edit_properties(Ref ref) {
    if (!edit::exists(doc_.network(), ref)) return;
    Study draft = doc_.study();
    if (!editor_(draft, ref, false)) return;
    select_after_rebuild_ = {ref};
    doc_.commit(tr("Edit Properties"), std::move(draft));
}
```

`draft` is a full copy of the study, and `editor_` is the function that opens the equipment dialog on it. If you click **Cancel**, the
draft is thrown away. If you click **OK** without a change, the dialog compares the draft before and after, and returns false as well.
Neither leaves a step on the undo stack.

The change of kind `Network` then runs through the program:

1. The diagram drops its power flow and fault results, and builds every item again.
2. The relay panels receive the new study.
3. The background runner receives it too, if there are studies, or pairs to judge.
4. The main window hides the model check and the fault levels, because they may no longer be true.
5. The fault settings are still in the fault panel, so the window solves the fault again and writes the new currents.

> **Try it:** Click **File > Open Sample > 6-Bus Protection System**. Place a fault on `LINE_2_3_CKT1`, then press **S** and double-click
> `LINE_2_3_CKT2`. On the **Impedance** tab, change its positive-sequence X, and click **OK**. The currents change at once. Press
> **Ctrl+Z**, and they return to the earlier values, because undo is a change like any other.

## The life of one fault click {#life-of-a-fault}

To place a fault, press **F**, and then click a bus or a line. The following diagram shows what happens for a click 20% along a line.

![Sequence diagram with eleven steps between you, the scene, the main window, the fault panel, and the core library.](figures/15-fault.svg "The life of one fault click. The study doesn't change, so nothing goes onto the undo stack.")

The diagram turns the click into a place. If a bus bar is within 14 units of the pointer, the fault is at the bus. Otherwise Vail takes
the line under the pointer, and measures how far along the *drawn* path you clicked. It sends that as a signal, and the window answers:

```cpp src/app/main_window.cpp
connect(scene_, &OneLineScene::fault_requested, this, [this](Ref at, double percent) {
    fault_panel_->leave_case();
    fault_panel_->set_location(doc_.network(), at,
                               std::clamp(std::round(10.0 * percent) / 10.0, 0.1, 99.9));
    inspector_->setCurrentWidget(fault_panel_);
    run_fault();
});
```

The window rounds the place to 0.1%, and keeps it between 0.1% and 99.9%. The fault panel holds every other setting: the type, the
phases, the fault impedance, and the pre-fault voltage. The following part of `run_fault` asks the panel for a complete description and
solves it.

```cpp src/app/main_window.cpp
const auto fault = fault_panel_->fault();
fault_panel_->set_location(net, at, fault.percent); // its name may have changed
auto solved = study::run(net, fault);
show_issues(solved.issues);
shown_flow_.reset();
if (solved.result) {
    fault_panel_->show_result(net, &*solved.result);
    scene_->set_fault(std::move(solved.result), &fault);
    // ...
} else {
    QString why = QString::fromStdString(solved.problem);
    // ...
    fault_panel_->show_result(net, nullptr, why);
}
update_shown();
```

`study::run` is in the core library, and solves saved fault cases too. If the fault can't be solved, the result is empty and `problem`
says why, in a sentence that the panel shows. `update_shown()` then gives the result to the **Relays** panel, which writes operating
times, and to the coordination window, which draws the fault on its charts.

When you change a setting in the fault panel, the panel sends `changed()`, and `run_fault` runs again. That is why a new distance or
fault type shows its result without another button.

## The one-line diagram {#diagram}

The diagram is three classes and a geometry library. `OneLineScene` is the plane, and turns mouse actions into changes.
`EquipmentItem` draws one piece of equipment. `OneLineView` shows the scene, zooms, and pans. The routing of lines is in
`src/edit/diagram.cpp`, without Qt.

Positions are in *units*. A unit is one pixel at 100% zoom, and the grid has a step of 10 units. The study file stores where each bus bar
is, how long it is, whether it stands or lies, and where along the bar each branch and piece of equipment connects.

### Items draw from a context

An item holds no data about its equipment. It knows its kind and number, and looks everything else up in the following structure when it
draws.

```cpp src/app/one_line_items.hpp
/// What the items draw from. During a drag the network is a working copy that follows the mouse.
struct DrawContext {
    const NetworkModel* network{nullptr};
    const powerflow::PowerFlowResult* results{nullptr};
    const shortcircuit::FaultResult* fault{nullptr};
    std::set<Ref> outages;  // out of service in the case or contingency on screen
    std::set<Ref> restored; // in service there, although not in the base model
    FaultQuantity quantity{FaultQuantity::PhaseA};
    DiagramColors colors;
    std::map<Ref, int> lanes; // separates parallel branches between the same two buses
    // ...
};
```

After each change of the document, the scene deletes all its items and makes them again. That removes a whole class of errors: an item
can't show old data, because it has none.

### Routing and lanes {#routing}

A branch without bends of its own is routed at right angles. If both bars stand upright, the branch leaves the first bar horizontally,
runs up or down in the middle, and arrives horizontally at the second bar. The following excerpt finds these four points.

```cpp src/edit/diagram.cpp
/// Both bars vertical, so the branch leaves and arrives horizontally.
std::vector<DiagramPoint> between_vertical_bars(DiagramPoint a, DiagramPoint b, int lane) {
    if (std::abs(a.y - b.y) < 0.5 && std::abs(a.x - b.x) > 0.5) return {a, b};
    const Real shift = lane * kLanePitch;
    const Real x = (std::abs(a.x - b.x) >= 2.0 * kStub)
        ? std::clamp(snap(0.5 * (a.x + b.x)) + shift, /* ... */)
        : (lane >= 0 ? std::max(a.x, b.x) + kLoopReach + shift : /* ... */);
    return {a, {x, a.y}, {x, b.y}, b};
}
```

The place of the middle run is the midpoint between the bars, rounded to the grid, plus a *lane* of 10 units each:

$$x = \text{round to grid}\left(\frac{x_a + x_b}{2}\right) + 10 \cdot \text{lane} \tag{1}$$

Two bars almost above each other have no room between them. In that case the branch swings out 70 units to the side. A branch between
an upright and a flat bar has one corner and no lane.

Lanes keep branches apart. For each branch in turn, Vail tries the lanes 0, 1, −1, 2, −2, and so on up to 12 on each side, and adds up a
cost for each. The cheapest lane wins, and the first one wins a tie. The following table lists the costs.

| What the route does | Cost |
| --- | --- |
| Leaves the middle | 1 for each lane |
| Crosses another branch | 3 for each crossing |
| Runs beside another branch, 5 to 15 units away | 20 |
| Runs on top of another branch, less than 5 units away | 200 |
| Passes over the bar of another bus | 200 |
| Passes over an equipment symbol, a bus name, or the text of equipment | 60, 40, or 30 |

The following figure shows one line of the sample in three lanes, with the cost of each.

![Three small diagrams of two parallel lines. In lane 0 the lines share a vertical run, in lane 1 the runs are 10 units apart, in lane 2 they are 20 units apart.](figures/15-lanes.svg "The second of two parallel lines in three lanes. Vail draws the one on the right.")

Branches with bends that you made, and branches without a middle run, are placed first and never move. The others go around them.

### Worked example: the lane of a parallel line {#lane-example}

`LINE_2_3_CKT1` and `LINE_2_3_CKT2` both join bus 2 at $x = 420$ and bus 3 at $x = 860$. When Vail opens the sample, it gives the first
line the heights 240 and 180 at the two bars, and the second line 260 and 200. Where do the middle runs go?

1. The midpoint is $(420 + 860)/2 = 640$, which is on the grid.
2. The first line has nothing in its way. Lane 0 costs 0, so its middle run is at $x = 640$.
3. For the second line, lane 0 puts the middle run at 640 as well, on top of the first one. The cost is $0 + 200 = 200$.
4. Lane 1 puts it at 650. That is 10 units away, which is too close to tell apart: $1 + 20 = 21$.
5. Lane 2 puts it at 660, and 20 units is far enough: $2 + 0 = 2$.
6. The lanes to the left cost more than 2, because there the second line crosses the first one.

The second line takes lane 2. In the screenshot of the next section, the two middle runs are 20 units apart.

### Fault results and arrows {#arrows}

After a fault, the diagram writes the current that leaves each bus into each branch, and the voltage of each bus. The following picture
is a part of the sample with a three-phase fault 20% along the first line.

![Buses 2 and 3 with two parallel lines between them. Red text gives the current leaving each bus, and red arrows show its direction.](images/15-arrows.png "A three-phase fault 20% along `LINE_2_3_CKT1`. The arrows show which way current flows to the fault.")

The numbers alone don't show a direction. A current of 537 A at 92° that leaves bus 2 is also a current of 537 A at −88° that enters it.
An alternating current has no direction of its own, so Vail compares it with the current into the fault. In a mostly inductive network,
everything that feeds the fault is nearly in phase with the fault current. The following excerpt is the comparison, where `i` is the
current in the branch and `f` is the current into the fault.

```cpp src/app/one_line_items.cpp
Real along = 0.0, sizes_i = 0.0, sizes_f = 0.0;
for (const auto& [counts, a, b] :
     {std::tuple{zero, i.v0, f.v0}, {positive, i.v1, f.v1}, {negative, i.v2, f.v2}}) {
    if (!counts) continue;
    along += (a * std::conj(b)).real();
    sizes_i += std::norm(a);
    sizes_f += std::norm(b);
}
const Real least = 0.1 * std::sqrt(sizes_i * sizes_f);
return sizes_i <= 0.0 || sizes_f <= 1e-12 ? 0 : along > least ? 1 : along < -least ? -1 : 0;
```

If only one sequence is present, the test comes down to the cosine of the angle between the two currents. The arrow points away from the
bus under the following condition:

$$\cos\left(\theta_I - \theta_F\right) > 0.1 \tag{2}$$

A cosine below −0.1 turns the arrow around. In between, where the angle is within about 6° of a right angle, there is no arrow. A
sequence or ground quantity is compared with its own part of the fault current. A phase current is compared through all three sequences
together, because a phase that isn't faulted has no fault current to compare with.

### Worked example: which way the arrow points {#arrow-example}

The fault current is 3888 A at −87.9°. At bus 2, the second line carries 537 A at 92.5°.

1. The angle between them is $92.5 - (-87.9) = 180.4°$.
2. Its cosine is $-1.000$, which is less than −0.1.
3. The arrow points toward bus 2. Current comes from bus 3 over the healthy line, and turns back at bus 2 into the faulted one.

### Both examples from a script

The following output comes from a script that works out both examples. It reads the positions from a study file, and the currents from
Vail's solution of the fault.

<!-- output: ch15_diagram.py -->
```output
Parallel lines: ends from the study file
  LINE_2_3_CKT1  (420, 240) to (860, 180)
  LINE_2_3_CKT2  (420, 260) to (860, 200)
  middle run of CKT1 in lane 0: x = 640
  CKT2 in lane 0: x = 640, cost 0 + 200 = 200
  CKT2 in lane 1: x = 650, cost 1 + 20 = 21
  CKT2 in lane 2: x = 660, cost 2 + 0 = 2

Fault current 3888 A at -87.9 degrees
  current leaving a bus       amps    angle  cosine  arrow
  LINE_2_3_CKT1 at bus 2    2574   -87.9   1.000  away from the bus
  LINE_2_3_CKT1 at bus 3    1321   -87.7   1.000  away from the bus
  LINE_2_3_CKT2 at bus 2     537    92.5  -1.000  toward the bus
  LINE_2_3_CKT2 at bus 3     544   -87.6   1.000  away from the bus
```

### Transformers {#transformer-symbol}

Every winding has its own circle, in the color of its voltage, and so does the conductor from there to the bus. The circles are linked like
a chain: at one crossing the first passes over the second, and at the other the second passes over the first.

![A transformer near and from far away. Near, the gray circle has a triangle, and the blue circle has a Y and a line to ground. From far away, only the two circles are left.](images/15-transformer.png "The same transformer at 150% zoom and at 50%")

The sign in each circle is the connection of the winding:

| Sign | Connection |
| --- | --- |
| Y | Wye |
| Triangle | Delta, leading or lagging |
| Coil with a tap | Autotransformer |

A line from the winding to ground is its neutral. A wye without one isn't grounded. The two windings of an autotransformer share one neutral,
which starts where their circles cross. To put a relay group in a neutral, right-click the line, and choose **Add Relay Group to** the
neutral.

From far away, the signs are too small to read, so they fade out between 80% and 55% zoom, together with the neutrals. A neutral with a relay
group stays.

A three-winding transformer has no fixed order of circles. `three_windings()` in `one_line_items.cpp` tries four ways to turn the
symbol and every order of the windings, and takes the one where each conductor reaches its own circle without touching another.

### Drag in a working copy {#dragging}

Moving a bus must look smooth and must be one step in undo. A drag therefore doesn't touch the document until it ends:

1. You press the button on an item, which selects it. Nothing moves until the pointer has gone a few pixels, so a click isn't a drag.
2. The scene copies the network into a working copy, and points the context at it.
3. Each mouse move changes the working copy and draws only the items that are affected.
4. When you release the button, the working copy is committed as one change of kind `Drawing`.

If you press **Esc** during the drag, the scene throws the working copy away.

What a drag does depends on what you grab, as the following table shows.

| You drag | Result |
| --- | --- |
| A bus or a three-winding transformer | It moves in steps of 10 units, with everything else that is selected. Lines follow |
| The end of a selected bus bar | The bar gets longer or shorter, but never shorter than its connections |
| A generator, load, or other equipment on a bus | It slides along the bar, or to the other side |
| A run of a line or transformer | The run moves sideways, and the branch keeps its bends from then on |
| A bend or an end of a selected branch | That point moves. A bend that ends up in line with its neighbors goes away |

To return to automatic routing, select the branch and click **Edit > Remove Bends**.

### Place equipment, and turn it {#placing}

Each tool in the **Draw** menu has a key, and [Keyboard and mouse reference](D-shortcuts.md) lists them all. A placement tool stays
active until you press **Esc**, so you can place several loads in a row. While it is active, a preview follows the pointer. What you click
depends on the kind of equipment:

- For a bus, click an empty place. It snaps to the grid, and starts with the base voltage of the last bus, or 138 kV.
- For a line or transformer, click the first bus, then any bends, and then the second bus. A line needs the same base voltage at both
  ends.
- For equipment on a bus, click near the bar. Vail looks for a free place along it.

Each tool opens the properties dialog before it adds anything. If you cancel the dialog, nothing is added.

**R** has two meanings, and `OneLineScene::rotate` chooses. If the **Select** tool is active, **R** turns what is selected: a bus by a
quarter turn, and equipment to the other side of its bar. If a tool for a bus or for equipment on a bus is active, **R** turns what you
are about to place, and the preview shows it. The choice stays until you pick another tool.

> **Limitation:** Lines, transformers, and three-winding transformers can't be rotated. Their routes follow from their buses.

**Copy** puts the selected equipment on the clipboard, in the same JSON text as a study file. A branch is copied only with all its buses.
**Paste** adds it beside the original, with new numbers.

> **Limitation:** **Copy** takes the network only. Relays, pairs, and cases of the copied equipment stay behind.

### Out of service {#out-of-service}

Equipment that is out of service stays on the diagram. It is drawn at half strength and dashed, with a gap between it and its bus, and
an open breaker is a hollow square. Bus 3 in the following picture has all of these around it.

![Part of a diagram. A dashed gray line with hollow breakers, a gray transformer, a gray load, and a gray capacitor bank stand apart from their buses.](images/15-out-of-service.png "Equipment out of service. Filled squares are closed breakers with relays, and hollow ones are open.")

The state on screen can come from the base model, or from the contingency or case that is open. If one is open, **I** changes that
contingency or case, and not the base model. The banner above the diagram tells you which one you are working on. **Back to Base Model**
leaves it.

### Two views, and export {#views}

Both scroll bars have a small handle at one end. If you drag it, a second view of the same diagram opens, with its own zoom. Since both
views show one scene, a selection or a result appears in both. Commands such as **Zoom to Fit** act on the view that you used last, which
has a colored edge at the top.

**File > Export Diagram as PDF...** draws the same scene on a page of 11 by 17 inches, upright or on its side to suit the diagram. For
the time of the export, the scene switches to print colors and hides its grid. The result is a vector drawing, sharp at any size.

> **Limitation:** Vail has no print command, and the PDF always has one page. To print a diagram, export it and print the PDF.

## Equipment dialogs {#dialogs}

Every kind of equipment has one dialog, and `equipment_dialog.cpp` builds all of them from the same small parts: a field with a unit, a
row of fields, a check box, a list of buses. A sketch at the top shows the equipment between its buses, and follows what you type. The
following picture shows the dialog of a line.

![The dialog of a line, with a sketch at the top, the tabs General, Impedance, Mutual Coupling, and Damage Curve, and fields for the name, ratings, and breakers.](images/15-line-dialog.png "The dialog of `LINE_2_3_CKT1`. The hollow breaker in the sketch follows the cleared check box **Closed**."){small}

Fields show the units that engineers use, while the model stores per unit. A line can show per unit or ohms, for example. Converting a
value to the screen and back could change its last digits, and the following function of `NumberField` avoids that.

```cpp src/app/equipment_dialog.cpp
Real NumberField::value() const {
    if (edit_->text() == shown_) return model_;
    return parse(edit_->text()).value_or(0.0) * factor_;
}
```

If the text is still what the dialog wrote there, the field returns the original number, with all its digits. Only a field that you
typed in is converted. When you click **OK**, the dialog first reads every field, and then runs its checks. One of them, for a grounding
bank, says "Enter the zero-sequence reactance". If a check fails, the message appears at the bottom, and the dialog stays open.

### Mutual coupling in the window {#coupling-editor}

A line can run next to several others. The **Mutual Coupling** tab of its dialog is a table with one row for each section where it's
[coupled](06-network-model.md#mutual-coupling) with another line.

![The Mutual Coupling tab with a table. Its columns are the other line, the direction, the start and end on both lines in percent, and the resistance and reactance. Four rows couple the line with three others, and the last row says Add a line.](images/15-coupling.png "`LINE_2_3_CKT1` is coupled with three other lines, and with one of them along two sections."){small}

To couple the line with another one, do the following:

1. In the last row, click **Add a line...**, and choose the other line. Lines between the same buses come first.
2. Type where the section starts and ends on both lines, in percent from the first bus of each. It starts out as all that is still free.
3. Enter the zero-sequence impedance between the lines. Under the table, choose ohms, ohms per mile, or per unit.

If the first bus of one line is next to the last bus of the other, set **Direction** to **Opposite**. You still enter a positive impedance.
With ohms per mile, the impedance follows the length of the section when you change it. A line under the table compares it with what the
lines have themselves. **Remove** deletes the selected rows. **Ctrl+C** and **Ctrl+V** copy cells to and from a spreadsheet.

On the diagram, select a line to see what it's coupled with. Each section is marked on both lines, and a label on the other line gives
the impedance and the place.

![Part of the diagram with circuit 1 selected. Labels on three other lines give the mutual impedance in ohms and the coupled section in percent.](images/15-coupled-lines.png "The same couplings on the diagram")

To draw a section, select a line, press <kbd>M</kbd>, and drag along the line that runs next to it. A click takes the whole line. Vail assumes
the same stretch on the selected line, and opens the table with the new row, where you enter the impedance and correct the place. To draw
the stretch on both lines, drag along the selected line first.

`CouplingEditor` works on a copy of the couplings and writes it to the draft with **OK**. The rules that it checks are in
`src/edit/coupling.cpp`, where the model check uses them too.

## Panels of the main window {#panels}

This section describes the panels one at a time. Each is a widget in a *dock*, a frame that you can move, float, close, and bring back
with **View > Panels**. **Reset Layout** in the same menu restores the original places.

### Inspector and fault panel

The **Inspector** has two tabs. **Properties** lists the main data of what is selected, with an **Edit...** button. **Fault** has the
place of the fault at the top, the settings below it, and then the largest current. A table lists the currents and voltages at the fault,
the three sequence impedances, and the X/R ratio. Two symbols next to the place have the following uses:

- **The disk** saves the fault with its conditions in the **Studies** list. If a saved case is open, it updates that case. With a
  coordination pair open, it adds a case to the pair.
- **The cross** removes the fault.

To solve four types of fault at every bus, press <kbd>F6</kbd>. The results are in the **Fault Levels** panel. Double-click a value there to see
that fault on the diagram.

### Studies

The **Studies** panel lists the base model, each study with its contingencies, and single cases. A word or a number at the right gives
the verdict, such as "5 problems". While the background runner works, the verdicts are gray, because they are out of date. Double-click a
row to show it on the diagram. [Cases and studies](13-cases-and-studies.md) explains what a study solves and what its verdicts mean.

### Relays

The **Relays** panel has a tree of relay groups, with the relays and elements in each. Double-click a group to open its dialog, the same
one that its mark on the diagram opens. The middle column sums up the settings, and the right
column has the operating time for the fault on screen. Double-click an element to open its settings in a small window. Each field there
is committed when you finish it, so there is no **OK** button, and **Ctrl+Z** takes back one field at a time. The lower half lists the
coordination pairs of the selected relay.

### Changes

The **Changes** panel lists what differs from another version of the study, and marks it on the diagram. `MainWindow` keeps that other
version and compares again 300 milliseconds after your last change. The panel only shows the list and filters it. What was deleted is no
longer in the study, so the scene draws it from the other version, with the same class `EquipmentItem`, and puts the picture behind
everything else. It can't be selected. [Study files](14-study-files.md#compare) explains how to use the panel.

### Version History

The **Version History** panel lists the [versions in the file](14-study-files.md#history). `Document` keeps the text of the file as it was
opened or last saved, and reads the list from it when the panel is open. Clearing the history, naming a version, and bringing in changes
don't touch the file. They go into a small record of type `Pending`, which is part of each undo step, and the next save carries it out. This
is why you can undo all three.

### Issued Results

The **Issued Results** panel appears when you open an [issued study](14-study-files.md#issue), and goes away with it. It lists the stored results,
grouped by study and pair. `IssuedRunner` solves them again in the background, first in the issued study itself, and then in any model that you
choose. A newer request stops the one at work. Clicking a result selects its equipment on the diagram. **Save Report...** turns the same list into a PDF.

## Coordination window {#coordination-window}

**Study > Relay Coordination** (**F7**) opens the coordination window. At its left is the study: every pair, its checks, and their worst
cases. At its right are the four pages in the following table, and all of them follow the fault on the diagram.

| Page | What it shows | Class |
| --- | --- | --- |
| **Curves** | Time against current for any set of overcurrent elements, with damage curves | `CurvePlot` |
| **Reach** | Distance zones and the measured impedance on the resistance-reactance plane | `ReachPlot` |
| **Times** | Trip time against the place of the fault along the line | `TimePlot` |
| **This Fault** | Every element that operates for the fault on screen, the fastest first | `CoordinationPanel` |

The following picture shows the first page.

![The Curves page with two relay curves in blue and orange, two black damage curves, a legend, and a line of text below with operating times.](images/15-curves.png "The **Curves** page. The dot marks the current and time of the fault on screen."){small}

The three charts are widgets that draw themselves. Qt sends a *paint event* when the widget must be redrawn, and the chart draws its
axes, curves, and labels with lines and text. The same drawing function writes to the screen, to the clipboard, and to a PDF, SVG, or PNG
file, so a saved chart has the same contents as the one that you see, in print colors.

You can change relay settings on the **Curves** page. Select a curve, and then drag it up or down to change the time dial, or drag the
mark on the current axis to change the pickup. While you drag, the chart moves its own copy of the element. When you release the button,
it sends one `edited` signal with rounded values, and the window commits one step. Press **Esc** during the drag to cancel it.

[Coordination](12-coordination.md) explains the theory behind the charts, and [Distance and pilot
protection](11-distance-and-pilot.md) explains the zones.

## Script editor, output, and results {#scripts-in-the-window}

Scripts are Python files, separate from the study. This section covers the window's side, and [Python](16-python.md) covers what you can
write in a script. Three panels work together:

- **Scripts** has one tab for each open file. An asterisk marks unsaved changes.
- **Output** shows what a script prints, with a console below it for single lines of Python.
- **Results** shows the plots and tables that scripts send.

The following picture shows the editor while you type.

![The Scripts panel. A list of properties is open below the text cursor, a wavy line marks a misspelled name, and a dot marks its line.](images/15-editor.png "The editor offers completions, and marks `base_kvv` because a bus has no such property."){small}

The editor is a plain text widget with additions from `script_editor.cpp`: colors, line numbers, matching brackets, indentation, and
search. What it knows about Python comes from a second Python process, the *assistant*. It reads the script without running it, and
answers questions: what can be written here, what does this function take, what is wrong in this text. `AssistHost` sends the questions.
If you type on before an answer arrives, the editor ignores that answer.

### Scripts run in their own process

A script doesn't run inside Vail. `ScriptHost` starts a separate Python program and talks to it over a *pipe*: each message is four bytes
with a length, followed by that much JSON text. If a script crashes or never ends, the window is unharmed. **Stop** first asks the script
to stop. If it doesn't respond within 1.5 seconds, Vail ends the process.

When the script wants something from the window, such as to commit an edit, it sends a request and waits. The window may be busy with you
at that moment, and the following excerpt shows how it handles that.

```cpp src/app/script_host.cpp
void ScriptHost::answer_next() {
    if (!asked_) return;
    // An open dialog or a drag works on its own copy of the study, ...
    if (QApplication::activeModalWidget() || /* ... */ QApplication::mouseButtons() != Qt::NoButton) {
        retry_.start();
        return;
    }
    // ...
        reply = answer_(request);
    // ...
    send(reply);
}
```

While a dialog or menu is open, or a mouse button is down, the window looks again every 50 milliseconds. The script waits, and continues
when you are done. The opposite problem is solved with the revision counter. A commit from a script names the revision that it started
from. If you changed the study meanwhile, the window refuses the commit and sends the current study back, so the script's edit doesn't
overwrite yours.

Output can arrive faster than a screen can show it. `OutputPanel` shows it at most every 30 milliseconds, and keeps the last 20,000 lines.

## Themes and icons {#themes}

Vail has four themes: **Dark**, **Slate Blue**, **Nordic Frost**, and **Light**. One file, `theme.cpp`, has all the colors. Every other
file asks `ThemeManager` for a color by its purpose, such as `text`, `accent`, or `fault`.

Ordinary widgets get their look from a *style sheet*, a text with rules like those of a web page. The style sheet in `theme.cpp` has names
such as `@surface` in place of colors, and Vail fills in the colors of the theme.

The diagram and the charts draw themselves, so they listen to the signal `changed()` of the theme manager and draw again. Colors on the
diagram carry meaning: red for a fault, green for solved values, gray for out of service, and one color for each voltage level.

Icons are small SVG drawings without a color of their own. Vail fills in the text color of the theme when it loads them, apart from a
few that are always green or red, such as **Place Fault**.

### The title bar {#title-bar}

On Windows, the main window and the two study windows draw their own title bar, so it has the colors of the theme and room for the
menus. Their class is `Window` in `title_bar.cpp`. Windows still treats each one as an ordinary window: you can drag it to the edge of
the screen to snap it, double-click the title bar to maximize it, and resize it at its edges.

This works because Windows asks a window two questions, and `Window::nativeEvent` answers them:

- **How much of you is frame?** None. The whole window belongs to Vail, and Windows adds only the shadow.
- **What is at this point?** An edge, the title bar, the maximize button, or an ordinary part of the window. Windows then does the
  moving and resizing itself. On Windows 11, it also shows its layouts when you point at the maximize button.

Dialogs and message boxes have the same title bar, without menus. Qt makes some of them itself, so `use_own_title_bars()` watches every
window of the program, and puts the bar at the top of the layout of each dialog before it opens. A new dialog needs no code for this.

Two kinds of window keep the title bar that Windows draws: the dialogs to open and save files, which belong to Windows, and panels that
you pull out of the main window. On Windows 11, the panels have the colors of the theme.

On macOS and Linux, every window keeps the title bar of the system.

If you add a menu, use `menus()`. The `menuBar()` function of Qt would put a second menu bar in place of the title bar.

## Settings that Vail remembers {#settings}

`QSettings` stores values for each user under a name. On Windows it uses the registry, under `HKEY_CURRENT_USER\Software\Vail\Vail`.
On macOS it uses the preferences of the user, and on Linux the file `~/.config/Vail/Vail.conf`.
These settings belong to the computer, and are never part of a study file. The following table lists them all.

| Name | What it stores |
| --- | --- |
| `theme` | The theme |
| `window_geometry`, `window_layout` | Size and place of the main window, and the arrangement of its panels |
| `coordination_window_geometry`, `..._layout` | The same for the coordination window |
| `flow_window_geometry`, `..._layout` | The same for the power flow window |
| `recent_files` | The last eight studies, for **File > Open Recent** |
| `open_scripts` | The scripts that were open at the end |
| `script_font_size` | Size of the text in the editor |
| `python` | The Python that you chose in **Script > Python** |
| `line_units` | Whether the line dialog shows per unit or ohms |

## Keep the window responsive {#threads}

The event loop runs in one thread, the *UI thread*, and Qt allows only that thread to touch widgets. A calculation in it stops the
screen until it ends. The following figure and table show how Vail divides its work.

![The UI thread, two background threads that receive a study and send back results, worker threads for each core, and two Python processes.](figures/15-threads.svg "Who does which work. Only the UI thread touches the screen.")

| Work | Where it runs |
| --- | --- |
| A fault, a power flow, and the relay times for them | UI thread |
| **Fault Levels at All Buses**, the **Times** page, the path of a fault on the **Reach** page | UI thread |
| The **Changes** panel. A study with 3,000 buses takes about 0.15 s | UI thread |
| All saved studies, after each change | `StudyRunner`, in the background |
| **Find Worst Cases** | `SearchRunner`, in the background, with progress and a way to stop |
| The check of an issued study | `IssuedRunner`, in the background, with progress and a way to stop |
| Scripts, and completion in the editor | Two separate Python processes |

A single fault is a small calculation, so the window waits for it. The studies are different: each change can mean hundreds of
solutions. `StudyRunner` waits until you pause for 150 milliseconds, and then starts a thread, as the following excerpt shows.

```cpp src/app/study_results.cpp
void StudyRunner::start() {
    if (thread_.joinable() || !wanted_) return; // finished() starts the next one
    stop_ = false;
    thread_ = std::thread([this, study = std::exchange(wanted_, nullptr), scope = scope_] {
        auto results = std::make_shared<study::StudyResults>();
        try {
            *results = study::evaluate(*study, scope, &stop_);
        } catch (const std::exception&) {
            // ...
        }
        QMetaObject::invokeMethod(this, [this, results] { finished(results); }, Qt::QueuedConnection);
    });
}
```

Three details make this safe:

- The thread has its own pointer to a study that never changes. You can edit, and even undo, while it reads.
- `stop_` is a flag that the calculation looks at as it goes. A new change sets it, so the thread gives up work that is out of date, and
  the newest study is solved next.
- `invokeMethod` with `QueuedConnection` doesn't call the function. It puts the call in the event loop, so the results reach the widgets
  on the UI thread.

Inside these calculations, `in_parallel` from `include/vail/core/parallel.hpp` shares the work over all processor cores.

> **Limitation:** The work in the first three rows of the table holds the window until it ends. **Fault Levels at All Buses** solves four
> faults for each bus, one after the other, so a large network takes the longest. It has no progress bar and can't be stopped. Accepting
> results also solves them again on the UI thread.

## Test the application without a person {#testing}

`tests/test_app.cpp` has 83 tests that use the real window, scene, and panels. They run on Qt's *offscreen* platform, which draws into
memory, so no window appears. The tests send the same kinds of mouse and key events that a person would cause. The following test drags a
bus and checks the promise of one undo step.

```cpp tests/test_app.cpp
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
```

`saved()` returns the whole network and its relays as JSON text, so the last line compares everything in them and not only the position.
Dialogs are tested in the same way: the test starts a timer, opens the dialog, and the timer fills it in and accepts it. Tests of scripts
start a real Python process and wait for its signals. [Build, test, and extend Vail](17-build-test-extend.md) shows how to run them.

## Where to find it in the code

The following table lists the main files of this chapter. [Source map](C-source-map.md) lists every file.

| File | What it holds |
| --- | --- |
| `src/app/main.cpp` | Start of the program |
| `src/app/document.cpp` | The open study, undo, opening, and saving |
| `src/app/local_copies.cpp` | Copies of unsaved work, and the look at the file while you work |
| `src/app/main_window.cpp` | Panels, menus, the answer to changes, faults, files, and requests from scripts |
| `src/app/main_window_cases.cpp` | Contingencies, cases, and power flow studies |
| `src/app/main_window_pairs.cpp` | Coordination pairs, searches, and the choice of relays on the diagram |
| `src/app/one_line_scene.cpp` | Mouse, keys, dragging, placing, and the clipboard |
| `src/app/one_line_items.cpp` | How equipment, results, arrows, and relay marks are drawn |
| `src/edit/diagram.cpp` | Routes, lanes, and places for equipment that was never drawn |
| `src/edit/study_edit.cpp`, `relay_edit.cpp` | Edits that keep the study consistent |
| `src/app/equipment_dialog.cpp` | Dialogs for every kind of equipment |
| `src/app/panels.cpp` | Equipment list, properties, fault panel, and fault levels |
| `src/app/relays_panel.cpp`, `coordination_panel.cpp` | Relay settings, and the charts of the coordination window |
| `src/app/study_results.cpp`, `pair_cases.cpp` | `StudyRunner`, `SearchRunner`, and the tables with their results |
| `src/app/compare_panel.cpp` | The list of changes, and what to mark for it |
| `src/app/history_panel.cpp` | The versions in the file |
| `src/app/main_window_issued.cpp`, `src/app/issued_panel.cpp` | Issuing a study, and checking an issued one against another model |
| `src/app/main_window_versions.cpp` | What the window does with versions: review, export, bring in, and clear |
| `src/app/review_panel.cpp` | Your changes and those of someone else, with the choice between them |
| `src/app/script_host.cpp`, `script_editor.cpp` | The Python process, and the editor |
| `src/app/theme.cpp` | All colors, the style sheet, and icons |
| `tests/test_app.cpp` | Tests of the window |

## What to remember

- The document owns the one open study. A change is a commit of an edited copy, and undo shows an earlier copy.
- Each commit says whether it changed the network, the drawing, the relays, or the cases, and the rest of the window reacts to that.
- Panels send signals, and the main window commits. Only the diagram commits by itself.
- A fault click changes no data. It becomes a description, the core solves it, and the window shows the result in every panel.
- Long work runs in the background on a study that can't change, and the results come back through the event loop.

Next, [Python](16-python.md) shows how to do all of this from a script.
