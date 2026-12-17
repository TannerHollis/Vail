#include "title_bar.hpp"

#include "theme.hpp"

#include <QApplication>
#include <QEvent>
#include <QHBoxLayout>
#include <QMenuBar>
#include <QPainter>
#include <QTimer>

#include <algorithm>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <windowsx.h>

#include <dwmapi.h>
#include <shellapi.h>
#endif

namespace vail::app {

namespace {

constexpr int kHeight = 34;
constexpr int kIcon = 16;
constexpr int kEdge = 5; // where the mouse resizes the window

[[maybe_unused]] bool native_windows() { return QGuiApplication::platformName() == "windows"; }

} // namespace

// --- Buttons -----------------------------------------------------------------------------------------------------------

CaptionButton::CaptionButton(Role role, QWidget* parent) : QAbstractButton(parent), role_(role) {
    setFocusPolicy(Qt::NoFocus);
    setAttribute(Qt::WA_Hover);
    setFixedSize(sizeHint());
    const QString name = role == Role::Minimize ? tr("Minimize") : role == Role::Maximize ? tr("Maximize") : tr("Close");
    setAccessibleName(name);
    setToolTip(name);
}

void CaptionButton::set_native(bool hovered, bool pressed) {
    if (hovered_ == hovered && pressed_ == pressed) return;
    hovered_ = hovered;
    pressed_ = pressed;
    update();
}

void CaptionButton::paintEvent(QPaintEvent*) {
    const Theme& t = ThemeManager::instance().current();
    const bool over = underMouse() || hovered_;
    const bool down = isDown() || pressed_;
    QPainter p(this);
    QColor ink = window()->isActiveWindow() || over ? t.text : t.muted;
    if (over) {
        const bool close = role_ == Role::Close;
        QColor back = close ? t.close : t.hover();
        if (down) back = back.darker(115);
        p.fillRect(rect().adjusted(0, 0, 0, -1), back); // the line under the bar stays
        if (close) ink = Qt::white;
    }
    p.setPen(QPen(ink, 1.0));
    const QRectF box(width() / 2 - 5 + 0.5, height() / 2 - 5 + 0.5, 9, 9);
    if (role_ == Role::Minimize) {
        p.drawLine(QPointF(box.left(), box.center().y()), QPointF(box.right(), box.center().y()));
    } else if (role_ == Role::Close) {
        p.setRenderHint(QPainter::Antialiasing);
        p.drawLine(box.topLeft(), box.bottomRight());
        p.drawLine(box.topRight(), box.bottomLeft());
    } else if (window()->isMaximized()) {
        p.drawRect(QRectF(box.left(), box.top() + 2, 7, 7));
        p.drawPolyline(QPolygonF{{box.left() + 2, box.top() + 2}, {box.left() + 2, box.top()}, box.topRight(),
                                 {box.right(), box.bottom() - 2}, {box.right() - 2, box.bottom() - 2}});
    } else {
        p.drawRect(box);
    }
}

// --- Bar ---------------------------------------------------------------------------------------------------------------

TitleBar::TitleBar(QWidget* window)
    : QWidget(window), menus_(new QMenuBar), minimize_(new CaptionButton(CaptionButton::Role::Minimize, this)),
      maximize_(new CaptionButton(CaptionButton::Role::Maximize, this)), close_(new CaptionButton(CaptionButton::Role::Close, this)) {
    setFixedHeight(kHeight);
    menus_->setNativeMenuBar(false);
    menus_->setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Fixed);
    auto* across = new QHBoxLayout(this);
    across->setContentsMargins(icon_area().right() + 5, 0, 0, 0);
    across->setSpacing(0);
    across->addWidget(menus_, 0, Qt::AlignVCenter);
    across->addStretch(1);
    for (auto* button : {minimize_, maximize_, close_}) across->addWidget(button);
    connect(minimize_, &QAbstractButton::clicked, window, &QWidget::showMinimized);
    connect(close_, &QAbstractButton::clicked, window, &QWidget::close);
}

