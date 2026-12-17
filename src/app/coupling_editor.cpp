#include "coupling_editor.hpp"

#include "form_kit.hpp"

#include <vail/edit/coupling.hpp>

#include <QApplication>
#include <QClipboard>
#include <QComboBox>
#include <QHeaderView>
#include <QKeyEvent>
#include <QLocale>
#include <QPushButton>
#include <QSettings>
#include <QStandardItemModel>
#include <QStyledItemDelegate>
#include <QTableWidget>
#include <QTimer>

#include <algorithm>
#include <cmath>
#include <set>
#include <utility>

namespace vail::app {

namespace {

enum Units { Ohms, OhmsPerMile, PerUnit };

/// Lists for the line and its direction. Other cells are plain text.
class CouplingDelegate : public QStyledItemDelegate {
public:
    using Options = std::function<std::vector<std::pair<QString, int>>()>;

    CouplingDelegate(CouplingEditor* editor, Options lines) : QStyledItemDelegate(editor), editor_(editor), lines_(std::move(lines)) {}

    QWidget* createEditor(QWidget* parent, const QStyleOptionViewItem& option, const QModelIndex& index) const override {
        if (index.column() > CouplingEditor::Runs) return QStyledItemDelegate::createEditor(parent, option, index);
        auto* box = new QComboBox(parent);
        if (index.column() == CouplingEditor::Line) {
            for (const auto& [name, id] : lines_()) box->addItem(name, id);
        } else {
            box->addItem(tr("Same way"), 0);
            box->addItem(tr("Opposite"), 1);
        }
        connect(box, &QComboBox::activated, editor_, [this, box, row = index.row(), column = index.column()] {
            const int value = box->currentData().toInt();
            emit const_cast<CouplingDelegate*>(this)->closeEditor(box);
            // After the list is gone, as the table is filled again.
            QTimer::singleShot(0, editor_, [this, row, column, value] {
                if (column == CouplingEditor::Line) editor_->choose_line(row, value);
                else editor_->choose_direction(row, value != 0);
            });
        });
        QTimer::singleShot(0, box, &QComboBox::showPopup);
        return box;
    }
    void setEditorData(QWidget* widget, const QModelIndex& index) const override {
        if (auto* box = qobject_cast<QComboBox*>(widget)) box->setCurrentIndex(box->findData(index.data(Qt::UserRole)));
        else QStyledItemDelegate::setEditorData(widget, index);
    }
    void setModelData(QWidget* widget, QAbstractItemModel* model, const QModelIndex& index) const override {
        if (!qobject_cast<QComboBox*>(widget)) QStyledItemDelegate::setModelData(widget, model, index);
    }

private:
    CouplingEditor* editor_;
    Options lines_;
};

} // namespace

Real tidy_percent(Real percent) {
    if (percent < 1.5) return 0.0;
    if (percent > 98.5) return 100.0;
    return std::round(percent);
}

CouplingEditor::CouplingEditor(const NetworkModel& net, int line_id, std::function<Real()> miles, QWidget* parent)
    : QWidget(parent), net_(net), line_(line_id), miles_(std::move(miles)), table_(new QTableWidget(0, Columns)), units_(new QComboBox),
      remove_(new QPushButton(tr("Remove"))), note_(muted()) {
    for (const auto& m : net.mutuals()) {
        if (m.line1_id != line_id && m.line2_id != line_id) continue;
        couplings_.push_back(m);
        if (std::abs(m.zm0_pu()) > 0.0) opposite_.emplace(other_of(m), edit::runs_opposite(m));
    }

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(16, 12, 16, 12);
    layout->setSpacing(8);
    table_->setObjectName("couplings");
    table_->verticalHeader()->hide();
    table_->verticalHeader()->setDefaultSectionSize(26);
    table_->verticalHeader()->setMinimumSectionSize(22);
    table_->setSelectionMode(QAbstractItemView::ContiguousSelection);
    table_->setEditTriggers(QAbstractItemView::DoubleClicked | QAbstractItemView::EditKeyPressed | QAbstractItemView::AnyKeyPressed);
    table_->setMinimumHeight(150);
    auto* header = table_->horizontalHeader();
    header->setHighlightSections(false);
    header->setMinimumSectionSize(40);
    for (int c = 0; c < Columns; ++c) {
        header->setSectionResizeMode(c, c == Line ? QHeaderView::Stretch : QHeaderView::Interactive);
        if (c != Line) table_->setColumnWidth(c, c == Runs ? 82 : c == OtherFrom || c == OtherTo ? 72 : 62);
    }
    table_->setItemDelegate(new CouplingDelegate(this, [this] {
        std::vector<std::pair<QString, int>> lines;
        for (const int id : edit::neighbor_lines(net_, line_)) lines.emplace_back(QString::fromStdString(line(id).name), id);
        return lines;
    }));
    table_->installEventFilter(this);
    layout->addWidget(table_, 1);

    auto* row = new QHBoxLayout;
    row->setSpacing(8);
    units_->setObjectName("coupling_units");
    units_->addItem(tr("Ohms"));
    units_->addItem(tr("Ohms per mile"));
    units_->addItem(tr("Per unit on %1 MVA").arg(net.base_mva()));
    units_->setCurrentIndex(std::clamp(QSettings().value("coupling_units", 0).toInt(), 0, 2));
    row->addWidget(form_label(tr("R and X in"), 64));
    row->addWidget(units_);
    row->addStretch();
    remove_->setObjectName("remove_coupling");
    remove_->setAutoDefault(false); // Enter in the table accepts the dialog
    row->addWidget(remove_);
    layout->addLayout(row);
    note_->setObjectName("coupling_note");
    layout->addWidget(note_);

    connect(table_, &QTableWidget::cellClicked, this, [this](int r, int c) { // a list opens with one click
        if (c == Line || (c == Runs && r < static_cast<int>(couplings_.size()))) table_->editItem(table_->item(r, c));
    });
    connect(table_, &QTableWidget::itemChanged, this, [this](QTableWidgetItem* item) {
        const int r = item->row(), c = item->column();
        const QString text = item->text();
        QTimer::singleShot(0, this, &CouplingEditor::refresh); // the view is still busy with this cell
        if (!set_cell(r, c, text)) note_->setText(tr("\"%1\" is not a number.").arg(text));
    });
    connect(table_, &QTableWidget::itemSelectionChanged, this, &CouplingEditor::update_note);
    connect(units_, &QComboBox::activated, this, [this](int choice) {
        QSettings().setValue("coupling_units", choice);
        refresh();
    });
    connect(remove_, &QPushButton::clicked, this, &CouplingEditor::remove_rows);
    refresh();
}

void CouplingEditor::showEvent(QShowEvent* event) {
    QWidget::showEvent(event);
    refresh(); // the length may be another one by now
}

bool CouplingEditor::eventFilter(QObject* watched, QEvent* event) {
    if (watched == table_ && event->type() == QEvent::KeyPress) {
        const auto* key = static_cast<QKeyEvent*>(event);
        if (key->matches(QKeySequence::Copy)) {
            copy();
            return true;
        }
        if (key->matches(QKeySequence::Paste)) {
            paste(QApplication::clipboard()->text());
            return true;
        }
    }
    return QWidget::eventFilter(watched, event);
}

const TransmissionLine& CouplingEditor::line(int id) const {
    return *std::find_if(net_.lines().begin(), net_.lines().end(), [id](const auto& l) { return l.id == id; });
}

Real& CouplingEditor::percent(MutualCouplingPair& m, int column) const {
    const bool start = column == From || column == OtherFrom;
    const bool first = (m.line1_id == line_) == (column == From || column == To);
    return first ? (start ? m.from_pct_1 : m.to_pct_1) : (start ? m.from_pct_2 : m.to_pct_2);
}

bool CouplingEditor::guess_direction(int other) const { return edit::likely_opposite(line(line_), line(other)); }

Real CouplingEditor::factor(MutualCouplingPair& m) const {
    const int other = other_of(m);
    const auto known = opposite_.find(other);
    const Real sign = (known != opposite_.end() ? known->second : guess_direction(other)) ? -1.0 : 1.0; // the direction has a column of its own
    if (units_->currentIndex() == PerUnit) return sign;
    const Real miles = units_->currentIndex() == OhmsPerMile ? miles_() * (percent(m, To) - percent(m, From)) / 100.0 : 1.0;
    return sign * (miles > 0.0 ? miles : 1.0) / edit::coupling_base_ohms(net_, line(line_), line(other));
}

void CouplingEditor::choose_line(int row, int other) {
    if (row < 0 || other == line_ || std::none_of(net_.lines().begin(), net_.lines().end(), [other](const auto& l) { return l.id == other; })) return;
    opposite_.emplace(other, guess_direction(other));
    changed_ = true;
    if (row < static_cast<int>(couplings_.size())) { // the same numbers, with another line
        MutualCouplingPair& m = couplings_[static_cast<std::size_t>(row)];
        const Real before = factor(m);
        (m.line1_id == line_ ? m.line2_id : m.line1_id) = other;
        const Real ratio = factor(m) / before;
        m.rm0_pu *= ratio;
        m.xm0_pu *= ratio;
        refresh();
        return;
    }
    // Along the longest part that is not coupled with this line yet.
    std::vector<std::pair<Real, Real>> taken;
    for (auto& m : couplings_) {
        if (other_of(m) == other) taken.emplace_back(percent(m, From), percent(m, To));
    }
    std::sort(taken.begin(), taken.end());
    taken.emplace_back(100.0, 100.0);
    std::array<Real, 2> best{0.0, 0.0};
    Real at = 0.0;
    for (const auto& [from, to] : taken) {
        if (from - at > best[1] - best[0]) best = {at, from};
        at = std::max(at, to);
    }
    if (best[1] - best[0] < 1.0) best = {0.0, 100.0}; // problem() says that they overlap
    const bool turned = opposite_[other];
    add({line_, other, best, turned ? std::array<Real, 2>{100.0 - best[1], 100.0 - best[0]} : best, turned});
}

void CouplingEditor::add(const DrawnCoupling& drawn) {
    if (std::none_of(couplings_.begin(), couplings_.end(), [&](const auto& m) { return other_of(m) == drawn.other; })) opposite_[drawn.other] = drawn.opposite;
    MutualCouplingPair m;
    m.uid = new_identity();
    m.line1_id = line_;
    m.line2_id = drawn.other;
    m.from_pct_1 = drawn.mine[0];
    m.to_pct_1 = drawn.mine[1];
    m.from_pct_2 = drawn.facing[0];
    m.to_pct_2 = drawn.facing[1];
    couplings_.push_back(m);
    changed_ = true;
    refresh();
    table_->setCurrentCell(static_cast<int>(couplings_.size()) - 1, R); // the impedance is what is needed next
    table_->setFocus();
}

void CouplingEditor::choose_direction(int row, bool opposite) {
    if (row < 0 || row >= static_cast<int>(couplings_.size())) return;
    const int other = other_of(couplings_[static_cast<std::size_t>(row)]);
    const Real before = factor(couplings_[static_cast<std::size_t>(row)]);
    opposite_[other] = opposite;
    if (factor(couplings_[static_cast<std::size_t>(row)]) == before) return;
    for (auto& m : couplings_) {
        if (other_of(m) != other) continue;
        m.rm0_pu = -m.rm0_pu;
        m.xm0_pu = -m.xm0_pu;
    }
    changed_ = true;
    refresh();
}

void CouplingEditor::remove_rows() {
    std::set<int, std::greater<>> rows;
    for (const auto* item : table_->selectedItems()) rows.insert(item->row());
    for (const int r : rows) {
        if (r >= static_cast<int>(couplings_.size())) continue;
        couplings_.erase(couplings_.begin() + r);
        changed_ = true;
    }
    refresh();
}

bool CouplingEditor::set_cell(int row, int column, const QString& typed) {
    const QString text = typed.trimmed();
    if (column == Line) {
        const auto it = std::find_if(net_.lines().begin(), net_.lines().end(), [&](const auto& l) { return l.id != line_ && text.compare(QString::fromStdString(l.name), Qt::CaseInsensitive) == 0; });
        if (it == net_.lines().end()) return false;
        choose_line(row, it->id);
        return true;
    }
    if (row < 0 || row >= static_cast<int>(couplings_.size())) return false;
    if (column == Runs) {
        choose_direction(row, text.startsWith(tr("Opposite"), Qt::CaseInsensitive));
        return true;
    }
    MutualCouplingPair& m = couplings_[static_cast<std::size_t>(row)];
    bool ok = false;
    const Real v = text.isEmpty() ? 0.0 : QLocale::c().toDouble(QString(text).remove('%').trimmed(), &ok);
    if ((!ok && !text.isEmpty()) || !std::isfinite(v)) return false;
    if (column >= R) {
        (column == R ? m.rm0_pu : m.xm0_pu) = v * factor(m);
    } else { // with ohms per mile, the impedance follows the length
        const Real before = factor(m);
        percent(m, column) = v;
        if (const Real after = factor(m); after != before) {
            m.rm0_pu *= after / before;
            m.xm0_pu *= after / before;
        }
    }
    changed_ = true;
    return true;
}

void CouplingEditor::copy() const {
    const auto ranges = table_->selectedRanges();
    if (ranges.empty()) return;
    QStringList rows;
    for (int r = ranges.front().topRow(); r <= std::min(ranges.front().bottomRow(), static_cast<int>(couplings_.size()) - 1); ++r) {
        QStringList cells;
        for (int c = ranges.front().leftColumn(); c <= ranges.front().rightColumn(); ++c) cells << table_->item(r, c)->text();
        rows << cells.join('\t');
    }
    QApplication::clipboard()->setText(rows.join('\n'));
}

void CouplingEditor::paste(const QString& text) {
    const int top = table_->currentRow(), left = table_->currentColumn();
    if (top < 0 || left < 0) return;
    QStringList rows = QString(text).remove('\r').split('\n');
    while (!rows.isEmpty() && rows.back().isEmpty()) rows.removeLast();
    int skipped = 0;
    for (int r = 0; r < rows.size(); ++r) {
        const QStringList cells = rows[r].split('\t');
        for (int c = 0; c < cells.size() && left + c < Columns; ++c) skipped += set_cell(top + r, left + c, cells[c]) ? 0 : 1;
    }
    refresh();
    table_->setCurrentCell(top, left);
    if (skipped > 0) note_->setText(tr("%n cell(s) could not be pasted. Lines have to be in the study, and the rest has to be numbers.", nullptr, skipped));
}

void CouplingEditor::refresh() {
    const Real miles = miles_();
    if (auto* model = qobject_cast<QStandardItemModel*>(units_->model())) model->item(OhmsPerMile)->setEnabled(miles > 0.0);
    if (miles <= 0.0 && units_->currentIndex() == OhmsPerMile) units_->setCurrentIndex(Ohms);
    const QString unit = units_->currentIndex() == Ohms ? tr("Ω") : units_->currentIndex() == OhmsPerMile ? tr("Ω/mi") : tr("pu");
    table_->setHorizontalHeaderLabels({tr("Runs next to"), tr("Direction"), tr("This line\nfrom %"), tr("This line\nto %"), tr("Other line\nfrom %"), tr("Other line\nto %"),
                                       tr("R0m\n%1").arg(unit), tr("X0m\n%1").arg(unit)});

    const Theme& theme = ThemeManager::instance().current();
    const int rows = static_cast<int>(couplings_.size());
    {
        const QSignalBlocker quiet(table_);
        table_->setRowCount(rows + 1);
        for (int r = 0; r <= rows; ++r) {
            std::array<QString, Columns> texts;
            int other = 0;
            bool opposite = false, wrong = false;
            if (r < rows) {
                MutualCouplingPair& m = couplings_[static_cast<std::size_t>(r)];
                other = other_of(m);
                const Real f = factor(m);
                opposite = f < 0.0;
                const auto number = [](Real v) { return QString::number(v + 0.0, 'g', 6); }; // no "-0"
                const bool empty = std::abs(m.zm0_pu()) == 0.0;
                texts = {QString::fromStdString(line(other).name), opposite ? tr("Opposite") : tr("Same way"), number(percent(m, From)), number(percent(m, To)),
                         number(percent(m, OtherFrom)), number(percent(m, OtherTo)), empty ? QString() : number(m.rm0_pu / f), empty ? QString() : number(m.xm0_pu / f)};
                wrong = !empty && edit::coupling_problem(net_, m).has_value();
            } else {
                texts[Line] = tr("Add a line...");
            }
            for (int c = 0; c < Columns; ++c) {
                auto* item = table_->item(r, c);
                if (!item) table_->setItem(r, c, item = new QTableWidgetItem);
                item->setText(texts[static_cast<std::size_t>(c)]);
                item->setData(Qt::UserRole, c == Line ? other : opposite ? 1 : 0);
                item->setToolTip(c == Line && r < rows ? item->text() : QString());
                item->setTextAlignment((c >= From ? Qt::AlignRight : Qt::AlignLeft) | Qt::AlignVCenter);
                item->setForeground(r == rows ? theme.muted : wrong && c >= From ? theme.diagram.fault : theme.text);
                item->setFlags(r < rows || c == Line ? Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsEditable : Qt::ItemFlags(Qt::ItemIsEnabled));
            }
        }
    }
    units_->setEnabled(rows > 0);
    update_note();
}

void CouplingEditor::update_note() {
    const int row = table_->currentRow();
    const bool there = row >= 0 && row < static_cast<int>(couplings_.size());
    remove_->setEnabled(there);
    if (!there) {
        note_->setText(net_.lines().size() < 2 ? tr("There is no other line in this study.") : tr("Percentages count from the first bus of each line."));
        return;
    }
    const auto& m = couplings_[static_cast<std::size_t>(row)];
    if (std::abs(m.zm0_pu()) == 0.0) {
        note_->setText(tr("Enter the zero-sequence impedance between the two lines along the section."));
    } else if (const auto wrong = edit::coupling_problem(net_, m)) {
        note_->setText(QString::fromStdString(*wrong));
    } else if (const auto strength = edit::coupling_strength(net_, m)) {
        note_->setText(tr("%1% of the zero-sequence impedance that the lines have themselves along the section.").arg(100.0 * *strength, 0, 'f', 0));
    }
}

QString CouplingEditor::problem(const NetworkModel& net) {
    if (!changed_) return {};
    for (std::size_t i = 0; i < couplings_.size(); ++i) {
        QString wrong;
        if (const auto text = edit::coupling_problem(net, couplings_[i])) wrong = QString::fromStdString(*text);
        for (std::size_t j = 0; j < i && wrong.isEmpty(); ++j) {
            if (edit::couplings_overlap(couplings_[i], couplings_[j])) wrong = tr("Two coupled sections of the same lines overlap.");
        }
        if (wrong.isEmpty()) continue;
        table_->setCurrentCell(static_cast<int>(i), std::abs(couplings_[i].zm0_pu()) == 0.0 ? X : From);
        return wrong;
    }
    return {};
}

void CouplingEditor::store(NetworkModel& net) const {
    if (!changed_) return;
    auto& all = net.mutuals_mut();
    std::erase_if(all, [this](const auto& m) {
        return (m.line1_id == line_ || m.line2_id == line_) && std::none_of(couplings_.begin(), couplings_.end(), [&m](const auto& c) { return c.id == m.id; });
    });
    for (const auto& c : couplings_) {
        const auto it = c.id == 0 ? all.end() : std::find_if(all.begin(), all.end(), [&c](const auto& m) { return m.id == c.id; });
        if (it != all.end()) *it = c;
        else net.add_mutual_coupling(c);
    }
}

} // namespace vail::app
