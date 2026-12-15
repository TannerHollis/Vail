#include "scripts_panel.hpp"

#include "theme.hpp"

#include <QAction>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QMessageBox>
#include <QMouseEvent>
#include <QRegularExpression>
#include <QSaveFile>
#include <QScrollBar>
#include <QStringDecoder>
#include <QSyntaxHighlighter>
#include <QTabBar>
#include <QTabWidget>
#include <QTextBlock>
#include <QToolBar>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>
#include <stdexcept>

namespace vale::app {

namespace {

constexpr int kMostLines = 20000;              // kept in the output
constexpr qsizetype kMostPending = 1'000'000;  // characters shown at once
const char* kFilter = QT_TRANSLATE_NOOP("ScriptsPanel", "Python scripts (*.py)");

/// A line of a traceback that names a place, as Python writes it.
const QRegularExpression& location_pattern() {
    static const QRegularExpression pattern(R"re(^\s*File "(.+)", line (\d+))re");
    return pattern;
}

constexpr int kStyle = QTextFormat::UserProperty; // keeps the style of each piece, so a new theme can color it again

void set_style(QTextCharFormat& f, OutputPanel::Style style) {
    const Theme& t = ThemeManager::instance().current();
    f.setProperty(kStyle, static_cast<int>(style));
    f.setForeground(style == OutputPanel::Style::Error ? t.script.error : style == OutputPanel::Style::Note ? t.muted : t.text);
}

/// Underlines the places in tracebacks, to show that they can be clicked.
class LocationHighlighter : public QSyntaxHighlighter {
public:
    using QSyntaxHighlighter::QSyntaxHighlighter;

protected:
    void highlightBlock(const QString& text) override {
        const auto match = location_pattern().match(text);
        if (!match.hasMatch()) return;
        QTextCharFormat f;
        f.setFontUnderline(true);
        const qsizetype from = text.indexOf("File");
        setFormat(static_cast<int>(from), static_cast<int>(match.capturedEnd() - from), f);
    }
};

/// Whether Enter should start another line instead of running the code.
bool wants_more(const QString& code) {
    const QString last = code.section('\n', -1);
    if (last.trimmed().endsWith(':') || last.endsWith('\\')) return true;
    if (code.contains('\n') && !last.trimmed().isEmpty() && last.startsWith(' ')) return true;
    int depth = 0;
    for (const QChar c : code) depth += QStringLiteral("([{").contains(c) ? 1 : QStringLiteral(")]}").contains(c) ? -1 : 0;
    return depth > 0;
}

} // namespace

ScriptTab::ScriptTab(const QString& untitled_name, QWidget* parent)
    : QWidget(parent), editor_(new ScriptEditor), find_(new FindBar(editor_)), untitled_name_(untitled_name) {
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    layout->addWidget(find_);
    layout->addWidget(editor_, 1);
    setFocusProxy(editor_);
}

QString ScriptTab::title() const { return path_.isEmpty() ? untitled_name_ : QFileInfo(path_).fileName(); }
QString ScriptTab::python_name() const { return path_.isEmpty() ? untitled_name_ : QDir::toNativeSeparators(path_); }

void ScriptTab::load(const QString& path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) throw std::runtime_error(file.errorString().toStdString());
    const QByteArray bytes = file.readAll();
    QStringDecoder decode(QStringDecoder::Utf8);
    const QString text = decode(bytes);
    if (decode.hasError() || bytes.contains('\0')) throw std::runtime_error(tr("It is not a UTF-8 text file.").toStdString());
    windows_lines_ = bytes.contains("\r\n");
    editor_->setPlainText(text);
    editor_->document()->setModified(false);
    path_ = QFileInfo(path).absoluteFilePath();
    file_time_ = QFileInfo(path_).lastModified();
}

void ScriptTab::store(const QString& path) {
    QString text = editor_->toPlainText();
    if (!text.isEmpty() && !text.endsWith('\n')) text += '\n';
    if (windows_lines_) text.replace("\n", "\r\n");
    QSaveFile file(path);
    const QByteArray bytes = text.toUtf8();
    if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit()) {
        throw std::runtime_error(file.errorString().toStdString());
    }
    path_ = QFileInfo(path).absoluteFilePath();
    file_time_ = QFileInfo(path_).lastModified();
    editor_->document()->setModified(false);
}

