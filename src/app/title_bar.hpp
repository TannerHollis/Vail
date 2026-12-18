#pragma once

#include <QAbstractButton>
#include <QList>
#include <QMainWindow>
#include <QRect>

#include <optional>

class QMenuBar;

namespace vail::app {

/// Minimize, maximize, or close.
class CaptionButton : public QAbstractButton {
    Q_OBJECT

public:
    enum class Role { Minimize, Maximize, Close };
    CaptionButton(Role role, QWidget* parent);

    /// Windows keeps the mouse over the maximize button to itself, so the window says where it is.
    void set_native(bool hovered, bool pressed);
    [[nodiscard]] bool native_pressed() const { return pressed_; }
    [[nodiscard]] QSize sizeHint() const override { return {46, 34}; }

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    Role role_;
    bool hovered_{false};
    bool pressed_{false};
};

/// The icon, menus, title, and buttons at the top of a window, in the colors of the theme. That of a dialog has no menus, and only
/// a button to close it.
class TitleBar : public QWidget {
    Q_OBJECT

public:
    enum class Kind { Window, Dialog };
    TitleBar(QWidget* window, Kind kind);

    /// Null in a dialog, as is the button to maximize.
    [[nodiscard]] QMenuBar* menus() const { return menus_; }
    [[nodiscard]] CaptionButton* maximize_button() const { return maximize_; }
    /// Draw it again, after the window has changed.
    void refresh();

    enum class Part { Control, Icon, Empty };
    /// What is at a point of the bar. The window can be moved by its empty parts.
    [[nodiscard]] Part part_at(const QPoint& at) const;

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    [[nodiscard]] QRect icon_area() const;
    QMenuBar* menus_{nullptr};
    CaptionButton* minimize_{nullptr};
    CaptionButton* maximize_{nullptr};
    CaptionButton* close_;
};

/// A window with that bar in place of the one from Windows, which still moves, resizes, snaps, and shadows it. Elsewhere, it
/// is an ordinary window.
class Window : public QMainWindow {
    Q_OBJECT

public:
    explicit Window(QWidget* parent = nullptr);

    /// Instead of menuBar(), which would put a second one in place of the title bar.
    [[nodiscard]] QMenuBar* menus() const { return menus_; }
    [[nodiscard]] TitleBar* title_bar() const { return bar_; }
    /// Instead of showMaximized() and showNormal(). Without a frame, Qt only gives the window the size of the screen, and Windows
    /// would not know that it is maximized.
    void set_maximized(bool on);
    /// Instead of saveGeometry() and restoreGeometry(), for the same reason.
    [[nodiscard]] QByteArray save_place() const;
    void restore_place(const QByteArray& saved);

protected:
    bool event(QEvent* event) override;
    bool nativeEvent(const QByteArray& type, void* message, qintptr* result) override;

private:
    TitleBar* bar_{nullptr};
    QMenuBar* menus_;
    bool maximize_when_shown_{false};
    QRect normal_; // where it is when it isn't maximized
};

/// Where a window was, and whether it was maximized. `normal` is where it goes back to.
struct WindowPlace {
    QRect normal;
    bool maximized{false};
};
[[nodiscard]] QByteArray place_bytes(const WindowPlace& place);
/// Nothing if the bytes are in another format, such as that of saveGeometry().
[[nodiscard]] std::optional<WindowPlace> read_place(const QByteArray& bytes);
/// The same place if it is all on the screens, which are given by what windows can use of them. Otherwise the place moves onto the
/// screen that has the most of it, and shrinks to fit there.
[[nodiscard]] QRect fit_on_screens(QRect place, const QList<QRect>& screens);

/// Give every dialog and message box such a bar from now on. The title bars that Windows still draws, as for a floating panel, get the
/// colors of the theme, which needs Windows 11.
void use_own_title_bars();

} // namespace vail::app
