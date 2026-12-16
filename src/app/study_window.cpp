#include "study_window.hpp"

#include <QCloseEvent>
#include <QSettings>
#include <QStatusBar>

namespace vale::app {

constexpr int kVersion = 3; // raise when panels are added or move

StudyWindow::StudyWindow(QString name, const QSize& size) : name_(std::move(name)), first_size_(size) {
    setObjectName(name_);
    resize(size);
    statusBar();
}

void StudyWindow::present(bool focus) {
    setAttribute(Qt::WA_ShowWithoutActivating, !focus);
    if (isMinimized()) setWindowState(windowState() & ~Qt::WindowMinimized);
    show();
    raise();
    if (focus) activateWindow();
}

void StudyWindow::save_layout() {
    QSettings().setValue(name_ + "_geometry", saveGeometry());
    QSettings().setValue(name_ + "_layout", saveState(kVersion));
}

void StudyWindow::restore_layout() {
    first_layout_ = saveState(kVersion);
    const QSettings settings;
    restoreGeometry(settings.value(name_ + "_geometry").toByteArray());
    restoreState(settings.value(name_ + "_layout").toByteArray(), kVersion);
}

void StudyWindow::reset_layout(const QWidget& near_to) {
    restoreState(first_layout_, kVersion);
    setWindowState(windowState() & ~(Qt::WindowMaximized | Qt::WindowFullScreen));
    resize(first_size_);
    move(near_to.pos() + QPoint(40, 40));
}

void StudyWindow::closeEvent(QCloseEvent* event) {
    save_layout();
    event->accept(); // it is only hidden, and opens again as it was
}

} // namespace vale::app
