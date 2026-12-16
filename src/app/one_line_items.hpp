#pragma once

#include "document.hpp"
#include "theme.hpp"

#include <vale/powerflow/power_flow_solver.hpp>
#include <vale/protection/relay_models.hpp>
#include <vale/shortcircuit/short_circuit_solver.hpp>

#include <QColor>
#include <QGraphicsItem>
#include <QGraphicsSimpleTextItem>
#include <QPainterPath>

#include <array>
#include <map>
#include <optional>
#include <set>

namespace vale::app {

/// Which part of the fault currents and voltages the diagram shows. Ground is three times the zero sequence.
enum class FaultQuantity { PhaseA, PhaseB, PhaseC, Ground, Positive, Negative };

/// What the items draw from. During a drag the network is a working copy that follows the mouse.
struct DrawContext {
    const NetworkModel* network{nullptr};
    const powerflow::PowerFlowResult* results{nullptr};
    const shortcircuit::FaultResult* fault{nullptr};
    const std::vector<protection::RelayGroup>* relays{nullptr};
    std::set<Ref> outages; // out of service in the case the result is for
    FaultQuantity quantity{FaultQuantity::PhaseA};
    DiagramColors colors;
    std::map<Ref, int> lanes; // separates parallel branches between the same two buses
};

[[nodiscard]] inline QPointF to_qt(DiagramPoint p) { return {p.x, p.y}; }
[[nodiscard]] inline DiagramPoint from_qt(QPointF p) { return {p.x(), p.y()}; }

/// The full drawn path of a line or two-winding transformer.
[[nodiscard]] std::vector<DiagramPoint> branch_path(const DrawContext& ctx, Ref ref);

/// One selectable piece of equipment. Items hold no data of their own: refresh() redraws from the context.
class EquipmentItem : public QGraphicsItem {
public:
    EquipmentItem(Ref ref, const DrawContext& ctx);

    [[nodiscard]] Ref ref() const { return ref_; }
    void refresh();

    [[nodiscard]] QRectF boundingRect() const override { return bounds_; }
    [[nodiscard]] QPainterPath shape() const override { return hit_; }
    void paint(QPainter* p, const QStyleOptionGraphicsItem* option, QWidget* widget) override;

private:
    enum class Align { Left, Center, Right };

    [[nodiscard]] bool live(bool in_service) const { return in_service && !ctx_.outages.contains(ref_); }
    void refresh_bus(const Bus& bus);
    void refresh_branch(const std::string& name, int from, int to, bool in_service, bool transformer);
    void refresh_transformer3(const Transformer3W& x);
    void refresh_hanging();
    void add_relay_marks(const std::vector<DiagramPoint>& path);
    void set_end_label(std::size_t slot, const QString& text, const std::vector<DiagramPoint>& path, bool at_start);
    void set_label(std::size_t slot, const QString& text, QPointF at, Align align, bool vertical = false);

    Ref ref_;
    const DrawContext& ctx_;
    QRectF bounds_;
    QPainterPath hit_;

    QPainterPath strokes_;  // conductor and symbol outlines
    QPainterPath outlines_; // symbols filled with the page color, so conductors do not show through
    QPainterPath solids_;   // filled with the line color
    QColor color_;
    Real width_{1.5};
    bool in_service_{true};
    std::array<QGraphicsSimpleTextItem*, 4> labels_{};
};

} // namespace vale::app
