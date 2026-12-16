#pragma once

#include "theme.hpp"

#include <vale/protection/relay_models.hpp>

#include <QWidget>

#include <optional>
#include <vector>

namespace vale::app {

/// Distance zones and the fault on the R-X plane, in primary ohms.
class ReachPlot : public QWidget {
    Q_OBJECT

public:
    struct Zone {
        std::string id;
        std::vector<Complex> outline; // closed
        bool ground{false};           // drawn dashed
        bool operates{false};         // in the fault on screen
        std::optional<Real> delay_sec{0.0}; // nothing if it does not trip
        int slot{0}; // picks the color. The phase and ground zone of a pair share one
        std::vector<Complex> whole{};               // as if nothing were blocked for load
        std::vector<std::vector<Complex>> limits{}; // the blinders, or the edges of the load area
    };
    struct Loop {
        QString name; // such as AG
        Complex ohms; // where it is on the chart
        std::optional<Complex> measured{}; // what the relay itself measures, if the chart does not start at it
    };
    struct Line {
        Complex from, to;
        QString end; // what is written there
    };
    struct Path { // what a relay measures while the fault moves along its line
        struct Point {
            Real percent;
            Complex ohms;
        };
        std::vector<Point> points;
    };
    struct Relay { // marked where it sits
        QString name;
        Complex at;
    };
    struct Load {
        Real ohms{0.0}; // at the most load. Less load lies farther out
        Real angle_deg{0.0};
    };
    struct Contents {
        QString title;
        std::vector<Zone> zones;
        std::vector<Line> lines; // one after the other, as seen from the relay
        std::vector<Loop> loops;
        std::vector<Path> paths;
        std::vector<Relay> relays; // only where the chart is drawn as the lines lie
        std::optional<Load> load; // zones should stay out of it
        QString empty; // shown when there are no zones
    };

    explicit ReachPlot(QWidget* parent = nullptr);

    /// The view stays as it is while `title` does.
    void set_contents(Contents contents);
    [[nodiscard]] const Contents& contents() const { return contents_; }
    void select(const std::string& zone);
    void fit();
    /// Draw the whole zones with their blinders and what those block, or only where the zones trip.
    void show_blinders(bool on);
    [[nodiscard]] bool blinders_shown() const { return blinders_; }
    void print(QPainter& p, const QRectF& area) const;

    [[nodiscard]] QPointF to_screen(Complex ohms) const;

    [[nodiscard]] QSize sizeHint() const override { return {560, 520}; }
    [[nodiscard]] QSize minimumSizeHint() const override { return {240, 220}; }

signals:
    void chosen(const std::string& zone);

protected:
    void paintEvent(QPaintEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseDoubleClickEvent(QMouseEvent* event) override;
    void leaveEvent(QEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;

private:
    // `a` is the frame of the chart.
    [[nodiscard]] qreal scale(const QRectF& a) const; // pixels per ohm
    [[nodiscard]] QPointF place(const QRectF& a, Complex ohms) const;
    [[nodiscard]] Complex from_screen(QPointF at) const;
    [[nodiscard]] const std::vector<Complex>& drawn(const Zone& zone) const { return blinders_ ? zone.whole : zone.outline; }
    void draw(QPainter& p, const QRectF& whole, const PlotColors& colors, bool live) const;

    Contents contents_;
    std::string selected_;
    bool blinders_{false};
    Complex center_{0.0, 0.0};
    Real span_{20.0}; // ohms across the shorter side
    QPointF last_;
    std::optional<QPointF> pointer_;
};

} // namespace vale::app
