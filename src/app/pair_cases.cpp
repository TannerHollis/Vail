#include "pair_cases.hpp"

#include "form_kit.hpp"
#include "panels.hpp"

#include <vale/protection/coordination.hpp>

#include <QAction>
#include <QCheckBox>
#include <QDoubleSpinBox>
#include <QGridLayout>
#include <QHeaderView>
#include <QMenu>
#include <QProgressBar>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QSplitter>
#include <QTableWidget>
#include <QTreeWidget>
#include <QTreeWidgetItemIterator>
#include <QVBoxLayout>

#include <algorithm>

namespace vale::app {

using study::kPairFaults;
using study::PairKey;
using study::PairVerdict;
using What = PairCasesPanel::Row::What;

namespace {

constexpr int kRow = Qt::UserRole;
constexpr int kDetails = Qt::UserRole + 1;
constexpr int kMostOutages = 300; // in the table; the rest are milder

template <class List>
const auto* find_id(const List& all, int id) {
    const auto it = std::find_if(all.begin(), all.end(), [id](const auto& e) { return e.id == id; });
    return it == all.end() ? nullptr : &*it;
}

QString fault_name(std::size_t type) { return QStringList{"3LG", "LL", "2LG", "1LG"}[static_cast<int>(type)]; }

QString element_text(const std::string& element, const std::optional<Real>& seconds) {
    if (element.empty()) return "-";
    return seconds ? QString("%1, %2 s").arg(QString::fromStdString(element)).arg(*seconds, 0, 'f', 3) : QString::fromStdString(element);
}

QString elements_text(study::PairKind kind, const study::PairResult& r) {
    const bool time = kind == study::PairKind::Time;
    if (r.primary_element.empty() && r.backup_element.empty()) return {};
    return PairCasesPanel::tr("Primary: %1\nBackup: %2").arg(element_text(r.primary_element, time ? r.primary_sec : std::nullopt),
                                                             element_text(r.backup_element, time ? r.backup_sec : std::nullopt));
}

/// What a search changed about the fault besides its place.
QString extras(const study::FaultSetup& f) {
    using Where = shortcircuit::FaultLocationKind;
    QString text;
    if (f.where == Where::LineEndFrom || f.where == Where::LineEndTo) text += PairCasesPanel::tr(", far breaker open");
    if (f.r_ohm > 0.0) text += PairCasesPanel::tr(", %1 Ω").arg(f.r_ohm, 0, 'g', 4);
    return text;
}

/// Which of kPairFaults it is, whatever its phases.
std::size_t type_of(shortcircuit::FaultType type) {
    using T = shortcircuit::FaultType;
    switch (type) {
        case T::LL_BC: case T::LL_CA: case T::LL_AB: return 1;
        case T::LLG_BC: case T::LLG_CA: case T::LLG_AB: return 2;
        case T::LG_A: case T::LG_B: case T::LG_C: return 3;
        default: return 0;
    }
}

/// Cases of the user's own are known by their number: they can be moved to another check.
bool same(const PairCasesPanel::Row& a, const PairCasesPanel::Row& b) { return a.what == What::Custom ? b.what == a.what && b.id == a.id : a == b; }

QStringList notes(const std::string& text) { return text.empty() ? QStringList() : QStringList{QString::fromStdString(text)}; }

} // namespace

SearchRunner::SearchRunner(QObject* parent) : QObject(parent) {
    poll_.setInterval(100);
    connect(&poll_, &QTimer::timeout, this, [this] { emit progress(progress_.done, progress_.total); });
}

SearchRunner::~SearchRunner() {
    progress_.stop = true;
    if (thread_.joinable()) thread_.join();
}

void SearchRunner::start(std::shared_ptr<const Study> study, std::vector<study::Pair> pairs) {
    if (busy()) return;
    progress_.stop = false;
    progress_.done = progress_.total = 0;
    poll_.start();
    thread_ = std::thread([this, study = std::move(study), pairs = std::move(pairs)] {
        auto found = std::make_shared<std::vector<study::PairSearch>>();
        try {
            *found = study::find_worst(*study, pairs, &progress_);
        } catch (const std::exception&) {
            // Nothing found: the window goes on, and the pairs still say that they have not been searched.
        }
        QMetaObject::invokeMethod(this, [this, found] { finished(*found); }, Qt::QueuedConnection);
    });
}

void SearchRunner::stop() { progress_.stop = true; }

void SearchRunner::finished(const std::vector<study::PairSearch>& found) {
    thread_.join();
    poll_.stop();
    emit done(found);
}

// ---------------------------------------------------------------------------

PairCasesPanel::PairCasesPanel(QWidget* parent)
    : QWidget(parent), title_(titled({})), relays_(new QPushButton(tr("Relays..."))), summary_(muted()), buses_(new QSpinBox), two_(new QCheckBox(tr("Two at a time"))), far_(new QCheckBox(tr("Far breaker open"))), ohms_(new QDoubleSpinBox),
      find_(new QPushButton(tr("Find Worst Cases"))), progress_(new QProgressBar), accept_(new QPushButton(tr("Accept All"))), tree_(new QTreeWidget),
      details_(strip()), side_(new QWidget), side_title_(titled({})), table_(plain_list({tr("Out of service"), tr("Result")})),
      rule_out_(new QPushButton(tr("Rule Out..."))), bring_back_(new QPushButton(tr("Bring Back"))), use_(new QPushButton),  accept_worst_(new QPushButton(tr("Accept"))) {
    auto* top = new QFrame;
    top->setObjectName("bar");
    auto* tl = new QVBoxLayout(top);
    tl->setContentsMargins(12, 10, 12, 10);
    tl->setSpacing(8);
    title_->setMinimumWidth(40); // cut off rather than widening the panel
    auto* name_row = new QHBoxLayout;
    name_row->addWidget(title_, 1);
    name_row->addWidget(relays_);
    relays_->setToolTip(tr("Choose on the diagram which relays the study is about"));
    relays_->setObjectName("study_relays");
    tl->addLayout(name_row);
    tl->addWidget(summary_);
    buses_->setRange(0, 9);
    buses_->setButtonSymbols(QAbstractSpinBox::NoButtons);
    buses_->setPrefix(tr("Within "));
    buses_->setKeyboardTracking(false);
    buses_->setToolTip(tr("How far from the pair equipment is taken out, in buses"));
    two_->setToolTip(tr("Also take out every combination of two. This takes much longer"));
    accept_->setToolTip(tr("Keep these results as the ones later changes are compared with"));
    progress_->setTextVisible(false);
    progress_->setFixedHeight(4);
    progress_->hide();
    far_->setToolTip(tr("Also fault the far end of the line after its breaker there has opened"));
    ohms_->setRange(0.0, 1000.0);
    ohms_->setDecimals(1);
    ohms_->setButtonSymbols(QAbstractSpinBox::NoButtons);
    ohms_->setKeyboardTracking(false);
    ohms_->setPrefix(tr("Also "));
    ohms_->setSuffix(tr(" Ω to ground"));
    ohms_->setSpecialValueText(tr("Bolted faults only"));
    ohms_->setToolTip(tr("Also try faults to ground through this resistance. 0 tries bolted faults only"));
    auto* setup = new QGridLayout;
    setup->setHorizontalSpacing(10);
    setup->setVerticalSpacing(6);
    setup->addWidget(buses_, 0, 0);
    setup->addWidget(two_, 0, 1);
    setup->addWidget(ohms_, 1, 0);
    setup->addWidget(far_, 1, 1);
    setup->setColumnStretch(0, 1);
    setup->setColumnStretch(1, 1);
    tl->addLayout(setup);
    auto* buttons = new QHBoxLayout;
    buttons->setSpacing(6);
    buttons->addWidget(find_, 1);
    buttons->addWidget(accept_, 1);
    tl->addLayout(buttons);
    tl->addWidget(progress_);

    tree_->setObjectName("roomy");
    tree_->setColumnCount(2); // name, and the margin or what is wrong
    tree_->setHeaderHidden(true);
    tree_->setIndentation(14);
    tree_->setContextMenuPolicy(Qt::CustomContextMenu);
    tree_->setExpandsOnDoubleClick(false);
    tree_->header()->setStretchLastSection(false);
    tree_->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    tree_->header()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    details_->setTextFormat(Qt::PlainText);

    auto* sl = new QVBoxLayout(side_);
    sl->setContentsMargins(0, 0, 0, 0);
    sl->setSpacing(0);
    QHBoxLayout* row = nullptr;
    sl->addWidget(bar(row));
    side_title_->setMinimumWidth(40);
    row->addWidget(side_title_, 1);
    sl->addWidget(table_, 1);
    auto* below = new QHBoxLayout;
    below->setContentsMargins(12, 8, 12, 8);
    below->setSpacing(6);
    for (QPushButton* b : {rule_out_, bring_back_, use_, accept_worst_}) below->addWidget(b, 1);
    sl->addLayout(below);
    rule_out_->setToolTip(tr("This outage cannot happen, or does not count for this pair (Delete)"));
    accept_worst_->setToolTip(tr("This worst case is real. Later changes are compared with it"));

    auto* upper = new QWidget;
    auto* ul = new QVBoxLayout(upper);
    ul->setContentsMargins(0, 0, 0, 0);
    ul->setSpacing(0);
    ul->addWidget(tree_, 1);
    ul->addWidget(details_);
    auto* both = new QSplitter(Qt::Vertical);
    both->setObjectName("panes");
    both->setHandleWidth(1);
    both->addWidget(upper);
    both->addWidget(side_);
    both->setStretchFactor(0, 5);
    both->setStretchFactor(1, 3);
    both->setSizes({500, 260});
    both->setChildrenCollapsible(false);

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    layout->addWidget(top);
    layout->addWidget(both, 1);

    connect(tree_, &QTreeWidget::currentItemChanged, this, [this] {
        if (!quiet_) row_chosen();
    });
    connect(tree_, &QTreeWidget::itemClicked, this, [this](QTreeWidgetItem* item) { // the row may be on the diagram no more
        if (item == tree_->currentItem()) row_chosen();
    });
    connect(tree_, &QTreeWidget::itemExpanded, this, [this](QTreeWidgetItem* item) {
        const Row& r = rows_[static_cast<std::size_t>(item->data(0, kRow).toInt())];
        if (!quiet_ && r.what == What::Pair) opened_.insert({r.key, std::nullopt});
        if (!quiet_ && r.what == What::Check) opened_.insert({r.key, r.check});
    });
    connect(tree_, &QTreeWidget::itemCollapsed, this, [this](QTreeWidgetItem* item) {
        const Row& r = rows_[static_cast<std::size_t>(item->data(0, kRow).toInt())];
        if (!quiet_ && r.what == What::Pair) opened_.erase({r.key, std::nullopt});
        if (!quiet_ && r.what == What::Check) opened_.erase({r.key, r.check});
    });
    connect(tree_, &QTreeWidget::itemDoubleClicked, this, [this] {
        const auto r = selected();
        if (r && r->what == What::Pair) emit matrix_requested(r->key);
        if (r && r->what == What::Check) tree_->currentItem()->setExpanded(!tree_->currentItem()->isExpanded());
        if (r && r->what == What::Custom) emit edit_requested(r->id);
    });
    connect(tree_, &QTreeWidget::customContextMenuRequested, this, [this](const QPoint& at) {
        if (tree_->itemAt(at)) show_menu(tree_->viewport()->mapToGlobal(at));
    });
    table_->horizontalHeader()->setStretchLastSection(false);
    table_->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch); // the result stays in sight
    connect(table_, &QTableWidget::itemSelectionChanged, this, [this] {
        update_buttons();
        if (!quiet_) outage_chosen();
    });
    connect(find_, &QPushButton::clicked, this, [this] {
        if (searching_) emit stop_requested();
        else emit find_requested(keys_);
    });
    const auto changed = [this] {
        if (quiet_ || !study_) return;
        auto s = study_->cases.coordination;
        s.buses_out = buses_->value();
        s.two_out = two_->isChecked();
        s.far_end_open = far_->isChecked();
        s.ground_r_ohm = ohms_->value();
        emit search_setup_changed(s);
    };
    connect(buses_, &QSpinBox::valueChanged, this, changed);
    connect(ohms_, &QDoubleSpinBox::valueChanged, this, changed);
    connect(two_, &QCheckBox::toggled, this, changed);
    connect(far_, &QCheckBox::toggled, this, changed);
    connect(relays_, &QPushButton::clicked, this, [this] { emit relays_requested(study_id_); });
    connect(accept_, &QPushButton::clicked, this, [this] { emit accept_requested(unaccepted_); });
    const auto chosen = [this]() -> std::optional<std::vector<Ref>> {
        const int at = outage_row();
        return at < 0 ? std::nullopt : std::optional(outages_[static_cast<std::size_t>(at)]);
    };
    connect(rule_out_, &QPushButton::clicked, this, [this, chosen] {
        const auto r = selected();
        if (const auto out = chosen(); r && out) emit rule_out_requested({What::Worst, r->key, r->check, r->type, 0}, *out);
    });
    connect(bring_back_, &QPushButton::clicked, this, [this, chosen] {
        const auto r = selected();
        if (const auto out = chosen(); r && out) emit bring_back_requested({What::Worst, r->key, r->check, r->type, 0}, *out);
    });
    connect(use_, &QPushButton::clicked, this, [this, chosen] {
        const auto r = selected();
        if (!r) return;
        const Row row{What::Worst, r->key, r->check, r->type, 0};
        const auto* now = worst(row);
        const auto out = chosen();
        if (now && now->fixed && (!out || *out == now->outages)) {
            emit worst_released(row, now->id);
            return;
        }
        const auto* all = tried(row);
        if (!out || !all) return;
        const auto t = std::find_if(all->begin(), all->end(), [&out](const auto& e) { return e.outages == *out; });
        if (t == all->end()) return;
        study::PairCase c;
        c.name = study::outages_name(study_->network, *out);
        c.outages = *out;
        static_cast<study::FaultSetup&>(c) = t->fault;
        emit worst_chosen(row, c);
    });
    connect(accept_worst_, &QPushButton::clicked, this, [this] {
        const auto r = selected();
        if (const auto* c = r ? worst(*r) : nullptr) emit accept_requested({c->id});
    });
    auto* by_key = new QAction(this);
    by_key->setShortcut(Qt::Key_Delete);
    by_key->setShortcutContext(Qt::WidgetShortcut);
    table_->addAction(by_key);
    connect(by_key, &QAction::triggered, rule_out_, &QPushButton::click);
    fill();
}

