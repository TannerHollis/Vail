#include <vail/edit/records.hpp>

#include <algorithm>
#include <array>
#include <random>
#include <set>
#include <utility>

namespace vail {

Identity new_identity() {
    static constexpr char kLetters[] = "0123456789abcdefghjkmnpqrstvwxyz"; // 32, without those that look like others
    // From the operating system. Without the name, GCC's library asks the processor, and some processors answer with zeros. Windows ignores
    // the name.
    std::random_device random("/dev/urandom");
    Identity out;
    for (int part = 0; part < 4; ++part) {
        unsigned bits = random();
        for (int i = 0; i < 5; ++i, bits >>= 5) out.text += kLetters[bits & 31];
    }
    return out;
}

bool from_number(const Identity& identity) noexcept { return identity.text.find('-') != std::string::npos; }

} // namespace vail

namespace vail::edit {

RecordKind record_kind(Kind kind) {
    switch (kind) {
        case Kind::Bus: return RecordKind::Bus;
        case Kind::Line: return RecordKind::Line;
        case Kind::Transformer2W: return RecordKind::Transformer2W;
        case Kind::Transformer3W: return RecordKind::Transformer3W;
        case Kind::Generator: return RecordKind::Generator;
        case Kind::Inverter: return RecordKind::Inverter;
        case Kind::Load: return RecordKind::Load;
        case Kind::Shunt: return RecordKind::Shunt;
        case Kind::GroundingBank: return RecordKind::GroundingBank;
    }
    return RecordKind::Bus;
}

void for_each_identity(Study& study, const std::function<void(RecordKind, int, const std::string&, Identity&)>& visit) {
    const auto all = [&visit](auto& records, RecordKind kind) {
        for (auto& r : records) visit(kind, r.id, {}, r.uid);
    };
    NetworkModel& net = study.network;
    all(net.substations_mut(), RecordKind::Substation);
    all(net.buses_mut(), RecordKind::Bus);
    all(net.lines_mut(), RecordKind::Line);
    all(net.mutuals_mut(), RecordKind::Mutual);
    all(net.transformers_2w_mut(), RecordKind::Transformer2W);
    all(net.transformers_3w_mut(), RecordKind::Transformer3W);
    all(net.generators_mut(), RecordKind::Generator);
    all(net.ibrs_mut(), RecordKind::Inverter);
    all(net.loads_mut(), RecordKind::Load);
    all(net.shunts_mut(), RecordKind::Shunt);
    all(net.grounding_banks_mut(), RecordKind::GroundingBank);
    all(study.relay_groups, RecordKind::RelayGroup);
    for (auto& rg : study.relay_groups) {
        const auto within = [&visit, &rg](auto& parts, RecordKind kind) {
            for (auto& p : parts) visit(kind, rg.id, p.id, p.uid);
        };
        within(rg.devices, RecordKind::Device);
        within(rg.oc_elements, RecordKind::Overcurrent);
        within(rg.distance_zones, RecordKind::Zone);
        within(rg.diff_elements, RecordKind::Differential);
    }
    study::Cases& cases = study.cases;
    all(cases.power_flow, RecordKind::PowerFlowCase);
    all(cases.fault, RecordKind::FaultCase);
    all(cases.studies, RecordKind::Study);
    all(cases.contingencies, RecordKind::Contingency);
    for (auto& c : cases.pair_cases) {
        if (c.custom) visit(RecordKind::PairCase, c.id, {}, c.uid);
        else c.uid = {};
    }
}

void for_each_link(Study& study, const std::function<void(const Link&, RecordKind, int&)>& visit) {
    using R = RecordKind;
    const auto ref = [&visit](const Link& from, Ref& r) { visit(from, record_kind(r.kind), r.id); };
    const auto refs = [&ref](const Link& from, std::vector<Ref>& all) {
        for (auto& r : all) ref(from, r);
    };
    NetworkModel& net = study.network;
    for (auto& b : net.buses_mut()) visit({R::Bus, b.id, nullptr, "substation_id"}, R::Substation, b.substation_id);
    for (auto& l : net.lines_mut()) {
        visit({R::Line, l.id, nullptr, "bus_from"}, R::Bus, l.bus_from);
        visit({R::Line, l.id, nullptr, "bus_to"}, R::Bus, l.bus_to);
    }
    for (auto& m : net.mutuals_mut()) {
        visit({R::Mutual, m.id, nullptr, "line1_id"}, R::Line, m.line1_id);
        visit({R::Mutual, m.id, nullptr, "line2_id"}, R::Line, m.line2_id);
    }
    for (auto& x : net.transformers_2w_mut()) {
        visit({R::Transformer2W, x.id, nullptr, "bus_primary"}, R::Bus, x.bus_primary);
        visit({R::Transformer2W, x.id, nullptr, "bus_secondary"}, R::Bus, x.bus_secondary);
        visit({R::Transformer2W, x.id, nullptr, "controlled_bus"}, R::Bus, x.controlled_bus);
    }
    for (auto& x : net.transformers_3w_mut()) {
        visit({R::Transformer3W, x.id, nullptr, "bus_primary"}, R::Bus, x.bus_primary);
        visit({R::Transformer3W, x.id, nullptr, "bus_secondary"}, R::Bus, x.bus_secondary);
        visit({R::Transformer3W, x.id, nullptr, "bus_tertiary"}, R::Bus, x.bus_tertiary);
    }
    const auto on_bus = [&visit](auto& all, R kind) {
        for (auto& e : all) visit({kind, e.id, nullptr, "bus_id"}, R::Bus, e.bus_id);
    };
    on_bus(net.generators_mut(), R::Generator);
    on_bus(net.ibrs_mut(), R::Inverter);
    on_bus(net.loads_mut(), R::Load);
    on_bus(net.shunts_mut(), R::Shunt);
    on_bus(net.grounding_banks_mut(), R::GroundingBank);

    for (auto& rg : study.relay_groups) {
        ref({R::RelayGroup, rg.id, nullptr, "branch"}, rg.branch);
        visit({R::RelayGroup, rg.id, nullptr, "pilot_scheme.remote_relay_group_id"}, R::RelayGroup, rg.pilot_scheme.remote_relay_group_id);
        for (auto& e : rg.oc_elements) visit({R::Overcurrent, rg.id, &e.uid, "polarizing_relay_group_id"}, R::RelayGroup, e.polarizing_relay_group_id);
        for (auto& z : rg.distance_zones) visit({R::Zone, rg.id, &z.uid, "mutual_parallel_line_id"}, R::Line, z.mutual_parallel_line_id);
        for (auto& d : rg.diff_elements) {
            visit({R::Differential, rg.id, &d.uid, "remote_relay_group_id"}, R::RelayGroup, d.remote_relay_group_id);
            visit({R::Differential, rg.id, &d.uid, "second_remote_relay_group_id"}, R::RelayGroup, d.second_remote_relay_group_id);
        }
    }

    study::Cases& cases = study.cases;
    const auto conditions = [&](R kind, study::Case& c) {
        refs({kind, c.id, nullptr, "outages"}, c.outages);
        refs({kind, c.id, nullptr, "restored"}, c.restored);
        for (auto& s : c.settings) ref({kind, c.id, nullptr, "settings"}, s.on);
    };
    const auto fault = [&visit](R kind, int number, study::FaultSetup& f) {
        visit({kind, number, nullptr, "bus_id"}, R::Bus, f.bus_id);
        visit({kind, number, nullptr, "line_id"}, R::Line, f.line_id);
    };
    const auto ruled_out = [&refs](const Link& from, std::vector<study::RuledOut>& all) {
        for (auto& r : all) refs(from, r.outages);
    };
    for (auto& c : cases.power_flow) conditions(R::PowerFlowCase, c);
    for (auto& c : cases.fault) {
        conditions(R::FaultCase, c);
        fault(R::FaultCase, c.id, c);
    }
    for (auto& s : cases.studies) {
        for (auto& t : s.terminals) ref({R::Study, s.id, nullptr, "terminals"}, t.branch);
    }
    for (auto& c : cases.contingencies) {
        visit({R::Contingency, c.id, nullptr, "study_id"}, R::Study, c.study_id);
        conditions(R::Contingency, c);
        if (!c.accepted) continue;
        const Link accepted{R::Contingency, c.id, nullptr, "accepted"};
        visit(accepted, R::Bus, c.accepted->lowest_bus);
        visit(accepted, R::Bus, c.accepted->highest_bus);
        ref(accepted, c.accepted->loaded);
    }
    for (auto& p : cases.pairs) {
        visit({R::Pair, p.id, nullptr, "primary_id"}, R::RelayGroup, p.primary_id);
        visit({R::Pair, p.id, nullptr, "backup_id"}, R::RelayGroup, p.backup_id);
        ruled_out({R::Pair, p.id, nullptr, "ruled_out"}, p.ruled_out);
    }
    for (auto& c : cases.pair_cases) {
        visit({R::PairCase, c.id, nullptr, "pair_id"}, R::Pair, c.pair_id);
        conditions(R::PairCase, c);
        fault(R::PairCase, c.id, c);
    }
    for (auto& c : cases.coverage) {
        const int relay = c.relay_id; // its own number is one of those that a visitor may change
        visit({R::Coverage, relay, nullptr, "relay_id"}, R::RelayGroup, c.relay_id);
        ruled_out({R::Coverage, relay, nullptr, "ruled_out"}, c.ruled_out);
        for (auto& w : c.worst) {
            ref({R::Coverage, relay, nullptr, "worst"}, w.line);
            refs({R::Coverage, relay, nullptr, "worst"}, w.outages);
        }
    }
}

void for_each_reference(Study& study, const std::function<void(RecordKind, int&)>& visit) {
    for_each_link(study, [&visit](const Link&, RecordKind to, int& number) { visit(to, number); });
}

namespace {

using Place = std::pair<int, std::string>; // the number, and the name within a relay group

std::string derived(RecordKind kind, int number, const std::string& name) {
    static constexpr const char* kNames[] = {"substation", "bus", "line", "mutual", "transformer", "transformer3", "generator", "inverter", "load", "shunt",
                                             "bank", "relay", "device", "overcurrent", "zone", "differential", "flow_case", "fault_case", "study", "contingency",
                                             "pair", "pair_case", "coverage"};
    return kNames[static_cast<int>(kind)] + ("-" + std::to_string(number)) + (name.empty() ? "" : "/" + name);
}

} // namespace

void settle_identities(Study& study, const Study* before) {
    std::map<std::string, std::pair<RecordKind, Place>> originals;
    if (before) {
        // Copying is cheaper than a second list of everything for constant studies.
        Study old;
        old.network = before->network;
        old.relay_groups = before->relay_groups;
        old.cases = before->cases;
        for_each_identity(old, [&originals](RecordKind kind, int number, const std::string& name, Identity& uid) {
            originals.emplace(uid.text, std::pair{kind, Place{number, name}});
        });
    }
    std::set<std::string> originals_seen;
    for_each_identity(study, [&](RecordKind kind, int number, const std::string& name, Identity& uid) {
        const auto original = originals.find(uid.text);
        if (original != originals.end() && original->second == std::pair{kind, Place{number, name}}) originals_seen.insert(uid.text);
    });
    std::set<std::string> used;
    for_each_identity(study, [&](RecordKind kind, int number, const std::string& name, Identity& uid) {
        const bool copy = originals_seen.contains(uid.text) && originals.at(uid.text) != std::pair{kind, Place{number, name}};
        if (uid.empty() || copy || !used.insert(uid.text).second) {
            uid = new_identity();
            used.insert(uid.text);
        }
    });
}

void derive_identities(Study& study) {
    std::set<std::string> used;
    std::vector<std::pair<std::string, Identity*>> missing;
    // Those that are there come first, so that none of them is taken.
    for_each_identity(study, [&](RecordKind kind, int number, const std::string& name, Identity& uid) {
        if (uid.empty()) missing.emplace_back(derived(kind, number, name), &uid);
        else if (!used.insert(uid.text).second) missing.emplace_back(uid.text, &uid); // such as a line that someone copied in the file
    });
    for (auto& [wanted, uid] : missing) {
        std::string text = wanted;
        for (int i = 2; !used.insert(text).second; ++i) text = wanted + "-" + std::to_string(i);
        uid->text = std::move(text);
    }
}

void clear_identities(Study& study) {
    for_each_identity(study, [](RecordKind, int, const std::string&, Identity& uid) { uid = {}; });
}

void renumber(Study& study, const std::map<RecordKind, std::map<int, int>>& numbers) {
    const auto change = [&numbers](RecordKind kind, int& number) {
        const auto of_kind = numbers.find(kind);
        if (of_kind == numbers.end()) return;
        const auto to = of_kind->second.find(number);
        if (to != of_kind->second.end()) number = to->second;
    };
    const auto all = [&change](auto& records, RecordKind kind) {
        for (auto& r : records) change(kind, r.id);
    };
    for_each_reference(study, change);
    NetworkModel& net = study.network;
    all(net.substations_mut(), RecordKind::Substation);
    all(net.lines_mut(), RecordKind::Line);
    all(net.mutuals_mut(), RecordKind::Mutual);
    all(net.transformers_2w_mut(), RecordKind::Transformer2W);
    all(net.transformers_3w_mut(), RecordKind::Transformer3W);
    all(net.generators_mut(), RecordKind::Generator);
    all(net.ibrs_mut(), RecordKind::Inverter);
    all(net.loads_mut(), RecordKind::Load);
    all(net.shunts_mut(), RecordKind::Shunt);
    all(net.grounding_banks_mut(), RecordKind::GroundingBank);
    all(study.relay_groups, RecordKind::RelayGroup);
    study::Cases& cases = study.cases;
    all(cases.power_flow, RecordKind::PowerFlowCase);
    all(cases.fault, RecordKind::FaultCase);
    all(cases.studies, RecordKind::Study);
    all(cases.contingencies, RecordKind::Contingency);
    all(cases.pairs, RecordKind::Pair);
    all(cases.pair_cases, RecordKind::PairCase);

    // The network looks buses up by number, so it has to be told.
    NetworkModel made(net.base_mva(), net.frequency_hz());
    for (auto& b : net.buses_mut()) {
        change(RecordKind::Bus, b.id);
        made.add_bus(std::move(b));
    }
    made.substations_mut() = std::move(net.substations_mut());
    made.lines_mut() = std::move(net.lines_mut());
    made.mutuals_mut() = std::move(net.mutuals_mut());
    made.transformers_2w_mut() = std::move(net.transformers_2w_mut());
    made.transformers_3w_mut() = std::move(net.transformers_3w_mut());
    made.generators_mut() = std::move(net.generators_mut());
    made.ibrs_mut() = std::move(net.ibrs_mut());
    made.loads_mut() = std::move(net.loads_mut());
    made.shunts_mut() = std::move(net.shunts_mut());
    made.grounding_banks_mut() = std::move(net.grounding_banks_mut());
    net = std::move(made);
}

} // namespace vail::edit