QRect TitleBar::icon_area() const { return {11, (kHeight - kIcon) / 2, kIcon, kIcon}; }

TitleBar::Part TitleBar::part_at(const QPoint& at) const {
    if (icon_area().adjusted(-4, -4, 4, 4).contains(at)) return Part::Icon;
    const QWidget* child = childAt(at);
    if (!child) return Part::Empty;
    if (child == menus_) return menus_->actionAt(menus_->mapFrom(this, at)) ? Part::Control : Part::Empty;
    return Part::Control;
}

void TitleBar::paintEvent(QPaintEvent*) {
    const Theme& t = ThemeManager::instance().current();
    QPainter p(this);
    p.fillRect(rect(), t.surface);
    p.fillRect(QRect(0, height() - 1, width(), 1), t.border);
    window()->windowIcon().paint(&p, icon_area());

    // In the middle of the window if there is room, and else in the middle of what the menus leave
    QString title = window()->windowTitle();
    title.replace("[*]", window()->isWindowModified() ? "*" : "");
    const int from = (menus_->actions().isEmpty() ? icon_area().right() : menus_->geometry().right()) + 14;
    const int to = minimize_->x() - 14;
    if (to <= from) return;
    title = p.fontMetrics().elidedText(title, Qt::ElideRight, to - from);
    const int wide = p.fontMetrics().horizontalAdvance(title);
    const int centered = (width() - wide) / 2;
    const int x = centered >= from && centered + wide <= to ? centered : from + (to - from - wide) / 2;
    p.setPen(window()->isActiveWindow() ? t.text : t.muted);
    p.drawText(QRect(x, 0, wide + 2, height() - 1), Qt::AlignLeft | Qt::AlignVCenter, title);
}

// --- Window --------------------------------------------------------------------------------------------------------------

Window::Window(QWidget* parent) : QMainWindow(parent) {
#ifdef Q_OS_WIN
    // Qt then counts on no frame around the window. Windows gets its own back in event().
    if (native_windows()) setWindowFlag(Qt::FramelessWindowHint);
    bar_ = new TitleBar(this);
    menus_ = bar_->menus();
    setMenuWidget(bar_);
    connect(bar_->maximize_button(), &QAbstractButton::clicked, this, [this] { set_maximized(!isMaximized()); });
    connect(&ThemeManager::instance(), &ThemeManager::changed, bar_, qOverload<>(&QWidget::update));
#else
    menus_ = menuBar();
#endif
}

void Window::set_maximized(bool on) {
#ifdef Q_OS_WIN
    if (native_windows()) {
        maximize_when_shown_ = on && !isVisible();
        if (isVisible()) ShowWindow(reinterpret_cast<HWND>(winId()), on ? SW_MAXIMIZE : SW_RESTORE);
        return;
    }
#endif
    setWindowState(on ? windowState() | Qt::WindowMaximized : windowState() & ~Qt::WindowMaximized);
}

// Behind what Qt saves for the normal place of a maximized window. Qt itself would take off a frame that this one doesn't have.
static const QByteArray kMaximized = "maximized";

QByteArray Window::save_place() const {
#ifdef Q_OS_WIN
    if (native_windows() && normal_.isValid() && (isMaximized() || isMinimized())) {
        QWidget normal;
        normal.setGeometry(normal_);
        return isMaximized() ? normal.saveGeometry() + kMaximized : normal.saveGeometry();
    }
#endif
    return saveGeometry();
}

void Window::restore_place(const QByteArray& saved) {
    if (!restoreGeometry(saved)) return;
    const bool maximized = isMaximized() || saved.endsWith(kMaximized);
    if (isMaximized()) setWindowState(windowState() & ~Qt::WindowMaximized);
    if (maximized) set_maximized(true);
}

