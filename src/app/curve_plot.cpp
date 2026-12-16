#include "curve_plot.hpp"

#include <QKeyEvent>
#include <QLocale>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>
#include <limits>

namespace vale::app {

namespace {

constexpr qreal kReachPx = 7.0; // how close the pointer must be to grab something
constexpr qreal kGripPx = 6.0;  // half the width of a grip

QString amps_text(Real amps) { return QLocale::c().toString(amps, 'f', amps < 100.0 ? 1 : 0) + " A"; }
QString time_text(Real s) { return QString::number(s, 'f', s < 10.0 ? 3 : 1) + " s"; }

QString tick_text(Real v) {
    if (v >= 0.999e6) return QString::number(v / 1e6, 'g', 4) + "M";
    if (v >= 0.999e4) return QString::number(v / 1e3, 'g', 4) + "k";
    if (v >= 999.0) return QLocale::c().toString(v, 'f', 0);
    return QString::number(v, 'g', 4);
}

Real rounded(Real v, Real step) { return std::round(v / step) * step; }

qreal distance_to_segment(QPointF p, QPointF a, QPointF b) {
    const QPointF d = b - a;
    const qreal length2 = QPointF::dotProduct(d, d);
    const qreal t = length2 > 0.0 ? std::clamp(QPointF::dotProduct(p - a, d) / length2, 0.0, 1.0) : 0.0;
    const QPointF off = p - (a + d * t);
    return std::hypot(off.x(), off.y());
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

} // namespace

std::optional<Real> Curve::fault_sec() const {
    if (!amps || looks_away || ct_ratio <= 0.0) return std::nullopt;
    return protection::operate_time_sec(element, *amps / ct_ratio);
}

QPen curve_pen(const PlotColors& colors, int slot, qreal width) {
    const auto n = static_cast<int>(colors.series.size());
    QPen pen(colors.series[static_cast<std::size_t>(slot % n)], width);
    if (slot / n == 1) pen.setDashPattern({5.0, 2.5});
    if (slot / n >= 2) pen.setDashPattern({1.5, 2.0});
    pen.setJoinStyle(Qt::RoundJoin);
    pen.setCapStyle(Qt::FlatCap);
    return pen;
}

QPen damage_pen(const PlotColors& colors, qreal width, bool shifted) {
    QPen pen(colors.text, width);
    if (shifted) pen.setDashPattern({4.0, 3.0});
    pen.setJoinStyle(Qt::MiterJoin);
    pen.setCapStyle(Qt::FlatCap);
    return pen;
}

CurvePlot::CurvePlot(QWidget* parent) : QWidget(parent) {
    setMouseTracking(true);
    setFocusPolicy(Qt::StrongFocus);
    connect(&ThemeManager::instance(), &ThemeManager::changed, this, qOverload<>(&QWidget::update));
}

void CurvePlot::set_curves(std::vector<Curve> curves, std::vector<DamageLine> damage, Real kv) {
    cancel_drag();
    const bool was_empty = (curves_.empty() && damage_.empty()) || kv != kv_;
    curves_ = std::move(curves);
    damage_ = std::move(damage);
    kv_ = kv;
    if (was_empty) fit();
    update();
}

void CurvePlot::select(const std::optional<RelayRef>& ref) {
    selected_ = ref;
    update();
}

int CurvePlot::selected_curve() const {
    for (std::size_t i = 0; i < curves_.size(); ++i) {
        if (selected_ && curves_[i].ref == *selected_) return static_cast<int>(i);
    }
    return -1;
}

void CurvePlot::show_cursors(bool on) {
    cursors_on_ = on;
    if (on) {
        // Start on the two fastest relays in this fault, where there are two.
        std::vector<Real> times;
        for (const Curve& c : curves_) {
            if (const auto t = c.fault_sec()) times.push_back(*t);
        }
        std::sort(times.begin(), times.end());
        if (times.size() > 1) cursors_ = {times[0], times[1]};
        for (Real& t : cursors_) t = std::clamp(t, std::pow(10.0, view_.y0), std::pow(10.0, view_.y1));
    }
    update();
}

void CurvePlot::fit() {
    Real low = std::numeric_limits<Real>::max();
    Real high = 0.0;
    for (const Curve& c : curves_) {
        const Real to_chart = c.ct_ratio * c.scale;
        const auto use = [&](Real amps) {
            if (amps <= 0.0) return;
            low = std::min(low, amps);
            high = std::max(high, amps);
        };
        if (c.element.pickup_sec_amps > 0.0) {
            use(c.element.pickup_sec_amps * to_chart);
            high = std::max(high, 15.0 * c.element.pickup_sec_amps * to_chart);
        }
        if (c.element.inst_enabled) use(c.element.inst_pickup_sec_amps * to_chart);
        if (c.amps && *c.amps > 1.0) use(*c.amps * c.scale);
    }
    for (const DamageLine& d : damage_) {
        low = std::min(low, d.points.front().amps * (d.ground_shift > 0.0 ? d.ground_shift : 1.0));
        // A conductor's curve goes on to currents no system has. One second is far enough.
        const auto end = std::find_if(d.points.begin(), d.points.end(), [](const auto& pt) { return pt.seconds < 1.0; });
        high = std::max(high, end == d.points.end() ? d.points.back().amps : end->amps * std::sqrt(end->seconds));
        if (d.amps) high = std::max(high, *d.amps);
    }
    view_ = {};
    if (high > 0.0) {
        view_.x0 = std::floor(std::log10(0.7 * low));
        view_.x1 = std::max(std::ceil(10.0 * std::log10(1.3 * high)) / 10.0, view_.x0 + 2.0);
    }
    update();
}

// --- Geometry ---------------------------------------------------------------

QRectF CurvePlot::area(const QRectF& whole) const { return whole.adjusted(56.0, 14.0, -16.0, -46.0); }

QPointF CurvePlot::place(const QRectF& a, Real amps, Real seconds) const {
    const Real x = (std::log10(std::max(amps, 1e-9)) - view_.x0) / (view_.x1 - view_.x0);
    const Real y = (std::log10(std::max(seconds, 1e-9)) - view_.y0) / (view_.y1 - view_.y0);
    return {a.left() + x * a.width(), a.bottom() - y * a.height()};
}

QPointF CurvePlot::to_screen(Real amps, Real seconds) const { return place(area(rect()), amps, seconds); }

protection::CurvePoint CurvePlot::from_screen(QPointF at) const {
    const QRectF a = area(rect());
    return {std::pow(10.0, view_.x0 + (at.x() - a.left()) / a.width() * (view_.x1 - view_.x0)),
            std::pow(10.0, view_.y0 + (a.bottom() - at.y()) / a.height() * (view_.y1 - view_.y0))};
}

QPointF CurvePlot::pickup_grip(const Curve& c) const {
    return {to_screen(c.element.pickup_sec_amps * c.ct_ratio * c.scale, 1.0).x(), area(rect()).bottom()};
}

QPointF CurvePlot::inst_grip(const Curve& c) const {
    return {to_screen(c.element.inst_pickup_sec_amps * c.ct_ratio * c.scale, 1.0).x(), area(rect()).bottom()};
}

CurvePlot::Hit CurvePlot::hit(QPointF at) const {
    const QRectF a = area(rect());
    if (const int s = selected_curve(); s >= 0) {
        const Curve& c = curves_[static_cast<std::size_t>(s)];
        const auto near_grip = [&at](QPointF g) { return std::abs(at.x() - g.x()) <= kReachPx && at.y() >= g.y() - 14.0 && at.y() <= g.y() + 10.0; };
        if (c.element.inst_enabled && c.element.inst_pickup_sec_amps > 0.0 && near_grip(inst_grip(c))) return {Grip::InstPickup, s};
        if (c.element.pickup_sec_amps > 0.0 && near_grip(pickup_grip(c))) return {Grip::Pickup, s};
    }
    if (!a.contains(at)) return {};
    if (cursors_on_) {
        for (int i = 0; i < 2; ++i) {
            const qreal y = to_screen(1.0, cursors_[static_cast<std::size_t>(i)]).y();
            if (at.x() > a.right() - 90.0 && std::abs(at.y() - y) <= kReachPx) return {i == 0 ? Grip::Cursor0 : Grip::Cursor1, -1};
        }
    }
    Hit best{Grip::Pan, -1};
    qreal nearest = kReachPx;
    for (std::size_t i = 0; i < curves_.size(); ++i) {
        const Curve& c = curves_[i];
        const auto points = protection::curve_points(c.element, c.ct_ratio, std::pow(10.0, view_.x1) / c.scale);
        for (std::size_t k = 1; k < points.size(); ++k) {
            const QPointF p0 = to_screen(points[k - 1].amps * c.scale, points[k - 1].seconds);
            const QPointF p1 = to_screen(points[k].amps * c.scale, points[k].seconds);
            // The selected curve wins where curves cross.
            const qreal d = distance_to_segment(at, p0, p1) - (selected_ && c.ref == *selected_ ? 2.0 : 0.0);
            if (d >= nearest) continue;
            nearest = d;
            const Real sec = from_screen(at).amps / c.scale / c.ct_ratio;
            const bool inst = c.element.inst_enabled && c.element.inst_pickup_sec_amps > 0.0 && sec >= c.element.inst_pickup_sec_amps &&
                              points[k].seconds == c.element.inst_delay_sec;
            best = {inst ? Grip::InstDelay : Grip::Dial, static_cast<int>(i)};
        }
    }
    return best;
}

// --- Mouse and keys ---------------------------------------------------------

void CurvePlot::mousePressEvent(QMouseEvent* event) {
    if (event->button() != Qt::LeftButton && event->button() != Qt::MiddleButton) return;
    cancel_drag();
    press_ = event->position();
    press_view_ = view_;
    moved_ = false;
    drag_ = event->button() == Qt::MiddleButton ? Hit{Grip::Pan, -1} : hit(press_);
    if (drag_.curve < 0) return;
    const Curve& c = curves_[static_cast<std::size_t>(drag_.curve)];
    before_ = c.element;
    // Follow the curve from where it is, not from the pointer, so that it does not jump.
    const auto t = protection::operate_time_sec(c.element, from_screen(press_).amps / c.scale / c.ct_ratio);
    grabbed_sec_ = t.value_or(from_screen(press_).seconds);
    if (!selected_ || *selected_ != c.ref) {
        const RelayRef ref = c.ref; // the receiver may replace the curves
        const Hit was = drag_;
        selected_ = ref;
        emit chosen(ref);
        // Selecting is all a first click does. Dragging needs a curve that was already selected.
        if (was.grip == Grip::Dial || was.grip == Grip::InstDelay) drag_ = {Grip::Pan, -1};
    }
    update();
}

void CurvePlot::mouseMoveEvent(QMouseEvent* event) {
    pointer_ = event->position();
    if (drag_.grip != Grip::None && (event->buttons() & (Qt::LeftButton | Qt::MiddleButton))) {
        if (!moved_ && (event->position() - press_).manhattanLength() < 4.0) return;
        moved_ = true;
        drag_to(event->position());
    } else {
        const Hit h = hit(event->position());
        const bool ready = h.curve >= 0 && selected_ && curves_[static_cast<std::size_t>(h.curve)].ref == *selected_;
        switch (h.grip) {
            case Grip::Pickup:
            case Grip::InstPickup: setCursor(Qt::SizeHorCursor); break;
            case Grip::Cursor0:
            case Grip::Cursor1: setCursor(Qt::SizeVerCursor); break;
            case Grip::Dial:
            case Grip::InstDelay: setCursor(ready ? Qt::SizeVerCursor : Qt::PointingHandCursor); break;
            default: setCursor(Qt::CrossCursor); break;
        }
    }
    update();
}

void CurvePlot::drag_to(QPointF at) {
    if (drag_.grip == Grip::Pan) {
        const QRectF a = area(rect());
        const Real dx = (at.x() - press_.x()) / a.width() * (view_.x1 - view_.x0);
        const Real dy = (at.y() - press_.y()) / a.height() * (view_.y1 - view_.y0);
        view_ = {press_view_.x0 - dx, press_view_.x1 - dx, press_view_.y0 + dy, press_view_.y1 + dy};
        return;
    }
    const auto there = from_screen(at);
    const auto start = from_screen(press_);
    if (drag_.grip == Grip::Cursor0 || drag_.grip == Grip::Cursor1) {
        const QRectF a = area(rect());
        cursors_[drag_.grip == Grip::Cursor0 ? 0 : 1] = from_screen({at.x(), std::clamp(at.y(), a.top(), a.bottom())}).seconds;
        return;
    }
    Curve& c = curves_[static_cast<std::size_t>(drag_.curve)];
    switch (drag_.grip) {
        case Grip::Pickup: {
            const Real amps = std::max(rounded(before_.pickup_sec_amps * there.amps / start.amps, 0.01), 0.01);
            c.element.pickup_sec_amps = amps;
            changing_ = tr("Pickup %1 A secondary, %2 primary").arg(amps, 0, 'f', 2).arg(amps_text(amps * c.ct_ratio));
            break;
        }
        case Grip::InstPickup: {
            const Real amps = std::max(rounded(before_.inst_pickup_sec_amps * there.amps / start.amps, 0.1), 0.1);
            c.element.inst_pickup_sec_amps = amps;
            changing_ = tr("Instantaneous pickup %1 A secondary, %2 primary").arg(amps, 0, 'f', 1).arg(amps_text(amps * c.ct_ratio));
            break;
        }
        case Grip::InstDelay: {
            c.element.inst_delay_sec = std::max(rounded(before_.inst_delay_sec * there.seconds / start.seconds, 0.001), 0.001);
            changing_ = tr("Instantaneous delay %1").arg(time_text(c.element.inst_delay_sec));
            break;
        }
        case Grip::Dial: {
            const Real multiple = start.amps / c.scale / c.ct_ratio / before_.pickup_sec_amps;
            // On the steep part next to pickup, hold on to the curve a little further out.
            const auto dial = protection::dial_for_time(before_, std::max(multiple, 1.01), grabbed_sec_ * there.seconds / start.seconds);
            if (dial) {
                c.element.time_dial = std::max(rounded(*dial, 0.01), 0.01);
                changing_ = c.element.curve == protection::TCCCurveType::DefiniteTime ? tr("Delay %1 s").arg(c.element.time_dial, 0, 'f', 2)
                                                                                     : tr("Time dial %1").arg(c.element.time_dial, 0, 'f', 2);
            } else if (before_.curve == protection::TCCCurveType::CustomTabular) {
                changing_ = tr("A table of points has no time dial");
            }
            break;
        }
        default: break;
    }
}

void CurvePlot::mouseReleaseEvent(QMouseEvent*) {
    const Hit done = drag_;
    const QString what = changing_;
    drag_ = {};
    changing_.clear();
    update();
    if (!moved_ || done.curve < 0) return;
    const Curve& c = curves_[static_cast<std::size_t>(done.curve)];
    const auto& e = c.element;
    if (e.pickup_sec_amps == before_.pickup_sec_amps && e.time_dial == before_.time_dial &&
        e.inst_pickup_sec_amps == before_.inst_pickup_sec_amps && e.inst_delay_sec == before_.inst_delay_sec) return;
    const RelayRef ref = c.ref;
    const auto element = e;
    emit edited(ref, element,
                done.grip == Grip::Pickup ? tr("Change Pickup")
                : done.grip == Grip::Dial ? tr("Change Time Dial")
                                          : tr("Change Instantaneous Setting"));
}

void CurvePlot::cancel_drag() {
    if (drag_.curve >= 0 && moved_) curves_[static_cast<std::size_t>(drag_.curve)].element = before_;
    if (drag_.grip == Grip::Pan && moved_) view_ = press_view_;
    drag_ = {};
    moved_ = false;
    changing_.clear();
    update();
}

void CurvePlot::keyPressEvent(QKeyEvent* event) {
    if (event->key() == Qt::Key_Escape && drag_.grip != Grip::None) cancel_drag();
    else QWidget::keyPressEvent(event);
}

void CurvePlot::mouseDoubleClickEvent(QMouseEvent* event) {
    if (event->button() == Qt::LeftButton && hit(event->position()).grip == Grip::Pan) fit();
}

void CurvePlot::leaveEvent(QEvent*) {
    pointer_.reset();
    update();
}

void CurvePlot::wheelEvent(QWheelEvent* event) {
    const QRectF a = area(rect());
    const Real factor = std::pow(0.85, event->angleDelta().y() / 120.0);
    const Real fx = std::clamp((event->position().x() - a.left()) / a.width(), 0.0, 1.0);
    const Real fy = std::clamp((a.bottom() - event->position().y()) / a.height(), 0.0, 1.0);
    const auto zoom = [factor](Real& low, Real& high, Real at) {
        const Real span = std::clamp((high - low) * factor, 0.3, 10.0);
        const Real fixed = low + at * (high - low);
        low = fixed - at * span;
        high = low + span;
    };
    zoom(view_.x0, view_.x1, fx);
    zoom(view_.y0, view_.y1, fy);
    press_view_ = view_;
    press_ = event->position();
    event->accept();
    update();
}

// --- Drawing ----------------------------------------------------------------

void CurvePlot::paintEvent(QPaintEvent*) {
    QPainter p(this);
    draw(p, rect(), ThemeManager::instance().current().plot, true);
}

void CurvePlot::print(QPainter& p, const QRectF& area) const { draw(p, area, PlotColors::print(), false); }

void CurvePlot::draw_grid(QPainter& p, const QRectF& a, const PlotColors& colors) const {
    const QFontMetricsF m(p.font());
    const auto lines = [&](bool across, Real from, Real to, qreal length) {
        const qreal decade = length / (to - from);
        for (int d = static_cast<int>(std::floor(from)); d <= static_cast<int>(std::ceil(to)); ++d) {
            for (int k = 1; k < 10; ++k) {
                const Real v = k * std::pow(10.0, d);
                const Real at = std::log10(v);
                if (at < from - 1e-9 || at > to + 1e-9 || (k > 1 && decade < 45.0)) continue;
                const QPointF s = across ? place(a, 1.0, v) : place(a, v, 1.0);
                p.setPen(QPen(k == 1 ? colors.grid : colors.grid_minor, 1.0));
                if (across) p.drawLine(QPointF(a.left(), s.y()), QPointF(a.right(), s.y()));
                else p.drawLine(QPointF(s.x(), a.top()), QPointF(s.x(), a.bottom()));
                if (k != 1 && !((k == 2 || k == 5) && decade > 130.0)) continue;
                const QString text = tick_text(v);
                p.setPen(colors.muted);
                if (across) {
                    p.drawText(QPointF(a.left() - 8.0 - m.horizontalAdvance(text), s.y() + 0.35 * m.ascent()), text);
                } else {
                    p.drawText(QPointF(s.x() - 0.5 * m.horizontalAdvance(text), a.bottom() + 6.0 + m.ascent()), text);
                }
            }
        }
    };
    lines(false, view_.x0, view_.x1, a.width());
    lines(true, view_.y0, view_.y1, a.height());
    p.setPen(QPen(colors.axis, 1.0));
    p.setBrush(Qt::NoBrush);
    p.drawRect(a);

    p.setPen(colors.muted);
    const QString x = kv_ > 0.0 ? tr("Primary amps at %1 kV").arg(kv_, 0, 'g', 6) : tr("Primary amps");
    p.drawText(QPointF(a.center().x() - 0.5 * m.horizontalAdvance(x), a.bottom() + 24.0 + m.ascent()), x);
    const QString y = tr("Seconds");
    p.save();
    p.translate(a.left() - 42.0, a.center().y() + 0.5 * m.horizontalAdvance(y));
    p.rotate(-90.0);
    p.drawText(QPointF(0.0, 0.0), y);
    p.restore();
}

void CurvePlot::draw(QPainter& p, const QRectF& whole, const PlotColors& colors, bool live) const {
    p.setRenderHint(QPainter::Antialiasing);
    p.fillRect(whole, colors.background);
    QFont font = this->font();
    font.setPixelSize(11);
    p.setFont(font);
    const QRectF a = area(whole);
    if (a.width() < 40.0 || a.height() < 40.0) return;
    draw_grid(p, a, colors);
    if (curves_.empty() && damage_.empty()) {
        p.setPen(colors.muted);
        p.drawText(a.adjusted(20, 20, -20, -20), Qt::AlignCenter | Qt::TextWordWrap, tr("Tick overcurrent elements in the list to see their curves."));
        return;
    }

    const int selected = live ? selected_curve() : -1;
    p.save();
    p.setClipRect(a);
    draw_damage(p, a, colors);
    std::vector<std::size_t> order;
    for (std::size_t i = 0; i < curves_.size(); ++i) {
        if (static_cast<int>(i) != selected) order.push_back(i);
    }
    if (selected >= 0) order.push_back(static_cast<std::size_t>(selected));
    for (const std::size_t i : order) {
        const Curve& c = curves_[i];
        QPainterPath path;
        for (const auto& pt : protection::curve_points(c.element, c.ct_ratio, std::pow(10.0, view_.x1 + 0.1) / c.scale)) {
            const QPointF s = place(a, pt.amps * c.scale, pt.seconds);
            if (path.elementCount() == 0) path.moveTo(s);
            else path.lineTo(s);
        }
        p.setBrush(Qt::NoBrush);
        p.setPen(curve_pen(colors, c.slot, static_cast<int>(i) == selected ? 3.2 : 2.0));
        p.drawPath(path);
    }
    // The fault: each relay's own current, up to its curve.
    for (const std::size_t i : order) {
        const Curve& c = curves_[i];
        const auto t = c.fault_sec();
        if (!t) continue;
        const QPointF s = place(a, *c.amps * c.scale, *t);
        QPen drop(colors.fault, 1.0, Qt::DashLine);
        p.setPen(drop);
        p.drawLine(QPointF(s.x(), a.bottom()), s);
        p.setPen(QPen(colors.background, 2.0));
        p.setBrush(curve_pen(colors, c.slot, 1.0).color());
        p.drawEllipse(s, 5.5, 5.5);
    }
    p.restore();

    if (live && selected >= 0) {
        const Curve& c = curves_[static_cast<std::size_t>(selected)];
        const auto grip = [&](QPointF at) {
            if (at.x() < a.left() - 1.0 || at.x() > a.right() + 1.0) return;
            QPolygonF up;
            up << at + QPointF(0.0, -11.0) << at + QPointF(kGripPx, -1.0) << at + QPointF(-kGripPx, -1.0);
            p.setPen(QPen(colors.background, 1.5));
            p.setBrush(curve_pen(colors, c.slot, 1.0).color());
            p.drawPolygon(up);
        };
        if (c.element.pickup_sec_amps > 0.0) grip(pickup_grip(c));
        if (c.element.inst_enabled && c.element.inst_pickup_sec_amps > 0.0) grip(inst_grip(c));
    }
    draw_legend(p, a, colors);
    if (cursors_on_) draw_cursors(p, a, colors);
    if (live) draw_readout(p, a, colors);
}

void CurvePlot::draw_damage(QPainter& p, const QRectF& a, const PlotColors& colors) const {
    const QFontMetricsF m(p.font());
    p.setBrush(Qt::NoBrush);
    for (const DamageLine& d : damage_) {
        for (const bool shifted : {true, false}) {
            if (shifted && d.ground_shift <= 0.0) continue;
            QPolygonF line;
            for (const auto& pt : d.points) line << place(a, pt.amps * (shifted ? d.ground_shift : 1.0), pt.seconds);
            p.setPen(damage_pen(colors, shifted ? 1.4 : 2.4, shifted));
            p.drawPolyline(line);
            if (shifted) continue;
            // Its name stands at the lower end, or where the curve leaves the chart. There may be several, all in one color.
            const QRectF room = a.adjusted(0.0, 0.0, -m.horizontalAdvance(d.name) - 10.0, -m.height() - 4.0);
            for (qsizetype i = line.size() - 1; i > 0; --i) {
                bool done = false;
                for (int k = 20; k >= 0 && !done; --k) {
                    const QPointF at = line[i - 1] + (line[i] - line[i - 1]) * (k / 20.0);
                    if (!room.contains(at)) continue;
                    p.drawText(at + QPointF(8.0, 0.0), d.name); // the curve goes down from here
                    done = true;
                }
                if (done) break;
            }
        }
        if (!d.amps || !d.fault_sec) continue;
        const QPointF at = place(a, *d.amps, *d.fault_sec);
        p.setPen(QPen(colors.background, 2.0));
        p.setBrush(colors.text);
        p.drawRect(QRectF(at - QPointF(5.0, 5.0), QSizeF(10.0, 10.0)));
        p.setBrush(Qt::NoBrush);
    }
}

void CurvePlot::draw_legend(QPainter& p, const QRectF& a, const PlotColors& colors) const {
    const QFontMetricsF m(p.font());
    const bool roomy = a.width() > 380.0 && static_cast<qreal>(2 * curves_.size()) * m.height() < 0.5 * a.height();
    TextBox box;
    for (const Curve& c : curves_) {
        QString line = c.name;
        if (const auto t = c.fault_sec()) line += "  " + time_text(*t);
        box.lines.push_back({line, curve_pen(colors, c.slot, 2.5)});
        if (!roomy) continue;
        QString more = tr("pickup %1").arg(amps_text(c.element.pickup_sec_amps * c.ct_ratio));
        if (c.element.curve != protection::TCCCurveType::CustomTabular) more += tr(", dial %1").arg(c.element.time_dial, 0, 'g', 4);
        if (c.amps && !c.fault_sec()) more = c.looks_away ? tr("fault is behind it") : tr("does not operate at %1").arg(amps_text(*c.amps));
        box.lines.push_back({more, std::nullopt, true});
    }
    for (const DamageLine& d : damage_) {
        box.lines.push_back({tr("%1 damage").arg(d.name) + (d.fault_sec ? "  " + time_text(*d.fault_sec) : QString()), damage_pen(colors, 2.4)});
        if (d.ground_shift > 0.0) box.lines.push_back({tr("the same, ground fault seen from the delta side"), damage_pen(colors, 1.4, true)});
    }
    const QSizeF size = box.size(m);
    box.draw(p, {a.right() - size.width() - 8.0, a.top() + 8.0}, colors);
}

void CurvePlot::draw_cursors(QPainter& p, const QRectF& a, const PlotColors& colors) const {
    const QFontMetricsF m(p.font());
    for (const Real t : cursors_) {
        const qreal y = place(a, 1.0, t).y();
        if (y < a.top() || y > a.bottom()) continue;
        p.setPen(QPen(colors.text, 1.0, Qt::DashDotLine));
        p.drawLine(QPointF(a.left(), y), QPointF(a.right(), y));
        const QString text = time_text(t);
        const QRectF tag(a.right() - m.horizontalAdvance(text) - 14.0, y - 0.5 * m.height() - 2.0, m.horizontalAdvance(text) + 12.0, m.height() + 4.0);
        p.setPen(QPen(colors.text, 1.0));
        p.setBrush(colors.background);
        p.drawRoundedRect(tag, 3.0, 3.0);
        p.drawText(tag, Qt::AlignCenter, text);
    }
    const Real apart = std::abs(cursors_[0] - cursors_[1]);
    TextBox box{{{tr("Between the cursors: %1").arg(time_text(apart))}}};
    // Bottom left is the one corner curves and legend leave free.
    box.draw(p, {a.left() + 8.0, a.bottom() - box.size(m).height() - 14.0}, colors);
}

void CurvePlot::draw_readout(QPainter& p, const QRectF& a, const PlotColors& colors) const {
    if (!pointer_) return;
    TextBox box;
    if (!changing_.isEmpty()) {
        box.lines.push_back({changing_});
        if (drag_.curve >= 0) {
            if (const auto t = curves_[static_cast<std::size_t>(drag_.curve)].fault_sec()) box.lines.push_back({tr("%1 for this fault").arg(time_text(*t))});
        }
    } else if (a.contains(*pointer_) && drag_.grip == Grip::None) {
        const auto at = from_screen(*pointer_);
        QColor hair = colors.muted;
        hair.setAlpha(130);
        p.setPen(QPen(hair, 1.0));
        p.drawLine(QPointF(pointer_->x(), a.top()), QPointF(pointer_->x(), a.bottom()));
        box.lines.push_back({tr("%1, %2").arg(amps_text(at.amps), time_text(at.seconds))});
        for (const Curve& c : curves_) {
            const auto t = protection::operate_time_sec(c.element, at.amps / c.scale / c.ct_ratio);
            if (t && box.lines.size() < 10) box.lines.push_back({QString("%1  %2").arg(c.name, time_text(*t)), curve_pen(colors, c.slot, 2.5)});
        }
        for (const DamageLine& d : damage_) {
            const auto t = protection::damage_time_sec({d.points}, at.amps);
            if (t && box.lines.size() < 12) box.lines.push_back({tr("%1 damage  %2").arg(d.name, time_text(*t)), damage_pen(colors, 2.4)});
        }
    }
    if (box.lines.empty()) return;
    const QSizeF size = box.size(QFontMetricsF(p.font()));
    QPointF at = *pointer_ + QPointF(14.0, 14.0);
    if (at.x() + size.width() > a.right()) at.setX(pointer_->x() - 14.0 - size.width());
    if (at.y() + size.height() > a.bottom()) at.setY(pointer_->y() - 14.0 - size.height());
    box.draw(p, {std::max(at.x(), 2.0), std::max(at.y(), 2.0)}, colors);
}

} // namespace vale::app
