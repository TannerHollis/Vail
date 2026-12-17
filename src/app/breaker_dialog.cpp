#include "breaker_dialog.hpp"

#include "cases.hpp"
#include "form_kit.hpp"
#include "relay_view.hpp"

#include <vail/edit/relay_edit.hpp>
#include <vail/study/pairs.hpp>

#include <QCheckBox>
#include <QComboBox>
#include <QHeaderView>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QTableWidget>
#include <QTimer>
#include <QVBoxLayout>

#include <algorithm>
#include <tuple>

namespace vail::app {

using protection::PilotSchemeType;

namespace {

protection::RelayGroup& find_group(Study& study, int id) {
    return *std::find_if(study.relay_groups.begin(), study.relay_groups.end(), [id](const auto& rg) { return rg.id == id; });
}

std::vector<std::string> names_of_elements(const protection::RelayGroup& rg) {
    std::vector<std::string> out;
    for (const auto& e : rg.oc_elements) out.push_back(e.id);
    for (const auto& z : rg.distance_zones) out.push_back(z.id);
    for (const auto& d : rg.diff_elements) out.push_back(d.id);
    return out;
}

} // namespace

std::optional<std::string> edit_relay(Study& study, int group_id, const std::string& relay, Renames& renames, QWidget* parent) {
    const protection::RelayGroup before = find_group(study, group_id);
    Study edited = study;
    const auto elements = names_of_elements(before);
    const std::string name = relay.empty() ? edit::free_device_name(before) : relay;
    if (relay.empty() && !study::add_device(edited, group_id, name)) return std::nullopt;

    protection::RelayDevice draft = *find_element(find_group(edited, group_id).devices, name);
    std::vector<std::string> taken;
    for (const auto& d : before.devices) if (d.id != relay) taken.push_back(d.id);
    QString place = QObject::tr("At %1").arg(QString::fromStdString(before.name));
    if (relay.empty() && before.devices.empty() && !elements.empty()) {
        place += QObject::tr(". The %n element(s) already there will be in this relay", nullptr, static_cast<int>(elements.size()));
    }
    RelayDialog dialog(draft, place, taken, parent);
    if (dialog.exec() != QDialog::Accepted) return std::nullopt;
    if (!study::rename_device(edited, group_id, name, draft.id)) {
        QMessageBox::warning(parent, QObject::tr("Relay"), QObject::tr("The name \"%1\" is in use at this breaker.").arg(QString::fromStdString(draft.id)));
        return std::nullopt;
    }
    auto& after = find_group(edited, group_id);
    *find_element(after.devices, draft.id) = draft;
    const auto now = names_of_elements(after); // they keep their order
    for (std::size_t i = 0; i < elements.size(); ++i) {
        if (elements[i] != now[i]) renames.emplace_back(elements[i], now[i]);
    }
    find_group(study, group_id) = after; // in place: a form may hold on to it
    study.cases = edited.cases;
    return draft.id;
}

RelayGroupDialog::RelayGroupDialog(Study& study, int id, bool is_new, QWidget* parent)
    : FormDialog(is_new ? tr("Add Relay Group") : tr("Relay Group"), find_group(study, id).name, {}, parent), draft_(study), id_(id),
      relays_(plain_list({tr("In service"), tr("Relay"), tr("What it is"), tr("Elements")})),
      none_(muted(tr("There is no relay here yet. Nothing trips this breaker until you add one."))), edit_(new QPushButton(tr("Edit..."))),
      remove_(new QPushButton(tr("Remove"))) {
    protection::RelayGroup& draft = group();
    form_->insertRow(0, muted(terminal_text(study, {draft.branch, draft.end})));

    if (const auto closed = edit::breaker_closed(study.network, draft.branch, draft.end)) {
        auto* box = new QCheckBox(tr("Breaker closed"));
        box->setObjectName("breaker closed");
        box->setChecked(*closed);
        form_->addRow(QString(), box);
        store_.push_back([this, box] {
            const auto& rg = group();
            // Only if it changes, so that poles in different states stay as they are.
            if (edit::breaker_closed(draft_.network, rg.branch, rg.end) != box->isChecked()) edit::set_breaker(draft_.network, rg.branch, rg.end, box->isChecked());
        });
    }
    number(tr("Trip time"), draft.breaker_interrupt_time_sec, 1.0, "s")->setToolTip(tr("From the trip signal of any of its relays until the current is interrupted"));
    checks_.push_back([&draft] { return draft.breaker_interrupt_time_sec < 0.0 ? tr("The trip time cannot be less than 0.") : QString(); });

    form_section(form_, tr("Relays"));
    auto* add_one = new QPushButton(tr("Add..."));
    add_one->setObjectName("add");
    edit_->setObjectName("edit");
    remove_->setObjectName("remove");
    auto* settings = new QPushButton(tr("Settings and Pairs"));
    settings->setObjectName("settings");
    settings->setToolTip(tr("Close this with OK, and go on with the elements of the selected relay in the Relays panel"));
    relays_->setFixedHeight(158); // four relays without scrolling
    relays_->horizontalHeader()->setMinimumSectionSize(90);
    for (QPushButton* b : {add_one, edit_, remove_, settings}) b->setAutoDefault(false);
    auto* buttons = new QHBoxLayout;
    buttons->setSpacing(6);
    for (QPushButton* b : {add_one, edit_, remove_}) buttons->addWidget(b);
    buttons->addStretch();
    buttons->addWidget(settings);
    body_->addWidget(none_);
    body_->addWidget(relays_);
    body_->addLayout(buttons);
    connect(add_one, &QPushButton::clicked, this, &RelayGroupDialog::add);
    connect(edit_, &QPushButton::clicked, this, &RelayGroupDialog::edit);
    connect(remove_, &QPushButton::clicked, this, &RelayGroupDialog::remove);
    connect(settings, &QPushButton::clicked, this, [this] {
        const Row* row = selected();
        go_on_with_ = row ? row->relay : std::string();
        accept();
        if (result() != QDialog::Accepted) go_on_with_.reset();
    });
    connect(relays_, &QTableWidget::itemSelectionChanged, this, &RelayGroupDialog::update_buttons);
    connect(relays_, &QTableWidget::cellDoubleClicked, this, [this](int, int column) {
        if (column != 0) edit();
    });
    connect(relays_, &QTableWidget::itemChanged, this, [this](QTableWidgetItem* item) {
        if (!quiet_ && item->column() == 0) switch_relay(rows_[static_cast<std::size_t>(item->row())], item->checkState() == Qt::Checked);
    });

    form_ = new QFormLayout; // the rest comes below the list
    form_->setHorizontalSpacing(14);
    body_->addLayout(form_);
    body_->addStretch();
    form_section(form_, tr("Pilot scheme"));
    auto* scheme = new QComboBox;
    scheme->setObjectName("scheme");
    for (const auto& [text, type] : {std::pair{tr("None"), PilotSchemeType::StepDistanceAndOC}, {tr("Permissive, underreaching (PUTT)"), PilotSchemeType::PUTT},
                                     {tr("Permissive, overreaching (POTT)"), PilotSchemeType::POTT}, {tr("Blocking (DCB)"), PilotSchemeType::DCB},
                                     {tr("Unblocking (DCUB)"), PilotSchemeType::DCUB}}) {
        scheme->addItem(text, static_cast<int>(type));
    }
    scheme->setCurrentIndex(scheme->findData(static_cast<int>(draft.pilot_scheme.scheme_type)));
    form_->addRow(form_label(tr("Scheme")), scheme);
    auto* other = new QComboBox;
    other->setObjectName("other end");
    other->addItem(tr("None"), -1);
    for (const auto& rg : study.relay_groups) {
        if (rg.id != id) other->addItem(QString::fromStdString(rg.name), rg.id);
    }
    other->setCurrentIndex(std::max(0, other->findData(draft.pilot_scheme.remote_relay_group_id)));
    form_->addRow(form_label(tr("Other end")), other);
    store_.push_back([scheme, other, &draft] {
        draft.pilot_scheme.scheme_type = static_cast<PilotSchemeType>(scheme->currentData().toInt());
        draft.pilot_scheme.remote_relay_group_id = other->currentData().toInt();
    });
    QWidget* delay = number(tr("Channel delay"), draft.pilot_scheme.channel_delay_sec, 1.0, "s");
    QWidget* wait = number(tr("Wait for block"), draft.pilot_scheme.dcb_coord_delay_sec, 1.0, "s");
    checks_.push_back([&draft] {
        return draft.pilot_scheme.channel_delay_sec < 0.0 || draft.pilot_scheme.dcb_coord_delay_sec < 0.0 ? tr("A delay cannot be less than 0.") : QString();
    });
    const auto follow = [this, scheme, other, delay, wait] {
        const auto type = static_cast<PilotSchemeType>(scheme->currentData().toInt());
        form_->setRowVisible(other, type != PilotSchemeType::StepDistanceAndOC);
        form_->setRowVisible(delay, type != PilotSchemeType::StepDistanceAndOC);
        form_->setRowVisible(wait, type == PilotSchemeType::DCB);
        resize(width(), sizeHint().height());
    };
    connect(scheme, &QComboBox::currentIndexChanged, this, follow);
    follow();
    fill({});
}

void RelayGroupDialog::showEvent(QShowEvent* event) {
    layout()->activate(); // the theme has changed the size of everything in it by now
    resize(620, sizeHint().height());
    FormDialog::showEvent(event);
}

protection::RelayGroup& RelayGroupDialog::group() const { return find_group(draft_, id_); }

const RelayGroupDialog::Row* RelayGroupDialog::selected() const {
    const auto items = relays_->selectedItems();
    return items.isEmpty() ? nullptr : &rows_[static_cast<std::size_t>(items.first()->row())];
}

void RelayGroupDialog::fill(const std::string& select) {
    const bool was_quiet = std::exchange(quiet_, true);
    const auto& rg = group();
    rows_.clear();
    relays_->setRowCount(0);
    const auto add_row = [&](const Row& row, const QString& name, const QString& about, const std::vector<std::string>& elements, bool on) {
        QStringList list;
        for (const auto& e : elements) list << QString::fromStdString(rg.short_name(e));
        const int at = relays_->rowCount();
        relays_->insertRow(at);
        rows_.push_back(row);
        auto* service = new QTableWidgetItem;
        service->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsUserCheckable);
        if (!row.loose) service->setCheckState(on ? Qt::Checked : Qt::Unchecked);
        relays_->setItem(at, 0, service);
        int column = 1;
        for (const QString& text : {name, about, list.isEmpty() ? tr("None yet") : list.join(", ")}) {
            auto* item = new QTableWidgetItem(text);
            item->setToolTip(text);
            relays_->setItem(at, column++, item);
        }
        if (row.relay == select) relays_->selectRow(at);
    };
    std::vector<std::string> loose;
    for (const auto& e : names_of_elements(rg)) if (!rg.device_of(e)) loose.push_back(e);
    for (const auto& d : rg.devices) {
        QStringList about;
        for (const auto& text : {d.role, d.manufacturer, d.model}) if (!text.empty()) about << QString::fromStdString(text);
        add_row({d.id}, QString::fromStdString(d.id), about.join(", "), edit::elements_in(rg, d.id), rg.in_service && d.in_service);
    }
    if (!loose.empty()) add_row({{}, !rg.devices.empty()}, rg.devices.empty() ? tr("No name yet") : tr("In no relay"), {}, loose, rg.in_service);
    if (!selected() && relays_->rowCount() > 0) relays_->selectRow(0);
    none_->setVisible(rows_.empty());
    relays_->setVisible(!rows_.empty());
    quiet_ = was_quiet;
    update_buttons();
    if (isVisible()) QTimer::singleShot(0, this, [this] { resize(width(), sizeHint().height()); });
}

