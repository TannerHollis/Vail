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
    };
    struct Loop {
        QString name; // such as AG
        Complex ohms;
    };
    struct Line {
        Complex from, to;
        QString end; // what is written there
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
        std::optional<Load> load; // zones should stay out of it
        QString empty; // shown when there are no zones
    };

    explicit ReachPlot(QWidget* parent = nullptr);

    /// The view stays as it is while `title` does.
    void set_contents(Contents contents);
    [[nodiscard]] const Contents& contents() const { return contents_; }
    void select(const std::string& zone);
    void fit();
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
    void draw(QPainter& p, const QRectF& whole, const PlotColors& colors, bool live) const;

    Contents contents_;
    std::string selected_;
    Complex center_{0.0, 0.0};
    Real span_{20.0}; // ohms across the shorter side
    QPointF last_;
    std::optional<QPointF> pointer_;
};

} // namespace vale::app
