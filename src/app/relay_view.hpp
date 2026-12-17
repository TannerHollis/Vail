#pragma once

#include "curve_plot.hpp"
#include "document.hpp"
#include "panels.hpp"

#include <vail/protection/stepped_event.hpp>

#include <QWidget>

#include <algorithm>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace vail::app {

template <class List>
auto* find_element(List& items, const std::string& id) {
    const auto it = std::find_if(items.begin(), items.end(), [&id](const auto& e) { return e.id == id; });
    return it == items.end() ? nullptr : &*it;
}

template <class T>
const T* find_number(const std::vector<T>& items, int id) {
    const auto it = std::find_if(items.begin(), items.end(), [id](const T& t) { return t.id == id; });
    return it == items.end() ? nullptr : &*it;
}

/// Long times need no thousandths.
[[nodiscard]] inline QString brief_time(Real s) { return s < 100.0 ? QString("%1 s").arg(s, 0, 'f', 3) : QString("%1 s").arg(s, 0, 'f', 0); }

/// What the two panels about relays have in common: the study they follow, and what each relay does in the fault on screen.
class RelayView : public QWidget {
    Q_OBJECT

public:
    using QWidget::QWidget;

    /// Look at the base model under other conditions: `network` is a copy that has them, or null for the base model itself.
    /// Takes effect with the next set_study().
    void set_conditions(std::shared_ptr<const NetworkModel> network) {
        network_changed_ = network_changed_ || network_ != network;
        network_ = std::move(network);
    }
    [[nodiscard]] const std::optional<RelayRef>& selected() const { return selected_; }

protected:
    using Part = RelayRef::Part;

    [[nodiscard]] const NetworkModel& net() const { return network_ ? *network_ : study_->network; }
    [[nodiscard]] const protection::RelayGroup* relay(int id) const { return study_ ? find_number(study_->relay_groups, id) : nullptr; }
    [[nodiscard]] const Bus* bus_of(const protection::RelayGroup& relay) const {
        const auto end = protection::terminal_of(net(), relay);
        return end ? find_number(net().buses(), end->bus) : nullptr;
    }
    [[nodiscard]] QString place_text(const protection::RelayGroup& relay) const {
        const Bus* bus = bus_of(relay);
        const QString branch = equipment_name(net(), relay.branch);
        if (is_neutral(relay.end)) return tr("%1, %2").arg(branch, QString::fromStdString(protection::end_name(net(), relay.branch, relay.end)));
        return bus ? tr("%1, at %2 %3").arg(branch).arg(bus->id).arg(QString::fromStdString(bus->name)) : branch;
    }
    [[nodiscard]] bool exists(const RelayRef& ref) const {
        const auto* rg = relay(ref.relay);
        if (!rg) return false;
        if (ref.part == Part::Overcurrent) return find_element(rg->oc_elements, ref.element) != nullptr;
        if (ref.part == Part::Zone) return find_element(rg->distance_zones, ref.element) != nullptr;
        if (ref.part == Part::Device) return find_element(rg->devices, ref.element) != nullptr;
        return true;
    }
    /// What a relay does in the fault on screen, or null.
    [[nodiscard]] const protection::RelayGroupEvaluation* seen(int id) const {
        for (const auto& ev : seen_) {
            if (ev.relay_group_id == id) return &ev;
        }
        return nullptr;
    }
    [[nodiscard]] QString label_of(const RelayRef& ref) const {
        const auto* rg = relay(ref.relay);
        const QString name = rg ? QString::fromStdString(rg->name) : QString();
        return ref.element.empty() ? name : name + " " + QString::fromStdString(ref.element);
    }
    void evaluate(const shortcircuit::FaultResult* fault) {
        has_fault_ = fault != nullptr;
        seen_.clear();
        if (fault && study_) seen_ = protection::ProtectionEngine::evaluate_relays(net(), study_->relay_groups, *fault);
    }

    std::shared_ptr<const Study> study_;
    std::shared_ptr<const NetworkModel> network_; // under the open conditions; null for the base model
    bool network_changed_{false};
    int opened_{-1}; // which study it is; see Document::opened()
    bool has_fault_{false};
    std::vector<protection::RelayGroupEvaluation> seen_;
    std::optional<RelayRef> selected_;
    bool quiet_{false};
};

} // namespace vail::app
