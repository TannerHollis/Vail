#include "search_common.hpp"

#include <vail/io/model_io.hpp>
#include <vail/protection/pairs.hpp>
#include <vail/study/pairs.hpp>
#include <vail/study/run.hpp>

#include <algorithm>
#include <cstdint>
#include <cstdio>

namespace vail::study {

using protection::RelayGroup;
using shortcircuit::FaultType;

Ref branch_of(const RelayGroup& rg) { return rg.branch; }

std::set<int> buses_of(const protection::Terminal& at) {
    std::set<int> out(at.looks_at.begin(), at.looks_at.end());
    out.insert(at.bus);
    return out;
}

bool same_outage(std::vector<Ref> a, std::vector<Ref> b) {
    std::sort(a.begin(), a.end());
    std::sort(b.begin(), b.end());
    return a == b;
}

bool data_missing(const NetworkModel& net, FaultType type) {
    const auto issues = edit::check_fault_data(net, to_ground(type));
    return std::any_of(issues.begin(), issues.end(), [](const auto& i) { return i.blocks_solution; });
}

std::vector<Ref> equipment_near(const NetworkModel& net, std::set<int> buses, const std::set<Ref>& keep, int buses_out) {
    struct Branch {
        Ref ref;
        std::vector<int> buses;
    };
    std::vector<Branch> branches;
    for (const auto& l : net.lines()) if (l.in_service) branches.push_back({{Kind::Line, l.id}, {l.bus_from, l.bus_to}});
    for (const auto& x : net.transformers_2w()) if (x.in_service) branches.push_back({{Kind::Transformer2W, x.id}, {x.bus_primary, x.bus_secondary}});
    for (const auto& x : net.transformers_3w()) if (x.in_service) branches.push_back({{Kind::Transformer3W, x.id}, {x.bus_primary, x.bus_secondary, x.bus_tertiary}});

    const auto touches = [&buses](const std::vector<int>& ends) { return std::any_of(ends.begin(), ends.end(), [&buses](int b) { return buses.contains(b); }); };
    for (int step = 0; step < buses_out; ++step) {
        std::set<int> wider = buses;
        for (const auto& b : branches) {
            if (touches(b.buses)) wider.insert(b.buses.begin(), b.buses.end());
        }
        if (wider.size() == buses.size()) break;
        buses = std::move(wider);
    }
    std::vector<Ref> out;
    for (const auto& b : branches) {
        if (touches(b.buses) && !keep.contains(b.ref)) out.push_back(b.ref);
    }
    for (const auto& g : net.generators()) if (g.in_service && buses.contains(g.bus_id)) out.push_back({Kind::Generator, g.id});
    for (const auto& i : net.ibrs()) if (i.in_service && buses.contains(i.bus_id)) out.push_back({Kind::Inverter, i.id});
    return out;
}

std::vector<std::vector<Ref>> outage_sets(const std::vector<Ref>& near, bool two_out) {
    std::vector<std::vector<Ref>> sets(1);
    for (const Ref& r : near) sets.push_back({r});
    for (std::size_t i = 0; two_out && i < near.size(); ++i) {
        for (std::size_t k = i + 1; k < near.size(); ++k) sets.push_back({near[i], near[k]});
    }
    return sets;
}

std::size_t count_sets(std::size_t near, bool two_out) { return 1 + near + (two_out && near > 0 ? near * (near - 1) / 2 : 0); }

std::optional<NetworkModel> with_outages(const NetworkModel& net, const std::vector<Ref>& outages, bool from_power_flow) {
    Case c;
    c.outages = outages;
    NetworkModel out = with_conditions(net, c);
    return from_power_flow ? with_power_flow(std::move(out)) : std::optional(std::move(out));
}

shortcircuit::FaultResult solve_in(const NetworkModel& net, const FaultSetup& fault) {
    shortcircuit::ShortCircuitOptions options;
    options.include_ibr_contributions = fault.inverters;
    if (fault.from_power_flow) options.pre_fault = shortcircuit::PreFaultCondition::PowerFlow;
    return shortcircuit::ShortCircuitSolver::simulate_fault(net, spec_of(fault), options);
}

std::string hash_of(const std::string& text) { // FNV-1a
    std::uint64_t h = 14695981039346656037ull;
    for (const unsigned char c : text) h = (h ^ c) * 1099511628211ull;
    char out[17];
    std::snprintf(out, sizeof out, "%016llx", static_cast<unsigned long long>(h));
    return out;
}

std::string network_text(const NetworkModel& net) {
    NetworkModel n = net;
    for (auto& b : n.buses_mut()) {
        b.name.clear();
        b.pos_x = b.pos_y = b.bar_length = 0.0;
        b.bar_vertical = b.has_position = false;
        b.v_mag_pu = 1.0;
        b.v_ang_deg = 0.0;
    }
    const auto plain = [](auto& all) {
        for (auto& e : all) {
            e.name.clear();
            e.graphic = {};
        }
    };
    plain(n.lines_mut());
    for (auto& l : n.lines_mut()) l.max_load_mva = l.max_load_angle_deg = l.max_load_v_pu = 0.0; // no fault depends on them
    plain(n.transformers_2w_mut());
    plain(n.transformers_3w_mut());
    plain(n.generators_mut());
    plain(n.ibrs_mut());
    plain(n.loads_mut());
    plain(n.shunts_mut());
    plain(n.grounding_banks_mut());
    return io::JsonModelIO::to_json_string(n, {}, {});
}

std::string relays_text(const edit::Study& study, const std::vector<int>& ids) {
    auto relays = protection::with_remotes(study.relay_groups, ids);
    for (auto& rg : relays) {
        rg.name.clear();
        for (auto& d : rg.devices) { // what is only for the records changes no result
            protection::RelayDevice plain;
            plain.id = d.id;
            plain.in_service = d.in_service;
            d = std::move(plain);
        }
    }
    return io::JsonModelIO::to_json_string(NetworkModel(study.network.base_mva(), 60.0), relays, {});
}

} // namespace vail::study
