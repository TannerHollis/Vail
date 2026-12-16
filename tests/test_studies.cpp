#include "test_harness.hpp"

#include <vale/core/benchmarks.hpp>
#include <vale/study/results.hpp>

#include <algorithm>
#include <stdexcept>

namespace vale::tests {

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
    VALE_CHECK(changed.lines()[1].in_service && !changed.lines()[0].in_service);
    VALE_CHECK_NEAR(changed.loads().front().p_mw, 12.0, 1e-12);                  // set, so not scaled
    VALE_CHECK_NEAR(changed.loads().front().q_mvar, 1.1 * load.q_mvar, 1e-12);   // not set, so scaled
    VALE_CHECK_NEAR(changed.generators().front().v_set_pu, 1.03, 1e-12);
    VALE_CHECK_NEAR(changed.transformers_2w().front().tap_primary_pu, 1.05, 1e-12);
    VALE_CHECK(!changed.transformers_2w().front().ultc_enabled);
    VALE_CHECK(!net.lines()[1].in_service); // the base model is untouched

    VALE_CHECK(*study::value_of(net, {Kind::Load, load.id}, Setting::What::Mw) == load.p_mw);
    VALE_CHECK(!study::value_of(net, {Kind::Load, load.id}, Setting::What::VoltagePu));
    VALE_CHECK(!study::value_of(net, {Kind::Load, 99}, Setting::What::Mw));

    const auto wrong = [&net](auto change) {
        study::Case bad;
        change(bad);
        return study::conditions_problem(net, bad).has_value();
    };
    VALE_CHECK(!study::conditions_problem(net, c));
    VALE_CHECK(wrong([](auto& b) { b.outages = {{Kind::Bus, 1}}; }));
    VALE_CHECK(wrong([](auto& b) { b.restored = {{Kind::Line, 99}}; }));
    VALE_CHECK(wrong([](auto& b) { b.outages = b.restored = {{Kind::Line, 1}}; }));
    VALE_CHECK(wrong([](auto& b) { b.settings = {{{Kind::Line, 1}, Setting::What::Mw, 1.0}}; }));
    VALE_CHECK(wrong([](auto& b) { b.settings = {{{Kind::Generator, 1}, Setting::What::VoltagePu, 0.0}}; }));
    VALE_CHECK(wrong([](auto& b) { b.settings.assign(2, {{Kind::Generator, 1}, Setting::What::Mw, 5.0}); }));
    VALE_CHECK(wrong([](auto& b) { b.load_scale = -1.0; }));
}

void check_file() {
    auto s = sample();
    s.cases.contingencies[1].settings = {{{Kind::Generator, 1}, Setting::What::Mw, 80.0}};
    s.cases.contingencies[1].restored = {{Kind::Load, 1}};
    study::accept(s.cases, study::evaluate(s));
    VALE_CHECK(s.cases.contingencies[0].accepted && s.cases.contingencies[1].accepted);
    const auto back = io::JsonModelIO::from_json_string(io::JsonModelIO::to_json_string(s));
    VALE_CHECK(back.cases.studies == s.cases.studies);
    VALE_CHECK(back.cases.contingencies == s.cases.contingencies);

    auto broken = s;
    broken.cases.contingencies[0].study_id = 9;
    VALE_CHECK(refused(broken));
    broken = s;
    broken.cases.contingencies[1].settings[0].on.id = 99;
    VALE_CHECK(refused(broken));
}

void check_results() {
    auto s = sample();
    const auto first = study::evaluate(s);
    VALE_CHECK(first.flows.size() == 2);

    // The same as by hand.
    auto by_hand = s.network;
    by_hand.lines_mut()[1].in_service = false;
    const auto flow = powerflow::PowerFlowSolver::solve(by_hand);
    VALE_CHECK_NEAR(first.flows[1].numbers->loss_mw, flow.total_loss_mw, 1e-6);
    Real lowest = 9.0;
    for (const auto& b : flow.bus_results) lowest = std::min(lowest, b.v_mag_pu);
    VALE_CHECK_NEAR(first.flows[1].numbers->lowest_pu, lowest, 1e-6);
    VALE_CHECK(first.flows[1].numbers->loading_pct > first.flows[0].numbers->loading_pct); // one line carries both lines' flow

    // Nothing to report until something is accepted, and then only what changed.
    VALE_CHECK(first.flows[0].changes.empty());
    study::accept(s.cases, first);
    for (const auto& f : study::evaluate(s).flows) VALE_CHECK(f.changes.empty());
    auto edited = s;
    edited.network.lines_mut()[0].x1_pu *= 1.5;
    edited.network.lines_mut()[0].x2_pu *= 1.5;
    const auto after = study::evaluate(edited);
    VALE_CHECK(!after.flows[0].changes.empty());
    study::accept(edited.cases, after);
    VALE_CHECK(study::evaluate(edited).flows[0].changes.empty());

    VALE_CHECK(study::evaluate(s, {.contingency = 2}).flows.size() == 1 && study::evaluate(s, {.study = 9}).flows.empty());
    const std::atomic<bool> stop{true};
    VALE_CHECK(study::evaluate(s, {}, &stop).flows.empty());
}

void check_building() {
    auto s = sample();
    const int copy = study::duplicate_study(s.cases, 2);
    VALE_CHECK(copy == 3 && s.cases.studies.back().name == "Summer copy" && s.cases.contingencies.size() == 4);
    VALE_CHECK(s.cases.contingencies[2].study_id == copy && s.cases.contingencies[2].name == "Normal");
    study::remove_study(s.cases, 2);
    VALE_CHECK(s.cases.studies.size() == 1 && s.cases.contingencies.size() == 2 && !refused(s));

    s = sample();
    const int again = study::duplicate_contingency(s.cases, 2);
    VALE_CHECK(again == 3 && s.cases.contingencies.back().name == "Line 2 out copy");

    s = sample();
    study::accept(s.cases, study::evaluate(s));
    const int added = study::add_outages(s, 2, {{Kind::Line, 1}, {Kind::Line, 2}, {Kind::Generator, 1}});
    VALE_CHECK(added == 2); // line 2 is out already
    const auto& line_out = s.cases.contingencies[2];
    VALE_CHECK(line_out.outages == std::vector<Ref>({{Kind::Line, 2}, {Kind::Line, 1}}));
    VALE_CHECK(line_out.name == s.network.lines()[0].name + " out" && !line_out.accepted);
    VALE_CHECK(study::free_contingency_name(s.cases, 2, "Normal") == "Normal 2");
    VALE_CHECK(study::free_contingency_name(s.cases, 9, "Normal") == "Normal");

    // Studies follow the model.
    s = sample();
    s.cases.contingencies[0].settings = {{{Kind::Generator, 1}, Setting::What::Mw, 5.0}};
    edit::remove(s, {{Kind::Line, 2}, {Kind::Generator, 1}});
    VALE_CHECK(s.cases.contingencies[1].outages.empty() && s.cases.contingencies[0].settings.empty() && !refused(s));
}

} // namespace

void run_study_tests() {
    check_conditions();
    check_file();
    check_results();
    check_building();
}

} // namespace vale::tests
