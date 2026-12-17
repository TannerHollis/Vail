#include "one_line_items.hpp"

#include "symbols.hpp"

#include <vail/edit/relay_edit.hpp>
#include <vail/protection/coordination.hpp>

#include <vail/edit/diagram.hpp>

#include <QFont>
#include <QFontMetricsF>
#include <QCursor>
#include <QPainter>
#include <QPainterPathStroker>
#include <QPen>
#include <QStyleOptionGraphicsItem>

#include <algorithm>
#include <cmath>
#include <numbers>
#include <tuple>

namespace vail::app {

namespace {

constexpr Real kStem = 22.0;
constexpr Real kMark = 12.0;     // from a bus to the middle of a breaker
constexpr Real kEndText = 20.0;  // from a bus to the flow text, clear of the breaker
constexpr Real kFlowText = 80.0; // from a bus to the end of that text
constexpr Real kGap = 22.0;      // between a bus and what is disconnected from it
constexpr Real kArrow = 30.0;    // from a bus to the arrow for fault current
constexpr Real kHidden = 0.55;   // zoom below which the connections of windings are not drawn
constexpr Real kReadable = 0.8;  // zoom from which they are drawn in full
constexpr Real kDimmed = 0.5;    // opacity of what is out of service

template <class T>
const T* find_id(const std::vector<T>& items, int id) {
    const auto it = std::find_if(items.begin(), items.end(), [id](const T& t) { return t.id == id; });
    return it == items.end() ? nullptr : &*it;
}

QPainterPath polyline(const std::vector<DiagramPoint>& pts) {
    QPainterPath path;
    if (pts.empty()) return path;
    path.moveTo(to_qt(pts.front()));
    for (std::size_t i = 1; i < pts.size(); ++i) path.lineTo(to_qt(pts[i]));
    return path;
}

/// Leave out the start of a path.
std::vector<DiagramPoint> without_start(std::vector<DiagramPoint> pts, Real gap) {
    while (pts.size() >= 2) {
        const Real length = std::hypot(pts[1].x - pts[0].x, pts[1].y - pts[0].y);
        if (length > gap) {
            const Real share = gap / length;
            pts[0] = {pts[0].x + share * (pts[1].x - pts[0].x), pts[0].y + share * (pts[1].y - pts[0].y)};
            return pts;
        }
        gap -= length;
        pts.erase(pts.begin());
    }
    return pts;
}

/// Leave out the ends that are disconnected, but never more than a third at each.
std::vector<DiagramPoint> connected_part(std::vector<DiagramPoint> pts, std::pair<bool, bool> open) {
    Real length = 0.0;
    for (std::size_t i = 1; i < pts.size(); ++i) length += std::hypot(pts[i].x - pts[i - 1].x, pts[i].y - pts[i - 1].y);
    const Real gap = std::min(kGap, length / 3.0);
    if (open.first) pts = without_start(std::move(pts), gap);
    if (open.second) {
        std::reverse(pts.begin(), pts.end());
        pts = without_start(std::move(pts), gap);
        std::reverse(pts.begin(), pts.end());
    }
    return pts;
}

/// Where a symbol and the name have the most room.
struct Anchor {
    QPointF at;
    QPointF direction{1.0, 0.0};
};

/// Middle of the longest clear stretch, on a horizontal run if one has the needed room: text beside a
/// vertical run reaches into its surroundings. The ends of the path are kept for the flow text. A symbol stays clear of corners.
Anchor roomiest_run(const std::vector<DiagramPoint>& pts, Real needed, Real half_symbol) {
    Anchor best;
    Real best_score = -1e9;
    for (std::size_t i = 1; i < pts.size(); ++i) {
        const QPointF a = to_qt(pts[i - 1]);
        const QPointF b = to_qt(pts[i]);
        const Real length = std::hypot(b.x() - a.x(), b.y() - a.y());
        if (length < 0.5) continue;
        const Real before = i == 1 ? kFlowText : 0.0;
        const Real after = i + 1 == pts.size() ? kFlowText : 0.0;
        const Real room = length - before - after;
        const bool fits_level = std::abs(a.y() - b.y()) < 0.5 && room >= needed;
        const Real score = fits_level ? room + 1e6 : room;
        if (score <= best_score + 0.5) continue;
        best_score = score;
        best.direction = (b - a) / length;
        Real along = room > 0.0 ? before + 0.5 * room : 0.5 * length;
        const Real clear = half_symbol + 8.0;
        if (half_symbol > 0.0) along = length > 2.0 * clear ? std::clamp(along, clear, length - clear) : 0.5 * length;
        best.at = a + best.direction * along;
    }
    return best;
}

bool is_vertical(QPointF direction) { return std::abs(direction.y()) > std::abs(direction.x()); }

/// Where the name and symbol of a branch go.
Anchor symbol_place(const std::vector<DiagramPoint>& path, const std::string& name, bool transformer) {
    return roomiest_run(path, std::max(5.5 * static_cast<Real>(name.size()), transformer ? (4.0 + kApart) * kWinding : 0.0),
                        transformer ? (1.0 + 0.5 * kApart) * kWinding : 0.0);
}

/// The part of a path up to a circle. Nothing if it never gets there.
std::optional<std::vector<DiagramPoint>> up_to_circle(const std::vector<DiagramPoint>& path, QPointF middle, Real radius) {
    std::vector<DiagramPoint> out;
    for (std::size_t i = 0; i < path.size(); ++i) {
        const QPointF b = to_qt(path[i]) - middle;
        if (QPointF::dotProduct(b, b) > radius * radius) {
            if (i == 0) {
                out.push_back(path[i]);
                continue;
            }
            // Both ends of this run are outside, but it can still touch the circle between them.
        }
        if (i == 0) return out; // the path starts inside
        const QPointF a = to_qt(path[i - 1]) - middle;
        const QPointF d = b - a;
        const Real dd = QPointF::dotProduct(d, d);
        const Real ad = QPointF::dotProduct(a, d);
        const Real root = ad * ad - dd * (QPointF::dotProduct(a, a) - radius * radius);
        if (dd > 0.0 && root >= 0.0) {
            const Real t = (-ad - std::sqrt(root)) / dd;
            if (t >= 0.0 && t <= 1.0) {
                out.push_back(from_qt(middle + a + d * t));
                return out;
            }
        }
        out.push_back(path[i]);
    }
    return std::nullopt;
}

/// Where the windings of a three-winding transformer are, and the way from each bus to its own.
struct ThreeWindings {
    std::array<QPointF, 3> at;
    std::array<std::vector<DiagramPoint>, 3> leads;
};

/// How far a point is from a path.
Real distance_to(const std::vector<DiagramPoint>& path, QPointF p) {
    Real best = 1e9;
    for (std::size_t i = 1; i < path.size(); ++i) {
        const QPointF a = to_qt(path[i - 1]), d = to_qt(path[i]) - a;
        const Real dd = QPointF::dotProduct(d, d);
        const Real t = dd > 0.0 ? std::clamp(QPointF::dotProduct(p - a, d) / dd, 0.0, 1.0) : 0.0;
        const QPointF off = a + d * t - p;
        best = std::min(best, std::hypot(off.x(), off.y()));
    }
    return best;
}

/// Whether two paths of level and upright runs touch, or come closer than `gap`.
bool too_close(const std::vector<DiagramPoint>& a, const std::vector<DiagramPoint>& b, Real gap) {
    const auto box = [](DiagramPoint p, DiagramPoint q) { return std::array{std::min(p.x, q.x), std::max(p.x, q.x), std::min(p.y, q.y), std::max(p.y, q.y)}; };
    for (std::size_t i = 1; i < a.size(); ++i) {
        for (std::size_t j = 1; j < b.size(); ++j) {
            const auto p = box(a[i - 1], a[i]), q = box(b[j - 1], b[j]);
            if (p[0] - gap < q[1] && q[0] - gap < p[1] && p[2] - gap < q[3] && q[2] - gap < p[3]) return true;
        }
    }
    return false;
}

/// The windings are turned so that each lead reaches its own winding, and not through another one.
ThreeWindings three_windings(const NetworkModel& net, const Transformer3W& x) {
    const int ids[] = {x.bus_primary, x.bus_secondary, x.bus_tertiary};
    const QPointF middle = to_qt(x.graphic.center);
    const Real out = kApart * kWinding / std::numbers::sqrt3; // from the middle of the symbol to that of a winding
    const Real low = 0.5 * out, wide = 0.5 * kApart * kWinding;
    const QPointF turns[4][3] = {{{-wide, -low}, {wide, -low}, {0, out}}, {{-wide, low}, {wide, low}, {0, -out}},
                                 {{-low, -wide}, {-low, wide}, {out, 0}}, {{low, -wide}, {low, wide}, {-out, 0}}};
    ThreeWindings best;
    Real least = 1e12;
    for (const auto& places : turns) {
        // Each winding at each place: the ways there, and how good they are.
        struct Way {
            std::vector<DiagramPoint> path;
            Real cost;
        };
        std::array<std::array<std::vector<Way>, 3>, 3> ways;
        for (std::size_t w = 0; w < 3; ++w) {
            const Bus& bus = net.bus_by_id(ids[w]);
            const DiagramPoint from = diagram::bar_point(bus, x.graphic.offsets[w]);
            for (std::size_t p = 0; p < 3; ++p) {
                const QPointF at = middle + places[p];
                int option = 0;
                for (const QPointF to : {middle, at}) {
                    for (const bool vertical : {!bus.bar_vertical, bus.bar_vertical}) {
                        const Real choice = 10.0 * option++; // straight to the middle, if nothing speaks against it
                        auto path = up_to_circle(diagram::route(from, bus.bar_vertical, from_qt(to), vertical, {}), at, kWinding);
                        if (!path) continue;
                        Real cost = choice + 15.0 * static_cast<Real>(path->size());
                        for (std::size_t i = 1; i < path->size(); ++i) cost += std::abs((*path)[i].x - (*path)[i - 1].x) + std::abs((*path)[i].y - (*path)[i - 1].y);
                        for (std::size_t other = 0; other < 3; ++other) {
                            if (other != p && distance_to(*path, middle + places[other]) < kWinding + 2.0) cost += 1e5;
                        }
                        ways[w][p].push_back({std::move(*path), cost});
                    }
                }
            }
        }
        std::array<std::size_t, 3> place{0, 1, 2};
        do {
            for (const Way& a : ways[0][place[0]]) {
                for (const Way& b : ways[1][place[1]]) {
                    const Real two = a.cost + b.cost + (too_close(a.path, b.path, 5.0) ? 1e4 : 0.0);
                    if (two >= least) continue;
                    for (const Way& c : ways[2][place[2]]) {
                        const Real cost = two + c.cost + (too_close(a.path, c.path, 5.0) ? 1e4 : 0.0) + (too_close(b.path, c.path, 5.0) ? 1e4 : 0.0);
                        if (cost >= least - 1e-6) continue;
                        least = cost;
                        best.leads = {a.path, b.path, c.path};
                        for (std::size_t w = 0; w < 3; ++w) best.at[w] = middle + places[place[w]];
                    }
                }
            }
        } while (std::next_permutation(place.begin(), place.end()));
    }
    return best;
}

QString name_text(const std::string& name) { return QString::fromStdString(name); }

QString power_text(Real p, Real q) {
    return QString("%1 %2 j%3").arg(p, 0, 'f', 1).arg(q < 0.0 ? "-" : "+").arg(std::abs(q), 0, 'f', 1);
}

Complex pick(const Seq012& v, FaultQuantity quantity) {
    const PhaseABC abc = v.to_abc();
    switch (quantity) {
        case FaultQuantity::PhaseA: return abc.a;
        case FaultQuantity::PhaseB: return abc.b;
        case FaultQuantity::PhaseC: return abc.c;
        case FaultQuantity::Ground: return 3.0 * v.v0;
        case FaultQuantity::Positive: return v.v1;
        case FaultQuantity::Negative: return v.v2;
    }
    return {};
}

/// Magnitude and angle of a sequence current on the bus's own base, in amps.
QString current_text(const DrawContext& ctx, const Seq012& pu, const Bus& bus) {
    const Complex i = pick(pu, ctx.quantity) * units::base_current_amps(ctx.network->base_mva(), bus.base_kv);
    if (std::abs(i) < 0.5) return "0 A";
    return QString("%1 A ∠%2°").arg(std::abs(i), 0, 'f', 0).arg(angle_deg(i), 0, 'f', 0);
}

/// 1 for a current that flows toward the fault, -1 for one that comes from it, 0 for neither. A phasor has no direction of
/// its own, so it is compared with the current into the fault: what feeds the fault is nearly in phase with that. A phase that is
/// not faulted has nothing to compare with, so all sequences count together unless one of them is shown.
int toward_fault(const shortcircuit::FaultResult& fault, const Seq012& i, FaultQuantity quantity) {
    if (shortcircuit::is_open_phase(fault.spec.fault_type)) return 0; // nothing feeds an opening
    const Seq012& f = fault.i_fault_012_pu;
    const bool zero = quantity != FaultQuantity::Positive && quantity != FaultQuantity::Negative;
    const bool positive = quantity != FaultQuantity::Ground && quantity != FaultQuantity::Negative;
    const bool negative = quantity != FaultQuantity::Ground && quantity != FaultQuantity::Positive;
    Real along = 0.0, sizes_i = 0.0, sizes_f = 0.0;
    for (const auto& [counts, a, b] : {std::tuple{zero, i.v0, f.v0}, {positive, i.v1, f.v1}, {negative, i.v2, f.v2}}) {
        if (!counts) continue;
        along += (a * std::conj(b)).real();
        sizes_i += std::norm(a);
        sizes_f += std::norm(b);
    }
    const Real least = 0.1 * std::sqrt(sizes_i * sizes_f);
    return sizes_i <= 0.0 || sizes_f <= 1e-12 ? 0 : along > least ? 1 : along < -least ? -1 : 0;
}

/// Fault current leaving each end of a line or two-winding transformer.
std::pair<QString, QString> fault_flow(const DrawContext& ctx, Ref ref, const Bus& from, const Bus& to) {
    for (const auto& b : ctx.fault->branch_contributions) {
        if (b.is_transformer != (ref.kind == Kind::Transformer2W) || b.branch_id != ref.id) continue;
        const auto ends = shortcircuit::branch_end_currents(*ctx.fault, b);
        const auto text = [&ctx](const std::optional<Seq012>& i, const Bus& bus) {
            return i ? current_text(ctx, *i, bus) : QObject::tr("open");
        };
        return {text(ends.from, from), text(ends.to, to)};
    }
    return {};
}

QColor difference_color(Difference what, const DiagramColors& colors) {
    return what == Difference::Added ? colors.added : what == Difference::Deleted ? colors.deleted : colors.changed;
}

} // namespace

void paint_difference(QPainter* p, QPointF at, Difference what, const DiagramColors& colors) {
    p->save();
    p->setRenderHint(QPainter::Antialiasing);
    p->setPen(QPen(colors.canvas, 1.5));
    p->setBrush(difference_color(what, colors));
    p->drawEllipse(at, 7.0, 7.0);
    p->setPen(QPen(colors.canvas, 2.0, Qt::SolidLine, Qt::FlatCap));
    if (what == Difference::Changed) {
        p->setPen(Qt::NoPen);
        p->setBrush(colors.canvas);
        p->drawEllipse(at, 2.2, 2.2);
    } else {
        p->drawLine(at - QPointF(4, 0), at + QPointF(4, 0));
        if (what == Difference::Added) p->drawLine(at - QPointF(0, 4), at + QPointF(0, 4));
    }
    p->restore();
}

QIcon difference_icon(Difference what, const DiagramColors& colors) {
    QPixmap picture(48, 48);
    picture.setDevicePixelRatio(3.0);
    picture.fill(Qt::transparent);
    QPainter p(&picture);
    paint_difference(&p, {8, 8}, what, colors);
    p.end();
    return QIcon(picture);
}

std::vector<DiagramPoint> branch_path(const DrawContext& ctx, Ref ref) {
    const NetworkModel& net = *ctx.network;
    const auto lane = ctx.lanes.find(ref);
    const auto make = [&](int from, int to, const BranchGraphic& g) {
        const Bus& a = net.bus_by_id(from);
        const Bus& b = net.bus_by_id(to);
        return diagram::route(diagram::bar_point(a, g.from_offset), a.bar_vertical, diagram::bar_point(b, g.to_offset),
                              b.bar_vertical, g.bends, lane == ctx.lanes.end() ? 0 : lane->second);
    };
    if (ref.kind == Kind::Line) {
        if (const auto* l = find_id(net.lines(), ref.id)) return make(l->bus_from, l->bus_to, l->graphic);
    } else if (ref.kind == Kind::Transformer2W) {
        if (const auto* x = find_id(net.transformers_2w(), ref.id)) return make(x->bus_primary, x->bus_secondary, x->graphic);
    }
    return {};
}

namespace {

/// Where the neutral of a transformer leaves its symbol, and which way its ground is.
std::optional<MarkPlace> neutral_of(const DrawContext& ctx, const study::StudyTerminal& at) {
    const NetworkModel& net = *ctx.network;
    const std::size_t i = index_of(at.end);
    if (const auto* x = at.branch.kind == Kind::Transformer3W ? find_id(net.transformers_3w(), at.branch.id) : nullptr) {
        const ThreeWindings windings = three_windings(net, *x);
        // To a side with nothing else on it.
        const auto free = [&](QPointF out) {
            for (const Real far : {0.5 * kNeutralLead, kNeutralLead + 3.0}) {
                const QPointF there = windings.at[i] + out * (kWinding + far);
                for (std::size_t k = 0; k < 3; ++k) {
                    const QPointF d = windings.at[k] - there;
                    if ((k != i && std::hypot(d.x(), d.y()) < kWinding + 7.0) || distance_to(windings.leads[k], there) < 10.0) return false;
                }
            }
            return true;
        };
        QPointF out(0, 1);
        for (const QPointF side : {QPointF(0, 1), QPointF(0, -1), QPointF(-1, 0), QPointF(1, 0)}) {
            if (!free(side)) continue;
            out = side;
            break;
        }
        return MarkPlace{windings.at[i] + out * kWinding, out};
    }
    const auto* x = at.branch.kind == Kind::Transformer2W ? find_id(net.transformers_2w(), at.branch.id) : nullptr;
    const auto path = x ? branch_path(ctx, at.branch) : std::vector<DiagramPoint>{};
    if (path.size() < 2) return std::nullopt;
    const Anchor mid = symbol_place(path, x->name, true);
    const QPointF out = is_vertical(mid.direction) ? QPointF(-1, 0) : QPointF(0, 1); // on the side that the name is not on
    // The windings of an autotransformer share one, so it comes from where they cross.
    if (x->conn_primary == WindingConnection::Auto && x->conn_secondary == WindingConnection::Auto) {
        return MarkPlace{mid.at + out * (kWinding * std::sqrt(1.0 - 0.25 * kApart * kApart)), out};
    }
    return MarkPlace{mid.at + mid.direction * ((i == 0 ? -0.5 : 0.5) * kApart * kWinding) + out * kWinding, out};
}

} // namespace

std::optional<MarkPlace> mark_place(const DrawContext& ctx, const study::StudyTerminal& at) {
    const NetworkModel& net = *ctx.network;
    const auto along = [](std::vector<DiagramPoint> path, bool from_start) -> std::optional<MarkPlace> {
        if (path.size() < 2) return std::nullopt;
        if (!from_start) std::reverse(path.begin(), path.end());
        const QPointF from = to_qt(path[0]), d = to_qt(path[1]) - from;
        const Real length = std::hypot(d.x(), d.y());
        if (length < 1.0) return MarkPlace{from, {}};
        return MarkPlace{from + d * (std::min(kMark, 0.5 * length) / length), d / length};
    };
    const std::size_t i = index_of(at.end);
    if (at.branch.kind == Kind::GroundingBank) {
        const auto* g = find_id(net.grounding_banks(), at.branch.id);
        if (!g) return std::nullopt;
        const Bus& bus = net.bus_by_id(g->bus_id);
        const QPointF out = bus.bar_vertical ? QPointF(g->graphic.side, 0) : QPointF(0, g->graphic.side);
        return MarkPlace{to_qt(diagram::bar_point(bus, g->graphic.offset)) + out * (kStem + 2.0 * kBankWinding + 0.5 * kBankLead), out};
    }
    if (at.branch.kind == Kind::Transformer3W && !is_neutral(at.end)) {
        const auto* x = find_id(net.transformers_3w(), at.branch.id);
        if (!x) return std::nullopt;
        const ThreeWindings windings = three_windings(net, *x);
        return windings.leads[i].size() < 2 ? std::nullopt : along(windings.leads[i], true);
    }
    if (is_neutral(at.end)) {
        const auto neutral = neutral_of(ctx, at);
        if (!neutral) return std::nullopt;
        return MarkPlace{neutral->at + neutral->out * (0.5 * kNeutralLead), neutral->out};
    }
    const auto path = branch_path(ctx, at.branch);
    if (path.size() < 2) return std::nullopt;
    return along(path, i == 0);
}

std::pair<bool, bool> open_ends(const DrawContext& ctx, Ref ref) {
    std::pair<bool, bool> open{false, false};
    if (ref.kind == Kind::Line) {
        const auto* l = find_id(ctx.network->lines(), ref.id);
        if (!l || !ctx.live(ref, l->in_service)) return {true, true};
        const auto all_open = [](const std::array<bool, 3>& closed) { return !closed[0] && !closed[1] && !closed[2]; };
        open = {all_open(l->breaker_from_closed), all_open(l->breaker_to_closed)};
        if (ctx.fault && ctx.fault->spec.target_line_id == ref.id) { // one breaker has opened for the fault
            open.first = open.first || ctx.fault->spec.location_kind == shortcircuit::FaultLocationKind::LineEndFrom;
            open.second = open.second || ctx.fault->spec.location_kind == shortcircuit::FaultLocationKind::LineEndTo;
        }
    } else if (ref.kind == Kind::Transformer2W) {
        const auto* x = find_id(ctx.network->transformers_2w(), ref.id);
        if (!x || !ctx.live(ref, x->in_service)) return {true, true};
        open = {!x->breaker_primary_closed, !x->breaker_secondary_closed};
    }
    return open;
}

EquipmentItem::EquipmentItem(Ref ref, const DrawContext& ctx) : ref_(ref), ctx_(ctx) {
    setFlag(ItemIsSelectable);
    setZValue(ref.kind == Kind::Bus ? 2.0 : 1.0);
    refresh();
}

void EquipmentItem::set_label(std::size_t slot, const QString& text, QPointF at, Align align, bool vertical) {
    auto*& label = labels_[slot];
    if (text.isEmpty()) {
        if (label) label->setVisible(false);
        return;
    }
    if (!label) {
        label = new QGraphicsSimpleTextItem(this);
        label->setAcceptedMouseButtons(Qt::NoButton);
        QFont font("Segoe UI");
        font.setPointSizeF(slot == 0 ? 7.5 : 7.0);
        label->setFont(font);
    }
    label->setVisible(true);
    label->setText(text);
    label->setBrush(slot == 0 ? ctx_.colors.text : (ctx_.fault ? ctx_.colors.fault : ctx_.colors.result));
    const QRectF box = label->boundingRect();
    const Real dx = align == Align::Left ? 0.0 : (align == Align::Center ? -0.5 * box.width() : -box.width());
    label->setRotation(vertical ? -90.0 : 0.0);
    label->setPos(vertical ? at + QPointF(0.0, -dx) : at + QPointF(dx, 0.0));
}

void EquipmentItem::refresh() {
    prepareGeometryChange();
    strokes_ = {};
    outlines_ = {};
    solids_ = {};
    windings_.clear();
    arrows_.clear();
    hit_ = {};
    width_ = 1.5;
    const NetworkModel& net = *ctx_.network;

    switch (ref_.kind) {
        case Kind::Bus: refresh_bus(net.bus_by_id(ref_.id)); break;
        case Kind::Line: {
            const auto* l = find_id(net.lines(), ref_.id);
            refresh_branch(l->name, l->bus_from, l->bus_to, live(l->in_service), nullptr);
            break;
        }
        case Kind::Transformer2W: {
            const auto* x = find_id(net.transformers_2w(), ref_.id);
            refresh_branch(x->name, x->bus_primary, x->bus_secondary, live(x->in_service), x);
            break;
        }
        case Kind::Transformer3W: refresh_transformer3(*find_id(net.transformers_3w(), ref_.id)); break;
        default: refresh_hanging(); break;
    }

    QPainterPathStroker stroker;
    stroker.setWidth(ref_.kind == Kind::Bus ? 14.0 : 9.0);
    stroker.setCapStyle(ref_.kind == Kind::Bus ? Qt::SquareCap : Qt::FlatCap);
    hit_ = stroker.createStroke(strokes_);
    hit_ = hit_.united(outlines_).united(solids_);
    for (const Winding& w : windings_) hit_ = hit_.united(stroker.createStroke(w.neutral));
    bounds_ = hit_.boundingRect().adjusted(-4, -4, 4, 4);
    const auto differs = ctx_.differences.equipment.find(ref_);
    difference_ = differs == ctx_.differences.equipment.end() ? std::nullopt : std::optional(differs->second);
    if (difference_) {
        const bool branch = ref_.kind == Kind::Line || ref_.kind == Kind::Transformer2W;
        badge_ = branch ? strokes_.pointAtPercent(0.3) : strokes_.united(outlines_).boundingRect().topRight() + QPointF(8, -4);
        bounds_ = bounds_.united(QRectF(badge_ - QPointF(9, 9), QSizeF(18, 18)));
    }
    setOpacity(in_service_ ? 1.0 : kDimmed);
    update();
}

void EquipmentItem::refresh_bus(const Bus& bus) {
    color_ = ctx_.colors.voltage_color(bus.base_kv);
    width_ = 5.0;
    in_service_ = true;
    const Real half = 0.5 * std::max(bus.bar_length, diagram::kMinBarLength);
    const QPointF a = to_qt(diagram::bar_point(bus, -half));
    strokes_.moveTo(a);
    strokes_.lineTo(to_qt(diagram::bar_point(bus, half)));

    const QString name = QString("%1 %2").arg(bus.id).arg(name_text(bus.name));
    const QString kv = QString("%1 kV").arg(bus.base_kv, 0, 'g', 6);
    QString solved;
    if (ctx_.results) {
        for (const auto& r : ctx_.results->bus_results) {
            if (r.bus_id == bus.id) {
                solved = QString("%1 pu  %2°").arg(r.v_mag_pu, 0, 'f', 4).arg(r.v_ang_deg, 0, 'f', 2);
                break;
            }
        }
    } else if (ctx_.fault) {
        for (const auto& r : ctx_.fault->bus_states) {
            if (r.bus_id != bus.id) continue;
            const Complex v = pick(r.v_012_pu, ctx_.quantity);
            solved = QString("%1 pu").arg(std::abs(v), 0, 'f', 3);
            if (std::abs(v) >= 0.0005) solved += QString(" ∠%1°").arg(angle_deg(v), 0, 'f', 0);
            break;
        }
    }
    if (bus.bar_vertical) {
        // Above the bar, clear of anything leaving its sides.
        set_label(0, name + "\n" + kv, a + QPointF(0, solved.isEmpty() ? -34 : -46), Align::Center);
        set_label(1, solved, a + QPointF(0, -19), Align::Center);
    } else {
        // Off the left end, clear of anything above or below.
        set_label(0, name + "\n" + kv, a + QPointF(-9, solved.isEmpty() ? -14 : -20), Align::Right);
        set_label(1, solved, a + QPointF(-9, 7), Align::Right);
    }
}

void EquipmentItem::refresh_branch(const std::string& name, int from, int to, bool in_service, const Transformer2W* transformer) {
    const NetworkModel& net = *ctx_.network;
    color_ = ctx_.colors.voltage_color(std::max(net.bus_by_id(from).base_kv, net.bus_by_id(to).base_kv));
    in_service_ = in_service;
    const auto path = branch_path(ctx_, ref_);
    const auto open = open_ends(ctx_, ref_);

    const Anchor mid = symbol_place(path, name, transformer != nullptr);
    Real clear = 3.0;
    if (!transformer) {
        strokes_ = polyline(connected_part(path, open));
    } else {
        const std::vector<QPointF> at{mid.at - mid.direction * (0.5 * kApart * kWinding), mid.at + mid.direction * (0.5 * kApart * kWinding)};
        const auto lead = [&](std::vector<DiagramPoint> way, QPointF winding, bool is_open) {
            return connected_part(up_to_circle(way, winding, kWinding).value_or(std::vector<DiagramPoint>{}), {is_open, false});
        };
        set_windings(at, {transformer->conn_primary, transformer->conn_secondary}, {from, to},
                     {lead(path, at[0], open.first), lead({path.rbegin(), path.rend()}, at[1], open.second)});
        clear += kWinding;
    }
    if (is_vertical(mid.direction)) {
        set_label(0, name_text(name), mid.at + QPointF(clear + 2.0, -7.0), Align::Left);
    } else {
        set_label(0, name_text(name), mid.at + QPointF(0.0, -clear - 13.0), Align::Center);
    }

    QString from_text, to_text;
    if (ctx_.results && in_service) {
        for (const auto& r : ctx_.results->branch_results) {
            if (r.branch_id == ref_.id && r.is_transformer == (transformer != nullptr)) {
                from_text = power_text(r.p_from_to_mw, r.q_from_to_mvar);
                to_text = power_text(r.p_to_from_mw, r.q_to_from_mvar);
                break;
            }
        }
    }
    if (ctx_.fault && in_service) std::tie(from_text, to_text) = fault_flow(ctx_, ref_, net.bus_by_id(from), net.bus_by_id(to));
    if (ctx_.fault && in_service) {
        for (const auto& b : ctx_.fault->branch_contributions) {
            if (b.is_transformer != (transformer != nullptr) || b.branch_id != ref_.id) continue;
            const auto ends = shortcircuit::branch_end_currents(*ctx_.fault, b);
            add_end_arrow(ends.from, from, path, true);
            add_end_arrow(ends.to, to, path, false);
            break;
        }
    }
    set_end_label(1, from_text, path, true);
    set_end_label(2, to_text, path, false);
}

void EquipmentItem::add_arrow(const Seq012& leaving, int bus, QPointF at, QPointF away) {
    const Real base = units::base_current_amps(ctx_.network->base_mva(), ctx_.network->bus_by_id(bus).base_kv);
    if (std::abs(pick(leaving, ctx_.quantity)) * base < 0.5) return; // written as 0 A
    if (const int way = toward_fault(*ctx_.fault, leaving, ctx_.quantity)) arrows_.push_back({at, away * way});
}

void EquipmentItem::add_end_arrow(const std::optional<Seq012>& leaving, int bus, std::vector<DiagramPoint> path, bool at_start) {
    if (!leaving) return;
    if (!at_start) std::reverse(path.begin(), path.end());
    const QPainterPath line = polyline(path);
    if (line.length() < 1.0) return;
    const Real share = line.percentAtLength(std::min(kArrow, 0.3 * line.length()));
    const Real angle = line.angleAtPercent(share) * std::numbers::pi / 180.0; // counterclockwise, while y points down
    add_arrow(*leaving, bus, line.pointAtPercent(share), {std::cos(angle), -std::sin(angle)});
}

/// Power or current leaving a bus, written along the run next to it.
void EquipmentItem::set_end_label(std::size_t slot, const QString& text, const std::vector<DiagramPoint>& path, bool at_start) {
    if (path.size() < 2) return;
    const QPointF at = to_qt(at_start ? path.front() : path.back());
    const QPointF d = to_qt(at_start ? path[1] : path[path.size() - 2]) - at;
    const Real up = ctx_.fault ? 15.5 : 13.0; // clear of the arrow
    if (is_vertical(d)) {
        set_label(slot, text, at + QPointF(-up, d.y() > 0 ? kEndText : -kEndText), d.y() > 0 ? Align::Right : Align::Left, true);
    } else {
        set_label(slot, text, at + QPointF(d.x() > 0 ? kEndText : -kEndText, -up), d.x() > 0 ? Align::Left : Align::Right);
    }
}

void EquipmentItem::set_windings(const std::vector<QPointF>& at, const std::vector<WindingConnection>& connections, const std::vector<int>& buses,
                                 const std::vector<std::vector<DiagramPoint>>& leads) {
    const auto symbols = windings_symbol(at, connections, kWinding);
    for (std::size_t i = 0; i < at.size(); ++i) {
        windings_.push_back({polyline(leads[i]), symbols[i].ring, symbols[i].connection, {}, false, ctx_.colors.voltage_color(ctx_.network->bus_by_id(buses[i]).base_kv)});
        strokes_.addPath(windings_.back().lead);
        outlines_.addPath(symbols[i].circle);
    }
    for (const End end : protection::ends_of(*ctx_.network, ref_)) {
        const auto neutral = is_neutral(end) ? neutral_of(ctx_, {ref_, end}) : std::nullopt;
        if (!neutral) continue;
        QPainterPath path;
        path.moveTo(neutral->at);
        path.lineTo(neutral->at + neutral->out * kNeutralLead);
        add_ground(path, neutral->at + neutral->out * kNeutralLead, neutral->out);
        windings_[index_of(end)].neutral = path;
        windings_[index_of(end)].relay_there = ctx_.relays.contains({ref_, end});
    }
}

void EquipmentItem::refresh_transformer3(const Transformer3W& x) {
    const NetworkModel& net = *ctx_.network;
    color_ = ctx_.colors.voltage_color(net.bus_by_id(x.bus_primary).base_kv);
    in_service_ = live(x.in_service);
    const shortcircuit::Transformer3WContribution* currents = nullptr;
    if (ctx_.fault) currents = find_id(ctx_.fault->transformer3_contributions, x.id);
    const powerflow::Transformer3WPowerFlowResult* flows = nullptr;
    if (ctx_.results) flows = find_id(ctx_.results->transformer3_results, x.id);
    const int buses[] = {x.bus_primary, x.bus_secondary, x.bus_tertiary};
    const bool closed[] = {x.breaker_primary_closed, x.breaker_secondary_closed, x.breaker_tertiary_closed};
    const ThreeWindings windings = three_windings(net, x);
    std::vector<std::vector<DiagramPoint>> leads;
    for (std::size_t i = 0; i < 3; ++i) {
        const Bus& b = net.bus_by_id(buses[i]);
        const auto& path = windings.leads[i];
        leads.push_back(connected_part(path, {!in_service_ || !closed[i], false}));
        QString text;
        if (currents) {
            text = current_text(ctx_, currents->i_012_pu[i], b);
            if (in_service_) add_end_arrow(currents->i_012_pu[i], b.id, path, true);
        }
        if (flows) text = power_text(flows->s_mva[i].real(), flows->s_mva[i].imag());
        set_end_label(i + 1, text, path, true);
    }
    const QPointF c = to_qt(x.graphic.center);
    set_windings({windings.at.begin(), windings.at.end()}, {x.conn_primary, x.conn_secondary, x.conn_tertiary}, {buses[0], buses[1], buses[2]}, leads);
    set_label(0, name_text(x.name), c + QPointF(22, -30), Align::Left);
}

void EquipmentItem::refresh_hanging() {
    const NetworkModel& net = *ctx_.network;
    const auto place = [&](const auto& e, const QString& rating, Real longer = 0.0) {
        const Bus& bus = net.bus_by_id(e.bus_id);
        color_ = ctx_.colors.voltage_color(bus.base_kv);
        in_service_ = live(e.in_service);
        const QPointF at = to_qt(diagram::bar_point(bus, e.graphic.offset));
        const QPointF out = bus.bar_vertical ? QPointF(e.graphic.side, 0) : QPointF(0, e.graphic.side);
        strokes_.moveTo(in_service_ ? at : at + out * 0.6 * kStem);
        strokes_.lineTo(at + out * kStem);

        const QString text = (e.name.empty() ? QString() : name_text(e.name) + "\n") + rating;
        const QPointF end = at + out * (kStem + 2.0 * kSymbol + 5.0 + longer);
        QString current; // what a source feeds into the fault
        if (ctx_.fault) {
            for (const auto& c : ctx_.fault->source_contributions) {
                if (c.id == ref_.id && c.is_inverter == (ref_.kind == Kind::Inverter) && (ref_.kind == Kind::Inverter || ref_.kind == Kind::Generator)) {
                    current = current_text(ctx_, c.i_012_pu, bus);
                    if (in_service_) add_arrow(c.i_012_pu, bus.id, at + out * 0.5 * kStem, -out); // into the bus
                }
            }
            const auto* bank = ref_.kind == Kind::GroundingBank ? find_id(ctx_.fault->bank_contributions, ref_.id) : nullptr;
            if (bank) { // like a source, it feeds the fault
                const Seq012 up{-bank->i_012_pu.v0, {}, {}};
                current = current_text(ctx_, up, bus);
                if (in_service_) add_arrow(up, bus.id, at + out * 0.5 * kStem, -out);
            }
        }
        if (bus.bar_vertical) {
            const Align align = e.graphic.side > 0 ? Align::Left : Align::Right;
            set_label(0, text, end + QPointF(0, -13), align);
            set_label(1, current, end + QPointF(0, 14), align);
        } else {
            set_label(0, text, end + QPointF(0, e.graphic.side > 0 ? 0 : -27), Align::Center);
            set_label(1, current, end + QPointF(0, e.graphic.side > 0 ? 27 : -40), Align::Center);
        }
        return std::pair{at + out * kStem, out};
    };
    const auto draw = [this](QPointF at, QPointF out, bool reactor = false) {
        const Symbol symbol = symbol_of(ref_.kind, at, out, reactor);
        strokes_.addPath(symbol.strokes);
        outlines_.addPath(symbol.outlines);
        solids_.addPath(symbol.solids);
    };
    const auto mw_mvar = [](Real p, Real q) { return QString("%1 MW, %2 Mvar").arg(p, 0, 'g', 5).arg(q, 0, 'g', 5); };

    if (const auto* g = ref_.kind == Kind::Generator ? find_id(net.generators(), ref_.id) : nullptr) {
        const auto [at, out] = place(*g, QString("%1 MW").arg(g->p_mw, 0, 'g', 5));
        draw(at, out);
    } else if (const auto* i = ref_.kind == Kind::Inverter ? find_id(net.ibrs(), ref_.id) : nullptr) {
        const auto [at, out] = place(*i, QString("%1 MW").arg(i->p_mw, 0, 'g', 5));
        draw(at, out);
    } else if (const auto* l = ref_.kind == Kind::Load ? find_id(net.loads(), ref_.id) : nullptr) {
        const auto [at, out] = place(*l, mw_mvar(l->p_mw, l->q_mvar));
        draw(at, out);
    } else if (const auto* s = ref_.kind == Kind::Shunt ? find_id(net.shunts(), ref_.id) : nullptr) {
        const auto [at, out] = place(*s, QString("%1 Mvar").arg(s->b_mvar, 0, 'g', 5));
        draw(at, out, s->b_mvar < 0.0);
    } else if (const auto* b = ref_.kind == Kind::GroundingBank ? find_id(net.grounding_banks(), ref_.id) : nullptr) {
        const auto [at, out] = place(*b, {}, 2.0 * (kBankWinding - kSymbol) + kBankLead + 6.0);
        draw(at, out);
    }
}

void EquipmentItem::paint_arrows(QPainter* p) const {
    p->setPen(Qt::NoPen);
    p->setBrush(ctx_.colors.fault);
    for (const Arrow& a : arrows_) {
        const QPointF across(-a.direction.y(), a.direction.x());
        p->drawPolygon(QPolygonF({a.at + a.direction * 4.5, a.at - a.direction * 4.5 + across * 3.0, a.at - a.direction * 4.5 - across * 3.0}));
    }
}

void EquipmentItem::paint(QPainter* p, const QStyleOptionGraphicsItem*, QWidget*) {
    p->setRenderHint(QPainter::Antialiasing);
    // From far away, how the windings are connected is too small to read and only in the way.
    const Real zoom = QStyleOptionGraphicsItem::levelOfDetailFromTransform(p->worldTransform());
    const Real detail = std::clamp((zoom - kHidden) / (kReadable - kHidden), 0.0, 1.0);
    const auto glow_windings = [&] {
        for (const Winding& w : windings_) {
            if (detail > 0.0 || w.relay_there) p->drawPath(w.neutral);
        }
    };
    const QColor color = in_service_ ? color_ : ctx_.colors.out_of_service;
    if (difference_) {
        QColor glow = difference_color(*difference_, ctx_.colors);
        glow.setAlpha(120);
        QPen halo(glow, width_ + 8.0);
        halo.setCapStyle(Qt::RoundCap);
        halo.setJoinStyle(Qt::RoundJoin);
        p->setPen(halo);
        p->setBrush(Qt::NoBrush);
        p->drawPath(strokes_);
        p->drawPath(outlines_);
        p->drawPath(solids_);
        glow_windings();
    }
    if (isSelected()) {
        QColor glow = ctx_.colors.accent;
        glow.setAlpha(110);
        QPen halo(glow, width_ + 6.0);
        halo.setCapStyle(Qt::RoundCap);
        halo.setJoinStyle(Qt::RoundJoin);
        p->setPen(halo);
        p->setBrush(Qt::NoBrush);
        p->drawPath(strokes_);
        p->drawPath(outlines_);
        p->drawPath(solids_);
        glow_windings();
    }
    QPen pen(color, width_);
    pen.setCapStyle(Qt::FlatCap);
    pen.setJoinStyle(Qt::MiterJoin);
    if (!in_service_) pen.setStyle(Qt::DashLine);

    p->setPen(Qt::NoPen);
    p->setBrush(color);
    p->drawPath(solids_);

    p->setPen(pen);
    p->setBrush(Qt::NoBrush);
    if (!windings_.empty()) {
        for (const Winding& w : windings_) {
            if (in_service_) pen.setColor(w.color);
            pen.setWidthF(width_);
            pen.setStyle(in_service_ ? Qt::SolidLine : Qt::DashLine);
            p->setPen(pen);
            p->drawPath(w.lead);
            pen.setStyle(Qt::SolidLine);
            p->setPen(pen);
            p->drawPath(w.symbol);
            const Real opacity = p->opacity();
            p->setOpacity(w.relay_there ? opacity : opacity * detail);
            p->drawPath(w.neutral);
            p->setOpacity(opacity * detail);
            pen.setWidthF(0.8 * width_);
            p->setPen(pen);
            p->drawPath(w.connection);
            p->setOpacity(opacity);
        }
        paint_arrows(p);
        if (difference_) paint_difference(p, badge_, *difference_, ctx_.colors);
        return;
    }
    if (outlines_.isEmpty()) {
        p->drawPath(strokes_);
        paint_arrows(p);
        if (difference_) paint_difference(p, badge_, *difference_, ctx_.colors);
        return;
    }
    // Keep the conductor out of the symbol, but draw the symbol's own inner strokes on top.
    p->save();
    QPainterPath outside;
    outside.addRect(bounds_.adjusted(-10, -10, 10, 10));
    QPainterPath symbol = outlines_;
    symbol.setFillRule(Qt::WindingFill);
    if (ref_.kind != Kind::Generator && ref_.kind != Kind::Inverter && ref_.kind != Kind::GroundingBank) {
        p->setClipPath(outside.subtracted(symbol.simplified()), Qt::IntersectClip);
    }
    p->drawPath(strokes_);
    p->restore();
    pen.setStyle(Qt::SolidLine);
    p->setPen(pen);
    p->setBrush(Qt::NoBrush);
    p->drawPath(outlines_);
    paint_arrows(p);
    if (difference_) paint_difference(p, badge_, *difference_, ctx_.colors);
}

RelayMark::RelayMark(study::StudyTerminal at, const DrawContext& ctx) : at_(at), ctx_(ctx) {
    setZValue(4.0); // above what it sits on
    setAcceptedMouseButtons(Qt::NoButton);
    refresh();
}

void RelayMark::refresh() {
    const auto place = mark_place(ctx_, at_);
    const auto there = protection::terminal_of(*ctx_.network, at_.branch, at_.end);
    setVisible(place.has_value());
    if (!place || !there) return;
    setPos(place->at);
    color_ = ctx_.colors.voltage_color(ctx_.network->bus_by_id(there->bus).base_kv);
    if (at_.branch.kind == Kind::Line || at_.branch.kind == Kind::Transformer2W) {
        const auto open = open_ends(ctx_, at_.branch);
        open_ = at_.end == End::First ? open.first : open.second;
    } else {
        open_ = !ctx_.live(at_.branch, protection::branch_in_service(*ctx_.network, at_.branch)) ||
                !edit::breaker_closed(*ctx_.network, at_.branch, at_.end).value_or(true);
    }
    update();
}

void RelayMark::set_look(Look look, bool in_service, bool chosen) {
    look_ = look;
    in_service_ = in_service;
    chosen_ = chosen;
    setCursor(look >= Look::Candidate ? Qt::PointingHandCursor : Qt::ArrowCursor);
    update();
}

void RelayMark::paint(QPainter* p, const QStyleOptionGraphicsItem*, QWidget*) {
    p->setRenderHint(QPainter::Antialiasing);
    const QColor accent = ctx_.colors.accent;
    const bool picking = look_ >= Look::Candidate;
    const auto differs = ctx_.differences.relays.find(at_);
    const bool marked = differs != ctx_.differences.relays.end() && !picking;
    if (marked) {
        QColor halo = difference_color(differs->second, ctx_.colors);
        halo.setAlphaF(0.5f);
        p->setPen(Qt::NoPen);
        p->setBrush(halo);
        p->drawEllipse(QPointF(0, 0), 10.0, 10.0);
    }
    if (picking || chosen_) {
        QColor halo = accent;
        halo.setAlphaF(look_ == Look::Picked ? 0.6f : picking ? 0.35f : 0.25f);
        p->setPen(Qt::NoPen);
        p->setBrush(halo);
        p->drawEllipse(QPointF(0, 0), 12.0, 12.0);
    }
    // Filled is what counts: in the study, or simply there when no study is open.
    // An open breaker is hollow as well.
    const bool hollow = look_ == Look::Candidate || !in_service_ || (open_ && !picking);
    const QColor color = look_ != Look::Plain ? accent : in_service_ ? color_ : ctx_.colors.out_of_service;
    const Real half = picking ? 5.5 : look_ == Look::InStudy ? 5.0 : 4.0;
    p->setPen(QPen(color, picking ? 2.0 : 1.5));
    p->setBrush(hollow ? ctx_.colors.canvas : color);
    p->drawRect(QRectF(-half, -half, 2.0 * half, 2.0 * half));
    if (marked) paint_difference(p, {10, -10}, differs->second, ctx_.colors);
}

} // namespace vail::app
