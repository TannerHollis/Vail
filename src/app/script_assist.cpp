#include "script_assist.hpp"

#include "document.hpp"
#include "message_pipe.hpp"
#include "script_editor.hpp"
#include "script_host.hpp"
#include "theme.hpp"

#include <QDir>
#include <QFileInfo>
#include <QHelpEvent>
#include <QJsonArray>
#include <QKeyEvent>
#include <QLabel>
#include <QListWidget>
#include <QPainter>
#include <QPlainTextEdit>
#include <QScreen>
#include <QScrollBar>
#include <QStandardPaths>
#include <QStyledItemDelegate>
#include <QTextBlock>
#include <QToolTip>
#include <QVBoxLayout>

#include <algorithm>

namespace vail::app {

namespace {

constexpr int kPatience = 20000;    // ms before a request that got stuck ends the process
constexpr int kMostFailures = 3;    // then give up until the next restart()
constexpr int kCheckDelay = 600;    // ms after typing
constexpr int kRowsShown = 9;
constexpr int kKind = Qt::UserRole;
constexpr int kDetail = Qt::UserRole + 1;

bool is_word(QChar c) { return c.isLetterOrNumber() || c == '_'; }

// Python counts characters; Qt counts some of them, such as emoji, as two.
int to_python_column(const QString& line, int column) { return static_cast<int>(line.left(column).toUcs4().size()); }
int from_python_column(const QString& line, int column) {
    const auto points = line.toUcs4();
    return static_cast<int>(QString::fromUcs4(reinterpret_cast<const char32_t*>(points.constData()),
                                              std::clamp<qsizetype>(column, 0, points.size())).size());
}

/// Whether the cursor is inside a string that opened on this line.
bool in_string(const QString& before) {
    QChar quote;
    for (qsizetype i = 0; i < before.size(); ++i) {
        const QChar c = before[i];
        if (quote.isNull()) {
            if (c == '#') return false;
            if (c == '"' || c == '\'') quote = c;
        } else if (c == '\\') {
            ++i;
        } else if (c == quote) {
            quote = {};
        }
    }
    return !quote.isNull();
}

/// A letter that tells what a completion is, and its color.
std::pair<QString, QColor> glyph(const QString& kind) {
    const ScriptColors& c = ThemeManager::instance().current().script;
    if (kind == "method" || kind == "function") return {"f", c.builtin};
    if (kind == "class") return {"C", c.definition};
    if (kind == "module") return {"M", c.string};
    if (kind == "keyword") return {"k", c.keyword};
    if (kind == "argument" || kind == "param") return {"a", c.number};
    if (kind == "equipment") return {"e", c.definition};
    if (kind == "value") return {"=", c.string};
    return {"p", c.keyword};
}

class RowPainter : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;

    QSize sizeHint(const QStyleOptionViewItem& option, const QModelIndex&) const override { return {100, option.fontMetrics.height() + 6}; }

    void paint(QPainter* p, const QStyleOptionViewItem& option, const QModelIndex& index) const override {
        const Theme& t = ThemeManager::instance().current();
        p->save();
        if (option.state & QStyle::State_Selected) p->fillRect(option.rect, t.selection);
        const auto [letter, color] = glyph(index.data(kKind).toString());
        QRect r = option.rect.adjusted(8, 0, -8, 0);
        p->setFont(option.font);
        p->setPen(color);
        p->drawText(r, Qt::AlignVCenter | Qt::AlignLeft, letter);
        r.setLeft(r.left() + 20);
        p->setPen(t.text);
        const QString text = option.fontMetrics.elidedText(index.data().toString(), Qt::ElideRight, r.width());
        p->drawText(r, Qt::AlignVCenter | Qt::AlignLeft, text);
        r.setLeft(r.left() + option.fontMetrics.horizontalAdvance(text) + 16);
        p->setPen(t.muted);
        p->drawText(r, Qt::AlignVCenter | Qt::AlignRight, option.fontMetrics.elidedText(index.data(kDetail).toString(), Qt::ElideRight, r.width()));
        p->restore();
    }
};

} // namespace

