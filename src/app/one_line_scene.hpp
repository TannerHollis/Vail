#pragma once

#include "coupling_editor.hpp"
#include "one_line_items.hpp"

#include <QGraphicsScene>
#include <QGraphicsView>
#include <QPicture>

#include <functional>
#include <map>
#include <optional>
#include <vector>

class QGraphicsPathItem;

namespace vail::app {

/// What couples a line with the selected one, written on it.
class CouplingLabel : public QGraphicsItem {
public:
    CouplingLabel(const QString& text, const DiagramColors& colors);
    [[nodiscard]] const QString& text() const { return text_; }
    [[nodiscard]] QRectF boundingRect() const override;
    void paint(QPainter* p, const QStyleOptionGraphicsItem*, QWidget*) override;

private:
    QString text_;
    QColor accent_, canvas_;
    QSizeF size_;
};

/// The one-line diagram: shows the document, and turns mouse actions into document changes.
class OneLineScene : public QGraphicsScene {
    Q_OBJECT

public:
    enum class Tool { Select, Bus, Line, Transformer2W, Transformer3W, Generator, Inverter, Load, Shunt, GroundingBank, MutualCoupling, Fault };
    Q_ENUM(Tool)

    /// Lets the user edit one piece of equipment inside a draft study. Returns false if they cancel.
    /// May change ref.id if the user renumbers a bus.
    using Editor = std::function<bool(Study& draft, Ref& ref, bool is_new)>;

    OneLineScene(Document& doc, Editor editor, QObject* parent = nullptr);
    ~OneLineScene() override;

    [[nodiscard]] Tool tool() const { return tool_; }
    void set_tool(Tool tool);

    [[nodiscard]] std::vector<Ref> selected() const;
    void select(const std::vector<Ref>& refs);
    [[nodiscard]] EquipmentItem* item(Ref ref) const;

    void edit_properties(Ref ref);
    void delete_selected();
    void copy_selected() const;
    void paste();
    /// Turn what is about to be placed, or otherwise what is selected: a bus by 90 degrees, and what hangs from a bus to its
    /// other side.
    void rotate();
    [[nodiscard]] bool can_rotate() const;
    void remove_bends();

    /// Show which equipment is out in a contingency, or the base model with null.
    void set_contingency(const study::Case* contingency);
    /// Power flow and fault results replace each other. A result for a single case shows what is out in that case.
    void set_results(std::optional<powerflow::PowerFlowResult> results, const study::Case* conditions = nullptr);
    /// Whether the case on screen, rather than the base model, decides if this is in service.
    [[nodiscard]] bool switched_by_case(Ref ref) const { return ctx_.outages.contains(ref) || ctx_.restored.contains(ref); }
    void set_fault(std::optional<shortcircuit::FaultResult> fault, const study::Case* conditions = nullptr);
    [[nodiscard]] const powerflow::PowerFlowResult* results() const { return ctx_.results; }
    [[nodiscard]] const shortcircuit::FaultResult* fault() const { return ctx_.fault; }
    void set_quantity(FaultQuantity quantity);

    /// Mark what differs from another version of the study. What was deleted is drawn where it was.
    void set_differences(Differences differences);
    [[nodiscard]] const Differences& differences() const { return ctx_.differences; }
    /// Where something that was deleted is drawn.
    [[nodiscard]] std::optional<QRectF> place_of_gone(Ref ref) const;

    /// The terminals of the study that is open. Their relays stand out.
    void set_study(std::vector<study::StudyTerminal> terminals);
    /// The relay whose settings are listed. It is marked while its branch is selected.
    void set_chosen_relay(int id);
    /// The terminal whose mark is here, if any.
    [[nodiscard]] std::optional<study::StudyTerminal> terminal_at(QPointF pos) const;
    /// The end of a branch that this point of it is close to, if any.
    [[nodiscard]] std::optional<study::StudyTerminal> end_near(Ref branch, QPointF pos) const;
    [[nodiscard]] const RelayMark* mark(const study::StudyTerminal& at) const;

    /// Let the user choose relays with clicks, starting from these. Nothing else reacts to the mouse until
    /// end_picking(), or until the user is done and picking_finished() says so.
    void begin_picking(std::vector<study::StudyTerminal> terminals);
    void end_picking();
    [[nodiscard]] bool picking() const { return picking_; }
    /// In the order they were chosen. Terminals without a relay stay as they were.
    [[nodiscard]] const std::vector<study::StudyTerminal>& picked() const { return picked_; }
    void pick_all(bool on);

