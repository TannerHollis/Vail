#pragma once

#include "script_editor.hpp"

#include <QDateTime>
#include <QTimer>
#include <QWidget>

#include <vector>

class QAction;
class QLabel;
class QTabWidget;
class QToolBar;

namespace vale::app {

/// One open script. Scripts are ordinary .py files, separate from the study.
class ScriptTab : public QWidget {
    Q_OBJECT

public:
    explicit ScriptTab(const QString& untitled_name, QWidget* parent = nullptr);

    [[nodiscard]] ScriptEditor* editor() const { return editor_; }
    [[nodiscard]] FindBar* find_bar() const { return find_; }
    [[nodiscard]] const QString& path() const { return path_; } // empty until it is saved
    [[nodiscard]] bool modified() const { return editor_->document()->isModified(); }
    /// File name for a tab.
    [[nodiscard]] QString title() const;
    /// What Python calls it in an error message.
    [[nodiscard]] QString python_name() const;

    /// Both throw std::runtime_error with a message for the user.
    void load(const QString& path);
    void store(const QString& path);
    /// The file was changed by another program since it was read or written here.
    [[nodiscard]] bool changed_on_disk() const;

private:
    ScriptEditor* editor_;
    FindBar* find_;
    QString untitled_name_;
    QString path_;
    QDateTime file_time_;
    bool windows_lines_{false};
};

/// The open scripts, in tabs.
class ScriptsPanel : public QWidget {
    Q_OBJECT

public:
    explicit ScriptsPanel(QWidget* parent = nullptr);
    void set_actions(const QList<QAction*>& actions);

    [[nodiscard]] ScriptTab* current() const;
    [[nodiscard]] std::vector<ScriptTab*> tabs() const;
    /// The open script that Python knows by this name, or null.
    [[nodiscard]] ScriptTab* find(const QString& python_name) const;

    ScriptTab* new_script();
    /// Open a file, or go to it if it is open already. Null if it cannot be read; the user is told unless `quiet`.
    ScriptTab* open(const QString& path, bool quiet = false);
    /// False if the user cancels or the file cannot be written.
    bool save(ScriptTab* tab);
    bool save_as(ScriptTab* tab);
    bool close(ScriptTab* tab);
    /// Offer to save every changed script. False if the user wants to stay.
    bool ready_to_close();
    /// Read again what another program changed, unless it was changed here too.
    void reload_changed();

signals:
    void current_changed();
    void added(vale::app::ScriptTab* tab);
    void run_requested();
    void run_selection_requested();

private:
    void add(ScriptTab* tab);
    void update_tab(ScriptTab* tab);
    bool offer_to_save(ScriptTab* tab);

    QToolBar* bar_;
    QTabWidget* tabs_;
    QLabel* empty_;
    int untitled_{0};
};

/// One line, or a few, of Python to run. Up and Down bring back earlier ones.
class ConsoleInput : public QPlainTextEdit {
    Q_OBJECT

public:
    explicit ConsoleInput(QWidget* parent = nullptr);

signals:
    void entered(const QString& code);

protected:
    bool event(QEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;

private:
    void fit();
    void recall(int step);

    QStringList history_;
    qsizetype at_{0};
};

/// What scripts print, with a console below it.
class OutputPanel : public QWidget {
    Q_OBJECT

public:
    enum class Style { Normal, Error, Note };

    explicit OutputPanel(QWidget* parent = nullptr);
    void append(const QString& text, Style style = Style::Normal);
    void clear();
    void set_running(bool running);
    [[nodiscard]] QString text(); // everything shown so far
    [[nodiscard]] ConsoleInput* console() const { return console_; }

signals:
    void entered(const QString& code);
    /// The user clicked a line of a traceback.
    void location_chosen(const QString& file, int line);

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    void show_pending();
    void recolor();

    QPlainTextEdit* text_;
    ConsoleInput* console_;
    std::vector<std::pair<QString, Style>> pending_;
    qsizetype pending_size_{0};
    QTimer timer_;
};

} // namespace vale::app
