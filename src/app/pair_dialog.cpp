#include "pair_dialog.hpp"

#include "cases.hpp"
#include "form_kit.hpp"

#include <vale/protection/coordination.hpp>

#include <QCheckBox>
#include <QComboBox>
#include <QGridLayout>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>

namespace vale::app {

using study::ElementPair;
using study::PairKind;

namespace {

const protection::RelayGroup* find_relay(const Study& study, int id) {
    const auto it = std::find_if(study.relay_groups.begin(), study.relay_groups.end(), [id](const auto& rg) { return rg.id == id; });
    return it == study.relay_groups.end() ? nullptr : &*it;
}

} // namespace

PairDialog::PairDialog(const Study& study, study::PairSettings& draft, bool is_new, QWidget* parent)
    : QDialog(parent), study_(study), draft_(draft), is_new_(is_new), primary_(new QComboBox), backup_(new QComboBox), kind_(new QComboBox), rule_(muted()),
      margin_(new UnitEdit("s")), area_(new QScrollArea), notes_(new QPlainTextEdit(QString::fromStdString(draft.notes))), problem_(new QLabel), sees_(new QCheckBox(tr("The backup has to see every fault on the primary's line"))) {
    setWindowTitle(is_new ? tr("New Coordination Pair") : tr("Trip Matrix"));
    for (const auto& rg : study.relay_groups) {
        for (QComboBox* box : {primary_, backup_}) box->addItem(QString::fromStdString(rg.name), rg.id);
    }
    kind_->addItem(tr("Time: the backup waits"), static_cast<int>(PairKind::Time));
    kind_->addItem(tr("Blocking: the reverse element sees the fault"), static_cast<int>(PairKind::Blocking));
    for (QComboBox* box : {primary_, backup_, kind_}) box->setEnabled(is_new);

    auto* form = new QFormLayout;
    form->setHorizontalSpacing(14);
    form->addRow(form_label(tr("Primary")), primary_);
    form->addRow(form_label(tr("Backup")), backup_);
    form->addRow(form_label(tr("Kind")), kind_);
    form->addRow(form_label(tr("Smallest margin")), margin_);
    if (draft.min_margin_sec) margin_->setText(QString::number(*draft.min_margin_sec, 'g', 6));
    margin_->setPlaceholderText(tr("%1, as for all pairs").arg(study.cases.coordination.min_margin_sec, 0, 'g', 6));

    auto* automatic = new QPushButton(tr("Back to Automatic"));
    automatic->setAutoDefault(false);
    automatic->setToolTip(tr("Tick what Vale would"));
    auto* head = new QHBoxLayout;
    head->addWidget(titled(tr("Trip matrix")));
    head->addStretch();
    head->addWidget(automatic);
    area_->setWidgetResizable(true);
    area_->setFrameShape(QFrame::NoFrame);
    notes_->setObjectName("notes");
    notes_->setFixedHeight(52);
    notes_->setTabChangesFocus(true);
    notes_->setPlaceholderText(tr("Notes"));

    auto* body = new QVBoxLayout;
    body->setContentsMargins(16, 16, 16, 16);
    body->setSpacing(10);
    body->addLayout(form);
    body->addSpacing(4);
    body->addLayout(head);
    body->addWidget(rule_);
    body->addWidget(area_, 1);
    body->addWidget(sees_);
    body->addWidget(notes_);
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    layout->addLayout(body, 1);
    layout->addWidget(foot(this, problem_));

    choose(draft.key());
    if (is_new && primary_->count() > 1 && primary_->currentIndex() == backup_->currentIndex()) backup_->setCurrentIndex(primary_->currentIndex() == 0 ? 1 : 0);
    follow_relays();
    if (!is_new) build_matrix(study::matrix_of(study, draft));
    for (QComboBox* box : {primary_, backup_, kind_}) connect(box, &QComboBox::currentIndexChanged, this, &PairDialog::follow_relays);
    connect(automatic, &QPushButton::clicked, this, &PairDialog::follow_relays);
    resize(560, 620);
}

void PairDialog::choose(const study::PairKey& key) {
    if (const int i = primary_->findData(key.primary_id); i >= 0) primary_->setCurrentIndex(i);
    if (const int i = backup_->findData(key.backup_id); i >= 0) backup_->setCurrentIndex(i);
    kind_->setCurrentIndex(static_cast<int>(key.kind));
}

study::PairSettings PairDialog::described() const {
    study::PairSettings p;
    p.primary_id = primary_->currentData().toInt();
    p.backup_id = backup_->currentData().toInt();
    p.kind = static_cast<PairKind>(kind_->currentData().toInt());
    return p;
}

void PairDialog::follow_relays() {
    const bool blocking = described().kind == PairKind::Blocking;
    margin_->setEnabled(!blocking);
    sees_->setVisible(!blocking);
    rule_->setText(blocking ? tr("Each ticked element of the backup must not see a fault that no ticked element of the primary sees.")
                            : tr("Each tick is a check of its own: the backup's element has to wait for the primary's. Vale ticks the usual ones. Tick any other two, such as a zone and an overcurrent, to compare their times."));
    build_matrix(study::matrix_of(study_, described()));
    problem_->clear();
}

void PairDialog::build_matrix(const std::vector<ElementPair>& ticked) {
    cells_.clear();
    auto* sheet = new QWidget;
    auto* grid = new QGridLayout(sheet);
    grid->setContentsMargins(0, 4, 0, 4);
    grid->setHorizontalSpacing(2);
    grid->setVerticalSpacing(2);
    const auto pair = described();
    const auto* p = find_relay(study_, pair.primary_id);
    const auto* b = find_relay(study_, pair.backup_id);
    auto rows = p ? protection::matrix_elements(*p, pair.kind) : std::vector<protection::MatrixElement>();
    auto columns = b ? protection::matrix_elements(*b, pair.kind) : std::vector<protection::MatrixElement>();
    if (rows.empty() || columns.empty()) {
        grid->addWidget(muted(tr("Both relays need at least one element in use.")), 0, 0);
        area_->setWidget(sheet);
        return;
    }
    if (pair.kind == PairKind::Time) {
        protection::MatrixElement any;
        any.id = protection::kAnyElement;
        rows.insert(rows.begin(), any);
        columns.insert(columns.begin(), any);
        sees_->setChecked(std::find(ticked.begin(), ticked.end(), protection::kBackupSees) != ticked.end());
        cells_[protection::kBackupSees] = sees_;
    }
    const auto name_of = [this](const std::string& id) { return id == protection::kAnyElement ? tr("Any") : QString::fromStdString(id); };
    const auto header = [this, &name_of](const protection::MatrixElement& e, bool row) {
        auto* h = new QToolButton;
        h->setProperty("tool", true);
        h->setText(name_of(e.id));
        h->setToolTip((e.id == protection::kAnyElement ? tr("Whichever element of this relay trips first. ") : e.reverse ? tr("Looks in reverse. ") : e.needs_channel ? tr("Needs a channel to the other end. ") : QString()) +
                      (row ? tr("Click to tick or clear the row.") : tr("Click to tick or clear the column.")));
        connect(h, &QToolButton::clicked, this, [this, row, id = e.id] { tick_line(row, id); });
        return h;
    };
    grid->addWidget(muted(tr("%1 down, %2 across").arg(QString::fromStdString(p->name), QString::fromStdString(b->name))), 0, 0, 1, static_cast<int>(columns.size()) + 1);
    for (std::size_t c = 0; c < columns.size(); ++c) grid->addWidget(header(columns[c], false), 1, static_cast<int>(c) + 1, Qt::AlignCenter);
    for (std::size_t r = 0; r < rows.size(); ++r) {
        const int at = static_cast<int>(r) + 2;
        grid->addWidget(header(rows[r], true), at, 0, Qt::AlignLeft | Qt::AlignVCenter);
        for (std::size_t c = 0; c < columns.size(); ++c) {
            auto* box = new QCheckBox;
            const ElementPair key{rows[r].id, columns[c].id};
            box->setChecked(std::find(ticked.begin(), ticked.end(), key) != ticked.end());
            box->setToolTip(tr("%1 with %2").arg(name_of(key.primary), name_of(key.backup)));
            box->setAccessibleName(box->toolTip());
            grid->addWidget(box, at, static_cast<int>(c) + 1, Qt::AlignCenter);
            cells_[key] = box;
        }
    }
    grid->setColumnStretch(static_cast<int>(columns.size()) + 1, 1);
    grid->setRowStretch(static_cast<int>(rows.size()) + 2, 1);
    area_->setWidget(sheet);
}

QCheckBox* PairDialog::cell(const std::string& primary, const std::string& backup) const {
    const auto it = cells_.find({primary, backup});
    return it == cells_.end() ? nullptr : it->second;
}

void PairDialog::tick_line(bool row, const std::string& id) {
    std::vector<QCheckBox*> line;
    for (const auto& [key, box] : cells_) {
        if (box != sees_ && (row ? key.primary : key.backup) == id) line.push_back(box);
    }
    const bool all = std::all_of(line.begin(), line.end(), [](const QCheckBox* b) { return b->isChecked(); });
    for (QCheckBox* b : line) b->setChecked(!all);
}

void PairDialog::accept() {
    auto pair = described();
    QString problem = QString::fromStdString(study::pair_problem(study_, pair.key()).value_or(""));
    if (!is_new_) problem.clear(); // a relay may be out of service for now
    if (is_new_ && problem.isEmpty() && study::pair_of(study_, pair.key())) problem = tr("There is already a pair of these two.");
    std::optional<Real> margin;
    if (const QString text = margin_->text().trimmed(); problem.isEmpty() && !text.isEmpty()) {
        bool ok = false;
        margin = text.toDouble(&ok);
        if (!ok || *margin <= 0.0) problem = tr("The margin should be a number greater than zero, or empty.");
    }
    problem_->setText(problem);
    if (!problem.isEmpty()) return;
    if (is_new_) {
        pair.added = true;
        draft_ = pair;
    }
    draft_.min_margin_sec = margin;
    draft_.notes = notes_->toPlainText().toStdString();
    std::vector<ElementPair> ticked;
    for (const auto& [key, box] : cells_) {
        if (box->isChecked()) ticked.push_back(key);
    }
    if (!cells_.empty()) study::set_matrix(study_, draft_, ticked);
    QDialog::accept();
}

} // namespace vale::app
