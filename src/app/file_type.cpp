#include "file_type.hpp"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QSettings>

#ifdef Q_OS_WIN
#include <windows.h>

#include <shlobj.h>
#endif

namespace vail::app {

bool take_file_type(const QString& root, const QString& program) {
    const QString type = "Vail.Study", mine = QString("\"%1\" \"%2\"").arg(QDir::toNativeSeparators(program), "%1");
    QSettings classes(root, QSettings::NativeFormat);
    const QString command = classes.value(type + "/shell/open/command/.").toString(), now = classes.value(".vail/.").toString();
    if (now == type && command == mine) return false;
    if (!now.isEmpty() && now != type) return false; // the user gave them to another program
    if (const QString other = command.section('"', 1, 1); now == type && QFileInfo::exists(other)) return false;
    classes.setValue(type + "/.", QCoreApplication::translate("FileType", "Vail study"));
    classes.setValue(type + "/DefaultIcon/.", QString("\"%1\",0").arg(QDir::toNativeSeparators(program)));
    classes.setValue(type + "/shell/open/command/.", mine);
    classes.setValue(".vail/.", type);
    classes.sync();
    return classes.status() == QSettings::NoError;
}

void take_file_type() {
#ifdef Q_OS_WIN
    if (take_file_type("HKEY_CURRENT_USER\\Software\\Classes", QCoreApplication::applicationFilePath())) SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr);
#endif
}

} // namespace vail::app
