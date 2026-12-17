#include "random_edits.hpp"
#include "test_harness.hpp"

#include "../src/project/delta.hpp"

#include <vail/edit/records.hpp>
#include <vail/edit/relay_edit.hpp>
#include <vail/edit/study_edit.hpp>
#include <vail/io/model_io.hpp>
#include <vail/project/history.hpp>
#include <vail/project/merge.hpp>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <random>
#include <string>
#include <vector>

namespace vail::tests {

namespace fs = std::filesystem;
using namespace vail::project;
using io::JsonModelIO;

namespace {

struct Folder {
    Folder() : path(fs::temp_directory_path() / ("vail-history-" + new_identity().text)) { fs::create_directories(path); }
    ~Folder() {
        std::error_code ec;
        fs::remove_all(path, ec);
    }
    [[nodiscard]] std::string file(const std::string& name) const { return (path / name).string(); }
    fs::path path;
};

bool fails(const std::function<void()>& what) {
    try {
        what();
    } catch (const std::runtime_error&) {
        return true;
    }
    return false;
}

void overwrite(const std::string& path, const std::string& bytes) {
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out << bytes;
}

/// Someone at work in one file.
struct Person {
    std::string path;
    ModelText file;
    Study shown; // what the file had
    Study study;
    Pending pending;

