#include "title_bar.hpp"

#include "theme.hpp"

#include <QAbstractNativeEventFilter>
#include <QApplication>
#include <QEvent>
#include <QHBoxLayout>
#include <QMenuBar>
#include <QPainter>
#include <QScreen>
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

TitleBar::TitleBar(QWidget* window, Kind kind) : QWidget(window), close_(new CaptionButton(CaptionButton::Role::Close, this)) {
    setFixedHeight(kHeight);
    auto* across = new QHBoxLayout(this);
    across->setContentsMargins(icon_area().right() + 5, 0, 0, 0);
    across->setSpacing(0);
    if (kind == Kind::Window) {
        menus_ = new QMenuBar;
        menus_->setNativeMenuBar(false);
        menus_->setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Fixed);
        across->addWidget(menus_, 0, Qt::AlignVCenter);
    }
    across->addStretch(1);
    if (kind == Kind::Window) {
        minimize_ = new CaptionButton(CaptionButton::Role::Minimize, this);
        maximize_ = new CaptionButton(CaptionButton::Role::Maximize, this);
        for (auto* button : {minimize_, maximize_}) across->addWidget(button);
        connect(minimize_, &QAbstractButton::clicked, window, &QWidget::showMinimized);
    }
    across->addWidget(close_);
    connect(close_, &QAbstractButton::clicked, window, &QWidget::close);
    connect(&ThemeManager::instance(), &ThemeManager::changed, this, &TitleBar::refresh);
}

void TitleBar::refresh() {
    if (maximize_) {
        maximize_->setAccessibleName(window()->isMaximized() ? tr("Restore") : tr("Maximize"));
        maximize_->set_native(false, false);
    }
    update();
    for (auto* button : {minimize_, maximize_, close_}) if (button) button->update();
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

    QString title = window()->windowTitle();
    title.replace("[*]", window()->isWindowModified() ? "*" : "");
    const bool dialog = !menus_;
    const int from = dialog ? icon_area().right() + 9 : (menus_->actions().isEmpty() ? icon_area().right() : menus_->geometry().right()) + 14;
    const int to = (dialog ? close_ : minimize_)->x() - 14;
    if (to <= from) return;
    title = p.fontMetrics().elidedText(title, Qt::ElideRight, to - from);
    const int wide = p.fontMetrics().horizontalAdvance(title);
    const int centered = (width() - wide) / 2;
    // In the middle of a window if there is room, and else in the middle of what the menus leave.
    const int x = dialog ? from : centered >= from && centered + wide <= to ? centered : from + (to - from - wide) / 2;
    p.setPen(window()->isActiveWindow() ? t.text : t.muted);
    p.drawText(QRect(x, 0, wide + 2, height() - 1), Qt::AlignLeft | Qt::AlignVCenter, title);
}

// --- The window under the bar ----------------------------------------------------------------------------------------------

