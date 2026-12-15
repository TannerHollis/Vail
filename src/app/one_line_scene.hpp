#pragma once

#include "one_line_items.hpp"

#include <QGraphicsScene>
#include <QGraphicsView>

#include <functional>
#include <map>
#include <optional>
#include <vector>

class QGraphicsPathItem;

namespace vale::app {

/// The one-line diagram: shows the document, and turns mouse actions into document changes.
class OneLineScene : public QGraphicsScene {
    Q_OBJECT

public:
    enum class Tool { Select, Bus, Line, Transformer2W, Transformer3W, Generator, Inverter, Load, Shunt, Fault };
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
    void rotate_selected();
    void remove_bends();

    /// Power flow and fault results replace each other. Outages are what the result was solved without.
    void set_results(std::optional<powerflow::PowerFlowResult> results, const std::vector<Ref>& outages = {});
    void set_fault(std::optional<shortcircuit::FaultResult> fault, const std::vector<Ref>& outages = {});
    [[nodiscard]] const powerflow::PowerFlowResult* results() const { return ctx_.results; }
    [[nodiscard]] const shortcircuit::FaultResult* fault() const { return ctx_.fault; }
    void set_quantity(FaultQuantity quantity);

    void set_colors(const DiagramColors& colors);
    /// Give a new view the pointer and drag behavior of the current tool.
    void prepare_view(QGraphicsView* view) const;
    void set_grid_visible(bool visible);
    [[nodiscard]] bool grid_visible() const { return grid_visible_; }

signals:
    void tool_changed(vale::app::OneLineScene::Tool tool);
    void hint(const QString& text);
    /// The fault tool was used on a bus, or on a line at a percentage from its first bus.
    void fault_requested(vale::edit::Ref at, double percent);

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
    void compute_lanes();
    void refresh_all();
    void update_handles();
    void update_marker();
    [[nodiscard]] EquipmentItem* equipment_at(QPointF pos) const;
    [[nodiscard]] const Bus* bus_near(QPointF pos) const;

    void begin_drag(QPointF pos);
    void activate_drag();
    void update_drag(QPointF pos);
    void drag_run(QPointF pos);
    void finish_drag();
    void cancel_drag();

    void place(QPointF pos);
    void place_branch_point(QPointF pos);
    void place_fault(QPointF pos);
    void finish_branch(const Bus& to, QPointF pos);
    void update_preview(QPointF pos);
    void cancel_placement();
    void show_tool_hint();

    /// Add equipment to a draft, let the user fill it in, and commit it if they accept.
    void create(const QString& description, std::function<Ref(Study&)> add);

    Document& doc_;
    Editor editor_;
    Tool tool_{Tool::Select};

    DrawContext ctx_;
    NetworkModel working_; // what is drawn during a drag
    std::optional<powerflow::PowerFlowResult> results_;
    std::optional<shortcircuit::FaultResult> fault_;
    std::map<Ref, EquipmentItem*> items_;
    std::vector<Ref> select_after_rebuild_;
    std::vector<QGraphicsItem*> handles_;
    Drag drag_;

    QGraphicsPathItem* marker_{nullptr}; // where the fault is
    QGraphicsPathItem* preview_{nullptr};
    std::vector<int> chosen_buses_; // ends picked so far by a branch tool
    Real start_offset_{0.0};
    std::vector<DiagramPoint> drawn_bends_;
    QPointF press_pos_;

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

} // namespace vale::app
