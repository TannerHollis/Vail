#include "test_harness.hpp"

#include <vail/core/benchmarks.hpp>
#include <vail/edit/records.hpp>
#include <vail/edit/relay_edit.hpp>
#include <vail/study/results.hpp>

#include <algorithm>
#include <set>
#include <stdexcept>

namespace vail::tests {

namespace {

using namespace study;
using protection::RelayGroup;
using shortcircuit::FaultType;

edit::Study sample() { return {benchmarks::create_aspen_benchmark_6bus(), benchmarks::create_aspen_benchmark_relays(), {}}; }

protection::OvercurrentElement timed(const std::string& id, Real pickup, Real seconds) {
    protection::OvercurrentElement e;
    e.id = id;
    e.quantity = protection::OCQuantity::PhaseMaxABC;
    e.curve = protection::TCCCurveType::DefiniteTime;
    e.pickup_sec_amps = pickup;
    e.time_dial = seconds;
    e.min_definite_time_sec = seconds;
    return e;
}

RelayGroup relay_on(int id, Ref branch, bool at_from, protection::OvercurrentElement element) {
    RelayGroup rg;
    rg.id = id;
    rg.name = "R" + std::to_string(id);
    rg.branch = branch;
    rg.end = at_from ? End::First : End::Second;
    element.transformers = {1200.0, 5.0, 138.0, 115.0};
    rg.oc_elements = {std::move(element)};
    return rg;
}

bool has(const std::vector<PairKey>& all, PairKey key) { return std::find(all.begin(), all.end(), key) != all.end(); }
Pair get(const edit::Study& s, PairKey key) { return pair_of(s, key).value(); }

const ElementPair kWhole = protection::kWholeRelay;
/// How the pair does, and what a search says with nothing out.
struct Seen : PairOutcome {
    PairSearch search;
};
Seen look(const edit::Study& study, const Pair& pair) {
    Seen out{evaluate_pairs(study, {pair}).front(), {}};
    auto s = study;
    s.cases.coordination.far_end_open = s.cases.coordination.two_out = false;
    s.cases.coordination.buses_out = 0;
    Pair alone = pair;
    for (const Ref& r : outages_near(s, pair.key(), 0)) alone.settings.ruled_out.push_back({{r}, ""});
    out.search = find_worst(s, {alone}).front();
    return out;
}
Seen only(const edit::Study& s) { return look(s, pairs_of(s).front()); }

/// The result of a check with nothing out, by type of fault: 0 is 3LG and 3 is 1LG.
std::optional<Tried> base(const Seen& o, const ElementPair& check, std::size_t type = 0) {
    const auto* c = o.search.of(check);
    if (!c) return std::nullopt;
    for (const auto& t : c->tried[type]) {
        if (t.outages.empty()) return t;
    }
    return std::nullopt;
}
PairResult result(const Seen& o, const ElementPair& check, std::size_t type = 0) {
    const auto t = base(o, check, type);
    if (!t) throw std::runtime_error("no result for " + check.primary + "/" + check.backup);
    return t->result;
}

/// Directional, and for ground faults only if it is for ground.
protection::DistanceZone zone(int number, bool ground, Real ohms, Real seconds) {
    protection::DistanceZone z;
    z.id = "Z" + std::to_string(number) + (ground ? "G" : "P");
    z.zone_number = number;
    z.loop_type = ground ? protection::DistanceLoopType::Ground21G : protection::DistanceLoopType::Phase21P;
    z.reach_ohms = ohms;
    z.line_angle_deg = 90.0; // as the lines of feeder(), which have no resistance
    z.delay_sec = seconds;
    z.transformers = {1200.0, 5.0, 138.0, 115.0};
    return z;
}

/// Radial: source - line 1 - bus 2 - line 2 - bus 3, with relays at the start of each line and a second source line to bus 2.
edit::Study feeder() {
    edit::Study s{NetworkModel(100.0, 60.0), {}, {}};
    for (int id = 1; id <= 4; ++id) {
        Bus b{};
        b.id = id;
        b.base_kv = 138.0;
        b.type = id == 1 ? BusType::Slack : BusType::PQ;
        s.network.add_bus(b);
    }
    for (const int bus : {1, 4}) {
        Generator g = edit::blank_generator();
        g.id = bus == 1 ? 1 : 2;
        g.name = "G" + std::to_string(g.id);
        g.bus_id = bus;
        g.xd_sub_pu = g.x2_pu = g.x0_pu = 0.1;
        s.network.add_generator(g);
    }
    const int ends[3][2] = {{1, 2}, {2, 3}, {4, 2}};
    for (int id = 1; id <= 3; ++id) {
        TransmissionLine l = edit::blank_line();
        l.id = id;
        l.name = "L" + std::to_string(id);
        l.bus_from = ends[id - 1][0];
        l.bus_to = ends[id - 1][1];
        l.x1_pu = l.x2_pu = l.x0_pu = 0.1;
        s.network.add_line(l);
    }
    s.relay_groups = {relay_on(1, {Kind::Line, 1}, true, timed("51", 5.0, 0.5)), relay_on(2, {Kind::Line, 2}, true, timed("51", 5.0, 0.1))};
    return s;
}

void finding() {
    auto s = sample();
    const auto found = protection::find_pairs(s.network, s.relay_groups);
    // Each end of one line backs up the far end of the other.
    VAIL_CHECK(std::count_if(found.begin(), found.end(), [](const auto& k) { return k.kind == PairKind::Time; }) == 4);
    VAIL_CHECK(has(found, {1, 4, PairKind::Time}) && has(found, {4, 1, PairKind::Time}));
    VAIL_CHECK(!has(found, {1, 2, PairKind::Time})); // two ends of one line

    // A transformer without a relay is looked through, and one with a relay is not.
    auto t = s;
    t.relay_groups = {s.relay_groups[0]}; // at bus 2; the transformer from bus 1 ends there
    const auto& x = t.network.transformers_2w()[0];
    const bool secondary = x.bus_secondary == 2;
    VAIL_CHECK(secondary || x.bus_primary == 2);
    t.relay_groups.push_back(relay_on(9, {Kind::Transformer2W, x.id}, secondary, timed("51", 5.0, 1.0))); // on the far side
    auto keys = protection::find_pairs(t.network, t.relay_groups);
    VAIL_CHECK(keys.size() == 1 && has(keys, {1, 9, PairKind::Time}));
    Bus far{};
    far.id = 50;
    far.base_kv = 13.8;
    t.network.add_bus(far);
    TransmissionLine behind = edit::blank_line();
    behind.id = 50;
    behind.bus_from = 50;
    behind.bus_to = secondary ? x.bus_primary : x.bus_secondary;
    behind.x1_pu = behind.x2_pu = behind.x0_pu = 0.1;
    t.network.add_line(behind);
    t.relay_groups.push_back(relay_on(10, {Kind::Line, 50}, true, timed("51", 5.0, 1.0)));
    keys = protection::find_pairs(t.network, t.relay_groups);
    VAIL_CHECK(has(keys, {1, 9, PairKind::Time}) && has(keys, {9, 10, PairKind::Time}) && !has(keys, {1, 10, PairKind::Time}));
    t.relay_groups[1].in_service = false;
    keys = protection::find_pairs(t.network, t.relay_groups);
    VAIL_CHECK(keys.size() == 1 && has(keys, {1, 10, PairKind::Time}));

    // Blocking is only checked for pairs that the user adds.
    VAIL_CHECK(std::none_of(found.begin(), found.end(), [](const auto& k) { return k.kind == PairKind::Blocking; }));
}

void decisions() {
    auto s = sample();
    const PairKey key{1, 4, PairKind::Time};
    const auto before = matrix_of(s, get(s, key).settings);
    VAIL_CHECK(before.front() == kWhole && before.back() == protection::kBackupSees);
    const auto on = [](const auto& all, const char* p, const char* b) { return std::find(all.begin(), all.end(), ElementPair{p, b}) != all.end(); };
    for (const char* g : {"P", "G"}) {
        const std::string z1 = std::string("Z1") + g, z2 = std::string("Z2") + g;
        VAIL_CHECK(on(before, z1.c_str(), z2.c_str()) && on(before, z2.c_str(), z2.c_str()) && !on(before, z1.c_str(), z1.c_str()) && !on(before, z2.c_str(), z1.c_str()));
    }
    VAIL_CHECK(on(before, "67P", "67P") && on(before, "67N", "67N"));
    // Phase against ground, and distance against overcurrent, are for the user to add.
    VAIL_CHECK(!on(before, "67P", "67N") && !on(before, "Z1P", "Z2G") && !on(before, "Z2G", "67N") && !on(before, "67N", "Z2G") && before.size() == 8);
    VAIL_CHECK(check_name(s, key, {"Z1P", "Z2P"}) == "Zone 1 / Zone 2, phase" && check_name(s, key, {"67N", "67N"}) == "Ground overcurrent");
    VAIL_CHECK(check_name(s, key, {"Z2G", "67N"}) == "Own check, Z2G / 67N" && check_name(s, key, {"*", "67N"}) == "Own check, any element / 67N");
    const auto phase = faults_of(s, key, {"Z1P", "Z2P"}), ground = faults_of(s, key, {"67N", "67N"}), mixed = faults_of(s, key, {"Z2G", "67P"});
    VAIL_CHECK(phase[0] && phase[1] && phase[2] && !phase[3]);
    VAIL_CHECK(!ground[0] && !ground[1] && ground[2] && ground[3]);
    VAIL_CHECK(mixed[0] && mixed[1] && mixed[2] && mixed[3]);

    // Only the change is stored, so an element added later is checked like any other.
    auto ticked = before;
    const auto gone = ticked.front(); // the whole relay
    ticked.erase(ticked.begin());
    set_matrix(s, settings_for(s.cases, key), ticked);
    VAIL_CHECK(s.cases.pairs.size() == 1 && s.cases.pairs[0].matrix.size() == 1 && !s.cases.pairs[0].matrix[0].on);
    VAIL_CHECK(matrix_of(s, s.cases.pairs[0]) == ticked);
    s.relay_groups[0].oc_elements.push_back(timed("51_new", 5.0, 1.0));
    const auto after = matrix_of(s, s.cases.pairs[0]);
    VAIL_CHECK(on(after, "51_new", "67P"));
    VAIL_CHECK(std::find(after.begin(), after.end(), gone) == after.end());

    set_matrix(s, s.cases.pairs[0], matrix_of(s, PairSettings{.primary_id = 1, .backup_id = 4}));
    tidy_pairs(s.cases);
    VAIL_CHECK(s.cases.pairs.empty()); // back to what it would be anyway

    // Off, and by hand.
    const auto count = pairs_of(s).size();
    settings_for(s.cases, key).off = true;
    VAIL_CHECK(pairs_of(s).size() == count && !get(s, key).on());
    auto& mine = settings_for(s.cases, {1, 2, PairKind::Time});
    mine.added = true;
    VAIL_CHECK(pairs_of(s).size() == count + 1 && !get(s, {1, 2, PairKind::Time}).found);
    VAIL_CHECK(pair_problem(s, {1, 1, PairKind::Time}) && pair_problem(s, {1, 99, PairKind::Time}) && !pair_problem(s, key));
    VAIL_CHECK(pair_problem(s, {1, 4, PairKind::Blocking}) && !pair_problem(s, {1, 2, PairKind::Blocking}));

    // Deleting a relay takes its decisions along.
    std::erase_if(s.relay_groups, [](const auto& rg) { return rg.id == 2; });
    forget_missing_relays(s);
    VAIL_CHECK(s.cases.pairs.size() == 1 && s.cases.pairs[0].key() == key);
}

void judging() {
    auto s = feeder();
    const PairKey key{2, 1, PairKind::Time};
    const ElementPair curves{"51", "51"};
    VAIL_CHECK(protection::find_pairs(s.network, s.relay_groups) == std::vector<PairKey>{key});
    auto r = only(s);
    VAIL_CHECK(r.problem.empty() && r.search.checks.size() == 3);
    for (const auto& check : {kWhole, curves}) {
        VAIL_CHECK(result(r, check).verdict == PairVerdict::Good);
        VAIL_CHECK_NEAR(*result(r, check).margin, 0.4, 1e-9);
    }
    VAIL_CHECK(base(r, kWhole, 3) && !base(r, curves, 3)); // a phase element is not for faults of one phase to ground
    s.cases.coordination.min_margin_sec = 0.45;
    VAIL_CHECK(result(only(s), kWhole).verdict == PairVerdict::Short);
    settings_for(s.cases, key).min_margin_sec = 0.35; // its own comes first
    VAIL_CHECK(result(only(s), kWhole).verdict == PairVerdict::Good);

    // Each check is about its own two elements. The whole relay goes by the first of them.
    s.relay_groups[1].oc_elements.push_back(timed("51B", 5.0, 0.3));
    r = only(s);
    VAIL_CHECK(r.search.checks.size() == 4);
    VAIL_CHECK_NEAR(*result(r, kWhole).margin, 0.4, 1e-9);
    VAIL_CHECK_NEAR(*result(r, {"51B", "51"}).margin, 0.2, 1e-9);
    set_matrix(s, s.cases.pairs[0], {{"51B", "*"}});
    r = only(s);
    VAIL_CHECK(r.search.checks.size() == 1 && result(r, {"51B", "*"}).primary_element == "51B" && result(r, {"51B", "*"}).backup_element == "51");
    set_matrix(s, s.cases.pairs[0], {});
    VAIL_CHECK(!only(s).problem.empty());
    s.cases.pairs[0].matrix.clear();

    auto deaf = s;
    for (auto& e : deaf.relay_groups[1].oc_elements) e.pickup_sec_amps = 500.0;
    VAIL_CHECK(result(only(deaf), kWhole).verdict == PairVerdict::PrimarySilent && result(only(deaf), curves).verdict == PairVerdict::PrimarySilent);
    // The infeed at bus 2 leaves the backup 1046 A at the far end, and it picks up at 1200 A.
    VAIL_CHECK(result(only(deaf), protection::kBackupSees).verdict == PairVerdict::Unseen);
    auto sharp = deaf;
    sharp.relay_groups[0].oc_elements[0].pickup_sec_amps = 2.0;
    VAIL_CHECK(result(only(sharp), protection::kBackupSees).verdict == PairVerdict::Good);
    VAIL_CHECK_NEAR(*result(only(sharp), protection::kBackupSees).margin, 1046.0 / 480.0, 0.02);
    for (auto& e : deaf.relay_groups[0].oc_elements) e.pickup_sec_amps = 500.0;
    VAIL_CHECK(result(only(deaf), kWhole).verdict == PairVerdict::BothSilent && result(only(deaf), curves).verdict == PairVerdict::NotInvolved);
    VAIL_CHECK(result(only(deaf), protection::kBackupSees).verdict == PairVerdict::Unseen);
    auto no_ct = s;
    no_ct.relay_groups[0].oc_elements[0].transformers.ct_primary_amps = 0.0; // sees nothing, rather than an infinite current
    VAIL_CHECK(result(only(no_ct), kWhole).verdict == PairVerdict::BackupSilent);

    // Ground faults need zero-sequence data. Without it they are left out, rather than wrong.
    auto half = s;
    for (auto& l : half.network.lines_mut()) l.x0_pu = l.r0_pu = 0.0;
    r = only(half);
    VAIL_CHECK(base(r, kWhole, 0) && !base(r, kWhole, 3));

    // Every check of the sample gives what solving its fault with all relays does.
    auto all = sample();
    for (const auto& o : find_worst(all, pairs_of(all))) {
        for (const auto& check : o.checks) {
            for (const auto& type : check.tried) {
                for (const auto& n : type) {
                    if (!n.outages.empty()) continue;
                    const auto fault = shortcircuit::ShortCircuitSolver::simulate_fault(all.network, spec_of(n.fault));
                    const auto seen = protection::ProtectionEngine::evaluate_relays(all.network, all.relay_groups, fault);
                    VAIL_CHECK(protection::judge(o.key, {check.check}, 0.3, all.network, all.relay_groups, fault, seen).front() == n.result);
                }
            }
        }
    }
}

/// Line 2 is 19 ohms long, and line 1 in front of it as well.
void zones() {
    auto s = feeder();
    std::erase_if(s.network.lines_mut(), [](const auto& l) { return l.id == 3; }); // no infeed at bus 2
    const Real line = 0.1 * 138.0 * 138.0 / 100.0;
    for (auto& rg : s.relay_groups) rg.oc_elements.clear();
    auto& backup = s.relay_groups[0].distance_zones;
    s.relay_groups[1].distance_zones = {zone(1, false, 0.8 * line, 0.0), zone(2, false, 1.5 * line, 0.3)};
    const ElementPair one_two{"Z1P", "Z2P"}, two_two{"Z2P", "Z2P"};

    // The backup's zone 2 ends halfway down the line, well within zone 1.
    backup = {zone(2, false, 1.5 * line, 0.3)};
    auto o = only(s);
    VAIL_CHECK_NEAR(*base(o, one_two)->primary_reach, 80.0, 1.0);
    VAIL_CHECK_NEAR(*base(o, one_two)->backup_reach, 50.0, 1.0);
    VAIL_CHECK(result(o, one_two).verdict == PairVerdict::Good);
    VAIL_CHECK_NEAR(*result(o, one_two).margin, 0.3, 1e-9);
    VAIL_CHECK(result(o, two_two).verdict == PairVerdict::BackupSilent); // zone 1 trips first wherever the backup sees
    VAIL_CHECK(result(o, protection::kBackupSees).verdict == PairVerdict::Unseen);

    // Now it reaches 84 percent: both zones 2 time out together between 80 and 84, where no round number is.
    backup = {zone(2, false, 1.84 * line, 0.3)};
    o = only(s);
    VAIL_CHECK(result(o, one_two).verdict == PairVerdict::Overreach && result(o, one_two).primary_element == "Z2P");
    VAIL_CHECK(base(o, one_two)->fault.percent > 79.5 && base(o, one_two)->fault.percent < 84.5);
    VAIL_CHECK(result(o, two_two).verdict == PairVerdict::Short);
    VAIL_CHECK_NEAR(*result(o, two_two).margin, 0.0, 1e-9);
    VAIL_CHECK(result(o, kWhole).verdict == PairVerdict::Short);

    // A slower zone 2 makes that right again, and so nothing is wrong with how far it reaches.
    backup = {zone(2, false, 1.84 * line, 0.6)};
    o = only(s);
    for (const auto& check : {kWhole, one_two, two_two}) VAIL_CHECK(result(o, check).verdict == PairVerdict::Good);

    // An infeed at bus 2 shortens what the backup sees. Taking it out is the worst case, and it has to be found.
    backup = {zone(2, false, 1.84 * line, 0.3)};
    TransmissionLine in = edit::blank_line();
    in.id = 3;
    in.name = "L3";
    in.bus_from = 4;
    in.bus_to = 2;
    in.x1_pu = in.x2_pu = in.x0_pu = 0.1;
    s.network.add_line(in);
    const PairKey key{2, 1, PairKind::Time};
    o = only(s);
    VAIL_CHECK(result(o, one_two).verdict == PairVerdict::Good);
    VAIL_CHECK_NEAR(*base(o, kWhole)->share, 0.5, 0.01);
    const auto search = find_worst(s, {get(s, key)}).front();
    store_worst(s, search);
    const auto* worst = worst_of(s.cases, key, one_two, FaultType::LLLG);
    VAIL_CHECK(worst && worst->outages.size() == 1 && (worst->outages[0] == Ref(Kind::Line, 3) || worst->outages[0] == Ref(Kind::Generator, 2)));
    o = only(s);
    const auto found = std::find_if(o.cases.begin(), o.cases.end(), [&](const auto& c) { return c.case_id == worst->id; });
    VAIL_CHECK(found->result->verdict == PairVerdict::Overreach);
    VAIL_CHECK_NEAR(*found->share, 1.0, 0.01);

    // Where the backup sees nothing at all, the worst case is the opposite one: the infeed stays.
    const auto& blind = search.of(protection::kBackupSees)->tried[0];
    VAIL_CHECK(blind.front().result.verdict == PairVerdict::Unseen);

    // The user's own worst case stays through searches, until it is released.
    Case mine;
    mine.outages = {{Kind::Generator, 1}};
    mine.name = "Summer";
    FaultSetup at = *worst;
    at.percent = 33.0;
    at.type = FaultType::LG_A; // not what this case is for
    const int id = choose_worst(s, key, one_two, FaultType::LLLG, mine, at);
    store_worst(s, find_worst(s, {get(s, key)}).front());
    worst = worst_of(s.cases, key, one_two, FaultType::LLLG);
    VAIL_CHECK(worst->id == id && worst->fixed && worst->name == "Summer" && worst->percent == 33.0 && worst->type == FaultType::LLLG);
    rule_out(s.cases, key, mine.outages, "");
    VAIL_CHECK(worst_of(s.cases, key, one_two, FaultType::LLLG));
    release_worst(s.cases, id);
    VAIL_CHECK(!worst_of(s.cases, key, one_two, FaultType::LLLG) && only(s).search_again);
    store_worst(s, find_worst(s, {get(s, key)}).front());
    worst = worst_of(s.cases, key, one_two, FaultType::LLLG);
    VAIL_CHECK(worst && !worst->fixed && worst->percent != 33.0);

    // A check that is not ticked any more loses its worst cases with the next search, but not the user's own cases.
    PairCase own = *worst;
    own.id = 900;
    own.custom = true;
    s.cases.pair_cases.push_back(own);
    set_matrix(s, settings_for(s.cases, key), {kWhole});
    o = only(s);
    VAIL_CHECK(o.search.checks.size() == 1);
    VAIL_CHECK(std::any_of(o.cases.begin(), o.cases.end(), [](const auto& c) { return c.case_id == 900 && c.result; }));
    store_worst(s, find_worst(s, {get(s, key)}).front());
    for (const auto& c : s.cases.pair_cases) VAIL_CHECK(c.custom || c.check == kWhole);
}

/// Distance and overcurrent in one relay, a check that the user adds, and what else a search tries.
void other_conditions() {
    auto s = feeder();
    const Real line = 0.1 * 138.0 * 138.0 / 100.0;
    const PairKey key{2, 1, PairKind::Time};
    s.relay_groups[1].distance_zones = {zone(1, false, 0.8 * line, 0.0)};
    s.relay_groups[0].oc_elements[0].pickup_sec_amps = 2.0; // sees the far end as well
    // Overcurrents are judged by themselves, also where zone 1 trips first.
    const ElementPair curves{"51", "51"}, own{"Z1P", "51"};
    auto o = only(s);
    VAIL_CHECK_NEAR(*result(o, curves).margin, 0.4, 1e-9);
    VAIL_CHECK(result(o, curves).primary_element == "51" && result(o, kWhole).primary_element == "51"); // the far end is the closest
    auto ticked = matrix_of(s, get(s, key).settings);
    VAIL_CHECK(std::find(ticked.begin(), ticked.end(), own) == ticked.end());
    ticked.push_back(own);
    set_matrix(s, settings_for(s.cases, key), ticked);
    o = only(s);
    VAIL_CHECK_NEAR(*result(o, own).margin, 0.5, 1e-9); // where zone 1 does not reach, it says nothing
    s.cases.pairs.clear();

    // The far breaker open, and resistance in faults to ground.
    const auto places = [&] {
        bool open = false, resistance = false;
        const auto search = find_worst(s, {get(s, key)}).front();
        for (const auto& check : search.checks) {
            for (std::size_t type = 0; type < kPairFaults.size(); ++type) {
                for (const auto& t : check.tried[type]) {
                    open |= t.fault.where == shortcircuit::FaultLocationKind::LineEndTo;
                    if (t.fault.r_ohm > 0.0) {
                        resistance = true;
                        VAIL_CHECK(to_ground(t.fault.type));
                    }
                }
            }
        }
        return std::pair(open, resistance);
    };
    s.cases.coordination.far_end_open = false;
    VAIL_CHECK(places() == std::pair(false, false));
    s.cases.coordination.ground_r_ohm = 20.0;
    VAIL_CHECK(places() == std::pair(false, true));
    s.cases.coordination.ground_r_ohm = 0.0;
    s.cases.coordination.far_end_open = true;
    TransmissionLine back = edit::blank_line(); // feeds the fault from the far end as well, until that breaker opens
    back.id = 5;
    back.name = "L5";
    back.bus_from = 3;
    back.bus_to = 4;
    back.x1_pu = back.x2_pu = back.x0_pu = 0.05;
    s.network.add_line(back);
    VAIL_CHECK(places().first);
}

/// Faults that start from a power flow with each outage, and outages that have none.
void searches_from_the_power_flow() {
    edit::Study s{benchmarks::create_aspen_benchmark_6bus(), benchmarks::create_aspen_benchmark_relays(), {}};
    s.cases.coordination.fault_types = {true, false, false, false};
    s.cases.coordination.buses_out = 2;
    const auto pair = pairs_of(s).front();
    const auto flat = find_worst(s, {pair}).front();
    VAIL_CHECK(flat.problem.empty() && flat.unsolved.empty());
    store_worst(s, flat);
    VAIL_CHECK(!evaluate_pairs(s, {pair}).front().search_again);

    s.cases.coordination.from_power_flow = true;
    VAIL_CHECK(evaluate_pairs(s, {get(s, pair.key())}).front().search_again); // the stored ones are for another start
    const auto flow = find_worst(s, {get(s, pair.key())}).front();
    const std::vector<Ref> swing{{Kind::Transformer2W, 1}}; // the only way to the swing bus
    VAIL_CHECK(std::find(flow.unsolved.begin(), flow.unsolved.end(), swing) != flow.unsolved.end());
    const auto& tried = flow.checks.front().tried[0];
    VAIL_CHECK(tried.size() + flow.unsolved.size() == flat.checks.front().tried[0].size());
    for (const auto& t : tried) {
        VAIL_CHECK(t.fault.from_power_flow && t.outages != swing);
        Case conditions;
        conditions.outages = t.outages;
        FaultCase alone; // solved by itself it comes out the same
        static_cast<Case&>(alone) = conditions;
        static_cast<FaultSetup&>(alone) = t.fault;
        VAIL_CHECK(run(s.network, alone).result);
    }
    store_worst(s, flow);
    auto now = evaluate_pairs(s, {get(s, pair.key())}).front();
    VAIL_CHECK(!now.search_again && now.unsolved == static_cast<int>(flow.unsolved.size()));
    for (const auto& c : now.cases) VAIL_CHECK(c.result.has_value());
    for (const auto& o : flow.unsolved) rule_out(s.cases, pair.key(), o, "");
    store_worst(s, flow);
    VAIL_CHECK(evaluate_pairs(s, {get(s, pair.key())}).front().unsolved == 0);

    const int relay = pair.settings.primary_id;
    const auto reach = find_coverage(s, {relay}).front();
    VAIL_CHECK(reach.problem.empty() && !reach.rows.empty() && reach.rows.front().tried.front().fault.from_power_flow);
    store_coverage(s, reach);
    const auto seen = evaluate_coverage(s, {relay}).front();
    VAIL_CHECK(seen.searched && !seen.search_again && seen.unsolved == static_cast<int>(reach.unsolved.size()));

    // Without a solution for the base model there is nothing to start from.
    s.network.transformers_2w_mut()[0].in_service = false;
    VAIL_CHECK(!find_worst(s, {get(s, pair.key())}).front().problem.empty() && !find_coverage(s, {relay}).front().problem.empty());
}

void blocking() {
    // Line 1 between buses 1 and 2. Its far relay looks back, towards lines 2 and 3.
    auto s = feeder();
    auto ahead = timed("67P", 2.0, 0.1), back = timed("67R", 1.0, 0.0);
    ahead.direction = protection::DirectionMode::Forward;
    back.direction = protection::DirectionMode::Reverse;
    s.relay_groups = {relay_on(1, {Kind::Line, 1}, true, ahead), relay_on(2, {Kind::Line, 1}, false, back)};
    const PairKey key{2, 1, PairKind::Blocking};
    const ElementPair check{"67R", "67P"};
    VAIL_CHECK(protection::find_pairs(s.network, s.relay_groups).empty());
    settings_for(s.cases, key).added = true;
    const auto now = [&] { return look(s, get(s, key)); };
    VAIL_CHECK((matrix_of(s, get(s, key).settings) == std::vector<ElementPair>{check}));
    VAIL_CHECK(result(now(), check).verdict == PairVerdict::Good);
    VAIL_CHECK_NEAR(*result(now(), check).margin, 2.0, 0.02); // the same current, half the pickup
    s.relay_groups[1].oc_elements[0].trips = false; // it only sends the signal
    VAIL_CHECK(result(now(), check).verdict == PairVerdict::Good);
    s.relay_groups[1].oc_elements[0].pickup_sec_amps = 4.0;
    const auto weak = result(now(), check).verdict;
    VAIL_CHECK(weak == PairVerdict::Short || weak == PairVerdict::PrimarySilent);
    s.relay_groups[1].oc_elements[0].pickup_sec_amps = 400.0;
    VAIL_CHECK(result(now(), check).verdict == PairVerdict::PrimarySilent);

    s.relay_groups[1].oc_elements[0].direction = protection::DirectionMode::Forward;
    VAIL_CHECK(!now().problem.empty()); // nothing looks in reverse
}

void searching() {
    auto s = sample();
    const PairKey key{1, 4, PairKind::Time};
    s.cases.coordination.buses_out = 2;
    const auto near = outages_near(s, key, 2);
    VAIL_CHECK(outages_near(s, key, 0).size() <= outages_near(s, key, 1).size() && !near.empty());
    for (const Ref& r : near) VAIL_CHECK(r != Ref(Kind::Line, 1) && r != Ref(Kind::Line, 2)); // the two relays' own lines

    Progress progress;
    const std::vector<Pair> one{get(s, key)};
    auto search = find_worst(s, one, &progress).front();
    VAIL_CHECK(progress.done == progress.total && progress.total == states_to_try(s, one));
    for (const auto& [check, by_type] : search.checks) {
        const auto tested = faults_of(s, key, check);
        for (std::size_t type = 0; type < kPairFaults.size(); ++type) {
            const auto& tried = by_type[type];
            VAIL_CHECK(tried.size() == (tested[type] ? near.size() + 1 : 0)); // and nothing out
            for (std::size_t i = 0; i < tried.size(); ++i) {
                if (i > 0) VAIL_CHECK(!protection::worse(tried[i].result, tried[i - 1].result));
                // The same as by hand.
                Case c;
                c.outages = tried[i].outages;
                const auto net = with_conditions(s.network, c);
                const auto fault = shortcircuit::ShortCircuitSolver::simulate_fault(net, spec_of(tried[i].fault));
                const auto seen = protection::ProtectionEngine::evaluate_relays(net, s.relay_groups, fault);
                VAIL_CHECK(protection::judge(key, {check}, 0.3, net, s.relay_groups, fault, seen).front() == tried[i].result);
            }
        }
    }

    store_worst(s, search);
    VAIL_CHECK(!s.cases.pair_cases.empty() && s.cases.pair_cases.size() <= kPairFaults.size() * search.checks.size());
    const auto outcome = [&s, &key] {
        for (const auto& o : evaluate(s).pairs) {
            if (o.key == key) return o;
        }
        throw std::runtime_error("no outcome");
    };
    auto o = outcome();
    VAIL_CHECK(!o.search_again && o.cases.size() == s.cases.pair_cases.size());
    for (const auto& c : o.cases) {
        VAIL_CHECK(c.result && c.changes.empty());
        const auto& stored = *std::find_if(s.cases.pair_cases.begin(), s.cases.pair_cases.end(), [&c](const auto& p) { return p.id == c.case_id; });
        for (std::size_t type = 0; type < kPairFaults.size(); ++type) {
            if (stored.type == kPairFaults[type]) VAIL_CHECK(*c.result == search.of(stored.check)->tried[type][0].result);
        }
    }

    // Ruling out moves the next worst up, for this pair only, and the same outage in another order counts too.
    const auto with_outage = std::find_if(s.cases.pair_cases.begin(), s.cases.pair_cases.end(), [](const auto& c) { return !c.outages.empty(); });
    VAIL_CHECK(with_outage != s.cases.pair_cases.end());
    const PairCase first = *with_outage;
    const std::size_t type = static_cast<std::size_t>(std::find(kPairFaults.begin(), kPairFaults.end(), first.type) - kPairFaults.begin());
    rule_out(s.cases, key, first.outages, "Never out in summer");
    VAIL_CHECK(outcome().search_again);
    store_worst(s, search);
    VAIL_CHECK(!outcome().search_again && ruled_out(s.cases.pairs[0], first.outages)->note == "Never out in summer");
    for (const auto& c : s.cases.pair_cases) VAIL_CHECK(c.outages != first.outages);
    const auto& next = search.of(first.check)->tried[type][1];
    if (protection::tells_something(next.result.verdict)) {
        VAIL_CHECK(std::any_of(s.cases.pair_cases.begin(), s.cases.pair_cases.end(), [&](const auto& c) { return c.check == first.check && c.type == first.type && c.outages == next.outages; }));
    }
    PairSettings order;
    order.ruled_out = {{{{Kind::Line, 3}, {Kind::Generator, 1}}, ""}};
    VAIL_CHECK(ruled_out(order, {{Kind::Generator, 1}, {Kind::Line, 3}}) && !ruled_out(order, {{Kind::Line, 3}}));
    bring_back(s.cases, key, first.outages);
    VAIL_CHECK(s.cases.pairs[0].ruled_out.empty());
    store_worst(s, search);
    VAIL_CHECK(s.cases.pair_cases.size() >= 1 && std::any_of(s.cases.pair_cases.begin(), s.cases.pair_cases.end(), [&](const auto& c) { return c.outages == first.outages; }));

    // An accepted case says what changed, and asks for a new search. Moving a symbol changes nothing.
    accept(s.cases, evaluate(s));
    auto moved = s;
    moved.network.buses_mut()[0].pos_x += 100.0;
    VAIL_CHECK(signature_of(moved, moved.cases.pairs[0]) == signature_of(s, s.cases.pairs[0]));
    for (auto& rg : s.relay_groups) {
        for (auto& z : rg.distance_zones) z.delay_sec += rg.id == 1 ? 0.2 : 0.0;
        for (auto& e : rg.oc_elements) e.enabled = false;
    }
    o = outcome();
    VAIL_CHECK(o.search_again && std::any_of(o.cases.begin(), o.cases.end(), [](const auto& c) { return !c.changes.empty(); }));

    // A type of fault that is off is not searched or reported, and says so when it is turned on again.
    auto few = sample();
    few.cases.coordination.fault_types = {true, true, false, false};
    const auto some = find_worst(few, {get(few, key)}).front();
    VAIL_CHECK(!some.of(kWhole)->tried[0].empty() && some.of(kWhole)->tried[2].empty());
    store_worst(few, some);
    const auto seen = [&] { return evaluate_pairs(few, {get(few, key)}).front(); };
    VAIL_CHECK(seen().searched && !seen().search_again && seen().cases.size() == few.cases.pair_cases.size());
    few.cases.coordination.fault_types = {true, true, true, false};
    VAIL_CHECK(seen().search_again);
    store_worst(few, find_worst(few, {get(few, key)}).front());
    VAIL_CHECK(!seen().search_again);
    const auto all_types = seen().cases.size();
    few.cases.coordination.fault_types = {true, false, false, false};
    VAIL_CHECK(seen().cases.size() < all_types && !seen().search_again && !faults_of(few, key, kWhole)[2]);
    store_worst(few, find_worst(few, {get(few, key)}).front()); // the others are still known
    few.cases.coordination.fault_types = {true, true, true, false};
    VAIL_CHECK(seen().cases.size() == all_types && !seen().search_again);

    // Two at a time is every single outage and every combination.
    s.cases.coordination.two_out = true;
    const int n = static_cast<int>(near.size());
    VAIL_CHECK(states_to_try(s, one) == 1 + n + n * (n - 1) / 2);
    VAIL_CHECK(static_cast<int>(find_worst(s, one).front().of(kWhole)->tried[0].size()) == 1 + n + n * (n - 1) / 2);
    progress.stop = true;
    VAIL_CHECK(find_worst(s, one, &progress).empty());
}

/// How far one relay sees, without a second one to compare with.
void covering() {
    auto s = feeder(); // line 1 from bus 1 to 2, line 2 from 2 to 3, and an infeed at bus 2 over line 3
    const Real line = 0.1 * 138.0 * 138.0 / 100.0;
    s.relay_groups.pop_back(); // no relay is needed beyond
    auto& relay = s.relay_groups[0];
    relay.oc_elements[0].pickup_sec_amps = 2.0;
    relay.distance_zones = {zone(1, false, 0.8 * line, 0.0), zone(2, false, 1.5 * line, 0.3)};
    const auto lines = covered_lines(s, 1);
    VAIL_CHECK(lines.size() == 3 && lines[0].own && lines[0].line == Ref(Kind::Line, 1) && !lines[1].own && lines[1].line == Ref(Kind::Line, 2));
    const auto now = [&] { return evaluate_coverage(s, {1}).front(); };
    const auto row = [](const CoverageOutcome& o, const char* id, int at, bool high_set = false) {
        for (const auto& r : o.rows) {
            if (r.element == id && r.line.line.id == at && r.high_set == high_set) return r.worst.value();
        }
        throw std::runtime_error("no such row");
    };
    const auto search = [&] { store_coverage(s, find_coverage(s, {1}).front()); };
    VAIL_CHECK(!now().searched && !now().rows.front().worst);
    search();
    auto o = now();
    VAIL_CHECK(o.searched && !o.search_again && o.rows.size() == 9);
    // A fault in this line has no infeed between it and the relay.
    VAIL_CHECK_NEAR(row(o, "Z2P", 1).percent, 100.0, 1e-9);
    VAIL_CHECK(row(o, "Z1P", 2).percent == 0.0 && row(o, "Z1P", 2).verdict == CoverageVerdict::Good);
    // The farthest into the next line is without the infeed, so that is the outage.
    VAIL_CHECK_NEAR(row(o, "Z2P", 2).percent, 50.0, 1.0);
    const auto out = row(o, "Z2P", 2).outages;
    VAIL_CHECK(out.size() == 1 && (out[0] == Ref(Kind::Line, 3) || out[0] == Ref(Kind::Generator, 2)));

    edit::derive_identities(s);
    // What was found is kept in the file, follows names, and goes out of date with the relay.
    VAIL_CHECK(io::JsonModelIO::from_json_string(io::JsonModelIO::to_json_string(s)).cases == s.cases);
    auto renamed = s;
    rename_element(renamed, 1, "Z2P", "Second");
    const auto other = evaluate_coverage(renamed, {1}).front();
    VAIL_CHECK(!other.search_again && row(other, "Second", 2).percent == row(o, "Z2P", 2).percent);
    relay.distance_zones[0].reach_ohms = 1.2 * line;
    relay.distance_zones[1].reach_ohms = 0.9 * line;
    VAIL_CHECK(now().search_again);
    search();
    o = now();
    VAIL_CHECK(row(o, "Z1P", 2).verdict == CoverageVerdict::PastLine && row(o, "Z2P", 1).verdict == CoverageVerdict::Partly);
    VAIL_CHECK_NEAR(row(o, "Z2P", 1).percent, 90.0, 1.0);

    // An outage that is ruled out gives way to the next one.
    const auto found = find_coverage(s, {1}).front();
    const auto first = row(o, "Z1P", 2).outages;
    rule_out(s.cases, 1, first, "Never");
    VAIL_CHECK(now().search_again);
    store_coverage(s, found);
    VAIL_CHECK(!now().search_again && row(now(), "Z1P", 2).outages != first);
    bring_back(s.cases, 1, first);
    store_coverage(s, found);
    VAIL_CHECK(row(now(), "Z1P", 2).outages == first);

    // The instantaneous part of an overcurrent element is listed by itself.
    relay.oc_elements[0].inst_enabled = true;
    relay.oc_elements[0].inst_pickup_sec_amps = 1e6;
    search();
    VAIL_CHECK(row(now(), "51", 2, true).percent == 0.0 && row(now(), "51", 2).percent > 0.0);
    relay.oc_elements[0].inst_pickup_sec_amps = 2.0;
    search();
    VAIL_CHECK(row(now(), "51", 2, true).percent == row(now(), "51", 2).percent && row(now(), "51", 2, true).verdict == CoverageVerdict::PastLine);

    // Deleting equipment or the relay takes what is stored along.
    auto fewer = s;
    edit::remove(fewer, {{Kind::Line, 2}});
    VAIL_CHECK(!fewer.cases.coverage[0].worst.empty());
    for (const auto& w : fewer.cases.coverage[0].worst) VAIL_CHECK(w.line != Ref(Kind::Line, 2));
    fewer.relay_groups.clear();
    forget_missing_relays(fewer);
    VAIL_CHECK(fewer.cases.coverage.empty() && !evaluate_coverage(fewer, {1}).front().problem.empty());
}

/// Elements have to let the most that the line may carry through.
void loading() {
    auto s = feeder();
    auto& relay = s.relay_groups[0];
    auto& line = s.network.lines_mut()[0];
    VAIL_CHECK(evaluate_coverage(s, {1}).front().load.empty()); // no maximum entered
    line.max_load_mva = 239.023;                                // 1000 A
    line.max_load_v_pu = 1.0;
    line.max_load_angle_deg = 0.0;
    auto z = zone(1, false, 100.0, 0.0);
    z.line_angle_deg = 60.0;
    z.min_current_pct = 0.0;
    relay.distance_zones = {z};
    const auto at = [&](std::size_t i) { return evaluate_coverage(s, {1}).front().load.at(i); };
    // The load is 79.7 ohms, and a circle of 100 ohms at 60 degrees reaches 50 along the R axis. The curve picks up at 1200 A.
    VAIL_CHECK(at(0).element == z.id && at(0).good() && at(1).element == "51" && at(1).good());
    VAIL_CHECK_NEAR(*at(0).percent, 159.3, 0.5);
    VAIL_CHECK_NEAR(*at(1).percent, 120.0, 0.3);
    line.max_load_angle_deg = 30.0; // 100 * cos 30 = 86.6 ohms
    VAIL_CHECK(!at(0).good());
    VAIL_CHECK_NEAR(*at(0).percent, 92.0, 0.5);

    // Blocking for load, and an element that enables it, keep the zone out of it.
    relay.distance_zones[0].load_encroachment_enabled = true;
    relay.distance_zones[0].min_load_impedance_ohms = 40.0;
    relay.distance_zones[0].max_load_angle_deg = 35.0;
    VAIL_CHECK(at(0).good());
    relay.distance_zones[0].load_blocking = protection::LoadBlocking::Blinders;
    relay.distance_zones[0].blinder_right_ohms = relay.distance_zones[0].blinder_left_ohms = 20.0;
    VAIL_CHECK(at(0).good());
    relay.distance_zones[0].load_encroachment_enabled = false;
    relay.distance_zones[0].enabled_by = "51";
    VAIL_CHECK_NEAR(*at(0).percent, 120.0, 0.3);
    relay.distance_zones[0].loop_type = protection::DistanceLoopType::Ground21G;
    VAIL_CHECK(evaluate_coverage(s, {1}).front().load.size() == 1);
    s.cases.coordination.check_load = false;
    VAIL_CHECK(evaluate_coverage(s, {1}).front().load.empty());
}

/// Another name for an element changes nothing else.
void renaming() {
    auto s = sample();
    const PairKey key{1, 4, PairKind::Time};
    s.cases.coordination.buses_out = 0;
    auto ticked = matrix_of(s, get(s, key).settings);
    ticked.push_back({"Z1P", "67P"});
    set_matrix(s, settings_for(s.cases, key), ticked);
    store_worst(s, find_worst(s, {get(s, key)}).front());
    const auto before = evaluate_pairs(s, {get(s, key)}).front();
    const auto checks = matrix_of(s, get(s, key).settings);
    VAIL_CHECK(!before.search_again);
    rename_element(s, 4, "67P", "51P");
    rename_element(s, 1, "Z1P", "21P1");
    const auto after = evaluate_pairs(s, {get(s, key)}).front();
    const auto now = matrix_of(s, get(s, key).settings);
    VAIL_CHECK(!after.search_again && now.size() == checks.size() && after.cases.size() == before.cases.size());
    VAIL_CHECK(std::find(now.begin(), now.end(), ElementPair{"21P1", "51P"}) != now.end());
    for (std::size_t i = 0; i < std::min(after.cases.size(), before.cases.size()); ++i) VAIL_CHECK(after.cases[i].check != ElementPair("Z1P", "67P"));

    // What does not trip has no time to compare.
    for (auto& z : s.relay_groups[0].distance_zones) z.trips = z.id != "21P1";
    for (const auto& check : matrix_of(s, get(s, key).settings)) VAIL_CHECK(check.primary != "21P1");
}

/// Several relays at a breaker.
void devices() {
    auto s = sample();
    const PairKey key{1, 4, PairKind::Time};
    s.cases.coordination.buses_out = 0;
    s.relay_groups[0].pilot_scheme.custom_trip_equation = "Z1P OR 67P";
    s.relay_groups[0].distance_zones[1].enabled_by = "67P";
    store_worst(s, find_worst(s, {get(s, key)}).front());
    for (auto& c : find_coverage(s, {1})) store_coverage(s, std::move(c));
    const auto result = [&] { return evaluate_pairs(s, {get(s, key)}).front(); };
    const auto before = result();
    const auto group = [&]() -> protection::RelayGroup& { return s.relay_groups[0]; };
    const auto elements = group().distance_zones.size() + group().oc_elements.size();

    // The first one takes the elements that are there, and nothing about the results changes.
    VAIL_CHECK(!add_device(s, 1, "SEL-421") && !add_device(s, 1, "") && group().devices.empty());
    VAIL_CHECK(add_device(s, 1, "A") && !add_device(s, 1, "A"));
    VAIL_CHECK(edit::elements_in(group(), "A").size() == elements && group().distance_zones[0].id == "A.Z1P" && group().short_name("A.Z1P") == "Z1P");
    VAIL_CHECK(group().pilot_scheme.custom_trip_equation == "A.Z1P OR A.67P" && group().distance_zones[1].enabled_by == "A.67P");
    const auto after = result();
    VAIL_CHECK(!before.search_again && !after.search_again && after.cases.size() == before.cases.size());
    for (std::size_t i = 0; i < std::min(after.cases.size(), before.cases.size()); ++i) VAIL_CHECK(after.cases[i].result->margin == before.cases[i].result->margin);
    VAIL_CHECK(!evaluate_coverage(s, {1}).front().search_again);
    group().devices[0].manufacturer = "SEL";
    group().devices[0].serial_number = "1234";
    group().devices[0].notes = "Spare in the shop";
    VAIL_CHECK(!result().search_again);
    VAIL_CHECK(rename_device(s, 1, "A", "Main") && group().distance_zones[0].id == "Main.Z1P" && !result().search_again);
    VAIL_CHECK(rename_device(s, 1, "Main", "A"));

    // Another, with the same elements, slower. Each is judged by itself: the zone 2 of B is not excused by the zone 1 of A.
    VAIL_CHECK(add_device(s, 1, "B") && edit::elements_in(group(), "B").empty());
    auto more = group();
    for (auto z : more.distance_zones) {
        z.id = "B." + more.short_name(z.id);
        z.enabled_by.clear();
        z.delay_sec += 0.1;
        group().distance_zones.push_back(z);
    }
    VAIL_CHECK(!edit::relay_problem(s.network, s.relay_groups, group()) && result().search_again);
    const auto rows = protection::matrix_elements(group(), PairKind::Time);
    VAIL_CHECK(std::count_if(rows.begin(), rows.end(), [](const auto& e) { return e.device == "B"; }) > 0);
    const auto checks = matrix_of(s, get(s, key).settings);
    std::set<std::string> names;
    for (const auto& c : checks) VAIL_CHECK(names.insert(check_name(s, key, c)).second); // no two are called the same
    VAIL_CHECK(names.contains("B Zone 1 / Zone 2, phase"));

    // A condition stays within a relay, and one that moves leaves its condition behind.
    group().distance_zones.back().enabled_by = "A.67P";
    VAIL_CHECK(edit::relay_problem(s.network, s.relay_groups, group()).has_value());
    group().distance_zones.back().enabled_by.clear();
    const auto offered = edit::possible_enablers(group(), "B.Z1P");
    VAIL_CHECK(std::all_of(offered.begin(), offered.end(), [](const auto& n) { return n.starts_with("B."); }) && !offered.empty());
    auto moved = s;
    VAIL_CHECK(move_element(moved, 1, "A.67P", "B") == "B.67P" && moved.relay_groups[0].distance_zones[1].enabled_by.empty());
    VAIL_CHECK(move_element(moved, 1, "A.Z1P", "B") == "B.Z1P_2" && !move_element(moved, 1, "A.Z1P", "B") && !move_element(moved, 1, "A.Z2P", "C"));

    // Out of service: the other one is left.
    const auto time = [&] {
        const auto fault = shortcircuit::ShortCircuitSolver::simulate_fault(s.network, shortcircuit::FaultSpec::sliding_fault(1, 30.0, FaultType::LLLG));
        return protection::ProtectionEngine::evaluate_relays(s.network, {group()}, fault).front();
    };
    group().pilot_scheme = {};
    const auto first = time();
    group().devices[0].in_service = false;
    const auto second = time();
    VAIL_CHECK(first.fastest_element_id == "A.Z1P" && second.fastest_element_id == "B.Z1P");
    VAIL_CHECK_NEAR(second.fastest_relay_time_sec, first.fastest_relay_time_sec + 0.1, 1e-9);
    for (const auto& e : protection::matrix_elements(group(), PairKind::Time)) VAIL_CHECK(e.device == "B");

    // The file keeps it all.
    const auto back = io::JsonModelIO::from_json_string(io::JsonModelIO::to_json_string(s));
    VAIL_CHECK(back.relay_groups[0].devices.size() == 2 && back.relay_groups[0].devices[0].serial_number == "1234" && !back.relay_groups[0].devices[0].in_service);
    edit::remove_device(group(), "B");
    VAIL_CHECK(group().devices.size() == 1 && edit::elements_in(group(), "B").empty() && group().distance_zones.size() + group().oc_elements.size() == elements);
}

void studies() {
    auto s = sample();
    CaseStudy in;
    in.id = 1;
    in.name = "Line 1 upgrade";
    in.terminals = {{{Kind::Line, 1}, End::First}, {{Kind::Line, 1}, End::Second}};
    s.cases.studies = {in};
    VAIL_CHECK((relays_at(s, in.terminals[0]) == std::vector<int>{1}));
    auto groups = pairs_in(s, in, pairs_of(s));
    std::size_t count = 0;
    for (const auto& g : groups) count += g.pairs.size();
    // Every pair with a relay of line 1 in it, once each.
    const auto all = pairs_of(s);
    const auto mine = std::count_if(all.begin(), all.end(), [](const Pair& p) { return p.settings.primary_id <= 2 || p.settings.backup_id <= 2; });
    VAIL_CHECK(groups.size() == 2 && count == static_cast<std::size_t>(mine));
    VAIL_CHECK(evaluate(s).pairs.size() == count && evaluate(s, {.study = 1}).pairs.size() == count);
    settings_for(s.cases, {1, 4, PairKind::Time}).off = true;
    groups = pairs_in(s, in, pairs_of(s));
    VAIL_CHECK(groups[0].pairs.size() + groups[1].pairs.size() == count - 1);

    // The file.
    s.cases.coordination = {0.25, 3, true, true, false, 12.5, false, {true, false, false, true}};
    auto& pair = settings_for(s.cases, {4, 1, PairKind::Time});
    pair.min_margin_sec = 0.2;
    pair.searched_types = {true, false, true, false};
    pair.matrix = {{"Z1P", "Z2P", false}};
    pair.ruled_out = {{{{Kind::Line, 3}}, "Radial load"}};
    PairCase c;
    c.id = 7;
    c.pair_id = pair.id;
    c.check = {"Z2G", "67N"};
    c.custom = true;
    c.fixed = true;
    c.name = "Light load";
    c.load_scale = 0.4;
    c.outages = {{Kind::Generator, 1}};
    c.where = shortcircuit::FaultLocationKind::SlidingLine;
    c.line_id = 2;
    c.accepted = PairResult{PairVerdict::Good, "Z1P", "Z2P", 0.0, 0.35, 0.35};
    s.cases.pair_cases = {c};
    edit::derive_identities(s);
    const auto back = io::JsonModelIO::from_json_string(io::JsonModelIO::to_json_string(s));
    VAIL_CHECK(back.cases == s.cases);
    const auto refused = [](const edit::Study& bad) {
        try {
            (void)io::JsonModelIO::from_json_string(io::JsonModelIO::to_json_string(bad));
        } catch (const std::runtime_error&) {
            return true;
        }
        return false;
    };
    auto bad = s;
    bad.cases.pair_cases[0].pair_id = 99;
    VAIL_CHECK(refused(bad));
    bad = s;
    bad.cases.pairs[0].backup_id = 99;
    VAIL_CHECK(refused(bad));

    // Deleting a line takes its terminals, relays, pairs and cases along.
    edit::remove(s, {{Kind::Line, 2}});
    VAIL_CHECK(s.cases.pairs.empty() && s.cases.pair_cases.empty() && s.cases.studies[0].terminals.size() == 2 && !refused(s));
    edit::remove(s, {{Kind::Line, 1}});
    VAIL_CHECK(s.cases.studies[0].terminals.empty());
}

} // namespace

void run_pair_tests() {
    finding();
    decisions();
    judging();
    zones();
    other_conditions();
    searches_from_the_power_flow();
    blocking();
    searching();
    renaming();
    devices();
    covering();
    loading();
    studies();
}

} // namespace vail::tests
