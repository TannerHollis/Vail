#include "test_harness.hpp"

#include <vail/protection/coordination.hpp>
#include <vail/edit/records.hpp>
#include <vail/study/trip_times.hpp>
#include <vail/core/benchmarks.hpp>
#include <vail/study/results.hpp>

#include <algorithm>
#include <stdexcept>

namespace vail::tests {

namespace {

using study::Setting;
using study::StudyType;

/// A power flow study on the 6-bus sample, with a normal contingency and one with line 2 out.
edit::Study sample() {
    edit::Study s{benchmarks::create_aspen_benchmark_6bus(), benchmarks::create_aspen_benchmark_relays(), {}};
    study::CaseStudy flows;
    flows.id = 2;
    flows.name = "Summer";
    flows.type = StudyType::PowerFlow;
    s.cases.studies = {flows};
    study::Contingency normal;
    normal.id = 1;
    normal.study_id = 2;
    normal.name = "Normal";
    study::Contingency out = normal;
    out.id = 2;
    out.name = "Line 2 out";
    out.outages = {{Kind::Line, 2}};
    s.cases.contingencies = {normal, out};
    return s;
}

bool refused(const edit::Study& s) {
    try {
        (void)io::JsonModelIO::from_json_string(io::JsonModelIO::to_json_string(s));
    } catch (const std::runtime_error&) {
        return true;
    }
    return false;
}

void check_conditions() {
    const auto s = sample();
    auto net = s.network;
    net.lines_mut()[1].in_service = false;
    study::Case c;
    c.load_scale = 1.1;
    c.restored = {{Kind::Line, 2}};
    c.outages = {{Kind::Line, 1}};
    const auto& load = net.loads().front();
    const auto& gen = net.generators().front();
    const auto& x = net.transformers_2w().front();
    c.settings = {{{Kind::Load, load.id}, Setting::What::Mw, 12.0},
                  {{Kind::Generator, gen.id}, Setting::What::VoltagePu, 1.03},
                  {{Kind::Transformer2W, x.id}, Setting::What::TapPrimary, 1.05}};
    const auto changed = study::with_conditions(net, c);
    VAIL_CHECK(changed.lines()[1].in_service && !changed.lines()[0].in_service);
    VAIL_CHECK_NEAR(changed.loads().front().p_mw, 12.0, 1e-12);                  // set, so not scaled
    VAIL_CHECK_NEAR(changed.loads().front().q_mvar, 1.1 * load.q_mvar, 1e-12);   // not set, so scaled
    VAIL_CHECK_NEAR(changed.generators().front().v_set_pu, 1.03, 1e-12);
    VAIL_CHECK_NEAR(changed.transformers_2w().front().tap_primary_pu, 1.05, 1e-12);
    VAIL_CHECK(!changed.transformers_2w().front().ultc_enabled);
    VAIL_CHECK(!net.lines()[1].in_service); // the base model is untouched

    VAIL_CHECK(*study::value_of(net, {Kind::Load, load.id}, Setting::What::Mw) == load.p_mw);
    VAIL_CHECK(!study::value_of(net, {Kind::Load, load.id}, Setting::What::VoltagePu));
    VAIL_CHECK(!study::value_of(net, {Kind::Load, 99}, Setting::What::Mw));

    const auto wrong = [&net](auto change) {
        study::Case bad;
        change(bad);
        return study::conditions_problem(net, bad).has_value();
    };
    VAIL_CHECK(!study::conditions_problem(net, c));
    VAIL_CHECK(wrong([](auto& b) { b.outages = {{Kind::Bus, 1}}; }));
    VAIL_CHECK(wrong([](auto& b) { b.restored = {{Kind::Line, 99}}; }));
    VAIL_CHECK(wrong([](auto& b) { b.outages = b.restored = {{Kind::Line, 1}}; }));
    VAIL_CHECK(wrong([](auto& b) { b.settings = {{{Kind::Line, 1}, Setting::What::Mw, 1.0}}; }));
    VAIL_CHECK(wrong([](auto& b) { b.settings = {{{Kind::Generator, 1}, Setting::What::VoltagePu, 0.0}}; }));
    VAIL_CHECK(wrong([](auto& b) { b.settings.assign(2, {{Kind::Generator, 1}, Setting::What::Mw, 5.0}); }));
    VAIL_CHECK(wrong([](auto& b) { b.load_scale = -1.0; }));
}

void check_file() {
    auto s = sample();
    s.cases.contingencies[1].settings = {{{Kind::Generator, 1}, Setting::What::Mw, 80.0}};
    s.cases.contingencies[1].restored = {{Kind::Load, 1}};
    study::accept(s.cases, study::evaluate(s));
    VAIL_CHECK(s.cases.contingencies[0].accepted && s.cases.contingencies[1].accepted);
    edit::derive_identities(s);
    const auto back = io::JsonModelIO::from_json_string(io::JsonModelIO::to_json_string(s));
    VAIL_CHECK(back.cases.studies == s.cases.studies);
    VAIL_CHECK(back.cases.contingencies == s.cases.contingencies);

    auto broken = s;
    broken.cases.contingencies[0].study_id = 9;
    VAIL_CHECK(refused(broken));
    broken = s;
    broken.cases.contingencies[1].settings[0].on.id = 99;
    VAIL_CHECK(refused(broken));
}

void check_warnings() {
    auto s = sample();
    auto& net = s.network;
    const int swing = std::find_if(net.buses().begin(), net.buses().end(), [](const auto& b) { return b.type == BusType::Slack; })->id;
    auto source = std::find_if(net.generators_mut().begin(), net.generators_mut().end(), [swing](const auto& g) { return g.bus_id == swing; });
    source->q_min_mvar = -9999.0;
    source->q_max_mvar = 9999.0;
    const auto flow = study::solve(net, study::FlowSetup{});
    VAIL_CHECK(flow.result && flow.issues.empty());
    const auto at = std::find_if(flow.result->bus_results.begin(), flow.result->bus_results.end(), [swing](const auto& b) { return b.bus_id == swing; });
    const Real needs = at->q_gen_mvar;

    // The swing bus keeps its voltage, and a warning says that its source cannot.
    for (const bool over : {true, false}) {
        source->q_max_mvar = over ? needs - 5.0 : needs + 50.0;
        source->q_min_mvar = over ? needs - 50.0 : needs + 5.0;
        const auto r = study::solve(net, study::FlowSetup{});
        VAIL_CHECK(r.result->converged && r.issues.size() == 1 && !r.issues[0].blocks_solution);
        VAIL_CHECK(r.issues[0].text.find(over ? "more than" : "less than") != std::string::npos && r.issues[0].refs == (std::vector<Ref>{{Kind::Generator, source->id}}));
        VAIL_CHECK(study::evaluate(s).flows[0].swing_over);
        VAIL_CHECK(study::solve(net, study::FlowSetup{.q_limits = false}).issues.empty());
    }
    source->q_min_mvar = -9999.0;
    source->q_max_mvar = 9999.0;
    VAIL_CHECK(!study::evaluate(s).flows[0].swing_over);

    // Two sources that ask for different voltages at one bus
    auto second = *source;
    second.id = 99;
    second.name = "SECOND";
    net.add_generator(second);
    VAIL_CHECK(edit::check(net).empty());
    net.generators_mut().back().v_set_pu += 0.01;
    const auto found = edit::check(net);
    VAIL_CHECK(found.size() == 1 && !found[0].blocks_solution && found[0].refs.size() == 2 && found[0].text.find("SECOND") != std::string::npos);
    net.generators_mut().back().in_service = false;
    VAIL_CHECK(edit::check(net).empty());
}

void check_results() {
    auto s = sample();
    const auto first = study::evaluate(s);
    VAIL_CHECK(first.flows.size() == 2);

    // The same as by hand.
    auto by_hand = s.network;
    by_hand.lines_mut()[1].in_service = false;
    const auto flow = powerflow::PowerFlowSolver::solve(by_hand);
    VAIL_CHECK_NEAR(first.flows[1].numbers->loss_mw, flow.total_loss_mw, 1e-6);
    Real lowest = 9.0;
    for (const auto& b : flow.bus_results) lowest = std::min(lowest, b.v_mag_pu);
    VAIL_CHECK_NEAR(first.flows[1].numbers->lowest_pu, lowest, 1e-6);
    VAIL_CHECK(first.flows[1].numbers->loading_pct > first.flows[0].numbers->loading_pct); // one line carries both lines' flow

    // Nothing to report until something is accepted, and then only what changed.
    VAIL_CHECK(first.flows[0].changes.empty());
    study::accept(s.cases, first);
    for (const auto& f : study::evaluate(s).flows) VAIL_CHECK(f.changes.empty());
    auto edited = s;
    edited.network.lines_mut()[0].x1_pu *= 1.5;
    edited.network.lines_mut()[0].x2_pu *= 1.5;
    const auto after = study::evaluate(edited);
    VAIL_CHECK(!after.flows[0].changes.empty());
    study::accept(edited.cases, after);
    VAIL_CHECK(study::evaluate(edited).flows[0].changes.empty());

    VAIL_CHECK(study::evaluate(s, {.contingency = 2}).flows.size() == 1 && study::evaluate(s, {.study = 9}).flows.empty());
    const std::atomic<bool> stop{true};
    VAIL_CHECK(study::evaluate(s, {}, &stop).flows.empty());
}

void check_building() {
    auto s = sample();
    const int copy = study::duplicate_study(s.cases, 2);
    VAIL_CHECK(copy == 3 && s.cases.studies.back().name == "Summer copy" && s.cases.contingencies.size() == 4);
    VAIL_CHECK(s.cases.contingencies[2].study_id == copy && s.cases.contingencies[2].name == "Normal");
    study::remove_study(s.cases, 2);
    VAIL_CHECK(s.cases.studies.size() == 1 && s.cases.contingencies.size() == 2 && !refused(s));

    s = sample();
    const int again = study::duplicate_contingency(s.cases, 2);
    VAIL_CHECK(again == 3 && s.cases.contingencies.back().name == "Line 2 out copy");

    s = sample();
    study::accept(s.cases, study::evaluate(s));
    const int added = study::add_outages(s, 2, {{Kind::Line, 1}, {Kind::Line, 2}, {Kind::Generator, 1}});
    VAIL_CHECK(added == 2); // line 2 is out already
    const auto& line_out = s.cases.contingencies[2];
    VAIL_CHECK(line_out.outages == std::vector<Ref>({{Kind::Line, 2}, {Kind::Line, 1}}));
    VAIL_CHECK(line_out.name == s.network.lines()[0].name + " out" && !line_out.accepted);
    VAIL_CHECK(study::free_contingency_name(s.cases, 2, "Normal") == "Normal 2");
    VAIL_CHECK(study::free_contingency_name(s.cases, 9, "Normal") == "Normal");

    // Studies follow the model.
    s = sample();
    s.cases.contingencies[0].settings = {{{Kind::Generator, 1}, Setting::What::Mw, 5.0}};
    edit::remove(s, {{Kind::Line, 2}, {Kind::Generator, 1}});
    VAIL_CHECK(s.cases.contingencies[1].outages.empty() && s.cases.contingencies[0].settings.empty() && !refused(s));
}

/// Trip times along lines are those of faults solved one by one, and close to every change.
void check_times() {
    const auto s = sample();
    const auto& net = s.network;
    int checked = 0, two_lines = 0, steps = 0;
    for (const auto& backup : s.relay_groups) {
        for (const auto& primary : s.relay_groups) {
            if (primary.id == backup.id || primary.branch.kind != Kind::Line || backup.branch.kind != Kind::Line || checked == 6) continue;
            const auto here = protection::terminal_of(net, backup);
            const auto there = protection::terminal_of(net, primary);
            if (!here || !there || here->remote_bus != there->bus || primary.branch.id == backup.branch.id) continue;
            ++checked;
            study::TimesRequest r;
            r.path = study::path_to(net, &backup, primary.branch.id);
            VAIL_CHECK(r.path.size() == 2 && r.path[0] == (study::PathLine{backup.branch.id, backup.end == End::First}));
            two_lines += r.path.size() == 2;
            const study::PairKey key{primary.id, backup.id, study::PairKind::Time};
            const std::vector<study::ElementPair> whole{protection::kWholeRelay};
            r.elements = {{primary.id, protection::kAnyElement}, {backup.id, protection::kAnyElement}, {backup.id, {}}};
            r.check = study::TimedCheck{key, whole[0], 0.3};
            const auto times = study::times_along(net, s.relay_groups, r);
            VAIL_CHECK(times.size() == r.path.size());
            for (const auto& line : times) {
                VAIL_CHECK(line.places.size() >= 21 && line.places.front().percent == 1.0 && line.places.back().percent == 99.0);
                for (std::size_t i = 0; i < line.places.size(); ++i) {
                    const auto& place = line.places[i];
                    if (i > 0) {
                        const auto& before = line.places[i - 1];
                        const bool step = before.trips[1].has_value() != place.trips[1].has_value() || (place.trips[1] && place.trips[1]->element != before.trips[1]->element);
                        steps += step;
                        VAIL_CHECK(place.percent > before.percent && (!step || place.percent - before.percent <= 0.2));
                    }
                    if (i % 5 != 0) continue;
                    shortcircuit::FaultSpec spec{};
                    spec.location_kind = shortcircuit::FaultLocationKind::SlidingLine;
                    spec.target_line_id = line.line.line_id;
                    spec.line_location_pct = line.line.from_first ? place.percent : 100.0 - place.percent;
                    spec.fault_type = r.fault.type;
                    spec.use_physical_ohms = true;
                    const auto alone = shortcircuit::ShortCircuitSolver::simulate_fault(net, spec);
                    const auto seen = protection::ProtectionEngine::evaluate_relays(net, s.relay_groups, alone);
                    const auto judged = protection::judge(key, whole, 0.3, net, s.relay_groups, alone, seen).front();
                    const auto near = [](const auto& a, const auto& b) { return a.has_value() == b.has_value() && (!a || std::abs(*a - *b) < 1e-6); };
                    const auto time = [](const std::optional<study::Trip>& t) { return t ? std::optional(t->seconds) : std::nullopt; };
                    VAIL_CHECK(near(time(place.trips[0]), judged.primary_sec) && near(time(place.trips[1]), judged.backup_sec));
                    if (line.line.line_id == primary.branch.id) VAIL_CHECK(place.judged.verdict == judged.verdict && near(place.judged.margin, judged.margin));
                    else VAIL_CHECK(place.judged.verdict == study::PairVerdict::NotInvolved);
                }
            }
        }
    }
    VAIL_CHECK(checked > 0 && two_lines == checked && steps > 0);

    VAIL_CHECK(study::path_to(net, nullptr, 1) == std::vector<study::PathLine>({{1, true}}) && study::path_to(net, nullptr, 999).empty());
    const auto& lines = net.lines();
    for (const auto& a : lines) {
        for (const auto& b : lines) {
            const auto path = study::follow(net, {a.id, b.id});
            const bool touch = a.bus_from == b.bus_from || a.bus_from == b.bus_to || a.bus_to == b.bus_from || a.bus_to == b.bus_to;
            VAIL_CHECK(path.has_value() == touch);
            if (path) VAIL_CHECK(((*path)[0].from_first ? a.bus_to : a.bus_from) == ((*path)[1].from_first ? b.bus_from : b.bus_to));
        }
    }
    VAIL_CHECK(!study::follow(net, {}) && !study::follow(net, {999}));
}

} // namespace

void run_study_tests() {
    check_times();
    check_conditions();
    check_file();
    check_warnings();
    check_results();
    check_building();
}

} // namespace vail::tests
