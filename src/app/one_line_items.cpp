#include "one_line_items.hpp"

#include <vale/edit/diagram.hpp>

#include <QFont>
#include <QFontMetricsF>
#include <QCursor>
#include <QPainter>
#include <QPainterPathStroker>
#include <QPen>

#include <algorithm>
#include <cmath>
#include <tuple>

namespace vale::app {

namespace {

constexpr Real kStem = 22.0;
constexpr Real kSymbol = 11.0; // radius
constexpr Real kWinding = 9.0; // radius
constexpr Real kFlowText = 66.0; // length of the flow text next to a bus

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

/// Where a symbol and the name have the most room.
struct Anchor {
    QPointF at;
    QPointF direction{1.0, 0.0};
};

/// Middle of the longest clear stretch, on a horizontal run if one has the needed room: text beside a
/// vertical run reaches into its surroundings. The ends of the path are kept for the flow text.
Anchor roomiest_run(const std::vector<DiagramPoint>& pts, Real needed) {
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
        best.at = a + best.direction * (room > 0.0 ? before + 0.5 * room : 0.5 * length);
    }
    return best;
}

bool is_vertical(QPointF direction) { return std::abs(direction.y()) > std::abs(direction.x()); }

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

void add_ground(QPainterPath& path, QPointF at, QPointF out) {
    const QPointF across(-out.y(), out.x());
    for (int i = 0; i < 3; ++i) {
        const QPointF c = at + out * (3.0 * i);
        const Real half = 7.0 - 2.5 * i;
        path.moveTo(c - across * half);
        path.lineTo(c + across * half);
    }
}

} // namespace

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
    hit_ = {};
    width_ = 1.5;
    const NetworkModel& net = *ctx_.network;

    switch (ref_.kind) {
        case Kind::Bus: refresh_bus(net.bus_by_id(ref_.id)); break;
        case Kind::Line: {
            const auto* l = find_id(net.lines(), ref_.id);
            refresh_branch(l->name, l->bus_from, l->bus_to, live(l->in_service), false);
            break;
        }
        case Kind::Transformer2W: {
            const auto* x = find_id(net.transformers_2w(), ref_.id);
            refresh_branch(x->name, x->bus_primary, x->bus_secondary, live(x->in_service), true);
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
    bounds_ = hit_.boundingRect().adjusted(-4, -4, 4, 4);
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

void EquipmentItem::refresh_branch(const std::string& name, int from, int to, bool in_service, bool transformer) {
    const NetworkModel& net = *ctx_.network;
    color_ = ctx_.colors.voltage_color(std::max(net.bus_by_id(from).base_kv, net.bus_by_id(to).base_kv));
    in_service_ = in_service;
    const auto path = branch_path(ctx_, ref_);
    strokes_ = polyline(path);


    const Anchor mid = roomiest_run(path, std::max(5.5 * static_cast<Real>(name.size()), transformer ? 4.0 * kWinding : 0.0));
    Real clear = 3.0;
    if (transformer) {
        for (const Real side : {-1.0, 1.0}) {
            QPainterPath circle;
            circle.addEllipse(mid.at + mid.direction * (side * 0.65 * kWinding), kWinding, kWinding);
            outlines_.addPath(circle);
        }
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
            if (r.branch_id == ref_.id && r.is_transformer == transformer) {
                from_text = power_text(r.p_from_to_mw, r.q_from_to_mvar);
                to_text = power_text(r.p_to_from_mw, r.q_to_from_mvar);
                break;
            }
        }
    }
    if (ctx_.fault && in_service) std::tie(from_text, to_text) = fault_flow(ctx_, ref_, net.bus_by_id(from), net.bus_by_id(to));
    set_end_label(1, from_text, path, true);
    set_end_label(2, to_text, path, false);
}

/// Power or current leaving a bus, written along the run next to it.
void EquipmentItem::set_end_label(std::size_t slot, const QString& text, const std::vector<DiagramPoint>& path, bool at_start) {
    if (path.size() < 2) return;
    const QPointF at = to_qt(at_start ? path.front() : path.back());
    const QPointF d = to_qt(at_start ? path[1] : path[path.size() - 2]) - at;
    if (is_vertical(d)) {
        set_label(slot, text, at + QPointF(-13.0, d.y() > 0 ? 6.0 : -6.0), d.y() > 0 ? Align::Right : Align::Left, true);
    } else {
        set_label(slot, text, at + QPointF(d.x() > 0 ? 6.0 : -6.0, -13.0), d.x() > 0 ? Align::Left : Align::Right);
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
    for (std::size_t i = 0; i < 3; ++i) {
        const Bus& b = net.bus_by_id(buses[i]);
        const auto path = diagram::route(diagram::bar_point(b, x.graphic.offsets[i]), b.bar_vertical, x.graphic.center,
                                         !b.bar_vertical, {});
        strokes_.addPath(polyline(path));
        QString text;
        if (currents) text = current_text(ctx_, currents->i_012_pu[i], b);
        if (flows) text = power_text(flows->s_mva[i].real(), flows->s_mva[i].imag());
        set_end_label(i + 1, text, path, true);
    }
    const QPointF c = to_qt(x.graphic.center);
    for (const QPointF d : {QPointF(-6, -4), QPointF(6, -4), QPointF(0, 6)}) {
        QPainterPath circle;
        circle.addEllipse(c + d, kWinding, kWinding);
        outlines_.addPath(circle);
    }
    set_label(0, name_text(x.name), c + QPointF(18, -24), Align::Left);
}

void EquipmentItem::refresh_hanging() {
    const NetworkModel& net = *ctx_.network;
    const auto place = [&](const auto& e, const QString& rating) {
        const Bus& bus = net.bus_by_id(e.bus_id);
        color_ = ctx_.colors.voltage_color(bus.base_kv);
        in_service_ = live(e.in_service);
        const QPointF at = to_qt(diagram::bar_point(bus, e.graphic.offset));
        const QPointF out = bus.bar_vertical ? QPointF(e.graphic.side, 0) : QPointF(0, e.graphic.side);
        strokes_.moveTo(at);
        strokes_.lineTo(at + out * kStem);

        const QString text = (e.name.empty() ? QString() : name_text(e.name) + "\n") + rating;
        const QPointF end = at + out * (kStem + 2.0 * kSymbol + 5.0);
        QString current; // what a source feeds into the fault
        if (ctx_.fault) {
            for (const auto& c : ctx_.fault->source_contributions) {
                if (c.id == ref_.id && c.is_inverter == (ref_.kind == Kind::Inverter) && (ref_.kind == Kind::Inverter || ref_.kind == Kind::Generator)) {
                    current = current_text(ctx_, c.i_012_pu, bus);
                }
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
    const auto mw_mvar = [](Real p, Real q) { return QString("%1 MW, %2 Mvar").arg(p, 0, 'g', 5).arg(q, 0, 'g', 5); };

    if (const auto* g = ref_.kind == Kind::Generator ? find_id(net.generators(), ref_.id) : nullptr) {
        const auto [at, out] = place(*g, QString("%1 MW").arg(g->p_mw, 0, 'g', 5));
        const QPointF c = at + out * kSymbol;
        outlines_.addEllipse(c, kSymbol, kSymbol);
        // One cycle of a sine wave marks a rotating machine.
        strokes_.moveTo(c + QPointF(-6, 0));
        strokes_.cubicTo(c + QPointF(-4, -8), c + QPointF(-2, -8), c);
        strokes_.cubicTo(c + QPointF(2, 8), c + QPointF(4, 8), c + QPointF(6, 0));
    } else if (const auto* i = ref_.kind == Kind::Inverter ? find_id(net.ibrs(), ref_.id) : nullptr) {
        const auto [at, out] = place(*i, QString("%1 MW").arg(i->p_mw, 0, 'g', 5));
        const QPointF c = at + out * kSymbol;
        outlines_.addRect(QRectF(c - QPointF(kSymbol, kSymbol), QSizeF(2 * kSymbol, 2 * kSymbol)));
        strokes_.moveTo(c + QPointF(-kSymbol, kSymbol));
        strokes_.lineTo(c + QPointF(kSymbol, -kSymbol));
        for (const Real y : {-6.0, -3.5}) { // DC side
            strokes_.moveTo(c + QPointF(-8, y));
            strokes_.lineTo(c + QPointF(-2, y));
        }
        strokes_.moveTo(c + QPointF(1, 6)); // AC side
        strokes_.cubicTo(c + QPointF(3, 2), c + QPointF(6, 10), c + QPointF(8, 5));
    } else if (const auto* l = ref_.kind == Kind::Load ? find_id(net.loads(), ref_.id) : nullptr) {
        const auto [at, out] = place(*l, mw_mvar(l->p_mw, l->q_mvar));
        const QPointF across(-out.y(), out.x());
        solids_.moveTo(at + out * 14.0);
        solids_.lineTo(at + across * 7.0);
        solids_.lineTo(at - across * 7.0);
        solids_.closeSubpath();
    } else if (const auto* s = ref_.kind == Kind::Shunt ? find_id(net.shunts(), ref_.id) : nullptr) {
        const auto [at, out] = place(*s, QString("%1 Mvar").arg(s->b_mvar, 0, 'g', 5));
        const QPointF across(-out.y(), out.x());
        if (s->b_mvar >= 0.0) {
            for (const Real d : {0.0, 5.0}) {
                strokes_.moveTo(at + out * d - across * 8.0);
                strokes_.lineTo(at + out * d + across * 8.0);
            }
            strokes_.moveTo(at + out * 5.0);
        } else {
            strokes_.moveTo(at);
            for (int k = 0; k < 3; ++k) {
                strokes_.quadTo(at + out * (4.0 * k + 2.0) + across * 8.0, at + out * (4.0 * (k + 1)));
            }
        }
        strokes_.lineTo(at + out * 14.0);
        add_ground(strokes_, at + out * 14.0, out);
    }
}

void EquipmentItem::paint(QPainter* p, const QStyleOptionGraphicsItem*, QWidget*) {
    p->setRenderHint(QPainter::Antialiasing);
    const QColor color = in_service_ ? color_ : ctx_.colors.out_of_service;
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
    if (outlines_.isEmpty()) {
        p->drawPath(strokes_);
        return;
    }
    // Keep the conductor out of the symbol, but draw the symbol's own inner strokes on top.
    p->save();
    QPainterPath outside;
    outside.addRect(bounds_.adjusted(-10, -10, 10, 10));
    QPainterPath symbol = outlines_;
    symbol.setFillRule(Qt::WindingFill);
    if (ref_.kind != Kind::Generator && ref_.kind != Kind::Inverter) {
        p->setClipPath(outside.subtracted(symbol.simplified()), Qt::IntersectClip);
    }
    p->drawPath(strokes_);
    p->restore();
    pen.setStyle(Qt::SolidLine);
    p->setPen(pen);
    p->setBrush(Qt::NoBrush);
    p->drawPath(outlines_);
}

RelayMark::RelayMark(study::StudyTerminal at, const DrawContext& ctx) : at_(at), ctx_(ctx) {
    setZValue(4.0); // above what it sits on
    setAcceptedMouseButtons(Qt::NoButton);
    refresh();
}

void RelayMark::refresh() {
    const auto path = branch_path(ctx_, at_.branch);
    if (path.size() < 2) return;
    const QPointF from = to_qt(at_.at_from ? path.front() : path.back());
    const QPointF d = to_qt(at_.at_from ? path[1] : path[path.size() - 2]) - from;
    const Real length = std::hypot(d.x(), d.y());
    setPos(length < 1.0 ? from : from + d * (std::min(12.0, 0.5 * length) / length));
    if (const auto* l = at_.branch.kind == Kind::Line ? find_id(ctx_.network->lines(), at_.branch.id) : nullptr) {
        color_ = ctx_.colors.voltage_color(ctx_.network->bus_by_id(at_.at_from ? l->bus_from : l->bus_to).base_kv);
    } else if (const auto* x = find_id(ctx_.network->transformers_2w(), at_.branch.id)) {
        color_ = ctx_.colors.voltage_color(ctx_.network->bus_by_id(at_.at_from ? x->bus_primary : x->bus_secondary).base_kv);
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
    if (picking || chosen_) {
        QColor halo = accent;
        halo.setAlphaF(look_ == Look::Picked ? 0.6f : picking ? 0.35f : 0.25f);
        p->setPen(Qt::NoPen);
        p->setBrush(halo);
        p->drawEllipse(QPointF(0, 0), 12.0, 12.0);
    }
    // Filled is what counts: in the study, or simply there when no study is open.
    const bool hollow = look_ == Look::Candidate || !in_service_;
    const QColor color = look_ != Look::Plain ? accent : in_service_ ? color_ : ctx_.colors.out_of_service;
    const Real half = picking ? 5.5 : look_ == Look::InStudy ? 5.0 : 4.0;
    p->setPen(QPen(color, picking ? 2.0 : 1.5));
    p->setBrush(hollow ? ctx_.colors.canvas : color);
    p->drawRect(QRectF(-half, -half, 2.0 * half, 2.0 * half));
}

} // namespace vale::app
