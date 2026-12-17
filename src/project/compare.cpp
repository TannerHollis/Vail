#include "records.hpp"
#include "words.hpp"

#include <vail/io/model_io.hpp>

#include <algorithm>
#include <cmath>
#include <functional>
#include <map>
#include <set>
#include <stdexcept>

namespace vail::project {

using io::JsonModelIO;
using io::json::Array;
using io::json::Object;
using io::json::Value;

namespace {

struct Section {
    const char* name; // in the file
    RecordKind kind;
};
constexpr Section kSections[] = {
    {"substations", RecordKind::Substation}, {"buses", RecordKind::Bus}, {"lines", RecordKind::Line}, {"mutuals", RecordKind::Mutual},
    {"transformers_2w", RecordKind::Transformer2W}, {"transformers_3w", RecordKind::Transformer3W}, {"generators", RecordKind::Generator},
    {"ibrs", RecordKind::Inverter}, {"loads", RecordKind::Load}, {"shunts", RecordKind::Shunt}, {"grounding_banks", RecordKind::GroundingBank},
    {"relay_groups", RecordKind::RelayGroup}, {"studies", RecordKind::Study}, {"contingencies", RecordKind::Contingency},
    {"power_flow_cases", RecordKind::PowerFlowCase}, {"fault_cases", RecordKind::FaultCase}, {"pairs", RecordKind::Pair},
    {"pair_cases", RecordKind::PairCase}, {"coverage", RecordKind::Coverage}};
/// Lists within a relay group whose entries are records of their own.
constexpr Section kParts[] = {{"devices", RecordKind::Device}, {"oc_elements", RecordKind::Overcurrent}, {"distance_zones", RecordKind::Zone},
                              {"diff_elements", RecordKind::Differential}};

const char* section_name(RecordKind kind) {
    for (const auto& s : kSections) if (s.kind == kind) return s.name;
    for (const auto& s : kParts) if (s.kind == kind) return s.name;
    return "";
}
const char* number_field(RecordKind kind) { return kind == RecordKind::Coverage ? "relay_id" : "id"; }
bool has_identity(RecordKind kind) { return kind != RecordKind::Pair && kind != RecordKind::Coverage; }

// --- Values ----------------------------------------------------------------------------------------------------------------

int number_of(const Object& record, const char* key) {
    const auto* v = io::json::find(record, key);
    const auto* d = v ? std::get_if<double>(&v->data) : nullptr;
    return d ? static_cast<int>(*d) : 0;
}
std::string text_in(const Object& record, const char* key) {
    const auto* v = io::json::find(record, key);
    const auto* s = v ? std::get_if<std::string>(&v->data) : nullptr;
    return s ? *s : std::string();
}
const Array& list_in(const Object& record, const char* key) {
    static const Array kNone;
    const auto* v = io::json::find(record, key);
    return v && v->array() ? *v->array() : kNone;
}

using Fields = std::vector<std::pair<std::string, Value>>; // in the order of the file

/// The fields of a record, without what tells it apart and without the records in it. Drawings and schemes are taken apart.
void collect(const Object& from, RecordKind kind, const std::string& path, Fields& out) {
    for (const auto& [key, value] : from) {
        if (path.empty() && (key == "uid" || (key == number_field(kind) && !is_part(kind)))) continue;
        if (kind == RecordKind::RelayGroup && std::any_of(std::begin(kParts), std::end(kParts), [&key](const Section& s) { return key == s.name; })) continue;
        if (value.object() && (key == "graphic" || key == "center" || key == "pilot_scheme")) collect(*value.object(), kind, path + key + ".", out);
        else out.emplace_back(path + key, value);
    }
}
Fields fields_of(const Object& record, RecordKind kind) {
    Fields out;
    collect(record, kind, {}, out);
    return out;
}
const Value* value_of(const Fields& fields, const std::string& key) {
    const auto it = std::find_if(fields.begin(), fields.end(), [&key](const auto& f) { return f.first == key; });
    return it == fields.end() ? nullptr : &it->second;
}

/// What a new record of each kind has in every field.
const Fields& blank(RecordKind kind) {
    static const std::map<RecordKind, Fields> all = [] {
        Study s;
        const auto one = [](auto& list) { list.emplace_back(); };
        NetworkModel& n = s.network;
        one(n.substations_mut()); one(n.buses_mut()); one(n.lines_mut()); one(n.mutuals_mut()); one(n.transformers_2w_mut()); one(n.transformers_3w_mut());
        one(n.generators_mut()); one(n.ibrs_mut()); one(n.loads_mut()); one(n.shunts_mut()); one(n.grounding_banks_mut());
        one(s.relay_groups);
        one(s.relay_groups[0].devices); one(s.relay_groups[0].oc_elements); one(s.relay_groups[0].distance_zones); one(s.relay_groups[0].diff_elements);
        study::Cases& c = s.cases;
        one(c.power_flow); one(c.fault); one(c.studies); one(c.contingencies); one(c.pairs); one(c.pair_cases); one(c.coverage);
        const Value doc = io::json::parse(JsonModelIO::to_json_string(s));
        std::map<RecordKind, Fields> out;
        for (const auto& section : kSections) out[section.kind] = fields_of(*list_in(*doc.object(), section.name)[0].object(), section.kind);
        const Object& relay = *list_in(*doc.object(), "relay_groups")[0].object();
        for (const auto& part : kParts) out[part.kind] = fields_of(*list_in(relay, part.name)[0].object(), part.kind);
        return out;
    }();
    return all.at(kind);
}

Topic topic_of(RecordKind kind, const std::string& field, bool found_by_search) {
    if (found_by_search) return Topic::Results;
    if (field.starts_with("graphic.") || field.starts_with("pos_") || field.starts_with("bar_") || field == "has_pos") return Topic::Drawing;
    if (field == "accepted" || field == "searched" || field == "searched_types" || field == "unsolved" || field == "worst") return Topic::Results;
    // Which relays a pair has decides nothing: a search alone also makes a record for it.
    if (kind == RecordKind::Pair && (field == "primary_id" || field == "backup_id" || field == "kind")) return Topic::Results;
    return Topic::Model;
}

// --- Matching --------------------------------------------------------------------------------------------------------------

/// One version, ready to compare: with its numbers as in the first one.
struct Side {
    Study study; // with its own numbers, for names
    Study lined_up;
    Value doc;
    std::map<RecordKind, std::map<std::string, const Object*>> records;
    std::map<RecordKind, std::map<int, int>> own_from_lined_up;