bool ScriptTab::changed_on_disk() const {
    const QFileInfo file(path_);
    return !path_.isEmpty() && file.exists() && file.lastModified() != file_time_;
}

// ---------------------------------------------------------------------------

ScriptsPanel::ScriptsPanel(QWidget* parent) : QWidget(parent), bar_(new QToolBar), tabs_(new QTabWidget), empty_(new QLabel) {
    bar_->setIconSize(QSize(16, 16));
    tabs_->setObjectName("scripts");
    tabs_->setDocumentMode(true);
    tabs_->setTabsClosable(true);
    tabs_->setMovable(true);
    tabs_->tabBar()->setExpanding(false);
    empty_->setText(tr("No scripts open. A script can read and change the study, run power flows and faults, and control the diagram."));
    empty_->setWordWrap(true);
    empty_->setProperty("role", "muted");
    empty_->setContentsMargins(12, 12, 12, 12);
    empty_->setAlignment(Qt::AlignTop | Qt::AlignLeft);
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    layout->addWidget(bar_);
    layout->addWidget(empty_, 1);
    layout->addWidget(tabs_, 1);
    tabs_->hide();
    connect(tabs_, &QTabWidget::currentChanged, this, &ScriptsPanel::current_changed);
    connect(tabs_, &QTabWidget::tabCloseRequested, this, [this](int i) { close(qobject_cast<ScriptTab*>(tabs_->widget(i))); });
}

void ScriptsPanel::set_actions(const QList<QAction*>& actions) {
    for (QAction* a : actions) {
        if (a) bar_->addAction(a);
        else bar_->addSeparator();
    }
}

ScriptTab* ScriptsPanel::current() const { return qobject_cast<ScriptTab*>(tabs_->currentWidget()); }

std::vector<ScriptTab*> ScriptsPanel::tabs() const {
    std::vector<ScriptTab*> all;
    for (int i = 0; i < tabs_->count(); ++i) all.push_back(qobject_cast<ScriptTab*>(tabs_->widget(i)));
    return all;
}

ScriptTab* ScriptsPanel::find(const QString& python_name) const {
    for (ScriptTab* t : tabs()) {
        if (t->python_name().compare(python_name, Qt::CaseInsensitive) == 0) return t;
    }
    return nullptr;
}

void ScriptsPanel::add(ScriptTab* tab) {
    tabs_->addTab(tab, QString());
    update_tab(tab);
    connect(tab->editor()->document(), &QTextDocument::modificationChanged, this, [this, tab] { update_tab(tab); });
    connect(tab->editor(), &ScriptEditor::run_requested, this, &ScriptsPanel::run_requested);
    connect(tab->editor(), &ScriptEditor::run_selection_requested, this, &ScriptsPanel::run_selection_requested);
    tabs_->show();
    empty_->hide();
    tabs_->setCurrentWidget(tab);
    tab->editor()->setFocus();
    emit added(tab);
    emit current_changed();
}

void ScriptsPanel::update_tab(ScriptTab* tab) {
    const int i = tabs_->indexOf(tab);
    if (i < 0) return;
    tabs_->setTabText(i, tab->title().replace("&", "&&") + (tab->modified() ? " *" : ""));
    tabs_->setTabToolTip(i, QDir::toNativeSeparators(tab->path()));
}

ScriptTab* ScriptsPanel::new_script() {
    auto* tab = new ScriptTab(tr("Untitled %1").arg(++untitled_));
    tab->editor()->setPlainText(tr("import vale\n\nstudy = vale.study  # the study open in the window\n"));
    tab->editor()->moveCursor(QTextCursor::End);
    tab->editor()->document()->setModified(false);
    add(tab);
    return tab;
}

