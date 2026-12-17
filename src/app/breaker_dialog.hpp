#pragma once

#include "case_dialogs.hpp"

#include <vail/protection/relay_models.hpp>

namespace vail::app {

/// What the relays at one breaker have in common: its name and trip time, and how it works with the other end.
/// CT and VT ratios belong to each relay instead, and are beside its other settings.
class BreakerDialog : public FormDialog {
    Q_OBJECT

public:
    /// `place` says where the breaker is. `draft` may not be one of the study's own.
    BreakerDialog(const Study& study, protection::RelayGroup& draft, const QString& place, QWidget* parent = nullptr);
};

/// What one of the relays at a breaker is, for the records, and whether it is in service.
class RelayDialog : public FormDialog {
    Q_OBJECT

public:
    /// `taken` are the names of the others at this breaker.
    RelayDialog(protection::RelayDevice& draft, const QString& place, std::vector<std::string> taken, QWidget* parent = nullptr);
};

} // namespace vail::app
