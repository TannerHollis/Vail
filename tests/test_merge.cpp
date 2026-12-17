#include "random_edits.hpp"
#include "test_harness.hpp"

#include <vail/edit/records.hpp>
#include <vail/edit/relay_edit.hpp>
#include <vail/io/model_io.hpp>
#include <vail/project/merge.hpp>
#include <vail/study/pairs.hpp>

#include <algorithm>
#include <functional>
#include <random>
#include <set>

namespace vail::tests {

using namespace project;
using io::JsonModelIO;
using What = ItemChange::What;

namespace {

Study edited(Study s, const std::function<void(Study&)>& change) {
    const Study before = s;
    change(s);
    edit::settle_identities(s, &before);
    return s;
}

const Decision* find(const Merge& m, RecordKind kind, const std::string& label = "") {
    const auto it = std::find_if(m.decisions().begin(), m.decisions().end(), [&](const Decision& d) { return !d.system && d.kind == kind && d.label == label; });
    return it == m.decisions().end() ? nullptr : &*it;
}
std::size_t index(const Merge& m, const Decision* d) { return static_cast<std::size_t>(d - m.decisions().data()); }

/// Says what differs, because a test that fails should tell why.
bool equal(const Study& a, const Study& b) {
    const auto c = compare(a, b);
    for (const auto& f : c.system) std::cerr << "    " << f.field << ": " << f.before_text << " -> " << f.after_text << "\n";
    for (const auto& i : c.items) {
        std::cerr << "    " << kind_text(i.kind) << " " << i.name << " " << i.before_number << " -> " << i.after_number << "\n";
        if (i.what == What::Changed) for (const auto& f : i.fields) std::cerr << "        " << f.field << ": " << f.before_text << " -> " << f.after_text << "\n";
    }
    return c.empty();
}
bool has(const Study& s, Ref ref) { return edit::exists(s.network, ref); }

void show(const Merge& m, const Merged& r) {
    for (std::size_t i = 0; i < r.taken.size(); ++i) {
        const auto& d = m.decisions()[i];
        std::cerr << "  " << (d.system ? "study" : kind_text(d.kind)) << " " << d.name << " [" << d.label << "] " << (d.mine ? "mine " : "") << (d.theirs ? "theirs " : "") << (d.both ? "both " : "")
                  << (d.asks ? "asks " : "") << "-> " << (r.taken[i].side == Side::Mine ? "mine" : "theirs") << (r.taken[i].open ? " open" : "") << (r.taken[i].follows ? " follows" : "") << " " << r.taken[i].because << "\n";
    }
}

/// Opening it as a file checks every reference. Names within a relay group have to differ too.
void sound(const Study& s) {
    (void)JsonModelIO::from_json_string(JsonModelIO::to_json_string(s));
    for (const auto& rg : s.relay_groups) {
        std::set<std::string> names;
        for (const auto& e : rg.oc_elements) VAIL_CHECK(names.insert(e.id).second);
        for (const auto& e : rg.distance_zones) VAIL_CHECK(names.insert(e.id).second);
        for (const auto& e : rg.diff_elements) VAIL_CHECK(names.insert(e.id).second);
        std::set<std::string> devices;
        for (const auto& d : rg.devices) VAIL_CHECK(devices.insert(d.id).second);
    }
}

void test_values() {
    const Study base = sample();
    const auto load = [](Study& s) -> Load& { return s.network.loads_mut()[0]; };
    const auto line = [](Study& s) -> TransmissionLine& { return s.network.lines_mut()[0]; };

    // Different things, and different values of one thing, go together without a question.
    const Study mine = edited(base, [&](Study& s) { load(s).p_mw = 11; line(s).r1_pu = 0.011; line(s).x1_pu = 0.111; });
    const Study theirs = edited(base, [&](Study& s) { line(s).rate_a_mva = 222; s.network.generators_mut()[0].p_mw = 33; });
    const Merge easy(base, mine, theirs);
    const auto done = easy.resolve();
    VAIL_CHECK(done.open == 0 && done.notes.empty() && easy.decisions().size() == 4);
    Study r = done.study;
    VAIL_CHECK(load(r).p_mw == 11 && line(r).r1_pu == 0.011 && line(r).rate_a_mva == 222 && r.network.generators()[0].p_mw == 33);
    // Something can be left out.
    const auto* rating = find(easy, RecordKind::Line, "Ratings");
    VAIL_CHECK(rating && !rating->mine && rating->theirs == What::Changed);
    r = easy.resolve({{rating->id, Side::Mine}}).study;
    VAIL_CHECK(line(r).rate_a_mva == base.network.lines()[0].rate_a_mva && r.network.generators()[0].p_mw == 33);

    // R1 from one and X1 from the other would be an impedance that nobody entered.
    const Study half = edited(base, [&](Study& s) { line(s).x1_pu = 0.222; });
    const Merge apart(base, mine, half);
    const auto* z = find(apart, RecordKind::Line, "Impedances");
    VAIL_CHECK(z && z->asks && z->values.size() == 2 && apart.resolve().open == 1 && apart.resolve().taken[index(apart, z)].open);
    const auto x1 = std::find_if(z->values.begin(), z->values.end(), [](const auto& v) { return v.label == "X1"; });
    VAIL_CHECK(x1 != z->values.end() && x1->mine == "0.111 pu" && x1->theirs == "0.222 pu" && x1->base == "0.08 pu");
    r = apart.resolve({{z->id, Side::Mine}}).study;
    VAIL_CHECK(line(r).r1_pu == 0.011 && line(r).x1_pu == 0.111);
    const auto took = apart.resolve({{z->id, Side::Theirs}});
    r = took.study;
    VAIL_CHECK(took.open == 0 && line(r).r1_pu == base.network.lines()[0].r1_pu && line(r).x1_pu == 0.222);

    // The same change twice is no question.
    const Merge same(base, half, half);
    VAIL_CHECK(same.resolve().open == 0 && find(same, RecordKind::Line, "Impedances")->both && equal(same.resolve().study, half));

    // Where something is drawn is none either.
    const auto move = [&](Real by) { return edited(base, [&](Study& s) { s.network.buses_mut()[0].pos_x += by; }); };
    const Merge moved(base, move(10), move(20));
    VAIL_CHECK(moved.resolve().open == 0 && equal(moved.resolve().study, move(20)));

    // The settings of the whole model
    const Study slow = edited(base, [](Study& s) { s.cases.coordination.min_margin_sec = 0.25; });
    const Study slower = edited(base, [](Study& s) { s.cases.coordination.min_margin_sec = 0.35; });
    const Merge margins(base, slow, slower);
    VAIL_CHECK(margins.resolve().open == 1);
    VAIL_CHECK(margins.resolve({{margins.decisions()[0].id, Side::Mine}}).study.cases.coordination.min_margin_sec == 0.25);

    // Another base on one side
    Study rebased = theirs;
    edit::rebase_mva(rebased.network, 50.0);
    r = Merge(base, mine, rebased).resolve().study;
    VAIL_CHECK(r.network.base_mva() == 50.0);
    VAIL_CHECK_NEAR(line(r).x1_pu, 0.111 / 2.0, 1e-12);
    VAIL_CHECK_NEAR(line(r).rate_a_mva, 222.0, 0.0);
}

void test_deleting() {
    const Study base = sample();
    const Ref line{Kind::Line, 3};
    const Study without = edited(base, [&](Study& s) { edit::remove(s, {line}); });
    VAIL_CHECK(!has(without, line));

    // Nobody else touched it.
    VAIL_CHECK(equal(Merge(base, base, without).resolve().study, without));
    VAIL_CHECK(equal(Merge(base, without, base).resolve().study, without));

    // Someone else changed it.
    const Study changed = edited(base, [](Study& s) { s.network.lines_mut()[2].x1_pu = 0.3; });
    VAIL_CHECK(changed.network.lines()[2].id == 3);
    const Merge m(base, without, changed);
    const auto* d = find(m, RecordKind::Line);
    VAIL_CHECK(d && d->asks && d->mine == What::Deleted && d->theirs == What::Changed && m.resolve().open == 1);
    VAIL_CHECK(has(m.resolve().study, line)); // until someone chooses, nothing disappears
    VAIL_CHECK(equal(m.resolve({{d->id, Side::Mine}}).study, without));
    VAIL_CHECK(has(m.resolve({{d->id, Side::Theirs}}).study, line));

    // It only moved on the diagram, so the deletion counts.
    const Study bent = edited(base, [](Study& s) { s.network.lines_mut()[2].graphic.bends = {{1, 2}}; });
    VAIL_CHECK(Merge(base, without, bent).resolve().open == 0 && equal(Merge(base, without, bent).resolve().study, without));

    // Someone else added a relay at it: both, or neither.
    const Study relayed = edited(base, [&](Study& s) { (void)edit::add_relay(s.network, s.relay_groups, line, End::Second); });
    const Merge both(base, without, relayed);
    const auto open = both.resolve();
    const auto* gone = find(both, RecordKind::Line);
    const auto* relay = find(both, RecordKind::RelayGroup);
    VAIL_CHECK(open.open == 1 && gone && relay && !gone->asks && open.taken[index(both, gone)].open && !open.taken[index(both, gone)].because.empty());
    const auto neither = both.resolve({{gone->id, Side::Mine}});
    VAIL_CHECK(neither.open == 0 && equal(neither.study, without) && neither.taken[index(both, relay)].follows);
    const auto kept = both.resolve({{gone->id, Side::Theirs}});
    VAIL_CHECK(kept.open == 0 && has(kept.study, line) && kept.study.relay_groups.size() == relayed.relay_groups.size());

    // A deleted bus takes everything on it along. Keeping one of these brings back the bus, without another question.
    const Study no_bus = edited(base, [](Study& s) { edit::remove(s, {{Kind::Bus, 3}}); });
    const Study more_load = edited(base, [](Study& s) { for (auto& l : s.network.loads_mut()) if (l.bus_id == 3) l.p_mw = 500; });
    const Merge bus(base, no_bus, more_load);
    VAIL_CHECK(bus.resolve().open == 1);
    const auto* load = find(bus, RecordKind::Load);
    const auto back = bus.resolve({{load->id, Side::Theirs}});
    VAIL_CHECK(back.open == 0 && has(back.study, {Kind::Bus, 3}) && !has(back.study, {Kind::Line, 1}));
    VAIL_CHECK(equal(bus.resolve({{load->id, Side::Mine}}).study, no_bus));

    // A relay group keeps all of its parts, also if only one was worked on.
    const int id = base.relay_groups[0].id;
    const Study no_relay = edited(base, [&](Study& s) { edit::remove_relay(s.relay_groups, id); study::forget_missing_relays(s); });
    const Study set = edited(base, [](Study& s) { s.relay_groups[0].distance_zones[0].reach_ohms = 9; });
    const Merge group(base, no_relay, set);
    const auto* rg = find(group, RecordKind::RelayGroup);
    VAIL_CHECK(rg && rg->asks && group.resolve().open == 1 && rg->values.size() == 1);
    VAIL_CHECK(equal(group.resolve({{rg->id, Side::Theirs}}).study, set) && equal(group.resolve({{rg->id, Side::Mine}}).study, no_relay));

    // A contingency can do without one of its outages. It stays.
    const Study outage = edited(base, [&](Study& s) {
        study::Contingency c;
        c.id = 2;
        c.study_id = 1;
        c.name = "Two out";
        c.outages = {line, {Kind::Line, 1}};
        s.cases.contingencies.push_back(c);
    });
    const Merge out(base, outage, without);
    gone = find(out, RecordKind::Line);
    VAIL_CHECK(out.resolve().open == 1 && out.resolve().taken[index(out, gone)].open);
    const auto shorter = out.resolve({{gone->id, Side::Theirs}}).study;
    VAIL_CHECK(!has(shorter, line) && shorter.cases.contingencies.size() == 2 && shorter.cases.contingencies[1].outages == (std::vector<Ref>{{Kind::Line, 1}}));
}

void test_adding() {
    const Study base = sample();
    const auto with_line = [&](const char* name, Real x) {
        return edited(base, [&](Study& s) {
            TransmissionLine l = edit::blank_line();
            l.name = name;
            l.bus_from = 2;
            l.bus_to = 3;
            l.x1_pu = x;
            (void)s.network.add_line(l);
        });
    };
    // Both new lines got the same number. They are two lines.
    const Study mine = with_line("M", 0.1), theirs = with_line("T", 0.2);
    const int number = mine.network.lines().back().id;
    VAIL_CHECK(theirs.network.lines().back().id == number);
    const Merge m(base, mine, theirs);
    const auto r = m.resolve();
    VAIL_CHECK(r.open == 0 && r.study.network.lines().size() == base.network.lines().size() + 2 && r.notes.empty());
    for (const auto& l : r.study.network.lines()) VAIL_CHECK(l.name != "T" || l.id == number); // theirs is in a file already
    VAIL_CHECK(Merge(base, with_line("Same", 0.1), with_line("Same", 0.1)).resolve().notes.size() == 1);
    // Left out
    const auto only = std::find_if(m.decisions().begin(), m.decisions().end(), [](const auto& d) { return d.name == "T"; });
    VAIL_CHECK(equal(m.resolve({{only->id, Side::Mine}}).study, mine));

    // Both added a bus with the same number, and equipment on it.
    const auto with_bus = [&](const char* name) {
        return edited(base, [&](Study& s) {
            Bus b;
            b.id = 70;
            b.name = name;
            b.base_kv = 138;
            s.network.add_bus(b);
            Load l;
            l.id = 70;
            l.bus_id = 70;
            l.name = std::string("Load ") + name;
            s.network.loads_mut().push_back(l);
        });
    };
    const Study my_bus = with_bus("M");
    const Merge buses(base, my_bus, with_bus("T"));
    const auto b = buses.resolve();
    VAIL_CHECK(b.open == 0);
    for (const auto& l : b.study.network.loads()) {
        if (l.name.starts_with("Load ")) VAIL_CHECK(b.study.network.buses()[*b.study.network.bus_index(l.bus_id)].name == l.name.substr(5));
    }
    VAIL_CHECK(std::any_of(b.notes.begin(), b.notes.end(), [](const auto& n) { return n.find("71") != std::string::npos; }));
    const auto at_home = Merge(base, my_bus, with_bus("T"), Side::Mine).resolve();
    VAIL_CHECK(at_home.study.network.buses()[*at_home.study.network.bus_index(70)].name == "M" && at_home.notes.front().find("T") != std::string::npos);
    // Leaving out their bus leaves out what is on it.
    const auto their_bus = std::find_if(buses.decisions().begin(), buses.decisions().end(), [](const auto& d) { return d.name == "70 T" && d.kind == RecordKind::Bus; });
    VAIL_CHECK(their_bus != buses.decisions().end());
    VAIL_CHECK(equal(buses.resolve({{their_bus->id, Side::Mine}}).study, my_bus));

    // Two new elements with one name in one relay
    const auto with_element = [&](Real pickup) {
        return edited(base, [&](Study& s) {
            auto e = edit::blank_overcurrent(s.network, s.relay_groups[0]);
            e.id = "51X";
            e.pickup_sec_amps = pickup;
            s.relay_groups[0].oc_elements.push_back(e);
            s.relay_groups[0].distance_zones[0].enabled_by = {"51X"};
        });
    };
    const auto elements = Merge(base, with_element(1), with_element(2)).resolve();
    sound(elements.study);
    VAIL_CHECK(elements.notes.size() == 1 && elements.study.relay_groups[0].oc_elements.size() == base.relay_groups[0].oc_elements.size() + 2);

    // Both renumbered one bus.
    const auto renumbered = [&](int to) { return edited(base, [&](Study& s) { (void)edit::renumber_bus(s, 3, to); }); };
    const Merge numbers(base, renumbered(30), renumbered(40));
    const auto* n = find(numbers, RecordKind::Bus, "Number");
    VAIL_CHECK(n && n->asks && numbers.resolve().open == 1);
    VAIL_CHECK(equal(numbers.resolve({{n->id, Side::Mine}}).study, renumbered(30)) && equal(numbers.resolve({{n->id, Side::Theirs}}).study, renumbered(40)));
}

void test_searches() {
    // If both searched for the worst cases of a pair, what was found comes from one of them.
    const Study base = sample();
    const auto key = study::pairs_of(base)[0].settings.key();
    const auto searched = [&](const char* what, int count) {
        return edited(base, [&](Study& s) {
            auto& p = study::settings_for(s.cases, key);
            p.searched = what;
            for (int i = 0; i < count; ++i) {
                study::PairCase c;
                c.id = i + 1;
                c.pair_id = p.id;
                c.check = {"E" + std::to_string(i), what};
                c.bus_id = 3;
                s.cases.pair_cases.push_back(c);
            }
        });
    };
    const auto r = Merge(base, searched("a", 3), searched("b", 2)).resolve();
    VAIL_CHECK(r.open == 0 && r.study.cases.pair_cases.size() == 2 && r.study.cases.pairs.size() == 1 && r.study.cases.pairs[0].searched == "b");
    VAIL_CHECK(Merge(base, searched("a", 3), base).resolve().study.cases.pair_cases.size() == 3);
}

Choices swapped(const Choices& c) {
    Choices out;
    for (const auto& [id, side] : c) out[id] = side == Side::Mine ? Side::Theirs : Side::Mine;
    return out;
}

void test_random_edits() {
    std::mt19937 random(11);
    std::size_t asked = 0, followed = 0, plain = 0;
    for (int round = 0; round < 600; ++round) {
        Study base = sample();
        for (int i = 0; i < round % 3; ++i) change_something(base, random);
        Study mine = base, theirs = base;
        for (int i = 0; i < 1 + round % 5; ++i) change_something(mine, random);
        for (int i = 0; i < 1 + round % 4; ++i) change_something(theirs, random);

        // One side alone
        VAIL_CHECK(equal(Merge(base, mine, base).resolve().study, mine));
        VAIL_CHECK(equal(Merge(base, base, theirs).resolve().study, theirs));
        const Merge twice(base, mine, mine);
        if (twice.resolve().open) show(twice, twice.resolve());
        VAIL_CHECK(twice.resolve().open == 0 && equal(twice.resolve().study, mine));

        const Merge m(base, mine, theirs);
        Choices choices;
        if (round % 3 == 0) { // some things left out or preferred without being asked
            for (const auto& d : m.decisions()) if (!d.both && random() % 4 == 0) choices[d.id] = random() % 2 ? Side::Mine : Side::Theirs;
        }
        auto r = m.resolve(choices);
        sound(r.study); // also while something is open
        for (std::size_t left = 1000; r.open > 0; --left) {
            VAIL_CHECK(left > 0);
            for (std::size_t i = 0; i < r.taken.size(); ++i) {
                if (!r.taken[i].open) continue;
                VAIL_CHECK(!choices.contains(m.decisions()[i].id)); // nobody is asked twice
                choices[m.decisions()[i].id] = random() % 2 ? Side::Mine : Side::Theirs;
                ++asked;
                break;
            }
            r = m.resolve(choices);
            sound(r.study);
        }

        // Every decision shows in the result, unless it went with another one.
        const auto mine_now = compare(mine, r.study), theirs_now = compare(theirs, r.study);
        for (std::size_t i = 0; i < r.taken.size(); ++i) {
            const auto& d = m.decisions()[i];
            followed += r.taken[i].follows;
            if (r.taken[i].follows || d.system || !d.label.empty() || d.both || d.kind >= RecordKind::Pair) continue;
            const auto& from = r.taken[i].side == Side::Mine ? mine_now : theirs_now;
            const bool as_chosen = std::none_of(from.items.begin(), from.items.end(), [&d](const auto& c) { return c.kind == d.kind && c.key == d.key && c.what != What::Changed; });
            if (!as_chosen) {
                show(m, r);
                std::cerr << "round " << round << ": " << d.name << "\n";
            }
            VAIL_CHECK(as_chosen);
            ++plain;
        }

        // With the same home, it is the very same study.
        VAIL_CHECK(equal(Merge(base, theirs, mine, Side::Mine).resolve(swapped(choices)).study, r.study));

        // It doesn't matter who reviews, apart from numbers, names that had to differ, orders, and places.
        const Merge turned(base, theirs, mine);
        const auto other = turned.resolve(swapped(choices));
        if (other.open) show(m, r), std::cerr << "the other way round\n", show(turned, other);
        VAIL_CHECK(other.open == 0);
        for (const auto& c : compare(r.study, other.study).items) {
            if (c.topic() != Topic::Model) continue;
            VAIL_CHECK(c.what == What::Changed);
            for (const auto& f : c.fields) {
                const bool may_differ = f.topic != Topic::Model || f.field == "number" || f.field.ends_with(".order") || f.field == "id" || f.field == "trips" || f.field == "enabled_by";
                if (!may_differ) {
                    show(m, r);
                    std::cerr << "the other way round\n";
                    show(turned, other);
                }
                if (!may_differ) throw std::runtime_error("Round " + std::to_string(round) + ": " + kind_text(c.kind) + " " + c.name + " " + f.field + ": " + f.before_text + " / " + f.after_text);
            }
        }

        // Reviewing again with nothing new finds nothing to ask, and changes nothing.
        const auto again = Merge(theirs, r.study, theirs).resolve();
        VAIL_CHECK(again.open == 0 && equal(again.study, r.study));
    }
    VAIL_CHECK(asked > 100 && followed > 100 && plain > 1000);
}

} // namespace

void run_merge_tests() {
    test_values();
    test_deleting();
    test_adding();
    test_searches();
    test_random_edits();
}

} // namespace vail::tests