ScriptTab* ScriptsPanel::open(const QString& path, bool quiet) {
    if (ScriptTab* already = find(QDir::toNativeSeparators(QFileInfo(path).absoluteFilePath()))) {
        tabs_->setCurrentWidget(already);
        already->editor()->setFocus();
        return already;
    }
    auto* tab = new ScriptTab(QString());
    try {
        tab->load(path);
    } catch (const std::exception& e) {
        delete tab;
        if (!quiet) {
            QMessageBox::warning(this, tr("Open Script"), tr("%1 could not be opened.\n\n%2").arg(QFileInfo(path).fileName(), QString::fromUtf8(e.what())));
        }
        return nullptr;
    }
    add(tab);
    return tab;
}

bool ScriptsPanel::save(ScriptTab* tab) {
    if (tab->path().isEmpty()) return save_as(tab);
    if (tab->changed_on_disk() &&
        QMessageBox::question(this, tr("Save Script"),
                              tr("%1 was changed by another program since you opened it.\n\nReplace it with the version shown here?").arg(tab->title()),
                              QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel) != QMessageBox::Yes) {
        return false;
    }
    try {
        tab->store(tab->path());
    } catch (const std::exception& e) {
        QMessageBox::warning(this, tr("Save Script"), tr("The script was not saved.\n\n%1").arg(QString::fromUtf8(e.what())));
        return false;
    }
    return true;
}

bool ScriptsPanel::save_as(ScriptTab* tab) {
    const QString start = tab->path().isEmpty() ? tab->title() + ".py" : tab->path();
    const QString path = QFileDialog::getSaveFileName(this, tr("Save Script"), start, tr(kFilter));
    if (path.isEmpty()) return false;
    try {
        tab->store(path);
    } catch (const std::exception& e) {
        QMessageBox::warning(this, tr("Save Script"), tr("The script was not saved.\n\n%1").arg(QString::fromUtf8(e.what())));
        return false;
    }
    update_tab(tab);
    return true;
}

bool ScriptsPanel::offer_to_save(ScriptTab* tab) {
    if (!tab->modified()) return true;
    tabs_->setCurrentWidget(tab);
    const auto choice = QMessageBox::question(this, tr("Unsaved Changes"), tr("Save your changes to %1 first?").arg(tab->title()),
                                              QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel);
    if (choice == QMessageBox::Save) return save(tab);
    return choice == QMessageBox::Discard;
}

bool ScriptsPanel::close(ScriptTab* tab) {
    if (!tab || !offer_to_save(tab)) return false;
    tabs_->removeTab(tabs_->indexOf(tab));
    tab->deleteLater();
    tabs_->setVisible(tabs_->count() > 0);
    empty_->setVisible(tabs_->count() == 0);
    emit current_changed();
    return true;
}

bool ScriptsPanel::ready_to_close() {
    const auto all = tabs();
    return std::all_of(all.begin(), all.end(), [this](ScriptTab* t) { return offer_to_save(t); });
}

void ScriptsPanel::reload_changed() {
    for (ScriptTab* t : tabs()) {
        if (!t->changed_on_disk() || t->modified()) continue; // save() asks about the other case
        const int at = t->editor()->textCursor().position();
        const int scroll = t->editor()->verticalScrollBar()->value();
        try {
            t->load(t->path());
        } catch (const std::exception&) {
            continue; // perhaps still being written; tried again next time
        }
        QTextCursor c = t->editor()->textCursor();
        c.setPosition(std::min(at, t->editor()->document()->characterCount() - 1));
        t->editor()->setTextCursor(c);
        t->editor()->verticalScrollBar()->setValue(scroll);
    }
}

// ---------------------------------------------------------------------------

ConsoleInput::ConsoleInput(QWidget* parent) : QPlainTextEdit(parent) {
    setObjectName("code");
    setFrameShape(QFrame::NoFrame);
    setPlaceholderText(tr("Type Python here, and press Enter to run it"));
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    use_code_font(this);
    highlight_python(document());
    connect(this, &QPlainTextEdit::textChanged, this, &ConsoleInput::fit);
    fit();
}