void RelayGroupDialog::update_buttons() {
    const Row* row = selected();
    edit_->setEnabled(row && !row->loose);
    remove_->setEnabled(row != nullptr);
}

void RelayGroupDialog::settle_service() {
    auto& rg = group();
    if (rg.in_service || rg.devices.empty()) return;
    for (auto& d : rg.devices) d.in_service = false;
    rg.in_service = true;
}

void RelayGroupDialog::switch_relay(const Row& row, bool on) {
    if (row.loose) return;
    if (row.relay.empty()) {
        group().in_service = on;
        return;
    }
    settle_service();
    find_element(group().devices, row.relay)->in_service = on;
}

void RelayGroupDialog::add() {
    const protection::RelayGroup before = group();
    const study::Cases cases = draft_.cases;
    const Renames renames = renames_;
    const auto elements = names_of_elements(before);
    if (before.devices.empty() && !elements.empty()) {
        // Those belong to a relay that has no name yet. It gets one, so that the new relay is another.
        const std::string first = edit::free_device_name(before);
        if (!study::add_device(draft_, id_, first)) return;
        const auto now = names_of_elements(group());
        for (std::size_t i = 0; i < elements.size(); ++i) renames_.emplace_back(elements[i], now[i]);
    }
    if (group().devices.empty()) group().in_service = true;
    settle_service();
    if (const auto name = edit_relay(draft_, id_, {}, renames_, this)) {
        fill(*name);
        return;
    }
    group() = before;
    draft_.cases = cases;
    renames_ = renames;
}

