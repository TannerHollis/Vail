#pragma once

#include "document.hpp"

#include <QByteArray>
#include <QJsonObject>
#include <QObject>
#include <QProcess>
#include <QTimer>

#include <functional>
#include <optional>
#include <vector>

namespace vale::app {

/// A Python installation that scripts can run in.
struct PythonInstall {
    QString path;
    QString name;
};

/// Runs scripts in a Python process of their own, and passes their requests to the window.
/// The other end, and the format of the messages, is python/vale/_host.py.
class ScriptHost : public QObject {
    Q_OBJECT

public:
    enum class Status { Finished, Failed, Stopped, Died };
    Q_ENUM(Status)

    /// Carries out one request from a script. A std::exception becomes an error in the script.
    using Answer = std::function<QJsonObject(const QJsonObject& request)>;

    ScriptHost(Document& doc, Answer answer, QObject* parent = nullptr);
    ~ScriptHost() override;

    /// Installed Pythons that can be used, best first.
    [[nodiscard]] static std::vector<PythonInstall> installed();
    /// The one the user chose, or else the best one. Empty if there is none.
    [[nodiscard]] static QString python();
    static void choose(const QString& path);
    /// The folder that holds the vale package.
    [[nodiscard]] static QString package_folder();

    /// Run a whole script in a fresh process. `path` is empty for one that was never saved.
    void run(const QString& name, const QString& path, const QString& code);
    /// Run code with the variables of the last script still there. `first_line` is where it stands in its script.
    void run_more(const QString& name, const QString& code, int first_line = 1);
    void stop();
    [[nodiscard]] bool running() const { return running_; }

    /// The study as scripts receive it.
    [[nodiscard]] QJsonObject study_message() const;

signals:
    void started();
    void output(const QString& text, bool error);
    /// `line` is where in the script an error happened, or 0.
    void finished(vale::app::ScriptHost::Status status, int line);

private:
    void begin(QJsonObject request);
    bool start_process(const QString& folder);
    void end_process();
    void send(const QJsonObject& message);
    void read();
    void receive(const QJsonObject& message);
    void answer_next();
    void finish(Status status, int line = 0);

    Document& doc_;
    Answer answer_;
    QProcess* process_{nullptr};
    QByteArray received_;
    std::optional<QJsonObject> asked_; // waiting until the user is not in the middle of something
    QTimer retry_;
    QTimer stop_timer_;
    bool running_{false};
    bool stopping_{false};
    int python_revision_{-1}; // which version of the study the process has
};

} // namespace vale::app
