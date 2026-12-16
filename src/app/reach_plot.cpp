#include "reach_plot.hpp"

#include "curve_plot.hpp"

#include <QMouseEvent>
#include <QPainter>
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

void ReachPlot::fit() {
    Complex low{0.0, 0.0};
    Complex high{0.0, 0.0};
    const auto use = [&](Complex z) {
        low = {std::min(low.real(), z.real()), std::min(low.imag(), z.imag())};
        high = {std::max(high.real(), z.real()), std::max(high.imag(), z.imag())};
    };
    for (const auto& z : contents_.zones) {
        for (const Complex c : z.outline) use(c);
    }
    use(contents_.line);
    const Real size = std::max(high.real() - low.real(), high.imag() - low.imag());
    // Faults far outside the zones would shrink them to nothing.
    for (const auto& l : contents_.loops) {
        if (std::abs(l.ohms) < 1.5 * size) use(l.ohms);
    }
    center_ = 0.5 * (low + high);
    span_ = std::max(1.15 * std::max(high.real() - low.real(), high.imag() - low.imag()), 1e-3);
    if (contents_.zones.empty() && contents_.line == Complex{}) span_ = 20.0;
    update();
}

qreal ReachPlot::scale(const QRectF& whole) const { return std::max(std::min(whole.width(), whole.height()) - 40.0, 10.0) / span_; }

QPointF ReachPlot::place(const QRectF& whole, Complex ohms) const {
    const Complex d = (ohms - center_) * scale(whole);
    return whole.center() + QPointF(d.real(), -d.imag());
}