    void read(const Keys& keys, const std::map<RecordKind, std::map<int, int>>& moved) {
        doc = io::json::parse(JsonModelIO::to_json_string(lined_up));
        for (const auto& section : kSections) {
            std::map<int, int> back;
            const RecordKind numbers = section.kind == RecordKind::Coverage ? RecordKind::RelayGroup : section.kind;
            if (const auto it = moved.find(numbers); it != moved.end()) {
                for (const auto& [own, lined] : it->second) back[lined] = own;
            }
            for (const auto& v : list_in(*doc.object(), section.name)) {
                const int number = number_of(*v.object(), number_field(section.kind));
                const auto own = back.find(number);
                const int in_study = own == back.end() ? number : own->second;
                records[section.kind][keys.at(section.kind).at(in_study)] = v.object();
            }
            own_from_lined_up[section.kind] = std::move(back);
        }
    }
    /// Where equipment of the first model is in this one, if it is.
    [[nodiscard]] std::optional<Ref> still_there(Ref ref) const {
        const auto of = own_from_lined_up.find(edit::record_kind(ref.kind));
        if (of == own_from_lined_up.end()) return std::nullopt;
        const auto it = of->second.find(ref.id);
        return it == of->second.end() ? std::nullopt : std::optional<Ref>(Ref{ref.kind, it->second});
    }
    [[nodiscard]] int own_number(RecordKind kind, int lined) const {
        const auto of = own_from_lined_up.find(kind);
        if (of == own_from_lined_up.end()) return lined;
        const auto it = of->second.find(lined);
        return it == of->second.end() ? lined : it->second;
    }
};

std::optional<Ref> place_of(const Study& s, RecordKind kind, int number) {
    switch (kind) {
        case RecordKind::Bus: return Ref{Kind::Bus, number};
        case RecordKind::Line: return Ref{Kind::Line, number};
        case RecordKind::Transformer2W: return Ref{Kind::Transformer2W, number};
        case RecordKind::Transformer3W: return Ref{Kind::Transformer3W, number};
        case RecordKind::Generator: return Ref{Kind::Generator, number};
        case RecordKind::Inverter: return Ref{Kind::Inverter, number};
        case RecordKind::Load: return Ref{Kind::Load, number};
        case RecordKind::Shunt: return Ref{Kind::Shunt, number};
        case RecordKind::GroundingBank: return Ref{Kind::GroundingBank, number};
        case RecordKind::Mutual:
            for (const auto& m : s.network.mutuals()) if (m.id == number) return Ref{Kind::Line, m.line1_id};
            return std::nullopt;
        case RecordKind::RelayGroup:
        case RecordKind::Device:
        case RecordKind::Overcurrent:
        case RecordKind::Zone:
        case RecordKind::Differential:
        case RecordKind::Coverage:
            for (const auto& rg : s.relay_groups) if (rg.id == number) return rg.branch;
            return std::nullopt;
        default: return std::nullopt;
    }
}

struct Comparer {
    Side before;
    Side after;
    Comparison out;