bool Window::event(QEvent* event) {
    const bool done = QMainWindow::event(event);
    switch (event->type()) {
        case QEvent::WindowTitleChange:
        case QEvent::ModifiedChange:
        case QEvent::WindowIconChange:
        case QEvent::WindowActivate:
        case QEvent::WindowDeactivate:
        case QEvent::WindowStateChange:
            if (bar_) {
                bar_->maximize_button()->setAccessibleName(isMaximized() ? tr("Restore") : tr("Maximize"));
                bar_->maximize_button()->set_native(false, false);
                bar_->update();
                for (auto* button : bar_->findChildren<CaptionButton*>()) button->update();
            }
            break;
#ifdef Q_OS_WIN
        case QEvent::Move:
        case QEvent::Resize:
            if (native_windows() && internalWinId()) {
                const HWND handle = reinterpret_cast<HWND>(internalWinId());
                if (!IsZoomed(handle) && !IsIconic(handle)) normal_ = geometry();
            }
            break;
        case QEvent::Show:
            if (maximize_when_shown_) {
                // Windows has to show it first. Nobody needs to see that.
                maximize_when_shown_ = false;
                const HWND handle = reinterpret_cast<HWND>(winId());
                const auto hide = [handle](BOOL on) { DwmSetWindowAttribute(handle, DWMWA_CLOAK, &on, sizeof on); };
                hide(TRUE);
                QTimer::singleShot(0, this, [this, hide] {
                    set_maximized(true);
                    hide(FALSE);
                });
            }
            break;
        case QEvent::WinIdChange:
            if (bar_ && native_windows() && internalWinId()) {
                // With these, Windows moves, resizes, snaps, and animates the window as any other.
                const HWND handle = reinterpret_cast<HWND>(internalWinId());
                const LONG_PTR style = GetWindowLongPtrW(handle, GWL_STYLE);
                SetWindowLongPtrW(handle, GWL_STYLE, (style & ~static_cast<LONG_PTR>(WS_POPUP)) | WS_CAPTION | WS_THICKFRAME | WS_SYSMENU | WS_MINIMIZEBOX | WS_MAXIMIZEBOX);
                const MARGINS shadow{0, 0, 1, 0}; // only a window with some frame has one
                DwmExtendFrameIntoClientArea(handle, &shadow);
                SetWindowPos(handle, nullptr, 0, 0, 0, 0, SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOOWNERZORDER);
            }
            break;
#endif
        default: break;
    }
    return done;
}

