#pragma once

#include <QMainWindow>

namespace vail::app {

/// A window of its own for one type of study, next to the main window. It has no parent: Windows would otherwise keep it
/// above the main window and leave it out of the taskbar. The main window makes and deletes it.
class StudyWindow : public QMainWindow {
    Q_OBJECT

public:
    /// `name` is what its size and position are saved under.
    StudyWindow(QString name, const QSize& size);

    /// Show it, or bring it to the front. Without focus, typing carries on where it was.
    void present(bool focus = true);
    void save_layout();
    /// Back to its first size, near another window.
    void reset_layout(const QWidget& near_to);
    /// To be called once everything is in it: what reset_layout() goes back to, then what was saved.
    void restore_layout();

protected:
    void closeEvent(QCloseEvent* event) override;

private:
    QString name_;
    QSize first_size_;
    QByteArray first_layout_;
};

} // namespace vail::app
