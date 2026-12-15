#include "main_window.hpp"
#include "theme.hpp"

#include <QApplication>
#include <QSettings>

int main(int argc, char** argv) {
    QApplication app(argc, argv);
    QApplication::setOrganizationName("Vale");
    QApplication::setApplicationName("Vale");

    vale::app::ThemeManager::instance().apply(QSettings().value("theme").toString());
    QApplication::setWindowIcon(QIcon(":/icons/vale.svg"));

    vale::app::MainWindow window;
    window.show();
    window.restore_scripts();
    const QStringList args = QApplication::arguments();
    if (args.size() > 1) window.open_file(args.at(1));
    return QApplication::exec();
}
