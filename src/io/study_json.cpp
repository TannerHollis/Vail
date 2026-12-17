#include "study_fields.hpp"

#include <vail/edit/relay_edit.hpp>
#include <vail/edit/records.hpp>
#include <vail/edit/study_edit.hpp>
#include <vail/io/gzip.hpp>
#include <vail/io/json.hpp>
#include <vail/io/model_io.hpp>
#include <vail/protection/coordination.hpp>
#include <vail/study/results.hpp>
#include <vail/study/run.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <limits>
#include <optional>
#include <set>
#include <sstream>
#include <stdexcept>
#include <type_traits>

namespace vail::io {

namespace {

using json::Array;
using json::Object;
using json::Value;

constexpr const char* kFormat = "vail-study";
constexpr const char* kOldFormat = "vale-study"; // the name was once misspelled
constexpr int kVersion = 7; // 2: everything in the model; 3: cases; 4: studies; 5: roles in pilot schemes; 6: identities; 7: history

// ---------------------------------------------------------------------------

struct Writer {
    Object out;

    void operator()(const char* key, bool& v) { out.emplace_back(key, Value{v}); }
    void operator()(const char* key, int& v) { out.emplace_back(key, Value{static_cast<double>(v)}); }
    void operator()(const char* key, double& v) { out.emplace_back(key, Value{v}); }
    void operator()(const char* key, std::string& v) { out.emplace_back(key, Value{v}); }
    void operator()(const char* key, Identity& v) {
        if (!v.empty()) out.emplace_back(key, Value{v.text});
    }
    void operator()(const char* key, Complex& v) { out.emplace_back(key, pair(v.real(), v.imag())); }
    template <std::size_t N>
    void operator()(const char* key, std::array<bool, N>& v) {
        Array arr;
        for (const bool b : v) arr.push_back(Value{b});
        out.emplace_back(key, Value{std::move(arr)});
    }
    void operator()(const char* key, std::vector<std::pair<Real, Real>>& v) {
        Array arr;
        for (const auto& p : v) arr.push_back(pair(p.first, p.second));
        out.emplace_back(key, Value{std::move(arr)});
    }
    template <class E>
    void operator()(const char* key, E& v, E /*last*/) {
        static_assert(std::is_enum_v<E>);
        out.emplace_back(key, Value{static_cast<double>(v)});
    }
    template <class T>
    void operator()(const char* key, T& v) { out.emplace_back(key, describe(v)); }
    template <class T>
    void operator()(const char* key, std::vector<T>& v) {
        Array arr;
        for (const auto& item : v) arr.push_back(describe(item));
        out.emplace_back(key, Value{std::move(arr)});
    }

    template <class T>
    void operator()(const char* key, std::optional<T>& v) {
        if (v) (*this)(key, *v);
    }

    static Value pair(double a, double b) { return Value{Array{Value{a}, Value{b}}}; }

    template <class T>
    static Value describe(T item) {
        Writer w;
        fields(w, item);
        return Value{std::move(w.out)};
    }
};

/// Missing keys keep the struct's default, so files from older versions still open.
struct Reader {
    const Object& in;
    std::string where;

    [[noreturn]] void fail(const std::string& key, const char* what) const {
        throw std::runtime_error((where.empty() ? "" : where + ": ") + "\"" + key + "\" " + what);
    }

    double number(const Value& v, const char* key) const {
        const auto* d = std::get_if<double>(&v.data);
        if (!d) fail(key, "should be a number");
        return *d;
    }

    int integer(const Value& v, const char* key) const {
        const double d = number(v, key);
        if (d != std::floor(d) || std::abs(d) > std::numeric_limits<int>::max()) fail(key, "should be a whole number");
        return static_cast<int>(d);
    }

    const Array& list(const Value& v, const char* key) const {
        if (!v.array()) fail(key, "should be a list");
        return *v.array();
    }

    std::pair<double, double> pair(const Value& v, const char* key) const {
        const Array& a = list(v, key);
        if (a.size() != 2) fail(key, "should be a pair of numbers");
        return {number(a[0], key), number(a[1], key)};
    }

    bool flag(const Value& v, const char* key) const {
        if (const auto* b = std::get_if<bool>(&v.data)) return *b;
        return number(v, key) != 0.0; // version 1 wrote some flags as 0/1
    }