#ifdef Q_OS_WIN
namespace {

/// Qt counts on no frame around such a window. With these styles, Windows moves, resizes, snaps, and animates it as any other.
void keep_native(HWND handle, bool dialog) {
    const LONG_PTR style = GetWindowLongPtrW(handle, GWL_STYLE);
    const LONG_PTR wanted = WS_CAPTION | WS_THICKFRAME | WS_SYSMENU | (dialog ? 0 : WS_MINIMIZEBOX | WS_MAXIMIZEBOX);
    SetWindowLongPtrW(handle, GWL_STYLE, (style & ~static_cast<LONG_PTR>(WS_POPUP)) | wanted);
    const MARGINS shadow{0, 0, 1, 0}; // only a window with some frame has one
    DwmExtendFrameIntoClientArea(handle, &shadow);
    SetWindowPos(handle, nullptr, 0, 0, 0, 0, SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOOWNERZORDER);
}

/// Answer what Windows asks about the frame of a window. `bar` may be null until the window is shown.
bool answer(const QWidget& w, TitleBar* bar, const MSG* m, qintptr* result) {
    auto* maximize = bar ? bar->maximize_button() : nullptr;
    const bool blocked = QApplication::activeModalWidget() && QApplication::activeModalWidget() != &w;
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
            const QPoint at = (QPointF(native.x, native.y) / w.devicePixelRatioF()).toPoint();
            const bool resizable = w.minimumSize() != w.maximumSize() && !IsZoomed(m->hwnd);
            if (resizable) {
                const bool left = at.x() < kEdge, right = at.x() >= w.width() - kEdge, top = at.y() < kEdge, bottom = at.y() >= w.height() - kEdge;
                if (left || right || top || bottom) {
                    *result = top ? (left ? HTTOPLEFT : right ? HTTOPRIGHT : HTTOP) : bottom ? (left ? HTBOTTOMLEFT : right ? HTBOTTOMRIGHT : HTBOTTOM) : left ? HTLEFT : HTRIGHT;
                    return true;
                }
            }
            *result = HTCLIENT;
            const QPoint in_bar = bar ? bar->mapFrom(&w, at) : QPoint(-1, -1);
            if (bar && bar->rect().contains(in_bar)) {
                const auto part = bar->part_at(in_bar);
                if (maximize && maximize->geometry().contains(in_bar)) *result = HTMAXBUTTON; // Windows 11 offers its layouts there
                else if (part == TitleBar::Part::Icon) *result = HTSYSMENU;
                else if (part == TitleBar::Part::Empty) *result = HTCAPTION;
            }
            return true;
        }
        case WM_NCMOUSEMOVE: {
            if (!maximize) break;
            const bool over = m->wParam == HTMAXBUTTON && !blocked;
            maximize->set_native(over, over && maximize->native_pressed());
            TRACKMOUSEEVENT leave{sizeof(TRACKMOUSEEVENT), TME_LEAVE | TME_NONCLIENT, m->hwnd, 0};
            TrackMouseEvent(&leave);
            break;
        }
        case WM_NCMOUSELEAVE:
        case WM_MOUSEMOVE:
            if (maximize) maximize->set_native(false, false);
            break;
        case WM_NCLBUTTONDOWN:
        case WM_NCLBUTTONDBLCLK:
            if (!maximize || m->wParam != HTMAXBUTTON) break;
            if (!blocked) maximize->set_native(true, true);
            *result = 0;
            return true;
        case WM_NCLBUTTONUP:
            if (!maximize || m->wParam != HTMAXBUTTON) break;
            if (maximize->native_pressed()) {
                maximize->set_native(false, false);
                maximize->click();
            }
            *result = 0;
            return true;
        default: break;
    }
    return false;
}

} // namespace
#endif

// --- Window --------------------------------------------------------------------------------------------------------------

Window::Window(QWidget* parent) : QMainWindow(parent) {
#ifdef Q_OS_WIN
    if (native_windows()) setWindowFlag(Qt::FramelessWindowHint);
    bar_ = new TitleBar(this, TitleBar::Kind::Window);
    menus_ = bar_->menus();
    setMenuWidget(bar_);
    connect(bar_->maximize_button(), &QAbstractButton::clicked, this, [this] { set_maximized(!isMaximized()); });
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

// Saved by an earlier version behind what Qt saves for the normal place of a maximized window.
static const QByteArray kMaximized = "maximized";
static const QByteArray kPlace = "place ";

QByteArray place_bytes(const WindowPlace& place) {
    const QRect& r = place.normal;
    return kPlace + QString("%1 %2 %3 %4 %5").arg(r.x()).arg(r.y()).arg(r.width()).arg(r.height()).arg(place.maximized ? 1 : 0).toLatin1();
}

std::optional<WindowPlace> read_place(const QByteArray& bytes) {
    if (!bytes.startsWith(kPlace)) return std::nullopt;
    const auto parts = bytes.mid(kPlace.size()).split(' ');
    if (parts.size() != 5) return std::nullopt;
    int n[5];
    for (int i = 0; i < 5; ++i) {
        bool ok = false;
        n[i] = parts[i].toInt(&ok);
        if (!ok) return std::nullopt;
    }
    if (n[2] <= 0 || n[3] <= 0) return std::nullopt;
    return WindowPlace{{n[0], n[1], n[2], n[3]}, n[4] != 0};
}

QRect fit_on_screens(QRect place, const QList<QRect>& screens) {
    if (screens.isEmpty()) return place;
    const auto on_a_screen = [&](QPoint p) { return std::any_of(screens.begin(), screens.end(), [p](const QRect& s) { return s.contains(p); }); };
    if (on_a_screen(place.topLeft()) && on_a_screen(place.topRight()) && on_a_screen(place.bottomLeft()) && on_a_screen(place.bottomRight())) return place;
    const QRect* best = &screens.front();
    long long most = -1;
    for (const QRect& s : screens) {
        const QRect both = s.intersected(place);
        const long long area = both.isEmpty() ? 0 : static_cast<long long>(both.width()) * both.height();
        if (area > most) {
            most = area;
            best = &s;
        }
    }
    place.setSize(place.size().boundedTo(best->size()));
    place.moveLeft(std::clamp(place.left(), best->left(), best->right() - place.width() + 1));
    place.moveTop(std::clamp(place.top(), best->top(), best->bottom() - place.height() + 1));
    return place;
}

// Qt's own saveGeometry() and restoreGeometry() count on a frame from Windows above the window. This one has none, so Qt would
// move it down by the height of that frame each time it opens.
QByteArray Window::save_place() const {
#ifdef Q_OS_WIN
    if (native_windows()) return place_bytes({(isMaximized() || isMinimized()) && normal_.isValid() ? normal_ : geometry(), isMaximized()});
#endif
    return saveGeometry();
}

void Window::restore_place(const QByteArray& saved) {
    if (const auto place = read_place(saved)) {
        QList<QRect> screens;
        for (const QScreen* s : QGuiApplication::screens()) screens.push_back(s->availableGeometry());
        setGeometry(fit_on_screens(place->normal, screens));
        if (place->maximized) set_maximized(true);
        return;
    }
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
            if (bar_) bar_->refresh();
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
            if (bar_ && native_windows() && internalWinId()) keep_native(reinterpret_cast<HWND>(internalWinId()), false);
            break;
#endif
        default: break;
    }
    return done;
}