void PairCasesPanel::set_study(std::shared_ptr<const Study> study, const study::StudyResults* results, const Searches& searches) {
    study_ = std::move(study);
    waiting_ = !results;
    if (results) results_ = *results;
    searches_ = searches;
    if (!study_ || !find_id(study_->cases.studies, study_id_)) study_id_ = 0;
    fill();
}

void PairCasesPanel::show_study(int study_id) {
    study_id_ = study_id;
    relay_id_ = 0;
    fill();
}

void PairCasesPanel::show_relay(int relay_id) {
    relay_id_ = relay_id;
    study_id_ = 0;
    fill();
}

const study::PairOutcome* PairCasesPanel::outcome(const PairKey& key) const {
    const auto it = std::find_if(results_.pairs.begin(), results_.pairs.end(), [&key](const auto& o) { return o.key == key; });
    return it == results_.pairs.end() ? nullptr : &*it;
}

const study::PairSettings* PairCasesPanel::settings(const PairKey& key) const {
    if (!study_) return nullptr;
    const auto& all = study_->cases.pairs;
    const auto it = std::find_if(all.begin(), all.end(), [&key](const auto& s) { return s.key() == key; });
    return it == all.end() ? nullptr : &*it;
}

const study::PairCase* PairCasesPanel::worst(const Row& row) const {
    return study_ ? study::worst_of(study_->cases, row.key, row.check, kPairFaults[row.type]) : nullptr;
}

