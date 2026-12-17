#include <vail/project/model_file.hpp>

#include <vail/core/identity.hpp>
#include <vail/io/gzip.hpp>
#include <vail/io/json.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <thread>
#include <utility>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#else
#include <fcntl.h>
#include <unistd.h>
#endif

namespace vail::project {

namespace fs = std::filesystem;
using namespace std::chrono_literals;

namespace {

constexpr std::size_t kHead = 4096;      // the stamp is within the first bytes
constexpr auto kPatience = 10s;          // for someone else who is saving
constexpr auto kPause = 50ms;
constexpr const char* kSaved = "\n  \"saved\": ";
constexpr std::string_view kMark = "Vail study "; // in a compressed file, before the stamp

fs::path to_path(const std::string& p) { return fs::path(std::u8string(p.begin(), p.end())); }
std::string to_text(const fs::path& p) {
    const auto u = p.u8string();
    return {u.begin(), u.end()};
}

Stamp stamp_from(std::string_view line);

/// The stamp in the first bytes of a file. Only the place where save_model() puts it counts.
Stamp stamp_in(std::string_view head) {
    if (io::is_gzip(head)) {
        const auto comment = io::gzip_comment(head);
        return comment && comment->starts_with(kMark) ? stamp_from(std::string_view(*comment).substr(kMark.size())) : Stamp{};
    }
    const auto at = head.find(kSaved);
    if (at == std::string_view::npos) return {};
    const auto from = at + std::string_view(kSaved).size();
    const auto to = head.find('\n', from);
    if (to == std::string_view::npos) return {};
    std::string_view line = head.substr(from, to - from);
    while (!line.empty() && (line.back() == ',' || line.back() == '\r' || line.back() == ' ')) line.remove_suffix(1);
    return stamp_from(line);
}

Stamp stamp_from(std::string_view line) {
    try {
        const auto value = io::json::parse(std::string(line));
        const auto* o = value.object();
        const auto text = [o](const char* key) {
            const auto* v = o ? io::json::find(*o, key) : nullptr;
            const auto* s = v ? std::get_if<std::string>(&v->data) : nullptr;
            return s ? *s : std::string();
        };
        return {text("id"), text("by"), text("at"), text("file"), text("exported")};
    } catch (const std::runtime_error&) {
        return {};
    }
}

std::string stamp_line(const Stamp& stamp) {
    io::json::Object o{{"id", {stamp.id}}, {"by", {stamp.by}}, {"at", {stamp.at}}};
    if (!stamp.file.empty()) o.emplace_back("file", io::json::Value{stamp.file});
    if (!stamp.exported.empty()) o.emplace_back("exported", io::json::Value{stamp.exported});
    std::string out;
    io::json::write(out, io::json::Value{std::move(o)});
    return out;
}

std::string stamped(const std::string& text, const Stamp& stamp) {
    const auto version = text.find("\n  \"version\": ");
    const auto end = version == std::string::npos ? version : text.find('\n', version + 1);
    if (end == std::string::npos) throw std::runtime_error("This is not the text of a study.");
    return text.substr(0, end) + kSaved + stamp_line(stamp) + "," + text.substr(end);
}

bool plain_text(const fs::path& path) {
    std::string end = to_text(path.extension());
    std::transform(end.begin(), end.end(), end.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return end == ".json";
}

/// The stamp is in front, where glance() finds it. The study has a part of its own, so damage behind it can't reach it. Other programs show
/// one text.
std::string packed(const std::string& text, const Stamp& stamp, const fs::path& path) {
    std::size_t cut = text.size();
    for (const std::string_view later : {"\n  \"history\": [", "\n  \"issued\": {"}) {
        if (const auto at = text.find(later); at != std::string::npos) cut = std::min(cut, at + later.size()); // what is missing then shows
    }
    std::string name = to_text(path.stem()) + ".json"; // for programs that unpack it
    for (char& c : name) if (static_cast<unsigned char>(c) < 32 || static_cast<unsigned char>(c) > 126) c = '_';
    const std::string_view all = text;
    std::string out = io::gzip(all.substr(0, cut), std::string(kMark) + stamp_line(stamp), name);
    if (cut < all.size()) out += io::gzip(all.substr(cut));
    const auto check = io::gunzip(out);
    if (!check.whole || check.text != text) throw std::runtime_error("The study could not be compressed. Save it as a .json file.");
    return out;
}

std::string now_text() {
    const std::time_t now = std::chrono::system_clock::to_time_t(std::chrono::system_clock::now());
    std::tm utc{};
#ifdef _WIN32
    gmtime_s(&utc, &now);
#else
    gmtime_r(&now, &utc);
#endif
    char text[32];
    std::strftime(text, sizeof text, "%Y-%m-%dT%H:%M:%SZ", &utc);
    return text;
}

void read_size_and_time(const fs::path& path, FileState& state) {
    std::error_code ec;
    state.size = fs::file_size(path, ec);
    if (!ec) state.modified = fs::last_write_time(path, ec).time_since_epoch().count();
    if (ec) throw std::runtime_error("The file could not be read: " + ec.message());
}

/// Up to `most` bytes of a file. Another program may be about to swap it, so it gets a few tries.
std::string read_bytes(const fs::path& path, std::size_t most) {
    for (int attempt = 0;; ++attempt) {
        std::ifstream in(path, std::ios::binary);
        if (in) {
            std::string out;
            std::array<char, 65536> part;
            while (out.size() < most && (in.read(part.data(), static_cast<std::streamsize>(std::min(part.size(), most - out.size()))), in.gcount() > 0)) {
                out.append(part.data(), static_cast<std::size_t>(in.gcount()));
            }
            if (!in.bad()) return out;
        }
        std::error_code ec;
        if (attempt == 20 || !fs::exists(path, ec)) throw std::runtime_error(attempt == 20 ? "The file could not be read." : "The file does not exist.");
        std::this_thread::sleep_for(kPause);
    }
}

void write_bytes(const fs::path& path, std::string_view bytes) {
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    out.close();
    if (!out) throw std::runtime_error("The file could not be written.");
}

/// Two people never save one file at the same moment. The system removes the mark if the program ends.
class SavingMark {
public:
    explicit SavingMark(const fs::path& file) : path_(file.parent_path() / fs::path(u8"~$" + file.filename().u8string())) { // sync programs skip such names
        const auto until = std::chrono::steady_clock::now() + kPatience;
        while (!take()) {
            if (std::chrono::steady_clock::now() > until) throw std::runtime_error("Someone else is saving this file. Try again in a moment.");
            std::this_thread::sleep_for(kPause);
        }
    }
    SavingMark(const SavingMark&) = delete;
    SavingMark& operator=(const SavingMark&) = delete;

#ifdef _WIN32
    ~SavingMark() { CloseHandle(handle_); }

private:
    bool take() {
        handle_ = CreateFileW(path_.c_str(), GENERIC_WRITE | DELETE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE, nullptr);
        if (handle_ != INVALID_HANDLE_VALUE) return true;
        const DWORD error = GetLastError();
        if (error == ERROR_FILE_EXISTS || error == ERROR_ALREADY_EXISTS || error == ERROR_SHARING_VIOLATION) return false;
        if (error == ERROR_ACCESS_DENIED && GetFileAttributesW(path_.c_str()) != INVALID_FILE_ATTRIBUTES) return false; // just being deleted
        if (error == ERROR_ACCESS_DENIED && ++refused_ < 10) return false;                                              // the same, a moment later
        throw std::runtime_error(error == ERROR_ACCESS_DENIED ? "You may not write to this folder." : "The folder could not be written to.");
    }
    HANDLE handle_{INVALID_HANDLE_VALUE};
    int refused_{0};
#else
    ~SavingMark() {
        std::error_code ec;
        fs::remove(path_, ec);
    }

private:
    bool take() {
        const int file = ::open(path_.c_str(), O_CREAT | O_EXCL | O_WRONLY, 0644);
        if (file >= 0) {
            ::close(file);
            return true;
        }
        if (errno != EEXIST) throw std::runtime_error("The folder could not be written to.");
        std::error_code ec; // left by a program that was stopped
        const auto made = fs::last_write_time(path_, ec);
        if (!ec && fs::file_time_type::clock::now() - made > 2min) fs::remove(path_, ec);
        return false;
    }
#endif
    fs::path path_;
};

/// Put a finished file in place. Someone may be reading the old one just now, such as a program that syncs it.
void swap_in(const fs::path& finished, const fs::path& target) {
    std::error_code ec;
    for (int attempt = 0; attempt < 100; ++attempt) {
        fs::rename(finished, target, ec);
        if (!ec) return;
        std::this_thread::sleep_for(kPause);
    }
    std::error_code ignored;
    fs::remove(finished, ignored);
    throw std::runtime_error("The file could not be replaced: " + ec.message());
}

/// Dates for people, without knowing their time zone here.
std::string changed_text(const Stamp& s) {
    if (s.by.empty()) return "Someone else changed this file after you opened it.";
    return s.by + " saved this file after you opened it.";
}

} // namespace

FileChanged::FileChanged(FileState now) : std::runtime_error(changed_text(now.stamp)), now_(std::move(now)) {}

std::string sha256(std::string_view bytes) {
    static constexpr std::uint32_t k[64] = {
        0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5, 0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74,
        0x80deb1fe, 0x9bdc06a7, 0xc19bf174, 0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da, 0x983e5152, 0xa831c66d,
        0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967, 0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e,
        0x92722c85, 0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070, 0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5,
        0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3, 0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2};
    std::uint32_t h[8] = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
    const auto turn = [](std::uint32_t x, int n) { return (x >> n) | (x << (32 - n)); };
    const auto block = [&](const unsigned char* p) {
        std::uint32_t w[64];
        for (int i = 0; i < 16; ++i) w[i] = std::uint32_t{p[4 * i]} << 24 | std::uint32_t{p[4 * i + 1]} << 16 | std::uint32_t{p[4 * i + 2]} << 8 | p[4 * i + 3];
        for (int i = 16; i < 64; ++i) {
            const auto a = w[i - 15], b = w[i - 2];
            w[i] = w[i - 16] + (turn(a, 7) ^ turn(a, 18) ^ (a >> 3)) + w[i - 7] + (turn(b, 17) ^ turn(b, 19) ^ (b >> 10));
        }
        std::uint32_t v[8];
        std::copy(std::begin(h), std::end(h), v);
        for (int i = 0; i < 64; ++i) {
            const auto t1 = v[7] + (turn(v[4], 6) ^ turn(v[4], 11) ^ turn(v[4], 25)) + ((v[4] & v[5]) ^ (~v[4] & v[6])) + k[i] + w[i];
            const auto t2 = (turn(v[0], 2) ^ turn(v[0], 13) ^ turn(v[0], 22)) + ((v[0] & v[1]) ^ (v[0] & v[2]) ^ (v[1] & v[2]));
            for (int j = 7; j > 0; --j) v[j] = v[j - 1];
            v[4] += t1;
            v[0] = t1 + t2;
        }
        for (int i = 0; i < 8; ++i) h[i] += v[i];
    };
    const auto* data = reinterpret_cast<const unsigned char*>(bytes.data());
    std::size_t done = 0;
    for (; done + 64 <= bytes.size(); done += 64) block(data + done);
    std::vector<unsigned char> rest(data + done, data + bytes.size());
    rest.push_back(0x80);
    while (rest.size() % 64 != 56) rest.push_back(0);
    const std::uint64_t bits = std::uint64_t{bytes.size()} * 8;
    for (int i = 7; i >= 0; --i) rest.push_back(static_cast<unsigned char>(bits >> (8 * i)));
    for (std::size_t i = 0; i < rest.size(); i += 64) block(rest.data() + i);
    std::string out;
    for (const auto part : h) {
        for (int i = 28; i >= 0; i -= 4) out += "0123456789abcdef"[(part >> i) & 15];
    }
    return out;
}

Stamp new_stamp() { return {new_identity().text, user_name(), now_text(), {}, {}}; }

Stamp stamp_of(std::string_view text) { return stamp_in(text.substr(0, kHead)); }

std::string without_stamp(const std::string& text) {
    const auto at = std::string_view(text).substr(0, kHead).find(kSaved);
    const auto end = at == std::string::npos ? at : text.find('\n', at + 1);
    return end == std::string::npos ? text : text.substr(0, at) + text.substr(end);
}

std::string file_name(const std::string& path) { return to_text(to_path(path).filename()); }

FileState glance(const std::string& path) {
    const fs::path file = to_path(path);
    FileState state;
    read_size_and_time(file, state); // first: if it changes in between, then the next look shows that
    state.stamp = stamp_in(read_bytes(file, kHead));
    return state;
}

ModelText read_model(const std::string& path) {
    const fs::path file = to_path(path);
    for (int attempt = 0;; ++attempt) {
        ModelText out;
        read_size_and_time(file, out.state);
        std::string bytes = read_bytes(file, std::string::npos);
        // Something else than Vail may be writing into the file itself.
        if (bytes.size() != out.state.size && attempt < 20) {
            std::this_thread::sleep_for(kPause);
            continue;
        }
        out.state.stamp = stamp_in(std::string_view(bytes).substr(0, kHead));
        out.text = io::readable_text(std::move(bytes));
        out.state.sha256 = sha256(out.text);
        return out;
    }
}

bool looks_same(const FileState& before, const FileState& glance) {
    return !before.stamp.id.empty() && before.stamp == glance.stamp && before.size == glance.size && before.modified == glance.modified;
}

std::optional<FileState> changed_since(const std::string& path, const FileState& before, bool thorough) {
    std::error_code ec;
    if (!fs::exists(to_path(path), ec)) {
        if (ec) throw std::runtime_error("The file could not be reached: " + ec.message());
        return std::nullopt;
    }
    if (!thorough && looks_same(before, glance(path))) return std::nullopt;
    auto now = read_model(path).state;
    if (now.sha256 == before.sha256) return std::nullopt;
    return now;
}

std::vector<OtherCopy> other_copies(const std::string& path) {
    constexpr int kLook = 50; // on a slow server, each takes time
    std::vector<OtherCopy> found;
    try {
        const fs::path file = fs::absolute(to_path(path));
        const std::string stem = to_text(file.stem()), name = to_text(file.filename());
        int looked = 0;
        for (const auto& entry : fs::directory_iterator(file.parent_path())) {
            const std::string other = to_text(entry.path().filename());
            if (other == name || !other.starts_with(stem) || entry.path().extension() != file.extension()) continue;
            if (++looked > kLook) break;
            const Stamp stamp = stamp_in(read_bytes(entry.path(), kHead));
            if (stamp.file == name && stamp.exported.empty() && !stamp.id.empty()) found.push_back({to_text(entry.path()), stamp});
        }
    } catch (const std::exception&) {
        // The folder can't be read just now.
    }
    return found;
}

FileState save_model(const std::string& path, const std::string& study_text, const FileState* expected, std::string* written, const Stamp* as) {
    const fs::path target = fs::absolute(to_path(path));
    Stamp stamp = as ? *as : new_stamp();
    stamp.file = to_text(target.filename());
    std::string text = stamped(study_text, stamp);
    const SavingMark mark(target);
    if (expected) {
        if (auto now = changed_since(path, *expected)) throw FileChanged(std::move(*now));
    }
    fs::path finished = target;
    finished += "." + new_identity().text + ".tmp";
    try {
        write_bytes(finished, plain_text(target) ? text : packed(text, stamp, target));
    } catch (...) {
        std::error_code ignored;
        fs::remove(finished, ignored);
        throw;
    }
    swap_in(finished, target);
    FileState state;
    read_size_and_time(target, state);
    state.stamp = stamp;
    state.sha256 = sha256(text);
    if (written) *written = std::move(text);
    return state;
}

std::string user_name() {
#ifdef _WIN32
    wchar_t name[257];
    DWORD size = 257;
    return GetUserNameW(name, &size) ? to_text(fs::path(name)) : std::string();
#else
    const char* name = std::getenv("USER");
    return name ? name : "";
#endif
}

// --- Copies on this computer -----------------------------------------------------------------------------------------------

std::string ModelCache::place(const std::string& path) const {
    std::error_code ec;
    std::string key = to_text(fs::absolute(to_path(path), ec).lexically_normal());
    return to_text(to_path(folder_) / sha256(key).substr(0, 24));
}

void ModelCache::keep(const std::string& path, const ModelText& model) const {
    if (model.state.stamp.id.empty()) return; // it could not be recognized later without reading all of it
    try {
        const fs::path at = to_path(place(path));
        fs::create_directories(to_path(folder_));
        const std::string part = "." + new_identity().text + ".tmp"; // other windows have the same folder
        fs::path text = at, state = at;
        text += ".json";
        state += ".state";
        const io::json::Object o{{"path", {path}},
                                 {"id", {model.state.stamp.id}},
                                 {"by", {model.state.stamp.by}},
                                 {"at", {model.state.stamp.at}},
                                 {"file", {model.state.stamp.file}},
                                 {"exported", {model.state.stamp.exported}},
                                 {"size", {std::to_string(model.state.size)}},
                                 {"modified", {std::to_string(model.state.modified)}}, // more digits than a number in JSON keeps
                                 {"sha256", {model.state.sha256}}};
        std::string about;
        io::json::write(about, io::json::Value{o});
        for (const auto& [file, bytes] : {std::pair<const fs::path&, const std::string&>{text, model.text}, {state, about}}) {
            fs::path made = file;
            made += part;
            write_bytes(made, bytes);
            std::error_code ec;
            fs::rename(made, file, ec);
            if (ec) fs::remove(made, ec);
        }
        tidy();
    } catch (const std::exception&) {
        // Such as a full disk. The next time, the file itself is read.
    }
}

ModelText ModelCache::open(const std::string& path, bool* from_copy) const {
    if (from_copy) *from_copy = false;
    try {
        const fs::path at = to_path(place(path));
        fs::path text = at, state = at;
        text += ".json";
        state += ".state";
        std::error_code ec;
        if (fs::exists(state, ec)) {
            const auto about = io::json::parse(read_bytes(state, std::string::npos));
            const auto field = [&about](const char* key) {
                const auto* v = about.object() ? io::json::find(*about.object(), key) : nullptr;
                const auto* s = v ? std::get_if<std::string>(&v->data) : nullptr;
                return s ? *s : std::string();
            };
            ModelText copy;
            copy.state = {{field("id"), field("by"), field("at"), field("file"), field("exported")}, std::stoull(field("size")), std::stoll(field("modified")), field("sha256")};
            if (looks_same(copy.state, glance(path))) {
                copy.text = read_bytes(text, std::string::npos);
                if (sha256(copy.text) == copy.state.sha256) {
                    fs::last_write_time(state, fs::file_time_type::clock::now(), ec); // used just now
                    if (from_copy) *from_copy = true;
                    return copy;
                }
            }
        }
    } catch (const std::exception&) {
        // A damaged copy, or a file that can't be reached. Reading the file says which.
    }
    ModelText model = read_model(path);
    keep(path, model);
    return model;
}

void ModelCache::tidy() const {
    std::vector<std::pair<fs::file_time_type, fs::path>> all;
    std::error_code ec;
    for (const auto& entry : fs::directory_iterator(to_path(folder_), ec)) {
        if (entry.path().extension() == ".state") all.emplace_back(entry.last_write_time(ec), entry.path());
        else if (entry.path().extension() == ".tmp" && fs::file_time_type::clock::now() - entry.last_write_time(ec) > 24h) fs::remove(entry.path(), ec);
    }
    if (all.size() <= kMost) return;
    std::sort(all.begin(), all.end());
    for (std::size_t i = 0; i + kMost < all.size(); ++i) {
        fs::remove(all[i].second, ec);
        fs::remove(all[i].second.replace_extension(".json"), ec);
    }
}

} // namespace vail::project
