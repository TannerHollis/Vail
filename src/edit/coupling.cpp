#include <vail/edit/coupling.hpp>

#include <algorithm>
#include <cmath>

namespace vail::edit {

namespace {

const TransmissionLine* find_line(const NetworkModel& net, int id) {
    const auto it = std::find_if(net.lines().begin(), net.lines().end(), [id](const auto& l) { return l.id == id; });
    return it == net.lines().end() ? nullptr : &*it;
}

bool joins(const MutualCouplingPair& m, int a, int b) noexcept {
    return (m.line1_id == a && m.line2_id == b) || (m.line1_id == b && m.line2_id == a);
}

bool touches(const TransmissionLine& l, int bus) noexcept { return l.bus_from == bus || l.bus_to == bus; }

} // namespace

Real coupling_base_ohms(const NetworkModel& net, const TransmissionLine& a, const TransmissionLine& b) {
    return net.bus_by_id(a.bus_from).base_kv * net.bus_by_id(b.bus_from).base_kv / net.base_mva();
}

bool runs_opposite(const MutualCouplingPair& m) noexcept { return m.xm0_pu < 0.0 || (m.xm0_pu == 0.0 && m.rm0_pu < 0.0); }

bool likely_opposite(const TransmissionLine& a, const TransmissionLine& b) noexcept {
    if (a.bus_from == b.bus_from || a.bus_to == b.bus_to) return false;
    return a.bus_from == b.bus_to || a.bus_to == b.bus_from;
}

std::optional<Real> coupling_strength(const NetworkModel& net, const MutualCouplingPair& m) {
    const auto* a = find_line(net, m.line1_id);
    const auto* b = find_line(net, m.line2_id);
    if (!a || !b) return std::nullopt;
    const Real along_a = std::abs(m.to_pct_1 - m.from_pct_1) / 100.0;
    const Real along_b = std::abs(m.to_pct_2 - m.from_pct_2) / 100.0;
    const Real own = std::sqrt(std::abs(a->z0_pu()) * along_a * std::abs(b->z0_pu()) * along_b);
    if (own < 1e-12 || std::abs(m.zm0_pu()) < 1e-12) return std::nullopt;
    return std::abs(m.zm0_pu()) / own;
}

std::optional<std::string> coupling_problem(const NetworkModel& net, const MutualCouplingPair& m) {
    const auto* a = find_line(net, m.line1_id);
    const auto* b = find_line(net, m.line2_id);
    if (!a || !b) return "A coupled line is not in the study.";
    if (a == b) return "Line " + a->name + " is coupled with itself.";
    const std::string lines = a->name + " and " + b->name;
    for (const auto& [from, to] : {std::pair{m.from_pct_1, m.to_pct_1}, std::pair{m.from_pct_2, m.to_pct_2}}) {
        if (from < 0.0 || to < 0.0 || from > 100.0 || to > 100.0) return "The coupled section of " + lines + " must be between 0 and 100% of each line.";
        if (from >= to) return "The coupled section of " + lines + " must end after it starts.";
    }
    if (std::abs(m.zm0_pu()) < 1e-12) return "The coupled section of " + lines + " has no mutual impedance.";
    if (const auto strength = coupling_strength(net, m); strength && *strength >= 1.0) {
        return "The mutual impedance between " + lines + " is higher than their own zero-sequence impedance along the section. That is not possible.";
    }
    return std::nullopt;
}

bool couplings_overlap(const MutualCouplingPair& a, const MutualCouplingPair& b) noexcept {
    if (!joins(a, b.line1_id, b.line2_id)) return false;
    const bool same = a.line1_id == b.line1_id;
    const auto shared = [](Real from, Real to, Real other_from, Real other_to) { return std::min(to, other_to) - std::max(from, other_from) > 1e-6; };
    return shared(a.from_pct_1, a.to_pct_1, same ? b.from_pct_1 : b.from_pct_2, same ? b.to_pct_1 : b.to_pct_2) ||
           shared(a.from_pct_2, a.to_pct_2, same ? b.from_pct_2 : b.from_pct_1, same ? b.to_pct_2 : b.to_pct_1);
}

std::vector<int> neighbor_lines(const NetworkModel& net, int line) {
    std::vector<std::pair<int, int>> ranked;
    const auto* own = find_line(net, line);
    if (!own) return {};
    for (const auto& l : net.lines()) {
        if (l.id == line) continue;
        const bool coupled = std::any_of(net.mutuals().begin(), net.mutuals().end(), [&](const auto& m) { return joins(m, line, l.id); });
        const int shared = (touches(l, own->bus_from) ? 1 : 0) + (touches(l, own->bus_to) ? 1 : 0);
        ranked.emplace_back(coupled ? 0 : 3 - shared, l.id);
    }
    std::stable_sort(ranked.begin(), ranked.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    std::vector<int> ids;
    for (const auto& [rank, id] : ranked) ids.push_back(id);
    return ids;
}

std::optional<Complex> line_k0m(const NetworkModel& net, const study::StudyTerminal& relay, int parallel_line) {
    if (relay.branch.kind != Kind::Line) return std::nullopt;
    const auto* own = find_line(net, relay.branch.id);
    const auto* other = find_line(net, parallel_line);
    if (!own || !other || own->z1_pu() == Complex{}) return std::nullopt;
    Complex zm{};
    bool any = false;
    for (const auto& m : net.mutuals()) {
        if (!joins(m, own->id, parallel_line)) continue;
        zm += m.zm0_pu();
        any = true;
    }
    if (!any) return std::nullopt;
    // The impedance is for currents from the first to the last bus of both lines.
    const bool at_start = relay.end == End::First;
    const bool other_starts_here = other->bus_from == (at_start ? own->bus_from : own->bus_to);
    return (at_start == other_starts_here ? 1.0 : -1.0) * zm / (3.0 * own->z1_pu());
}

} // namespace vail::edit
