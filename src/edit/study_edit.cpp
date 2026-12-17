#include <vail/edit/study_edit.hpp>

#include <vail/edit/coupling.hpp>
#include <vail/study/pairs.hpp>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <stdexcept>

namespace vail::edit {

namespace {

template <class T>
bool has_id(const std::vector<T>& items, int id) {
    return std::any_of(items.begin(), items.end(), [id](const T& t) { return t.id == id; });
}

template <class T>
void erase_id(std::vector<T>& items, int id) {
    std::erase_if(items, [id](const T& t) { return t.id == id; });
}

std::string pu_text(Real v) {
    char text[32];
    std::snprintf(text, sizeof text, "%.4f pu", v);
    return text;
}

std::string bus_label(const Bus& b) {
    return std::to_string(b.id) + (b.name.empty() ? "" : " " + b.name);
}

} // namespace

bool exists(const NetworkModel& net, Ref ref) {
    switch (ref.kind) {
        case Kind::Bus: return net.bus_index(ref.id).has_value();
        case Kind::Line: return has_id(net.lines(), ref.id);
        case Kind::Transformer2W: return has_id(net.transformers_2w(), ref.id);
        case Kind::Transformer3W: return has_id(net.transformers_3w(), ref.id);
        case Kind::Generator: return has_id(net.generators(), ref.id);
        case Kind::Inverter: return has_id(net.ibrs(), ref.id);
        case Kind::Load: return has_id(net.loads(), ref.id);
        case Kind::Shunt: return has_id(net.shunts(), ref.id);
        case Kind::GroundingBank: return has_id(net.grounding_banks(), ref.id);
    }
    return false;
}

void remove(Study& study, const std::vector<Ref>& refs) {
    NetworkModel& net = study.network;
    for (const Ref& r : refs) {
        switch (r.kind) {
            case Kind::Bus: net.remove_bus(r.id); break;
            case Kind::Line: net.remove_line(r.id); break;
            case Kind::Transformer2W: net.remove_transformer_2w(r.id); break;
            case Kind::Transformer3W: net.remove_transformer_3w(r.id); break;
            case Kind::Generator: erase_id(net.generators_mut(), r.id); break;
            case Kind::Inverter: erase_id(net.ibrs_mut(), r.id); break;
            case Kind::Load: erase_id(net.loads_mut(), r.id); break;
            case Kind::Shunt: erase_id(net.shunts_mut(), r.id); break;
            case Kind::GroundingBank: erase_id(net.grounding_banks_mut(), r.id); break;
        }
    }

    auto& groups = study.relay_groups;
    std::erase_if(groups, [&net](const protection::RelayGroup& rg) {
        return !exists(net, rg.branch);
    });
    const auto forget_missing = [&groups](int& id) {
        if (!has_id(groups, id)) id = -1;
    };
    for (auto& rg : groups) {
        forget_missing(rg.pilot_scheme.remote_relay_group_id);
        for (auto& d : rg.diff_elements) {
            forget_missing(d.remote_relay_group_id);
            forget_missing(d.second_remote_relay_group_id);
        }
        for (auto& e : rg.oc_elements) forget_missing(e.polarizing_relay_group_id);
        for (auto& z : rg.distance_zones) {
            if (!has_id(net.lines(), z.mutual_parallel_line_id)) z.mutual_parallel_line_id = -1;
        }
    }

    const auto gone = [&net](Ref r) { return !exists(net, r); };
    std::erase_if(study.cases.fault, [&gone](const study::FaultCase& c) { return gone(c.at()); });
    std::erase_if(study.cases.pair_cases, [&gone](const study::PairCase& c) { return gone(c.at()) || std::any_of(c.outages.begin(), c.outages.end(), gone); });
    for (auto& p : study.cases.pairs) {
        std::erase_if(p.ruled_out, [&gone](const study::RuledOut& r) { return std::any_of(r.outages.begin(), r.outages.end(), gone); });
    }
    for (auto& c : study.cases.coverage) {
        std::erase_if(c.ruled_out, [&gone](const study::RuledOut& r) { return std::any_of(r.outages.begin(), r.outages.end(), gone); });
        std::erase_if(c.worst, [&gone](const study::CoverageCase& w) { return gone(w.line) || std::any_of(w.outages.begin(), w.outages.end(), gone); });
    }
    for (auto& s : study.cases.studies) std::erase_if(s.terminals, [&gone](const study::StudyTerminal& t) { return gone(t.branch); });
    study::forget_missing_relays(study);
    const auto forget = [&gone](study::Case& c) {
        std::erase_if(c.outages, gone);
        std::erase_if(c.restored, gone);
        std::erase_if(c.settings, [&gone](const study::Setting& s) { return gone(s.on); });
    };
    for (auto& c : study.cases.fault) forget(c);
    for (auto& c : study.cases.power_flow) forget(c);
    for (auto& c : study.cases.contingencies) forget(c);
    for (auto& c : study.cases.pair_cases) forget(c);
}

bool renumber_bus(Study& study, int old_id, int new_id) {
    if (!study.network.renumber_bus(old_id, new_id)) return false;
    for (auto& c : study.cases.fault) {
        if (c.at() == Ref{Kind::Bus, old_id}) c.bus_id = new_id;
    }
    for (auto& c : study.cases.pair_cases) {
        if (c.at() == Ref{Kind::Bus, old_id}) c.bus_id = new_id;
    }
    for (auto& c : study.cases.contingencies) {
        if (!c.accepted) continue;
        for (int* bus : {&c.accepted->lowest_bus, &c.accepted->highest_bus}) {
            if (*bus == old_id) *bus = new_id;
        }
    }
    return true;
}

Study extract(const Study& study, const std::vector<Ref>& refs) {
    const NetworkModel& net = study.network;
    Study clip;
    clip.network = NetworkModel(net.base_mva(), net.frequency_hz());
    NetworkModel& out = clip.network;

    for (const Bus& b : net.buses()) {
        if (std::find(refs.begin(), refs.end(), Ref{Kind::Bus, b.id}) != refs.end()) out.add_bus(b);
    }
    const auto in = [&out](int bus) { return out.bus_index(bus).has_value(); };
    const auto copy_if = [](const auto& from, auto& to, auto keep) {
        std::copy_if(from.begin(), from.end(), std::back_inserter(to), keep);
    };
    copy_if(net.lines(), out.lines_mut(), [&](const auto& l) { return in(l.bus_from) && in(l.bus_to); });
    copy_if(net.transformers_2w(), out.transformers_2w_mut(),
            [&](const auto& x) { return in(x.bus_primary) && in(x.bus_secondary); });
    copy_if(net.transformers_3w(), out.transformers_3w_mut(),
            [&](const auto& x) { return in(x.bus_primary) && in(x.bus_secondary) && in(x.bus_tertiary); });
    copy_if(net.mutuals(), out.mutuals_mut(),
            [&](const auto& m) { return has_id(out.lines(), m.line1_id) && has_id(out.lines(), m.line2_id); });
    const auto on_bus = [&](const auto& e) { return in(e.bus_id); };
    copy_if(net.generators(), out.generators_mut(), on_bus);
    copy_if(net.ibrs(), out.ibrs_mut(), on_bus);
    copy_if(net.loads(), out.loads_mut(), on_bus);
    copy_if(net.shunts(), out.shunts_mut(), on_bus);
    copy_if(net.grounding_banks(), out.grounding_banks_mut(), on_bus);
    return clip;
}

std::vector<Ref> paste(Study& study, const Study& source, Real dx, Real dy) {
    NetworkModel& net = study.network;
    Study clip = source;
    rebase_mva(clip.network, net.base_mva());

    std::vector<Ref> added;
    std::map<int, int> bus_ids{{0, 0}};
    std::map<int, int> line_ids;

    for (Bus b : clip.network.buses()) {
        const int old_id = b.id;
        b.id = 0;
        b.uid = new_identity();
        b.pos_x += dx;
        b.pos_y += dy;
        // Two reference buses would fight; the copy becomes an ordinary regulated bus.
        if (b.type == BusType::Slack) b.type = BusType::PV;
        bus_ids[old_id] = net.add_bus(std::move(b));
        added.push_back({Kind::Bus, bus_ids[old_id]});
    }
    const auto shift = [dx, dy](DiagramPoint& p) { p = {p.x + dx, p.y + dy}; };

    for (TransmissionLine l : clip.network.lines()) {
        const int old_id = l.id;
        l.id = 0;
        l.uid = new_identity();
        l.bus_from = bus_ids.at(l.bus_from);
        l.bus_to = bus_ids.at(l.bus_to);
        for (auto& p : l.graphic.bends) shift(p);
        line_ids[old_id] = net.add_line(std::move(l));
        added.push_back({Kind::Line, line_ids[old_id]});
    }
    for (MutualCouplingPair m : clip.network.mutuals()) {
        m.id = 0;
        m.uid = new_identity();
        m.line1_id = line_ids.at(m.line1_id);
        m.line2_id = line_ids.at(m.line2_id);
        net.add_mutual_coupling(m);
    }
    for (Transformer2W x : clip.network.transformers_2w()) {
        x.id = 0;
        x.uid = new_identity();
        x.bus_primary = bus_ids.at(x.bus_primary);
        x.bus_secondary = bus_ids.at(x.bus_secondary);
        const auto controlled = bus_ids.find(x.controlled_bus);
        x.controlled_bus = controlled == bus_ids.end() ? 0 : controlled->second;
        for (auto& p : x.graphic.bends) shift(p);
        added.push_back({Kind::Transformer2W, net.add_transformer_2w(std::move(x))});
    }
    for (Transformer3W x : clip.network.transformers_3w()) {
        x.id = 0;
        x.uid = new_identity();
        x.bus_primary = bus_ids.at(x.bus_primary);
        x.bus_secondary = bus_ids.at(x.bus_secondary);
        x.bus_tertiary = bus_ids.at(x.bus_tertiary);
        shift(x.graphic.center);
        added.push_back({Kind::Transformer3W, net.add_transformer_3w(std::move(x))});
    }
    const auto attach = [&](auto items, Kind kind, auto add) {
        for (auto& e : items) {
            e.id = 0;
            e.uid = new_identity();
            e.bus_id = bus_ids.at(e.bus_id);
            added.push_back({kind, add(std::move(e))});
        }
    };
    attach(clip.network.generators(), Kind::Generator, [&](Generator&& e) { return net.add_generator(std::move(e)); });
    attach(clip.network.ibrs(), Kind::Inverter, [&](InverterBasedResource&& e) { return net.add_ibr(std::move(e)); });
    attach(clip.network.loads(), Kind::Load, [&](Load&& e) { return net.add_load(std::move(e)); });
    attach(clip.network.shunts(), Kind::Shunt, [&](Shunt&& e) { return net.add_shunt(std::move(e)); });
    attach(clip.network.grounding_banks(), Kind::GroundingBank, [&](GroundingBank&& e) { return net.add_grounding_bank(std::move(e)); });
    return added;
}

TransmissionLine blank_line() {
    TransmissionLine l{};
    l.x1_pu = l.x2_pu = l.x0_pu = 0.0;
    return l;
}

Transformer2W blank_transformer(Real mva_base) {
    Transformer2W x{};
    x.x1_pu = x.x0_pu = 0.0;
    x.mva_base = mva_base;
    return x;
}

Transformer3W blank_transformer3() {
    Transformer3W x{};
    x.z1_p_pu = x.z1_s_pu = x.z1_t_pu = x.z0_p_pu = x.z0_s_pu = x.z0_t_pu = {};
    return x;
}

Generator blank_generator() {
    Generator g{};
    g.xd_sub_pu = g.xd_tran_pu = g.xd_sync_pu = g.x2_pu = g.x0_pu = 0.0;
    return g;
}

std::set<int> line_connected(const NetworkModel& net, int bus_id) {
    std::set<int> found{bus_id};
    std::vector<int> pending{bus_id};
    while (!pending.empty()) {
        const int at = pending.back();
        pending.pop_back();
        for (const auto& l : net.lines()) {
            const int other = l.bus_from == at ? l.bus_to : (l.bus_to == at ? l.bus_from : at);
            if (found.insert(other).second) pending.push_back(other);
        }
    }
    return found;
}

void rebase_mva(NetworkModel& net, Real new_base) {
    if (!(new_base > 0.0)) throw std::invalid_argument("The system MVA base must be positive.");
    const Real k = new_base / net.base_mva(); // impedances scale with k, admittances with 1/k
    if (k == 1.0) return;
    const auto scale = [k](auto&... z) { ((z *= k), ...); };
    const auto scale_admittance = [k](auto&... y) { ((y /= k), ...); };

    for (auto& l : net.lines_mut()) {
        scale(l.r1_pu, l.x1_pu, l.r2_pu, l.x2_pu, l.r0_pu, l.x0_pu);
        scale_admittance(l.b1_pu, l.b2_pu, l.b0_pu);
    }
    for (auto& m : net.mutuals_mut()) scale(m.rm0_pu, m.xm0_pu);
    for (auto& x : net.transformers_2w_mut()) {
        scale(x.r1_pu, x.x1_pu, x.r0_pu, x.x0_pu, x.rg_primary_pu, x.xg_primary_pu, x.rg_secondary_pu,
              x.xg_secondary_pu, x.r0_tertiary_pu, x.x0_tertiary_pu);
        scale_admittance(x.g_mag_pu, x.b_mag_pu);
    }
    for (auto& x : net.transformers_3w_mut()) {
        scale(x.z1_p_pu, x.z1_s_pu, x.z1_t_pu, x.z0_p_pu, x.z0_s_pu, x.z0_t_pu, x.zg_primary_pu, x.zg_secondary_pu,
              x.zg_tertiary_pu);
    }
    for (auto& g : net.generators_mut()) {
        scale(g.ra_pu, g.xd_sub_pu, g.xd_tran_pu, g.xd_sync_pu, g.r2_pu, g.x2_pu, g.r0_pu, g.x0_pu, g.rn_pu, g.xn_pu);
    }
    for (auto& g : net.grounding_banks_mut()) scale(g.r0_pu, g.x0_pu, g.rn_pu, g.xn_pu);
    net.set_base_mva(new_base);
}

std::vector<Issue> check(const NetworkModel& net) {
    std::vector<Issue> issues;
    if (net.buses().empty()) {
        issues.push_back({true, "The diagram has no buses.", {}});
        return issues;
    }

    std::vector<Ref> slacks;
    for (const auto& b : net.buses()) {
        if (b.type == BusType::Slack) slacks.push_back({Kind::Bus, b.id});
    }
    if (slacks.empty()) {
        issues.push_back({true, "No bus is set as the swing (slack) bus.", {}});
    } else if (slacks.size() > 1) {
        issues.push_back({true, "More than one bus is set as the swing (slack) bus.", slacks});
    }

    for (const auto& l : net.lines()) {
        for (const auto& poles : {l.breaker_from_closed, l.breaker_to_closed}) {
            if (poles[0] == poles[1] && poles[1] == poles[2]) continue;
            issues.push_back({true, "Line " + l.name + " has a breaker with only some poles open. Open or close all three.", {{Kind::Line, l.id}}});
        }
    }

    for (std::size_t i = 0; i < net.mutuals().size(); ++i) {
        const auto& m = net.mutuals()[i];
        const std::vector<Ref> lines{{Kind::Line, m.line1_id}, {Kind::Line, m.line2_id}};
        if (const auto problem = coupling_problem(net, m)) issues.push_back({false, *problem, lines});
        for (std::size_t j = 0; j < i; ++j) {
            if (!couplings_overlap(m, net.mutuals()[j])) continue;
            issues.push_back({false, "Two coupled sections of the same lines overlap, so their impedances add up.", lines});
        }
    }

    std::map<int, std::vector<int>> neighbors;
    const auto link = [&neighbors](int a, int b) {
        neighbors[a].push_back(b);
        neighbors[b].push_back(a);
    };
    const auto zero = [&issues](Complex z, const std::string& what, const std::string& name, Ref ref) {
        if (std::abs(z) < 1e-9) issues.push_back({true, what + " " + name + " has no positive-sequence impedance.", {ref}});
    };
    for (const auto& l : net.lines()) {
        const Ref ref{Kind::Line, l.id};
        if (std::abs(net.bus_by_id(l.bus_from).base_kv - net.bus_by_id(l.bus_to).base_kv) > 1e-6) {
            issues.push_back({true, "Line " + l.name + " joins buses with different base voltages.", {ref}});
        }
        if (!l.in_service) continue;
        zero(l.z1_pu(), "Line", l.name, ref);
        if (l.breaker_from_closed[0] && l.breaker_to_closed[0]) link(l.bus_from, l.bus_to);
    }
    for (const auto& x : net.transformers_2w()) {
        if (!x.in_service) continue;
        zero({x.r1_pu, x.x1_pu}, "Transformer", x.name, {Kind::Transformer2W, x.id});
        if (const auto buses = x.joined_buses(); buses.size() == 2) link(buses[0], buses[1]);
    }
    for (const auto& x : net.transformers_3w()) {
        if (!x.in_service) continue;
        if (std::abs(x.z1_p_pu + x.z1_s_pu) < 1e-9 || std::abs(x.z1_s_pu + x.z1_t_pu) < 1e-9 || std::abs(x.z1_t_pu + x.z1_p_pu) < 1e-9) {
            issues.push_back({true, "Transformer " + x.name + " has no positive-sequence impedance.", {{Kind::Transformer3W, x.id}}});
        }
        const auto buses = x.joined_buses();
        for (std::size_t i = 1; i < buses.size(); ++i) link(buses[0], buses[i]);
    }

    if (!slacks.empty()) {
        std::set<int> reached;
        std::vector<int> pending;
        for (const Ref& s : slacks) {
            reached.insert(s.id);
            pending.push_back(s.id);
        }
        while (!pending.empty()) {
            const int at = pending.back();
            pending.pop_back();
            for (const int next : neighbors[at]) {
                if (reached.insert(next).second) pending.push_back(next);
            }
        }
        std::vector<Ref> stranded;
        std::string names;
        for (const auto& b : net.buses()) {
            if (reached.count(b.id)) continue;
            if (stranded.size() < 5) names += (names.empty() ? "" : ", ") + bus_label(b);
            else if (stranded.size() == 5) names += ", ...";
            stranded.push_back({Kind::Bus, b.id});
        }
        if (!stranded.empty()) {
            issues.push_back({true, "Not connected to the swing bus: " + names + ".", stranded});
        }
    }

    for (const auto& b : net.buses()) {
        if (b.type != BusType::PV && b.type != BusType::Slack) continue;
        const auto here = [&b](const auto& e) { return e.bus_id == b.id && e.in_service; };
        if (std::none_of(net.generators().begin(), net.generators().end(), here) &&
            std::none_of(net.ibrs().begin(), net.ibrs().end(), here)) {
            issues.push_back({false, "Bus " + bus_label(b) + " regulates voltage but has no source in service.",
                              {{Kind::Bus, b.id}}});
        }

        // The solver holds the voltage of the last inverter, or of the last generator if there is none.
        std::vector<Ref> sources;
        std::string points;
        Real held = 0.0;
        bool differ = false;
        const auto look = [&](const auto& all, Kind kind) {
            for (const auto& e : all) {
                if (!here(e)) continue;
                differ = differ || (!sources.empty() && std::abs(e.v_set_pu - held) > 1e-6);
                held = e.v_set_pu;
                points += (sources.empty() ? "" : ", ") + e.name + " " + pu_text(held);
                sources.push_back({kind, e.id});
            }
        };
        look(net.generators(), Kind::Generator);
        look(net.ibrs(), Kind::Inverter);
        if (differ) {
            issues.push_back({false, "The sources at bus " + bus_label(b) + " have different voltage set points: " + points + ". The power flow holds " +
                                         pu_text(held) + ".", sources});
        }
    }
    return issues;
}

std::vector<Issue> check_fault_data(const NetworkModel& net, bool ground_fault) {
    std::vector<Issue> issues;
    const auto need = [&issues](bool missing, const std::string& name, const char* what, Ref ref) {
        if (missing) issues.push_back({true, name + " has no " + what + ".", {ref}});
    };
    const auto zero = [](Complex z) { return std::abs(z) < 1e-9; };
    const char* z1 = "positive-sequence impedance";
    const char* z0 = "zero-sequence impedance";
    for (const auto& l : net.lines()) {
        if (!l.in_service) continue;
        const Ref ref{Kind::Line, l.id};
        for (const auto& poles : {l.breaker_from_closed, l.breaker_to_closed}) {
            if (poles[0] != poles[1] || poles[1] != poles[2]) issues.push_back({true, "Line " + l.name + " has a breaker with only some poles open. Open or close all three.", {ref}});
        }
        need(zero(l.z1_pu()), "Line " + l.name, z1, ref);
        need(ground_fault && zero(l.z0_pu()), "Line " + l.name, z0, ref);
        if (std::abs(net.bus_by_id(l.bus_from).base_kv - net.bus_by_id(l.bus_to).base_kv) > 1e-6) {
            issues.push_back({true, "Line " + l.name + " joins buses with different base voltages.", {ref}});
        }
    }
    for (const auto& x : net.transformers_2w()) {
        if (!x.in_service) continue;
        const Ref ref{Kind::Transformer2W, x.id};
        need(zero({x.r1_pu, x.x1_pu}), "Transformer " + x.name, z1, ref);
        need(ground_fault && zero({x.r0_pu, x.x0_pu}), "Transformer " + x.name, z0, ref);
    }
    for (const auto& x : net.transformers_3w()) {
        // One winding of a star equivalent may well be zero, but not two.
        const auto missing = [&zero](Complex p, Complex s, Complex t) { return zero(p + s) || zero(s + t) || zero(t + p); };
        if (!x.in_service) continue;
        const Ref ref{Kind::Transformer3W, x.id};
        need(missing(x.z1_p_pu, x.z1_s_pu, x.z1_t_pu), "Transformer " + x.name, z1, ref);
        need(ground_fault && missing(x.z0_p_pu, x.z0_s_pu, x.z0_t_pu), "Transformer " + x.name, z0, ref);
    }
    for (const auto& g : net.grounding_banks()) {
        if (g.in_service) need(ground_fault && zero({g.r0_pu, g.x0_pu}), "Grounding bank " + g.name, z0, {Kind::GroundingBank, g.id});
    }
    bool any_source = false;
    for (const auto& g : net.generators()) {
        if (!g.in_service) continue;
        any_source = true;
        const Ref ref{Kind::Generator, g.id};
        need(std::abs(g.xd_sub_pu) < 1e-9, "Generator " + g.name, "subtransient reactance", ref);
        need(std::abs(g.x2_pu) < 1e-9, "Generator " + g.name, "negative-sequence reactance", ref);
        need(ground_fault && g.grounded && std::abs(g.x0_pu) < 1e-9, "Generator " + g.name, "zero-sequence reactance", ref);
    }
    if (!any_source) issues.push_back({true, "No generator is in service to supply fault current.", {}});
    return issues;
}

} // namespace vail::edit
