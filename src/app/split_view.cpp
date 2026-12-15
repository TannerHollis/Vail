#include "split_view.hpp"

#include "theme.hpp"

#include <QEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QSplitter>
#include <QTimer>
#include <QVBoxLayout>

#include <algorithm>

namespace vale::app {

namespace {

constexpr int kSmallestPane = 60; // a pane left smaller than this closes

/// The small bar at the end of a scroll bar that a second view is pulled out of.
class PullHandle : public QWidget {
public:
    PullHandle(SplitView* owner, Qt::Orientation split) : owner_(owner), split_(split) {
        setObjectName(split == Qt::Horizontal ? "pull_side" : "pull_down");
        if (split == Qt::Horizontal) setFixedWidth(16);
        else setFixedHeight(16);
        setCursor(split == Qt::Horizontal ? Qt::SplitHCursor : Qt::SplitVCursor);
        setToolTip(split == Qt::Horizontal ? SplitView::tr("Drag right to open a second view beside this one")
                                           : SplitView::tr("Drag down to open a second view below this one"));
        setAttribute(Qt::WA_Hover);
    }

protected:
    void paintEvent(QPaintEvent*) override {
        const Theme& t = ThemeManager::instance().current();
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(Qt::NoPen);
        p.setBrush(underMouse() || pulling_ ? t.accent : t.raised.lighter(t.dark ? 150 : 90));
        p.drawRoundedRect(QRectF(rect()).adjusted(2, 2, -2, -2), 2.5, 2.5);
        p.setPen(QPen(underMouse() || pulling_ ? t.window : t.muted, 1.4));
        const QPointF c = QRectF(rect()).center();
        for (const double d : {-1.75, 1.75}) {
            if (split_ == Qt::Horizontal) p.drawLine(c + QPointF(d, -2.5), c + QPointF(d, 2.5));
            else p.drawLine(c + QPointF(-2.5, d), c + QPointF(2.5, d));
        }
    }
    void mousePressEvent(QMouseEvent* event) override {
        if (event->button() != Qt::LeftButton) return;
        pressed_at_ = event->globalPosition().toPoint();
        pressed_ = true;
    }
    void mouseMoveEvent(QMouseEvent* event) override {
        if (!pressed_) return;
        const QPoint now = event->globalPosition().toPoint();
        if (!pulling_ && (now - pressed_at_).manhattanLength() < 5) return;
        pulling_ = true;
        const QPoint in_owner = owner_->mapFromGlobal(now);
        owner_->pull(split_, split_ == Qt::Horizontal ? in_owner.x() : in_owner.y());
    }
    void mouseReleaseEvent(QMouseEvent*) override {
        const bool was_pulling = pulling_;
        pressed_ = pulling_ = false;
        update();
        if (was_pulling) owner_->release();
    }

private:
    SplitView* owner_;
    Qt::Orientation split_;
    QPoint pressed_at_;
    bool pressed_{false};
    bool pulling_{false};
};

} // namespace

SplitView::SplitView(OneLineScene* scene, QWidget* parent) : QWidget(parent), scene_(scene), splitter_(new QSplitter) {
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(splitter_);
    splitter_->setHandleWidth(6);
    connect(&ThemeManager::instance(), &ThemeManager::changed, this, &SplitView::update_frames);
    set_active(add_view());
}

OneLineView* SplitView::add_view() {
    auto* view = new OneLineView(scene_);
    // The handles live in the scroll bars, so the bars must always be there.
    view->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOn);
    view->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOn);
    view->setMinimumSize(1, 1);
    if (views_.empty()) {
        handles_ = {new PullHandle(this, Qt::Horizontal), new PullHandle(this, Qt::Vertical)};
        view->addScrollBarWidget(handles_[0], Qt::AlignLeft);
        view->addScrollBarWidget(handles_[1], Qt::AlignTop);
    }
    view->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(view, &OneLineView::activated, this, [this, view] { set_active(view); });
    connect(view, &OneLineView::pointer_moved, this, &SplitView::pointer_moved);
    connect(view, &QWidget::customContextMenuRequested, this, [this, view](const QPoint& at) {
        set_active(view);
        emit context_menu_requested(view, at);
    });
    splitter_->addWidget(view);
    views_.push_back(view);
    return view;
}

void SplitView::split(Qt::Orientation orientation) {
    pull(orientation, (orientation == Qt::Horizontal ? width() : height()) / 2);
    release();
}

void SplitView::pull(Qt::Orientation orientation, int at) {
    splitter_->setOrientation(orientation);
    if (!is_split()) {
        OneLineView* from = views_.front();
        const QPointF center = from->mapToScene(from->viewport()->rect().center());
        const QTransform zoom = from->transform();
        OneLineView* added = add_view();
        added->setTransform(zoom);
        added->show();
        added->centerOn(center);
        if (QWidget* divider = splitter_->handle(1)) {
            divider->installEventFilter(this);
            divider->setToolTip(tr("Drag to an edge, or double-click, to close a view"));
        }
        update_frames();
        emit split_changed();
    }
    const int total = orientation == Qt::Horizontal ? width() : height();
    const int first = std::clamp(at, 0, total);
    splitter_->setSizes({first, total - first});
}

void SplitView::release() {
    if (!is_split()) return;
    const auto sizes = splitter_->sizes();
    // Handles stay visible during a pull, because hiding one would end the drag.
    for (QWidget* h : handles_) h->hide();
    if (sizes[0] < kSmallestPane) unsplit(views_[1]);
    else if (sizes[1] < kSmallestPane) unsplit(views_[0]);
}

void SplitView::unsplit(OneLineView* keep) {
    if (!is_split()) return;
    if (!keep) keep = active_;
    OneLineView* first = views_[0];
    OneLineView* second = views_[1];
    if (keep == second) {
        // The first view owns the handles, so it stays and takes over what the second was showing.
        const QPointF center = second->mapToScene(second->viewport()->rect().center());
        first->setTransform(second->transform());
        QTimer::singleShot(0, first, [first, center] { first->centerOn(center); });
    }
    views_.pop_back();
    second->hide();
    second->setParent(nullptr); // leaves the splitter now, not when it is deleted
    second->deleteLater();
    set_active(first);
    for (QWidget* h : handles_) h->show();
    emit split_changed();
}

void SplitView::set_active(OneLineView* view) {
    if (std::find(views_.begin(), views_.end(), view) == views_.end()) return;
    active_ = view;
    update_frames();
}

void SplitView::update_frames() {
    const Theme& t = ThemeManager::instance().current();
    for (OneLineView* v : views_) {
        // Only worth marking when there is another view it could be confused with.
        const QString edge = !is_split() ? "none" : QString("2px solid %1").arg((v == active_ ? t.accent : t.border).name());
        const QString css = QString("vale--app--OneLineView { border: none; border-top: %1; }").arg(edge);
        if (v->styleSheet() != css) v->setStyleSheet(css);
    }
    for (QWidget* h : handles_) h->update();
}

bool SplitView::eventFilter(QObject* watched, QEvent* event) {
    if (is_split() && watched == splitter_->handle(1)) {
        if (event->type() == QEvent::MouseButtonDblClick) {
            QTimer::singleShot(0, this, [this] { unsplit(); });
            return true;
        }
        if (event->type() == QEvent::MouseButtonRelease) QTimer::singleShot(0, this, &SplitView::release);
    }
    return QWidget::eventFilter(watched, event);
}

} // namespace vale::app
