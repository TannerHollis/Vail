#pragma once

#include <QPlainTextEdit>
#include <QTextDocument>
#include <QWidget>

#include <vector>

class QLabel;
class QLineEdit;
class QToolButton;

namespace vail::app {

/// Sets the font that code is shown in.
void use_code_font(QPlainTextEdit* edit);

/// Colors Python in an editor, following the theme.
void highlight_python(QTextDocument* document);

/// A mistake in a script, between two positions in its text.
struct ScriptProblem {
    int from;
    int to;
    QString text;
    bool error; // false for something that only looks wrong
};

/// An editor for Python: line numbers, automatic indentation, and brackets and quotes that close themselves.
/// Adapted from ScriptEdit in mgui Studio, which came from CodeBlockTextEdit in LogicElementsUI.
class ScriptEditor : public QPlainTextEdit {
    Q_OBJECT

public:
    explicit ScriptEditor(QWidget* parent = nullptr);

    /// Select a line, counting from 1, and scroll to it.
    void go_to_line(int line);
    /// Mark the line where the script failed, until the text changes. 0 removes the mark.
    void set_error_line(int line);
    [[nodiscard]] int error_line() const { return error_line_; }
    /// Underline mistakes found while typing. The marks move with the text.
    void set_problems(const std::vector<ScriptProblem>& problems);
    /// What is wrong at a position, or nothing.
    [[nodiscard]] QString problem_at(int position) const;
    /// Put # before every selected line, or take it away if they all have one.
    void toggle_comment();

    /// The selected lines, or the current one, and the number of the first. Common indentation is removed.
    [[nodiscard]] std::pair<QString, int> selected_code() const;

    // Used by the line number column.
    [[nodiscard]] int gutter_width() const;
    void paint_gutter(QPaintEvent* event);
    void gutter_pressed(int y);

signals:
    void find_requested(bool replace);
    void find_next_requested(bool backward);
    void go_to_line_requested();
    void escape_pressed();
    void run_requested();           // Ctrl+Enter
    void run_selection_requested(); // Shift+Enter

protected:
    bool event(QEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;

private:
    void update_margin();
    void update_marks();
    void new_line();
    void indent();
    void unindent();
    bool erase_indent_or_pair();
    bool close_pair(const QString& typed);
    bool step_over(const QString& typed);
    [[nodiscard]] int matching_bracket(int position) const;
    [[nodiscard]] std::pair<int, int> selected_blocks() const;

    QWidget* gutter_;
    int error_line_{0};
    struct Problem {
        QTextCursor where;
        QString text;
        bool error;
    };
    /// Nothing is marked while the cursor is on it: it may not be finished.
    [[nodiscard]] bool shown(const Problem& p) const;
    std::vector<Problem> problems_;
};

/// Find, replace and go to line, above an editor. Ctrl+F, Ctrl+H, Ctrl+G and F3 in the editor use it.
class FindBar : public QWidget {
    Q_OBJECT

public:
    enum class Mode { Find, Replace, Line };

    explicit FindBar(ScriptEditor* editor, QWidget* parent = nullptr);
    void open(Mode mode);
    void find_next(bool backward = false);
    bool replace_one();
    int replace_all(); // one undo step; returns how many

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    [[nodiscard]] QTextDocument::FindFlags flags(bool backward = false) const;
    void update_count();
    void leave();

    ScriptEditor* editor_;
    QLineEdit* find_;
    QLineEdit* replace_;
    QLineEdit* line_;
    QToolButton* match_case_;
    QToolButton* whole_word_;
    QLabel* count_;
    QWidget* find_row_;
    QWidget* replace_row_;
    QWidget* line_row_;
};

} // namespace vail::app