    explicit Person(std::string p) : path(std::move(p)) { open(); }
    Person(std::string p, Study s) : path(std::move(p)), study(std::move(s)) {
        edit::settle_identities(study);
        file = save_version(path, study, nullptr, nullptr, false);
        shown = study;
    }
    void open() {
        file = read_model(path);
        study = JsonModelIO::from_json_string(file.text);
        shown = study;
    }
    void save() {
        edit::settle_identities(study);
        file = save_version(path, study, &file, &shown, true, pending);
        shown = study;
        pending = {};
    }
    void save_as(const std::string& other) {
        edit::settle_identities(study);
        file = save_version(other, study, &file, &shown, false, pending);
        path = other;
        shown = study;
        pending = {};
    }
    [[nodiscard]] History history() const { return History(file.text); }
    [[nodiscard]] std::string text() const { return JsonModelIO::to_json_string(study); }
};

void test_differences() {
    std::mt19937 random(5);
    const auto there_and_back = [](const std::string& a, const std::string& b) { return restore(a, from_base64(to_base64(difference(a, b)))) == b; };
    VAIL_CHECK(there_and_back("", "") && there_and_back("", "a") && there_and_back("abc", "") && there_and_back("", std::string(100000, 'x')));
    for (int round = 0; round < 400; ++round) {
        // Few letters, so that there is much to find, and all bytes, so that none is special.
        const int letters = round % 2 ? 3 : 256;
        const auto some = [&](std::size_t n) {
            std::string s;
            for (std::size_t i = 0; i < n; ++i) s += static_cast<char>(random() % static_cast<unsigned>(letters));
            return s;
        };
        const std::string a = some(random() % 3000);
        std::string b = a;
        for (int i = static_cast<int>(random() % 5); i > 0; --i) {
            const auto at = random() % (b.size() + 1);
            if (random() % 2) b.insert(at, some(random() % 40));
            else b.erase(at, random() % 200);
        }
        VAIL_CHECK(there_and_back(a, b) && there_and_back("", b));
        // Damaged bytes give an error or another text, and never more than that.
        std::string d = difference(a, b);
        d[random() % d.size()] ^= static_cast<char>(1 + random() % 255);
        try {
            (void)restore(a, d);
        } catch (const std::runtime_error&) {
        }
        (void)fails([&] { (void)restore(a, std::string_view(d).substr(0, random() % d.size())); });
    }
    const std::string text = JsonModelIO::to_json_string(sample());
    std::string other = text;
    other.replace(other.find("0.08"), 4, "0.09");
    VAIL_CHECK(difference(text, other).size() < 40 && difference("", text).size() < text.size() / 2);
    VAIL_CHECK(fails([] { (void)from_base64("abc"); }) && fails([] { (void)from_base64("ab\n="); }));
}

void test_every_version() {
    const Folder folder;
    std::mt19937 random(21);
    Person ana(folder.file("north.vail"), sample());
    std::vector<std::string> saved{ana.text()};
    VAIL_CHECK(ana.history().versions().size() == 1 && ana.history().versions()[0].what.empty());
    for (int i = 0; i < 150; ++i) {
        for (int n = static_cast<int>(random() % 3); n >= 0; --n) change_something(ana.study, random);
        ana.save();
        if (ana.text() != saved.back()) saved.push_back(ana.text());
        if (i % 10 == 0) ana.open();
    }
    const History h = ana.history();
    VAIL_CHECK(h.versions().size() == saved.size() && h.damaged() == 0);
    std::size_t whole = 0;
    for (std::size_t i = 0; i < saved.size(); ++i) {
        VAIL_CHECK(h.text_of(i) == saved[saved.size() - 1 - i]);
        whole += h.versions()[i].whole;
        if (i + 1 < saved.size() && h.versions()[i].what.empty()) std::cerr << "no words for version " << i << "\n";
        VAIL_CHECK(i + 1 == saved.size() || !h.versions()[i].what.empty());
    }
    VAIL_CHECK(whole > 0 && whole < saved.size() / 5);
    VAIL_CHECK(read_model(ana.path).text.size() < saved.back().size() * 4);

    // Nothing new, so no version, and the file isn't even touched.
    const auto before = read_model(ana.path).state;
    ana.save();
    VAIL_CHECK(read_model(ana.path).state.modified == before.modified && ana.history().versions().size() == saved.size());
    // A gone file is written again.
    fs::remove(ana.path);
    ana.save();
    VAIL_CHECK(read_model(ana.path).text == ana.file.text);

    // Any reader finds the study, and the file stays JSON.
    VAIL_CHECK(JsonModelIO::to_json_string(JsonModelIO::load_file(ana.path)) == ana.text());
    (void)io::json::parse(ana.file.text);

    // Going back is a new version on top.
    ana.study = JsonModelIO::from_json_string(h.text_of(h.versions().size() - 1));
    ana.save();
    VAIL_CHECK(ana.history().versions().size() == saved.size() + 1 && ana.text() == saved.front());
}

void test_names_and_files_from_before() {
    const Folder folder;
    const std::string path = folder.file("north.vail");
    // Without a history, and without even a stamp.
    Study s = sample();
    edit::settle_identities(s);
    for (const bool stamped : {false, true}) {
        const std::string text = JsonModelIO::to_json_string(s);
        if (stamped) save_model(path, text);
        else overwrite(path, text);
        Person ana(path);
        VAIL_CHECK(ana.history().versions().size() == (stamped ? 1u : 0u));
        ana.study.network.loads_mut()[0].p_mw += 5.0;
        ana.save();
        const auto h = ana.history();
        VAIL_CHECK(h.versions().size() == 2 && h.text_of(1) == text && h.versions()[0].what.find("Load ") == 0);

        // A name changes no version, and doesn't get into the way of someone who saves.
        Person ben(path);
        ana.pending.names[h.versions()[1].stamp.id] = "As sent \"out\"\nin May";
        ana.save();
        VAIL_CHECK(ana.history().versions().size() == 2 && ana.history().versions()[1].name == "As sent \"out\"\nin May" && ana.history().versions()[0].stamp.id == h.versions()[0].stamp.id);
        ben.study.network.loads_mut()[0].p_mw += 5.0;
        ben.save();
        VAIL_CHECK(ben.history().versions().size() == 3 && ben.history().versions()[2].name == "As sent \"out\"\nin May");
        // Another version does.
        ana.study.network.loads_mut()[0].p_mw += 1.0;
        VAIL_CHECK(fails([&] { ana.save(); }));
        // So does a file that was changed by hand under the same version.
        Person eve(path);
        std::string by_hand = read_model(path).text;
        by_hand.replace(by_hand.find("\"p_mw\": ") + 8, 1, "9");
        overwrite(path, by_hand);
        eve.study.network.loads_mut()[0].p_mw += 1.0;
        VAIL_CHECK(fails([&] { eve.save(); }) && read_model(path).text == by_hand);
    }
}

void test_damage() {
    const Folder folder;
    std::mt19937 random(8);
    Person ana(folder.file("north.vail"), sample());
    std::vector<std::string> saved{ana.text()};
    for (int i = 0; i < 12; ++i) {
        ana.study.network.loads_mut()[0].p_mw += 1.0;
        if (i == 5) change_something(ana.study, random);
        ana.save();
        saved.push_back(ana.text());
    }
    std::reverse(saved.begin(), saved.end());
    const std::string file = ana.file.text;
    const auto history = file.find("\n  \"history\": [");
    VAIL_CHECK(history != std::string::npos);
    const auto never_wrong = [&](const std::string& damaged) {
        const History h(damaged);
        std::size_t good = 0;
        for (std::size_t i = 1; i < h.versions().size(); ++i) {
            try {
                const auto text = h.text_of(i);
                VAIL_CHECK(std::find(saved.begin(), saved.end(), text) != saved.end());
                ++good;
            } catch (const std::runtime_error&) {
            }
        }
        return good;
    };
    VAIL_CHECK(never_wrong(file) == 12);
    // Cut off in the history: the study opens, with the newer ones of its versions. Cut off before that: an error, and no wrong study.
    for (std::size_t cut = history + 20; cut < file.size(); cut += 1 + random() % 300) {
        const std::string part = file.substr(0, cut);
        VAIL_CHECK(JsonModelIO::to_json_string(JsonModelIO::from_json_string(part)) == saved[0]);
        (void)never_wrong(part);
    }
    VAIL_CHECK(never_wrong(file.substr(0, file.size() - 100)) >= 10);
    for (std::size_t cut = 0; cut < history; cut += 1 + random() % 2000) VAIL_CHECK(fails([&] { (void)JsonModelIO::from_json_string(file.substr(0, cut)); }));
    // Changed anywhere in the history.
    for (int i = 0; i < 150; ++i) {
        std::string other = file;
        other[history + 20 + random() % (file.size() - history - 20)] = static_cast<char>(random() % 256);
        VAIL_CHECK(JsonModelIO::to_json_string(JsonModelIO::from_json_string(other)) == saved[0]);
        (void)never_wrong(other);
    }
    // It can still be saved, and keeps what can be read.
    overwrite(ana.path, file.substr(0, file.size() - 100));
    Person ben(ana.path);
    ben.study.network.loads_mut()[0].p_mw += 1.0;
    ben.save();
    (void)io::json::parse(ben.file.text);
    VAIL_CHECK(ben.history().damaged() == 0 && ben.history().text_of(1) == saved[0] && ben.history().text_of(5) == saved[4]);
    // Programs that change the ends of the lines do no harm.
    std::string windows;
    for (const char c : file) windows += c == '\n' ? std::string("\r\n") : std::string(1, c);
    VAIL_CHECK(never_wrong(windows) == 12 && JsonModelIO::to_json_string(JsonModelIO::from_json_string(windows)) == saved[0]);
}

void test_clearing() {
    const Folder folder;
    Person ana(folder.file("north.vail"), sample());
    const auto change = [](Person& p) {
        p.study.network.loads_mut()[0].p_mw += 1.0;
        p.save();
    };
    ana.study.network.loads_mut()[0].name = "SECRET SITE";
    ana.save();
    const auto first = ana.history().versions().back().stamp.at;
    ana.study.network.loads_mut()[0].name = "L";
    for (int i = 0; i < 5; ++i) change(ana);
    const auto old = ana.history();
    Person copy(ana.path);
    copy.save_as(folder.file("copy.vail"));
    ana.pending.clear = true;
    ana.save(); // also without another change
    auto h = ana.history();
    VAIL_CHECK(h.versions().size() == 2 && h.versions()[1].is_clearing() && h.versions()[1].cleared == 7 && h.versions()[1].since == first && h.versions()[1].stamp.by == user_name());
    const std::string bytes = read_model(ana.path).text;
    VAIL_CHECK(bytes.find("SECRET") == std::string::npos);
    for (const auto& v : old.versions()) VAIL_CHECK(bytes.find(v.stamp.id) == std::string::npos);
    VAIL_CHECK(fails([&] { (void)h.text_of(1); }) && !common_version(h, copy.history()));
    // The line stays with more versions, and when it happens again.
    change(ana);
    change(ana);
    ana.pending.clear = true;
    change(ana);
    h = ana.history();
    VAIL_CHECK(h.versions().size() == 3 && h.versions()[1].cleared == 3 && h.versions()[2].cleared == 7 && h.text() == ana.text());
}

void test_export() {
    const Folder folder;
    Person ana(folder.file("north.vail"), sample());
    ana.study.network.loads_mut()[0].p_mw += 1.0;
    ana.save();
    const auto h = ana.history();
    const std::string out = folder.file("sent.vail");
    export_version(out, h.versions()[1], h.text_of(1));
    const auto sent = read_model(out);
    VAIL_CHECK(!sent.state.stamp.exported.empty() && sent.state.stamp.id == h.versions()[1].stamp.id && sent.text.find("history") == std::string::npos);
    VAIL_CHECK(glance(out).stamp == sent.state.stamp);
    // It stays as it is. A copy of it can be worked on, and its changes can come back.
    Person ben(out);
    ben.study.network.loads_mut()[1].p_mw += 7.0;
    VAIL_CHECK(fails([&] { ben.save(); }) && read_model(out).text == sent.text);
    ben.save_as(folder.file("back.vail"));
    VAIL_CHECK(ben.file.state.stamp.exported.empty() && ben.history().versions().size() == 2);
    const auto common = common_version(ana.history(), ben.history());
    VAIL_CHECK(common && common->text == h.text_of(1));
}

/// Two files with the same start change separately, and bring their changes over now and then, however they are called or moved.
void test_common_versions() {
    const Folder folder;
    Person north(folder.file("North.vail"), sample());
    const std::string start = north.text();
    Person copy(north.path);
    copy.save_as(folder.file("North - Line 5.vail")); // nothing changed, so it is the same version
    VAIL_CHECK(copy.file.state.stamp.id == north.file.state.stamp.id);
    north.study.network.loads_mut()[0].p_mw = 11.0;
    north.save();
    copy.study.network.loads_mut()[1].p_mw = 22.0;
    copy.save();
    copy.study.network.lines_mut()[0].x1_pu = 0.5; // a trial that stays out
    copy.save();
    fs::rename(copy.path, folder.file("by mail.vail"));
    copy = Person(folder.file("by mail.vail"));
    VAIL_CHECK(common_version(north.history(), copy.history())->text == start);

    const auto bring = [](Person& into, const Person& from, const Choices& choices) {
        const auto common = common_version(into.history(), from.history());
        VAIL_CHECK(common.has_value());
        const Merge m(JsonModelIO::from_json_string(common->text), into.study, from.study, Side::Mine);
        const auto r = m.resolve(choices);
        VAIL_CHECK(r.open == 0);
        into.study = r.study;
        into.pending.brought.push_back(brought_from(from.history(), file_name(from.path), into.history()));
        into.save();
        return m.decisions().size();
    };
    const auto common = common_version(north.history(), copy.history());
    Choices leave_out;
    const Merge look(JsonModelIO::from_json_string(common->text), north.study, copy.study);
    for (const auto& d : look.decisions()) if (d.kind == RecordKind::Line) leave_out[d.id] = Side::Mine;
    VAIL_CHECK(bring(north, copy, leave_out) == 3);
    VAIL_CHECK(north.study.network.loads()[1].p_mw == 22.0 && north.study.network.lines()[0].x1_pu != 0.5);
    VAIL_CHECK(north.history().versions()[0].brought.size() == 1 && north.history().versions()[0].brought[0].file == "by mail.vail");

    // What was left out isn't offered again as new, and what came over isn't either.
    copy.study.network.loads_mut()[1].q_mvar = 3.0;
    copy.save();
    const auto again = common_version(north.history(), copy.history());
    VAIL_CHECK(again && again->stamp.id == copy.history().versions()[1].stamp.id);
    const Merge next(JsonModelIO::from_json_string(again->text), north.study, copy.study);
    VAIL_CHECK(std::count_if(next.decisions().begin(), next.decisions().end(), [](const Decision& d) { return d.theirs.has_value(); }) == 1);
    (void)bring(north, copy, {});
    VAIL_CHECK(north.study.network.lines()[0].x1_pu != 0.5 && north.study.network.loads()[1].q_mvar == 3.0);

    // The other way, the copy gets everything, and then both start from the same.
    const auto back = common_version(copy.history(), north.history());
    VAIL_CHECK(back && back->stamp.id == copy.history().versions()[0].stamp.id);
    (void)bring(copy, north, {});
    VAIL_CHECK(copy.study.network.loads()[0].p_mw == 11.0);
    VAIL_CHECK(common_version(copy.history(), north.history())->stamp.id == north.history().versions()[0].stamp.id);

    // A third file that only knows one of them through the other.
    Person third(north.path);
    third.study.network.loads_mut()[0].name = "THIRD";
    third.save_as(folder.file("third.vail"));
    copy.study.network.loads_mut()[0].q_mvar = 1.0;
    copy.save();
    (void)bring(third, copy, {});
    VAIL_CHECK(third.study.network.loads()[0].name == "THIRD" && third.study.network.loads()[0].q_mvar == 1.0);

    // Files that never had anything to do with each other.
    Person stranger(folder.file("stranger.vail"), sample());
    VAIL_CHECK(!common_version(stranger.history(), north.history()));
}

void test_words() {
    const Study s = sample();
    const auto words = [&s](const std::function<void(Study&)>& edit) {
        Study t = s;
        edit(t);
        edit::settle_identities(t);
        return describe(compare(s, t));
    };
    const std::string line = s.network.lines()[0].name;
    VAIL_CHECK(words([](Study&) {}).empty());
    VAIL_CHECK(words([](Study& t) { t.network.lines_mut()[0].x1_pu *= 2.0; }) == "Line " + line + " changed");
    VAIL_CHECK(words([](Study& t) { for (auto& b : t.network.buses_mut()) b.v_max_pu = 1.2; }) == std::to_string(s.network.buses().size()) + " buses changed");
    VAIL_CHECK(words([](Study& t) { t.network.buses_mut()[0].pos_x += 50.0; }) == "Drawing changed");
    VAIL_CHECK(words([](Study& t) {
        t.relay_groups[0].oc_elements[0].pickup_sec_amps = 9.0;
        t.network.lines_mut()[0].x1_pu *= 2.0;
    }) == "Line " + line + " changed, overcurrent element " + s.relay_groups[0].oc_elements[0].id + " of " + s.relay_groups[0].name + " changed");
    const auto gone = words([&s](Study& t) { edit::remove_relay(t.relay_groups, s.relay_groups[0].id); });
    VAIL_CHECK(gone.find("Relay group " + s.relay_groups[0].name + " deleted") == 0 && gone.find("vercurrent element") == std::string::npos);
}

} // namespace

void run_history_tests() {
    test_differences();
    test_every_version();
    test_names_and_files_from_before();
    test_damage();
    test_clearing();
    test_export();
    test_common_versions();
    test_words();
}

} // namespace vail::tests
