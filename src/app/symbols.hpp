#pragma once

#include <vail/core/equipment_ref.hpp>
#include <vail/core/network.hpp>
#include <vail/core/types.hpp>

#include <QPainterPath>
#include <QPointF>

#include <vector>

namespace vail::app {

inline constexpr Real kSymbol = 11.0;    // radius of a generator, and half the side of an inverter
inline constexpr Real kBankWinding = 9.0; // radius of a grounding bank
inline constexpr Real kWinding = 10.0;   // radius of a transformer winding
inline constexpr Real kApart = 1.5;      // between the middles of two windings, in radii
inline constexpr Real kNeutralLead = 14.0; // from a winding to its ground, with room for a relay
inline constexpr Real kBankLead = 14.0;  // between a grounding bank and its ground

/// The shapes of a symbol, for the diagram and for the sketch in a dialog.
struct Symbol {
    QPainterPath strokes;
    QPainterPath outlines; // closed shapes that a conductor does not show through
    QPainterPath solids;
    Real length{0.0}; // from the end of its conductor to its far side
};

/// One winding of a transformer, to draw in the color of its voltage.
struct WindingSymbol {
    QPainterPath circle;     // all of it
    QPainterPath ring;       // with a gap where another winding passes over it
    QPainterPath connection; // wye, delta, or autotransformer
};

/// The windings of a transformer with their middles at `at`, linked like a chain: of two that cross, each passes over the other once.
[[nodiscard]] std::vector<WindingSymbol> windings_symbol(const std::vector<QPointF>& at, const std::vector<WindingConnection>& connections, Real radius);

/// The three bars of a ground at the end of a conductor.
void add_ground(QPainterPath& path, QPointF at, QPointF out);

/// The symbol of what hangs on one bus: a source, load, shunt or grounding bank. Its conductor ends at `at` and comes in the direction
/// `out`, a unit vector.
[[nodiscard]] Symbol symbol_of(Kind kind, QPointF at, QPointF out, bool reactor = false);

} // namespace vail::app