// --- The process -----------------------------------------------------------

AssistHost::AssistHost(Document& doc, QObject* parent) : QObject(parent), doc_(doc) {
    patience_.setSingleShot(true);
    patience_.setInterval(kPatience);
    connect(&patience_, &QTimer::timeout, this, [this] {
        ++failures_;
        const int failures = failures_;
        restart();
        failures_ = failures;
    });
}

AssistHost::~AssistHost() { restart(); }

void AssistHost::restart() {
    failures_ = 0;
    study_revision_ = -1;
    received_.clear();
    waiting_.clear();
    patience_.stop();
    if (!process_) return;
    QProcess* ending = process_;
    process_ = nullptr;
    ending->disconnect(this);
    if (ending->state() != QProcess::NotRunning) {
        ending->kill();
        ending->waitForFinished(1000);
    }
    ending->deleteLater();
}

bool AssistHost::start() {
    if (process_) return true;
    const QString python = ScriptHost::python();
    const QDir package(ScriptHost::package_folder());
    const QString libraries = package.filePath("_libraries");
    if (failures_ >= kMostFailures || python.isEmpty() || !QFileInfo::exists(libraries)) return false;
    const QString cache = QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + "/completion";
    QDir().mkpath(cache);
    process_ = new QProcess(this);
    process_->setStandardErrorFile(QProcess::nullDevice());
    connect(process_, &QProcess::readyReadStandardOutput, this, &AssistHost::read);
    const auto lost = [this] {
        const int failures = failures_ + 1;
        restart();
        failures_ = failures;
    };
    connect(process_, &QProcess::finished, this, lost);
    connect(process_, &QProcess::errorOccurred, this, [lost](QProcess::ProcessError e) {
        if (e == QProcess::FailedToStart) lost();
    });
    process_->start(python, {"-X", "utf8", "-c", "import sys; sys.path[0] = sys.argv.pop(1); from vail._assist import main; main()",
                             QDir::toNativeSeparators(package.path()), QDir::toNativeSeparators(libraries), QDir::toNativeSeparators(cache)});
    return true;
}

void AssistHost::ask(const QString& what, QJsonObject request, Done done) {
    if (!start()) return;
    request["do"] = what;
    request["id"] = ++last_id_;
    if (study_revision_ != doc_.revision() && request.take("needs_study").toBool()) {
        request["study"] = QString::fromStdString(io::JsonModelIO::to_json_string(doc_.study()));
        study_revision_ = doc_.revision();
    }
    request.remove("needs_study");
    waiting_[what] = {last_id_, std::move(done)};
    process_->write(message_pipe::pack(request));
    if (!patience_.isActive()) patience_.start();
}

void AssistHost::warm_up() {
    const QString code = "import vail\nvail.study.";
    ask("complete", {{"code", code}, {"line", 2}, {"column", 11}, {"path", QJsonValue()}}, {});
}

void AssistHost::read() {
    received_ += process_->readAllStandardOutput();
    qsizetype at = 0;
    while (auto message = message_pipe::unpack(received_, at)) {
        patience_.stop();
        for (auto i = waiting_.begin(); i != waiting_.end(); ++i) {
            if (i->second.id != message->value("id").toInt()) continue;
            const Done done = std::move(i->second.done);
            waiting_.erase(i);
            if (done) done(*message);
            break;
        }
        if (!process_) return;
        if (!waiting_.empty() && !patience_.isActive()) patience_.start();
    }
    received_.remove(0, at);
}

// --- The editor ------------------------------------------------------------

