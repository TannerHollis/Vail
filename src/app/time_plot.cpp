#include "time_plot.hpp"

#include "curve_plot.hpp"
#include "plot_box.hpp"

#include <QMouseEvent>
#include <QPainter>
#include <QPolygonF>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>

namespace vale::app {

namespace {

constexpr Real kLeast = 0.01;      // seconds where the decades start. A logarithmic scale has no zero, and zone 1 trips in no time
constexpr Real kToZero = 0.5;      // from there down to zero, in decades
constexpr Real kBelow = 0.12;      // under zero
constexpr Real kLeastShare = 0.2;  // of the width, so that a short line after a long one can be read
constexpr Real kLongest = 1000.0;  // seconds shown at first, as for curves

/// Over zero, in decades.
Real height_of(Real seconds) { return seconds <= kLeast ? kToZero * std::max(seconds, 0.0) / kLeast : kToZero + std::log10(seconds / kLeast); }

QString seconds_text(Real s) { return QString("%1 s").arg(s, 0, 'f', s < 100.0 ? 3 : 0); }

} // namespace

TimePlot::TimePlot(QWidget* parent) : QWidget(parent) {
    setMouseTracking(true);
    setCursor(Qt::CrossCursor);
    connect(&ThemeManager::instance(), &ThemeManager::changed, this, qOverload<>(&QWidget::update));
}

void TimePlot::set_contents(Contents contents) {
    const bool keep = contents.title == contents_.title && !contents_.series.empty();
    contents_ = std::move(contents);
    if (!keep) fit();
    update();
}

void TimePlot::fit() {
    Real most = 0.0;
    std::optional<Real> fastest;
    for (const auto& s : contents_.series) {
        for (const auto& p : s.points) {
            if (!p.seconds) continue;
            fastest = std::min(fastest.value_or(*p.seconds), *p.seconds);
            if (*p.seconds <= kLongest) most = std::max(most, *p.seconds);
        }
    }
    top_ = std::max(4.0 * std::max(most, fastest.value_or(0.0)), 1.0); // with room for the legend
    update();
}

std::vector<Real> TimePlot::starts() const {
    Real sum = 0.0;
    for (const auto& s : contents_.stretches) sum += std::max(s.length, 0.0);
    std::vector<Real> shares;
    Real all = 0.0;
    for (const auto& s : contents_.stretches) {
        shares.push_back(std::max(sum > 0.0 ? s.length / sum : 1.0, kLeastShare));
        all += shares.back();
    }
    std::vector<Real> out{0.0};
    for (const Real s : shares) out.push_back(out.back() + s / all);
    return out;
}

qreal TimePlot::x_of(const QRectF& a, At at) const {
    const auto from = starts();
    const auto i = static_cast<std::size_t>(at.stretch);
    return a.left() + a.width() * (from[i] + (from[i + 1] - from[i]) * at.percent / 100.0);
}

qreal TimePlot::y_of(const QRectF& a, Real seconds) const {
    return a.bottom() - a.height() * (height_of(seconds) + kBelow) / (height_of(top_) + kBelow);
}

QPointF TimePlot::to_screen(At at, Real seconds) const {
    const QRectF a = plot_area(rect());
    return {x_of(a, at), y_of(a, seconds)};
}

std::optional<TimePlot::At> TimePlot::under(const QRectF& a, qreal x) const {
    const auto from = starts();
    const Real share = (x - a.left()) / a.width();
    for (std::size_t i = 0; i + 1 < from.size(); ++i) {
        if (share >= from[i] && share <= from[i + 1]) return At{static_cast<int>(i), 100.0 * (share - from[i]) / (from[i + 1] - from[i])};
    }
    return std::nullopt;
}

void TimePlot::mouseMoveEvent(QMouseEvent* event) {
    pointer_ = event->position();
    update();
}

void TimePlot::mouseDoubleClickEvent(QMouseEvent*) { fit(); }

void TimePlot::leaveEvent(QEvent*) {
    pointer_.reset();
    update();
}

void TimePlot::wheelEvent(QWheelEvent* event) {
    top_ = std::clamp(top_ * std::pow(0.7, event->angleDelta().y() / 120.0), 0.1, 1e6);
    event->accept();
    update();
}

void TimePlot::paintEvent(QPaintEvent*) {
    QPainter p(this);
    draw(p, rect(), ThemeManager::instance().current().plot, true);
}

void TimePlot::print(QPainter& p, const QRectF& area) const { draw(p, area, PlotColors::print(), false); }

void TimePlot::draw(QPainter& p, const QRectF& whole, const PlotColors& colors, bool live) const {
    p.setRenderHint(QPainter::Antialiasing);
    p.fillRect(whole, colors.background);
    QFont font = this->font();
    font.setPixelSize(11);
    p.setFont(font);
    const QFontMetricsF m(p.font());
    const QRectF a = plot_area(whole);
    if (a.width() < 40.0 || a.height() < 40.0) return;

    // Seconds. Zero has a line of its own under the decades.
    const auto across = [&](Real seconds, const QPen& pen, bool named) {
        const qreal y = y_of(a, seconds);
        p.setPen(pen);
        p.drawLine(QPointF(a.left(), y), QPointF(a.right(), y));
        if (!named) return;
        p.setPen(colors.muted);
        const QString text = QString::number(seconds, 'g', 6);
        p.drawText(QPointF(a.left() - 8.0 - m.horizontalAdvance(text), y + 0.35 * m.ascent()), text);
    };
    across(0.0, QPen(colors.axis, 1.5), true);
    const bool roomy = y_of(a, kLeast) - y_of(a, 10.0 * kLeast) > 90.0;
    for (int decade = 0; kLeast * std::pow(10.0, decade) <= top_ * (1.0 + 1e-9); ++decade) {
        const Real from = kLeast * std::pow(10.0, decade);
        across(from, QPen(colors.grid, 1.0), true);
        for (int n = 2; n < 10 && n * from <= top_; ++n) across(n * from, QPen(colors.grid_minor, 1.0), roomy && (n == 2 || n == 5));
    }
    p.save();
    p.translate(a.left() - 42.0, a.center().y() + 0.5 * m.horizontalAdvance(tr("Relay time, seconds")));
    p.rotate(-90.0);
    p.setPen(colors.muted);
    p.drawText(QPointF(0.0, 0.0), tr("Relay time, seconds"));
    p.restore();

    // Percents of each line, with the buses between them.
    const qreal under_ticks = a.bottom() + 6.0 + m.ascent();
    const qreal names = a.bottom() + 24.0 + m.ascent();
    for (std::size_t i = 0; i < contents_.stretches.size(); ++i) {
        const auto& s = contents_.stretches[i];
        const int at = static_cast<int>(i);
        const qreal left = x_of(a, {at, 0.0});
        const qreal right = x_of(a, {at, 100.0});
        const int every = right - left > 420.0 ? 10 : right - left > 200.0 ? 20 : 50;
        for (int percent = every; percent < 100; percent += every) {
            const qreal x = x_of(a, {at, static_cast<Real>(percent)});
            p.setPen(QPen(colors.grid_minor, 1.0));
            p.drawLine(QPointF(x, a.top()), QPointF(x, a.bottom()));
            p.setPen(colors.muted);
            const QString text = QString("%1%").arg(percent);
            p.drawText(QPointF(x - 0.5 * m.horizontalAdvance(text), under_ticks), text);
        }
        if (i > 0) {
            p.setPen(QPen(colors.axis, 1.5));
            p.drawLine(QPointF(left, a.top()), QPointF(left, a.bottom()));
        }
        // A bus is written at its place, and the line in the room that is left.
        p.setPen(colors.text);
        const qreal room = right - left;
        const auto bus = [&](const QString& name) { return m.elidedText(name, Qt::ElideRight, 0.3 * room); };
        const bool last = i + 1 == contents_.stretches.size();
        const QString from = bus(s.from);
        const qreal from_x = i == 0 ? left : left - 0.5 * m.horizontalAdvance(from);
        p.drawText(QPointF(from_x, names), from);
        if (last) p.drawText(QPointF(right - m.horizontalAdvance(bus(s.to)), names), bus(s.to));
        p.setPen(colors.muted);
        const QString name = m.elidedText(s.name, Qt::ElideRight, 0.36 * room);
        p.drawText(QPointF(0.5 * (left + right) - 0.5 * m.horizontalAdvance(name), names), name);
    }
    p.setPen(QPen(colors.axis, 1.0));
    p.setBrush(Qt::NoBrush);
    p.drawRect(a);
    if (contents_.series.empty()) {
        p.setPen(colors.muted);
        p.drawText(a.adjusted(20, 20, -20, -20), Qt::AlignCenter | Qt::TextWordWrap, contents_.empty);
        return;
    }

    p.save();
    p.setClipRect(a);
    // Where there is too little time between the two.
    QColor bad = colors.fault;
    bad.setAlpha(45);
    for (std::size_t i = 0; i + 1 < contents_.gaps.size(); ++i) {
        const Gap& g = contents_.gaps[i];
        const Gap& next = contents_.gaps[i + 1];
        if (g.good || next.good || g.at.stretch != next.at.stretch || next.at.percent - g.at.percent > 5.1) continue;
        QPolygonF between;
        between << QPointF(x_of(a, g.at), y_of(a, g.primary)) << QPointF(x_of(a, next.at), y_of(a, next.primary))
                << QPointF(x_of(a, next.at), y_of(a, next.backup)) << QPointF(x_of(a, g.at), y_of(a, g.backup));
        p.setPen(Qt::NoPen);
        p.setBrush(bad);
        p.drawPolygon(between);
    }
    if (contents_.fault) {
        const qreal x = x_of(a, *contents_.fault);
        QPen pen(colors.fault, 1.2);
        pen.setDashPattern({5.0, 4.0});
        p.setPen(pen);
        p.drawLine(QPointF(x, a.top()), QPointF(x, a.bottom()));
    }

    // What trips at the same time all along is drawn and listed as one.
    std::vector<std::vector<const Series*>> groups;
    for (const Series& s : contents_.series) {
        const auto same = std::find_if(groups.begin(), groups.end(), [&s](const auto& g) {
            const auto& o = g.front()->points;
            return std::equal(o.begin(), o.end(), s.points.begin(), s.points.end(), [](const Point& x, const Point& y) {
                return x.seconds.has_value() == y.seconds.has_value() && (!x.seconds || std::abs(*x.seconds - *y.seconds) < 1e-6);
            });
        });
        if (same == groups.end()) groups.push_back({&s});
        else same->push_back(&s);
    }
    const auto is_strong = [](const std::vector<const Series*>& g) { return std::any_of(g.begin(), g.end(), [](const Series* s) { return s->strong; }); };
    auto order = groups;
    std::stable_partition(order.begin(), order.end(), [&](const auto& g) { return !is_strong(g); }); // that one on top
    for (const auto& g : order) {
        const bool strong = is_strong(g);
        p.setPen(curve_pen(colors, g.front()->slot, strong ? 3.2 : 2.0));
        p.setBrush(Qt::NoBrush);
        QPolygonF line;
        int stretch = -1;
        const auto finish = [&] {
            if (line.size() == 1) line << line.front() + QPointF(1.0, 0.0);
            if (!line.isEmpty()) p.drawPolyline(line);
            line.clear();
        };
        for (const Point& point : g.front()->points) {
            if (!point.seconds || point.at.stretch != stretch) finish();
            stretch = point.at.stretch;
            if (point.seconds) line << QPointF(x_of(a, point.at), y_of(a, *point.seconds));
        }
        finish();
    }
    p.restore();

    if (contents_.worst) {
        const Gap& w = *contents_.worst;
        const qreal x = x_of(a, w.at);
        const qreal low = std::clamp(y_of(a, std::min(w.primary, w.backup)), a.top(), a.bottom());
        const qreal high = std::clamp(y_of(a, std::max(w.primary, w.backup)), a.top(), a.bottom());
        const QColor color = w.good ? colors.text : colors.fault;
        p.setPen(QPen(color, 1.6));
        p.drawLine(QPointF(x, low), QPointF(x, high));
        for (const qreal y : {low, high}) p.drawLine(QPointF(x - 5.0, y), QPointF(x + 5.0, y));
        const qreal w_text = m.horizontalAdvance(w.text);
        const bool right = x + 10.0 + w_text < a.right();
        TextBox box{{{w.text}}};
        const QSizeF size = box.size(m);
        box.draw(p, {right ? std::min(x + 8.0, a.right() - size.width()) : x - 8.0 - size.width(),
                     std::clamp(0.5 * (low + high) - 0.5 * size.height(), a.top() + 2.0, a.bottom() - size.height() - 2.0)}, colors);
    }

    TextBox legend;
    legend.lines.push_back({contents_.title});
    for (const auto& g : groups) {
        QStringList named;
        for (const Series* s : g) named << s->name;
        std::optional<Real> least;
        for (const Point& point : g.front()->points) {
            if (point.seconds) least = std::min(least.value_or(*point.seconds), *point.seconds);
        }
        const QString above = least && *least > top_ ? tr("  from %1, above the chart").arg(seconds_text(*least)) : QString();
        legend.lines.push_back({named.join(", ") + above, curve_pen(colors, g.front()->slot, 2.5)});
    }
    legend.draw(p, {a.right() - legend.size(m).width() - 8.0, a.top() + 8.0}, colors);

    if (!live || !pointer_ || !a.contains(*pointer_)) return;
    const auto at = under(a, pointer_->x());
    if (!at) return;
    p.setPen(QPen(colors.axis, 1.0));
    p.drawLine(QPointF(pointer_->x(), a.top()), QPointF(pointer_->x(), a.bottom()));
    TextBox readout;
    readout.lines.push_back({tr("%1, %2%").arg(contents_.stretches[static_cast<std::size_t>(at->stretch)].name).arg(at->percent, 0, 'f', 0)});
    for (const auto& g : groups) {
        const Point* nearest = nullptr;
        for (const Point& point : g.front()->points) {
            if (point.at.stretch != at->stretch) continue;
            if (!nearest || std::abs(point.at.percent - at->percent) < std::abs(nearest->at.percent - at->percent)) nearest = &point;
        }
        if (!nearest) continue;
        const QString name = g.front()->name;
        const QString by = nearest->by.isEmpty() || name.endsWith(nearest->by) ? QString() : " " + nearest->by;
        readout.lines.push_back({nearest->seconds ? QString("%1%2  %3").arg(name, by, seconds_text(*nearest->seconds)) : tr("%1  does not trip").arg(name),
                                 curve_pen(colors, g.front()->slot, 2.5)});
    }
    const QSizeF size = readout.size(m);
    const bool right = pointer_->x() + 14.0 + size.width() < a.right();
    readout.draw(p, {right ? pointer_->x() + 14.0 : pointer_->x() - 14.0 - size.width(), std::clamp(pointer_->y(), a.top() + 4.0, a.bottom() - size.height() - 4.0)}, colors);
}

} // namespace vale::app