const std::vector<study::Tried>* PairCasesPanel::tried(const Row& row) const {
    const auto search = searches_.find(row.key);
    const auto* check = search == searches_.end() ? nullptr : search->second.of(row.check);
    return check ? &check->tried[row.type] : nullptr;
}

const study::Tried* PairCasesPanel::found(const Row& row) const {
    const auto* all = tried(row);
    if (!all) return nullptr;
    const auto* s = settings(row.key);
    const auto it = std::find_if(all->begin(), all->end(), [s](const auto& t) { return !s || !study::ruled_out(*s, t.outages); });
    return it == all->end() || !protection::tells_something(it->result.verdict) ? nullptr : &*it;
}

QString PairCasesPanel::relay_name(int id) const {
    const auto* rg = study_ ? find_id(study_->relay_groups, id) : nullptr;
    return rg ? QString::fromStdString(rg->name) : tr("Relay %1").arg(id);
}

QStringList PairCasesPanel::why(const Row& row, const study::Tried& t) const {
    QStringList text;
    const bool sees = row.check == protection::kBackupSees;
    const auto reach = [&](int relay, const std::string& element, Real percent) {
        const QString who = (relay_name(relay) + " " + (sees ? QString() : QString::fromStdString(element))).trimmed();
        return percent <= 0.0 ? tr("%1 trips nowhere on the line").arg(who) : tr("%1 trips up to %2% of the line").arg(who).arg(percent, 0, 'f', 0);
    };
    if (t.primary_reach) text << reach(row.key.primary_id, row.check.primary, *t.primary_reach);
    if (t.backup_reach) text << reach(row.key.backup_id, row.check.backup, *t.backup_reach);
    if (t.share && *t.share < 0.95) text << tr("The backup carries %1% of the primary's current. Other sources feed the rest").arg(100.0 * *t.share, 0, 'f', 0);
    return text;
}

