#pragma once

#include "document.hpp"
#include "theme.hpp"

#include <vail/project/compare.hpp>
#include <vail/powerflow/power_flow_solver.hpp>
#include <vail/protection/relay_models.hpp>
#include <vail/shortcircuit/short_circuit_solver.hpp>
#include <vail/study/cases.hpp>

#include <QColor>
#include <QGraphicsItem>
#include <QGraphicsSimpleTextItem>
#include <QPainterPath>

#include <array>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <utility>
#include <vector>

namespace vail::app {

using Difference = project::ItemChange::What;

/// What differs from another version of the study, to mark on the diagram.
struct Differences {
    std::map<Ref, Difference> equipment;
    std::map<study::StudyTerminal, Difference> relays;
    std::vector<Ref> gone; // deleted, as numbered in that version
    bool arriving{false};  // or about to be added, if the other version is the one to come
    std::shared_ptr<const Study> before;
};

/// A plus, a minus, or a dot in the color of the change, as next to what it is about.
void paint_difference(QPainter* p, QPointF at, Difference what, const DiagramColors& colors);
[[nodiscard]] QIcon difference_icon(Difference what, const DiagramColors& colors);

/// Which part of the fault currents and voltages the diagram shows. Ground is three times the zero sequence.
enum class FaultQuantity { PhaseA, PhaseB, PhaseC, Ground, Positive, Negative };

/// What the items draw from. During a drag the network is a working copy that follows the mouse.
struct DrawContext {
    const NetworkModel* network{nullptr};
    const powerflow::PowerFlowResult* results{nullptr};
    const shortcircuit::FaultResult* fault{nullptr};
    std::set<Ref> outages;  // out of service in the case or contingency on screen
    std::set<Ref> restored; // in service there, although not in the base model
    FaultQuantity quantity{FaultQuantity::PhaseA};
    DiagramColors colors;
    Differences differences;
    std::set<study::StudyTerminal> relays; // places with a relay group
    std::map<Ref, int> lanes; // separates parallel branches between the same two buses

    /// What the base model says about equipment, unless the case on screen says otherwise.
    [[nodiscard]] bool live(Ref ref, bool in_service) const { return !outages.contains(ref) && (in_service || restored.contains(ref)); }
};

[[nodiscard]] inline QPointF to_qt(DiagramPoint p) { return {p.x, p.y}; }
[[nodiscard]] inline DiagramPoint from_qt(QPointF p) { return {p.x(), p.y()}; }

/// The full drawn path of a line or two-winding transformer.
[[nodiscard]] std::vector<DiagramPoint> branch_path(const DrawContext& ctx, Ref ref);
/// The middle of a breaker or neutral CT, and which way its branch or ground lies. Nothing if the place is not on the diagram.
struct MarkPlace {
    QPointF at;
    QPointF out; // a unit vector
};
[[nodiscard]] std::optional<MarkPlace> mark_place(const DrawContext& ctx, const study::StudyTerminal& at);
/// Whether each end of a line or two-winding transformer is disconnected in what is on screen.
[[nodiscard]] std::pair<bool, bool> open_ends(const DrawContext& ctx, Ref ref);

/// One selectable piece of equipment. Items hold no data of their own: refresh() redraws from the context.
class EquipmentItem : public QGraphicsItem {
public:
    EquipmentItem(Ref ref, const DrawContext& ctx);

    /// Which way fault current flows, next to a bus.
    struct Arrow {
        QPointF at;
        QPointF direction;
    };
    [[nodiscard]] const std::vector<Arrow>& arrows() const { return arrows_; }

    [[nodiscard]] Ref ref() const { return ref_; }
    void refresh();

    [[nodiscard]] QRectF boundingRect() const override { return bounds_; }
    [[nodiscard]] QPainterPath shape() const override { return hit_; }
    void paint(QPainter* p, const QStyleOptionGraphicsItem* option, QWidget* widget) override;

private:
    enum class Align { Left, Center, Right };

    [[nodiscard]] bool live(bool in_service) const { return ctx_.live(ref_, in_service); }
    void paint_arrows(QPainter* p) const;
    void refresh_bus(const Bus& bus);
    void refresh_branch(const std::string& name, int from, int to, bool in_service, const Transformer2W* transformer);
    /// Draw the windings. `leads` go from each bus to its winding.
    void set_windings(const std::vector<QPointF>& at, const std::vector<WindingConnection>& connections, const std::vector<int>& buses,
                      const std::vector<std::vector<DiagramPoint>>& leads);
    void refresh_transformer3(const Transformer3W& x);
    void refresh_hanging();
    /// An arrow on a path, for a current that leaves the bus at its start.
    void add_arrow(const Seq012& leaving, int bus, QPointF at, QPointF away);
    void add_end_arrow(const std::optional<Seq012>& leaving, int bus, std::vector<DiagramPoint> path, bool at_start);
    void set_end_label(std::size_t slot, const QString& text, const std::vector<DiagramPoint>& path, bool at_start);
    void set_label(std::size_t slot, const QString& text, QPointF at, Align align, bool vertical = false);

    Ref ref_;
    const DrawContext& ctx_;
    QRectF bounds_;
    QPainterPath hit_;

    QPainterPath strokes_;  // conductor and symbol outlines
    QPainterPath outlines_; // symbols filled with the page color, so conductors do not show through
    QPainterPath solids_;   // filled with the line color
    /// Of a transformer, on the side of one bus and in the color of its voltage.
    struct Winding {
        QPainterPath lead;
        QPainterPath symbol;
        QPainterPath connection;
        QPainterPath neutral; // to ground
        bool relay_there{false}; // in the neutral
        QColor color;
    };
    std::vector<Winding> windings_;
    std::optional<Difference> difference_;
    QPointF badge_; // where that is told
    std::vector<Arrow> arrows_;
    QColor color_;
    Real width_{1.5};
    bool in_service_{true};
    std::array<QGraphicsSimpleTextItem*, 4> labels_{};
};

/// The relays at one breaker: a square on the branch, next to the bus. The scene handles the mouse.
class RelayMark : public QGraphicsItem {
public:
    /// While relays are chosen for a study, every mark stands out and says whether it is in.
    enum class Look { Plain, InStudy, Candidate, Picked };

    RelayMark(study::StudyTerminal at, const DrawContext& ctx);

    [[nodiscard]] const study::StudyTerminal& terminal() const { return at_; }
    /// Follow the branch.
    void refresh();
    void set_look(Look look, bool in_service, bool chosen);
    [[nodiscard]] Look look() const { return look_; }

    [[nodiscard]] QRectF boundingRect() const override { return {-19, -19, 38, 38}; }
    void paint(QPainter* p, const QStyleOptionGraphicsItem* option, QWidget* widget) override;

private:
    study::StudyTerminal at_;
    const DrawContext& ctx_;
    QColor color_;
    Look look_{Look::Plain};
    bool in_service_{true};
    bool open_{false};   // the breaker
    bool chosen_{false}; // the relay panel shows it
};

} // namespace vail::app