ScriptAssist::ScriptAssist(QPlainTextEdit* edit, AssistHost& host, GetContext context)
    : QObject(edit), edit_(edit), host_(&host), context_(std::move(context)),
      // Windows of their own, so a small editor does not cut them off. They never take the keyboard.
      list_(new QFrame(edit, Qt::ToolTip | Qt::FramelessWindowHint)), rows_(new QListWidget), doc_(new QLabel),
      hint_(new QLabel(edit, Qt::ToolTip | Qt::FramelessWindowHint)) {
    for (QWidget* w : {static_cast<QWidget*>(list_), static_cast<QWidget*>(hint_)}) {
        w->setAttribute(Qt::WA_ShowWithoutActivating);
        w->setFocusPolicy(Qt::NoFocus);
        w->hide();
    }
    rows_->setFocusPolicy(Qt::NoFocus);
    rows_->setFrameShape(QFrame::NoFrame);
    rows_->setUniformItemSizes(true);
    rows_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    rows_->setItemDelegate(new RowPainter(rows_));
    doc_->setWordWrap(true);
    doc_->setTextFormat(Qt::RichText);
    doc_->setContentsMargins(8, 6, 8, 6);
    hint_->setWordWrap(true);
    hint_->setTextFormat(Qt::RichText);
    hint_->setContentsMargins(8, 5, 8, 5);
    auto* layout = new QVBoxLayout(list_);
    layout->setContentsMargins(1, 1, 1, 1);
    layout->setSpacing(0);
    layout->addWidget(rows_);
    layout->addWidget(doc_);

    edit_->installEventFilter(this);
    edit_->viewport()->installEventFilter(this);
    edit_->viewport()->setMouseTracking(true);
    connect(rows_, &QListWidget::currentRowChanged, this, [this] { describe_timer_.start(); });
    connect(rows_, &QListWidget::itemClicked, this, &ScriptAssist::accept);
    describe_timer_.setSingleShot(true);
    describe_timer_.setInterval(40);
    connect(&describe_timer_, &QTimer::timeout, this, &ScriptAssist::describe);
    connect(edit_, &QPlainTextEdit::textChanged, this, [this] {
        // The editor may still move the cursor, for example between a new pair of brackets.
        if (std::exchange(typed_, false)) QTimer::singleShot(0, this, &ScriptAssist::after_typing);
        check_timer_.start();
    });
    connect(edit_, &QPlainTextEdit::cursorPositionChanged, this, &ScriptAssist::after_moving);
    connect(edit_->verticalScrollBar(), &QScrollBar::valueChanged, this, &ScriptAssist::hide);
    check_timer_.setSingleShot(true);
    check_timer_.setInterval(kCheckDelay);
    connect(&check_timer_, &QTimer::timeout, this, &ScriptAssist::check);
    connect(&ThemeManager::instance(), &ThemeManager::changed, this, &ScriptAssist::restyle);
    restyle();
}

void ScriptAssist::restyle() {
    const Theme& t = ThemeManager::instance().current();
    const QString style = QString("QFrame#assist, QLabel#assist { background: %1; color: %2; border: 1px solid %3; }"
                                  "QListWidget { background: %1; border: none; outline: none; }"
                                  "QFrame#assist QLabel { color: %4; border: none; border-top: 1px solid %3; }")
                              .arg(t.window.name(), t.text.name(), t.border.name(), t.muted.name());
    list_->setObjectName("assist");
    hint_->setObjectName("assist");
    list_->setStyleSheet(style);
    hint_->setStyleSheet(style);
    rows_->setFont(edit_->font());
}

QJsonObject ScriptAssist::place(int position) const {
    const Context context = context_();
    const QTextBlock block = edit_->document()->findBlock(position);
    const QString before = block.text().left(position - block.position());
    return {{"code", context.before + edit_->toPlainText()},
            {"path", context.path.isEmpty() ? QJsonValue() : QJsonValue(context.path)},
            {"line", static_cast<int>(context.before.count('\n')) + block.blockNumber() + 1},
            {"column", to_python_column(block.text(), position - block.position())},
            {"needs_study", in_string(before)}};
}