int PairCasesPanel::outage_row() const {
    const int at = table_->currentRow();
    return table_->selectedItems().isEmpty() || at >= static_cast<int>(outages_.size()) ? -1 : at;
}

void PairCasesPanel::fill() {
    const auto keep = selected();
    quiet_ = true;
    tree_->clear();
    rows_.clear();
    keys_.clear();
    unaccepted_.clear();
    problems_ = 0;
    const auto* in = study_ ? find_id(study_->cases.studies, study_id_) : nullptr;
    const auto* relay = study_ ? find_id(study_->relay_groups, relay_id_) : nullptr;
    relays_->setText(in ? tr("Relays...") : tr("New Study..."));
    if (in || relay) {
        const auto all = study::pairs_of(*study_);
        if (in) {
            int number = 0;
            for (const auto& at : study::pairs_in(*study_, *in, all)) {
                auto* top = add_row(nullptr, {What::Terminal, {}, {}, 0, ++number}, terminal_text(*study_, at.terminal));
                QFont bold = tree_->font();
                bold.setBold(true);
                top->setFont(0, bold);
                top->setFirstColumnSpanned(true);
                for (const auto& p : at.pairs) add_pair(top, p);
                if (at.pairs.empty()) top->setText(0, top->text(0) + tr("   (no pairs of its own)"));
                top->setExpanded(true);
            }
        } else {
            for (const auto& p : all) {
                if (p.on() && (p.settings.primary_id == relay_id_ || p.settings.backup_id == relay_id_)) add_pair(nullptr, p);
            }
        }
    }
    title_->setText(in ? QString::fromStdString(in->name) : relay ? tr("Pairs of %1").arg(QString::fromStdString(relay->name)) : tr("No study selected"));
    QString summary;
    if (!in && !relay) summary = tr("Select a coordination study in the Studies list, or start one with New Coordination Study.");
    else if (keys_.empty()) summary = in && in->terminals.empty() ? tr("No relays yet. Press Relays to choose them on the diagram.") : tr("No relay has to coordinate with these.");
    else if (waiting_) summary = tr("Calculating...");
    else {
        summary = problems_ == 0 ? tr("No problems") : problems_ == 1 ? tr("1 needs attention") : tr("%1 need attention").arg(problems_);
        if (!unaccepted_.empty()) summary += tr(", %1 new or changed").arg(unaccepted_.size());
    }
    summary_->setText(summary);
    if (study_) {
        buses_->setValue(study_->cases.coordination.buses_out);
        buses_->setSuffix(buses_->value() == 1 ? tr(" bus") : tr(" buses"));
        two_->setChecked(study_->cases.coordination.two_out);
        far_->setChecked(study_->cases.coordination.far_end_open);
        ohms_->setValue(study_->cases.coordination.ground_r_ohm);
        if (!keys_.empty()) {
            std::vector<study::Pair> pairs;
            for (const auto& key : keys_) {
                study::Pair p;
                p.settings.primary_id = key.primary_id;
                p.settings.backup_id = key.backup_id;
                p.settings.kind = key.kind;
                pairs.push_back(p);
            }
            const int count = study::states_to_try(*study_, pairs);
            find_->setToolTip(count == 1 ? tr("Tries 1 outage") : tr("Tries %1 outages").arg(QLocale().toString(count)));
        }
    }
    if (keys_.size() == 1) { // nothing to choose between
        for (QTreeWidgetItemIterator it(tree_); *it; ++it) {
            if (rows_[static_cast<std::size_t>((*it)->data(0, kRow).toInt())].what <= What::Pair) (*it)->setExpanded(true);
        }
    }
    if (keep) {
        for (QTreeWidgetItemIterator it(tree_); *it; ++it) {
            if (same(*keep, rows_[static_cast<std::size_t>((*it)->data(0, kRow).toInt())])) tree_->setCurrentItem(*it);
        }
    }
    fill_outages();
    quiet_ = false;
    update_buttons();
}

