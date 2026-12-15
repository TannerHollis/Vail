#include "script_host.hpp"

#include <QApplication>
#include <QDir>
#include <QFileInfo>
#include <QJsonDocument>
#include <QSettings>
#include <QStandardPaths>
#include <QVersionNumber>

#include <algorithm>

namespace vale::app {

namespace {

constexpr int kStopPatience = 1500; // ms before a script that ignores Stop is ended by force

/// The folder that holds the vale package.
QString package_folder() {
    const QString chosen = qEnvironmentVariable("VALE_PYTHON_PACKAGE");
    return chosen.isEmpty() ? QDir(QCoreApplication::applicationDirPath()).filePath("python") : chosen;
}

} // namespace

ScriptHost::ScriptHost(Document& doc, Answer answer, QObject* parent) : QObject(parent), doc_(doc), answer_(std::move(answer)) {
    retry_.setSingleShot(true);
    retry_.setInterval(50);
    connect(&retry_, &QTimer::timeout, this, &ScriptHost::answer_next);
    stop_timer_.setSingleShot(true);
    stop_timer_.setInterval(kStopPatience);
    connect(&stop_timer_, &QTimer::timeout, this, [this] {
        if (!running_) return;
        end_process();
        emit output(tr("The script did not respond, so Python was ended. Its variables are gone.\n"), true);
        finish(Status::Stopped);
    });
}

ScriptHost::~ScriptHost() { end_process(); }

std::vector<PythonInstall> ScriptHost::installed() {
    struct Found {
        PythonInstall install;
        QVersionNumber version;
        bool plots;
    };
    std::vector<Found> found;
#ifdef Q_OS_WIN
    for (const char* root : {"HKEY_CURRENT_USER\\Software\\Python", "HKEY_LOCAL_MACHINE\\Software\\Python"}) {
        QSettings registry(root, QSettings::NativeFormat);
        for (const QString& company : registry.childGroups()) {
            if (company == "PyLauncher") continue;
            registry.beginGroup(company);
            for (const QString& tag : registry.childGroups()) {
                const auto version = QVersionNumber::fromString(registry.value(tag + "/SysVersion").toString());
                QString path = registry.value(tag + "/InstallPath/ExecutablePath").toString();
                if (path.isEmpty()) path = QDir(registry.value(tag + "/InstallPath/.").toString()).filePath("python.exe");
                // Free-threaded builds (3.13t) cannot load the module.
                if (version < QVersionNumber(3, 10) || tag.endsWith('t') || !QFileInfo(path).isFile()) continue;
                const QDir packages(QFileInfo(path).dir().filePath("Lib/site-packages"));
                const bool plots = packages.exists("numpy") && packages.exists("matplotlib");
                const QString text = tr("Python %1").arg(version.toString()) + (plots ? tr(", with numpy and matplotlib") : QString());
                found.push_back({{QDir::toNativeSeparators(path), text}, version, plots});
            }
            registry.endGroup();
        }
    }
#else
    for (const char* name : {"python3", "python"}) {
        if (const QString path = QStandardPaths::findExecutable(name); !path.isEmpty()) found.push_back({{path, path}, {}, false});
    }
#endif
    std::stable_sort(found.begin(), found.end(), [](const Found& a, const Found& b) {
        return a.plots != b.plots ? a.plots : a.version > b.version;
    });
    std::vector<PythonInstall> result;
    for (const auto& f : found) {
        const auto same = [&f](const PythonInstall& i) { return i.path.compare(f.install.path, Qt::CaseInsensitive) == 0; };
        if (std::none_of(result.begin(), result.end(), same)) result.push_back(f.install);
    }
    return result;
}

QString ScriptHost::python() {
    if (const QString path = qEnvironmentVariable("VALE_PYTHON"); !path.isEmpty()) return path;
    if (const QString path = QSettings().value("python").toString(); QFileInfo(path).isFile()) return path;
    const auto all = installed();
    return all.empty() ? QString() : all.front().path;
}

void ScriptHost::choose(const QString& path) { QSettings().setValue("python", path); }

QJsonObject ScriptHost::study_message() const {
    return {{"text", QString::fromStdString(io::JsonModelIO::to_json_string(doc_.study()))},
            {"path", doc_.path().isEmpty() ? QJsonValue() : QJsonValue(doc_.path())},
            {"revision", doc_.revision()}};
}

void ScriptHost::run(const QString& name, const QString& path, const QString& code) {
    if (running_) return;
    end_process();
    if (!start_process(path.isEmpty() ? QString() : QFileInfo(path).absolutePath())) return;
    begin({{"do", "run"}, {"name", name}, {"path", path.isEmpty() ? QJsonValue() : QJsonValue(path)}, {"code", code}});
}

void ScriptHost::run_more(const QString& name, const QString& code, int first_line) {
    if (running_) return;
    if (!process_ && !start_process({})) return;
    begin({{"do", "console"}, {"name", name}, {"code", code}, {"first_line", first_line}});
}

void ScriptHost::begin(QJsonObject request) {
    running_ = true;
    stopping_ = false;
    if (python_revision_ != doc_.revision()) {
        request["study"] = study_message();
        python_revision_ = doc_.revision();
    }
    emit started();
    send(request);
}

bool ScriptHost::start_process(const QString& folder) {
    const auto fail = [this](const QString& why) {
        emit output(why + "\n", true);
        emit finished(Status::Failed, 0);
        return false;
    };
    const QString program = python();
    if (program.isEmpty()) return fail(tr("No Python 3.10 or later was found. Install one, or choose it in Script > Python."));
    if (!QFileInfo(QDir(package_folder()).filePath("vale/_host.py")).isFile()) {
        return fail(tr("The vale Python module is missing from %1.").arg(QDir::toNativeSeparators(package_folder())));
    }
    process_ = new QProcess(this);
    received_.clear();
    asked_.reset();
    python_revision_ = -1;
    process_->setWorkingDirectory(!folder.isEmpty() ? folder
                                  : !doc_.path().isEmpty() ? QFileInfo(doc_.path()).absolutePath() : QDir::homePath());
    connect(process_, &QProcess::readyReadStandardOutput, this, &ScriptHost::read);
    connect(process_, &QProcess::readyReadStandardError, this, [this] {
        emit output(QString::fromUtf8(process_->readAllStandardError()), true);
    });
    connect(process_, &QProcess::errorOccurred, this, [this, program](QProcess::ProcessError error) {
        if (error != QProcess::FailedToStart) return;
        end_process();
        emit output(tr("%1 could not be started. Choose another in Script > Python.\n").arg(program), true);
        finish(Status::Died);
    });
    connect(process_, &QProcess::finished, this, [this](int code) {
        end_process();
        if (!running_) return;
        emit output(tr("Python ended unexpectedly (code %1).\n").arg(code), true);
        finish(Status::Died);
    });
    // The package folder takes the place of the working folder on the search path, so a file there called
    // queue.py, say, cannot stand in for one of Python's own.
    process_->start(program, {"-X", "utf8", "-c", "import sys; sys.path[0] = sys.argv.pop(1); from vale._host import main; main()",
                              QDir::toNativeSeparators(package_folder())});
    return true;
}

void ScriptHost::end_process() {
    if (!process_) return;
    QProcess* ending = process_;
    process_ = nullptr;
    asked_.reset();
    retry_.stop();
    ending->disconnect(this);
    if (ending->state() != QProcess::NotRunning) {
        ending->kill();
        ending->waitForFinished(1000);
    }
    ending->deleteLater(); // this may be one of its own signals
}

void ScriptHost::stop() {
    if (!running_ || stopping_) return;
    stopping_ = true;
    send({{"do", "stop"}});
    stop_timer_.start();
}

void ScriptHost::send(const QJsonObject& message) {
    if (!process_) return;
    const QByteArray body = QJsonDocument(message).toJson(QJsonDocument::Compact);
    const auto size = static_cast<quint32>(body.size());
    char head[4];
    for (int i = 0; i < 4; ++i) head[i] = static_cast<char>((size >> (8 * i)) & 0xff);
    process_->write(head, 4);
    process_->write(body);
}

void ScriptHost::read() {
    received_ += process_->readAllStandardOutput();
    qsizetype at = 0;
    QProcess* const from = process_;
    while (received_.size() - at >= 4) {
        quint32 size = 0;
        for (int i = 0; i < 4; ++i) size |= static_cast<quint32>(static_cast<unsigned char>(received_[at + i])) << (8 * i);
        if (received_.size() - at - 4 < static_cast<qsizetype>(size)) break;
        const auto message = QJsonDocument::fromJson(received_.mid(at + 4, size)).object();
        at += 4 + static_cast<qsizetype>(size);
        receive(message);
        if (process_ != from) return; // the message led to another process
    }
    received_.remove(0, at);
}

void ScriptHost::receive(const QJsonObject& message) {
    const QString what = message["do"].toString();
    if (what == "output") {
        emit output(message["text"].toString(), message["error"].toBool());
    } else if (what == "ask") {
        asked_ = message;
        answer_next();
    } else if (what == "done") {
        python_revision_ = message["revision"].toInt(-1);
        const QString status = message["status"].toString();
        finish(status == "ok" ? Status::Finished : status == "stopped" ? Status::Stopped : Status::Failed, message["line"].toInt());
    }
}

void ScriptHost::answer_next() {
    if (!asked_) return;
    // An open dialog or a drag works on its own copy of the study, which would overwrite what the script changes now.
    if (QApplication::activeModalWidget() || QApplication::activePopupWidget() || QApplication::mouseButtons() != Qt::NoButton) {
        retry_.start();
        return;
    }
    const QJsonObject request = *asked_;
    asked_.reset();
    QJsonObject reply;
    try {
        reply = answer_(request);
    } catch (const std::exception& e) {
        reply = {{"error", QString::fromUtf8(e.what())}};
    }
    reply["do"] = "answer";
    reply["id"] = request["id"];
    send(reply);
}

void ScriptHost::finish(Status status, int line) {
    running_ = false;
    stopping_ = false;
    stop_timer_.stop();
    emit finished(status, line);
}

} // namespace vale::app
