#include "test_harness.hpp"

#include <vail/core/benchmarks.hpp>
#include <vail/core/identity.hpp>
#include <vail/edit/records.hpp>
#include <vail/io/gzip.hpp>
#include <vail/io/model_io.hpp>
#include <vail/project/history.hpp>
#include <vail/project/model_file.hpp>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <optional>
#include <random>
#include <string>
#include <vector>

// Compressed study files. The Python tests compare with another program that reads and writes the format.

namespace vail::tests {

namespace fs = std::filesystem;
using namespace vail::project;
using io::JsonModelIO;

namespace {

std::string from_hex(const std::string& hex) {
    std::string out;
    for (std::size_t i = 0; i < hex.size(); i += 2) out += static_cast<char>(std::stoi(hex.substr(i, 2), nullptr, 16));
    return out;
}

std::string random_text(std::mt19937& random) {
    std::string out;
    const auto below = [&random](std::uint32_t n) { return random() % n; };
    const std::uint32_t kinds = 1 + below(8), letters = 1 + below(256), size = below(4) ? below(3000) : below(200000);
    while (out.size() < size) {
        if (below(kinds) && !out.empty()) { // something from before, also far back and across itself
            const std::size_t from = out.size() - 1 - below(static_cast<std::uint32_t>(std::min<std::size_t>(out.size(), 70000)));
            const std::size_t length = below(400);
            for (std::size_t i = 0; i < length; ++i) out += out[from + i];
        } else {
            for (std::uint32_t i = below(60); i > 0; --i) out += static_cast<char>(below(letters));
        }
    }
    return out;
}

void test_round_trips() {
    std::mt19937 random(7);
    for (int round = 0; round < 400; ++round) {
        const std::string text = random_text(random);
        const std::string packed = io::gzip(text, round % 2 ? "ä note" : "", round % 3 ? "name.json" : "");
        const auto back = io::gunzip(packed);
        VAIL_CHECK(back.whole && back.text == text && back.intact == text.size());
        VAIL_CHECK(io::gzip_comment(packed) == (round % 2 ? std::optional<std::string>("ä note") : std::nullopt));
    }
    // Few and very uneven letters give the longest codes.
    std::string uneven;
    for (std::size_t i = 0, n = 1; i < 26; ++i, n = n * 8 / 5 + 1) uneven += std::string(n, static_cast<char>('a' + i));
    std::shuffle(uneven.begin(), uneven.end(), random);
    for (const std::string& text : {std::string(), std::string("a"), std::string(1000000, 'x'), uneven}) VAIL_CHECK(io::gunzip(io::gzip(text)).text == text);
    VAIL_CHECK(io::gzip(std::string(1000000, 'x')).size() < 2000);
    // Two parts are one text.
    const auto both = io::gunzip(io::gzip("one ") + io::gzip("two"));
    VAIL_CHECK(both.whole && both.text == "one two");
}

void test_other_writers() {
    // By zlib: not compressed, with the fixed codes, and with codes of its own.
    VAIL_CHECK(io::gunzip(from_hex("1f8b080000000000040a010400fbff5661696ce8d30c7604000000")).text == "Vail");
    VAIL_CHECK(io::gunzip(from_hex("1f8b080000000000020a0b4bcccc51084321009577ae5313000000")).text == "Vail Vail Vail Vail");
    std::string lines;
    for (int i = 0; i < 60; ++i) lines += "bus " + std::to_string(i * i) + "\n";
    const auto own = io::gunzip(from_hex(
        "1f8b080000000000020a3590c91143210c43efa92225e00503eda4854cfacf1ffc7431632ccb923ebfef7bbc3e4fb55bf3d6d33f751f9ff789eeb267d5c0dd5b36e070fa4c18"
        "603a50c1e5937ef73c3cb9810af832e977cfa7377eaede2ff88a7e315fe037fb07be53d2cb411b2830439249a339a22de422656bca67c97829894532b653de49ce87dc9b92f5"
        "d1188fd15b9ec34808662ffd2c61b6b60e3c21e6306e3d81926ca027f251f8075ebafce0ee010000"));
    VAIL_CHECK(own.whole && own.text == lines);
}

/// Whatever happens to the bytes, reading them ends, and never says that wrong text is right.
void test_damage() {
    std::mt19937 random(3);
    for (int round = 0; round < 3000; ++round) {
        const std::string text = random_text(random).substr(0, 2000);
        std::string bytes = io::gzip(text) + io::gzip("the end");
        const std::string all = text + "the end";
        switch (random() % 3) {
            case 0: bytes.resize(random() % bytes.size()); break;
            case 1: bytes[random() % bytes.size()] ^= static_cast<char>(1 << (random() % 8)); break;
            default: for (int i = 0; i < 20; ++i) bytes[random() % bytes.size()] = static_cast<char>(random() % 256);
        }
        const auto got = io::gunzip(bytes);
        VAIL_CHECK(got.text.substr(0, got.intact) == all.substr(0, got.intact));
        if (got.whole) VAIL_CHECK(got.text == all || got.text == text);
        std::string junk;
        for (std::uint32_t i = random() % 200; i > 0; --i) junk += static_cast<char>(random() % 256);
        (void)io::gunzip(io::gzip("").substr(0, 10) + junk);
        (void)io::gzip_comment("\x1F\x8B\x08" + junk);
    }
}

void test_study_files() {
    const fs::path folder = fs::temp_directory_path() / ("vail-gzip-" + new_identity().text);
    fs::create_directories(folder);
    const auto u8 = (folder / u8"nörth.vail").u8string();
    const std::string path(u8.begin(), u8.end()), plain = (folder / "north.json").string();
    const auto bytes_of = [](const std::string& p) {
        std::ifstream in(fs::path(std::u8string(p.begin(), p.end())), std::ios::binary);
        return std::string(std::istreambuf_iterator<char>(in), {});
    };
    const auto put = [](const std::string& p, const std::string& bytes) {
        std::ofstream(fs::path(std::u8string(p.begin(), p.end())), std::ios::binary | std::ios::trunc) << bytes;
    };

    edit::Study study{benchmarks::create_aspen_benchmark_6bus(), benchmarks::create_aspen_benchmark_relays(), {}, {}};
    edit::derive_identities(study);
    ModelText file = save_version(path, study, nullptr, nullptr, false);
    for (int i = 0; i < 12; ++i) {
        study.network.loads_mut()[0].p_mw += 7.0;
        file = save_version(path, study, &file, nullptr, true);
    }
    const std::string bytes = bytes_of(path);
    VAIL_CHECK(io::is_gzip(bytes) && bytes.size() * 4 < file.text.size());
    const auto read = read_model(path);
    VAIL_CHECK(read.text == file.text && read.state.sha256 == file.state.sha256 && read.state.size == bytes.size());
    VAIL_CHECK(looks_same(read.state, glance(path)) && read.state.stamp == file.state.stamp && stamp_of(read.text) == read.state.stamp);
    VAIL_CHECK(JsonModelIO::to_json_string(JsonModelIO::load_file(path)) == JsonModelIO::to_json_string(study));
    VAIL_CHECK(History(read.text).versions().size() == 13 && History(read.text).damaged() == 0);

    // The name decides how it is written, and the contents how it is read.
    save_model(plain, JsonModelIO::to_json_string(study));
    VAIL_CHECK(bytes_of(plain).starts_with("{") && read_model(plain).state.stamp.file == "north.json");
    put(plain, bytes);
    VAIL_CHECK(read_model(plain).text == file.text);
    put(path, file.text);
    VAIL_CHECK(!changed_since(path, read.state)); // unpacked by another program, but the same

    // Damage: the study is right, or the file doesn't open. What is lost of the history is said.
    const std::string now = JsonModelIO::to_json_string(study);
    std::mt19937 random(5);
    std::vector<std::string> saved;
    for (std::size_t i = 0; i < 13; ++i) saved.push_back(History(file.text).text_of(i));
    int refused = 0, told = 0;
    for (int round = 0; round < 600; ++round) {
        std::string harmed = bytes;
        if (round % 2) harmed.resize(random() % bytes.size());
        else harmed[random() % bytes.size()] ^= static_cast<char>(1 << (random() % 8));
        put(path, harmed);
        // Checks throw as well, so they stay outside.
        std::optional<ModelText> got;
        edit::Study opened;
        try {
            got = read_model(path);
            opened = JsonModelIO::from_json_string(got->text);
        } catch (const std::runtime_error&) {
            ++refused;
            continue;
        }
        VAIL_CHECK(JsonModelIO::to_json_string(opened) == now);
        const History history(got->text);
        if (got->text == file.text) continue; // such as another letter in the comment
        VAIL_CHECK(history.damaged() > 0);
        ++told;
        for (std::size_t i = 0; i < history.versions().size(); ++i) {
            std::string old;
            try {
                old = history.text_of(i);
            } catch (const std::runtime_error&) {
                continue; // can't be restored, and says so
            }
            VAIL_CHECK(std::find(saved.begin(), saved.end(), old) != saved.end()); // one that was really saved
        }
    }
    std::cout << "  -> Of 600 damaged files, " << refused << " did not open, and " << told << " lost a part of their history.\n";
    VAIL_CHECK(refused > 50 && told > 50);
    std::error_code ec;
    fs::remove_all(folder, ec);
}

} // namespace

void run_gzip_tests() {
    test_round_trips();
    test_other_writers();
    test_damage();
    test_study_files();
    std::cout << "Compressed file tests passed.\n";
}

} // namespace vail::tests
