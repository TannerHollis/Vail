#include "random_edits.hpp"
#include "test_harness.hpp"

#include <vail/core/benchmarks.hpp>
#include <vail/edit/relay_edit.hpp>
#include <vail/project/compare.hpp>
#include <vail/study/pairs.hpp>
#include <vail/study/results.hpp>

#include <algorithm>
#include <random>
#include <set>

namespace vail::tests {

using namespace project;
using io::JsonModelIO;

namespace {

using What = ItemChange::What;

std::vector<std::string> identities(Study s) {
    std::vector<std::string> all;
    edit::for_each_identity(s, [&all](RecordKind, int, const std::string&, Identity& uid) { all.push_back(uid.text); });
    return all;
}

const ItemChange* changed(const Comparison& c, RecordKind kind, What what = What::Changed) {
    const auto it = std::find_if(c.items.begin(), c.items.end(), [&](const auto& i) { return i.kind == kind && i.what == what; });
    return it == c.items.end() ? nullptr : &*it;
}
const FieldChange* field(const ItemChange* item, const std::string& name) {
    if (!item) return nullptr;
    const auto it = std::find_if(item->fields.begin(), item->fields.end(), [&](const auto& f) { return f.field == name; });
    return it == item->fields.end() ? nullptr : &*it;
}

/// The network and relays as text, with records in the order of their numbers.
std::string in_order(Study s) {
    const auto sort = [](auto& all) { std::sort(all.begin(), all.end(), [](const auto& a, const auto& b) { return a.id < b.id; }); };
    NetworkModel& n = s.network;
    sort(n.substations_mut()); sort(n.lines_mut()); sort(n.mutuals_mut()); sort(n.transformers_2w_mut()); sort(n.transformers_3w_mut());
    sort(n.generators_mut()); sort(n.ibrs_mut()); sort(n.loads_mut()); sort(n.shunts_mut()); sort(n.grounding_banks_mut()); sort(s.relay_groups);
    sort(n.buses_mut());
    sort(s.cases.studies); sort(s.cases.contingencies); sort(s.cases.fault); sort(s.cases.power_flow);
    study::Cases cases = s.cases;
    cases.pairs.clear(); // their numbers mean nothing
    cases.pair_cases.clear();
    cases.coverage.clear();
    return JsonModelIO::to_json_string(n, s.relay_groups, cases);
}

// ---------------------------------------------------------------------------------------------------------------------------

void test_identities() {
    const Study start = sample();
    const auto all = identities(start);
    VAIL_CHECK(std::set<std::string>(all.begin(), all.end()).size() == all.size());
    VAIL_CHECK(std::none_of(all.begin(), all.end(), [](const auto& t) { return t.empty(); }));
    VAIL_CHECK(start.network.lines()[0].uid.text == "line-1" && from_number(start.network.lines()[0].uid));

    const Identity made = new_identity();
    VAIL_CHECK(made.text.size() == 20 && !from_number(made) && made != new_identity());
    std::set<std::string> many;
    for (int i = 0; i < 1000; ++i) many.insert(new_identity().text);
    VAIL_CHECK(many.size() == 1000);

    // A file keeps them, and one without always gets the same.
    VAIL_CHECK(identities(JsonModelIO::from_json_string(JsonModelIO::to_json_string(start))) == all);
    Study bare = start;
    edit::clear_identities(bare);
    VAIL_CHECK(JsonModelIO::to_json_string(bare).find("uid") == std::string::npos);
    VAIL_CHECK(identities(JsonModelIO::from_json_string(JsonModelIO::to_json_string(bare))) == all);

    // A line that was copied in a text editor gets one of its own.
    Study copied = start;
    copied.network.lines_mut().push_back(copied.network.lines()[0]);
    copied.network.lines_mut().back().id = 77;
    const auto read = JsonModelIO::from_json_string(JsonModelIO::to_json_string(copied));
    VAIL_CHECK(read.network.lines()[0].uid.text == "line-1" && read.network.lines().back().uid.text == "line-1-2");

    // While editing, the original keeps its identity, wherever the copy is in the list.
    Study edited = start;
    auto& lines = edited.network.lines_mut();
    auto copy = lines[0];
    copy.id = 99;
    lines.insert(lines.begin(), copy);
    edited.relay_groups[0].oc_elements.emplace_back();
    edit::settle_identities(edited, &start);
    VAIL_CHECK(lines[1].uid.text == "line-1" && lines[0].uid != lines[1].uid && !from_number(lines[0].uid));
    VAIL_CHECK(!edited.relay_groups[0].oc_elements.back().uid.empty());

    // A number that is used again belongs to something else.
    Study again = start;
    const int last = again.network.lines().back().id;
    edit::remove(again, {{Kind::Line, last}});
    TransmissionLine l = edit::blank_line();
    l.bus_from = 2;
    l.bus_to = 3;
    VAIL_CHECK(again.network.add_line(l) == last);
    edit::settle_identities(again, &start);
    const auto c = compare(start, again);
    VAIL_CHECK(changed(c, RecordKind::Line, What::Added) && changed(c, RecordKind::Line, What::Deleted) && !changed(c, RecordKind::Line));

    // Pasted copies are new.
    Study pasted = start;
    edit::paste(pasted, edit::extract(start, {{Kind::Bus, 2}, {Kind::Bus, 3}}), 100.0, 100.0);
    const auto after = identities(pasted);
    VAIL_CHECK(std::set<std::string>(after.begin(), after.end()).size() == after.size() && after.size() > all.size());
    const int twin = study::duplicate_contingency(pasted.cases, 1);
    VAIL_CHECK(twin != 0 && pasted.cases.contingencies[0].uid != pasted.cases.contingencies[1].uid);
}

void test_every_reference_follows() {
    // Give everything another number. If a reference were missing from the list, it would now differ or point at nothing.
    Study start = sample();
    start.relay_groups[0].pilot_scheme.remote_relay_group_id = 2;
    start.relay_groups[0].distance_zones[0].mutual_parallel_line_id = 2;
    start.relay_groups[0].oc_elements[0].polarizing_relay_group_id = 3;
    start.network.buses_mut()[0].substation_id = start.network.substations().empty() ? 0 : start.network.substations()[0].id;
    const study::PairKey key = study::pairs_of(start)[0].settings.key();
    auto& pair = study::settings_for(start.cases, key);
    pair.notes = "Kept";
    pair.ruled_out = {{{{Kind::Line, 2}}, "Never"}};
    study::PairCase own;
    own.id = 1;
    own.pair_id = pair.id;
    own.custom = true;
    own.name = "Own";
    own.bus_id = 3;
    own.outages = {{Kind::Line, 1}};
    start.cases.pair_cases.push_back(own);
    study::CoverageSettings reach;
    reach.relay_id = 1;
    reach.ruled_out = {{{{Kind::Line, 3}}, ""}};
    start.cases.coverage.push_back(reach);
    start.cases.contingencies[0].accepted = study::FlowNumbers{true, 1.0, 0.9, 3, 1.1, 1, 50.0, {Kind::Line, 2}};
    start.cases.contingencies[0].settings = {{{Kind::Generator, 1}, study::Setting::What::Mw, 5.0}};
    study::CaseStudy pairs;
    pairs.id = 2;
    pairs.terminals = {{{Kind::Line, 1}, End::Second}};
    start.cases.studies.push_back(pairs);
    edit::settle_identities(start);

    std::map<RecordKind, std::map<int, int>> numbers;
    Study moved = start;
    edit::for_each_identity(moved, [&numbers](RecordKind kind, int number, const std::string&, Identity&) { numbers[kind][number] = 1000 - number; });
    numbers[RecordKind::Pair][start.cases.pairs[0].id] = 500;
    edit::renumber(moved, numbers);
    VAIL_CHECK(moved.network.bus_index(999).has_value() && moved.network.lines()[0].bus_from > 900);
    (void)JsonModelIO::from_json_string(JsonModelIO::to_json_string(moved)); // checks the references itself
    const auto c = compare(start, moved);
    for (const auto& item : c.items) {
        VAIL_CHECK(item.what == What::Changed && item.fields.size() == 1 && item.fields[0].field == "number");
    }
    VAIL_CHECK(c.items.size() > 20);
    VAIL_CHECK(in_order(apply(start, c)) == in_order(moved));
}

void test_changes_in_words() {
    const Study start = sample();
    VAIL_CHECK(compare(start, start).empty());
    VAIL_CHECK(compare(start, JsonModelIO::from_json_string(JsonModelIO::to_json_string(start))).empty());

    Study now = start;
    now.network.lines_mut()[0].x1_pu *= 2.0;
    now.network.lines_mut()[0].graphic.placed = !start.network.lines()[0].graphic.placed;
    now.network.generators_mut()[0].xd_sub_pu = 0.1;
    now.relay_groups[0].oc_elements[0].curve = protection::TCCCurveType::DefiniteTime;
    now.relay_groups[0].oc_elements[0].id = "51X"; // another name is not another element
    now.cases.contingencies[0].outages = {{Kind::Line, 1}};
    const auto c = compare(start, now);
    VAIL_CHECK(c.items.size() == 4 && c.system.empty() && !c.other_base);
    const auto* line = changed(c, RecordKind::Line);
    VAIL_CHECK(line && line->fields.size() == 2 && line->topic() == Topic::Model && (line->after_place == Ref{Kind::Line, 1}));
    VAIL_CHECK(field(line, "x1_pu")->after_text.ends_with(" pu") && field(line, "graphic.placed")->topic == Topic::Drawing);
    // As the dialog shows it, on the base of the machine
    const auto& g = now.network.generators()[0];
    VAIL_CHECK(std::abs(std::stod(field(changed(c, RecordKind::Generator), "xd_sub_pu")->after_text) - 0.1 * g.mva_base / now.network.base_mva()) < 1e-4);
    const auto* element = changed(c, RecordKind::Overcurrent);
    VAIL_CHECK(element && element->within == start.relay_groups[0].name && element->name == "51X");
    VAIL_CHECK(field(element, "curve")->after_text == "definite time" && field(element, "id")->after_text == "51X");
    const auto* contingency = changed(c, RecordKind::Contingency);
    VAIL_CHECK(contingency && contingency->within == "Peak" && contingency->fields[0].before_text == start.network.transformers_2w()[0].name);

    // A difference in the last digits is shown with all of them.
    Study close = start;
    close.network.lines_mut()[0].x1_pu += 1e-12;
    const auto tiny = compare(start, close);
    VAIL_CHECK(tiny.items.size() == 1 && tiny.items[0].fields[0].before_text != tiny.items[0].fields[0].after_text);

    // Only where things are
    Study drawn = start;
    drawn.network.buses_mut()[0].pos_x += 20.0;
    VAIL_CHECK(compare(start, drawn).count(Topic::Drawing) == 1 && compare(start, drawn).count(Topic::Model) == 0);

    // What only a search adds
    Study searched = start;
    const auto key = study::pairs_of(start)[0].settings.key();
    study::settings_for(searched.cases, key).searched = "abc";
    VAIL_CHECK(compare(start, searched).items.size() == 1 && compare(start, searched).count(Topic::Results) == 1);
    study::settings_for(searched.cases, key).off = true;
    VAIL_CHECK(compare(start, searched).count(Topic::Model) == 1);
}

void test_another_base() {
    const Study start = sample();
    Study now = start;
    edit::rebase_mva(now.network, 37.0);
    auto c = compare(start, now);
    VAIL_CHECK(c.other_base && c.items.empty() && c.system.size() == 1 && c.system[0].after_text == "37 MVA");
    now.network.lines_mut()[1].r1_pu = 0.5;
    c = compare(start, now);
    VAIL_CHECK(c.items.size() == 1 && c.items[0].fields.size() == 1);
    VAIL_CHECK_NEAR(std::get<double>(c.items[0].fields[0].after->data), 0.5 * 100.0 / 37.0, 1e-12);
    const Study made = apply(start, c);
    VAIL_CHECK_NEAR(made.network.base_mva(), 37.0, 0.0);
    VAIL_CHECK_NEAR(made.network.lines()[1].r1_pu, 0.5, 1e-12);
}

void test_every_field_has_a_name() {
    Study s;
    NetworkModel& n = s.network;
    n.substations_mut().resize(1); n.buses_mut().resize(1); n.lines_mut().resize(1); n.mutuals_mut().resize(1); n.transformers_2w_mut().resize(1);
    n.transformers_3w_mut().resize(1); n.generators_mut().resize(1); n.ibrs_mut().resize(1); n.loads_mut().resize(1); n.shunts_mut().resize(1);
    n.grounding_banks_mut().resize(1);
    s.relay_groups.resize(1);
    auto& rg = s.relay_groups[0];
    rg.devices.resize(1); rg.oc_elements.resize(1); rg.distance_zones.resize(1); rg.diff_elements.resize(1);
    auto& cases = s.cases;
    cases.power_flow.resize(1); cases.fault.resize(1); cases.studies.resize(1); cases.contingencies.resize(1); cases.pairs.resize(1);
    cases.pair_cases.resize(1); cases.coverage.resize(1);
    cases.pairs[0].min_margin_sec = 0.3;
    cases.contingencies[0].accepted.emplace();
    cases.pair_cases[0].accepted.emplace();

    const auto doc = io::json::parse(JsonModelIO::to_json_string(s));
    int count = 0;
    const std::function<void(RecordKind, const io::json::Object&, const std::string&)> walk = [&](RecordKind kind, const io::json::Object& o, const std::string& path) {
        for (const auto& [key, value] : o) {
            if (key == "graphic" || key == "center" || key == "pilot_scheme") {
                walk(kind, *value.object(), path + key + ".");
                continue;
            }
            if (key == "devices" || key == "oc_elements" || key == "distance_zones" || key == "diff_elements") {
                const auto part = key == "devices" ? RecordKind::Device : key == "oc_elements" ? RecordKind::Overcurrent : key == "distance_zones" ? RecordKind::Zone : RecordKind::Differential;
                walk(part, *(*value.array())[0].object(), "");
                VAIL_CHECK(field_text(kind, key + ".order"));
                continue;
            }
            if (key == "relay_id") continue; // its number
            ++count;
            if (!field_text(kind, path + key)) throw std::runtime_error("No name for " + path + key + " of a " + kind_text(kind) + " in src/project/field_names.cpp.");
        }
    };
    const std::pair<const char*, RecordKind> sections[] = {
        {"substations", RecordKind::Substation}, {"buses", RecordKind::Bus}, {"lines", RecordKind::Line}, {"mutuals", RecordKind::Mutual},
        {"transformers_2w", RecordKind::Transformer2W}, {"transformers_3w", RecordKind::Transformer3W}, {"generators", RecordKind::Generator},
        {"ibrs", RecordKind::Inverter}, {"loads", RecordKind::Load}, {"shunts", RecordKind::Shunt}, {"grounding_banks", RecordKind::GroundingBank},
        {"relay_groups", RecordKind::RelayGroup}, {"studies", RecordKind::Study}, {"contingencies", RecordKind::Contingency},
        {"power_flow_cases", RecordKind::PowerFlowCase}, {"fault_cases", RecordKind::FaultCase}, {"pairs", RecordKind::Pair},
        {"pair_cases", RecordKind::PairCase}, {"coverage", RecordKind::Coverage}};
    std::size_t lists = 0;
    for (const auto& [key, value] : *doc.object()) {
        if (value.array()) ++lists;
    }
    VAIL_CHECK(lists == std::size(sections)); // a new list in the file has to be compared too
    for (const auto& [name, kind] : sections) walk(kind, *(*io::json::find(*doc.object(), name)->array())[0].object(), "");
    for (const auto& [key, value] : *io::json::find(*doc.object(), "coordination")->object()) VAIL_CHECK(system_field_text("coordination." + key));
    VAIL_CHECK(count > 300);
}

void test_applying_gives_the_other_one() {
    std::mt19937 random(7);
    std::size_t seen = 0;
    for (int round = 0; round < 300; ++round) {
        const Study common = sample();
        Study a = common, b = common;
        // Both can have moved away from what they had in common.
        for (int i = 0; i < round % 4; ++i) change_something(a, random);
        for (int i = 0; i < 1 + round % 7; ++i) change_something(b, random);
        const auto c = compare(a, b);
        seen += c.items.size();
        const Study made = apply(a, c);
        VAIL_CHECK(in_order(made) == in_order(b));
        VAIL_CHECK(compare(made, b).empty());
        // The other way round, what was added is deleted.
        const auto back = compare(b, a);
        const auto added = [](const Comparison& x, What what) { return std::count_if(x.items.begin(), x.items.end(), [what](const auto& i) { return i.what == what; }); };
        VAIL_CHECK(added(c, What::Added) == added(back, What::Deleted) && added(c, What::Deleted) == added(back, What::Added));
        VAIL_CHECK(in_order(apply(b, back)) == in_order(a));
    }
    VAIL_CHECK(seen > 1000);
}

} // namespace

edit::Study sample() {
    Study s{benchmarks::create_aspen_benchmark_6bus(), benchmarks::create_aspen_benchmark_relays(), {}, {}};
    study::CaseStudy flows;
    flows.id = 1;
    flows.name = "Peak";
    flows.type = study::StudyType::PowerFlow;
    s.cases.studies.push_back(flows);
    study::Contingency c;
    c.id = 1;
    c.study_id = 1;
    c.name = "T1 out";
    c.outages = {{Kind::Transformer2W, 1}};
    s.cases.contingencies.push_back(c);
    edit::derive_identities(s);
    return s;
}

void change_something(edit::Study& s, std::mt19937& random) {
    const auto pick = [&random](std::size_t n) { return static_cast<std::size_t>(random() % n); };
    const Real factor = 0.5 + static_cast<Real>(random() % 1000) / 1000.0;
    NetworkModel& n = s.network;
    switch (pick(16)) {
        case 0: if (!n.lines().empty()) n.lines_mut()[pick(n.lines().size())].x1_pu *= factor; break;
        case 1: if (n.lines().size() > 2) edit::remove(s, {{Kind::Line, n.lines()[pick(n.lines().size())].id}}); break;
        case 2: if (n.buses().size() > 4) edit::remove(s, {{Kind::Bus, n.buses()[pick(n.buses().size())].id}}); break;
        case 3: edit::renumber_bus(s, n.buses()[pick(n.buses().size())].id, 100 + static_cast<int>(pick(400))); break;
        case 4: edit::paste(s, edit::extract(s, {{Kind::Bus, n.buses()[0].id}, {Kind::Bus, n.buses().back().id}}), 40.0, 40.0); break;
        case 5: n.buses_mut()[pick(n.buses().size())].pos_x += 10.0; break;
        case 6: if (!n.lines().empty()) (void)edit::add_relay(n, s.relay_groups, {Kind::Line, n.lines()[pick(n.lines().size())].id}, End::Second); break;
        case 7: if (!s.relay_groups.empty()) {
            auto& rg = s.relay_groups[pick(s.relay_groups.size())];
            rg.devices.push_back({edit::free_device_name(rg), "Primary", "", "", "", "", "", "", true, {}});
            std::reverse(rg.devices.begin(), rg.devices.end());
        } break;
        case 8: if (!s.relay_groups.empty()) {
            auto& zones = s.relay_groups[pick(s.relay_groups.size())].distance_zones;
            if (!zones.empty()) zones.erase(zones.begin() + static_cast<std::ptrdiff_t>(pick(zones.size())));
        } break;
        case 9: if (!s.relay_groups.empty()) {
            auto e = edit::blank_overcurrent(n, s.relay_groups[0]);
            e.id = edit::free_element_name(s.relay_groups[0], e.id);
            s.relay_groups[0].oc_elements.push_back(e);
        } break;
        case 10: if (!s.cases.contingencies.empty()) (void)study::duplicate_contingency(s.cases, s.cases.contingencies[0].id); break;
        case 11: if (!n.lines().empty()) n.lines_mut()[0].graphic.bends.push_back({factor, 3.0}); break;
        case 12: if (!s.relay_groups.empty()) edit::remove_relay(s.relay_groups, s.relay_groups[pick(s.relay_groups.size())].id); break;
        case 13: s.cases.coordination.min_margin_sec = factor; break;
        case 14: if (!s.relay_groups.empty()) s.relay_groups.back().pilot_scheme.remote_relay_group_id = s.relay_groups[0].id; break;
        case 15: if (!s.cases.contingencies.empty() && !n.lines().empty()) s.cases.contingencies.back().outages = {{Kind::Line, n.lines()[0].id}}; break;
        default: break;
    }
    edit::settle_identities(s);
    study::forget_missing_relays(s);
}

void run_compare_tests() {
    test_identities();
    test_every_reference_follows();
    test_changes_in_words();
    test_another_base();
    test_every_field_has_a_name();
    test_applying_gives_the_other_one();
}

} // namespace vail::tests
