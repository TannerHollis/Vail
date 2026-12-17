#include "review_panel.hpp"

#include "form_kit.hpp"

#include <QPushButton>
#include <QScrollBar>
#include <QTreeWidget>
#include <QVBoxLayout>

#include <algorithm>
#include <array>

namespace vail::app {

namespace {

using project::Decision;
using project::Side;
using What = project::ItemChange::What;

enum Column { kItem, kBefore, kMine, kTheirs };
constexpr int kIndex = Qt::UserRole;   // which decision a row is about
constexpr int kRow = Qt::UserRole + 1; // what it stands for, also after the next choice

QString text(const std::string& s) { return QString::fromStdString(s); }

/// What one side did with a whole item.
QString did(const std::optional<What>& what, const std::optional<What>& other) {
    if (!what) return other == What::Added ? ReviewPanel::tr("Not there") : ReviewPanel::tr("No change");
    return *what == What::Added ? ReviewPanel::tr("Added") : *what == What::Deleted ? ReviewPanel::tr("Deleted") : ReviewPanel::tr("Changed");
}

} // namespace

ReviewPanel::ReviewPanel(QWidget* parent)
    : QWidget(parent), title_(titled({})), summary_(muted()), notes_(strip()), all_mine_(new QPushButton(tr("Use Mine for the Rest"))),
      all_theirs_(new QPushButton(tr("Use Theirs for the Rest"))), save_(new QPushButton(tr("Save Both"))),
      save_as_(new QPushButton(tr("Save As..."))), tree_(new QTreeWidget) {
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
    all_mine_->setToolTip(tr("Choose your version wherever you haven't chosen yet"));
    all_theirs_->setToolTip(tr("Choose the other version wherever you haven't chosen yet"));
    save_->setObjectName("save_both");
    save_->setDefault(true);
    save_as_->setToolTip(tr("Save only your version, as another file"));
    auto* stop = new QPushButton(tr("Cancel"));
    for (auto* b : {all_mine_, all_theirs_, save_, save_as_, stop}) row->addWidget(b);

    tree_->setObjectName("roomy");
    tree_->setAlternatingRowColors(true);
    tree_->setUniformRowHeights(true);
    tree_->setFrameShape(QFrame::NoFrame);
    tree_->setHeaderLabels({tr("Item"), tr("Before"), tr("Mine"), tr("Theirs")});
    tree_->header()->setSectionsMovable(false);
    tree_->setColumnWidth(kItem, 380);
    tree_->setColumnWidth(kBefore, 200);
    tree_->setColumnWidth(kMine, 240);

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    layout->addWidget(top);
    layout->addWidget(tree_, 1);
    layout->addWidget(notes_);
    notes_->setTextFormat(Qt::PlainText);

    connect(tree_, &QTreeWidget::itemChanged, this, [this](QTreeWidgetItem* item, int column) {
        const QVariant at = item->data(kItem, kIndex);
        if (filling_ || !merge_ || !at.isValid() || (column != kMine && column != kTheirs)) return;
        const auto side = column == kMine ? Side::Mine : Side::Theirs;
        const auto i = at.toUInt();
        // Taking away the only tick means the other version, unless nothing was chosen before.
        const bool on = item->checkState(column) == Qt::Checked;
        const auto wanted = on ? side : side == Side::Mine ? Side::Theirs : Side::Mine;
        const QStringList ids{text(merge_->decisions()[i].id)};
        // The tree is filled again, which can't happen while it still reports this click.
        QMetaObject::invokeMethod(this, [this, ids, wanted] { emit chosen(ids, wanted); }, Qt::QueuedConnection);
    });
    const auto point = [this](QTreeWidgetItem* item) {
        const QVariant at = item && merge_ ? item->data(kItem, kIndex) : QVariant();
        if (!filling_ && at.isValid()) emit pointed_at(merge_->decisions()[at.toUInt()]);
    };
    connect(tree_, &QTreeWidget::currentItemChanged, this, point);
    const auto fold = [this](QTreeWidgetItem* item) {
        const QString key = item->data(kItem, kRow).toString();
        if (!filling_ && !folded_.erase(key)) folded_.insert(key);
    };
    connect(tree_, &QTreeWidget::itemExpanded, this, fold);
    connect(tree_, &QTreeWidget::itemCollapsed, this, fold);
    for (auto* b : {all_mine_, all_theirs_}) {
        connect(b, &QPushButton::clicked, this, [this, b] {
            QStringList ids;
            for (std::size_t i = 0; i < result_->taken.size(); ++i) {
                if (result_->taken[i].open) ids << text(merge_->decisions()[i].id);
            }
            emit chosen(ids, b == all_mine_ ? Side::Mine : Side::Theirs);
        });
    }
    connect(save_, &QPushButton::clicked, this, &ReviewPanel::save_requested);
    connect(save_as_, &QPushButton::clicked, this, &ReviewPanel::save_as_requested);
    connect(stop, &QPushButton::clicked, this, &ReviewPanel::stop_requested);
}

void ReviewPanel::show_review(const QString& title, const QString& who, bool file, const project::Merge& merge, const project::Merged& result) {
    merge_ = &merge;
    result_ = &result;
    who_ = who;
    file_ = file;
    save_->setText(file ? tr("Bring In") : tr("Save Both"));
    save_as_->setVisible(!file);
    title_->setText(title);
    title_->setToolTip(title);
    tree_->setHeaderLabels({tr("Item"), tr("Before"), file ? tr("This study") : tr("Mine"), who.isEmpty() ? tr("Theirs") : who});
    fill();
}

void ReviewPanel::clear() {
    merge_ = nullptr;
    result_ = nullptr;
    asked_.clear();
    folded_.clear();
    filling_ = true;
    tree_->clear();
    filling_ = false;
}

void ReviewPanel::fill() {
    filling_ = true;
    const QString selected = tree_->currentItem() ? tree_->currentItem()->data(kItem, kRow).toString() : QString();
    const int scrolled = tree_->verticalScrollBar()->value();
    tree_->clear();
    const Theme& theme = ThemeManager::instance().current();

    enum Section { kAsked, kTheirChanges, kMyChanges, kQuiet };
    const std::array<QString, 4> titles{tr("Choose one"), who_.isEmpty() ? tr("Their changes") : file_ ? tr("Changes in %1").arg(who_) : tr("Changes by %1").arg(who_),
                                       file_ ? tr("Changes in this study") : tr("My changes"), tr("Drawing and results")};
    std::array<QTreeWidgetItem*, 4> sections{};
    std::size_t together = 0;
    const auto& decisions = merge_->decisions();
    for (std::size_t i = 0; i < decisions.size(); ++i) {
        const Decision& d = decisions[i];
        const auto& taken = result_->taken[i];
        if (d.both) continue; // both made the same change
        if (taken.open) asked_.insert(d.id);
        const bool asked = asked_.contains(d.id);
        const Section where = asked ? kAsked : d.topic != project::Topic::Model || d.id.ends_with(".order") ? kQuiet : d.theirs ? kTheirChanges : kMyChanges;
        if (!asked) ++together;
        auto*& section = sections[where];
        if (!section) {
            section = new QTreeWidgetItem(QStringList{titles[where]});
            section->setData(kItem, kRow, QString("section %1").arg(where));
            QFont bold = section->font(kItem);
            bold.setBold(true);
            section->setFont(kItem, bold);
        }

        QString name = d.system ? tr("Whole study") : tr("%1 %2").arg(text(project::kind_text(d.kind)), text(d.name));
        if (!d.within.empty()) name = tr("%1: %2").arg(text(d.within), name);
        if (!d.label.empty()) name += ", " + text(d.label);
        if (!taken.because.empty()) name += taken.open ? tr(" (needed by %1)").arg(text(taken.because)) : taken.follows ? tr(" (goes with %1)").arg(text(taken.because)) : QString();
        // One value says it all in the same row.
        const bool single = d.values.size() == 1 && !d.label.empty();
        const auto* only = single ? &d.values.front() : nullptr;
        auto* row = new QTreeWidgetItem(section, QStringList{name, only ? text(only->base) : QString(), only ? text(only->mine) : d.label.empty() ? did(d.mine, d.theirs) : d.mine ? tr("Changed") : tr("No change"),
                                                             only ? text(only->theirs) : d.label.empty() ? did(d.theirs, d.mine) : d.theirs ? tr("Changed") : tr("No change")});
        row->setData(kItem, kIndex, static_cast<uint>(i));
        row->setData(kItem, kRow, text(d.id));
        row->setCheckState(kMine, !taken.open && taken.side == Side::Mine ? Qt::Checked : Qt::Unchecked);
        row->setCheckState(kTheirs, !taken.open && taken.side == Side::Theirs ? Qt::Checked : Qt::Unchecked);
        if (taken.follows) row->setFlags(row->flags() & ~Qt::ItemIsUserCheckable); // whatever it goes with decides
        const auto what = d.label.empty() ? (d.theirs && d.theirs != What::Changed ? d.theirs : d.mine ? d.mine : d.theirs) : std::optional(What::Changed);
        row->setIcon(kItem, difference_icon(*what, theme.diagram));
        if (!single) {
            for (const auto& v : d.values) {
                auto* line = new QTreeWidgetItem(row, QStringList{text(v.label), text(v.base), text(v.mine), text(v.theirs)});
                line->setData(kItem, kIndex, static_cast<uint>(i));
                line->setData(kItem, kRow, text(d.id) + "/" + text(v.label));
                line->setFlags(line->flags() & ~Qt::ItemIsUserCheckable);
            }
        }
    }
    for (auto* s : sections) {
        if (!s) continue;
        s->setText(kItem, tr("%1 (%2)").arg(s->text(kItem)).arg(s->childCount()));
        tree_->addTopLevelItem(s);
    }
    QTreeWidgetItem* current = nullptr;
    for (QTreeWidgetItemIterator it(tree_); *it; ++it) {
        const QString key = (*it)->data(kItem, kRow).toString();
        const bool question = (*it)->parent() && (*it)->parent() == sections[kAsked];
        const bool open = !(*it)->parent() ? *it != sections[kQuiet] : question; // values only where they are needed to choose
        (*it)->setExpanded(open != folded_.contains(key));
        if (!selected.isEmpty() && key == selected) current = *it;
        for (int c = 0; c < 4; ++c) (*it)->setToolTip(c, (*it)->text(c));
    }
    if (current) tree_->setCurrentItem(current);
    tree_->verticalScrollBar()->setValue(scrolled);

    const int open = static_cast<int>(result_->open);
    const QString fits = together == 1 ? tr("1 change fits together") : tr("%1 changes fit together").arg(together);
    summary_->setText(open == 0 ? (file_ ? tr("Ready. %1.") : tr("Ready to save. %1.")).arg(fits) : open == 1 ? tr("1 left to choose. %1.").arg(fits) : tr("%1 left to choose. %2.").arg(open).arg(fits));
    save_->setEnabled(open == 0);
    save_->setToolTip(open ? tr("Choose a version for everything under Choose One first") : file_ ? tr("Make the ticked changes in this study") : tr("Save the file with the ticked changes of both"));
    all_mine_->setVisible(open > 1);
    all_theirs_->setVisible(open > 1);
    QStringList notes;
    for (const auto& n : result_->notes) notes << text(n);
    if (merge_->by_number()) {
        notes << tr("The file comes from a version of Vail that did not give each item an identity, so items were matched by number. "
                    "If both of you added something, check that it is not taken for the same item.");
    }
    notes_->setText(notes.join("\n"));
    notes_->setVisible(!notes.isEmpty());
    filling_ = false;
}

} // namespace vail::app