QTreeWidgetItem* PairCasesPanel::add_row(QTreeWidgetItem* parent, const Row& row, const QString& name, const std::optional<Verdict>& verdict, QStringList details) {
    const Theme& theme = ThemeManager::instance().current();
    auto* item = parent ? new QTreeWidgetItem(parent, {name}) : new QTreeWidgetItem(tree_, {name});
    item->setData(0, kRow, static_cast<int>(rows_.size()));
    rows_.push_back(row);
    item->setTextAlignment(1, Qt::AlignRight | Qt::AlignVCenter);
    if (verdict) {
        item->setText(1, verdict->brief.isEmpty() ? "-" : verdict->brief);
        details << verdict->text;
        if (!verdict->details.isEmpty()) details << verdict->details;
        if (verdict->level == Verdict::Level::Problem) item->setForeground(1, theme.diagram.fault);
        if (verdict->level == Verdict::Level::Note) item->setForeground(1, theme.accent);
    }
    if (waiting_) item->setForeground(1, theme.muted);
    details.removeAll(QString());
    item->setData(0, kDetails, details.join("\n"));
    item->setToolTip(0, (QStringList{name} + details).join("\n"));
    return item;
}

void PairCasesPanel::add_pair(QTreeWidgetItem* parent, const study::Pair& pair) {
    const PairKey key = pair.key();
    keys_.push_back(key);
    const auto* seen = outcome(key);
    const auto* stored = settings(key);
    std::optional<Verdict> whole;
    if (seen) {
        whole = verdict_of(*seen, stored && !stored->searched.empty());
        problems_ += whole->level == Verdict::Level::Problem;
    }
    auto* top = add_row(parent, {What::Pair, key}, pair_name(*study_, key), whole, stored ? notes(stored->notes) : QStringList());
    const auto checks = study::matrix_of(*study_, pair.settings);
    for (const auto& check : checks) add_check(top, key, check);
    if (checks.empty()) {
        auto* item = add_row(top, {What::Check, key}, tr("Nothing is ticked in the trip matrix"));
        item->setFirstColumnSpanned(true);
    }
    for (const auto& c : study_->cases.pair_cases) { // whose check is not ticked any more
        if (stored && c.pair_id == stored->id && c.custom && std::find(checks.begin(), checks.end(), c.check) == checks.end()) {
            add_case(top, {What::Custom, key, c.check, 0, c.id}, QString::fromStdString(c.name), c);
        }
    }
    top->setExpanded(opened_.contains({key, std::nullopt}));
}

