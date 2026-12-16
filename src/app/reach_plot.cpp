#include "reach_plot.hpp"

#include "curve_plot.hpp"
#include "plot_box.hpp"

#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPolygonF>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>

namespace vale::app {

namespace {

QString ohms_text(Complex z) { return QString("%1 Ω ∠%2°").arg(std::abs(z), 0, 'f', 2).arg(angle_deg(z), 0, 'f', 1); }

/// 1, 2 or 5 times a power of ten, so that about `wanted` fit in `span`.
Real round_step(Real span, Real wanted) {
    const Real raw = span / wanted;
    const Real ten = std::pow(10.0, std::floor(std::log10(raw)));
    for (const Real k : {1.0, 2.0, 5.0}) {
        if (raw <= k * ten) return k * ten;
    }
    return 10.0 * ten;
}

} // namespace

ReachPlot::ReachPlot(QWidget* parent) : QWidget(parent) {
    setMouseTracking(true);
    setCursor(Qt::CrossCursor);
    connect(&ThemeManager::instance(), &ThemeManager::changed, this, qOverload<>(&QWidget::update));
}

void ReachPlot::set_contents(Contents contents) {
    const bool keep = contents.title == contents_.title && !contents_.zones.empty();
    contents_ = std::move(contents);
    if (!keep) fit();
    update();
}

void ReachPlot::select(const std::string& zone) {
    selected_ = zone;
    update();
}

void ReachPlot::show_blinders(bool on) {
    blinders_ = on;
    update();
}

void ReachPlot::fit() {
    Complex low{0.0, 0.0};
    Complex high{0.0, 0.0};
    const auto use = [&](Complex z) {
        low = {std::min(low.real(), z.real()), std::min(low.imag(), z.imag())};
        high = {std::max(high.real(), z.real()), std::max(high.imag(), z.imag())};
    };
    for (const auto& z : contents_.zones) {
        for (const Complex c : z.whole) use(c); // so that showing blinders does not move the view
    }
    for (const auto& l : contents_.lines) {
        use(l.from);
        use(l.to);
    }
    const Real size = std::max(high.real() - low.real(), high.imag() - low.imag());
    // Faults far outside the zones would shrink them to nothing.
    for (const auto& l : contents_.loops) {
        if (std::abs(l.ohms) < 1.5 * size) use(l.ohms);
    }
    if (contents_.load && contents_.load->ohms < 1.2 * size) use({1.1 * contents_.load->ohms, 0.0});
    center_ = 0.5 * (low + high);
    span_ = std::max(1.15 * std::max(high.real() - low.real(), high.imag() - low.imag()), 1e-3);
    if (contents_.zones.empty() && contents_.lines.empty()) span_ = 20.0;
    update();
}

qreal ReachPlot::scale(const QRectF& a) const { return std::max(std::min(a.width(), a.height()), 10.0) / span_; }

QPointF ReachPlot::place(const QRectF& a, Complex ohms) const {
    const Complex d = (ohms - center_) * scale(a);
    return a.center() + QPointF(d.real(), -d.imag());
}

QPointF ReachPlot::to_screen(Complex ohms) const { return place(plot_area(rect()), ohms); }

Complex ReachPlot::from_screen(QPointF at) const {
    const QRectF a = plot_area(rect());
    const QPointF d = (at - a.center()) / scale(a);
    return center_ + Complex{d.x(), -d.y()};
}

void ReachPlot::mousePressEvent(QMouseEvent* event) {
    last_ = event->position();
    if (event->button() != Qt::LeftButton) return;
    // The smallest zone under the pointer, since zones lie inside each other.
    const Zone* best = nullptr;
    qreal smallest = 0.0;
    for (const auto& z : contents_.zones) {
        QPolygonF shape;
        for (const Complex c : drawn(z)) shape << to_screen(c);
        const QRectF box = shape.boundingRect();
        if (!shape.containsPoint(event->position(), Qt::WindingFill)) continue;
        if (!best || box.width() * box.height() < smallest - 1e-6) {
            best = &z;
            smallest = box.width() * box.height();
        }
    }
    if (best) emit chosen(std::string(best->id));
}

void ReachPlot::mouseMoveEvent(QMouseEvent* event) {
    pointer_ = event->position();
    if (event->buttons() & (Qt::LeftButton | Qt::MiddleButton)) {
        const QPointF d = (event->position() - last_) / scale(plot_area(rect()));
        center_ -= Complex{d.x(), -d.y()};
        last_ = event->position();
    }
    update();
}

void ReachPlot::mouseDoubleClickEvent(QMouseEvent*) { fit(); }

void ReachPlot::leaveEvent(QEvent*) {
    pointer_.reset();
    update();
}

void ReachPlot::wheelEvent(QWheelEvent* event) {
    const Complex fixed = from_screen(event->position());
    span_ = std::clamp(span_ * std::pow(0.85, event->angleDelta().y() / 120.0), 1e-3, 1e5);
    center_ += fixed - from_screen(event->position());
    event->accept();
    update();
}

void ReachPlot::paintEvent(QPaintEvent*) {
    QPainter p(this);
    draw(p, rect(), ThemeManager::instance().current().plot, true);
}

void ReachPlot::print(QPainter& p, const QRectF& area) const { draw(p, area, PlotColors::print(), false); }

void ReachPlot::draw(QPainter& p, const QRectF& whole, const PlotColors& colors, bool live) const {
    p.setRenderHint(QPainter::Antialiasing);
    p.fillRect(whole, colors.background);
    QFont font = this->font();
    font.setPixelSize(11);
    p.setFont(font);
    const QFontMetricsF m(p.font());
    const QRectF a = plot_area(whole);
    if (a.width() < 40.0 || a.height() < 40.0) return;

    // Grid, labelled outside the frame.
    const qreal s = scale(a);
    const Real step = round_step(a.width() / s, a.width() / 70.0);
    const Real half_w = 0.5 * a.width() / s;
    const Real half_h = 0.5 * a.height() / s;
    const auto grid_pen = [&](Real v) { return std::abs(v) < 0.5 * step ? QPen(colors.axis, 1.5) : QPen(colors.grid_minor, 1.0); };
    const auto tick = [&](Real v) { return QString::number(std::abs(v) < 0.5 * step ? 0.0 : v, 'g', 4); };
    for (Real r = std::ceil((center_.real() - half_w) / step) * step; r <= center_.real() + half_w; r += step) {
        const qreal x = place(a, {r, 0.0}).x();
        p.setPen(grid_pen(r));
        p.drawLine(QPointF(x, a.top()), QPointF(x, a.bottom()));
        p.setPen(colors.muted);
        p.drawText(QPointF(x - 0.5 * m.horizontalAdvance(tick(r)), a.bottom() + 6.0 + m.ascent()), tick(r));
    }
    for (Real x = std::ceil((center_.imag() - half_h) / step) * step; x <= center_.imag() + half_h; x += step) {
        const qreal y = place(a, {0.0, x}).y();
        p.setPen(grid_pen(x));
        p.drawLine(QPointF(a.left(), y), QPointF(a.right(), y));
        p.setPen(colors.muted);
        p.drawText(QPointF(a.left() - 8.0 - m.horizontalAdvance(tick(x)), y + 0.35 * m.ascent()), tick(x));
    }
    p.setPen(QPen(colors.axis, 1.0));
    p.setBrush(Qt::NoBrush);
    p.drawRect(a);
    p.setPen(colors.muted);
    const QString across = tr("R, primary ohms");
    const QString up = tr("X, primary ohms");
    p.drawText(QPointF(a.center().x() - 0.5 * m.horizontalAdvance(across), a.bottom() + 24.0 + m.ascent()), across);
    p.save();
    p.translate(a.left() - 42.0, a.center().y() + 0.5 * m.horizontalAdvance(up));
    p.rotate(-90.0);
    p.drawText(QPointF(0.0, 0.0), up);
    p.restore();

    if (contents_.zones.empty()) {
        p.drawText(a.adjusted(20, 20, -20, -20), Qt::AlignCenter | Qt::TextWordWrap, contents_.empty);
        return;
    }
    p.save();
    p.setClipRect(a);

    if (contents_.load) { // a wedge to either side, open towards the edge
        const auto& load = *contents_.load;
        const Real far = load.ohms + 2.0 * (std::abs(center_) + (a.width() + a.height()) / s);
        for (const Real side : {1.0, -1.0}) {
            QPolygonF wedge;
            for (int i = -12; i <= 12; ++i) wedge << place(a, side * phasor_deg(load.ohms, load.angle_deg * i / 12.0));
            for (int i = 12; i >= -12; --i) wedge << place(a, side * phasor_deg(far, load.angle_deg * i / 12.0));
            p.setPen(QPen(colors.muted, 1.2));
            p.setBrush(QBrush(colors.grid_minor, Qt::BDiagPattern));
            p.drawPolygon(wedge);
        }
        p.drawText(place(a, {load.ohms, 0.0}) + QPointF(8.0, -6.0), tr("load"));
    }

    // A ground zone often has the same outline as the phase zone of its pair. They are then drawn and listed as one.
    std::vector<std::vector<const Zone*>> groups;
    for (const Zone& z : contents_.zones) {
        const auto same = std::find_if(groups.begin(), groups.end(), [&z](const auto& g) {
            const Zone& o = *g.front();
            const auto same_points = [](const std::vector<Complex>& u, const std::vector<Complex>& v) {
                return std::equal(u.begin(), u.end(), v.begin(), v.end(), [](Complex x, Complex y) { return std::abs(x - y) < 1e-6; });
            };
            return o.slot == z.slot && o.delay_sec == z.delay_sec && same_points(o.outline, z.outline) && same_points(o.whole, z.whole) &&
                   std::equal(o.limits.begin(), o.limits.end(), z.limits.begin(), z.limits.end(), same_points);
        });
        if (same == groups.end()) groups.push_back({&z});
        else same->push_back(&z);
    }
    const auto pen_of = [&](const std::vector<const Zone*>& g, qreal width) {
        QPen pen = curve_pen(colors, g.front()->slot, width);
        if (g.size() == 1 && g.front()->ground) pen.setDashPattern({5.0, 3.0});
        return pen;
    };
    // Large zones first, so that small ones stay visible on top.
    for (auto g = groups.rbegin(); g != groups.rend(); ++g) {
        const Zone& zone = *g->front();
        const auto polygon = [&](const std::vector<Complex>& points) {
            QPolygonF shape;
            for (const Complex c : points) shape << place(a, c);
            return shape;
        };
        const bool selected = live && std::any_of(g->begin(), g->end(), [this](const Zone* z) { return z->id == selected_; });
        QColor fill = pen_of(*g, 1.0).color();
        fill.setAlpha(std::any_of(g->begin(), g->end(), [](const Zone* z) { return z->operates; }) ? 36 : 10);
        p.setPen(Qt::NoPen);
        p.setBrush(fill);
        p.drawPolygon(polygon(zone.outline)); // where it trips
        if (blinders_ && !zone.limits.empty()) {
            const auto path = [&](const std::vector<Complex>& points) {
                QPainterPath area;
                area.addPolygon(polygon(points));
                area.closeSubpath();
                return area;
            };
            QColor lines = pen_of(*g, 1.0).color();
            lines.setAlpha(110);
            p.fillPath(path(zone.whole).subtracted(path(zone.outline)), QBrush(lines, Qt::FDiagPattern));
            QPen pen = pen_of(*g, selected ? 2.2 : 1.4);
            pen.setDashPattern({9.0, 3.0, 2.0, 3.0});
            p.setPen(pen);
            p.setBrush(Qt::NoBrush);
            for (const auto& limit : zone.limits) p.drawPolyline(polygon(limit));
        }
        p.setPen(pen_of(*g, selected ? 3.2 : 1.8));
        p.setBrush(Qt::NoBrush);
        p.drawPolygon(polygon(drawn(zone)));
    }

    for (const Line& l : contents_.lines) {
        const QPointF end = place(a, l.to);
        QPen pen(&l == &contents_.lines.back() ? colors.text : colors.muted, 3.0);
        pen.setCapStyle(Qt::RoundCap);
        p.setPen(pen);
        p.drawLine(place(a, l.from), end);
        // On the left, because what the relay measures is written on the right.
        p.setPen(colors.text);
        p.drawText(end + QPointF(-10.0 - m.horizontalAdvance(l.end), 4.0), l.end);
    }
    // Percents are on the left, away from what the marks say.
    std::vector<QRectF> percents;
    for (const Path& path : contents_.paths) {
        QPolygonF line;
        for (const auto& point : path.points) line << place(a, point.ohms);
        QColor faint = colors.fault;
        faint.setAlpha(150);
        p.setPen(QPen(faint, 1.5));
        p.setBrush(Qt::NoBrush);
        p.drawPolyline(line);
        for (const auto& point : path.points) {
            if (std::abs(std::remainder(point.percent, 10.0)) > 1e-6) continue;
            const QPointF at = place(a, point.ohms);
            if (!a.contains(at)) continue;
            p.setPen(Qt::NoPen);
            p.setBrush(colors.fault);
            p.drawEllipse(at, 2.5, 2.5);
            const QString text = QString("%1%").arg(point.percent, 0, 'f', 0);
            const QRectF label(at - QPointF(8.0 + m.horizontalAdvance(text), 0.5 * m.height()), QSizeF(m.horizontalAdvance(text), m.height()));
            if (std::any_of(percents.begin(), percents.end(), [&label](const QRectF& w) { return w.intersects(label); })) continue;
            percents.push_back(label);
            p.setPen(colors.muted);
            p.drawText(label, Qt::AlignRight | Qt::AlignVCenter | Qt::TextDontClip, text);
        }
    }
    for (const Relay& r : contents_.relays) {
        const QPointF at = place(a, r.at);
        p.setPen(QPen(colors.background, 1.5));
        p.setBrush(colors.text);
        p.drawRect(QRectF(at - QPointF(5.0, 5.0), QSizeF(10.0, 10.0)));
        p.setPen(colors.text);
        p.drawText(at + QPointF(12.0, 4.0 + m.height()), r.name);
    }
    // Loops that measure the same share a label.
    std::vector<Loop> loops;
    for (const auto& l : contents_.loops) {
        const auto same = std::find_if(loops.begin(), loops.end(), [&](const Loop& o) {
            return std::abs(o.ohms - l.ohms) * s < 3.0 && std::abs(o.measured.value_or(o.ohms) - l.measured.value_or(l.ohms)) * s < 3.0;
        });
        if (same == loops.end()) loops.push_back(l);
        else same->name += ", " + l.name;
    }
    QStringList outside;
    std::vector<QRectF> written;
    for (const auto& l : loops) {
        const QPointF at = place(a, l.ohms);
        const QString text = QString("%1 %2").arg(l.name, ohms_text(l.measured.value_or(l.ohms)));
        if (!a.contains(at)) {
            outside << text;
            continue;
        }
        p.setPen(QPen(colors.background, 5.0));
        for (int pass = 0; pass < 2; ++pass) {
            p.drawLine(at + QPointF(-5, -5), at + QPointF(5, 5));
            p.drawLine(at + QPointF(-5, 5), at + QPointF(5, -5));
            p.setPen(QPen(colors.fault, 2.5));
        }
        QRectF label(at + QPointF(12.0, -0.5 * m.height()), QSizeF(m.horizontalAdvance(text) + 2.0, m.height()));
        while (std::any_of(written.begin(), written.end(), [&label](const QRectF& w) { return w.intersects(label); })) label.translate(0.0, m.height());
        written.push_back(label);
        p.setPen(colors.text);
        p.drawText(label, Qt::AlignLeft | Qt::AlignVCenter, text);
    }
    p.restore();

    TextBox legend;
    legend.lines.push_back({contents_.title});
    for (const auto& g : groups) {
        QStringList names;
        QStringList operating;
        for (const Zone* z : g) {
            names << QString::fromStdString(z->id);
            if (z->operates) operating << names.back();
        }
        legend.lines.push_back({names.join(", ") + (g.front()->delay_sec ? QString("  %1 s").arg(*g.front()->delay_sec, 0, 'f', 2) : tr("  no trip")), pen_of(g, 2.5)});
        if (!operating.isEmpty()) legend.lines.push_back({tr("%1 operates").arg(operating.join(", ")), std::nullopt, true});
    }
    if (blinders_ && std::any_of(contents_.zones.begin(), contents_.zones.end(), [](const Zone& z) { return !z.limits.empty(); })) {
        legend.lines.push_back({tr("Hatched: blocked for load"), std::nullopt, true});
    }
    if (!outside.isEmpty()) legend.lines.push_back({tr("Not on the chart: %1").arg(outside.join(", ")), std::nullopt, true});
    legend.draw(p, {a.right() - legend.size(m).width() - 8.0, a.top() + 8.0}, colors);

    if (!live || !pointer_ || !a.contains(*pointer_)) return;
    const Complex z = from_screen(*pointer_);
    TextBox readout;
    readout.lines.push_back({tr("R %1, X %2").arg(z.real(), 0, 'f', 2).arg(z.imag(), 0, 'f', 2)});
    readout.lines.push_back({ohms_text(z)});
    // In a corner, as it would hide the zones next to the pointer.
    readout.draw(p, {a.left() + 8.0, a.bottom() - readout.size(m).height() - 8.0}, colors);
}

} // namespace vale::app
