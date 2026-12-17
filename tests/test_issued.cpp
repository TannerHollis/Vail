#include "random_edits.hpp"
#include "test_harness.hpp"

#include <vail/core/benchmarks.hpp>
#include <vail/edit/records.hpp>
#include <vail/edit/study_edit.hpp>
#include <vail/io/model_io.hpp>
#include <vail/project/issued.hpp>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <random>
#include <string>

namespace vail::tests {

namespace fs = std::filesystem;
using namespace vail::project;
using io::JsonModelIO;
using State = ResultLine::State;
using About = ResultLine::About;

namespace {

struct Folder {
    Folder() : path(fs::temp_directory_path() / ("vail-issued-" + new_identity().text)) { fs::create_directories(path); }
    ~Folder() {
        std::error_code ec;
        fs::remove_all(path, ec);
    }
    [[nodiscard]] std::string file(const std::string& name) const { return (path / name).string(); }
    fs::path path;
};

std::string reason(const std::function<void()>& what) {
    try {
        what();
    } catch (const std::runtime_error& e) {
        return e.what();
    }
    return {};
}

void search(Study& s) {
    const auto found = study::find_worst(s, study::pairs_of(s));
    for (const auto& f : found) study::store_worst(s, f);
    std::vector<int> relays;
    for (const auto& r : s.relay_groups) relays.push_back(r.id);
    for (const auto& f : study::find_coverage(s, relays)) {
        if (f.problem.empty()) study::store_coverage(s, f);
    }
}

/// The 6-bus sample with one study of each type, searched and accepted.
Study finished() {
    Study s{benchmarks::create_aspen_benchmark_6bus(), benchmarks::create_aspen_benchmark_relays(), {}};
    study::CaseStudy relays, flows;
    relays.id = 1;
    relays.name = "Line 1 upgrade";
    for (const auto& rg : s.relay_groups) relays.terminals.push_back({rg.branch, rg.end});
    flows.id = 2;
    flows.name = "Summer";
    flows.type = study::StudyType::PowerFlow;
    s.cases.studies = {relays, flows};
    study::Contingency normal, out;
    normal.id = 1;
    normal.name = "Normal";
    out.id = 2;
    out.name = "Line 2 out";
    out.outages = {{Kind::Line, 2}};
    normal.study_id = out.study_id = 2;
    s.cases.contingencies = {normal, out};
    search(s);
    study::accept(s.cases, study::evaluate(s));
    edit::settle_identities(s);
    return s;
}

std::string text_of(const study::StudyResults& r) {
    std::string out;
    io::json::write(out, JsonModelIO::results_to_json(r));
    return out;
}

std::string read(const std::string& path) { return read_model(path).text; }

void overwrite(const std::string& path, const std::string& bytes) {
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out << bytes;
}

void files() {
    const Folder folder;
    const Study s = finished();
    const auto results = study::evaluate(s);
    VAIL_CHECK(issue_warnings(s, results).empty());
    const auto saved = save_version(folder.file("North.vail"), s, nullptr, nullptr, false);
    const History h(saved.text);
    const std::string path = folder.file("North - issued.vail");
    issue_version(path, h.versions().front(), h.text(), results);

    // The file has the study, the results, and which version it was.
    const std::string text = read(path);
    const auto issued = issued_of(text);
    VAIL_CHECK(issued && issued->intact && issued->vail == program_version() && !issued->at.empty() && issued->by == user_name());
    VAIL_CHECK(text_of(issued->results) == text_of(results) && !issued->results.pairs.empty() && !issued->results.coverage.empty() && issued->results.flows.size() == 2);
    VAIL_CHECK(JsonModelIO::to_json_string(JsonModelIO::from_json_string(text)) == h.text());
    VAIL_CHECK(stamp_of(text).id == h.versions().front().stamp.id && !stamp_of(text).exported.empty());
    VAIL_CHECK(text.find("\"history\"") == std::string::npos && History(text).text() == h.text());
    VAIL_CHECK(!issued_of(saved.text));

    // It stays as it is, whatever someone wants to write there.
    VAIL_CHECK(reason([&] { issue_version(path, h.versions().front(), h.text(), results); }).find("issued study") != std::string::npos);
    VAIL_CHECK(!reason([&] { export_version(path, h.versions().front(), h.text()); }).empty());
    VAIL_CHECK(!reason([&] { save_version(path, s, &saved, &s, false); }).empty());
    const auto opened = read_model(path);
    VAIL_CHECK(!reason([&] { save_version(path, s, &opened, &s, true); }).empty() && read(path) == text);

    // Work goes on in another file, which is no issued study. Its changes can still go back.
    Study next = s;
    next.network.lines_mut().front().x1_pu *= 1.1;
    const auto copy = save_version(folder.file("Next.vail"), next, &opened, &s, false);
    VAIL_CHECK(!issued_of(copy.text) && common_version(History(copy.text), h)->stamp.id == h.versions().front().stamp.id);

    // Changed afterwards, also by a program that only changes the ends of the lines.
    std::string windows;
    for (const char c : text) windows += c == '\n' ? "\r\n" : std::string(1, c);
    VAIL_CHECK(issued_of(windows)->intact);
    std::string other = text;
    const auto x = other.find("\"x1_pu\": ");
    const auto digit = x == std::string::npos ? other.find("\"x1_pu\":") + 8 : x + 9;
    other[digit] = other[digit] == '9' ? '8' : '9';
    VAIL_CHECK(!issued_of(other)->intact);
    other = text;
    other[text.find("\"margin\":") + 9] = '7';
    VAIL_CHECK(!issued_of(other)->intact);

    // Cut off: the study opens, or the file says what is wrong. The results are never wrong in silence.
    const auto start = text.find("\n  \"issued\"");
    for (std::size_t at = start + 16; at < text.size(); at += 997) {
        const std::string part = text.substr(0, at);
        VAIL_CHECK(JsonModelIO::to_json_string(JsonModelIO::from_json_string(part)) == h.text());
        VAIL_CHECK(!reason([&] { (void)issued_of(part); }).empty());
    }
    overwrite(path, text.substr(0, start + 2000));
    VAIL_CHECK(!reason([&] { export_version(path, h.versions().front(), h.text()); }).empty()); // still no file to write over

    VAIL_CHECK(!reason([&] { issue_version(folder.file("Empty.vail"), h.versions().front(), h.text(), {}); }).empty());
}

void warnings() {
    Study s = finished();
    s.network.generators_mut().front().xd_sub_pu *= 2.0;
    auto found = issue_warnings(s, study::evaluate(s));
    VAIL_CHECK(found.size() == 2 && found[0].starts_with("The model changed since the search") && found[1].starts_with("Nobody accepted"));
    s.cases.pairs.clear();
    s.cases.pair_cases.clear();
    s.cases.coverage.clear();
    found = issue_warnings(s, study::evaluate(s));
    VAIL_CHECK(!found.empty() && found[0].starts_with("The worst cases were never searched"));
}

void the_same() {
    const Study s = finished();
    const auto results = study::evaluate(s);
    const auto lines = lines_of(s, results);
    const auto check = check_issued(s, results, s);
    VAIL_CHECK(check && check->same() && !check->search_again && !check->searched && check->lines.size() == lines.size());
    for (std::size_t i = 0; i < lines.size(); ++i) {
        VAIL_CHECK(!lines[i].was.empty() && lines[i].now.empty() && check->lines[i].was == lines[i].was && check->lines[i].now == lines[i].was);
        VAIL_CHECK(check->lines[i].place == lines[i].place);
    }
    for (const auto about : {About::PowerFlow, About::Pair, About::Coverage}) {
        VAIL_CHECK(std::any_of(lines.begin(), lines.end(), [about](const auto& l) { return l.about == about; }));
    }
    const auto again = check_issued(s, results, s, true);
    VAIL_CHECK(again && again->same() && again->searched);

    // Other numbers and other names in today's model, but the same equipment.
    Study other = s;
    other.cases = {};
    const auto& first = other.relay_groups.front();
    const std::string a = first.distance_zones.empty() ? first.oc_elements.front().id : first.distance_zones.front().id;
    study::rename_element(other, first.id, a, "Renamed");
    std::map<edit::RecordKind, std::map<int, int>> numbers;
    for (const auto& b : other.network.buses()) numbers[RecordKind::Bus][b.id] = 1000 - b.id;
    for (const auto& l : other.network.lines()) numbers[RecordKind::Line][l.id] = static_cast<int>(other.network.lines().size()) + 1 - l.id;
    for (const auto& r : other.relay_groups) numbers[RecordKind::RelayGroup][r.id] = r.id + 50;
    edit::renumber(other, numbers);
    const auto moved = check_issued(s, results, other);
    VAIL_CHECK(moved && moved->lines.size() == lines.size());
    for (std::size_t i = 0; i < lines.size(); ++i) {
        if (moved->lines[i].state != State::Same) std::cout << moved->lines[i].subject << " / " << moved->lines[i].item << ": " << moved->lines[i].was << " -> " << moved->lines[i].now << "\n";
        VAIL_CHECK(moved->lines[i].state == State::Same && moved->lines[i].place == lines[i].place);
    }

    study::Progress stopped;
    stopped.stop = true;
    VAIL_CHECK(!check_issued(s, results, s, true, &stopped));
}

void another_model() {
    const Study s = finished();
    const auto results = study::evaluate(s);

    // A weaker source: what the check says has to be what solving the cases by hand gives.
    Study weaker = s;
    for (auto& g : weaker.network.generators_mut()) g.xd_sub_pu *= 1.6, g.x2_pu *= 1.6;
    const auto check = check_issued(s, results, weaker);
    const auto by_hand = study::evaluate(weaker);
    VAIL_CHECK(check && !check->same() && check->search_again);
    std::size_t changed = 0, pairs = 0;
    for (const auto& p : by_hand.pairs) for (const auto& c : p.cases) changed += !c.changes.empty();
    for (const auto& l : check->lines) pairs += l.about == About::Pair && l.state != State::Same;
    VAIL_CHECK(changed > 0 && pairs == changed);
    for (const auto& l : check->lines) {
        VAIL_CHECK(l.state != State::Gone && l.state != State::New);
        if (l.state == State::Worse) VAIL_CHECK(l.now_bad && !l.was_bad);
    }

    // Searching again finds what a search in that model finds.
    const auto searched = check_issued(s, results, weaker, true);
    Study fresh = weaker;
    search(fresh);
    const auto expected = lines_of(fresh, study::evaluate(fresh));
    VAIL_CHECK(searched && searched->searched && !searched->search_again);
    std::size_t found = 0;
    for (const auto& l : searched->lines) {
        for (const auto& n : l.notes) {
            if (!n.starts_with("Now with ")) continue;
            VAIL_CHECK(std::any_of(expected.begin(), expected.end(), [&](const auto& e) { return e.item == l.item && e.was == l.now && n == "Now with " + e.conditions + "."; }));
        }
        if (l.state == State::Gone) continue;
        ++found;
        VAIL_CHECK(std::any_of(expected.begin(), expected.end(), [&l](const auto& e) { return e.subject == l.subject && e.item == l.item && e.was == l.now; }));
    }
    VAIL_CHECK(found == expected.size());

    // Without a line: its cases are gone, with the reason, and everything else is still checked.
    Study less = s;
    const std::string name = study::name_of(less.network, {Kind::Line, 2});
    edit::remove(less, {{Kind::Line, 2}});
    study::forget_missing_relays(less);
    less.cases = {};
    const auto without = check_issued(s, results, less);
    VAIL_CHECK(without && without->count(State::Gone) > 0 && without->count(State::Gone) < without->lines.size());
    const auto out = std::find_if(without->lines.begin(), without->lines.end(), [](const auto& l) { return l.item == "Line 2 out"; });
    VAIL_CHECK(out->state == State::Gone && out->notes.front() == name + " is no longer in the model.");
    for (const auto& l : without->lines) VAIL_CHECK(l.state != State::Gone || (!l.notes.empty() && !l.was.empty() && l.now.empty()));

    // The relay settings are those of the model.
    Study slower = s;
    for (auto& rg : slower.relay_groups) for (auto& z : rg.distance_zones) z.delay_sec = 0.0;
    const auto faster = check_issued(s, results, slower);
    VAIL_CHECK(faster && faster->count(State::Worse) > 0);
}

/// Whatever happened to the model, every issued result gets an answer.
void any_model() {
    const Study s = finished();
    const auto results = study::evaluate(s);
    const auto lines = lines_of(s, results);
    for (unsigned seed = 1; seed <= 40; ++seed) {
        std::mt19937 random(seed);
        Study other = s;
        for (int i = 0; i < 12; ++i) change_something(other, random);
        const auto check = check_issued(s, results, other);
        VAIL_CHECK(check.has_value());
        const auto old = static_cast<std::size_t>(std::count_if(check->lines.begin(), check->lines.end(), [](const auto& l) { return !l.was.empty(); }));
        VAIL_CHECK(old <= lines.size() && old + 12 >= lines.size()); // only those that said nothing yet can make way for new ones
        for (const auto& l : check->lines) {
            VAIL_CHECK(l.state == State::Gone ? l.now.empty() && !l.notes.empty() : !l.now.empty());
            VAIL_CHECK(l.place.id == 0 || edit::exists(s.network, l.place));
        }
    }
}

} // namespace

void run_issued_tests() {
    files();
    warnings();
    the_same();
    another_model();
    any_model();
}

} // namespace vail::tests
