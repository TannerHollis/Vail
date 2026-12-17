#include "main_window.hpp"
#include "theme.hpp"
#include "title_bar.hpp"

#include <QApplication>
#include <QSettings>

int main(int argc, char** argv) {
    QApplication app(argc, argv);
    QApplication::setOrganizationName("Vail");
    QApplication::setApplicationName("Vail");

    // Settings from when the name was misspelled.
    if (QSettings now; now.allKeys().isEmpty()) {
        const QSettings old("Vale", "Vale");
        for (const QString& key : old.allKeys()) now.setValue(key, old.value(key));
    }

    vail::app::ThemeManager::instance().apply(QSettings().value("theme").toString());
    QApplication::setWindowIcon(QIcon(":/icons/vail.svg"));

    vail::app::color_native_frames();

    vail::app::MainWindow window;
    window.show();
    window.restore_scripts();
    const QStringList args = QApplication::arguments();
    if (args.size() > 1) window.open_file(args.at(1));
    return QApplication::exec();
}
