#pragma once

#include <vail/core/equipment_ref.hpp>
#include <vail/core/types.hpp>

#include <QPainterPath>
#include <QPointF>

namespace vail::app {

inline constexpr Real kSymbol = 11.0;    // radius of a generator, and half the side of an inverter
inline constexpr Real kWinding = 9.0;    // radius
inline constexpr Real kBankLead = 14.0;  // between a grounding bank and its ground

/// The shapes of a symbol, for the diagram and for the sketch in a dialog.
struct Symbol {
    QPainterPath strokes;
    QPainterPath outlines; // closed shapes that a conductor does not show through
    QPainterPath solids;
    Real length{0.0}; // from the end of its conductor to its far side
};

/// The three bars of a ground at the end of a conductor.
void add_ground(QPainterPath& path, QPointF at, QPointF out);

/// The symbol of what hangs on one bus: a source, load, shunt or grounding bank. Its conductor ends at `at` and comes in the direction
/// `out`, a unit vector.
[[nodiscard]] Symbol symbol_of(Kind kind, QPointF at, QPointF out, bool reactor = false);

} // namespace vail::app