/// As tall as its text, up to a few lines.
void ConsoleInput::fit() {
    const int lines = std::clamp(blockCount(), 1, 8);
    setFixedHeight(lines * fontMetrics().lineSpacing() + 2 * static_cast<int>(document()->documentMargin()) + 2);
}

bool ConsoleInput::event(QEvent* event) {
    if (event->type() == QEvent::ShortcutOverride) {
        auto* key = static_cast<QKeyEvent*>(event);
        if (key->key() == Qt::Key_Return || key->key() == Qt::Key_Enter) {
            event->accept();
            return true;
        }
    }
    return QPlainTextEdit::event(event);
}

void ConsoleInput::keyPressEvent(QKeyEvent* event) {
    const QTextCursor c = textCursor();
    switch (event->key()) {
        case Qt::Key_Return:
        case Qt::Key_Enter: {
            const QString code = toPlainText();
            if (event->modifiers() & Qt::ShiftModifier || !c.atEnd() || wants_more(code)) {
                const QString line = c.block().text();
                qsizetype lead = 0;
                while (lead < line.size() && line[lead] == ' ') ++lead;
                insertPlainText("\n" + QString(lead + (line.trimmed().endsWith(':') ? 4 : 0), ' '));
                ensureCursorVisible();
                return;
            }
            if (code.trimmed().isEmpty() || isReadOnly()) return;
            if (history_.isEmpty() || history_.back() != code) history_ << code;
            at_ = history_.size();
            clear();
            emit entered(code);
            return;
        }
        case Qt::Key_Up:
            if (c.blockNumber() == 0) return recall(-1);
            break;
        case Qt::Key_Down:
            if (c.blockNumber() == blockCount() - 1) return recall(1);
            break;
        case Qt::Key_Tab: insertPlainText(QString(4, ' ')); return;
        default: break;
    }
    QPlainTextEdit::keyPressEvent(event);
}

void ConsoleInput::recall(int step) {
    const qsizetype to = at_ + step;
    if (to < 0 || to > history_.size()) return;
    at_ = to;
    setPlainText(to == history_.size() ? QString() : history_[to]);
    moveCursor(QTextCursor::End);
}

// ---------------------------------------------------------------------------

OutputPanel::OutputPanel(QWidget* parent) : QWidget(parent), text_(new QPlainTextEdit), console_(new ConsoleInput) {
    text_->setObjectName("code");
    text_->setFrameShape(QFrame::NoFrame);
    text_->setReadOnly(true);
    text_->setUndoRedoEnabled(false);
    text_->setMaximumBlockCount(kMostLines);
    use_code_font(text_);
    new LocationHighlighter(text_->document());
    text_->viewport()->setMouseTracking(true);
    text_->viewport()->installEventFilter(this);

    auto* prompt = new QLabel(">>>");
    prompt->setProperty("role", "muted");
    prompt->setFont(console_->font());
    prompt->setContentsMargins(0, static_cast<int>(console_->document()->documentMargin()), 0, 0);
    auto* clear_button = new QToolButton;
    clear_button->setAutoRaise(true);
    clear_button->setToolTip(tr("Clear the output"));
    const auto set_icon = [clear_button] { clear_button->setIcon(themed_icon("clear")); };
    set_icon();
    connect(&ThemeManager::instance(), &ThemeManager::changed, clear_button, set_icon);
    connect(clear_button, &QToolButton::clicked, this, &OutputPanel::clear);
    auto* row = new QHBoxLayout;
    row->setContentsMargins(8, 3, 6, 3);
    row->setSpacing(4);
    row->addWidget(prompt, 0, Qt::AlignTop);
    row->addWidget(console_, 1);
    row->addWidget(clear_button, 0, Qt::AlignTop);
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    layout->addWidget(text_, 1);
    auto* rule = new QFrame;
    rule->setObjectName("rule");
    rule->setFixedHeight(1);
    layout->addWidget(rule);
    layout->addLayout(row);

    connect(&ThemeManager::instance(), &ThemeManager::changed, this, &OutputPanel::recolor);
    timer_.setSingleShot(true);
    timer_.setInterval(30);
    connect(&timer_, &QTimer::timeout, this, &OutputPanel::show_pending);
    connect(console_, &ConsoleInput::entered, this, [this](const QString& code) {
        append(">>> " + QString(code).replace("\n", "\n... ") + "\n", Style::Note);
        emit entered(code);
    });
}

