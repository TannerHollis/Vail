#include "test_harness.hpp"

#include <vail/core/benchmarks.hpp>
#include <vail/edit/records.hpp>
#include <vail/io/model_io.hpp>
#include <vail/project/model_file.hpp>

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

namespace vail::tests {

namespace fs = std::filesystem;
using namespace vail::project;
using io::JsonModelIO;

namespace {

std::string text_of(const fs::path& p) {
    const auto u = p.u8string();
    return {u.begin(), u.end()};
}

struct Folder {
    Folder() : path(fs::temp_directory_path() / fs::path(u8"vail-tëst-" + fs::path(new_identity().text).u8string())) { fs::create_directories(path); }
    ~Folder() {
        std::error_code ec;
        fs::remove_all(path, ec);
    }
    [[nodiscard]] std::string file(const char* name) const { return text_of(path / name); }
    fs::path path;
};

std::string sample_text(double load = 100.0) {
    io::SystemStudyBundle s{benchmarks::create_aspen_benchmark_6bus(), benchmarks::create_aspen_benchmark_relays(), {}, {}};
    edit::derive_identities(s);
    s.network.loads_mut()[0].p_mw = load;
    return JsonModelIO::to_json_string(s);
}

void overwrite(const std::string& path, const std::string& bytes) {
    std::ofstream out(fs::path(std::u8string(path.begin(), path.end())), std::ios::binary | std::ios::trunc);
    out << bytes;
}

bool refused(const std::function<void()>& what) {
    try {
        what();
    } catch (const FileChanged&) {
        return true;
    }
    return false;
}

void test_hash() {
    VAIL_CHECK(sha256("") == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
    VAIL_CHECK(sha256("abc") == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    VAIL_CHECK(sha256("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq") == "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1");
    VAIL_CHECK(sha256(std::string(1000000, 'a')) == "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0");
}

void test_stamps() {
    const Folder folder;
    const std::string path = folder.file("north.json");
    const std::string text = sample_text();
    std::string written;
    const auto saved = save_model(path, text, nullptr, &written);
    VAIL_CHECK(saved.known() && !saved.stamp.id.empty() && saved.stamp.by == user_name() && saved.stamp.at.size() == 20);
    const auto read = read_model(path);
    VAIL_CHECK(read.text == written && read.state.stamp == saved.stamp && read.state.sha256 == saved.sha256);
    // The stamp isn't part of the study.
    VAIL_CHECK(JsonModelIO::to_json_string(JsonModelIO::from_json_string(read.text)) == text);

    const auto quick = glance(path);
    VAIL_CHECK(quick.stamp == saved.stamp && !quick.known() && looks_same(saved, quick));
    VAIL_CHECK(!changed_since(path, saved) && !changed_since(path, saved, true));
    const auto again = save_model(path, text, &saved);
    VAIL_CHECK(again.stamp.id != saved.stamp.id);
    VAIL_CHECK(std::distance(fs::directory_iterator(folder.path), fs::directory_iterator()) == 1); // nothing is left over

    // Files from before have no stamp. Their contents decide.
    overwrite(path, text);
    const auto old = read_model(path).state;
    VAIL_CHECK(old.stamp.id.empty() && old.known() && !looks_same(old, glance(path)) && !changed_since(path, old));
    overwrite(path, sample_text(101.0));
    VAIL_CHECK(changed_since(path, old));
    // A name that looks like a stamp isn't one.
    overwrite(path, "{\n  \"version\": 6,\n  \"saved\": 5,\n");
    VAIL_CHECK(glance(path).stamp.id.empty());
}

void test_saving_over_others() {
    const Folder folder;
    const std::string path = folder.file("north.json");
    save_model(path, sample_text());
    const auto ana = read_model(path).state;
    const auto ben = read_model(path).state;
    const auto bens = save_model(path, sample_text(120.0), &ben);
    bool told = false;
    try {
        save_model(path, sample_text(140.0), &ana);
    } catch (const FileChanged& e) {
        told = e.now().stamp == bens.stamp && std::string(e.what()).find(user_name()) != std::string::npos;
    }
    VAIL_CHECK(told && read_model(path).state.sha256 == bens.sha256);
    VAIL_CHECK(std::distance(fs::directory_iterator(folder.path), fs::directory_iterator()) == 1);
    // Who has the newest version can save, and so can those who mean to replace the file.
    const auto next = save_model(path, sample_text(150.0), &bens);
    save_model(path, sample_text(160.0));
    VAIL_CHECK(refused([&] { save_model(path, sample_text(), &next); }));

    // A copy with the same contents but another time, as sync programs make them, is the same file.
    const auto mine = read_model(path);
    overwrite(path, mine.text);
    fs::last_write_time(folder.path / "north.json", fs::file_time_type::clock::now() + std::chrono::hours(5));
    VAIL_CHECK(!changed_since(path, mine.state));
    // Someone edits a number in a text editor: the stamp is still there.
    std::string edited = mine.text;
    edited.replace(edited.find(": 160"), 5, ": 161"); // with the colon, because the random letters of the stamp can have a 160 too
    overwrite(path, edited);
    VAIL_CHECK(changed_since(path, mine.state));
    // Even with the same time and size, a thorough look finds it.
    const auto tricked = glance(path);
    auto before = mine.state;
    before.modified = tricked.modified;
    VAIL_CHECK(!changed_since(path, before) && changed_since(path, before, true));
    // If it is gone, saving brings it back.
    fs::remove(folder.path / "north.json");
    VAIL_CHECK(!changed_since(path, mine.state));
    save_model(path, sample_text(), &mine.state);
    VAIL_CHECK(read_model(path).state.known());
}

void test_failures() {
    const Folder folder;
    const std::string path = folder.file("north.json");
    const auto saved = save_model(path, sample_text());
    const auto fails = [](const std::function<void()>& what) {
        try {
            what();
        } catch (const std::runtime_error&) {
            return true;
        }
        return false;
    };
    VAIL_CHECK(fails([&] { save_model(folder.file("no such folder") + "/a.json", sample_text()); }));
    VAIL_CHECK(fails([&] { save_model(path, "not a study"); }));
    VAIL_CHECK(fails([&] { (void)read_model(folder.file("missing.json")); }));
    VAIL_CHECK(read_model(path).state.sha256 == saved.sha256);
}

void test_cache() {
    const Folder folder;
    const std::string path = folder.file("north.json");
    const ModelCache cache(folder.file("cache"));
    save_model(path, sample_text());
    bool copy = true;
    const auto first = cache.open(path, &copy);
    VAIL_CHECK(!copy);
    const auto second = cache.open(path, &copy);
    VAIL_CHECK(copy && second.text == first.text && second.state.stamp == first.state.stamp && second.state.sha256 == first.state.sha256);
    VAIL_CHECK(!changed_since(path, second.state, true));

    // Someone saves it: the copy doesn't count any more.
    save_model(path, sample_text(130.0));
    const auto third = cache.open(path, &copy);
    VAIL_CHECK(!copy && third.text != first.text && third.text == read_model(path).text);
    VAIL_CHECK(cache.open(path, &copy).text == third.text && copy);

    // Damaged copies are never used.
    for (const char* kind : {".json", ".state"}) {
        for (const auto& entry : fs::directory_iterator(folder.path / "cache")) {
            if (entry.path().extension() == kind) overwrite(text_of(entry.path()), "{\"id\": 5");
        }
        VAIL_CHECK(cache.open(path, &copy).text == third.text && !copy);
        VAIL_CHECK(cache.open(path, &copy).text == third.text && copy);
    }
    // The copy doesn't stand in for a file that is gone.
    fs::rename(folder.path / "north.json", folder.path / "moved.json");
    bool failed = false;
    try {
        (void)cache.open(path);
    } catch (const std::runtime_error&) {
        failed = true;
    }
    VAIL_CHECK(failed);

    // Only some are kept.
    for (std::size_t i = 0; i < ModelCache::kMost + 5; ++i) {
        const std::string other = folder.file(("m" + std::to_string(i) + ".json").c_str());
        save_model(other, sample_text());
        (void)cache.open(other);
    }
    VAIL_CHECK(static_cast<std::size_t>(std::distance(fs::directory_iterator(folder.path / "cache"), fs::directory_iterator())) == 2 * ModelCache::kMost);
}

/// Several programs save one file over and over. Each adds its own line to what it finds. No line that was reported as saved may be missing.
void test_programs_at_once(const char* program) {
    const Folder folder;
    const std::string path = folder.file("north.json");
    save_model(path, sample_text());
    std::vector<std::thread> all;
    std::vector<int> codes(4, -1);
    fs::current_path(folder.path); // before the programs start, because they look for their files there
    for (int i = 0; i < 4; ++i) {
        all.emplace_back([&, i] {
            // The path goes through a file, because a command line doesn't keep every letter.
            const fs::path list = folder.path / ("program" + std::to_string(i));
            overwrite(text_of(list), path);
            std::string command = std::string("\"") + program + "\" --save \"" + list.filename().string() + "\" P" + std::to_string(i);
#ifdef _WIN32
            command = "\"" + command + "\"";
#endif
            codes[static_cast<std::size_t>(i)] = std::system(command.c_str());
        });
    }
    for (auto& t : all) t.join();
    fs::current_path(folder.path.parent_path());
    for (const int c : codes) VAIL_CHECK(c == 0);
    const auto end = JsonModelIO::from_json_string(read_model(path).text);
    std::size_t found = 0;
    for (const auto& l : end.network.loads()) found += l.name.starts_with("P");
    VAIL_CHECK(found == 4 * 25);
    for (const auto& entry : fs::directory_iterator(folder.path)) VAIL_CHECK(entry.path().extension() != ".tmp");
}

} // namespace

int save_over_and_over(const char* list, const char* name) {
    try {
        const std::string path = read_model(list).text;
        for (int done = 0; done < 25;) {
            const auto opened = read_model(path);
            auto study = JsonModelIO::from_json_string(opened.text);
            Load l;
            for (const auto& other : study.network.loads()) l.id = std::max(l.id, other.id + 1);
            l.bus_id = 1;
            l.name = std::string(name) + "-" + std::to_string(done);
            study.network.loads_mut().push_back(l);
            edit::settle_identities(study);
            try {
                save_model(path, JsonModelIO::to_json_string(study), &opened.state);
                ++done;
            } catch (const FileChanged&) {
                // Someone was faster. Start from what they saved.
            }
        }
        return 0;
    } catch (const std::exception& e) {
        std::cerr << name << ": " << e.what() << "\n";
        return 1;
    }
}

void run_model_file_tests(const char* program) {
    test_hash();
    test_stamps();
    test_saving_over_others();
    test_failures();
    test_cache();
    test_programs_at_once(program);
    std::cout << "  -> Model files: stamps, saving over others, copies on this computer, and programs that save at once verified.\n";
}

} // namespace vail::tests