void PairCasesPanel::add_check(QTreeWidgetItem* parent, const PairKey& key, const study::ElementPair& check) {
    const auto* seen = outcome(key);
    const auto* stored = settings(key);
    const bool searched = stored && !stored->searched.empty();
    std::optional<Verdict> whole;
    if (seen) whole = verdict_of(*seen, searched, &check);
    auto* top = add_row(parent, {What::Check, key, check}, QString::fromStdString(study::check_name(*study_, key, check)), whole);
    const study::CheckOutcome* normal = nullptr;
    if (seen) {
        const auto it = std::find_if(seen->checks.begin(), seen->checks.end(), [&check](const auto& c) { return c.check == check; });
        if (it != seen->checks.end()) normal = &*it;
    }
    const auto wanted = study::faults_of(*study_, key, check);
    for (std::size_t type = 0; type < kPairFaults.size(); ++type) {
        if (!wanted[type]) continue;
        const Row as_is{What::Normal, key, check, type, 0};
        QStringList details{tr("As in the base model")};
        std::optional<Verdict> v;
        if (normal && normal->normal[type]) {
            const auto& n = *normal->normal[type];
            details << fault_place(study_->network, n.fault) << elements_text(key.kind, n.result) << why(as_is, n);
            v = verdict_of(key.kind, check, n.result);
        }
        add_row(top, as_is, tr("%1 normal").arg(fault_name(type)), v, details);

        const Row row{What::Worst, key, check, type, 0};
        if (const auto* c = worst(row)) {
            add_case(top, row, c->fixed ? tr("%1 worst, chosen by you").arg(fault_name(type)) : tr("%1 worst").arg(fault_name(type)), *c);
        } else {
            auto* item = add_row(top, row, tr("%1 worst").arg(fault_name(type)), std::nullopt, {searched ? tr("No outage nearby says anything about it") : tr("Not searched yet")});
            item->setText(1, searched ? "-" : tr("not searched"));
            item->setForeground(1, ThemeManager::instance().current().muted);
        }
    }
    for (const auto& c : study_->cases.pair_cases) {
        if (stored && c.pair_id == stored->id && c.custom && c.check == check) add_case(top, {What::Custom, key, check, 0, c.id}, QString::fromStdString(c.name), c);
    }
    top->setExpanded(opened_.contains({key, check}));
}

QTreeWidgetItem* PairCasesPanel::add_case(QTreeWidgetItem* parent, const Row& row, const QString& name, const study::PairCase& c) {
    const NetworkModel& net = study_->network;
    const study::PairCaseOutcome* o = nullptr;
    if (const auto* seen = outcome(row.key)) {
        const auto it = std::find_if(seen->cases.begin(), seen->cases.end(), [&c](const auto& e) { return e.case_id == c.id; });
        if (it != seen->cases.end()) o = &*it;
    }
    const bool whole = c.custom || c.fixed;
    const QString conditions = whole ? conditions_text(net, static_cast<const study::Case&>(c)) : QString::fromStdString(c.name);
    QStringList details{conditions.isEmpty() ? tr("As in the base model") : conditions, (whole ? fault_text(net, c) : fault_place(net, c)) + (c.r_ohm > 0.0 ? tr(", %1 Ω").arg(c.r_ohm, 0, 'g', 4) : QString())};
    std::optional<Verdict> v;
    if (o) {
        v = verdict_of(row.key.kind, *o, c.accepted.has_value());
        if (o->result) {
            details << elements_text(row.key.kind, *o->result);
            study::Tried t{c.outages, c, *o->result, {}, {}, o->share};
            if (const auto* all = whole ? nullptr : tried(row)) {
                const auto same_one = std::find_if(all->begin(), all->end(), [&c](const auto& e) { return e.outages == c.outages; });
                if (same_one != all->end()) t = *same_one;
            }
            details << why(row, t);
            if (!c.accepted || !o->changes.empty()) unaccepted_.push_back(c.id);
            if (const auto* f = c.fixed ? found(row) : nullptr; f && protection::worse(f->result, *o->result)) {
                v->text += tr(", but the search found a worse one: %1 (%2)").arg(QString::fromStdString(study::outages_name(net, f->outages)) + extras(f->fault),
                                                                                 verdict_of(row.key.kind, row.check, f->result).brief);
                if (v->level == Verdict::Level::Good) v->level = Verdict::Level::Note;
            }
        }
    }
    return add_row(parent, row, name, v, details + notes(c.notes));
}

std::optional<PairCasesPanel::Row> PairCasesPanel::selected() const {
    const auto* item = tree_->currentItem();
    const int i = item ? item->data(0, kRow).toInt() : -1;
    return i >= 0 && i < static_cast<int>(rows_.size()) ? std::optional(rows_[static_cast<std::size_t>(i)]) : std::nullopt;
}

void PairCasesPanel::select(const Row& row) {
    quiet_ = true;
    for (QTreeWidgetItemIterator it(tree_); *it; ++it) {
        if (!same(row, rows_[static_cast<std::size_t>((*it)->data(0, kRow).toInt())])) continue;
        for (auto* up = row.what == What::Pair ? *it : (*it)->parent(); up; up = up->parent()) {
            const Row& r = rows_[static_cast<std::size_t>(up->data(0, kRow).toInt())];
            if (r.what == What::Pair) opened_.insert({r.key, std::nullopt});
            if (r.what == What::Check) opened_.insert({r.key, r.check});
            up->setExpanded(true);
        }
        tree_->setCurrentItem(*it);
        tree_->scrollToItem(*it);
        break;
    }
    quiet_ = false;
    row_chosen();
}