void ScriptAssist::ask_here(const QString& what, QJsonObject request, AssistHost::Done done) {
    const int text = edit_->document()->revision();
    const int cursor = edit_->textCursor().position();
    if (!host_) return;
    host_->ask(what, std::move(request), [self = QPointer(this), text, cursor, done = std::move(done)](const QJsonObject& answer) {
        if (self && self->edit_->document()->revision() == text && self->edit_->textCursor().position() == cursor) done(answer);
    });
}

void ScriptAssist::after_typing() {
    const QTextCursor c = edit_->textCursor();
    const QString before = c.block().text().left(c.positionInBlock());
    const QChar last = before.isEmpty() ? QChar() : before.back();
    const bool string = in_string(before);
    if (list_->isVisible() && !narrow()) list_->hide();
    qsizetype word = before.size();
    while (word > 0 && is_word(before[word - 1])) --word;
    const bool in_word = word < before.size() && !before[word].isDigit();
    if (string || in_word || last == '.') complete();
    else list_->hide();
    if (std::exchange(wants_hint_, false) && !string) hint();
}

void ScriptAssist::after_moving() {
    if (list_->isVisible()) {
        const QTextCursor c = edit_->textCursor();
        if (c.position() < start_ || c.block() != edit_->document()->findBlock(start_)) list_->hide();
    }
    if (hinting_) hint();
}

void ScriptAssist::hide() {
    hinting_ = false;
    list_->hide();
    hint_->hide();
    if (!host_) return;
    host_->forget("complete");
    host_->forget("hint");
}

// --- Completion ---

void ScriptAssist::complete(bool forced) {
    QJsonObject request = place(edit_->textCursor().position());
    request["forced"] = forced;
    ask_here("complete", std::move(request), [this](const QJsonObject& answer) { show_items(answer); });
}

void ScriptAssist::show_items(const QJsonObject& answer) {
    items_.clear();
    const auto all = answer["items"].toArray();
    for (int i = 0; i < all.size(); ++i) {
        const QJsonObject item = all[i].toObject();
        items_.push_back({item["text"].toString(), item["kind"].toString(), item["detail"].toString(), i});
    }
    const QTextBlock block = edit_->textCursor().block();
    start_ = block.position() + from_python_column(block.text(), answer["start"].toInt());
    anywhere_ = answer["anywhere"].toBool();
    if (!narrow() || !edit_->hasFocus()) {
        list_->hide();
        return;
    }
    list_->show();
    list_->raise();
}

bool ScriptAssist::narrow() {
    const int end = edit_->textCursor().position();
    if (end < start_) return false;
    const QTextBlock block = edit_->document()->findBlock(start_);
    const QString typed = block.text().mid(start_ - block.position(), end - start_);
    const QSignalBlocker quiet(rows_);
    rows_->clear();
    int widest = 0;
    int exact = -1;
    for (const Item& item : items_) {
        const bool fits = anywhere_ ? item.text.contains(typed, Qt::CaseInsensitive) : item.text.startsWith(typed, Qt::CaseInsensitive);
        if (!fits) continue;
        auto* row = new QListWidgetItem(item.text, rows_);
        row->setData(kKind, item.kind);
        row->setData(kDetail, item.detail);
        row->setData(Qt::UserRole + 2, item.index);
        if (item.text == typed) exact = rows_->count() - 1;
        const QFontMetrics metrics(rows_->font());
        widest = std::max(widest, metrics.horizontalAdvance(item.text + item.detail) + (item.detail.isEmpty() ? 0 : 16));
    }
    if (rows_->count() == 0 || (rows_->count() == 1 && exact == 0)) return false; // nothing left to choose
    rows_->setCurrentRow(std::max(exact, 0));
    const int shown = std::min(rows_->count(), kRowsShown);
    rows_->setFixedHeight(shown * rows_->sizeHintForRow(0));
    list_->setFixedWidth(std::clamp(widest + 60, 280, 560));
    doc_->hide();
    fit_list();
    describe_timer_.start();
    return true;
}

