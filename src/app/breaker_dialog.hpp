#pragma once

#include "case_dialogs.hpp"

#include <vale/protection/relay_models.hpp>

namespace vale::app {

/// What the relays at one breaker have in common: its name and trip time, and how it works with the other end.
/// CT and VT ratios belong to each relay instead, and are beside its other settings.
class BreakerDialog : public FormDialog {
    Q_OBJECT

public:
    /// `place` says where the breaker is. `draft` may not be one of the study's own.
    BreakerDialog(const Study& study, protection::RelayGroup& draft, const QString& place, QWidget* parent = nullptr);
};

} // namespace vale::app