void PairCasesPanel::row_chosen() {
    quiet_ = true;
    fill_outages();
    quiet_ = false;
    update_buttons();
    const auto r = selected();
    if (!r || r->what == What::Terminal) return;
    const auto* seen = outcome(r->key);
    const study::PairCase* stored = r->what == What::Worst ? worst(*r) : r->what == What::Custom ? find_id(study_->cases.pair_cases, r->id) : nullptr;
    const study::Tried* normal = nullptr;
    if (seen && r->what == What::Normal) {
        for (const auto& c : seen->checks) {
            if (c.check == r->check && c.normal[r->type]) normal = &*c.normal[r->type];
        }
    } else if (seen && (r->what == What::Pair || r->what == What::Check)) { // the one that its margin is from
        const auto from = worst_result(*seen, r->what == What::Check ? &r->check : nullptr);
        normal = from.normal;
        if (from.case_id) stored = find_id(study_->cases.pair_cases, from.case_id);
    }
    // A check that no fault says much about still has something to show: what was tried first, or the base model.
    if (!stored && !normal && r->what == What::Worst) {
        if (const auto* all = tried(*r); all && !all->empty()) normal = &all->front();
    }
    if (!stored && !normal && seen && r->what != What::Custom) {
        for (const auto& c : seen->checks) {
            if (r->what != What::Pair && c.check != r->check) continue;
            for (std::size_t type = 0; type < kPairFaults.size() && !normal; ++type) {
                const bool wanted = r->what == What::Pair || r->what == What::Check || type == r->type;
                if (wanted && c.normal[type]) normal = &*c.normal[type];
            }
        }
    }
    if (!stored && !normal) {
        emit check_chosen(r->key, r->what == What::Pair ? protection::kWholeRelay : r->check, study::to_ground(kPairFaults[r->type]));
        return;
    }
    study::PairCase c = stored ? *stored : study::PairCase{};
    if (normal) {
        c.name = normal->outages.empty() ? tr("Normal").toStdString() : study::outages_name(study_->network, normal->outages);
        c.outages = normal->outages;
        static_cast<study::FaultSetup&>(c) = normal->fault;
    }
    c.check = r->what == What::Pair ? protection::kWholeRelay : r->check;
    if (r->what == What::Pair) c.custom = false; // only looked at, with every curve of both
    emit look_requested(r->key, c);
}

void PairCasesPanel::show_menu(const QPoint& global) {
    const auto r = selected();
    if (!r || r->what == What::Terminal) return;
    QMenu menu(this);
    const auto add = [&](const QString& text, auto f) {
        QAction* a = menu.addAction(text);
        connect(a, &QAction::triggered, this, f);
        return a;
    };
    const bool checked = r->what != What::Pair && r->check != study::ElementPair{};
    if (r->what == What::Normal || r->what == What::Worst) {
        const Row row{What::Worst, r->key, r->check, r->type, 0};
        add(tr("Set the %1 Worst Case...").arg(fault_name(r->type)), [this, row] { emit worst_wanted(row); });
        if (const auto* c = worst(row); c && c->fixed) add(tr("Back to the Worst Case Found"), [this, row, id = c->id] { emit worst_released(row, id); });
        menu.addSeparator();
    }
    if (const auto* c = r->what == What::Custom ? find_id(study_->cases.pair_cases, r->id) : nullptr) {
        const std::size_t type = type_of(c->type);
        auto* use = add(tr("Use as the %1 Worst Case").arg(fault_name(type)), [this, row = Row{What::Worst, r->key, r->check, type, 0}, c = study::PairCase(*c)] { emit worst_chosen(row, c); });
        use->setEnabled(study::faults_of(*study_, r->key, r->check)[type]);
        add(tr("Edit Case..."), [this, r] { emit edit_requested(r->id); });
        add(tr("Delete Case"), [this, r] { emit delete_requested(r->id); });
        menu.addSeparator();
    }
    add(tr("New Case..."), [this, r, checked] { emit new_case_requested(r->key, checked ? r->check : protection::kWholeRelay); });
    QAction* find = add(tr("Find Worst Cases of This Pair"), [this, r] { emit find_requested({r->key}); });
    find->setEnabled(!searching_);
    menu.addSeparator();
    if (checked) {
        for (const auto& [relay, element] : {std::pair{r->key.primary_id, r->check.primary}, {r->key.backup_id, r->check.backup}}) {
            if (element.empty() || element == protection::kAnyElement) continue;
            add(tr("Settings of %1 %2...").arg(relay_name(relay).replace("&", "&&"), QString::fromStdString(element)), [this, relay, element] { emit settings_requested(relay, element); });
        }
        if (r->what == What::Check) add(tr("Remove This Check"), [this, r] { emit untick_requested(r->key, r->check); });
    }
    add(tr("Trip Matrix..."), [this, r] { emit matrix_requested(r->key); });
    menu.exec(global);
}

