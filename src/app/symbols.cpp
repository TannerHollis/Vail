#include "symbols.hpp"

namespace vail::app {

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
            const QPointF c = at + out * kWinding;
            s.outlines.addEllipse(c, kWinding, kWinding);
            s.strokes.moveTo(c + QPointF(-4, -4)); // a zigzag
            s.strokes.lineTo(c + QPointF(4, -4));
            s.strokes.lineTo(c + QPointF(-4, 4));
            s.strokes.lineTo(c + QPointF(4, 4));
            const QPointF ground = at + out * (2.0 * kWinding + kBankLead);
            s.strokes.moveTo(at + out * 2.0 * kWinding);
            s.strokes.lineTo(ground);
            add_ground(s.strokes, ground, out);
            s.length = 2.0 * kWinding + kBankLead + 6.0;
            break;
        }
        default: break;
    }
    return s;
}

} // namespace vail::app