Complex ReachPlot::from_screen(QPointF at) const {
    const QPointF d = (at - QRectF(rect()).center()) / scale(rect());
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
        for (const Complex c : z.outline) shape << to_screen(c);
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
        const QPointF d = (event->position() - last_) / scale(rect());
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
    p.save();
    p.setClipRect(whole);

    // Grid, labelled along the axes.
    const qreal s = scale(whole);
    const Real step = round_step(whole.width() / s, whole.width() / 70.0);
    const QPointF origin = place(whole, {0.0, 0.0});
    const Real half_w = 0.5 * whole.width() / s;
    const Real half_h = 0.5 * whole.height() / s;
    const qreal label_y = std::clamp(origin.y(), whole.top(), whole.bottom() - m.height() - 6.0);
    const qreal label_x = std::clamp(origin.x(), whole.left() + 34.0, whole.right());
    for (Real r = std::ceil((center_.real() - half_w) / step) * step; r <= center_.real() + half_w; r += step) {
        const qreal x = place(whole, {r, 0.0}).x();
        const bool axis = std::abs(r) < 0.5 * step;
        p.setPen(QPen(axis ? colors.axis : colors.grid_minor, axis ? 1.5 : 1.0));
        p.drawLine(QPointF(x, whole.top()), QPointF(x, whole.bottom()));
        p.setPen(colors.muted);
        if (!axis) p.drawText(QPointF(x + 3.0, label_y + m.ascent() + 2.0), QString::number(r, 'g', 4));
    }
    for (Real x = std::ceil((center_.imag() - half_h) / step) * step; x <= center_.imag() + half_h; x += step) {
        const qreal y = place(whole, {0.0, x}).y();
        const bool axis = std::abs(x) < 0.5 * step;
        p.setPen(QPen(axis ? colors.axis : colors.grid_minor, axis ? 1.5 : 1.0));
        p.drawLine(QPointF(whole.left(), y), QPointF(whole.right(), y));
        const QString text = QString::number(x, 'g', 4);
        p.setPen(colors.muted);
        if (!axis) p.drawText(QPointF(label_x - 4.0 - m.horizontalAdvance(text), y - 2.0), text);
    }
    p.drawText(QPointF(whole.right() - m.horizontalAdvance("R") - 8.0, label_y - 5.0), "R");
    p.drawText(QPointF(label_x + 6.0, whole.top() + m.ascent() + 6.0), "X");

    if (contents_.zones.empty()) {
        p.setPen(colors.muted);
        p.drawText(whole.adjusted(30, 30, -30, -30), Qt::AlignCenter | Qt::TextWordWrap, contents_.empty);
        p.restore();
        return;
    }

    // Large zones first, so that small ones stay visible on top.
    const auto pen_of = [&](std::size_t i, qreal width) {
        QPen pen = curve_pen(colors, static_cast<int>(i), width);
        if (contents_.zones[i].ground) pen.setDashPattern({5.0, 3.0});
        return pen;
    };
    // Dashed outlines last: a ground zone often has the same shape as the phase zone, which shows through the gaps.
    for (const bool ground : {false, true}) {
        for (std::size_t i = contents_.zones.size(); i-- > 0;) {
            const Zone& z = contents_.zones[i];
            if (z.ground != ground) continue;
            QPolygonF shape;
            for (const Complex c : z.outline) shape << place(whole, c);
            const bool selected = live && z.id == selected_;
            QColor fill = pen_of(i, 1.0).color();
            fill.setAlpha(z.operates ? 30 : 10);
            p.setPen(pen_of(i, selected ? 3.2 : 1.8));
            p.setBrush(fill);
            p.drawPolygon(shape);
        }
    }
    if (contents_.line != Complex{}) {
        const QPointF end = place(whole, contents_.line);
        QPen pen(colors.text, 3.0);
        pen.setCapStyle(Qt::RoundCap);
        p.setPen(pen);
        p.drawLine(origin, end);
        p.drawText(end + QPointF(7.0, 4.0), tr("line end"));
    }
    // Loops that measure the same share a label.
    std::vector<Loop> loops;
    for (const auto& l : contents_.loops) {
        const auto same = std::find_if(loops.begin(), loops.end(), [&](const Loop& o) { return std::abs(o.ohms - l.ohms) * s < 3.0; });
        if (same == loops.end()) loops.push_back(l);
        else same->name += ", " + l.name;
    }
    QStringList outside;
    for (const auto& l : loops) {
        const QPointF at = place(whole, l.ohms);
        if (!whole.contains(at)) {
            outside << QString("%1 %2").arg(l.name, ohms_text(l.ohms));
            continue;
        }
        p.setPen(QPen(colors.background, 5.0));
        for (int pass = 0; pass < 2; ++pass) {
            p.drawLine(at + QPointF(-5, -5), at + QPointF(5, 5));
            p.drawLine(at + QPointF(-5, 5), at + QPointF(5, -5));
            p.setPen(QPen(colors.fault, 2.5));
        }
        const QString text = QString("%1 %2").arg(l.name, ohms_text(l.ohms));
        p.setPen(colors.text);
        p.drawText(at + QPointF(10.0, 4.0), text);
    }

    // What is what.
    qreal y = whole.top() + 10.0;
    const auto row = [&](const QString& text, const QPen* sample) {
        const qreal w = m.horizontalAdvance(text);
        const qreal x = whole.right() - w - 12.0;
        QColor back = colors.background;
        back.setAlpha(210);
        p.fillRect(QRectF(x - 34.0, y, w + 46.0, m.height()), back);
        if (sample) {
            p.setPen(*sample);
            p.drawLine(QPointF(x - 28.0, y + 0.5 * m.height()), QPointF(x - 8.0, y + 0.5 * m.height()));
        }
        p.setPen(colors.text);
        p.drawText(QPointF(x, y + m.ascent()), text);
        y += m.height() + 2.0;
    };
    row(contents_.title, nullptr);
    for (std::size_t i = 0; i < contents_.zones.size(); ++i) {
        const Zone& z = contents_.zones[i];
        const QPen pen = pen_of(i, 2.5);
        QString text = QString("%1  %2 s").arg(QString::fromStdString(z.id)).arg(z.delay_sec, 0, 'f', 2);
        if (z.operates) text += tr(", operates");
        row(text, &pen);
    }
    if (!outside.isEmpty()) row(tr("Fault outside the chart: %1").arg(outside.join(", ")), nullptr);

    p.setPen(colors.muted);
    QString foot = tr("Primary ohms");
    if (live && pointer_) {
        const Complex z = from_screen(*pointer_);
        foot = tr("R %1, X %2, %3").arg(z.real(), 0, 'f', 2).arg(z.imag(), 0, 'f', 2).arg(ohms_text(z));
    }
    p.drawText(QPointF(whole.left() + 10.0, whole.bottom() - 8.0), foot);
    p.restore();
}

} // namespace vale::app
