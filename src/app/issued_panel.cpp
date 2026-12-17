#include "issued_panel.hpp"

#include "form_kit.hpp"
#include "history_panel.hpp"

#include <QCheckBox>
#include <QLocale>
#include <QProgressBar>
#include <QPushButton>
#include <QTreeWidget>
#include <QVBoxLayout>

#include <algorithm>
#include <map>
#include <utility>

namespace vail::app {

using project::ResultLine;
using State = ResultLine::State;

namespace {

enum Column { kWhat, kIssued, kNow, kConditions };
constexpr int kLine = Qt::UserRole;

QString text(const std::string& s) { return QString::fromStdString(s); }

QString notes_text(const ResultLine& l) {
    QStringList all;
    for (const auto& n : l.notes) all << text(n);
    return all.join(" ");
}

bool bad_now(const ResultLine& l) { return l.now.empty() ? l.was_bad : l.now_bad; }

} // namespace

// --- Solving ---------------------------------------------------------------------------------------------------------------

IssuedRunner::IssuedRunner(QObject* parent) : QObject(parent) {
    poll_.setInterval(100);
    connect(&poll_, &QTimer::timeout, this, [this] { emit progress(progress_.done, progress_.total); });
}

IssuedRunner::~IssuedRunner() {
    progress_.stop = true;
    if (thread_.joinable()) thread_.join();
}

void IssuedRunner::start(Job job) {
    if (thread_.joinable()) {
        progress_.stop = true;
        wanted_ = std::move(job);
    } else {
        run(std::move(job));
    }
}

void IssuedRunner::stop() {
    wanted_.reset();
    progress_.stop = true;
}

void IssuedRunner::run(Job job) {
    progress_.stop = false;
    progress_.done = progress_.total = 0;
    poll_.start();
    thread_ = std::thread([this, job = std::move(job)] {
        std::shared_ptr<const project::IssuedCheck> check;
        QString problem;
        try {
            if (auto made = project::check_issued(*job.study, job.issued->results, *job.model, job.search, &progress_)) {
                check = std::make_shared<const project::IssuedCheck>(std::move(*made));
            }
        } catch (const std::exception& e) {
            problem = QString::fromUtf8(e.what());
        }
        QMetaObject::invokeMethod(this, [this, check, problem] {
            thread_.join();
            poll_.stop();
            if (auto next = std::exchange(wanted_, std::nullopt)) run(std::move(*next));
            else if (!progress_.stop) emit done(check, problem);
        }, Qt::QueuedConnection);
    });
}

// --- The panel -------------------------------------------------------------------------------------------------------------

IssuedPanel::IssuedPanel(QWidget* parent)
    : QWidget(parent), title_(titled({})), summary_(muted()), note_(strip()), only_(new QCheckBox(tr("Only Differences"))), progress_(new QProgressBar),
      stop_(new QPushButton(tr("Stop"))), search_(new QPushButton(tr("Search Again"))), differences_(new QPushButton(tr("Show Differences"))),
      report_(new QPushButton(tr("Save Report..."))), against_(new QPushButton(tr("Check Against a Model..."))), tree_(new QTreeWidget) {
    QHBoxLayout* row = nullptr;
    auto* top = bar(row);
    row->setSpacing(12);
    row->addWidget(title_);
    summary_->setWordWrap(false);
    for (QLabel* l : {title_, summary_}) {
        l->setTextFormat(Qt::PlainText);
        l->setMinimumWidth(40);
    }
    row->addWidget(summary_, 1);
    progress_->setTextVisible(false);
    progress_->setFixedWidth(120);
    search_->setToolTip(tr("Look for the worst cases in this model again, because another outage can be the worst one now"));
    differences_->setToolTip(tr("List what is different in the model itself"));
    report_->setToolTip(tr("Save these results as a PDF"));
    against_->setToolTip(tr("Solve the cases of this study in another model, such as the one of today"));
    for (QWidget* w : std::initializer_list<QWidget*>{only_, progress_, stop_, search_, differences_, report_, against_}) row->addWidget(w);

    tree_->setObjectName("roomy");
    tree_->setAlternatingRowColors(true);
    tree_->setUniformRowHeights(true);
    tree_->setFrameShape(QFrame::NoFrame);
    tree_->setColumnCount(4);
    tree_->header()->setSectionsMovable(false);
    tree_->setColumnWidth(kWhat, 340);
    tree_->setColumnWidth(kIssued, 290);
    tree_->setColumnWidth(kNow, 290);

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    layout->addWidget(top);
    layout->addWidget(tree_, 1);
    layout->addWidget(note_);
    note_->setTextFormat(Qt::PlainText);

    connect(only_, &QCheckBox::toggled, this, &IssuedPanel::filter);
    connect(stop_, &QPushButton::clicked, this, &IssuedPanel::stop_requested);
    connect(search_, &QPushButton::clicked, this, &IssuedPanel::search_requested);
    connect(differences_, &QPushButton::clicked, this, &IssuedPanel::differences_requested);
    connect(report_, &QPushButton::clicked, this, &IssuedPanel::report_requested);
    connect(against_, &QPushButton::clicked, this, &IssuedPanel::check_requested);
    connect(tree_, &QTreeWidget::currentItemChanged, this, [this](QTreeWidgetItem* item) {
        if (!item) return;
        if (!item->parent()) item = item->child(0);
        const auto i = static_cast<std::size_t>(item->data(0, kLine).toInt());
        if (i < lines_.size() && lines_[i].place.id) emit chosen(lines_[i].place);
    });
    connect(&ThemeManager::instance(), &ThemeManager::changed, this, &IssuedPanel::fill);
    clear();
}

void IssuedPanel::clear() {
    study_.reset();
    issued_.reset();
    check_.reset();
    model_.clear();
    checking_.clear();
    problem_.clear();
    waiting_ = false;
    fill();
}

void IssuedPanel::show_issued(std::shared_ptr<const Study> study, std::shared_ptr<const project::Issued> issued) {
    clear();
    study_ = std::move(study);
    issued_ = std::move(issued);
    if (!issued_) problem_ = tr("The results in this issued study are damaged. The study itself is complete.");
    fill();
}

void IssuedPanel::set_checking(const QString& model) {
    checking_ = model;
    waiting_ = true;
    progress_->setRange(0, 0);
    update_buttons();
}

void IssuedPanel::show_progress(int done, int total) {
    progress_->setRange(0, total);
    progress_->setValue(done);
}

void IssuedPanel::show_check(std::shared_ptr<const project::IssuedCheck> check, const QString& problem) {
    waiting_ = false;
    problem_ = problem;
    check_ = std::move(check);
    model_ = checking_;
    fill();
}

void IssuedPanel::stopped() {
    waiting_ = false;
    update_buttons();
}

QString IssuedPanel::now_title() const {
    if (!check_) return tr("Now");
    return model_.isEmpty() ? tr("Solved Again with Vail %1").arg(text(project::program_version())) : tr("In %1").arg(model_);
}

/// What the check says, in a sentence or two.
QString IssuedPanel::verdict() const {
    QStringList all;
    if (issued_ && !issued_->intact) all << tr("This file was changed after it was issued, so it can have other numbers than the ones that were sent out.");
    if (!problem_.isEmpty()) all << problem_;
    if (check_) {
        const auto worse = check_->count(State::Worse), differ = check_->lines.size() - check_->count(State::Same);
        if (model_.isEmpty()) {
            const QString program = text(project::program_version());
            all << (check_->same() ? tr("Solving the study again gives the same results.")
                                   : tr("Vail %1 solves this study differently for %2 results. They were issued with Vail %3.").arg(program).arg(differ).arg(text(issued_->vail)));
        } else {
            all << (check_->same()  ? tr("Every result is the same in %1.").arg(model_)
                    : differ == 1   ? tr("1 result is different in %1.").arg(model_)
                                    : tr("%1 results are different in %2.").arg(differ).arg(model_));
            if (worse) all << (worse == 1 ? tr("1 that was good needs a look now.") : tr("%1 that were good need a look now.").arg(worse));
            if (check_->searched) all << tr("The worst cases were searched for again.");
            else if (check_->search_again) all << tr("Only the cases of the issued study were solved. Another outage can be the worst one now: search again to find out.");
        }
    }
    return all.join(" ");
}

void IssuedPanel::update_buttons() {
    const bool ready = issued_ && study_;
    progress_->setVisible(waiting_);
    stop_->setVisible(waiting_ && !checking_.isEmpty());
    const bool against = check_ && !model_.isEmpty();
    search_->setVisible(against);
    search_->setEnabled(!waiting_ && check_ && !check_->searched);
    differences_->setVisible(against);
    differences_->setEnabled(!waiting_);
    report_->setEnabled(ready && !waiting_);
    against_->setEnabled(ready);
    const QString note = verdict();
    note_->setText(note);
    note_->setVisible(!note.isEmpty());
}

void IssuedPanel::fill() {
    tree_->clear();
    lines_ = check_ ? check_->lines : issued_ && study_ ? project::lines_of(*study_, issued_->results) : std::vector<ResultLine>();
    const auto& theme = ThemeManager::instance().current();
    tree_->setHeaderLabels({tr("Result"), tr("As Issued"), now_title(), tr("Conditions")});
    std::map<std::pair<ResultLine::About, std::string>, QTreeWidgetItem*> subjects;
    std::size_t bad = 0;
    for (std::size_t i = 0; i < lines_.size(); ++i) {
        const ResultLine& l = lines_[i];
        auto*& parent = subjects[{l.about == ResultLine::About::Load ? ResultLine::About::Coverage : l.about, l.subject}];
        if (!parent) {
            parent = new QTreeWidgetItem(tree_, {text(l.subject)});
        }
        auto* item = new QTreeWidgetItem(parent);
        item->setData(0, kLine, static_cast<int>(i));
        item->setText(kWhat, text(l.item));
        item->setText(kIssued, l.state == State::New ? tr("Not in the issued study") : text(l.was));
        if (check_) item->setText(kNow, l.state == State::Gone ? notes_text(l) : l.state == State::Same ? tr("The same") : text(l.now));
        const QString notes = l.state == State::Gone ? QString() : notes_text(l);
        item->setText(kConditions, notes.isEmpty() ? text(l.conditions) : text(l.conditions) + ". " + notes);
        if (l.was_bad) item->setForeground(kIssued, theme.diagram.fault);
        if (l.state == State::New) item->setForeground(kIssued, theme.muted);
        if (l.state == State::Same) item->setForeground(kNow, theme.muted);
        else if (l.now_bad) item->setForeground(kNow, theme.diagram.fault);
        if (l.state == State::Worse || l.state == State::Gone) {
            QFont bold = item->font(kNow);
            bold.setBold(true);
            item->setFont(kNow, bold);
        }
        for (int c = 0; c < 4; ++c) item->setToolTip(c, item->text(c));
        bad += l.was_bad;
    }
    for (auto& [key, parent] : subjects) {
        int differ = 0;
        for (int i = 0; i < parent->childCount(); ++i) differ += lines_[static_cast<std::size_t>(parent->child(i)->data(0, kLine).toInt())].state != State::Same;
        QFont bold = parent->font(kWhat);
        bold.setBold(true);
        parent->setFont(kWhat, bold);
        if (check_ && differ) parent->setText(kNow, differ == 1 ? tr("1 is different") : tr("%1 are different").arg(differ));
        // What changed is open. Otherwise the list starts short.
        parent->setExpanded(check_ ? differ > 0 : subjects.size() == 1);
    }
    only_->setEnabled(check_ && !check_->same());
    if (issued_) {
        title_->setText(tr("Issued %1 by %2").arg(time_text(issued_->at), text(issued_->by)));
        const auto count = std::count_if(lines_.begin(), lines_.end(), [](const auto& l) { return l.state != State::New; });
        summary_->setText(tr("%1 results").arg(count) + (bad ? tr(", %1 need a look").arg(bad) : QString()) + tr(", Vail %1").arg(text(issued_->vail)));
    } else {
        title_->setText(tr("Issued study"));
        summary_->clear();
    }
    title_->setToolTip(title_->text());
    filter();
    update_buttons();
}

void IssuedPanel::filter() {
    const bool only = only_->isChecked() && only_->isEnabled();
    for (int p = 0; p < tree_->topLevelItemCount(); ++p) {
        auto* parent = tree_->topLevelItem(p);
        bool any = false;
        for (int i = 0; i < parent->childCount(); ++i) {
            const bool hide = only && lines_[static_cast<std::size_t>(parent->child(i)->data(0, kLine).toInt())].state == State::Same;
            parent->child(i)->setHidden(hide);
            any |= !hide;
        }
        parent->setHidden(!any);
    }
}

// --- The report ------------------------------------------------------------------------------------------------------------

namespace {

QString escaped(const std::string& s) { return text(s).toHtmlEscaped(); }

QString line(const QString& name, const QString& value) { return QString("<tr><td><b>%1</b>&nbsp;&nbsp;</td><td>%2</td></tr>").arg(name, value); }

QString search_settings(const study::CoordinationSetup& c) {
    QStringList types;
    const QStringList names{"3LG", "LL", "2LG", "1LG"};
    for (int i = 0; i < 4; ++i) if (c.fault_types[static_cast<std::size_t>(i)]) types << names[i];
    QStringList all{IssuedPanel::tr("margin of at least %1 s").arg(c.min_margin_sec), c.buses_out == 1 ? IssuedPanel::tr("outages within 1 bus") : IssuedPanel::tr("outages within %1 buses").arg(c.buses_out)};
    if (c.two_out) all << IssuedPanel::tr("two outages at a time");
    if (c.far_end_open) all << IssuedPanel::tr("also with the far breaker open");
    if (c.ground_r_ohm > 0.0) all << IssuedPanel::tr("also with %1 ohms in ground faults").arg(c.ground_r_ohm);
    if (c.from_power_flow) all << IssuedPanel::tr("faults start from the power flow");
    return all.join(", ") + "; " + types.join(", ");
}

} // namespace

QString IssuedPanel::report(const QString& file) const {
    if (!issued_ || !study_) return {};
    QString out = "<html><body>";
    out += "<h1>" + file.toHtmlEscaped() + "</h1><table cellspacing=\"3\">";
    out += line(tr("Issued"), tr("%1 by %2").arg(time_text(issued_->at), escaped(issued_->by)));
    out += line(tr("Solved with"), tr("Vail %1").arg(escaped(issued_->vail)));
    const auto& cases = study_->cases;
    for (const auto& s : cases.studies) out += line(tr("Study"), escaped(s.name) + (s.notes.empty() ? QString() : ": " + escaped(s.notes)));
    if (!issued_->results.pairs.empty() || !issued_->results.coverage.empty()) out += line(tr("Worst cases"), search_settings(cases.coordination).toHtmlEscaped());
    if (check_ && !model_.isEmpty()) out += line(tr("Checked against"), model_.toHtmlEscaped());
    out += "</table>";
    if (const QString words = verdict(); !words.isEmpty()) out += "<p>" + words.toHtmlEscaped() + "</p>";

    const bool now = check_ && !(model_.isEmpty() && check_->same());
    std::vector<std::pair<std::string, std::vector<const ResultLine*>>> subjects;
    for (const auto& l : lines_) {
        const auto it = std::find_if(subjects.begin(), subjects.end(), [&l](const auto& s) { return s.first == l.subject; });
        if (it == subjects.end()) subjects.push_back({l.subject, {&l}});
        else it->second.push_back(&l);
    }
    const auto cell = [](const QString& words, bool strong) { return "<td>" + (strong ? "<b>" + words + "</b>" : words) + "</td>"; };
    for (const auto& [subject, lines] : subjects) {
        out += "<h3>" + escaped(subject) + "</h3><table border=\"1\" style=\"border-collapse: collapse\" cellspacing=\"0\" cellpadding=\"4\" width=\"100%\"><thead><tr><th align=\"left\" width=\"" + (now ? "22" : "30") + "%\">" + tr("Result") +
               "</th><th align=\"left\" width=\"" + (now ? "24" : "35") + "%\">" + tr("As Issued") + "</th>" + (now ? "<th align=\"left\" width=\"24%\">" + now_title().toHtmlEscaped() + "</th>" : QString()) +
               "<th align=\"left\">" + tr("Conditions") + "</th></tr></thead>";
        for (const ResultLine* l : lines) {
            out += "<tr>" + cell(escaped(l->item), false) + cell(l->state == State::New ? tr("Not in the issued study") : escaped(l->was), l->was_bad);
            if (now) out += l->state == State::Same ? cell(tr("The same"), false) : cell(l->state == State::Gone ? notes_text(*l).toHtmlEscaped() : escaped(l->now), bad_now(*l));
            const QString notes = now && l->state != State::Gone ? notes_text(*l).toHtmlEscaped() : QString();
            out += cell(escaped(l->conditions) + (notes.isEmpty() ? QString() : ". " + notes), false) + "</tr>";
        }
        out += "</table>";
    }
    out += "<p>" + tr("Results in bold need a look.") + "</p></body></html>";
    return out;
}

} // namespace vail::app