bool Window::nativeEvent(const QByteArray& type, void* message, qintptr* result) {
#ifdef Q_OS_WIN
    const MSG* m = static_cast<MSG*>(message);
    if (bar_ && native_windows() && internalWinId() && m->hwnd == reinterpret_cast<HWND>(internalWinId()) && answer(*this, bar_, m, result)) return true;
#endif
    return QMainWindow::nativeEvent(type, message, result);
}

// --- Dialogs ---------------------------------------------------------------------------------------------------------------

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

TitleBar* bar_of(const QWidget* dialog) { return dialog->findChild<TitleBar*>(QString(), Qt::FindDirectChildrenOnly); }

/// Watches every window of the program, because Qt makes some itself, such as message boxes.
class Frames : public QObject, public QAbstractNativeEventFilter {
public:
    using QObject::QObject;

    bool eventFilter(QObject* object, QEvent* event) override {
        if (!object->isWidgetType()) return false;
        auto* w = static_cast<QWidget*>(object);
        if (!w->isWindow()) return false;
        const bool dialog = w->windowType() == Qt::Dialog;
        switch (event->type()) {
            case QEvent::WindowTitleChange:
                // The first time, it has no window of Windows yet. It can only lose its frame then.
                if (dialog && native_windows() && !w->testAttribute(Qt::WA_WState_Created)) w->setWindowFlag(Qt::FramelessWindowHint);
                [[fallthrough]];
            case QEvent::WindowActivate:
            case QEvent::WindowDeactivate:
                if (auto* bar = dialog ? bar_of(w) : nullptr) bar->refresh();
                break;
            case QEvent::WinIdChange:
                if (dialog && ours(w) && w->internalWinId()) keep_native(reinterpret_cast<HWND>(w->internalWinId()), true);
                break;
            case QEvent::Polish: // before it gets its size
                if (dialog) add_bar(w);
                break;
            case QEvent::Show:
                if (dialog) add_bar(w);
                if (native_windows()) color_frame(w);
                break;
            default: break;
        }
        return false;
    }

    bool nativeEventFilter(const QByteArray&, void* message, qintptr* result) override {
        const MSG* m = static_cast<MSG*>(message);
        if (m->message != WM_NCCALCSIZE && m->message != WM_NCHITTEST) return false; // it has no button to maximize
        const QWidget* w = QWidget::find(reinterpret_cast<WId>(m->hwnd));
        return w && w->isWindow() && w->windowType() == Qt::Dialog && ours(w) && answer(*w, bar_of(w), m, result);
    }

private:
    static bool ours(const QWidget* w) { return native_windows() && w->windowFlags().testFlag(Qt::FramelessWindowHint); }

    static void add_bar(QWidget* w) {
        // The dialogs for files belong to Windows.
        if (!w->layout() || w->layout()->menuBar() || w->testAttribute(Qt::WA_DontShowOnScreen) || (native_windows() && !ours(w))) return;
        w->layout()->setMenuBar(new TitleBar(w, TitleBar::Kind::Dialog));
        if (w->testAttribute(Qt::WA_Resized)) w->resize(w->width(), w->height() + kHeight); // it asked for that much below the bar
    }
};

} // namespace
#endif

void use_own_title_bars() {
#ifdef Q_OS_WIN
    auto* frames = new Frames(qApp);
    qApp->installEventFilter(frames);
    if (!native_windows()) return;
    qApp->installNativeEventFilter(frames);
    QObject::connect(&ThemeManager::instance(), &ThemeManager::changed, qApp, [] {
        for (const QWidget* w : QApplication::topLevelWidgets()) color_frame(w);
    });
#endif
}

} // namespace vail::app
