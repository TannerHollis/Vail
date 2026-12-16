#pragma once

#include "theme.hpp"

#include <QFontMetricsF>
#include <QPainter>
#include <QPen>

#include <algorithm>
#include <cmath>
#include <optional>
#include <vector>

namespace vale::app {

/// The frame of a chart. The same on every page, so that they line up.
[[nodiscard]] inline QRectF plot_area(const QRectF& whole) { return whole.adjusted(56.0, 14.0, -16.0, -46.0); }

/// 1, 2 or 5 times a power of ten, so that about `wanted` fit in `span`.
[[nodiscard]] inline Real round_step(Real span, Real wanted) {
    const Real raw = span / wanted;
    const Real ten = std::pow(10.0, std::floor(std::log10(raw)));
    for (const Real k : {1.0, 2.0, 5.0}) {
        if (raw <= k * ten) return k * ten;
    }
    return 10.0 * ten;
}

/// Lines of text on a panel of the background color, with a color sample before those that have one.
struct TextBox {
    struct Line {
        QString text;
        std::optional<QPen> sample{};
        bool muted{false};
    };
    std::vector<Line> lines;

    [[nodiscard]] QSizeF size(const QFontMetricsF& m) const {
        qreal w = 0.0;
        for (const auto& l : lines) w = std::max(w, m.horizontalAdvance(l.text) + (l.sample || l.muted ? 26.0 : 0.0));
        return {w + 16.0, m.height() * static_cast<qreal>(lines.size()) + 10.0};
    }
    void draw(QPainter& p, QPointF at, const PlotColors& colors) const {
        const QFontMetricsF m(p.font());
        const QRectF box(at, size(m));
        QColor fill = colors.background;
        fill.setAlpha(228);
        p.setPen(QPen(colors.axis, 1.0));
        p.setBrush(fill);
        p.drawRoundedRect(box, 4.0, 4.0);
        qreal y = box.top() + 5.0;
        for (const auto& l : lines) {
            const bool indent = l.sample || l.muted;
            if (l.sample) {
                p.setPen(*l.sample);
                p.drawLine(QPointF(box.left() + 8.0, y + 0.5 * m.height()), QPointF(box.left() + 26.0, y + 0.5 * m.height()));
            }
            p.setPen(l.muted ? colors.muted : colors.text);
            p.drawText(QPointF(box.left() + (indent ? 34.0 : 8.0), y + m.ascent()), l.text);
            y += m.height();
        }
    }
};

} // namespace vale::app