    void set_colors(const DiagramColors& colors);
    /// Give a new view the pointer and drag behavior of the current tool.
    void prepare_view(QGraphicsView* view) const;
    void set_grid_visible(bool visible);
    [[nodiscard]] bool grid_visible() const { return grid_visible_; }

signals:
    void tool_changed(vail::app::OneLineScene::Tool tool);
    void hint(const QString& text);
    /// The fault tool was used on a bus, or on a line at a percentage from its first bus.
    void fault_requested(vail::edit::Ref at, double percent);
    /// Where two lines run side by side was drawn along both of them.
    void coupling_drawn(const vail::app::DrawnCoupling& drawn);
    /// A relay's mark was clicked, or double-clicked to open it.
    void relay_chosen(int relay_id, bool open);
    void picked_changed();
    /// Enter or Esc was pressed, or another tool was taken up.
    void picking_finished(bool accepted);

protected:
    void mousePressEvent(QGraphicsSceneMouseEvent* event) override;
    void mouseMoveEvent(QGraphicsSceneMouseEvent* event) override;
    void mouseReleaseEvent(QGraphicsSceneMouseEvent* event) override;
    void mouseDoubleClickEvent(QGraphicsSceneMouseEvent* event) override;
    void contextMenuEvent(QGraphicsSceneContextMenuEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
    void drawBackground(QPainter* painter, const QRectF& rect) override;

private:
    enum class DragKind { None, Move, SlideEquipment, Run, BarEnd, Bend, Terminal };

    struct Drag {
        DragKind kind{DragKind::None};
        Ref ref;
        int index{0}; // bend, terminal or run number
        QPointF start;
        bool active{false};
        std::vector<int> buses;         // buses being moved
        std::vector<int> transformers3; // three-winding symbols being moved
        std::vector<DiagramPoint> path; // branch path when the drag began
        std::vector<EquipmentItem*> affected;
    };

    void rebuild();
    void show_conditions(const study::Case* conditions);
    void compute_lanes();
    void draw_gone();
    void refresh_all();
    void update_handles();
    void update_marker();
    void update_relays();
    void toggle_pick(const study::StudyTerminal& at);
    [[nodiscard]] EquipmentItem* equipment_at(QPointF pos) const;
    [[nodiscard]] const Bus* bus_near(QPointF pos) const;
    /// The line under this point, or 0.
    [[nodiscard]] int line_at(QPointF pos) const;

    void begin_drag(QPointF pos);
    void activate_drag();
    void update_drag(QPointF pos);
    void drag_run(QPointF pos);
    void finish_drag();
    void cancel_drag();

    void place(QPointF pos);
    void place_branch_point(QPointF pos);
    void place_fault(QPointF pos);
    void begin_stretch(QPointF pos);
    void finish_stretch();
    void update_couplings();
    void finish_branch(const Bus& to, QPointF pos);
    void update_preview(QPointF pos);
    void cancel_placement();
    void rotate_selected();
    void show_tool_hint();

    /// Add equipment to a draft, let the user fill it in, and commit it if they accept.
    void create(const QString& description, std::function<Ref(Study&)> add);

    Document& doc_;
    Editor editor_;
    Tool tool_{Tool::Select};

    DrawContext ctx_;
    study::Case contingency_; // what is out when no result says otherwise
    NetworkModel working_; // what is drawn during a drag
    std::optional<powerflow::PowerFlowResult> results_;
    std::optional<shortcircuit::FaultResult> fault_;
    std::map<Ref, EquipmentItem*> items_;
    std::map<study::StudyTerminal, RelayMark*> marks_;
    std::vector<study::StudyTerminal> study_;
    std::vector<study::StudyTerminal> picked_;
    bool picking_{false};
    int chosen_relay_{0};
    std::vector<Ref> select_after_rebuild_;
    std::vector<QGraphicsItem*> handles_;
    QPicture gone_picture_; // what was deleted since the version it is compared with
    QRectF gone_area_;
    std::map<Ref, QRectF> gone_places_;
    Drag drag_;

    QGraphicsPathItem* marker_{nullptr}; // where the fault is
    QGraphicsPathItem* preview_{nullptr};
    QGraphicsPathItem* coupled_{nullptr};       // where the selected line runs next to others, on both lines
    QGraphicsPathItem* coupled_links_{nullptr}; // from one line to the other
    std::vector<CouplingLabel*> coupling_labels_;
    struct Stretch {                            // a part of a line, in the direction it was drawn
        int line{0};
        Real from{0.0};
        Real to{100.0};
        bool dragged{false}; // or else it is the whole line
        bool selected{false}; // it was selected before the tool was taken up
    };
    std::optional<Stretch> first_stretch_; // what the coupling tool has so far
    std::optional<Stretch> stretch_;       // being drawn, or under the pointer
    bool stretching_{false};
    std::vector<int> chosen_buses_; // ends picked so far by a branch tool
    Real start_offset_{0.0};
    std::vector<DiagramPoint> drawn_bends_;
    QPointF press_pos_;
    QPointF pointer_;    // where the preview is
    bool turned_{false}; // what is placed next is rotated

    bool grid_visible_{true};
};

/// Adds zooming at the pointer and panning with the middle button.
class OneLineView : public QGraphicsView {
    Q_OBJECT

public:
    explicit OneLineView(OneLineScene* scene, QWidget* parent = nullptr);
    void zoom_by(Real factor);
    void zoom_to_fit();
    /// Fill the view with part of the diagram, without zooming in absurdly far.
    void zoom_to(const QRectF& area);

signals:
    void activated(); // the user is working in this view
    void pointer_moved(const QPointF& scene_position);

protected:
    void wheelEvent(QWheelEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;

private:
    bool panning_{false};
    QPoint pan_from_;
};

} // namespace vail::app