    FieldChange change(const std::string& field, Topic topic, const Value* a, const Value* b, const std::function<std::string(bool later, const Value&, bool exact)>& text) const {
        FieldChange f{field, topic, a ? std::optional<Value>(*a) : std::nullopt, b ? std::optional<Value>(*b) : std::nullopt, {}, {}};
        for (const bool exact : {false, true}) {
            f.before_text = a ? text(false, *a, exact) : "";
            f.after_text = b ? text(true, *b, exact) : "";
            if (f.before_text != f.after_text) return f;
        }
        if (a && b) f.after_text += ", changed"; // such as a list as long as before
        return f;
    }

    void record(RecordKind kind, const std::string& key, const Object* a, const Object* b, int number, const std::string& within) {
        const Fields old = a ? fields_of(*a, kind) : blank(kind);
        const Fields now = b ? fields_of(*b, kind) : blank(kind);
        ItemChange item;
        item.what = !a ? ItemChange::What::Added : !b ? ItemChange::What::Deleted : ItemChange::What::Changed;
        item.kind = kind;
        item.key = key;
        item.number = number;
        const RecordKind numbered = is_part(kind) || kind == RecordKind::Coverage ? RecordKind::RelayGroup : kind;
        if (a) item.before_number = number; // the first model keeps its numbers
        if (b) item.after_number = after.own_number(numbered, number);
        const Object& shown = b ? *b : *a;
        item.name = is_part(kind) ? text_in(shown, "id") : record_name(b ? after.study : before.study, kind, b ? item.after_number : item.before_number);
        item.within = within;
        if (kind == RecordKind::Contingency) item.within = record_name(b ? after.lined_up : before.lined_up, RecordKind::Study, number_of(shown, "study_id"));
        if (a) item.before_place = place_of(before.study, kind, item.before_number);
        if (b) item.after_place = place_of(after.study, kind, item.after_number);
        else if (const auto on = place_of(before.study, kind, number); on && edit::record_kind(on->kind) != kind) item.after_place = after.still_there(*on);

        if (a && b && !is_part(kind) && kind != RecordKind::Coverage && kind != RecordKind::Pair && kind != RecordKind::PairCase && item.before_number != item.after_number) {
            const Value was{static_cast<double>(item.before_number)}, is{static_cast<double>(item.after_number)};
            item.fields.push_back({"number", Topic::Model, was, is, std::to_string(item.before_number), std::to_string(item.after_number)});
        }
        const auto found = [&shown, kind] {
            const auto flag = [&shown](const char* k) {
                const auto* v = io::json::find(shown, k);
                const auto* b = v ? std::get_if<bool>(&v->data) : nullptr;
                return b && *b;
            };
            return kind == RecordKind::PairCase && !flag("custom") && !flag("fixed");
        }();
        const auto text = [&](bool later, const Value& v, bool exact) {
            // Both with the numbers of the first model, so a name is found for what has another number now.
            return value_text({later ? after.lined_up : before.lined_up, later ? b : a}, kind, field_now_, v, exact);
        };
        const auto add = [&](const std::string& field, const Value* x, const Value* y) {
            field_now_ = field;
            item.fields.push_back(change(field, topic_of(kind, field, found), x, y, text));
        };
        for (const auto& [field, value] : now) {
            const Value* was = value_of(old, field);
            if (was && same(*was, value, out.other_base)) continue;
            add(field, a ? was : nullptr, b ? &value : nullptr);
        }
        for (const auto& [field, value] : old) {
            if (!value_of(now, field)) add(field, a ? &value : nullptr, nullptr);
        }
        if (kind == RecordKind::RelayGroup && a && b) orders(item, *a, *b);
        if (item.what == ItemChange::What::Changed && item.fields.empty()) return;
        out.items.push_back(std::move(item));
    }