void OutputPanel::append(const QString& text, Style style) {
    if (text.isEmpty()) return;
    if (!pending_.empty() && pending_.back().second == style) pending_.back().first += text;
    else pending_.emplace_back(text, style);
    pending_size_ += text.size();
    // A script can print faster than text can be shown. What would scroll straight past is left out.
    if (pending_size_ > 2 * kMostPending) {
        QString& last = pending_.back().first;
        const Style kept = pending_.back().second;
        QString tail = last.right(kMostPending);
        pending_.clear();
        pending_.emplace_back(tr("\n... some output was left out ...\n"), Style::Note);
        pending_size_ = tail.size();
        pending_.emplace_back(std::move(tail), kept);
    }
    if (!timer_.isActive()) timer_.start();
}

void OutputPanel::show_pending() {
    QScrollBar* bar = text_->verticalScrollBar();
    const bool follow = bar->value() >= bar->maximum() - 1; // unless the user has scrolled up to read
    QTextCursor c(text_->document());
    c.beginEditBlock();
    c.movePosition(QTextCursor::End);
    for (auto& [text, style] : pending_) {
        QTextCharFormat f;
        set_style(f, style);
        text.replace("\r\n", "\n");
        // A lone carriage return writes over the line, as progress bars do.
        const QStringList parts = text.split('\r');
        for (qsizetype i = 0; i < parts.size(); ++i) {
            if (i > 0) {
                c.movePosition(QTextCursor::StartOfBlock, QTextCursor::KeepAnchor);
                c.removeSelectedText();
            }
            c.insertText(parts[i], f);
        }
    }
    c.endEditBlock();
    pending_.clear();
    pending_size_ = 0;
    if (follow) bar->setValue(bar->maximum());
}

void OutputPanel::recolor() {
    std::vector<std::tuple<int, int, Style>> pieces;
    for (QTextBlock b = text_->document()->begin(); b.isValid(); b = b.next()) {
        for (auto i = b.begin(); !i.atEnd(); ++i) {
            const QTextFragment piece = i.fragment();
            pieces.emplace_back(piece.position(), piece.length(), static_cast<Style>(piece.charFormat().intProperty(kStyle)));
        }
    }
    QTextCursor c(text_->document());
    c.beginEditBlock();
    for (const auto& [at, length, style] : pieces) {
        QTextCharFormat f;
        set_style(f, style);
        c.setPosition(at);
        c.setPosition(at + length, QTextCursor::KeepAnchor);
        c.setCharFormat(f);
    }
    c.endEditBlock();
}

void OutputPanel::clear() {
    pending_.clear();
    pending_size_ = 0;
    text_->clear();
}

QString OutputPanel::text() {
    show_pending();
    return text_->toPlainText();
}

void OutputPanel::set_running(bool running) {
    console_->setReadOnly(running);
    console_->setPlaceholderText(running ? tr("Running...") : tr("Type Python here, and press Enter to run it"));
}

bool OutputPanel::eventFilter(QObject* watched, QEvent* event) {
    if (event->type() == QEvent::MouseMove || event->type() == QEvent::MouseButtonRelease) {
        auto* mouse = static_cast<QMouseEvent*>(event);
        const auto match = location_pattern().match(text_->cursorForPosition(mouse->pos()).block().text());
        if (event->type() == QEvent::MouseMove) {
            text_->viewport()->setCursor(match.hasMatch() ? Qt::PointingHandCursor : Qt::IBeamCursor);
        } else if (match.hasMatch() && mouse->button() == Qt::LeftButton && !text_->textCursor().hasSelection()) {
            emit location_chosen(match.captured(1), match.captured(2).toInt());
        }
    }
    return QWidget::eventFilter(watched, event);
}

} // namespace vale::app
