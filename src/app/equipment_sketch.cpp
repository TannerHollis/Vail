#include "equipment_sketch.hpp"

#include "symbols.hpp"

#include <QPainter>

#include <cmath>
#include <numbers>
#include <utility>

namespace vail::app {

namespace {

constexpr int kHeight = 116;
constexpr int kHeightOfThree = 148; // two buses above each other
constexpr qreal kSide = 176.0; // room for the text beside a bus
constexpr qreal kScale = 1.5;  // of the symbols, next to those on the diagram

} // namespace

EquipmentSketch::EquipmentSketch(QWidget* parent) : QWidget(parent) {
    setFixedHeight(kHeight);
    connect(&ThemeManager::instance(), &ThemeManager::changed, this, qOverload<>(&QWidget::update));
}

void EquipmentSketch::set_contents(Contents contents) {
    contents_ = std::move(contents);
    setFixedHeight(contents_.ends.size() > 2 ? kHeightOfThree : kHeight);
    update();
}

void EquipmentSketch::paintEvent(QPaintEvent*) {
    const Theme& theme = ThemeManager::instance().current();
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.fillRect(rect(), theme.diagram.canvas);
    if (contents_.ends.empty()) return;

    QFont strong = font();
    strong.setWeight(QFont::DemiBold);
    const auto text = [&](const QRectF& box, int side, const QString& what, bool bold, const QColor& color) {
        p.setFont(bold ? strong : font());
        p.setPen(color);
        p.drawText(box, side | Qt::AlignVCenter, p.fontMetrics().elidedText(what, Qt::ElideRight, static_cast<int>(box.width())));
    };
    const qreal line = QFontMetricsF(strong).height() + 1.0;
    // A bus: its bar, with what it is on the outer side.
    const auto bus = [&](const EquipmentSketch::End& e, qreal x, qreal y, qreal half, bool left) {
        const QColor color = theme.diagram.voltage_color(e.kv);
        p.setPen(QPen(color, 5.0, Qt::SolidLine, Qt::FlatCap));
        p.drawLine(QPointF(x, y - half), QPointF(x, y + half));
        const qreal wide = kSide - 28.0;
        const int lines = e.note.isEmpty() ? 2 : 3;
        QRectF row(left ? x - wide - 12.0 : x + 12.0, y - 0.5 * lines * line, wide, line);
        const int side = left ? Qt::AlignRight : Qt::AlignLeft;
        text(row, side, e.bus, true, theme.text);
        row.translate(0.0, line);
        text(row, side, tr("%1 kV").arg(e.kv, 0, 'g', 6), false, color);
        row.translate(0.0, line);
        if (!e.note.isEmpty()) text(row, side, e.note, false, theme.muted);
    };

    const qreal w = width();
    const qreal mid = 0.5 * w;
    const bool two_windings = contents_.kind == Kind::Transformer2W; // its neutrals need room below
    const qreal y = 0.5 * height() + (two_windings ? -7.0 : contents_.name.isEmpty() || contents_.ends.size() > 2 ? 0.0 : 6.0);
    if (!contents_.in_service) p.setOpacity(0.45);
    const auto wire = [&](Real kv) {
        QPen pen(theme.diagram.voltage_color(kv), 2.0);
        if (!contents_.in_service) pen.setDashPattern({4.0, 3.0});
        pen.setJoinStyle(Qt::MiterJoin);
        return pen;
    };
    const auto& ends = contents_.ends;
    const qreal x0 = ends.size() > 1 ? kSide : mid - 60.0;
    const qreal x1 = w - kSide;
    qreal name_y = 8.0;

    if (contents_.kind == Kind::Bus) {
        p.setPen(QPen(theme.diagram.voltage_color(ends[0].kv), 6.0, Qt::SolidLine, Qt::FlatCap));
        p.drawLine(QPointF(mid - 110.0, y + 8.0), QPointF(mid + 110.0, y + 8.0));
        text(QRectF(mid - 200.0, y - 2.0 * line, 400.0, line), Qt::AlignHCenter, ends[0].bus, true, theme.text);
        text(QRectF(mid - 200.0, y - line, 400.0, line), Qt::AlignHCenter, tr("%1 kV").arg(ends[0].kv, 0, 'g', 6), false, theme.diagram.voltage_color(ends[0].kv));
        text(QRectF(mid - 200.0, y + 18.0, 400.0, line), Qt::AlignHCenter, contents_.note, false, theme.muted);
        return;
    }

    const auto breaker = [&](const EquipmentSketch::End& end, qreal x, qreal at) {
        const QColor color = theme.diagram.voltage_color(end.kv);
        p.setPen(QPen(color, 2.0));
        p.setBrush(end.breaker_open ? theme.diagram.canvas : color); // filled is closed, as on the diagram
        p.drawRect(QRectF(x - 6.0, at - 6.0, 12.0, 12.0));
    };
    p.setBrush(Qt::NoBrush);
    if (contents_.kind == Kind::Line) {
        p.setPen(wire(ends[0].kv));
        p.drawLine(QPointF(x0, y), QPointF(x1, y));
        breaker(ends[0], x0 + 22.0, y);
        breaker(ends[1], x1 - 22.0, y);
        name_y = y - 14.0 - line;
    } else if (contents_.kind == Kind::Transformer2W || contents_.kind == Kind::Transformer3W) {
        const bool three = ends.size() > 2;
        const qreal r = three ? 13.0 : 16.0;
        const qreal apart = three ? kApart * r / std::numbers::sqrt3 : 0.5 * kApart * r;
        const qreal right = three ? 0.5 * apart : apart; // the two on the right, which are above each other
        const qreal lift = three ? 0.5 * kApart * r : 0.0;
        std::vector<QPointF> at{{mid - apart, y}, {mid + right, y - lift}};
        if (three) at.push_back({mid + right, y + lift});
        std::vector<WindingConnection> connections;
        for (const auto& end : ends) connections.push_back(end.winding.value_or(WindingConnection::WyeGrounded));
        const auto symbols = windings_symbol(at, connections, r);
        const auto draw_winding = [&](std::size_t i) {
            p.setPen(QPen(theme.diagram.voltage_color(ends[i].kv), 2.0, Qt::SolidLine, Qt::FlatCap, Qt::MiterJoin));
            p.drawPath(symbols[i].ring);
            p.setPen(QPen(theme.diagram.voltage_color(ends[i].kv), 1.5, Qt::SolidLine, Qt::FlatCap, Qt::MiterJoin));
            p.drawPath(symbols[i].connection);
        };
        // The neutrals to ground. The windings of an autotransformer share one.
        bool shared = false;
        for (std::size_t i = 0; i < ends.size(); ++i) {
            const bool autotransformer = connections[i] == WindingConnection::Auto;
            if (connections[i] != WindingConnection::WyeGrounded && (!autotransformer || shared)) continue;
            shared = shared || autotransformer;
            const QPointF out(0.0, three && i == 1 ? -1.0 : 1.0);
            QPointF from = at[i] + out * r;
            if (!three && autotransformer && connections[1 - i] == WindingConnection::Auto) from = QPointF(mid, y + r * std::sqrt(1.0 - 0.25 * kApart * kApart));
            QPainterPath path(from);
            const QPointF ground(from.x(), three ? from.y() + 9.0 * out.y() : y + r + 9.0);
            path.lineTo(ground);
            add_ground(path, ground, out);
            p.setPen(QPen(theme.diagram.voltage_color(ends[i].kv), 1.5, Qt::SolidLine, Qt::FlatCap));
            p.drawPath(path);
        }
        const qreal up = three ? 33.0 : 0.0;
        p.setPen(wire(ends[0].kv));
        p.drawLine(QPointF(x0, y), QPointF(mid - apart - r, y));
        draw_winding(0);
        for (std::size_t i = 1; i < ends.size(); ++i) {
            const qreal dy = !three ? 0.0 : i == 1 ? -up : up;
            const qreal cy = at[i].y();
            p.setPen(wire(ends[i].kv));
            const qreal from = at[i].x() + r;
            p.drawPolyline(QPolygonF{QPointF(from, cy), QPointF(from + 24.0, cy), QPointF(from + 24.0, y + dy), QPointF(x1, y + dy)});
            draw_winding(i);
        }
        breaker(ends[0], x0 + 22.0, y);
        for (std::size_t i = 1; i < ends.size(); ++i) breaker(ends[i], x1 - 22.0, !three ? y : y + (i == 1 ? -up : up));
        p.setBrush(Qt::NoBrush);
        if (three) {
            bus(ends[1], x1, y - up, 25.0, false);
            bus(ends[2], x1, y + up, 25.0, false);
        }
        name_y = three ? 4.0 : y - r - 8.0 - line;
    } else {
        // The symbol goes on from the end of the conductor, as on the diagram.
        const qreal start = mid + 20.0;
        const QColor color = theme.diagram.voltage_color(ends[0].kv);
        p.setPen(wire(ends[0].kv));
        p.drawLine(QPointF(x0, y), QPointF(start, y));
        const Symbol symbol = symbol_of(contents_.kind, {}, {1.0, 0.0}, contents_.reactor);
        p.save();
        p.translate(start, y);
        p.scale(kScale, kScale);
        p.fillPath(symbol.solids, color);
        p.setPen(QPen(color, 2.0 / kScale, Qt::SolidLine, Qt::FlatCap, Qt::MiterJoin));
        p.setBrush(Qt::NoBrush);
        p.drawPath(symbol.strokes);
        p.drawPath(symbol.outlines);
        p.restore();
        const qreal x = start + kScale * symbol.length + 12.0;
        text(QRectF(x, y - line, w - x - 12.0, line), Qt::AlignLeft, contents_.name, true, theme.text);
        text(QRectF(x, y, w - x - 12.0, line), Qt::AlignLeft, contents_.note, false, theme.muted);
        bus(ends[0], x0, y, 32.0, true);
        return;
    }
    bus(ends[0], x0, y, 32.0, true);
    if (ends.size() == 2) bus(ends[1], x1, y, 32.0, false);
    text(QRectF(x0 + 8.0, std::max(name_y, 4.0), x1 - x0 - 16.0, line), Qt::AlignHCenter, contents_.name, true, theme.text);
    text(QRectF(x0 + 8.0, y + (two_windings ? 36.0 : 24.0), x1 - x0 - 16.0, line), Qt::AlignHCenter, contents_.note, false, theme.muted);
}

} // namespace vail::app
