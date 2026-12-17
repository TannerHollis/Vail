#include "study_results.hpp"

#include "form_kit.hpp"
#include "panels.hpp"

#include <QHeaderView>
#include <QPushButton>
#include <QTableWidget>
#include <QVBoxLayout>

#include <algorithm>

namespace vail::app {

namespace {

constexpr int kRef = Qt::UserRole;
constexpr int kDetails = Qt::UserRole + 1;

template <class List>
const auto* find_id(const List& all, int id) {
    const auto it = std::find_if(all.begin(), all.end(), [id](const auto& e) { return e.id == id; });
    return it == all.end() ? nullptr : &*it;
}

} // namespace

StudyRunner::StudyRunner(QObject* parent) : QObject(parent) {
    wait_.setSingleShot(true);
    wait_.setInterval(150); // several changes in a row are solved once
    connect(&wait_, &QTimer::timeout, this, &StudyRunner::start);
}

StudyRunner::~StudyRunner() {
    stop_ = true;
    if (thread_.joinable()) thread_.join();
}

void StudyRunner::request(std::shared_ptr<const Study> study, const study::Scope& scope) {
    wanted_ = std::move(study);
    scope_ = scope;
    stop_ = true; // the one at work is out of date
    wait_.start();
}

void StudyRunner::start() {
    if (thread_.joinable() || !wanted_) return; // finished() starts the next one
    stop_ = false;
    thread_ = std::thread([this, study = std::exchange(wanted_, nullptr), scope = scope_] {
        auto results = std::make_shared<study::StudyResults>();
        try {
            *results = study::evaluate(*study, scope, &stop_);
        } catch (const std::exception&) {
            // What was solved is lost, but the window goes on. Showing a contingency says what is wrong with it.
        }
        QMetaObject::invokeMethod(this, [this, results] { finished(results); }, Qt::QueuedConnection);
    });
}

void StudyRunner::finished(std::shared_ptr<const study::StudyResults> results) {
    thread_.join();
    if (wanted_) {
        if (!wait_.isActive()) start();
        return;
    }
    emit done(*results);
}

// ---------------------------------------------------------------------------

StudyResultsPanel::StudyResultsPanel(QWidget* parent)
    : QWidget(parent), title_(titled({})), summary_(muted()), accept_(new QPushButton(tr("Accept Results"))), table_(plain_list({})), details_(strip()) {
    QHBoxLayout* row = nullptr;
    auto* top = bar(row);
    row->setSpacing(12);
    row->addWidget(title_);
    summary_->setWordWrap(false);
    for (QLabel* l : {title_, summary_}) l->setMinimumWidth(40); // cut off rather than widening the panel
    row->addWidget(summary_, 1);
    row->addWidget(accept_);
    accept_->setToolTip(tr("Keep these numbers as the ones later changes are compared with"));
    details_->setTextFormat(Qt::PlainText);
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    layout->addWidget(top);
    layout->addWidget(table_, 1);
    layout->addWidget(details_);
    connect(accept_, &QPushButton::clicked, this, [this] { emit accept_requested(study_id_); });
    connect(table_, &QTableWidget::itemSelectionChanged, this, &StudyResultsPanel::show_details);
    connect(table_, &QTableWidget::cellDoubleClicked, this, [this](int at, int) { emit run_requested(table_->item(at, 0)->data(kRef).value<CaseRef>()); });
    fill();
}

void StudyResultsPanel::show_study(std::shared_ptr<const Study> study, int study_id, const study::StudyResults* results) {
    study_ = std::move(study);
    study_id_ = study_id;
    waiting_ = !results;
    if (results) results_ = *results;
    fill();
}

void StudyResultsPanel::fill() {
    const auto kept = table_->selectedItems();
    const auto selected = kept.isEmpty() ? std::nullopt : std::optional(table_->item(kept.first()->row(), 0)->data(kRef).value<CaseRef>());
    const QSignalBlocker quiet(table_);
    table_->setRowCount(0);
    problems_ = unaccepted_ = 0;
    const auto* in = study_ ? find_id(study_->cases.studies, study_id_) : nullptr;
    title_->setText(in ? QString::fromStdString(in->name) : tr("No study selected"));
    if (in) fill_flows(*in);
    for (int i = 0; selected && i < table_->rowCount(); ++i) {
        if (table_->item(i, 0)->data(kRef).value<CaseRef>() == *selected) table_->selectRow(i);
    }
    QString summary;
    if (!in) summary = tr("Select one in the Studies list of the main window, or make one with Study > New Power Flow Study.");
    else if (waiting_) summary = tr("Calculating...");
    else if (table_->rowCount() == 0) summary = tr("No contingencies yet.");
    else summary = problems_ == 0 ? tr("No problems") : problems_ == 1 ? tr("1 needs attention") : tr("%1 need attention").arg(problems_);
    if (in && !waiting_ && unaccepted_ > 0) summary += tr(", %1 new or changed since accepted").arg(unaccepted_);
    summary_->setText(summary);
    accept_->setVisible(in != nullptr);
    accept_->setEnabled(in && !waiting_ && unaccepted_ > 0);
    show_details();
}

void StudyResultsPanel::add_row(CaseRef ref, const QStringList& columns, const std::optional<Verdict>& verdict) {
    const Theme& theme = ThemeManager::instance().current();
    const int row = table_->rowCount();
    table_->insertRow(row);
    QStringList all = columns;
    all << (verdict ? verdict->text : QString());
    for (int i = 0; i < all.size(); ++i) {
        auto* item = new QTableWidgetItem(all[i]);
        if (waiting_) item->setForeground(theme.muted);
        table_->setItem(row, i, item);
    }
    table_->item(row, 0)->setData(kRef, QVariant::fromValue(ref));
    if (!verdict) return;
    table_->item(row, 0)->setData(kDetails, verdict->details);
    if (waiting_) return;
    if (verdict->level == Verdict::Level::Problem) {
        ++problems_;
        table_->item(row, static_cast<int>(all.size()) - 1)->setForeground(theme.diagram.fault);
    } else if (verdict->level == Verdict::Level::Note) {
        table_->item(row, static_cast<int>(all.size()) - 1)->setForeground(theme.accent);
    }
}

void StudyResultsPanel::fill_flows(const study::CaseStudy& in) {
    const QStringList headers{tr("Contingency"), tr("Losses"), tr("Lowest voltage"), tr("Highest voltage"), tr("Highest loading"), tr("Result")};
    table_->setColumnCount(static_cast<int>(headers.size()));
    table_->setHorizontalHeaderLabels(headers);
    const NetworkModel& net = study_->network;
    for (const auto& c : study_->cases.contingencies) {
        if (c.study_id != in.id) continue;
        QStringList columns{QString::fromStdString(c.name), {}, {}, {}, {}};
        const auto r = std::find_if(results_.flows.begin(), results_.flows.end(), [&c](const auto& o) { return o.contingency_id == c.id; });
        std::optional<Verdict> v;
        if (r != results_.flows.end()) {
            v = verdict_of(*r, c.accepted.has_value());
            unaccepted_ += r->numbers && (!c.accepted || !r->changes.empty());
            if (r->numbers && r->numbers->converged) {
                const auto& n = *r->numbers;
                const auto voltage = [&net](Real pu, int bus) { return tr("%1 pu, %2").arg(pu, 0, 'f', 4).arg(equipment_name(net, {Kind::Bus, bus})); };
                columns[1] = tr("%1 MW").arg(n.loss_mw, 0, 'f', 2);
                columns[2] = voltage(n.lowest_pu, n.lowest_bus);
                columns[3] = voltage(n.highest_pu, n.highest_bus);
                if (n.loaded.id) columns[4] = tr("%1%, %2").arg(n.loading_pct, 0, 'f', 1).arg(equipment_name(net, n.loaded));
            }
        }
        add_row({CaseRef::Type::Contingency, c.id}, columns, v);
    }
}

void StudyResultsPanel::show_details() {
    const auto items = table_->selectedItems();
    const QString text = items.isEmpty() ? QString() : table_->item(items.first()->row(), 0)->data(kDetails).toString();
    details_->setText(text);
    details_->setVisible(!text.isEmpty());
}

} // namespace vail::app