/// Ask for the type and description of the selected row.
void ScriptAssist::describe() {
    const QListWidgetItem* row = rows_->currentItem();
    if (!list_->isVisible() || !row) return;
    ask_here("describe", {{"index", row->data(Qt::UserRole + 2).toInt()}}, [this, text = row->text()](const QJsonObject& answer) {
        if (!list_->isVisible() || !rows_->currentItem() || rows_->currentItem()->text() != text) return;
        const QString detail = answer["detail"].toString().toHtmlEscaped();
        const QString doc = answer["doc"].toString().toHtmlEscaped();
        const Theme& t = ThemeManager::instance().current();
        QString shown = detail.isEmpty() ? QString() : QString("<span style=\"color:%1\">%2</span>").arg(t.text.name(), detail);
        if (!doc.isEmpty()) shown += (shown.isEmpty() ? "" : "<br>") + doc;
        doc_->setText(shown);
        doc_->setVisible(!shown.isEmpty());
        if (!shown.isEmpty()) doc_->setFixedHeight(doc_->heightForWidth(list_->width() - 2));
        fit_list();
    });
}

void ScriptAssist::accept() {
    const QListWidgetItem* row = rows_->currentItem();
    if (!row) return;
    const QString text = row->text();
    list_->hide();
    QTextCursor c = edit_->textCursor();
    const int end = c.position();
    c.setPosition(start_);
    c.setPosition(end, QTextCursor::KeepAnchor);
    c.insertText(text);
    edit_->setTextCursor(c);
    edit_->setFocus();
}

void ScriptAssist::move(int rows) {
    rows_->setCurrentRow(std::clamp(rows_->currentRow() + rows, 0, rows_->count() - 1));
}

QStringList ScriptAssist::listed() const {
    QStringList all;
    for (int i = 0; list_->isVisible() && i < rows_->count(); ++i) all << rows_->item(i)->text();
    return all;
}

QString ScriptAssist::hint_text() const { return hint_->isVisible() ? hint_->text() : QString(); }
QString ScriptAssist::description() const { return doc_->isVisible() ? doc_->text() : QString(); }

// --- Hints and help ---

void ScriptAssist::hint() {
    hinting_ = true;
    ask_here("hint", place(edit_->textCursor().position()), [this](const QJsonObject& answer) { show_hint(answer); });
}

void ScriptAssist::show_hint(const QJsonObject& answer) {
    const QString name = answer["name"].toString();
    if (name.isEmpty() || !edit_->hasFocus()) {
        hinting_ = false;
        hint_->hide();
        return;
    }
    QStringList parameters;
    const int index = answer["index"].toInt(-1);
    const auto all = answer["parameters"].toArray();
    for (int i = 0; i < all.size(); ++i) {
        const QString text = all[i].toString().toHtmlEscaped();
        parameters << (i == index ? "<b>" + text + "</b>" : text);
    }
    const Theme& t = ThemeManager::instance().current();
    QString shown = name.toHtmlEscaped() + "(" + parameters.join(", ") + ")";
    if (const QString result = answer["result"].toString(); !result.isEmpty()) shown += " -&gt; " + result.toHtmlEscaped();
    if (const QString doc = answer["doc"].toString(); !doc.isEmpty()) {
        shown += QString("<br><span style=\"color:%1\">%2</span>").arg(t.muted.name(), doc.toHtmlEscaped());
    }
    hint_->setText(shown);
    QTextDocument plain;
    plain.setDefaultFont(hint_->font());
    plain.setHtml(shown);
    hint_->setFixedWidth(std::min(static_cast<int>(plain.idealWidth()) + 24, 620));
    hint_->setFixedHeight(hint_->heightForWidth(hint_->width()));
    put_beside(hint_, edit_->textCursor().position(), true);
    hint_->show();
    hint_->raise();
}