void PairCasesPanel::fill_outages() {
    const auto r = selected();
    const bool typed = r && (r->what == What::Normal || r->what == What::Worst);
    side_->setVisible(typed);
    const auto* item = tree_->currentItem();
    const QString details = item ? item->data(0, kDetails).toString() : QString();
    details_->setText(details);
    details_->setVisible(!details.isEmpty());
    const int at_before = outage_row();
    const bool same_row = filled_ && r && *filled_ == *r; // in another row it would be about another check
    filled_ = r;
    const auto kept = at_before < 0 || !same_row ? std::optional<std::vector<Ref>>() : std::optional(outages_[static_cast<std::size_t>(at_before)]);
    table_->setRowCount(0);
    outages_.clear();
    if (!typed) return;
    const Theme& theme = ThemeManager::instance().current();
    const auto* stored = settings(r->key);
    const auto add = [&](const std::vector<Ref>& out, const study::Tried* one) {
        const auto* gone = stored ? study::ruled_out(*stored, out) : nullptr;
        const QString note = gone ? (gone->note.empty() ? tr("Ruled out") : tr("Ruled out: %1").arg(QString::fromStdString(gone->note))) : QString();
        const auto verdict = one ? std::optional(verdict_of(r->key.kind, r->check, one->result)) : std::nullopt;
        QStringList names;
        for (const Ref& ref : out) names << equipment_name(study_->network, ref);
        const QStringList columns{(names.isEmpty() ? tr("Nothing") : names.join(tr(" and "))) + (one ? extras(one->fault) : QString()),
                                  gone ? tr("Ruled out") : !verdict ? QString() : !verdict->brief.isEmpty() ? verdict->brief : QString("-")};
        const int at = table_->rowCount();
        table_->insertRow(at);
        for (int i = 0; i < columns.size(); ++i) {
            auto* cell = new QTableWidgetItem(columns[i]);
            QStringList about{columns[0]};
            if (one) about << tr("%1, %2").arg(fault_name(r->type), fault_place(study_->network, one->fault)) << why(*r, *one);
            about << (gone ? note : verdict ? verdict->text : QString());
            cell->setToolTip(about.join("\n"));
            if (gone || (one && !protection::tells_something(one->result.verdict))) cell->setForeground(theme.muted);
            else if (i == 1 && verdict && verdict->level == Verdict::Level::Problem) cell->setForeground(theme.diagram.fault);
            table_->setItem(at, i, cell);
        }
        outages_.push_back(out);
        if (kept && *kept == out) table_->selectRow(at);
    };
    if (const auto* all = tried(*r)) {
        for (const auto& t : *all) {
            if (table_->rowCount() == kMostOutages) break;
            const auto there = std::all_of(t.outages.begin(), t.outages.end(), [this](Ref ref) { return edit::exists(study_->network, ref); });
            if (there) add(t.outages, &t);
        }
        side_title_->setText(tr("%1: %2 outages tried, worst first").arg(fault_name(r->type)).arg(all->size()));
    } else {
        for (const auto& out : stored ? stored->ruled_out : std::vector<study::RuledOut>()) add(out.outages, nullptr);
        side_title_->setText(outages_.empty() ? tr("%1: find the worst cases to see every outage").arg(fault_name(r->type)) : tr("Ruled out earlier"));
    }
}

void PairCasesPanel::outage_chosen() {
    const auto r = selected();
    const int at = outage_row();
    const auto* all = r ? tried(*r) : nullptr;
    if (at < 0 || !all) return;
    const auto& out = outages_[static_cast<std::size_t>(at)];
    for (const auto& t : *all) {
        if (t.outages != out) continue;
        study::PairCase c;
        c.name = study::outages_name(study_->network, out);
        c.outages = out;
        c.check = r->check;
        static_cast<study::FaultSetup&>(c) = t.fault;
        emit look_requested(r->key, c);
        return;
    }
}

void PairCasesPanel::update_buttons() {
    const auto r = selected();
    const int at = outage_row();
    const bool chosen = at >= 0;
    const auto* stored = r ? settings(r->key) : nullptr;
    const bool gone = chosen && stored && study::ruled_out(*stored, outages_[static_cast<std::size_t>(at)]);
    rule_out_->setVisible(!gone);
    rule_out_->setEnabled(chosen && !outages_[static_cast<std::size_t>(at)].empty()); // the base model can always happen
    bring_back_->setVisible(gone);
    const auto* c = r && (r->what == What::Worst || r->what == What::Normal) ? worst(*r) : nullptr;
    const bool release = c && c->fixed && (!chosen || outages_[static_cast<std::size_t>(at)] == c->outages);
    use_->setText(release ? tr("Use the Found") : tr("Use as Worst"));
    use_->setToolTip(release ? tr("You chose this worst case. Go back to the one that the search finds")
                             : tr("Keep this outage as the worst case, also when a later search finds a worse one"));
    use_->setEnabled(release || (chosen && !gone && tried(*r)));
    accept_worst_->setEnabled(!waiting_ && c && std::find(unaccepted_.begin(), unaccepted_.end(), c->id) != unaccepted_.end());
    accept_->setEnabled(!waiting_ && !unaccepted_.empty());
    find_->setEnabled(searching_ || !keys_.empty());
    for (QWidget* w : std::initializer_list<QWidget*>{buses_, two_, far_, ohms_}) w->setEnabled(!searching_ && study_);
}

void PairCasesPanel::set_searching(bool searching) {
    searching_ = searching;
    find_->setText(searching ? tr("Stop") : tr("Find Worst Cases"));
    progress_->setVisible(searching);
    progress_->setRange(0, 0);
    update_buttons();
}

void PairCasesPanel::show_progress(int done, int total) {
    progress_->setRange(0, total);
    progress_->setValue(done);
    progress_->setToolTip(tr("%1 of %2 outages").arg(QLocale().toString(done), QLocale().toString(total)));
}

} // namespace vale::app
