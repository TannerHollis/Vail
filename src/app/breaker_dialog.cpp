#include "breaker_dialog.hpp"

#include "form_kit.hpp"

#include <vail/edit/relay_edit.hpp>

#include <QCheckBox>
#include <QComboBox>
#include <QLineEdit>
#include <QVBoxLayout>

#include <tuple>

namespace vail::app {

using protection::PilotSchemeType;

BreakerDialog::BreakerDialog(const Study& study, protection::RelayGroup& draft, const QString& place, QWidget* parent)
    : FormDialog(tr("Breaker"), draft.name, {}, parent) {
    form_->insertRow(0, muted(place));
    number(tr("Trip time"), draft.breaker_interrupt_time_sec, 1.0, "s")->setToolTip(tr("From the trip signal of any of its relays until the current is interrupted"));
    checks_.push_back([&draft] { return draft.breaker_interrupt_time_sec < 0.0 ? tr("The trip time cannot be less than 0.") : QString(); });
    check(tr("Relays in service"), draft.in_service);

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
        if (rg.id != draft.id) other->addItem(QString::fromStdString(rg.name), rg.id);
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
        adjustSize();
    };
    connect(scheme, &QComboBox::currentIndexChanged, this, follow);
    follow();
    body_->addStretch();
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
    check(tr("In service"), draft.in_service)->setToolTip(tr("Clear it to see how the others at this breaker do without it"));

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