void ScriptAssist::show_help(int position, const QPoint& where) {
    const int text = edit_->document()->revision();
    if (!host_) return;
    host_->ask("help", place(position), [self = QPointer(this), text, where](const QJsonObject& answer) {
        if (!self || self->edit_->document()->revision() != text || answer["title"].toString().isEmpty()) return;
        // The mouse may have moved on while this was worked out.
        if ((QCursor::pos() - where).manhattanLength() > 12) return;
        QString shown = "<p style=\"white-space:normal\">" + answer["title"].toString().toHtmlEscaped() + "</p>";
        if (const QString doc = answer["doc"].toString(); !doc.isEmpty()) shown += "<p>" + doc.toHtmlEscaped() + "</p>";
        QToolTip::showText(where, shown, self->edit_->viewport());
    });
}

void ScriptAssist::go_to_definition(int position) {
    ask_here("definition", place(position), [this, before = static_cast<int>(context_().before.count('\n'))](const QJsonObject& answer) {
        const QString file = answer["file"].toString();
        const int line = answer["line"].toInt() - (file.isEmpty() ? before : 0);
        if (line > 0) emit definition_found(file, line, answer["library"].toBool());
    });
}

// --- Checks ---

void ScriptAssist::check() {
    auto* editor = qobject_cast<ScriptEditor*>(edit_);
    if (!editor || editor->isReadOnly()) return;
    const Context context = context_();
    const int text = edit_->document()->revision();
    const QJsonObject request{{"code", edit_->toPlainText()}, {"path", context.path.isEmpty() ? QJsonValue() : QJsonValue(context.path)}};
    if (!host_) return;
    host_->ask("check", request, [editor = QPointer(editor), text](const QJsonObject& answer) {
        if (!editor || editor->document()->revision() != text) return;
        std::vector<ScriptProblem> problems;
        for (const QJsonValue& value : answer["problems"].toArray()) {
            const QTextBlock block = editor->document()->findBlockByNumber(value["line"].toInt() - 1);
            if (!block.isValid()) continue;
            const int from = from_python_column(block.text(), value["column"].toInt());
            const int to = from_python_column(block.text(), value["column"].toInt() + value["length"].toInt());
            problems.push_back({block.position() + from, block.position() + to, value["text"].toString(), value["error"].toBool()});
        }
        editor->set_problems(problems);
    });
}

// --- Events ---

void ScriptAssist::fit_list() {
    list_->setFixedHeight(rows_->height() + (doc_->isHidden() ? 0 : doc_->height()) + 2);
    put_beside(list_, start_, false);
}

void ScriptAssist::put_beside(QWidget* popup, int position, bool above) const {
    QTextCursor c(edit_->document());
    c.setPosition(std::clamp(position, 0, edit_->document()->characterCount() - 1));
    const QRect r = edit_->cursorRect(c);
    const QRect screen = edit_->screen()->availableGeometry();
    const QPoint below = edit_->viewport()->mapToGlobal(r.bottomLeft()) + QPoint(0, 3);
    const QPoint over = edit_->viewport()->mapToGlobal(r.topLeft()) - QPoint(0, popup->height() + 3);
    const bool up = above ? over.y() >= screen.top() : below.y() + popup->height() > screen.bottom();
    QPoint p = up ? over : below;
    p.setX(std::clamp(p.x(), screen.left(), std::max(screen.left(), screen.right() - popup->width())));
    popup->move(p);
}