void RelayGroupDialog::edit() {
    const Row* row = selected();
    if (!row || row->loose) return;
    const std::string relay = row->relay;
    const bool out = relay.empty() && !group().in_service;
    const auto name = edit_relay(draft_, id_, relay, renames_, this);
    if (!name) return;
    if (out) settle_service(); // it was out when it had no name
    fill(*name);
}

void RelayGroupDialog::remove() {
    const Row* row = selected();
    if (!row) return;
    auto& rg = group();
    if (row->relay.empty()) {
        for (const auto& e : names_of_elements(rg)) if (!rg.device_of(e)) edit::remove_element(rg, e);
        if (rg.devices.empty()) rg.in_service = true;
    } else {
        edit::remove_device(rg, row->relay);
    }
    fill({});
}

RelayDialog::RelayDialog(protection::RelayDevice& draft, const QString& place, std::vector<std::string> taken, QWidget* parent)
    : FormDialog(tr("Relay"), draft.id, std::move(taken), parent) {
    form_->insertRow(0, muted(place));
    checks_.push_back([&draft] { return QString::fromStdString(edit::device_name_problem(draft.id).value_or("")); });
    auto* role = new QComboBox;
    role->setObjectName("role");
    role->setEditable(true);
    role->addItems({QString(), tr("Primary"), tr("Backup"), tr("Breaker failure")});
    role->setCurrentText(QString::fromStdString(draft.role));
    form_->addRow(form_label(tr("Role")), role);
    store_.push_back([role, &draft] { draft.role = role->currentText().trimmed().toStdString(); });
    check(tr("In service"), draft.in_service)->setToolTip(tr("Clear it to see how the others in the group do without it"));

    form_section(form_, tr("Records"));
    for (const auto& [label, name, text] : {std::tuple{tr("Manufacturer"), "manufacturer", &draft.manufacturer}, {tr("Model"), "model", &draft.model},
                                            {tr("Serial number"), "serial", &draft.serial_number}, {tr("Firmware"), "firmware", &draft.firmware},
                                            {tr("Settings date"), "settings date", &draft.settings_date}}) {
        auto* edit = new QLineEdit(QString::fromStdString(*text));
        edit->setObjectName(name);
        form_->addRow(form_label(label), edit);
        store_.push_back([edit, text] { *text = edit->text().trimmed().toStdString(); });
    }
    notes(draft.notes);
    body_->addStretch();
}

} // namespace vail::app
