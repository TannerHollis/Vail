#include "compare_panel.hpp"

#include "form_kit.hpp"
#include "results_panel.hpp"

#include <QCheckBox>
#include <QFileDialog>
#include <QMessageBox>
#include <QPushButton>
#include <QScrollBar>
#include <QSignalBlocker>
#include <QTreeWidget>
#include <QVBoxLayout>

#include <algorithm>
#include <array>
#include <iterator>

namespace vail::app {

namespace {

using project::ItemChange;
using project::RecordKind;
using project::Topic;

enum Column { kItem, kChange, kBefore, kAfter };
constexpr int kIndex = Qt::UserRole;   // which change a row is about
constexpr int kRow = Qt::UserRole + 1; // what it stands for, also in the next comparison

QString text(const std::string& s) { return QString::fromStdString(s); }

QString heading(RecordKind kind) {
    static const char* const kTexts[] = {
        QT_TRANSLATE_NOOP("ComparePanel", "Substations"), QT_TRANSLATE_NOOP("ComparePanel", "Buses"), QT_TRANSLATE_NOOP("ComparePanel", "Lines"),
        QT_TRANSLATE_NOOP("ComparePanel", "Mutual coupling"), QT_TRANSLATE_NOOP("ComparePanel", "Transformers"),
        QT_TRANSLATE_NOOP("ComparePanel", "Three-winding transformers"), QT_TRANSLATE_NOOP("ComparePanel", "Generators"),
        QT_TRANSLATE_NOOP("ComparePanel", "Inverters"), QT_TRANSLATE_NOOP("ComparePanel", "Loads"), QT_TRANSLATE_NOOP("ComparePanel", "Shunts"),
        QT_TRANSLATE_NOOP("ComparePanel", "Grounding banks"), QT_TRANSLATE_NOOP("ComparePanel", "Relay groups"), "", "", "", "",
        QT_TRANSLATE_NOOP("ComparePanel", "Power flow cases"), QT_TRANSLATE_NOOP("ComparePanel", "Fault cases"), QT_TRANSLATE_NOOP("ComparePanel", "Studies"),
        QT_TRANSLATE_NOOP("ComparePanel", "Contingencies"), QT_TRANSLATE_NOOP("ComparePanel", "Coordination pairs"),
        QT_TRANSLATE_NOOP("ComparePanel", "Cases of pairs"), QT_TRANSLATE_NOOP("ComparePanel", "Reach of relays")};
    static_assert(std::size(kTexts) == static_cast<std::size_t>(RecordKind::Coverage) + 1);
    return ComparePanel::tr(kTexts[static_cast<int>(kind)]);
}

/// Parts are listed under their relay group.
bool is_part(RecordKind kind) {
    return kind == RecordKind::Device || kind == RecordKind::Overcurrent || kind == RecordKind::Zone || kind == RecordKind::Differential;
}

QString what_text(ItemChange::What what) {
    return what == ItemChange::What::Added ? ComparePanel::tr("Added") : what == ItemChange::What::Deleted ? ComparePanel::tr("Deleted") : ComparePanel::tr("Changed");
}

} // namespace

ComparePanel::ComparePanel(QWidget* parent)
    : QWidget(parent), title_(titled({})), summary_(muted()), note_(strip()), search_(new QLineEdit), drawing_(new QCheckBox), results_(new QCheckBox),
      save_(new QPushButton(tr("Save as Table..."))), tree_(new QTreeWidget) {
    QHBoxLayout* row = nullptr;
    auto* top = bar(row);
    row->setSpacing(12);
    row->addWidget(title_);
    summary_->setWordWrap(false);
    for (QLabel* l : {title_, summary_}) {
        l->setTextFormat(Qt::PlainText); // file names are not markup
        l->setMinimumWidth(40);          // cut off rather than widening the panel
    }
    row->addWidget(summary_, 1);
    search_->setPlaceholderText(tr("Filter"));
    search_->setClearButtonEnabled(true);
    search_->setMaximumWidth(180);
    row->addWidget(search_);
    drawing_->setToolTip(tr("Also list what only moved on the diagram"));
    results_->setToolTip(tr("Also list accepted results, and what searches for worst cases found"));
    row->addWidget(drawing_);
    row->addWidget(results_);
    row->addWidget(save_);
    auto* stop = new QPushButton(tr("Stop Comparing"));
    row->addWidget(stop);

    tree_->setObjectName("roomy");
    tree_->setHeaderLabels({tr("Item"), tr("Change"), tr("Before"), tr("Now")});
    tree_->setAlternatingRowColors(true);
    tree_->setUniformRowHeights(true);
    tree_->setFrameShape(QFrame::NoFrame);
    tree_->header()->setSectionsMovable(false);
    tree_->setColumnWidth(kItem, 330);
    tree_->setColumnWidth(kChange, 90);
    tree_->setColumnWidth(kBefore, 260);

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    layout->addWidget(top);
    layout->addWidget(tree_, 1);
    layout->addWidget(note_);
    note_->setTextFormat(Qt::PlainText);

    const auto refilter = [this] {
        fill();
        emit filtered();
    };
    connect(search_, &QLineEdit::textChanged, this, refilter);
    connect(drawing_, &QCheckBox::toggled, this, refilter);
    connect(results_, &QCheckBox::toggled, this, refilter);
    connect(save_, &QPushButton::clicked, this, &ComparePanel::save_table);
    connect(stop, &QPushButton::clicked, this, &ComparePanel::stop_requested);
    connect(tree_, &QTreeWidget::currentItemChanged, this, [this](QTreeWidgetItem* item) {
        const QVariant at = item ? item->data(kItem, kIndex) : QVariant();
        if (at.isValid()) emit chosen(changes_.items[at.toUInt()]);
    });
    const auto fold = [this](QTreeWidgetItem* item) {
        const auto key = item->data(kItem, kRow).toString().toStdString();
        if (!folded_.erase(key)) folded_.insert(key);
    };
    connect(tree_, &QTreeWidget::itemExpanded, this, fold);
    connect(tree_, &QTreeWidget::itemCollapsed, this, fold);
    // Click the same row again to come back to what it is about.
    connect(tree_, &QTreeWidget::itemClicked, this, [this](QTreeWidgetItem* item) {
        const QVariant at = item->data(kItem, kIndex);
        if (at.isValid()) emit chosen(changes_.items[at.toUInt()]);
    });
    clear();
}

void ComparePanel::show_changes(const QString& other, project::Comparison changes, bool other_file) {
    if (other != other_) folded_.clear();
    other_ = other;
    other_file_ = other_file;
    changes_ = std::move(changes);
    fill();
}

void ComparePanel::clear() { show_changes({}, {}, false); }

bool ComparePanel::wanted(Topic topic) const { return topic == Topic::Model || (topic == Topic::Drawing ? drawing_ : results_)->isChecked(); }

bool ComparePanel::wanted(const ItemChange& change) const {
    if (!wanted(change.topic())) return false;
    const QString filter = search_->text().trimmed();
    if (filter.isEmpty()) return true;
    const auto has = [&filter](const QString& s) { return s.contains(filter, Qt::CaseInsensitive); };
    if (has(text(change.name)) || has(text(change.within)) || has(project::kind_text(change.kind)) || has(what_text(change.what))) return true;
    return std::any_of(change.fields.begin(), change.fields.end(), [&](const project::FieldChange& f) {
        return wanted(f.topic) && (has(text(project::field_text(change.kind, f.field).value_or(f.field))) || has(text(f.before_text)) || has(text(f.after_text)));
    });
}

std::vector<const ItemChange*> ComparePanel::shown() const {
    std::vector<const ItemChange*> all;
    for (const auto& item : changes_.items) {
        if (wanted(item)) all.push_back(&item);
    }
    return all;
}

void ComparePanel::fill() {
    const QSignalBlocker quiet(tree_);
    const QString selected = tree_->currentItem() ? tree_->currentItem()->data(kItem, kRow).toString() : QString();
    const int scrolled = tree_->verticalScrollBar()->value();
    tree_->clear();

    const Theme& theme = ThemeManager::instance().current();
    const auto add = [&](QTreeWidgetItem* parent, const QStringList& columns, const QString& key, bool open) {
        auto* row = parent ? new QTreeWidgetItem(parent, columns) : new QTreeWidgetItem(tree_, columns);
        row->setData(kItem, kRow, key);
        for (int c = 0; c < columns.size(); ++c) row->setToolTip(c, columns[c]);
        row->setData(kChange, kRow, open); // it can only open once it has rows
        return row;
    };
    const auto add_field = [&](QTreeWidgetItem* parent, const QString& label, const project::FieldChange& f) {
        return add(parent, {label, {}, text(f.before_text), text(f.after_text)}, parent->data(kItem, kRow).toString() + "/" + text(f.field), true);
    };

    const QString filter = search_->text().trimmed();
    if (!changes_.system.empty() && filter.isEmpty()) {
        auto* group = add(nullptr, {tr("Whole study")}, "system", true);
        for (const auto& f : changes_.system) add_field(group, text(project::system_field_text(f.field).value_or(f.field)), f);
    }

    std::map<RecordKind, QTreeWidgetItem*> groups;
    std::map<int, QTreeWidgetItem*> relays;
    std::array<int, 3> counts{};
    for (std::size_t i = 0; i < changes_.items.size(); ++i) {
        const ItemChange& item = changes_.items[i];
        if (!wanted(item)) continue;
        ++counts[static_cast<std::size_t>(item.what)];
        const RecordKind listed = is_part(item.kind) ? RecordKind::RelayGroup : item.kind;
        auto*& group = groups[listed];
        if (!group) group = add(nullptr, {heading(listed)}, QString("kind %1").arg(static_cast<int>(listed)), true);
        QTreeWidgetItem* parent = group;
        if (is_part(item.kind)) {
            auto*& relay = relays[item.number];
            if (!relay) { // nothing about the group itself changed
                relay = add(group, {text(item.within), {}}, QString("relay %1").arg(item.number), true);
                relay->setData(kItem, kIndex, static_cast<uint>(i));
            }
            parent = relay;
        }
        QString name = text(item.name);
        if (is_part(item.kind)) name = tr("%1 %2").arg(text(project::kind_text(item.kind)), name);
        else if (!item.within.empty()) name = tr("%1: %2").arg(text(item.within), name);
        auto* row = add(parent, {name, what_text(item.what)}, text(project::kind_text(item.kind)) + " " + text(item.key), item.what == ItemChange::What::Changed);
        row->setIcon(kItem, difference_icon(item.what, theme.diagram));
        row->setData(kItem, kIndex, static_cast<uint>(i));
        if (item.kind == RecordKind::RelayGroup) relays[item.number] = row;
        for (const auto& f : item.fields) {
            if (item.what == ItemChange::What::Changed && !wanted(f.topic)) continue;
            auto* line = add_field(row, text(project::field_text(item.kind, f.field).value_or(f.field)), f);
            line->setData(kItem, kIndex, static_cast<uint>(i));
        }
    }
    QTreeWidgetItem* current = nullptr;
    for (QTreeWidgetItemIterator it(tree_); *it; ++it) {
        const QString key = (*it)->data(kItem, kRow).toString();
        (*it)->setExpanded((*it)->data(kChange, kRow).toBool() != folded_.contains(key.toStdString()));
        if (!selected.isEmpty() && key == selected) current = *it;
    }
    for (const auto& [kind, group] : groups) {
        QFont bold = group->font(kItem);
        bold.setBold(true);
        group->setFont(kItem, bold);
        group->setText(kItem, tr("%1 (%2)").arg(heading(kind)).arg(group->childCount()));
    }
    if (current) tree_->setCurrentItem(current);
    tree_->verticalScrollBar()->setValue(scrolled);

    const auto of = [this](Topic t) { return static_cast<int>(changes_.count(t)); };
    drawing_->setText(tr("Drawing (%1)").arg(of(Topic::Drawing)));
    results_->setText(tr("Results (%1)").arg(of(Topic::Results)));
    drawing_->setEnabled(of(Topic::Drawing) > 0);
    results_->setEnabled(of(Topic::Results) > 0);
    title_->setText(other_.isEmpty() ? QString() : tr("Changes since %1").arg(other_));
    title_->setToolTip(title_->text());
    QStringList parts;
    for (const auto what : {ItemChange::What::Added, ItemChange::What::Deleted, ItemChange::What::Changed}) {
        if (const int n = counts[static_cast<std::size_t>(what)]) parts << QString("%1 %2").arg(n).arg(what_text(what).toLower());
    }
    const bool nothing = tree_->topLevelItemCount() == 0;
    summary_->setText(other_.isEmpty()        ? QString()
                      : changes_.empty()      ? tr("No differences")
                      : !filter.isEmpty() && nothing ? tr("Nothing matches the filter")
                      : nothing               ? tr("The model is the same")
                                              : parts.join(", "));
    save_->setEnabled(!nothing);

    QStringList notes;
    if (changes_.other_base) notes << tr("The two have different bases. Values in per unit are on the base of %1.").arg(other_);
    if (changes_.by_number && other_file_) {
        notes << tr("One of the files comes from a version of Vail that did not give each item an identity, so items were matched by number. "
                    "If both files were changed since then, the same number can be something else in each.");
    }
    note_->setText(notes.join("\n"));
    note_->setVisible(!notes.isEmpty());
}

QList<QStringList> ComparePanel::rows() const {
    QList<QStringList> out{{tr("Type"), tr("Name"), tr("Part of"), tr("Change"), tr("Value"), tr("Before"), tr("Now")}};
    for (const auto& f : changes_.system) {
        out.append({tr("Whole study"), {}, {}, what_text(ItemChange::What::Changed), text(project::system_field_text(f.field).value_or(f.field)), text(f.before_text), text(f.after_text)});
    }
    for (const auto* item : shown()) {
        const QStringList head{project::kind_text(item->kind), text(item->name), text(item->within), what_text(item->what)};
        if (item->what != ItemChange::What::Changed) {
            out.append(head + QStringList{{}, {}, {}});
            continue;
        }
        for (const auto& f : item->fields) {
            if (wanted(f.topic)) out.append(head + QStringList{text(project::field_text(item->kind, f.field).value_or(f.field)), text(f.before_text), text(f.after_text)});
        }
    }
    return out;
}

void ComparePanel::save_table() {
    const QString path = QFileDialog::getSaveFileName(this, tr("Save Table"), tr("Changes.csv"), tr("CSV file (*.csv)"));
    if (path.isEmpty()) return;
    try {
        save_csv(path, rows());
    } catch (const std::exception& e) {
        QMessageBox::warning(this, tr("Save"), tr("It was not saved.\n\n%1").arg(QString::fromUtf8(e.what())));
    }
}

Differences differences_of(const std::vector<const ItemChange*>& changes, std::shared_ptr<const Study> before, const Study& after) {
    Differences out;
    const auto relay = [](const Study& s, int number) -> const protection::RelayGroup* {
        const auto it = std::find_if(s.relay_groups.begin(), s.relay_groups.end(), [number](const auto& r) { return r.id == number; });
        return it == s.relay_groups.end() ? nullptr : &*it;
    };
    for (const ItemChange* c : changes) {
        const bool of_relay = c->kind == RecordKind::RelayGroup || is_part(c->kind);
        if (c->kind == RecordKind::Mutual) {
            if (c->after_place) out.equipment.emplace(*c->after_place, ItemChange::What::Changed);
        } else if (of_relay) {
            if (!c->after_place) continue; // its line is gone too, which says it
            const auto* rg = relay(after, c->after_number);
            const End end = rg ? rg->end : relay(*before, c->before_number)->end;
            const study::StudyTerminal at{*c->after_place, end};
            const bool others = std::any_of(after.relay_groups.begin(), after.relay_groups.end(), [&at](const auto& r) { return r.branch == at.branch && r.end == at.end; });
            if (!others) out.equipment.emplace(at.branch, ItemChange::What::Changed); // no mark is left to stand out
            else if (c->kind == RecordKind::RelayGroup && c->what == ItemChange::What::Added) out.relays.insert_or_assign(at, c->what);
            else out.relays.emplace(at, ItemChange::What::Changed);
        } else if (c->kind == RecordKind::Coverage) {
            continue;
        } else if (c->what == ItemChange::What::Deleted) {
            if (c->before_place) out.gone.push_back(*c->before_place);
        } else if (c->after_place) {
            out.equipment.insert_or_assign(*c->after_place, c->what);
        }
    }
    out.before = std::move(before);
    return out;
}

Differences differences_to_come(const Study& now, std::shared_ptr<const Study> result) {
    // Seen from the result, what is only here now was added. It is about to go.
    const auto changes = project::compare(*result, now);
    std::vector<const ItemChange*> shown;
    for (const auto& c : changes.items) if (c.topic() == Topic::Model) shown.push_back(&c);
    Differences out = differences_of(shown, std::move(result), now);
    for (auto& [ref, what] : out.equipment) if (what == ItemChange::What::Added) what = ItemChange::What::Deleted;
    for (auto& [at, what] : out.relays) if (what == ItemChange::What::Added) what = ItemChange::What::Deleted;
    out.arriving = true;
    return out;
}

} // namespace vail::app