    /// In older files the elements of a relay all share one CT and VT ratio, which is kept with the relay.
    void shared_ratios(protection::RelayGroup& relay) const {
        const auto* f = json::find(in, "transformers");
        if (!f) return;
        if (!f->object()) fail("transformers", "should be an object");
        protection::InstrumentTransformers shared;
        Reader r{*f->object(), where};
        fields(r, shared);
        edit::set_transformers(relay, shared);
    }

    /// Older files only know the two ends of lines and two-winding transformers.
    void old_place(Ref& branch, End& end) const {
        if (const auto* id = json::find(in, "branch_id")) branch.id = integer(*id, "branch_id");
        if (const auto* transformer = json::find(in, "is_transformer"); transformer && flag(*transformer, "is_transformer")) branch.kind = Kind::Transformer2W;
        for (const char* key : {"at_from_terminal", "at_from"}) {
            if (const auto* first = json::find(in, key); first && !flag(*first, key)) end = End::Second;
        }
    }

    void operator()(const char* key, bool& v) {
        if (const auto* f = json::find(in, key)) v = flag(*f, key);
    }
    void operator()(const char* key, int& v) {
        if (const auto* f = json::find(in, key)) v = integer(*f, key);
    }
    void operator()(const char* key, double& v) {
        if (const auto* f = json::find(in, key)) v = number(*f, key);
    }
    void operator()(const char* key, std::string& v) {
        const auto* f = json::find(in, key);
        if (!f) return;
        const auto* s = std::get_if<std::string>(&f->data);
        if (!s) fail(key, "should be text");
        v = *s;
    }
    void operator()(const char* key, Identity& v) { (*this)(key, v.text); }
    void operator()(const char* key, Complex& v) {
        if (const auto* f = json::find(in, key)) {
            const auto p = pair(*f, key);
            v = {p.first, p.second};
        }
    }
    template <std::size_t N>
    void operator()(const char* key, std::array<bool, N>& v) {
        const auto* f = json::find(in, key);
        if (!f) return;
        const Array& a = list(*f, key);
        if (a.size() != N) fail(key, N == 3 ? "should list three true/false values" : "should list four true/false values");
        for (std::size_t i = 0; i < N; ++i) v[i] = flag(a[i], key);
    }
    void operator()(const char* key, std::vector<std::pair<Real, Real>>& v) {
        const auto* f = json::find(in, key);
        if (!f) return;
        v.clear();
        for (const auto& item : list(*f, key)) v.push_back(pair(item, key));
    }
    template <class E>
    void operator()(const char* key, E& v, E last) {
        const auto* f = json::find(in, key);
        if (!f) return;
        const int i = integer(*f, key);
        if (i < 0 || i > static_cast<int>(last)) fail(key, "has an unknown value");
        v = static_cast<E>(i);
    }
    template <class T>
    void operator()(const char* key, T& v) {
        const auto* f = json::find(in, key);
        if (!f) return;
        if (!f->object()) fail(key, "should be an object");
        Reader r{*f->object(), where};
        fields(r, v);
    }
    template <class T>
    void operator()(const char* key, std::optional<T>& v) {
        if (json::find(in, key)) (*this)(key, v.emplace());
    }
    template <class T>
    void operator()(const char* key, std::vector<T>& v) {
        const auto* f = json::find(in, key);
        if (!f) return;
        const Array& a = list(*f, key);
        v.clear();
        for (std::size_t i = 0; i < a.size(); ++i) {
            if (!a[i].object()) fail(key, "should contain objects");
            Reader r{*a[i].object(), (where.empty() ? "" : where + ", ") + key + " entry " + std::to_string(i + 1)};
            T item{};
            fields(r, item);
            if constexpr (std::is_same_v<T, protection::RelayGroup>) r.shared_ratios(item);
            if constexpr (std::is_same_v<T, protection::RelayGroup> || std::is_same_v<T, study::StudyTerminal>) r.old_place(item.branch, item.end);
            v.push_back(std::move(item));
        }
    }
};

template <class T>
void write_section(std::string& out, const char* name, const std::vector<T>& items, bool last = false) {
    out += "  \"";
    out += name;
    out += "\": [";
    for (std::size_t i = 0; i < items.size(); ++i) {
        out += i ? ",\n    " : "\n    ";
        json::write(out, Writer::describe(items[i]));
    }
    out += items.empty() ? "]" : "\n  ]";
    out += last ? "\n" : ",\n";
}

template <class T>
std::set<int> unique_ids(const std::vector<T>& items, const std::string& what) {
    std::set<int> ids;
    for (const auto& item : items) {
        if (item.id < 1) throw std::runtime_error("A " + what + " has no valid number.");
        if (!ids.insert(item.id).second) {
            throw std::runtime_error("Two entries share " + what + " number " + std::to_string(item.id) + ".");
        }
    }
    return ids;
}

void check_references(const SystemStudyBundle& s) {
    const auto& net = s.network;
    const auto need = [&net](int bus, const std::string& what, int id) {
        if (!net.bus_index(bus)) {
            throw std::runtime_error(what + " " + std::to_string(id) + " is connected to bus " + std::to_string(bus) +
                                     ", which is not in the file.");
        }
    };
    unique_ids(net.substations(), "substation");
    const auto line_ids = unique_ids(net.lines(), "line");
    unique_ids(net.transformers_2w(), "transformer");
    unique_ids(net.transformers_3w(), "three-winding transformer");
    unique_ids(net.generators(), "generator");
    unique_ids(net.ibrs(), "inverter");
    unique_ids(net.loads(), "load");
    unique_ids(net.shunts(), "shunt");
    unique_ids(net.grounding_banks(), "grounding bank");
    unique_ids(net.mutuals(), "mutual coupling");
    unique_ids(s.relay_groups, "relay group");

    for (const auto& l : net.lines()) {
        need(l.bus_from, "Line", l.id);
        need(l.bus_to, "Line", l.id);
    }
    for (const auto& x : net.transformers_2w()) {
        need(x.bus_primary, "Transformer", x.id);
        need(x.bus_secondary, "Transformer", x.id);
    }
    for (const auto& x : net.transformers_3w()) {
        need(x.bus_primary, "Three-winding transformer", x.id);
        need(x.bus_secondary, "Three-winding transformer", x.id);
        need(x.bus_tertiary, "Three-winding transformer", x.id);
    }
    for (const auto& g : net.generators()) need(g.bus_id, "Generator", g.id);
    for (const auto& i : net.ibrs()) need(i.bus_id, "Inverter", i.id);
    for (const auto& l : net.loads()) need(l.bus_id, "Load", l.id);
    for (const auto& sh : net.shunts()) need(sh.bus_id, "Shunt", sh.id);
    for (const auto& g : net.grounding_banks()) need(g.bus_id, "Grounding bank", g.id);
    for (const auto& m : net.mutuals()) {
        if (!line_ids.count(m.line1_id) || !line_ids.count(m.line2_id)) {
            throw std::runtime_error("Mutual coupling " + std::to_string(m.id) +
                                     " refers to a line that is not in the file.");
        }
    }
    for (const auto& rg : s.relay_groups) {
        if (!protection::terminal_of(net, rg)) {
            throw std::runtime_error("Relay group " + std::to_string(rg.id) +
                                     " refers to a branch that is not in the file.");
        }
    }

    unique_ids(s.cases.power_flow, "power flow case");
    unique_ids(s.cases.fault, "fault case");
    const auto check_conditions = [&net](const study::Case& c) {
        if (const auto problem = study::conditions_problem(net, c)) throw std::runtime_error("\"" + c.name + "\": " + *problem);
    };
    for (const auto& c : s.cases.power_flow) check_conditions(c);
    for (const auto& c : s.cases.fault) {
        check_conditions(c);
        if (!edit::exists(net, c.at())) {
            throw std::runtime_error("Case \"" + c.name + "\" faults equipment that is not in the file.");
        }
    }

    const auto studies = unique_ids(s.cases.studies, "study");
    const auto contingencies = unique_ids(s.cases.contingencies, "contingency");
    for (const auto& c : s.cases.contingencies) {
        if (!studies.count(c.study_id)) throw std::runtime_error("Contingency \"" + c.name + "\" belongs to a study that is not in the file.");
        check_conditions(c);
    }
    const auto pairs = unique_ids(s.cases.pairs, "coordination pair");
    const auto relay_ids = unique_ids(s.relay_groups, "relay group");
    for (const auto& p : s.cases.pairs) {
        if (!relay_ids.count(p.primary_id) || !relay_ids.count(p.backup_id)) {
            throw std::runtime_error("Coordination pair " + std::to_string(p.id) + " refers to a relay that is not in the file.");
        }
    }
    for (const auto& c : s.cases.coverage) {
        const auto gone = [&net](Ref r) { return !edit::exists(net, r); };
        const auto missing = [&gone](const auto& e) { return std::any_of(e.outages.begin(), e.outages.end(), gone); };
        if (!relay_ids.count(c.relay_id) || std::any_of(c.ruled_out.begin(), c.ruled_out.end(), missing) ||
            std::any_of(c.worst.begin(), c.worst.end(), [&](const auto& w) { return gone(w.line) || missing(w); })) {
            throw std::runtime_error("The coverage of relay " + std::to_string(c.relay_id) + " refers to something that is not in the file.");
        }
    }
    unique_ids(s.cases.pair_cases, "coordination case");
    for (const auto& c : s.cases.pair_cases) {
        if (!pairs.count(c.pair_id)) throw std::runtime_error("Case \"" + c.name + "\" belongs to a coordination pair that is not in the file.");
        check_conditions(c);
        if (!edit::exists(net, c.at())) throw std::runtime_error("Case \"" + c.name + "\" faults equipment that is not in the file.");
    }
}

void read_cases(Reader& r, study::Cases& cases) {
    r("power_flow_cases", cases.power_flow);
    r("fault_cases", cases.fault);
    r("studies", cases.studies);
    r("contingencies", cases.contingencies);
    r("coordination", cases.coordination);
    r("pairs", cases.pairs);
    r("pair_cases", cases.pair_cases);
    r("coverage", cases.coverage);
}

std::filesystem::path utf8_path(const std::string& p) {
    return std::filesystem::path(std::u8string(p.begin(), p.end()));
}

} // namespace

std::string JsonModelIO::to_json_string(const SystemStudyBundle& study) {
    return to_json_string(study.network, study.relay_groups, study.cases);
}

std::string JsonModelIO::to_json_string(
    const NetworkModel& net,
    const std::vector<protection::RelayGroup>& relays,
    const study::Cases& cases) {
    return to_text(net, relays, cases, kVersion);
}

std::string JsonModelIO::fingerprint_text(const NetworkModel& net, const std::vector<protection::RelayGroup>& relays) {
    SystemStudyBundle plain{net, relays, {}, {}};
    edit::clear_identities(plain);
    return to_text(plain.network, plain.relay_groups, {}, 5); // the version when the first fingerprints were stored in files
}

std::string JsonModelIO::to_text(
    const NetworkModel& net,
    const std::vector<protection::RelayGroup>& relays,
    const study::Cases& cases,
    int version) {
    std::string out = std::string("{\n  \"format\": \"") + kFormat + "\",\n  \"version\": " +
                      std::to_string(version) + ",\n  \"base_mva\": ";
    json::write(out, Value{net.base_mva()});
    out += ",\n  \"frequency_hz\": ";
    json::write(out, Value{net.frequency_hz()});
    out += ",\n";
    write_section(out, "substations", net.substations());
    write_section(out, "buses", net.buses());
    write_section(out, "lines", net.lines());
    write_section(out, "mutuals", net.mutuals());
    write_section(out, "transformers_2w", net.transformers_2w());
    write_section(out, "transformers_3w", net.transformers_3w());
    write_section(out, "generators", net.generators());
    write_section(out, "ibrs", net.ibrs());
    write_section(out, "loads", net.loads());
    write_section(out, "shunts", net.shunts());
    write_section(out, "grounding_banks", net.grounding_banks());
    write_section(out, "relay_groups", relays);
    write_section(out, "power_flow_cases", cases.power_flow);
    write_section(out, "fault_cases", cases.fault);
    write_section(out, "studies", cases.studies);
    write_section(out, "contingencies", cases.contingencies);
    out += "  \"coordination\": ";
    json::write(out, Writer::describe(cases.coordination));
    out += ",\n";
    write_section(out, "pairs", cases.pairs);
    write_section(out, "pair_cases", cases.pair_cases);
    write_section(out, "coverage", cases.coverage, true);
    out += "}\n";
    return out;
}

study::Cases JsonModelIO::cases_from_json_string(const std::string& json_text) {
    const Value doc = json::parse(json_text);
    if (!doc.object()) throw std::runtime_error("These are not cases.");
    Reader r{*doc.object(), ""};
    study::Cases cases;
    read_cases(r, cases);
    return cases;
}

json::Value JsonModelIO::results_to_json(const study::StudyResults& results) { return Writer::describe(results); }

study::StudyResults JsonModelIO::results_from_json(const json::Value& value) {
    if (!value.object()) throw std::runtime_error("These are not results.");
    Reader r{*value.object(), ""};
    study::StudyResults out;
    fields(r, out);
    return out;
}

std::string JsonModelIO::study_text(const std::string& file_text) {
    // A line break in a name is written as \n, so these are the keys themselves.
    auto at = std::min(file_text.find("\n  \"history\": ["), file_text.find("\n  \"issued\": {"));
    if (at == std::string::npos) return file_text;
    while (at > 0 && (file_text[at - 1] == '\r' || file_text[at - 1] == ',')) --at;
    return file_text.substr(0, at) + "\n}\n";
}

SystemStudyBundle JsonModelIO::from_json_string(const std::string& json_text) {
    const auto first = json_text.find_first_not_of(" \t\r\n\xEF\xBB\xBF");
    if (first == std::string::npos || json_text[first] != '{') throw std::runtime_error("This is not a Vail study file, or it is damaged.");
    const Value doc = json::parse(study_text(json_text));
    if (!doc.object()) throw std::runtime_error("This is not a Vail study file.");
    Reader r{*doc.object(), ""};

    std::string format;
    int version = 1;
    r("format", format);
    r("version", version);
    const bool recognized = format.empty() ? json::find(*doc.object(), "buses") != nullptr : format == kFormat || format == kOldFormat;
    if (!recognized) throw std::runtime_error("This is not a Vail study file.");
    if (version > kVersion) throw std::runtime_error("This file was saved by a newer version of Vail.");

    SystemStudyBundle s;
    double base = 100.0;
    double freq = 60.0;
    r("base_mva", base);
    r("frequency_hz", freq);
    if (base <= 0.0 || freq <= 0.0) throw std::runtime_error("The system base MVA and frequency must be positive.");
    s.network.set_base_mva(base);
    s.network.set_frequency_hz(freq);

    std::vector<Bus> buses;
    r("buses", buses);
    unique_ids(buses, "bus");
    for (auto& b : buses) s.network.add_bus(std::move(b));
    r("substations", s.network.substations_mut());
    r("lines", s.network.lines_mut());
    r("mutuals", s.network.mutuals_mut());
    r("transformers_2w", s.network.transformers_2w_mut());
    r("transformers_3w", s.network.transformers_3w_mut());
    r("generators", s.network.generators_mut());
    r("ibrs", s.network.ibrs_mut());
    r("loads", s.network.loads_mut());
    r("shunts", s.network.shunts_mut());
    r("grounding_banks", s.network.grounding_banks_mut());

    if (version < 2) {
        for (auto& l : s.network.lines_mut()) {
            l.r2_pu = l.r1_pu;
            l.x2_pu = l.x1_pu;
            l.b2_pu = l.b1_pu;
        }
        s.warnings.emplace_back(
            "This file was saved by an early version of Vail, which did not store loads, shunts, inverters, "
            "substations, three-winding transformers, transformer taps, tertiaries and ratings, or relay settings. "
            "Re-enter them before relying on any results.");
    } else {
        r("relay_groups", s.relay_groups);
        if (version < 5) for (auto& rg : s.relay_groups) edit::pilot_roles_from_names(rg);
    }
    read_cases(r, s.cases);
    check_references(s);
    edit::derive_identities(s);
    return s;
}

bool JsonModelIO::save_file(
    const std::string& filepath,
    const NetworkModel& net,
    const std::vector<protection::RelayGroup>& relays,
    const study::Cases& cases) {
    // Write beside the target and swap, so a failed save never destroys the previous file.
    const std::string text = to_json_string(net, relays, cases);
    const auto target = utf8_path(filepath);
    auto temp = target;
    temp += ".tmp";
    std::error_code ec;
    {
        std::ofstream ofs(temp, std::ios::binary | std::ios::trunc);
        ofs << text;
        ofs.close();
        if (!ofs) {
            std::filesystem::remove(temp, ec);
            return false;
        }
    }
    std::filesystem::rename(temp, target, ec);
    if (!ec) return true;
    std::error_code ignored;
    std::filesystem::remove(temp, ignored);
    return false;
}

SystemStudyBundle JsonModelIO::load_file(const std::string& filepath) {
    std::ifstream ifs(utf8_path(filepath), std::ios::binary);
    if (!ifs) throw std::runtime_error("The file could not be opened.");
    std::ostringstream ss;
    ss << ifs.rdbuf();
    return from_json_string(readable_text(ss.str()));
}

} // namespace vail::io
