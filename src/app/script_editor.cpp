#include "script_editor.hpp"

#include "theme.hpp"

#include <QHBoxLayout>
#include <QIntValidator>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QSet>
#include <QSettings>
#include <QSyntaxHighlighter>
#include <QTextBlock>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>

namespace vale::app {

namespace {

constexpr int kIndent = 4;
constexpr int kBracketReach = 50000; // characters searched for a matching bracket
const QString kOpening = QStringLiteral("([{");
const QString kClosing = QStringLiteral(")]}");

const ScriptColors& colors() { return ThemeManager::instance().current().script; }

bool is_word(QChar c) { return c.isLetterOrNumber() || c == '_'; }

QString indentation(const QString& line) {
    qsizetype n = 0;
    while (n < line.size() && (line[n] == ' ' || line[n] == '\t')) ++n;
    return line.left(n);
}

/// The line without a comment at its end. A # inside quotes is not a comment.
QString without_comment(const QString& line) {
    QChar quote;
    for (qsizetype i = 0; i < line.size(); ++i) {
        const QChar c = line[i];
        if (!quote.isNull()) {
            if (c == '\\') ++i;
            else if (c == quote) quote = {};
        } else if (c == '"' || c == '\'') {
            quote = c;
        } else if (c == '#') {
            return line.left(i);
        }
    }
    return line;
}

class PythonHighlighter : public QSyntaxHighlighter {
public:
    explicit PythonHighlighter(QTextDocument* document) : QSyntaxHighlighter(document) {
        connect(&ThemeManager::instance(), &ThemeManager::changed, this, &QSyntaxHighlighter::rehighlight);
    }

protected:
    // A block's state is 1 inside ''' and 2 inside """, so the next line knows it starts in a string.
    void highlightBlock(const QString& text) override {
        static const QSet<QString> keywords = {
            "False", "None", "True", "and", "as", "assert", "async", "await", "break", "class", "continue", "def", "del", "elif",
            "else", "except", "finally", "for", "from", "global", "if", "import", "in", "is", "lambda", "nonlocal", "not", "or",
            "pass", "raise", "return", "try", "while", "with", "yield"};
        static const QSet<QString> builtins = {
            "abs", "all", "any", "bool", "complex", "dict", "enumerate", "filter", "float", "getattr", "int", "isinstance", "len",
            "list", "map", "max", "min", "next", "open", "print", "range", "repr", "reversed", "round", "set", "setattr", "sorted",
            "str", "sum", "super", "tuple", "type", "zip", "Exception", "ValueError", "KeyError", "TypeError", "RuntimeError"};
        const ScriptColors& c = colors();
        const qsizetype size = text.size();
        const auto paint = [this](qsizetype from, qsizetype to, const QColor& color, bool italic = false) {
            QTextCharFormat f;
            f.setForeground(color);
            f.setFontItalic(italic);
            setFormat(static_cast<int>(from), static_cast<int>(to - from), f);
        };
        // Where a string ends; sets the state if it runs on to the next line.
        const auto string_end = [&](qsizetype from, const QString& quote) {
            for (qsizetype i = from; i < size; ++i) {
                if (text[i] == '\\') ++i;
                else if (QStringView(text).sliced(i).startsWith(quote)) return i + quote.size();
            }
            if (quote.size() == 3) setCurrentBlockState(quote[0] == '\'' ? 1 : 2);
            return size;
        };

        setCurrentBlockState(0);
        qsizetype i = 0;
        if (const int state = previousBlockState(); state == 1 || state == 2) {
            i = string_end(0, QString(3, state == 1 ? '\'' : '"'));
            paint(0, i, c.string);
        }
        bool defining = false; // the next word is the name of a function or class
        while (i < size) {
            const QChar ch = text[i];
            if (ch == '#') {
                paint(i, size, c.comment, true);
                return;
            }
            if (ch == '"' || ch == '\'') {
                const QString triple(3, ch);
                const bool is_triple = QStringView(text).sliced(i).startsWith(triple);
                const qsizetype end = is_triple ? string_end(i + 3, triple) : string_end(i + 1, QString(ch));
                paint(i, end, c.string);
                i = end;
            } else if (ch.isDigit() || (ch == '.' && i + 1 < size && text[i + 1].isDigit())) {
                qsizetype end = i + 1;
                while (end < size && (is_word(text[end]) || text[end] == '.' ||
                                      ((text[end] == '+' || text[end] == '-') && text[end - 1].toLower() == 'e' && !text.mid(i, 2).startsWith("0x")))) ++end;
                paint(i, end, c.number);
                i = end;
            } else if (is_word(ch)) {
                qsizetype end = i + 1;
                while (end < size && is_word(text[end])) ++end;
                const QString word = text.mid(i, end - i);
                const bool member = i > 0 && text[i - 1] == '.';
                if (end < size && (text[end] == '"' || text[end] == '\'') && word.size() <= 2 &&
                    std::all_of(word.begin(), word.end(), [](QChar p) { return QStringLiteral("rbfuRBFU").contains(p); })) {
                    paint(i, end, c.string); // the prefix of a string, as in f"..."
                } else if (defining) {
                    paint(i, end, c.definition);
                } else if (!member && keywords.contains(word)) {
                    paint(i, end, c.keyword);
                } else if (!member && builtins.contains(word)) {
                    paint(i, end, c.builtin);
                }
                defining = word == "def" || word == "class";
                i = end;
            } else if (ch == '@' && text.left(i).trimmed().isEmpty()) {
                qsizetype end = i + 1;
                while (end < size && (is_word(text[end]) || text[end] == '.')) ++end;
                paint(i, end, c.definition);
                i = end;
            } else {
                ++i;
            }
        }
    }
};

/// The line number column: a child widget that the editor leaves room for.
class Gutter : public QWidget {
public:
    explicit Gutter(ScriptEditor* editor) : QWidget(editor), editor_(editor) {}

protected:
    void paintEvent(QPaintEvent* event) override { editor_->paint_gutter(event); }
    void mousePressEvent(QMouseEvent* event) override { editor_->gutter_pressed(event->pos().y()); }

private:
    ScriptEditor* editor_;
};

} // namespace

void use_code_font(QPlainTextEdit* edit) {
    QFont font;
    font.setFamilies({"Cascadia Mono", "Consolas", "Menlo", "DejaVu Sans Mono", "monospace"});
    font.setStyleHint(QFont::Monospace);
    font.setPointSizeF(std::clamp(QSettings().value("script_font_size", 10.0).toDouble(), 6.0, 32.0));
    edit->setFont(font);
    edit->setTabStopDistance(QFontMetricsF(font).horizontalAdvance(' ') * kIndent);
}

void highlight_python(QTextDocument* document) { new PythonHighlighter(document); }

ScriptEditor::ScriptEditor(QWidget* parent) : QPlainTextEdit(parent), gutter_(new Gutter(this)) {
    setObjectName("code");
    setFrameShape(QFrame::NoFrame);
    setLineWrapMode(NoWrap);
    use_code_font(this);
    highlight_python(document());
    connect(this, &QPlainTextEdit::blockCountChanged, this, &ScriptEditor::update_margin);
    connect(this, &QPlainTextEdit::updateRequest, this, [this](const QRect& area, int dy) {
        if (dy) gutter_->scroll(0, dy);
        else gutter_->update(0, area.y(), gutter_->width(), area.height());
    });
    connect(this, &QPlainTextEdit::cursorPositionChanged, this, &ScriptEditor::update_marks);
    connect(document(), &QTextDocument::contentsChange, this, [this](int, int removed, int added) {
        if (removed || added) error_line_ = 0; // highlighting alone reports no change here
    });
    connect(&ThemeManager::instance(), &ThemeManager::changed, this, &ScriptEditor::update_marks);
    update_margin();
    update_marks();
}

// --- Line numbers ----------------------------------------------------------

int ScriptEditor::gutter_width() const {
    const int digits = std::max<int>(2, static_cast<int>(QString::number(blockCount()).size()));
    return 22 + fontMetrics().horizontalAdvance('9') * digits;
}

void ScriptEditor::update_margin() {
    setViewportMargins(gutter_width(), 0, 0, 0);
    const QRect r = contentsRect();
    gutter_->setGeometry(r.left(), r.top(), gutter_width(), r.height());
}

void ScriptEditor::resizeEvent(QResizeEvent* event) {
    QPlainTextEdit::resizeEvent(event);
    update_margin();
}

void ScriptEditor::paint_gutter(QPaintEvent* event) {
    const Theme& t = ThemeManager::instance().current();
    QPainter p(gutter_);
    p.fillRect(event->rect(), t.script.background);
    const int current = textCursor().blockNumber();
    const int height = fontMetrics().height();
    for (QTextBlock b = firstVisibleBlock(); b.isValid(); b = b.next()) {
        const int top = qRound(blockBoundingGeometry(b).translated(contentOffset()).top());
        if (top > event->rect().bottom()) break;
        const bool failed = b.blockNumber() + 1 == error_line_;
        const auto problem = std::find_if(problems_.begin(), problems_.end(), [this, &b](const Problem& x) {
            return shown(x) && b.contains(x.where.selectionStart());
        });
        if (failed || problem != problems_.end()) {
            p.setRenderHint(QPainter::Antialiasing);
            p.setPen(Qt::NoPen);
            p.setBrush(failed || problem->error ? t.script.error : t.script.warning);
            p.drawEllipse(QPointF(8.0, top + 0.5 * height), 3.0, 3.0);
        }
        p.setPen(failed ? t.script.error : b.blockNumber() == current ? t.text : t.script.line_number);
        p.setFont(font());
        p.drawText(0, top, gutter_->width() - 10, height, Qt::AlignRight | Qt::AlignVCenter, QString::number(b.blockNumber() + 1));
    }
}

void ScriptEditor::gutter_pressed(int y) {
    go_to_line(cursorForPosition(QPoint(0, y)).blockNumber() + 1);
    setFocus();
}

void ScriptEditor::go_to_line(int line) {
    QTextCursor c(document()->findBlockByNumber(std::clamp(line, 1, blockCount()) - 1));
    c.movePosition(QTextCursor::EndOfBlock, QTextCursor::KeepAnchor);
    setTextCursor(c);
    centerCursor();
}

// --- Marks -----------------------------------------------------------------

void ScriptEditor::set_error_line(int line) {
    error_line_ = line;
    if (line > 0) {
        setTextCursor(QTextCursor(document()->findBlockByNumber(std::clamp(line, 1, blockCount()) - 1)));
        ensureCursorVisible();
    }
    update_marks();
}

void ScriptEditor::set_problems(const std::vector<ScriptProblem>& problems) {
    problems_.clear();
    for (const ScriptProblem& p : problems) {
        QTextCursor where(document());
        const int last = document()->characterCount() - 1;
        where.setPosition(std::clamp(p.from, 0, last));
        where.setPosition(std::clamp(p.to, 0, last), QTextCursor::KeepAnchor);
        // At the end of a line there is nothing to underline, so take the character before.
        if (!where.hasSelection()) where.movePosition(QTextCursor::Left, QTextCursor::KeepAnchor);
        problems_.push_back({where, p.text, p.error});
    }
    update_marks();
}

bool ScriptEditor::shown(const Problem& p) const {
    const int at = textCursor().position();
    return p.where.hasSelection() && (at < p.where.selectionStart() || at > p.where.selectionEnd());
}

QString ScriptEditor::problem_at(int position) const {
    for (const Problem& p : problems_) {
        if (p.where.hasSelection() && p.where.selectionStart() <= position && position <= p.where.selectionEnd()) return p.text;
    }
    return {};
}

void ScriptEditor::update_marks() {
    const ScriptColors& c = colors();
    QList<QTextEdit::ExtraSelection> marks;
    QTextEdit::ExtraSelection line;
    line.format.setBackground(c.current_line);
    line.format.setProperty(QTextFormat::FullWidthSelection, true);
    line.cursor = textCursor();
    line.cursor.clearSelection();
    marks << line;
    for (const int at : {textCursor().position(), textCursor().position() - 1}) {
        const int other = matching_bracket(at);
        if (other < 0) continue;
        for (const int p : {at, other}) {
            QTextEdit::ExtraSelection bracket;
            bracket.format.setBackground(c.bracket);
            bracket.cursor = QTextCursor(document());
            bracket.cursor.setPosition(p);
            bracket.cursor.setPosition(p + 1, QTextCursor::KeepAnchor);
            marks << bracket;
        }
        break;
    }
    if (const QTextBlock b = document()->findBlockByNumber(error_line_ - 1); error_line_ > 0 && b.isValid()) {
        QTextEdit::ExtraSelection failed;
        failed.format.setUnderlineStyle(QTextCharFormat::WaveUnderline);
        failed.format.setUnderlineColor(c.error);
        failed.cursor = QTextCursor(b);
        failed.cursor.setPosition(b.position() + static_cast<int>(indentation(b.text()).size()));
        failed.cursor.movePosition(QTextCursor::EndOfBlock, QTextCursor::KeepAnchor);
        marks << failed;
    }
    for (const Problem& p : problems_) {
        if (!shown(p)) continue;
        QTextEdit::ExtraSelection mark;
        mark.format.setUnderlineStyle(QTextCharFormat::WaveUnderline);
        mark.format.setUnderlineColor(p.error ? c.error : c.warning);
        mark.cursor = p.where;
        marks << mark;
    }
    setExtraSelections(marks);
    gutter_->update();
}

/// Position of the bracket that pairs with the one at `position`, or -1.
int ScriptEditor::matching_bracket(int position) const {
    if (position < 0 || position >= document()->characterCount()) return -1;
    const QChar ch = document()->characterAt(position);
    const bool forward = kOpening.contains(ch);
    const qsizetype kind = forward ? kOpening.indexOf(ch) : kClosing.indexOf(ch);
    if (kind < 0) return -1;
    const QChar other = forward ? kClosing[kind] : kOpening[kind];
    const int end = document()->characterCount();
    int depth = 0;
    for (int i = position, n = 0; i >= 0 && i < end && n < kBracketReach; i += forward ? 1 : -1, ++n) {
        const QChar c = document()->characterAt(i);
        if (c == ch) ++depth;
        else if (c == other && --depth == 0) return i;
    }
    return -1;
}

// --- Keys ------------------------------------------------------------------

bool ScriptEditor::event(QEvent* event) {
    if (event->type() == QEvent::ShortcutOverride) {
        auto* key = static_cast<QKeyEvent*>(event);
        const bool ctrl = key->modifiers() & Qt::ControlModifier;
        // These mean something here that differs from their meaning in the rest of the window.
        if (key->key() == Qt::Key_F3 || (ctrl && (key->key() == Qt::Key_F || key->key() == Qt::Key_H || key->key() == Qt::Key_G ||
                                                  key->key() == Qt::Key_Slash))) {
            event->accept();
            return true;
        }
        if ((key->key() == Qt::Key_Return || key->key() == Qt::Key_Enter) && key->modifiers() & (Qt::ShiftModifier | Qt::ControlModifier)) {
            event->accept();
            return true;
        }
    }
    return QPlainTextEdit::event(event);
}

void ScriptEditor::keyPressEvent(QKeyEvent* event) {
    if ((event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) && event->modifiers() & (Qt::ShiftModifier | Qt::ControlModifier)) {
        // Handled here, so that these can never reach the text, where they would replace what is selected.
        if (event->modifiers() & Qt::ControlModifier) emit run_requested();
        else emit run_selection_requested();
        return;
    }
    if (event->modifiers() & Qt::ControlModifier) {
        switch (event->key()) {
            case Qt::Key_F: emit find_requested(false); return;
            case Qt::Key_H: emit find_requested(true); return;
            case Qt::Key_G: emit go_to_line_requested(); return;
            case Qt::Key_Slash: toggle_comment(); return;
            default: break;
        }
    } else if (isReadOnly() && event->key() != Qt::Key_F3 && event->key() != Qt::Key_Escape) {
        QPlainTextEdit::keyPressEvent(event);
        return;
    } else {
        switch (event->key()) {
            case Qt::Key_F3: emit find_next_requested(event->modifiers() & Qt::ShiftModifier); return;
            case Qt::Key_Escape: emit escape_pressed(); return;
            case Qt::Key_Return:
            case Qt::Key_Enter: new_line(); return;
            case Qt::Key_Tab: indent(); return;
            case Qt::Key_Backtab: unindent(); return;
            case Qt::Key_Backspace:
                if (erase_indent_or_pair()) return;
                break;
            default:
                if (step_over(event->text()) || close_pair(event->text())) return;
                break;
        }
    }
    QPlainTextEdit::keyPressEvent(event);
}

void ScriptEditor::wheelEvent(QWheelEvent* event) {
    if (!(event->modifiers() & Qt::ControlModifier)) {
        QPlainTextEdit::wheelEvent(event);
        return;
    }
    const double size = std::clamp(font().pointSizeF() + (event->angleDelta().y() > 0 ? 1.0 : -1.0), 6.0, 32.0);
    QSettings().setValue("script_font_size", size);
    use_code_font(this);
    update_margin();
    event->accept();
}

/// Keep the indentation, add a level after a colon or an open bracket, and drop one after a statement that leaves the block.
void ScriptEditor::new_line() {
    QTextCursor c = textCursor();
    c.beginEditBlock();
    c.removeSelectedText();
    const QString line = c.block().text();
    const QString before = line.left(c.positionInBlock());
    const QString after = line.mid(c.positionInBlock());
    const QString code = without_comment(before).trimmed();
    QString lead = indentation(before);
    const bool opened = !code.isEmpty() && kOpening.contains(code.back());
    if (opened && !after.isEmpty() && kClosing.contains(after.front())) {
        // Between a pair of brackets, the closing one moves to a line of its own.
        c.insertText("\n" + lead + QString(kIndent, ' ') + "\n" + lead);
        c.movePosition(QTextCursor::PreviousBlock);
        c.movePosition(QTextCursor::EndOfBlock);
    } else {
        const QString first_word = code.section(' ', 0, 0);
        if (opened || code.endsWith(':')) lead += QString(kIndent, ' ');
        else if (QStringList{"return", "pass", "break", "continue", "raise"}.contains(first_word) && after.trimmed().isEmpty()) lead.chop(kIndent);
        c.insertText("\n" + lead);
    }
    c.endEditBlock();
    setTextCursor(c);
    ensureCursorVisible();
}

std::pair<int, int> ScriptEditor::selected_blocks() const {
    const QTextCursor c = textCursor();
    const int first = document()->findBlock(c.selectionStart()).blockNumber();
    const QTextBlock end = document()->findBlock(c.selectionEnd());
    // A selection that ends at the start of a line does not include that line.
    const bool beyond = c.hasSelection() && end.blockNumber() > first && c.selectionEnd() == end.position();
    return {first, end.blockNumber() - (beyond ? 1 : 0)};
}

void ScriptEditor::indent() {
    QTextCursor c = textCursor();
    const auto [first, last] = selected_blocks();
    if (first == last && !c.selectedText().contains(QChar::ParagraphSeparator)) {
        c.insertText(QString(kIndent - c.positionInBlock() % kIndent, ' '));
        return;
    }
    c.beginEditBlock();
    for (int b = first; b <= last; ++b) {
        const QTextBlock block = document()->findBlockByNumber(b);
        if (!block.text().isEmpty()) QTextCursor(block).insertText(QString(kIndent, ' '));
    }
    c.endEditBlock();
}

void ScriptEditor::unindent() {
    const auto [first, last] = selected_blocks();
    QTextCursor edit = textCursor();
    edit.beginEditBlock();
    for (int b = first; b <= last; ++b) {
        QTextCursor line(document()->findBlockByNumber(b));
        const QString text = line.block().text();
        for (int n = 0; n < kIndent && n < text.size() && (text[n] == ' ' || (n == 0 && text[n] == '\t')); ++n) {
            line.deleteChar();
            if (text[n] == '\t') break;
        }
    }
    edit.endEditBlock();
}

void ScriptEditor::toggle_comment() {
    if (isReadOnly()) return;
    const auto [first, last] = selected_blocks();
    qsizetype depth = 1000;
    bool all = true;
    for (int b = first; b <= last; ++b) {
        const QString text = document()->findBlockByNumber(b).text();
        if (text.trimmed().isEmpty()) continue;
        depth = std::min(depth, indentation(text).size());
        all = all && text.trimmed().startsWith('#');
    }
    if (depth == 1000) return;
    QTextCursor edit = textCursor();
    edit.beginEditBlock();
    for (int b = first; b <= last; ++b) {
        const QTextBlock block = document()->findBlockByNumber(b);
        const QString text = block.text();
        if (text.trimmed().isEmpty()) continue;
        QTextCursor line(block);
        if (all) {
            const qsizetype at = indentation(text).size();
            line.setPosition(block.position() + static_cast<int>(at));
            line.deleteChar();
            if (text.mid(at + 1).startsWith(' ')) line.deleteChar();
        } else {
            line.setPosition(block.position() + static_cast<int>(depth));
            line.insertText("# ");
        }
    }
    edit.endEditBlock();
}

bool ScriptEditor::erase_indent_or_pair() {
    QTextCursor c = textCursor();
    if (c.hasSelection() || c.atBlockStart()) return false;
    const QString line = c.block().text();
    const int at = c.positionInBlock();
    if (at < line.size() && QStringList{"()", "[]", "{}", "\"\"", "''"}.contains(line.mid(at - 1, 2))) {
        c.beginEditBlock();
        c.deleteChar();
        c.deletePreviousChar();
        c.endEditBlock();
        return true;
    }
    const QString before = line.left(at);
    if (!before.trimmed().isEmpty() || before.contains('\t')) return false;
    c.movePosition(QTextCursor::Left, QTextCursor::KeepAnchor, (at - 1) % kIndent + 1);
    c.removeSelectedText();
    return true;
}

/// Typing a closing bracket or quote in front of the same one moves past it.
bool ScriptEditor::step_over(const QString& typed) {
    QTextCursor c = textCursor();
    if (typed.size() != 1 || c.hasSelection() || !QStringLiteral(")]}\"'").contains(typed)) return false;
    if (c.atBlockEnd() || document()->characterAt(c.position()) != typed[0]) return false;
    c.movePosition(QTextCursor::Right);
    setTextCursor(c);
    return true;
}

/// Typing an opening bracket or quote writes the pair. With text selected, it goes around the text.
bool ScriptEditor::close_pair(const QString& typed) {
    if (typed.size() != 1) return false;
    const QChar open = typed[0];
    const bool quote = open == '"' || open == '\'';
    const qsizetype kind = kOpening.indexOf(open);
    if (!quote && kind < 0) return false;
    const QChar close = quote ? open : kClosing[kind];
    QTextCursor c = textCursor();
    if (c.hasSelection()) {
        const int start = c.selectionStart();
        const QString inside = c.selectedText();
        c.insertText(open + inside + close);
        c.setPosition(start + 1);
        c.setPosition(start + 1 + static_cast<int>(inside.size()), QTextCursor::KeepAnchor);
        setTextCursor(c);
        return true;
    }
    const QString line = c.block().text();
    const int at = c.positionInBlock();
    if (at < line.size() && !line[at].isSpace() && !QStringLiteral(")]},:").contains(line[at])) return false;
    if (quote && at > 0) {
        // After a letter it ends a string or is an apostrophe, unless the letter is a prefix, as in f"".
        const bool prefix = QStringLiteral("fFrRbB").contains(line[at - 1]) && (at == 1 || !is_word(line[at - 2]));
        if (line[at - 1] == open || (is_word(line[at - 1]) && !prefix)) return false;
        // Nor inside a string or comment.
        const QString before = line.left(at);
        if (without_comment(before) != before || before.count(open) % 2 != 0) return false;
    }
    c.insertText(QString(open) + close);
    c.movePosition(QTextCursor::Left);
    setTextCursor(c);
    return true;
}

std::pair<QString, int> ScriptEditor::selected_code() const {
    const auto [first, last] = selected_blocks();
    QStringList lines;
    qsizetype common = 1000;
    for (int b = first; b <= last; ++b) {
        lines << document()->findBlockByNumber(b).text();
        if (!lines.back().trimmed().isEmpty()) common = std::min(common, indentation(lines.back()).size());
    }
    for (QString& line : lines) line = line.mid(std::min(common, indentation(line).size()));
    return {lines.join('\n'), first + 1};
}

// ---------------------------------------------------------------------------

FindBar::FindBar(ScriptEditor* editor, QWidget* parent)
    : QWidget(parent), editor_(editor), find_(new QLineEdit), replace_(new QLineEdit), line_(new QLineEdit),
      match_case_(new QToolButton), whole_word_(new QToolButton), count_(new QLabel),
      find_row_(new QWidget), replace_row_(new QWidget), line_row_(new QWidget) {
    const auto button = [this](const QString& text, const QString& tip, auto slot) {
        auto* b = new QPushButton(text);
        b->setToolTip(tip);
        b->setFocusPolicy(Qt::NoFocus);
        connect(b, &QPushButton::clicked, this, slot);
        return b;
    };
    const auto small = [](QToolButton* b, const QString& text, const QString& tip) {
        b->setText(text);
        b->setToolTip(tip);
        b->setAutoRaise(true);
        b->setFocusPolicy(Qt::NoFocus);
        return b;
    };
    const auto small_button = [this, small](const QString& text, const QString& tip, auto slot) {
        auto* b = small(new QToolButton, text, tip);
        connect(b, &QToolButton::clicked, this, slot);
        return b;
    };
    small(match_case_, "Aa", tr("Match case"))->setCheckable(true);
    small(whole_word_, tr("Word"), tr("Match whole words only"))->setCheckable(true);
    const auto row = [](QWidget* holder, std::initializer_list<QWidget*> widgets) {
        auto* layout = new QHBoxLayout(holder);
        layout->setContentsMargins(0, 0, 0, 0);
        for (QWidget* w : widgets) layout->addWidget(w, qobject_cast<QLineEdit*>(w) ? 1 : 0);
        return layout;
    };
    find_->setPlaceholderText(tr("Find"));
    replace_->setPlaceholderText(tr("Replace with"));
    line_->setPlaceholderText(tr("Go to line"));
    line_->setValidator(new QIntValidator(1, 10000000, line_));
    count_->setProperty("role", "muted");
    row(find_row_, {find_, count_, match_case_, whole_word_, small_button(QString::fromUtf8("\u2191"), tr("Previous match (Shift+F3)"), [this] { find_next(true); }),
                    small_button(QString::fromUtf8("\u2193"), tr("Next match (F3)"), [this] { find_next(); }),
                    small_button(QString::fromUtf8("\u2715"), tr("Close (Esc)"), [this] { leave(); })});
    row(replace_row_, {replace_, button(tr("Replace"), tr("Replace this match"), [this] { replace_one(); }),
                       button(tr("Replace All"), tr("Replace every match"), [this] { replace_all(); })});
    const auto go = [this] {
        editor_->go_to_line(line_->text().toInt());
        leave();
    };
    row(line_row_, {line_, button(tr("Go"), tr("Go to this line"), go)});
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(8, 6, 8, 6);
    layout->setSpacing(6);
    for (QWidget* w : {find_row_, replace_row_, line_row_}) layout->addWidget(w);

    connect(find_, &QLineEdit::textEdited, this, [this] {
        // Look again from the start of the current match, so it stays put while it still fits.
        QTextCursor c = editor_->textCursor();
        c.setPosition(c.selectionStart());
        editor_->setTextCursor(c);
        find_next();
        update_count();
    });
    connect(replace_, &QLineEdit::returnPressed, this, [this] { replace_one(); });
    connect(line_, &QLineEdit::returnPressed, this, go);
    for (QToolButton* box : {match_case_, whole_word_}) connect(box, &QToolButton::toggled, this, &FindBar::update_count);
    connect(editor_, &QPlainTextEdit::textChanged, this, [this] {
        if (isVisible()) update_count();
    });
    connect(editor_, &ScriptEditor::find_requested, this, [this](bool replace) { open(replace ? Mode::Replace : Mode::Find); });
    connect(editor_, &ScriptEditor::go_to_line_requested, this, [this] { open(Mode::Line); });
    connect(editor_, &ScriptEditor::find_next_requested, this, &FindBar::find_next);
    connect(editor_, &ScriptEditor::escape_pressed, this, &QWidget::hide);
    for (QLineEdit* edit : {find_, replace_, line_}) edit->installEventFilter(this);
    hide();
}

void FindBar::open(Mode mode) {
    find_row_->setVisible(mode != Mode::Line);
    replace_row_->setVisible(mode == Mode::Replace);
    line_row_->setVisible(mode == Mode::Line);
    show();
    if (mode == Mode::Line) {
        line_->setText(QString::number(editor_->textCursor().blockNumber() + 1));
        line_->setFocus();
        line_->selectAll();
        return;
    }
    const QString selected = editor_->textCursor().selectedText();
    if (!selected.isEmpty() && !selected.contains(QChar::ParagraphSeparator)) find_->setText(selected);
    find_->setFocus();
    find_->selectAll();
    update_count();
}

void FindBar::leave() {
    hide();
    editor_->setFocus();
}

QTextDocument::FindFlags FindBar::flags(bool backward) const {
    QTextDocument::FindFlags f;
    f.setFlag(QTextDocument::FindBackward, backward);
    f.setFlag(QTextDocument::FindCaseSensitively, match_case_->isChecked());
    f.setFlag(QTextDocument::FindWholeWords, whole_word_->isChecked());
    return f;
}

void FindBar::find_next(bool backward) {
    if (find_->text().isEmpty()) return;
    const QTextDocument* doc = editor_->document();
    QTextCursor found = doc->find(find_->text(), editor_->textCursor(), flags(backward));
    if (found.isNull()) { // go round
        QTextCursor edge(editor_->document());
        edge.movePosition(backward ? QTextCursor::End : QTextCursor::Start);
        found = doc->find(find_->text(), edge, flags(backward));
    }
    if (found.isNull()) return;
    editor_->setTextCursor(found);
    editor_->ensureCursorVisible();
}

void FindBar::update_count() {
    int n = 0;
    if (!find_->text().isEmpty()) {
        QTextCursor c(editor_->document());
        while (!(c = editor_->document()->find(find_->text(), c, flags())).isNull()) ++n;
    }
    count_->setText(find_->text().isEmpty() ? QString() : n == 0 ? tr("No matches") : n == 1 ? tr("1 match") : tr("%1 matches").arg(n));
}

bool FindBar::replace_one() {
    QTextCursor c = editor_->textCursor();
    const auto sensitivity = match_case_->isChecked() ? Qt::CaseSensitive : Qt::CaseInsensitive;
    const bool on_match = !editor_->isReadOnly() && !find_->text().isEmpty() && c.selectedText().compare(find_->text(), sensitivity) == 0;
    if (on_match) {
        c.insertText(replace_->text());
        editor_->setTextCursor(c);
    }
    find_next();
    return on_match;
}

int FindBar::replace_all() {
    if (find_->text().isEmpty() || editor_->isReadOnly()) return 0;
    QTextCursor edit(editor_->document());
    edit.beginEditBlock();
    int n = 0;
    QTextCursor c(editor_->document());
    while (!(c = editor_->document()->find(find_->text(), c, flags())).isNull()) {
        c.insertText(replace_->text());
        ++n;
    }
    edit.endEditBlock();
    return n;
}

bool FindBar::eventFilter(QObject* watched, QEvent* event) {
    if (event->type() == QEvent::KeyPress || event->type() == QEvent::ShortcutOverride) {
        auto* key = static_cast<QKeyEvent*>(event);
        const bool enter = key->key() == Qt::Key_Return || key->key() == Qt::Key_Enter;
        const bool next = key->key() == Qt::Key_F3 || (enter && watched == find_);
        if (key->key() == Qt::Key_Escape || next) {
            event->accept();
            if (event->type() == QEvent::ShortcutOverride) return true;
            if (next) find_next(key->modifiers() & Qt::ShiftModifier);
            else leave();
            return true;
        }
    }
    return QWidget::eventFilter(watched, event);
}

} // namespace vale::app
