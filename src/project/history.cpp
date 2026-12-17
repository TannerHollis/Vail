#include <vail/project/history.hpp>
#include <vail/project/issued.hpp>

#include "delta.hpp"

#include <vail/core/identity.hpp>
#include <vail/io/model_io.hpp>

#include <algorithm>
#include <filesystem>
#include <iterator>
#include <stdexcept>
#include <utility>

namespace vail::project {

namespace {

using io::json::Array;
using io::json::Object;
using io::json::Value;

constexpr std::string_view kStart = "\n  \"history\": [";
constexpr std::size_t kWholeAgain = 8; // after differences that add up to this part of the model, a version is stored whole

std::string string_at(const Object& o, const char* key) {
    const auto* v = io::json::find(o, key);
    const auto* s = v ? std::get_if<std::string>(&v->data) : nullptr;
    return s ? *s : std::string();
}

std::optional<Version> version_from(const Value& value) {
    const auto* o = value.object();
    if (!o) return std::nullopt;
    Version v;
    v.stamp = {string_at(*o, "id"), string_at(*o, "by"), string_at(*o, "at"), string_at(*o, "file"), {}};
    v.what = string_at(*o, "what");
    v.name = string_at(*o, "name");
    v.since = string_at(*o, "since");
    v.sha256 = string_at(*o, "sha256");
    v.data = string_at(*o, "data");
    if (const auto* whole = io::json::find(*o, "whole")) v.whole = std::get_if<bool>(&whole->data) && std::get<bool>(whole->data);
    if (const auto* n = io::json::find(*o, "cleared")) {
        const auto* count = std::get_if<double>(&n->data);
        if (count && *count >= 1.0 && *count < 1e9) v.cleared = static_cast<std::size_t>(*count);
    }
    if (const auto* from = io::json::find(*o, "brought"); from && from->array()) {
        for (const auto& b : *from->array()) {
            if (!b.object()) continue;
            Brought one{string_at(*b.object(), "file"), string_at(*b.object(), "id"), {}};
            if (const auto* with = io::json::find(*b.object(), "with"); with && with->array()) {
                for (const auto& id : *with->array()) {
                    if (const auto* s = std::get_if<std::string>(&id.data)) one.with.push_back(*s);
                }
            }
            v.brought.push_back(std::move(one));
        }
    }
    if (v.stamp.id.empty() && !v.is_clearing()) return std::nullopt;
    return v;
}

Value to_value(const Version& v) {
    Object o;
    const auto add = [&o](const char* key, const std::string& text) {
        if (!text.empty()) o.emplace_back(key, Value{text});
    };
    if (v.is_clearing()) o.emplace_back("cleared", Value{static_cast<double>(v.cleared)});
    add("since", v.since);
    add("id", v.stamp.id);
    add("by", v.stamp.by);
    add("at", v.stamp.at);
    add("file", v.stamp.file);
    add("name", v.name);
    add("what", v.what);
    if (!v.brought.empty()) {
        Array from;
        for (const auto& b : v.brought) {
            Array with;
            for (const auto& id : b.with) with.push_back(Value{id});
            from.push_back(Value{Object{{"file", Value{b.file}}, {"id", Value{b.id}}, {"with", Value{std::move(with)}}}});
        }
        o.emplace_back("brought", Value{std::move(from)});
    }
    add("sha256", v.sha256);
    if (v.whole) o.emplace_back("whole", Value{true});
    add("data", v.data);
    return Value{std::move(o)};
}

} // namespace

History::History(const std::string& file) {
    text_ = io::JsonModelIO::study_text(file);
    std::erase(text_, '\r'); // a program may have changed the ends of the lines
    const Stamp shown = stamp_of(text_);
    text_ = without_stamp(text_);

    if (const auto start = file.find(kStart); start != std::string::npos) {
        std::size_t at = file.find('\n', start + 1);
        bool complete = false;
        while (at != std::string::npos) {
            const auto end = file.find('\n', at + 1);
            std::string line = file.substr(at + 1, end == std::string::npos ? end : end - at - 1);
            at = end;
            while (!line.empty() && (line.back() == ',' || line.back() == '\r' || line.back() == ' ')) line.pop_back();
            complete |= line == "  ]";
            if (line == "  ]" || line == "}" || line.empty()) continue;
            std::optional<Version> v;
            try {
                v = version_from(io::json::parse(line));
            } catch (const std::runtime_error&) {
                // Counted below.
            }
            if (v) versions_.push_back(std::move(*v));
            else ++damaged_;
        }
        if (!complete && !damaged_) damaged_ = 1; // cut off between two lines
    }
    // The version on top is the one that the file shows. A file from before the history has only a stamp.
    if (!shown.id.empty() && (versions_.empty() || versions_.front().stamp.id != shown.id)) {
        Version v;
        v.stamp = shown;
        v.stamp.exported.clear();
        versions_.insert(versions_.begin(), std::move(v));
    }
}

std::string History::text_of(std::size_t version) const {
    const auto damaged = [] { return std::runtime_error("This version can't be restored, because the history in the file is damaged."); };
    if (version >= versions_.size() || versions_[version].is_clearing()) throw std::runtime_error("There is no such version.");
    if (version == 0) return text_;
    // Start from the version on top, or from one nearer that is stored whole.
    std::size_t from = version;
    while (from > 0 && !versions_[from].whole) --from;
    std::string text;
    try {
        for (std::size_t i = std::max<std::size_t>(from, 1); i <= version; ++i) {
            const auto& v = versions_[i];
            if (v.data.empty()) throw damaged();
            const std::string_view next = v.whole ? std::string_view() : i == 1 ? std::string_view(text_) : std::string_view(text);
            text = restore(next, from_base64(v.data));
        }
    } catch (const std::runtime_error&) {
        throw damaged();
    }
    if (sha256(text) != versions_[version].sha256) throw damaged();
    return text;
}

std::optional<std::size_t> History::find(const std::string& id) const {
    for (std::size_t i = 0; i < versions_.size(); ++i) {
        if (!id.empty() && !versions_[i].is_clearing() && versions_[i].stamp.id == id) return i;
    }
    return std::nullopt;
}

namespace {

void add_known(std::set<std::string>& all, const Version& v) {
    if (!v.stamp.id.empty()) all.insert(v.stamp.id);
    for (const auto& b : v.brought) {
        all.insert(b.id);
        all.insert(b.with.begin(), b.with.end());
    }
}

} // namespace

std::set<std::string> History::known() const {
    std::set<std::string> all;
    for (const auto& v : versions_) add_known(all, v);
    return all;
}

void History::add(Version version, std::string text) {
    if (!versions_.empty() && !versions_.front().is_clearing()) {
        Version& last = versions_.front();
        std::size_t since_whole = 0;
        for (std::size_t i = 1; i < versions_.size() && !versions_[i].whole; ++i) since_whole += versions_[i].data.size();
        last.whole = since_whole > std::max<std::size_t>(text_.size() / kWholeAgain, 4096);
        last.data = to_base64(difference(last.whole ? std::string_view() : std::string_view(text), text_));
        last.sha256 = sha256(text_);
    }
    version.data.clear();
    version.whole = false;
    text_ = std::move(text);
    version.sha256 = sha256(text_);
    versions_.insert(versions_.begin(), std::move(version));
}

void History::clear(const Stamp& by) {
    Version line;
    line.stamp = {{}, by.by, by.at, {}, {}};
    std::vector<Version> rest;
    for (auto& v : versions_) {
        if (v.is_clearing()) {
            rest.push_back(std::move(v));
        } else {
            ++line.cleared;
            if (!v.stamp.at.empty()) line.since = v.stamp.at;
        }
    }
    if (line.cleared) rest.insert(rest.begin(), std::move(line));
    versions_ = std::move(rest);
}

void History::rename(const std::string& id, const std::string& name) {
    if (const auto i = find(id)) versions_[*i].name = name;
}

std::string History::file_text() const {
    const auto end = text_.rfind("\n}");
    if (end == std::string::npos) throw std::runtime_error("This is not the text of a study.");
    std::string out;
    std::size_t size = end;
    for (const auto& v : versions_) size += v.data.size() + 400;
    out.reserve(size);
    out.append(text_, 0, end);
    out += ",";
    out += kStart;
    for (std::size_t i = 0; i < versions_.size(); ++i) {
        out += i ? ",\n    " : "\n    ";
        io::json::write(out, to_value(versions_[i]));
    }
    return out += "\n  ]\n}\n";
}

// --- Two files -------------------------------------------------------------------------------------------------------------

std::optional<Common> common_version(const History& a, const History& b) {
    struct Candidate {
        std::size_t behind; // how many versions it builds on: the more, the later it is
        const History* in;
        std::size_t version;
    };
    std::vector<Candidate> all;
    for (const auto* h : {&a, &b}) {
        const auto other = (h == &a ? b : a).known();
        std::set<std::string> so_far;
        for (std::size_t i = h->versions().size(); i-- > 0;) {
            const auto& v = h->versions()[i];
            add_known(so_far, v);
            if (!v.is_clearing() && other.contains(v.stamp.id)) all.push_back({so_far.size(), h, i});
        }
    }
    std::stable_sort(all.begin(), all.end(), [](const Candidate& x, const Candidate& y) { return x.behind > y.behind; });
    for (const auto& c : all) {
        try {
            return Common{c.in->versions()[c.version].stamp, c.in->text_of(c.version)};
        } catch (const std::runtime_error&) {
            // Damaged here. The other file can have it too, or an earlier one will do.
        }
    }
    return std::nullopt;
}

Brought brought_from(const History& other, const std::string& file, const History& into) {
    Brought out{file, other.versions().empty() ? std::string() : other.versions().front().stamp.id, {}};
    const auto here = into.known();
    for (const auto& id : other.known()) {
        if (id != out.id && !here.contains(id)) out.with.push_back(id);
    }
    return out;
}

// --- Words -----------------------------------------------------------------------------------------------------------------

namespace {

/// "line", but "CT" stays as it is.
std::string inside(std::string s) {
    const auto capital = [](char c) { return c >= 'A' && c <= 'Z'; };
    if (!s.empty() && capital(s[0]) && (s.size() < 2 || !capital(s[1]))) s[0] = static_cast<char>(s[0] - 'A' + 'a');
    return s;
}

std::string several(const std::string& kind) {
    if (kind.ends_with("s") || kind.ends_with("ch")) return kind + "es";
    if (kind.ends_with("y")) return kind.substr(0, kind.size() - 1) + "ies";
    return kind + "s";
}

} // namespace

std::string describe(const Comparison& changes) {
    if (changes.empty()) return {};
    using What = ItemChange::What;
    constexpr std::size_t kMost = 3;
    struct Group {
        What what;
        RecordKind kind;
        std::vector<const ItemChange*> items;
    };
    const auto is_part = [](const ItemChange& i) { return i.kind > RecordKind::RelayGroup && i.kind <= RecordKind::Differential; };
    // What belongs to a new or deleted relay group goes without saying.
    std::set<int> relays;
    for (const auto& i : changes.items) {
        if (i.kind == RecordKind::RelayGroup && i.what != What::Changed) relays.insert(i.number);
    }
    std::vector<Group> groups;
    bool drawing = false, results = false;
    for (const auto& i : changes.items) {
        if (is_part(i) && relays.contains(i.number)) continue;
        if (i.topic() != Topic::Model) {
            (i.topic() == Topic::Drawing ? drawing : results) = true;
            continue;
        }
        const auto it = std::find_if(groups.begin(), groups.end(), [&i](const Group& g) { return g.what == i.what && g.kind == i.kind; });
        if (it == groups.end()) groups.push_back({i.what, i.kind, {&i}});
        else it->items.push_back(&i);
    }
    std::stable_sort(groups.begin(), groups.end(), [](const Group& a, const Group& b) { return static_cast<int>(a.what) < static_cast<int>(b.what); });

    std::vector<std::string> parts;
    if (!changes.system.empty()) parts.emplace_back("Study settings changed");
    std::size_t rest = 0;
    for (const auto& g : groups) {
        if (parts.size() >= kMost) {
            rest += g.items.size();
            continue;
        }
        const char* did = g.what == What::Added ? " added" : g.what == What::Deleted ? " deleted" : " changed";
        const auto& first = *g.items.front();
        const std::string kind = kind_text(g.kind);
        if (g.items.size() > 1) parts.push_back(std::to_string(g.items.size()) + " " + several(inside(kind)) + did);
        else parts.push_back((parts.empty() ? kind : inside(kind)) + " " + first.name + (first.within.empty() ? "" : " of " + first.within) + did);
    }
    if (parts.empty()) return drawing ? "Drawing changed" : results ? "Results updated" : "Order changed";
    std::string out;
    for (const auto& p : parts) out += (out.empty() ? "" : ", ") + p;
    if (rest) out += ", and " + std::to_string(rest) + " more";
    return out;
}

// --- Files -----------------------------------------------------------------------------------------------------------------

ModelText save_version(const std::string& path, const Study& study, const ModelText* before, const Study* shown, bool own, const Pending& pending) {
    const bool exported = before && !before->state.stamp.exported.empty();
    if (own && exported) throw std::runtime_error("This file is an exported version, which stays as it was sent out. Save under another name.");
    if (!own) keep_issued(path);
    const std::string text = io::JsonModelIO::to_json_string(study);
    ModelText source = before ? *before : ModelText{};
    const Study parsed = before && !shown ? io::JsonModelIO::from_json_string(source.text) : Study{};
    for (int attempt = 0;; ++attempt) {
        History history = before ? History(source.text) : History();
        const Stamp& last = source.state.stamp;
        const bool same = before && !last.id.empty() && !exported && text == history.text() && !pending.clear && pending.brought.empty();
        if (same && own && pending.names.empty() && pending.name.empty()) {
            const auto now = changed_since(path, source.state);
            if (now && now->stamp.id != last.id) throw FileChanged(*now);
            std::error_code ec;
            if (std::filesystem::exists(std::filesystem::path(std::u8string(path.begin(), path.end())), ec)) return source;
        }
        const Stamp stamp = same ? last : new_stamp();
        if (!same) {
            if (before && last.id.empty()) { // saved before versions had an identity. It gets one now
                Version first;
                first.stamp.id = new_identity().text;
                std::string was = history.text();
                history = History();
                history.add(std::move(first), std::move(was));
            }
            if (pending.clear) history.clear(stamp);
            Version version;
            version.stamp = stamp;
            version.stamp.file = file_name(path);
            version.brought = pending.brought;
            if (before) version.what = describe(compare(shown ? *shown : parsed, study));
            history.add(std::move(version), text);
        }
        if (!pending.name.empty()) history.rename(stamp.id, pending.name);
        for (const auto& [id, name] : pending.names) history.rename(id, name);
        ModelText written;
        try {
            written.state = save_model(path, history.file_text(), own ? &source.state : nullptr, &written.text, &stamp);
            return written;
        } catch (const FileChanged& e) {
            // If it is still the same version, then someone only named one. Go on from there. Anything else is for people to decide.
            if (attempt >= 3 || last.id.empty() || e.now().stamp.id != last.id) throw;
            ModelText now = read_model(path);
            if (now.state.stamp.id != last.id || History(now.text).text() != History(source.text).text()) throw;
            source = std::move(now);
        }
    }
}

void export_version(const std::string& path, const Version& version, const std::string& text) {
    keep_issued(path);
    Stamp stamp = version.stamp;
    if (stamp.id.empty()) stamp = new_stamp();
    stamp.exported = new_stamp().at;
    save_model(path, text, nullptr, nullptr, &stamp);
}

} // namespace vail::project