    /// Added parts come last and the others stay in order, unless it says otherwise.
    void orders(ItemChange& item, const Object& a, const Object& b) const {
        for (const auto& part : kParts) {
            const auto uids = [&part](const Object& relay) {
                std::vector<std::string> all;
                for (const auto& v : list_in(relay, part.name)) all.push_back(text_in(*v.object(), "uid"));
                return all;
            };
            const auto old = uids(a), now = uids(b);
            std::vector<std::string> expected;
            for (const auto& u : old) if (std::find(now.begin(), now.end(), u) != now.end()) expected.push_back(u);
            for (const auto& u : now) if (std::find(old.begin(), old.end(), u) == old.end()) expected.push_back(u);
            if (expected == now) continue;
            const auto list = [](const std::vector<std::string>& all) {
                Array out;
                for (const auto& u : all) out.push_back(Value{u});
                return Value{std::move(out)};
            };
            const auto names = [&part](const Object& relay) {
                std::string all;
                for (const auto& v : list_in(relay, part.name)) all += (all.empty() ? "" : ", ") + text_in(*v.object(), "id");
                return all;
            };
            item.fields.push_back({std::string(part.name) + ".order", Topic::Model, list(old), list(now), names(a), names(b)});
        }
    }

    void parts(const Object* a, const Object* b, int number) {
        const std::string within = record_name(b ? after.study : before.study, RecordKind::RelayGroup, b ? after.own_number(RecordKind::RelayGroup, number) : number);
        for (const auto& part : kParts) {
            std::map<std::string, const Object*> old;
            if (a) for (const auto& v : list_in(*a, part.name)) old[text_in(*v.object(), "uid")] = v.object();
            if (b) {
                for (const auto& v : list_in(*b, part.name)) {
                    const std::string uid = text_in(*v.object(), "uid");
                    const auto was = old.find(uid);
                    record(part.kind, uid, was == old.end() ? nullptr : was->second, v.object(), number, within);
                    if (was != old.end()) old.erase(was);
                }
            }
            for (const auto& [uid, record_before] : old) record(part.kind, uid, record_before, nullptr, number, within);
        }
    }

    void system() {
        const auto compare_fields = [this](const Object& a, const Object& b, const std::string& path) {
            for (const auto& [key, value] : b) {
                const auto* was = io::json::find(a, key);
                if (was && same(*was, value, false)) continue;
                const std::string field = path + key;
                out.system.push_back(change(field, Topic::Model, was, &value, [&field](bool, const Value& v, bool exact) { return system_value_text(field, v, exact); }));
            }
        };
        const auto of_system = [](const Study& s) { return Object{{"base_mva", Value{s.network.base_mva()}}, {"frequency_hz", Value{s.network.frequency_hz()}}}; };
        compare_fields(of_system(before.study), of_system(after.study), "");
        compare_fields(*io::json::find(*before.doc.object(), "coordination")->object(), *io::json::find(*after.doc.object(), "coordination")->object(), "coordination.");
    }

