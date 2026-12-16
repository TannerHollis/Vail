#pragma once

#include "theme.hpp"

#include <QWidget>

#include <optional>
#include <vector>

namespace vale::app {

/// When relays trip, by where the fault is: along one line or several that follow each other.
class TimePlot : public QWidget {
    Q_OBJECT

public:
    struct Stretch { // a line
        QString name;
        Real length{1.0}; // of any kind, to share the width by
        QString from;     // the bus where it starts
        QString to;
    };
    struct At {
        int stretch{0};
        Real percent{0.0};
    };
    struct Point {
        At at;
        std::optional<Real> seconds; // nothing where it does not trip
        QString by;                  // the element that trips
    };
    struct Series {
        QString name;
        int slot{0}; // picks the color
        std::vector<Point> points;
        bool strong{false};
    };
    struct Gap { // between the primary and the backup of a check
        At at;
        Real primary{0.0};
        Real backup{0.0};
        bool good{true};
        QString text;
    };
    struct Contents {
        QString title;
        std::vector<Stretch> stretches;
        std::vector<Series> series;
        std::vector<Gap> gaps;     // where the check says something about the time between them, in order
        std::optional<Gap> worst;
        std::optional<At> fault;   // on screen
        QString empty;             // shown when nothing trips
    };

    explicit TimePlot(QWidget* parent = nullptr);

    void set_contents(Contents contents);
    [[nodiscard]] const Contents& contents() const { return contents_; }
    void fit();
    void print(QPainter& p, const QRectF& area) const;
    [[nodiscard]] QPointF to_screen(At at, Real seconds) const;

    [[nodiscard]] QSize sizeHint() const override { return {560, 520}; }
    [[nodiscard]] QSize minimumSizeHint() const override { return {240, 220}; }

protected:
    void paintEvent(QPaintEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseDoubleClickEvent(QMouseEvent* event) override;
    void leaveEvent(QEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;

private:
    /// Where each stretch starts, as a part of the width, and 1 at the end.
    [[nodiscard]] std::vector<Real> starts() const;
    [[nodiscard]] qreal x_of(const QRectF& a, At at) const;
    [[nodiscard]] qreal y_of(const QRectF& a, Real seconds) const;
    [[nodiscard]] std::optional<At> under(const QRectF& a, qreal x) const;
    void draw(QPainter& p, const QRectF& whole, const PlotColors& colors, bool live) const;

    Contents contents_;
    Real top_{1.0}; // seconds
    std::optional<QPointF> pointer_;
};

} // namespace vale::app
