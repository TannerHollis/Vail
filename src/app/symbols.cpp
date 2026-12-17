#include "symbols.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace vail::app {

namespace {

/// How a winding is connected, about `r` in size to each side of `c`.
QPainterPath connection_symbol(WindingConnection connection, QPointF c, Real r) {
    QPainterPath path;
    const auto at = [&](Real x, Real y) { return c + QPointF(x * r, y * r); };
    const auto line = [&](std::initializer_list<QPointF> points) {
        path.moveTo(*points.begin());
        for (auto p = points.begin() + 1; p != points.end(); ++p) path.lineTo(*p);
    };
    switch (connection) {
        case WindingConnection::WyeGrounded: // its ground is outside of the circle
        case WindingConnection::WyeUngrounded:
            line({at(-0.85, -0.8), at(0.0, 0.0), at(0.85, -0.8)});
            line({at(0.0, 0.0), at(0.0, 1.0)});
            break;
        case WindingConnection::DeltaLagging:
        case WindingConnection::DeltaLeading:
            path.moveTo(at(0.0, -0.95));
            path.lineTo(at(0.95, 0.7));
            path.lineTo(at(-0.95, 0.7));
            path.closeSubpath();
            break;
        case WindingConnection::Auto: // one winding with a tap
            path.moveTo(at(-0.3, -1.05));
            for (int k = 0; k < 3; ++k) path.quadTo(at(0.9, -0.7 + 0.7 * k), at(-0.3, -0.35 + 0.7 * k));
            line({at(-0.3, -0.35), at(-0.95, -0.35)});
            break;
    }
    return path;
}

} // namespace

std::vector<WindingSymbol> windings_symbol(const std::vector<QPointF>& at, const std::vector<WindingConnection>& connections, Real radius) {
    const std::size_t n = at.size();
    std::vector<std::vector<Real>> under(n); // the angles where another winding passes over, in degrees
    const auto angle = [](QPointF d) { return std::atan2(-d.y(), d.x()) * 180.0 / std::numbers::pi; };
    for (std::size_t i = 0; i + 1 < n || (n > 2 && i < n); ++i) {
        const std::size_t j = (i + 1) % n;
        const QPointF d = at[j] - at[i];
        const Real half = 0.5 * std::hypot(d.x(), d.y());
        if (half <= 0.0 || half >= radius) continue;
        const QPointF up = QPointF(d.y(), -d.x()) * (0.5 * std::sqrt(radius * radius - half * half) / half);
        under[j].push_back(angle(0.5 * (at[i] + at[j]) + up - at[j]));
        under[i].push_back(angle(0.5 * (at[i] + at[j]) - up - at[i]));
    }
    QPointF middle;
    for (const QPointF p : at) middle += p / static_cast<Real>(n);

    std::vector<WindingSymbol> out(n);
    for (std::size_t i = 0; i < n; ++i) {
        const QRectF box(at[i] - QPointF(radius, radius), QSizeF(2.0 * radius, 2.0 * radius));
        out[i].circle.addEllipse(box);
        auto& gaps = under[i];
        std::sort(gaps.begin(), gaps.end());
        if (gaps.empty()) out[i].ring = out[i].circle;
        constexpr Real gap = 12.0; // to each side
        for (std::size_t k = 0; k < gaps.size(); ++k) {
            const Real next = k + 1 < gaps.size() ? gaps[k + 1] : gaps[0] + 360.0;
            const Real sweep = next - gaps[k] - 2.0 * gap;
            if (sweep <= 0.0) continue;
            out[i].ring.arcMoveTo(box, gaps[k] + gap);
            out[i].ring.arcTo(box, gaps[k] + gap, sweep);
        }
        // Away from the other windings, where the circle is free.
        const QPointF away = at[i] - middle;
        const Real length = std::hypot(away.x(), away.y());
        const QPointF c = at[i] + (length > 0.0 ? away * (0.18 * radius / length) : QPointF());
        out[i].connection = connection_symbol(connections[i], c, 0.42 * radius);
    }
    return out;
}

