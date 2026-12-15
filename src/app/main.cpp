#include "main_window.hpp"

#include <QApplication>

int main(int argc, char** argv) {
    QApplication app(argc, argv);
    QApplication::setOrganizationName("Vale");
    QApplication::setApplicationName("Vale");

    vale::app::MainWindow window;
    window.show();
    const QStringList args = QApplication::arguments();
    if (args.size() > 1) window.open_file(args.at(1));
    return QApplication::exec();
}
