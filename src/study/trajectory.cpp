#include <vale/study/trajectory.hpp>

#include <vale/protection/coordination.hpp>
#include <vale/protection/stepped_event.hpp>
#include <vale/study/run.hpp>

#include <algorithm>

namespace vale::study {

std::vector<FaultStep> slide_fault(const NetworkModel& net, const std::vector<protection::RelayGroup>& relays, const FaultCase& fault) {
    if (fault.where == shortcircuit::FaultLocationKind::Bus) return {};
    std::vector<Real> percents{1.0};
    for (Real p = 5.0; p < 99.0; p += 5.0) percents.push_back(p);
    percents.push_back(99.0);
    const NetworkModel with = with_conditions(net, fault);
    const auto solved = solve_along(with, fault, percents);
    if (!solved.result) return {};
    std::vector<FaultStep> out;
    for (std::size_t i = 0; i < percents.size(); ++i) out.push_back({percents[i], protection::ProtectionEngine::evaluate_relays(with, relays, (*solved.result)[i])});
    return out;
}

bool counts_from_first_bus(const NetworkModel& net, const protection::RelayGroup& relay, int line_id) {
    const auto at = protection::terminal_of(net, relay);
    const auto line = std::find_if(net.lines().begin(), net.lines().end(), [line_id](const auto& l) { return l.id == line_id; });
    if (!at || line == net.lines().end()) return true;
    if (!relay.is_transformer && relay.branch_id == line_id) return relay.at_from_terminal;
    for (const int near : {at->remote_bus, at->bus}) {
        if (line->bus_from == near) return true;
        if (line->bus_to == near) return false;
    }
    return true;
}

std::vector<std::vector<TrajectoryPoint>> trajectory(
    const std::vector<FaultStep>& steps, int relay_id, const std::string& zone, const std::string& loop, bool from_first_bus) {
    if (loop.empty() || loop[0] < 'A' || loop[0] > 'C') return {};
    const auto index = static_cast<std::size_t>(loop[0] - 'A');
    std::vector<std::vector<TrajectoryPoint>> out;
    bool broken = true;
    const auto add = [&](const FaultStep& step) {
        const auto ev = std::find_if(step.seen.begin(), step.seen.end(), [&](const auto& e) { return e.relay_group_id == relay_id; });
        if (ev == step.seen.end()) return;
        const auto op = std::find_if(ev->element_ops.begin(), ev->element_ops.end(), [&](const auto& o) { return o.element_type == "DIST" && o.element_id == zone; });
        const Complex ohms = op == ev->element_ops.end() ? Complex{1e6, 1e6} : op->loops_pri_ohms[index];
        if (std::abs(ohms) > 1e5) {
            broken = true;
            return;
        }
        if (!broken && (ohms * std::conj(out.back().back().ohms)).real() < 0.0) broken = true; // more than a right angle in one step
        if (broken) out.emplace_back();
        broken = false;
        out.back().push_back({from_first_bus ? step.percent : 100.0 - step.percent, ohms});
    };
    if (from_first_bus) std::for_each(steps.begin(), steps.end(), add);
    else std::for_each(steps.rbegin(), steps.rend(), add);
    return out;
}

} // namespace vale::study