    void run() {
        const Keys old_keys = keys_of(before.study), new_keys = keys_of(after.study);
        std::map<RecordKind, std::map<int, int>> moved;
        for (const auto& [kind, numbers] : new_keys) {
            if (kind == RecordKind::Coverage) continue; // goes by its relay
            std::map<std::string, int> known;
            int free = 0;
            if (const auto it = old_keys.find(kind); it != old_keys.end()) {
                for (const auto& [number, key] : it->second) {
                    known[key] = number;
                    free = std::max(free, number);
                }
            }
            for (const auto& [number, key] : numbers) free = std::max(free, number);
            for (const auto& [number, key] : numbers) {
                const auto it = known.find(key);
                // Something new keeps its number if the first model has none like it. A merge relies on that.
                const auto taken = old_keys.find(kind);
                const bool fits = taken == old_keys.end() || !taken->second.contains(number);
                moved[kind][number] = it != known.end() ? it->second : fits ? number : ++free;
                if (it != known.end() && has_identity(kind) && from_number({key})) out.by_number = true;
            }
        }
        before.lined_up = before.study;
        after.lined_up = after.study;
        out.other_base = before.study.network.base_mva() != after.study.network.base_mva();
        if (out.other_base) edit::rebase_mva(after.lined_up.network, before.study.network.base_mva());
        edit::renumber(after.lined_up, moved);
        before.read(old_keys, {});
        after.read(new_keys, moved);

        system();
        for (const auto& section : kSections) {
            auto& old = before.records[section.kind];
            for (const auto& v : list_in(*after.doc.object(), section.name)) { // in the order of the file
                const Object* b = v.object();
                const int number = number_of(*b, number_field(section.kind));
                const RecordKind numbered = section.kind == RecordKind::Coverage ? RecordKind::RelayGroup : section.kind;
                const std::string& key = new_keys.at(section.kind).at(after.own_number(numbered, number));
                const auto was = old.find(key);
                const Object* a = was == old.end() ? nullptr : was->second;
                record(section.kind, key, a, b, number, {});
                if (section.kind == RecordKind::RelayGroup) parts(a, b, number);
                if (was != old.end()) old.erase(was);
            }
            for (const auto& [key, a] : old) {
                const int number = number_of(*a, number_field(section.kind));
                record(section.kind, key, a, nullptr, number, {});
                if (section.kind == RecordKind::RelayGroup) parts(a, nullptr, number);
            }
        }
    }

private:
    std::string field_now_;
};

// --- Making changes --------------------------------------------------------------------------------------------------------

/// Put a value where a path such as "graphic.center.x" leads, or take it away.
void put(Object& record, const std::string& path, const std::optional<Value>& value) {
    const auto dot = path.find('.');
    const std::string key = path.substr(0, dot);
    auto it = std::find_if(record.begin(), record.end(), [&key](const auto& f) { return f.first == key; });
    if (dot != std::string::npos) {
        if (it == record.end()) it = record.insert(record.end(), {key, Value{Object{}}});
        put(std::get<Object>(it->second.data), path.substr(dot + 1), value);
    } else if (!value) {
        if (it != record.end()) record.erase(it);
    } else if (it != record.end()) {
        it->second = *value;
    } else {
        record.emplace_back(key, *value);
    }
}

Array& list_to_change(Object& record, const char* key) {
    for (auto& [k, v] : record) {
        if (k == key) return std::get<Array>(v.data);
    }
    record.emplace_back(key, Value{Array{}});
    return std::get<Array>(record.back().second.data);
}

} // namespace

bool is_part(RecordKind kind) {
    return std::any_of(std::begin(kParts), std::end(kParts), [kind](const Section& s) { return s.kind == kind; });
}
/// With `rounded`, numbers that only differ by the last digits are the same: both went through a change of base.
bool same(const Value& a, const Value& b, bool rounded) {
    if (a.data.index() != b.data.index()) return false;
    if (const auto* x = std::get_if<double>(&a.data)) {
        const double y = std::get<double>(b.data);
        return *x == y || (rounded && std::abs(*x - y) <= 1e-9 * std::max(std::abs(*x), std::abs(y)));
    }
    if (const auto* x = a.array()) {
        return std::equal(x->begin(), x->end(), b.array()->begin(), b.array()->end(), [rounded](const Value& p, const Value& q) { return same(p, q, rounded); });
    }
    if (const auto* x = a.object()) {
        return std::equal(x->begin(), x->end(), b.object()->begin(), b.object()->end(),
                          [rounded](const auto& p, const auto& q) { return p.first == q.first && same(p.second, q.second, rounded); });
    }
    if (const auto* s = std::get_if<std::string>(&a.data)) return *s == std::get<std::string>(b.data);
    if (const auto* f = std::get_if<bool>(&a.data)) return *f == std::get<bool>(b.data);
    return true;
}

Keys keys_of(Study& s) {
    Keys keys;
    edit::for_each_identity(s, [&keys](RecordKind kind, int number, const std::string& name, Identity& uid) {
        if (name.empty() && !is_part(kind)) keys[kind][number] = uid.text;
    });
    const auto relay = [&keys](int number) {
        const auto& relays = keys[RecordKind::RelayGroup];
        const auto it = relays.find(number);
        return it == relays.end() ? "?" + std::to_string(number) : it->second;
    };
    for (const auto& p : s.cases.pairs) {
        keys[RecordKind::Pair][p.id] = relay(p.primary_id) + " > " + relay(p.backup_id) + " > " + std::to_string(static_cast<int>(p.kind));
    }
    std::set<std::string> used;
    for (const auto& c : s.cases.pair_cases) {
        if (c.custom) continue;
        std::string key = keys[RecordKind::Pair][c.pair_id] + " > " + c.check.primary + " > " + c.check.backup + " > " + std::to_string(static_cast<int>(c.type));
        while (!used.insert(key).second) key += "+";
        keys[RecordKind::PairCase][c.id] = key;
    }
    for (const auto& c : s.cases.coverage) keys[RecordKind::Coverage][c.relay_id] = relay(c.relay_id);
    return keys;
}

Topic ItemChange::topic() const {
    // Something new with nothing in it but a place is still something new, unless all it has came from a search.
    if (what != What::Changed && !fields.empty() && std::none_of(fields.begin(), fields.end(), [](const auto& f) { return f.topic == Topic::Results; })) return Topic::Model;
    if (fields.empty()) return kind == RecordKind::PairCase || kind == RecordKind::Coverage || kind == RecordKind::Pair ? Topic::Results : Topic::Model;
    Topic out = Topic::Results;
    for (const auto& f : fields) out = std::min(out, f.topic);
    return out;
}

std::size_t Comparison::count(Topic topic) const {
    return static_cast<std::size_t>(std::count_if(items.begin(), items.end(), [topic](const ItemChange& i) { return i.topic() == topic; })) +
           (topic == Topic::Model && !system.empty() ? 1 : 0);
}

Comparison compare(const Study& before, const Study& after) {
    Comparer c;
    c.before.study = before;
    c.after.study = after;
    edit::derive_identities(c.before.study);
    edit::derive_identities(c.after.study);
    c.run();
    return std::move(c.out);
}

Study apply(const Study& before, const Comparison& changes) {
    Study start = before;
    edit::derive_identities(start);
    Value doc = io::json::parse(JsonModelIO::to_json_string(start));
    Object& top = std::get<Object>(doc.data);
    std::optional<double> base;
    for (const auto& f : changes.system) {
        if (f.field == "base_mva") base = std::get<double>(f.after->data); // last, with every impedance
        else put(top, f.field, f.after);
    }

    std::map<RecordKind, std::map<int, int>> numbers;
    for (const auto& item : changes.items) {
        Array* list = nullptr;
        if (is_part(item.kind)) {
            for (auto& relay : list_to_change(top, "relay_groups")) {
                if (number_of(*relay.object(), "id") == item.number) list = &list_to_change(std::get<Object>(relay.data), section_name(item.kind));
            }
            if (!list) continue; // gone with its relay group
        } else {
            list = &list_to_change(top, section_name(item.kind));
            if (item.kind != RecordKind::Coverage && item.after_number != 0 && item.after_number != item.number) numbers[item.kind][item.number] = item.after_number;
        }
        const auto is_it = [&item](const Value& v) {
            return is_part(item.kind) ? text_in(*v.object(), "uid") == item.key : number_of(*v.object(), number_field(item.kind)) == item.number;
        };
        if (item.what == ItemChange::What::Deleted) {
            std::erase_if(*list, is_it);
            continue;
        }
        auto it = std::find_if(list->begin(), list->end(), is_it);
        if (item.what == ItemChange::What::Added) {
            Object fresh;
            if (!is_part(item.kind)) fresh.emplace_back(number_field(item.kind), Value{static_cast<double>(item.number)});
            if (has_identity(item.kind)) fresh.emplace_back("uid", Value{item.key});
            it = list->insert(list->end(), Value{std::move(fresh)});
        }
        if (it == list->end()) throw std::runtime_error(std::string(kind_text(item.kind)) + " " + item.name + " is not in this model, so it can't be changed.");
        for (const auto& f : item.fields) {
            if (f.field != "number" && !f.field.ends_with(".order")) put(std::get<Object>(it->data), f.field, f.after);
        }
    }
    for (const auto& item : changes.items) { // once all parts are there
        for (const auto& f : item.fields) {
            if (!f.field.ends_with(".order")) continue;
            for (auto& relay : list_to_change(top, "relay_groups")) {
                if (number_of(*relay.object(), "id") != item.number) continue;
                Array& parts = list_to_change(std::get<Object>(relay.data), f.field.substr(0, f.field.find('.')).c_str());
                const Array& order = *f.after->array();
                const auto rank = [&order](const Value& v) {
                    const std::string uid = text_in(*v.object(), "uid");
                    return std::find_if(order.begin(), order.end(), [&uid](const Value& o) { return std::get<std::string>(o.data) == uid; }) - order.begin();
                };
                std::stable_sort(parts.begin(), parts.end(), [&rank](const Value& a, const Value& b) { return rank(a) < rank(b); });
            }
        }
    }

    std::string text;
    io::json::write(text, doc);
    Study out = JsonModelIO::from_json_string(text);
    edit::renumber(out, numbers);
    if (base) edit::rebase_mva(out.network, *base);
    return out;
}

} // namespace vail::project
