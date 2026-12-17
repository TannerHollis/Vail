#pragma once

#include "theme.hpp"

#include <vail/core/equipment_ref.hpp>
#include <vail/protection/damage.hpp>

#include <QWidget>

#include <array>
#include <compare>
#include <optional>
#include <vector>

namespace vail::app {

/// A relay, or one of its elements by name.
struct RelayRef {
    enum class Part { Relay, Overcurrent, Zone, Device }; // Relay is the whole breaker, and Device one of the relays at it
    int relay{0};
    Part part{Part::Relay};
    std::string element;
    auto operator<=>(const RelayRef&) const = default;
};

/// One element on the chart.
struct Curve {
    RelayRef ref;
    QString name;
    int slot{0}; // picks color and dash
    protection::OvercurrentElement element;
    Real ct_ratio{1.0};
    Real scale{1.0};              // from amps at the relay to amps at the chart's voltage
    std::optional<Real> amps{};   // at the relay, primary, in the fault on screen
    bool looks_away{false};       // the fault is in the other direction
    std::string held_by{};        // what enables it, if that does not see the fault

    /// For the fault on screen.
    [[nodiscard]] std::optional<Real> fault_sec() const;
};

/// How long a line or transformer withstands current. It cannot be dragged: it follows from the equipment.
struct DamageLine {
    Ref branch;
    QString name;
    std::vector<protection::CurvePoint> points; // amps at the chart's voltage
    Real ground_shift{0.0};                     // where a relay on the delta side sees a ground fault, or 0
    std::optional<Real> amps{};                 // in the fault on screen, at the chart's voltage
    std::optional<Real> fault_sec{};            // how long it withstands that
};

/// How damage curves are drawn, on the chart and in lists.
[[nodiscard]] QPen damage_pen(const PlotColors& colors, qreal width, bool shifted = false);

/// Color and dash of a slot. Dashes set apart curves beyond the number of colors.
[[nodiscard]] QPen curve_pen(const PlotColors& colors, int slot, qreal width);

/// Time-current curves on log-log axes. Settings change by dragging; the plot only reports the result.
class CurvePlot : public QWidget {
    Q_OBJECT

public:
    explicit CurvePlot(QWidget* parent = nullptr);

    /// The view stays as it is, unless the plot was empty.
    void set_curves(std::vector<Curve> curves, std::vector<DamageLine> damage, Real kv);
    [[nodiscard]] const std::vector<Curve>& curves() const { return curves_; }
    [[nodiscard]] const std::vector<DamageLine>& damage() const { return damage_; }
    void select(const std::optional<RelayRef>& ref);
    void fit();
    void show_cursors(bool on);

    /// Draw the chart for paper or a picture file.
    void print(QPainter& p, const QRectF& area) const;

    /// Where a current (at the chart's voltage) and time are on the widget, and back.
    [[nodiscard]] QPointF to_screen(Real amps, Real seconds) const;
    [[nodiscard]] protection::CurvePoint from_screen(QPointF at) const;
    /// The grips on the current axis.
    [[nodiscard]] QPointF pickup_grip(const Curve& c) const;
    [[nodiscard]] QPointF inst_grip(const Curve& c) const;

    [[nodiscard]] QSize sizeHint() const override { return {560, 520}; }
    [[nodiscard]] QSize minimumSizeHint() const override { return {240, 220}; }

signals:
    void chosen(const vail::app::RelayRef& ref);
    void opened(const vail::app::RelayRef& ref); // with a double-click
    void edited(const vail::app::RelayRef& ref, const vail::protection::OvercurrentElement& element, const QString& what);

protected:
    void paintEvent(QPaintEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void mouseDoubleClickEvent(QMouseEvent* event) override;
    void leaveEvent(QEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;

private:
    enum class Grip { None, Pan, Dial, Pickup, InstPickup, InstDelay, Cursor0, Cursor1 };
    struct View { // log10 of amps and seconds
        Real x0{1.0}, x1{5.0}, y0{-2.0}, y1{3.0};
    };
    struct Hit {
        Grip grip{Grip::None};
        int curve{-1};
    };

    [[nodiscard]] QRectF area(const QRectF& whole) const;
    [[nodiscard]] QPointF place(const QRectF& a, Real amps, Real seconds) const;
    [[nodiscard]] Hit hit(QPointF at) const;
    [[nodiscard]] int selected_curve() const;
    void draw(QPainter& p, const QRectF& whole, const PlotColors& colors, bool live) const;
    void draw_damage(QPainter& p, const QRectF& a, const PlotColors& colors) const;
    void draw_grid(QPainter& p, const QRectF& a, const PlotColors& colors) const;
    void draw_legend(QPainter& p, const QRectF& a, const PlotColors& colors) const;
    void draw_readout(QPainter& p, const QRectF& a, const PlotColors& colors) const;
    void draw_cursors(QPainter& p, const QRectF& a, const PlotColors& colors) const;
    void drag_to(QPointF at);
    void cancel_drag();

    std::vector<Curve> curves_;
    std::vector<DamageLine> damage_;
    std::optional<RelayRef> selected_;
    Real kv_{0.0};
    View view_;
    bool cursors_on_{false};
    std::array<Real, 2> cursors_{0.1, 0.4}; // seconds

    Hit drag_;
    bool moved_{false};
    QPointF press_;
    View press_view_;
    protection::OvercurrentElement before_; // the element as it was when the drag began
    Real grabbed_sec_{0.0};
    QString changing_;  // the setting being dragged, with its value
    std::optional<QPointF> pointer_;
};

} // namespace vail::app