bool Window::nativeEvent(const QByteArray& type, void* message, qintptr* result) {
#ifdef Q_OS_WIN
    const MSG* m = static_cast<MSG*>(message);
    if (!bar_ || !native_windows() || !internalWinId() || m->hwnd != reinterpret_cast<HWND>(internalWinId())) return QMainWindow::nativeEvent(type, message, result);
    auto* maximize = bar_->maximize_button();
    const bool blocked = QApplication::activeModalWidget() && QApplication::activeModalWidget() != this;
    switch (m->message) {
        case WM_NCCALCSIZE: {
            if (!m->wParam) break;
            // The whole window is ours. A maximized one reaches past the screen, so it ends at the taskbar.
            RECT& area = reinterpret_cast<NCCALCSIZE_PARAMS*>(m->lParam)->rgrc[0];
            if (IsZoomed(m->hwnd)) {
                MONITORINFO screen{};
                screen.cbSize = sizeof screen;
                if (GetMonitorInfoW(MonitorFromRect(&area, MONITOR_DEFAULTTONEAREST), &screen)) {
                    area.left = std::max(area.left, screen.rcWork.left);
                    area.top = std::max(area.top, screen.rcWork.top);
                    area.right = std::min(area.right, screen.rcWork.right);
                    area.bottom = std::min(area.bottom, screen.rcWork.bottom);
                    // A taskbar that hides itself only comes back if the window leaves it an edge.
                    APPBARDATA taskbar{};
                    taskbar.cbSize = sizeof taskbar;
                    if (SHAppBarMessage(ABM_GETSTATE, &taskbar) & ABS_AUTOHIDE) --area.bottom;
                }
            }
            *result = 0;
            return true;
        }
        case WM_NCHITTEST: {
            POINT native{GET_X_LPARAM(m->lParam), GET_Y_LPARAM(m->lParam)};
            ScreenToClient(m->hwnd, &native);
            const QPoint at = (QPointF(native.x, native.y) / devicePixelRatioF()).toPoint();
            if (!IsZoomed(m->hwnd)) {
                const bool left = at.x() < kEdge, right = at.x() >= width() - kEdge, top = at.y() < kEdge, bottom = at.y() >= height() - kEdge;
                if (left || right || top || bottom) {
                    *result = top ? (left ? HTTOPLEFT : right ? HTTOPRIGHT : HTTOP) : bottom ? (left ? HTBOTTOMLEFT : right ? HTBOTTOMRIGHT : HTBOTTOM) : left ? HTLEFT : HTRIGHT;
                    return true;
                }
            }
            *result = HTCLIENT;
            const QPoint in_bar = bar_->mapFrom(this, at);
            if (bar_->rect().contains(in_bar)) {
                const auto part = bar_->part_at(in_bar);
                if (maximize->geometry().contains(in_bar)) *result = HTMAXBUTTON; // Windows 11 offers its layouts there
                else if (part == TitleBar::Part::Icon) *result = HTSYSMENU;
                else if (part == TitleBar::Part::Empty) *result = HTCAPTION;
            }
            return true;
        }
        case WM_NCMOUSEMOVE: {
            const bool over = m->wParam == HTMAXBUTTON && !blocked;
            maximize->set_native(over, over && maximize->native_pressed());
            TRACKMOUSEEVENT leave{sizeof(TRACKMOUSEEVENT), TME_LEAVE | TME_NONCLIENT, m->hwnd, 0};
            TrackMouseEvent(&leave);
            break;
        }
        case WM_NCMOUSELEAVE:
        case WM_MOUSEMOVE: maximize->set_native(false, false); break;
        case WM_NCLBUTTONDOWN:
        case WM_NCLBUTTONDBLCLK:
            if (m->wParam != HTMAXBUTTON) break;
            if (!blocked) maximize->set_native(true, true);
            *result = 0;
            return true;
        case WM_NCLBUTTONUP:
            if (m->wParam != HTMAXBUTTON) break;
            if (maximize->native_pressed()) {
                maximize->set_native(false, false);
                set_maximized(!IsZoomed(m->hwnd));
            }
            *result = 0;
            return true;
        default: break;
    }
#endif
    return QMainWindow::nativeEvent(type, message, result);
}

// --- The bars that Windows draws -------------------------------------------------------------------------------------------

#ifdef Q_OS_WIN
namespace {

void color_frame(const QWidget* window) {
    if (!window->internalWinId()) return;
    const auto type = window->windowType();
    if (type != Qt::Window && type != Qt::Dialog && type != Qt::Tool) return;
    const Theme& t = ThemeManager::instance().current();
    const auto set = [&](DWORD attribute, const QColor& color) {
        const COLORREF value = RGB(color.red(), color.green(), color.blue());
        DwmSetWindowAttribute(reinterpret_cast<HWND>(window->internalWinId()), attribute, &value, sizeof value); // fails before Windows 11
    };
    set(DWMWA_BORDER_COLOR, t.border);
    set(DWMWA_CAPTION_COLOR, t.surface);
    set(DWMWA_TEXT_COLOR, t.text);
}

class FrameColors : public QObject {
public:
    using QObject::QObject;
    bool eventFilter(QObject* object, QEvent* event) override {
        if (event->type() == QEvent::Show && object->isWidgetType() && static_cast<QWidget*>(object)->isWindow()) color_frame(static_cast<QWidget*>(object));
        return false;
    }
};

} // namespace
#endif

void color_native_frames() {
#ifdef Q_OS_WIN
    if (!native_windows()) return;
    qApp->installEventFilter(new FrameColors(qApp));
    QObject::connect(&ThemeManager::instance(), &ThemeManager::changed, qApp, [] {
        for (const QWidget* w : QApplication::topLevelWidgets()) color_frame(w);
    });
#endif
}

} // namespace vail::app