void add_ground(QPainterPath& path, QPointF at, QPointF out) {
    const QPointF across(-out.y(), out.x());
    for (int i = 0; i < 3; ++i) {
        const QPointF c = at + out * (3.0 * i);
        const Real half = 7.0 - 2.5 * i;
        path.moveTo(c - across * half);
        path.lineTo(c + across * half);
    }
}

Symbol symbol_of(Kind kind, QPointF at, QPointF out, bool reactor) {
    Symbol s;
    const QPointF across(-out.y(), out.x());
    switch (kind) {
        case Kind::Generator: {
            const QPointF c = at + out * kSymbol;
            s.outlines.addEllipse(c, kSymbol, kSymbol);
            // One cycle of a sine wave marks a rotating machine.
            s.strokes.moveTo(c + QPointF(-6, 0));
            s.strokes.cubicTo(c + QPointF(-4, -8), c + QPointF(-2, -8), c);
            s.strokes.cubicTo(c + QPointF(2, 8), c + QPointF(4, 8), c + QPointF(6, 0));
            s.length = 2.0 * kSymbol;
            break;
        }
        case Kind::Inverter: {
            const QPointF c = at + out * kSymbol;
            s.outlines.addRect(QRectF(c - QPointF(kSymbol, kSymbol), QSizeF(2 * kSymbol, 2 * kSymbol)));
            s.strokes.moveTo(c + QPointF(-kSymbol, kSymbol));
            s.strokes.lineTo(c + QPointF(kSymbol, -kSymbol));
            for (const Real y : {-6.0, -3.5}) { // DC side
                s.strokes.moveTo(c + QPointF(-8, y));
                s.strokes.lineTo(c + QPointF(-2, y));
            }
            s.strokes.moveTo(c + QPointF(1, 6)); // AC side
            s.strokes.cubicTo(c + QPointF(3, 2), c + QPointF(6, 10), c + QPointF(8, 5));
            s.length = 2.0 * kSymbol;
            break;
        }
        case Kind::Load: {
            s.solids.moveTo(at + out * 14.0);
            s.solids.lineTo(at + across * 7.0);
            s.solids.lineTo(at - across * 7.0);
            s.solids.closeSubpath();
            s.length = 14.0;
            break;
        }
        case Kind::Shunt: {
            if (!reactor) {
                for (const Real d : {0.0, 5.0}) {
                    s.strokes.moveTo(at + out * d - across * 8.0);
                    s.strokes.lineTo(at + out * d + across * 8.0);
                }
                s.strokes.moveTo(at + out * 5.0);
            } else {
                s.strokes.moveTo(at);
                for (int k = 0; k < 3; ++k) {
                    s.strokes.quadTo(at + out * (4.0 * k + 2.0) + across * 8.0, at + out * (4.0 * (k + 1)));
                }
            }
            s.strokes.lineTo(at + out * 14.0);
            add_ground(s.strokes, at + out * 14.0, out);
            s.length = 20.0;
            break;
        }
        case Kind::GroundingBank: {
            const QPointF c = at + out * kBankWinding;
            s.outlines.addEllipse(c, kBankWinding, kBankWinding);
            s.strokes.moveTo(c + QPointF(-4, -4)); // a zigzag
            s.strokes.lineTo(c + QPointF(4, -4));
            s.strokes.lineTo(c + QPointF(-4, 4));
            s.strokes.lineTo(c + QPointF(4, 4));
            const QPointF ground = at + out * (2.0 * kBankWinding + kBankLead);
            s.strokes.moveTo(at + out * 2.0 * kBankWinding);
            s.strokes.lineTo(ground);
            add_ground(s.strokes, ground, out);
            s.length = 2.0 * kBankWinding + kBankLead + 6.0;
            break;
        }
        default: break;
    }
    return s;
}

} // namespace vail::app
