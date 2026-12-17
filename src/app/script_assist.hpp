#pragma once

#include <QByteArray>
#include <QFrame>
#include <QJsonObject>
#include <QObject>
#include <QPointer>
#include <QProcess>
#include <QTimer>

#include <functional>
#include <map>
#include <vector>

class QKeyEvent;
class QLabel;
class QListWidget;
class QPlainTextEdit;

namespace vail::app {

class Document;

/// The process that knows what can be written next in a script. It reads scripts and never runs them.
/// The other end is python/vail/_assist.py. Without Python, requests are simply not answered.
class AssistHost : public QObject {
    Q_OBJECT

public:
    using Done = std::function<void(const QJsonObject& answer)>;

    explicit AssistHost(Document& doc, QObject* parent = nullptr);
    ~AssistHost() override;

    /// Ask something. Only the newest request of each kind is answered.
    void ask(const QString& what, QJsonObject request, Done done);
    /// Stop answering an earlier request of this kind.
    void forget(const QString& what) { waiting_.erase(what); }
    /// Start again with the next request, for example with another Python.
    void restart();
    /// Start now, so that the first request does not have to wait for it.
    void warm_up();

private:
    bool start();
    void read();

    struct Waiting {
        int id;
        Done done;
    };
    Document& doc_;
    QProcess* process_{nullptr};
    QByteArray received_;
    std::map<QString, Waiting> waiting_;
    QTimer patience_;
    int last_id_{0};
    int failures_{0};
    int study_revision_{-1};
};

/// Completion, parameter hints, hover help, go to definition and error marks for one editor.
/// The popups are adapted from ScriptAssist in mgui Studio.
class ScriptAssist : public QObject {
    Q_OBJECT

public:
    /// Text that comes before what is in the editor, and the file it is in, if any.
    struct Context {
        QString before;
        QString path;
    };
    using GetContext = std::function<Context()>;

    ScriptAssist(QPlainTextEdit* edit, AssistHost& host, GetContext context);

    /// Show what can be written at the cursor. `forced` is for Ctrl+Space, which shows everything.
    void complete(bool forced = false);
    void hint();
    void hide();
    void go_to_definition(int position);

    [[nodiscard]] bool list_visible() const { return list_->isVisible(); }
    [[nodiscard]] QStringList listed() const; // what the list shows now
    [[nodiscard]] QString hint_text() const;  // empty when hidden
    [[nodiscard]] QString description() const;

signals:
    /// `file` is empty for a place in this script. A `library` file is not the user's to change.
    void definition_found(const QString& file, int line, bool library);

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    struct Item {
        QString text;
        QString kind;
        QString detail;
        int index; // in the answer
    };

    [[nodiscard]] QJsonObject place(int position) const;
    /// The answer is dropped if the text or the cursor has changed by the time it comes.
    void ask_here(const QString& what, QJsonObject request, AssistHost::Done done);
    void after_typing();
    void after_moving();
    void check();
    void show_items(const QJsonObject& answer);
    bool narrow(); // the list to what has been typed; false if nothing is left
    void describe();
    void accept();
    void move(int rows);
    bool handle_key(QKeyEvent* key);
    void show_hint(const QJsonObject& answer);
    void show_help(int position, const QPoint& where);
    void fit_list();
    void put_beside(QWidget* popup, int position, bool above) const;
    void restyle();

    QPlainTextEdit* edit_;
    QPointer<AssistHost> host_; // it ends first when the window closes, and the editor still hides after that
    GetContext context_;
    QFrame* list_;
    QListWidget* rows_;
    QLabel* doc_;
    QLabel* hint_;
    QTimer check_timer_;
    QTimer describe_timer_;
    std::vector<Item> items_; // everything in the answer
    int start_{0};            // where the word being completed starts
    bool anywhere_{false};    // match the typed text anywhere in a name, not just at its start
    bool typed_{false};       // the text is changing because a key was typed
    bool wants_hint_{false}; // a bracket or comma was typed
    bool hinting_{false}; // a hint is shown or asked for, so it follows the cursor
};

} // namespace vail::app