bool ScriptAssist::handle_key(QKeyEvent* key) {
    const bool ctrl = key->modifiers() & Qt::ControlModifier;
    const bool shift = key->modifiers() & Qt::ShiftModifier;
    if (ctrl && key->key() == Qt::Key_Space) {
        if (shift) hint();
        else complete(true);
        return true;
    }
    if (key->key() == Qt::Key_F12) {
        go_to_definition(edit_->textCursor().position());
        return true;
    }
    if (list_->isVisible() && !ctrl) {
        switch (key->key()) {
            case Qt::Key_Down: move(1); return true;
            case Qt::Key_Up: move(-1); return true;
            case Qt::Key_PageDown: move(kRowsShown - 1); return true;
            case Qt::Key_PageUp: move(1 - kRowsShown); return true;
            case Qt::Key_Escape: list_->hide(); return true;
            case Qt::Key_Return:
            case Qt::Key_Enter: {
                if (shift) break;
                // When the word is already complete, Enter means a new line.
                const QTextBlock block = edit_->document()->findBlock(start_);
                const QString typed = block.text().mid(start_ - block.position(), edit_->textCursor().position() - start_);
                if (rows_->currentItem() && rows_->currentItem()->text() == typed) break;
                accept();
                return true;
            }
            case Qt::Key_Tab: accept(); return true;
            default: break;
        }
    }
    if (hint_->isVisible() && key->key() == Qt::Key_Escape) {
        hinting_ = false;
        hint_->hide();
        return true;
    }
    if (key->text() == "(" || key->text() == ",") wants_hint_ = true;
    const bool new_line = key->key() == Qt::Key_Return || key->key() == Qt::Key_Enter;
    if (new_line) hide();
    typed_ = !edit_->isReadOnly() && !new_line && key->key() != Qt::Key_Tab &&
             ((!key->text().isEmpty() && key->text()[0].isPrint() && !ctrl) || (key->key() == Qt::Key_Backspace && list_->isVisible()));
    return false;
}

bool ScriptAssist::eventFilter(QObject* watched, QEvent* event) {
    switch (event->type()) {
        case QEvent::ShortcutOverride: {
            const auto* key = static_cast<QKeyEvent*>(event);
            const bool popup = list_->isVisible() || hint_->isVisible();
            if (watched == edit_ && (key->key() == Qt::Key_F12 || (popup && key->key() == Qt::Key_Escape) ||
                                     (key->key() == Qt::Key_Space && key->modifiers() & Qt::ControlModifier))) {
                event->accept();
                return true;
            }
            break;
        }
        case QEvent::KeyPress:
            if (watched == edit_ && handle_key(static_cast<QKeyEvent*>(event))) return true;
            break;
        case QEvent::FocusOut:
        case QEvent::Hide:
        case QEvent::Resize:
            if (watched == edit_) hide();
            break;
        case QEvent::MouseButtonPress: {
            const auto* mouse = static_cast<QMouseEvent*>(event);
            if (watched != edit_->viewport()) break;
            hide();
            if (mouse->button() == Qt::LeftButton && mouse->modifiers() == Qt::ControlModifier) {
                const QTextCursor c = edit_->cursorForPosition(mouse->pos());
                edit_->setTextCursor(c);
                go_to_definition(c.position());
                return true;
            }
            break;
        }
        case QEvent::ToolTip: {
            if (watched != edit_->viewport()) break;
            const auto* help = static_cast<QHelpEvent*>(event);
            const QTextCursor c = edit_->cursorForPosition(help->pos());
            const auto* editor = qobject_cast<ScriptEditor*>(edit_);
            if (const QString problem = editor ? editor->problem_at(c.position()) : QString(); !problem.isEmpty()) {
                QToolTip::showText(help->globalPos(), problem.toHtmlEscaped(), edit_->viewport());
            } else if (const QRect r = edit_->cursorRect(c); std::abs(help->pos().x() - r.x()) < 20 && r.top() <= help->pos().y() && help->pos().y() <= r.bottom()) {
                show_help(c.position(), help->globalPos());
            } else {
                QToolTip::hideText();
            }
            return true;
        }
        default: break;
    }
    return QObject::eventFilter(watched, event);
}

} // namespace vail::app
