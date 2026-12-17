#include "history_panel.hpp"

#include "form_kit.hpp"

#include <QCheckBox>
#include <QDateTime>
#include <QLocale>
#include <QMenu>
#include <QPushButton>
#include <QTreeWidget>
#include <QVBoxLayout>

namespace vail::app {

namespace {

enum Column { kWhen, kWho, kName, kWhat };
constexpr int kId = Qt::UserRole;

QString text(const std::string& s) { return QString::fromStdString(s); }

} // namespace

QString time_text(const std::string& at) {
    const auto when = QDateTime::fromString(text(at), Qt::ISODate).toLocalTime();
    return when.isValid() ? QLocale().toString(when, QLocale::ShortFormat) : HistoryPanel::tr("Unknown time");
}

QString version_text(const project::Version& v) {
    if (!v.name.empty()) return text(v.name);
    return v.stamp.at.empty() ? HistoryPanel::tr("The first version") : HistoryPanel::tr("The version of %1").arg(time_text(v.stamp.at));
}

HistoryPanel::HistoryPanel(QWidget* parent)
    : QWidget(parent), title_(titled({})), summary_(muted()), note_(strip()), named_(new QCheckBox(tr("Only Named"))), compare_(new QPushButton(tr("Compare"))),
      open_(new QPushButton(tr("Open"))), export_(new QPushButton(tr("Export..."))), name_(new QPushButton(tr("Name..."))),
      clear_(new QPushButton(tr("Clear History..."))), tree_(new QTreeWidget) {
    QHBoxLayout* row = nullptr;
    auto* top = bar(row);
    row->setSpacing(12);
    row->addWidget(title_);
    summary_->setWordWrap(false);
    for (QLabel* l : {title_, summary_}) {
        l->setTextFormat(Qt::PlainText); // names are not markup
        l->setMinimumWidth(40);
    }
    row->addWidget(summary_, 1);
    compare_->setToolTip(tr("List and mark what is different in the open study"));
    open_->setToolTip(tr("Go back to this version. You can undo it, and it only changes the file when you save"));
    export_->setToolTip(tr("Write this version as a file to send out, without the history"));
    name_->setToolTip(tr("Give this version a name, such as \"As sent to the utility\""));
    clear_->setToolTip(tr("Remove all earlier versions from the file"));
    for (QWidget* w : std::initializer_list<QWidget*>{named_, compare_, open_, export_, name_, clear_}) row->addWidget(w);

    tree_->setObjectName("roomy");
    tree_->setAlternatingRowColors(true);
    tree_->setUniformRowHeights(true);
    tree_->setRootIsDecorated(false);
    tree_->setFrameShape(QFrame::NoFrame);
    tree_->setHeaderLabels({tr("Saved"), tr("By"), tr("Name"), tr("What Changed")});
    tree_->header()->setSectionsMovable(false);
    tree_->setColumnWidth(kWhen, 190);
    tree_->setColumnWidth(kWho, 120);
    tree_->setColumnWidth(kName, 220);
    tree_->setContextMenuPolicy(Qt::CustomContextMenu);

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    layout->addWidget(top);
    layout->addWidget(tree_, 1);
    layout->addWidget(note_);
    note_->setTextFormat(Qt::PlainText);

    connect(named_, &QCheckBox::toggled, this, &HistoryPanel::filter);
    connect(tree_, &QTreeWidget::currentItemChanged, this, &HistoryPanel::update_buttons);
    connect(tree_, &QTreeWidget::itemDoubleClicked, this, [this] {
        if (compare_->isEnabled()) compare_->click();
    });
    connect(compare_, &QPushButton::clicked, this, [this] { emit compare_requested(chosen()); });
    connect(open_, &QPushButton::clicked, this, [this] { emit open_requested(chosen()); });
    connect(export_, &QPushButton::clicked, this, [this] { emit export_requested(chosen()); });
    connect(name_, &QPushButton::clicked, this, [this] { emit name_requested(chosen()); });
    connect(clear_, &QPushButton::clicked, this, &HistoryPanel::clear_requested);
    connect(tree_, &QTreeWidget::customContextMenuRequested, this, [this](const QPoint& at) {
        if (!tree_->itemAt(at) || chosen().isEmpty()) return;
        QMenu menu;
        for (auto* b : {compare_, open_, export_, name_}) connect(menu.addAction(b->text()), &QAction::triggered, b, &QPushButton::click);
        menu.exec(tree_->viewport()->mapToGlobal(at));
    });
    update_buttons();
}

QString HistoryPanel::chosen() const { return tree_->currentItem() ? tree_->currentItem()->data(0, kId).toString() : QString(); }

void HistoryPanel::update_buttons() {
    const bool version = !chosen().isEmpty() && !tree_->currentItem()->isHidden();
    for (auto* b : {compare_, open_, export_, name_}) b->setEnabled(version);
}

void HistoryPanel::filter() {
    for (int i = 0; i < tree_->topLevelItemCount(); ++i) {
        auto* item = tree_->topLevelItem(i);
        item->setHidden(named_->isChecked() && item->text(kName).isEmpty());
    }
    update_buttons();
}

void HistoryPanel::show_history(const QString& file, const project::History& history, const project::Pending& pending) {
    const QString before = chosen();
    tree_->clear();
    std::size_t count = 0;
    std::string since;
    bool top = true;
    for (const auto& v : history.versions()) {
        auto* item = new QTreeWidgetItem(tree_);
        item->setText(kWhen, v.stamp.at.empty() ? tr("Before the history") : time_text(v.stamp.at));
        item->setText(kWho, text(v.stamp.by));
        if (v.is_clearing()) {
            const QString versions = v.cleared == 1 ? tr("1 version") : tr("%1 versions").arg(v.cleared);
            item->setText(kWhat, v.since.empty() ? tr("History cleared: %1").arg(versions) : tr("History cleared: %1 since %2").arg(versions, time_text(v.since)));
            item->setFlags(Qt::ItemIsEnabled);
            for (int c = 0; c < 4; ++c) item->setForeground(c, ThemeManager::instance().current().muted);
        } else {
            ++count;
            if (!v.stamp.at.empty()) since = v.stamp.at;
            item->setData(0, kId, text(v.stamp.id));
            const auto name = pending.names.find(v.stamp.id);
            item->setText(kName, text(name == pending.names.end() ? v.name : name->second));
            QStringList what;
            for (const auto& b : v.brought) what << tr("Changes from %1").arg(text(b.file));
            if (!v.what.empty()) what << text(v.what);
            // The oldest one has nothing to be compared with.
            if (what.isEmpty()) what << (&v == &history.versions().back() || (&v + 1)->is_clearing() ? tr("First version") : tr("No changes in the study"));
            item->setText(kWhat, what.join("; "));
            if (top) {
                QFont bold = item->font(kWhen);
                bold.setBold(true);
                item->setFont(kWhen, bold);
                item->setToolTip(kWhen, tr("This is the version in the file"));
            }
        }
        top = false;
        if (item->toolTip(kWhat).isEmpty()) item->setToolTip(kWhat, item->text(kWhat));
        item->setToolTip(kName, item->text(kName));
        if (!before.isEmpty() && item->data(0, kId).toString() == before) tree_->setCurrentItem(item);
    }
    title_->setText(file.isEmpty() ? tr("No versions yet") : tr("Versions of %1").arg(file));
    title_->setToolTip(title_->text());
    summary_->setText(file.isEmpty() ? tr("Each save adds one.") : count == 1 ? tr("1 version") : since.empty() ? tr("%1 versions").arg(count) : tr("%1 versions since %2").arg(count).arg(time_text(since)));
    clear_->setEnabled(count > 1 && !pending.clear);
    QStringList notes;
    if (pending.clear) notes << tr("The next save clears the history. Until then, you can undo it.");
    if (history.damaged()) notes << (history.damaged() == 1 ? tr("1 entry in the file is damaged.") : tr("%1 entries in the file are damaged.").arg(history.damaged()));
    note_->setText(notes.join("\n"));
    note_->setVisible(!notes.isEmpty());
    filter();
}

} // namespace vail::app
