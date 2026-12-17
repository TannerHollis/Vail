#include <vail/project/merge.hpp>

#include "records.hpp"
#include "words.hpp"

#include <vail/edit/relay_edit.hpp>
#include <vail/study/pairs.hpp>

#include <algorithm>
#include <array>
#include <deque>
#include <functional>
#include <set>
#include <tuple>
#include <string_view>
#include <utility>

// Both sides are written as a list of changes to the version that they started from. Choosing makes one list out of the two, and
// apply() makes the model from it. So that the lists speak of the same things, everything gets a number first that all three versions
// share. The numbers of the result are only given out at the end.

namespace vail::project {

namespace {

using What = ItemChange::What;
using Item = std::pair<RecordKind, std::string>; // the kind and the key
using Numbers = std::map<RecordKind, std::map<int, int>>;

constexpr std::array<Side, 2> kSides{Side::Mine, Side::Theirs};
constexpr std::size_t at(Side s) { return static_cast<std::size_t>(s); }
constexpr Side other(Side s) { return s == Side::Mine ? Side::Theirs : Side::Mine; }

/// The relay group goes with the number of the group, and so does its reach.
RecordKind numbered(RecordKind kind) { return is_part(kind) || kind == RecordKind::Coverage ? RecordKind::RelayGroup : kind; }

bool one_of(std::string_view field, std::initializer_list<std::string_view> all) { return std::find(all.begin(), all.end(), field) != all.end(); }

struct Group {
    std::string id;
    std::string label; // empty: the name of the field
};

/// Which values belong together. Half of an impedance from one person and half from another is one that nobody entered.
Group group_of(RecordKind kind, const FieldChange& f) {
    const std::string_view k = f.field;
    if (f.topic == Topic::Drawing) return {"drawing", "Position on the diagram"};
    if (f.topic == Topic::Results) return {"results", "Results"};
    if (k.ends_with(".order") || k == "number") return {f.field, ""};
    if (is_part(kind)) return {"settings", "Settings"};
    if (one_of(k, {"bus_from", "bus_to", "bus_primary", "bus_secondary", "bus_tertiary", "bus_id"}) && kind != RecordKind::FaultCase && kind != RecordKind::PairCase) {
        return {"connection", "Connection"};
    }
    const Group impedances{"impedances", "Impedances"}, ratings{"ratings", "Ratings"}, windings{"windings", "Windings and grounding"}, taps{"taps", "Taps"};
    switch (kind) {
        case RecordKind::Line:
            if (one_of(k, {"r1_pu", "x1_pu", "b1_pu", "r2_pu", "x2_pu", "b2_pu", "r0_pu", "x0_pu", "b0_pu", "length_miles", "long_line_correction"})) return impedances;
            if (k.starts_with("rate_") || k.starts_with("max_load_") || k.starts_with("conductor")) return ratings;
            break;
        case RecordKind::Mutual: return {"coupling", "Coupling"};
        case RecordKind::Transformer2W:
            if (one_of(k, {"r1_pu", "x1_pu", "r0_pu", "x0_pu", "g_mag_pu", "b_mag_pu", "mva_base", "has_buried_tertiary_delta", "r0_tertiary_pu", "x0_tertiary_pu"})) return impedances;
            if (one_of(k, {"rate_a_mva", "self_cooled_mva", "frequent_faults"})) return ratings;
            [[fallthrough]];
        case RecordKind::Transformer3W:
            if (k.starts_with("z1_") || k.starts_with("z0_")) return impedances;
            if (k.starts_with("conn_") || k.starts_with("rg_") || k.starts_with("xg_") || k.starts_with("zg_")) return windings;
            if (k.starts_with("tap_") || one_of(k, {"phase_shift_deg", "ultc_enabled", "controlled_bus", "v_target_pu", "v_deadband_pu"})) return taps;
            break;
        case RecordKind::Generator:
        case RecordKind::GroundingBank:
            if (one_of(k, {"q_min_mvar", "q_max_mvar"})) return {"limits", "Limits"};
            if (k == "mva_base" || k == "grounded" || (k.ends_with("_pu") && k != "v_set_pu")) return impedances;
            break;
        case RecordKind::Inverter:
            if (one_of(k, {"q_min_mvar", "q_max_mvar"})) return {"limits", "Limits"};
            if (one_of(k, {"mva_rating", "i_max_pu", "k_v1", "k_v2", "inject_negative_sequence", "reactive_priority", "low_voltage_mode", "cease_below_pu"})) return {"behavior", "Behavior in a fault"};
            break;
        case RecordKind::Load:
            if (one_of(k, {"p_mw", "q_mvar"})) return {"power", "Power"};
            if (k.starts_with("zip_")) return {"mix", "Load model"};
            break;
        case RecordKind::Shunt:
            if (one_of(k, {"g_mw", "b_mvar"})) return {"power", "Power"};
            break;
        case RecordKind::RelayGroup:
            if (one_of(k, {"branch", "end"})) return {"place", "Location"};
            if (k.starts_with("pilot_scheme.")) return {"pilot", "Pilot scheme"};
            break;
        case RecordKind::PowerFlowCase:
        case RecordKind::FaultCase:
        case RecordKind::Contingency:
        case RecordKind::PairCase:
            if (one_of(k, {"outages", "restored", "settings", "load_scale", "generation_scale"})) return {"conditions", "Conditions"};
            if (one_of(k, {"where", "bus_id", "line_id", "percent", "type", "r_ohm", "x_ohm"})) return {"fault", "Fault"};
            break;
        default: break;
    }
    return {f.field, ""};
}

/// The same for a field of which only the name is known.
std::string group_of_link(RecordKind kind, const char* field) {
    const bool result = one_of(field, {"accepted", "worst"}) || (kind == RecordKind::Pair && one_of(field, {"primary_id", "backup_id"}));
    return group_of(kind, {field, result ? Topic::Results : Topic::Model, {}, {}, {}, {}}).id;
}

constexpr const char* kOwner = "(owner)"; // a part needs its relay group

struct NamedLink {
    std::string group;
    Item to;
    std::string field;
    bool needed{true}; // without it, the item makes no sense. The others can be cleared
};

/// A line needs its buses. A contingency can do without one of its outages.
bool needed(const char* field) {
    return one_of(field, {"bus_from", "bus_to", "bus_primary", "bus_secondary", "bus_tertiary", "bus_id", "line_id", "line1_id", "line2_id", "branch", "study_id",
                          "primary_id", "backup_id", "pair_id", "relay_id"});
}

struct Version {
    Study study;      // with the shared numbers
    Numbers own;      // shared number: the one in the file
    std::map<Item, int> number; // the shared one; for parts, that of the relay group
    std::map<Item, std::vector<NamedLink>> links;

    [[nodiscard]] bool has(const Item& item) const { return number.contains(item); }
    [[nodiscard]] int own_number(const Item& item) const {
        const auto it = number.find(item);
        return it == number.end() ? 0 : own.at(numbered(item.first)).at(it->second);
    }
};

Version read(const Study& from, const Keys& keys, const std::map<Item, int>& shared) {
    Version out;
    Numbers to;
    for (const auto& [kind, numbers] : keys) {
        if (kind == RecordKind::Coverage) continue; // goes by its relay
        for (const auto& [number, key] : numbers) {
            const int common = shared.at({kind, key});
            to[kind][number] = common;
            out.own[kind][common] = number;
        }
    }
    out.study = from;
    edit::renumber(out.study, to);
    for (const auto& [kind, numbers] : keys) {
        for (const auto& [number, key] : numbers) out.number[{kind, key}] = to.at(numbered(kind)).at(number);
    }
    std::map<std::pair<RecordKind, int>, std::string> key_of;
    for (const auto& [item, number] : out.number) key_of[{item.first, number}] = item.second;
    edit::for_each_identity(out.study, [&](RecordKind kind, int number, const std::string&, Identity& uid) {
        if (!is_part(kind)) return;
        out.number[{kind, uid.text}] = number;
        out.links[{kind, uid.text}].push_back({kOwner, {RecordKind::RelayGroup, key_of.at({RecordKind::RelayGroup, number})}, {}});
    });
    edit::for_each_link(out.study, [&](const edit::Link& link, RecordKind kind, int& number) {
        const auto target = key_of.find({kind, number});
        if (target == key_of.end()) return; // none, or something that isn't there
        const Item owner{link.kind, link.part ? link.part->text : key_of.at({link.kind, link.number})};
        out.links[owner].push_back({group_of_link(link.kind, link.field), {kind, target->second}, link.field, needed(link.field)});
    });
    return out;
}

bool equal(const std::vector<const FieldChange*>& a, const std::vector<const FieldChange*>& b, bool rounded) {
    return a.size() == b.size() && std::all_of(a.begin(), a.end(), [&](const FieldChange* x) {
        return std::any_of(b.begin(), b.end(), [&](const FieldChange* y) {
            return x->field == y->field && x->after.has_value() == y->after.has_value() && (!x->after || same(*x->after, *y->after, rounded));
        });
    });
}

std::string id_of(const Item& item) { return std::to_string(static_cast<int>(item.first)) + "/" + item.second; }

std::string title(RecordKind kind, const std::string& name) { return std::string(kind_text(kind)) + " " + name; }

/// Elements and relays go by their names within a group. Two people who each add a "51P" mean two elements, so one gets another name.
void separate_names(const Study& base, Study& mine, const Study& theirs, const std::string& whose, std::vector<std::string>& notes) {
    const auto with_uid = [](const auto& all, const Identity& uid) -> decltype(&all[0]) {
        const auto it = std::find_if(all.begin(), all.end(), [&uid](const auto& e) { return e.uid == uid; });
        return it == all.end() ? nullptr : &*it;
    };
    struct Rename {
        int relay;
        std::string from;
        std::string to;
        bool device;
    };
    std::vector<Rename> renames;
    for (const auto& rg : mine.relay_groups) {
        const auto* them = with_uid(theirs.relay_groups, rg.uid);
        if (!them) continue;
        const auto* old = with_uid(base.relay_groups, rg.uid);
        protection::RelayGroup all = rg; // with the names of both
        all.oc_elements.insert(all.oc_elements.end(), them->oc_elements.begin(), them->oc_elements.end());
        all.distance_zones.insert(all.distance_zones.end(), them->distance_zones.begin(), them->distance_zones.end());
        all.diff_elements.insert(all.diff_elements.end(), them->diff_elements.begin(), them->diff_elements.end());
        all.devices.insert(all.devices.end(), them->devices.begin(), them->devices.end());
        const auto elements = [](const protection::RelayGroup& relay) {
            std::vector<std::pair<Identity, std::string>> names;
            for (const auto& e : relay.oc_elements) names.emplace_back(e.uid, e.id);
            for (const auto& e : relay.distance_zones) names.emplace_back(e.uid, e.id);
            for (const auto& e : relay.diff_elements) names.emplace_back(e.uid, e.id);
            return names;
        };
        const auto look = [&](const auto& my_names, const auto& their_names, const auto& old_names, bool device) {
            for (const auto& [uid, name] : my_names) {
                const bool taken = std::any_of(their_names.begin(), their_names.end(), [&](const auto& n) { return n.second == name && n.first != uid; });
                const bool mine_to_change = std::find(old_names.begin(), old_names.end(), std::pair{uid, name}) == old_names.end();
                if (!taken || !mine_to_change) continue;
                const std::string free = device ? edit::free_device_name(all) : edit::free_element_name(all, name);
                renames.push_back({rg.id, name, free, device});
                if (device) all.devices.push_back({free, "", "", "", "", "", "", "", true, {}});
                else all.oc_elements.emplace_back().id = free;
                notes.push_back("Both sides have " + std::string(device ? "a relay" : "an element") + " called " + name + " in " + rg.name + ". " + whose + " is now called " + free + ".");
            }
        };
        const auto devices = [](const protection::RelayGroup& relay) {
            std::vector<std::pair<Identity, std::string>> names;
            for (const auto& d : relay.devices) names.emplace_back(d.uid, d.id);
            return names;
        };
        look(devices(rg), devices(*them), old ? devices(*old) : decltype(devices(rg)){}, true);
        look(elements(rg), elements(*them), old ? elements(*old) : decltype(elements(rg)){}, false);
    }
    for (const auto& r : renames) {
        if (r.device) (void)study::rename_device(mine, r.relay, r.from, r.to);
        else study::rename_element(mine, r.relay, r.from, r.to);
    }
}

} // namespace

struct Merge::Parts {
    Side home{Side::Theirs};
    Study base;
    std::array<Study, 2> own; // with their own numbers
    Version before; // the base
    std::array<Version, 2> sides;
    std::array<Comparison, 2> changes;
    std::array<std::map<Item, const ItemChange*>, 2> changed;
    std::array<std::map<Item, std::map<std::string, std::vector<const FieldChange*>>>, 2> groups; // what each side changed, by group
    std::map<Item, int> base_numbers;
    std::map<Item, int> shared;
    std::vector<Item> order; // of all that either side changed, with relay groups before what is in them
    std::deque<FieldChange> numbers; // made here, because both sides already have the shared ones
    std::vector<Decision> decisions;
    std::map<std::string, std::size_t> by_id;
    std::map<Item, std::size_t> whole; // the decision whether an item is there
    std::map<Item, std::map<std::string, std::size_t>> about; // and about its values
    std::vector<std::string> notes;
    bool rounded{false};

    [[nodiscard]] const ItemChange* change_of(Side s, const Item& item) const {
        const auto it = changed[at(s)].find(item);
        return it == changed[at(s)].end() ? nullptr : it->second;
    }
    [[nodiscard]] const std::vector<const FieldChange*>& group(Side s, const Item& item, const std::string& id) const {
        static const std::vector<const FieldChange*> kNone;
        const auto i = groups[at(s)].find(item);
        if (i == groups[at(s)].end()) return kNone;
        const auto g = i->second.find(id);
        return g == i->second.end() ? kNone : g->second;
    }
    /// Who has it, if only one side does.
    [[nodiscard]] std::optional<Side> holder(const Item& item) const {
        const bool mine = sides[0].has(item), theirs = sides[1].has(item);
        return mine == theirs ? std::nullopt : std::optional(mine ? Side::Mine : Side::Theirs);
    }
    /// The relay group, for a part that comes and goes with it because only one side has the group.
    [[nodiscard]] std::optional<Item> with_group(const Item& item) const {
        const auto only = is_part(item.first) ? holder(item) : std::nullopt;
        if (!only) return std::nullopt;
        const Item& group = sides[at(*only)].links.at(item).front().to;
        return holder(group) ? std::optional(group) : std::nullopt;
    }
    /// What something names in the base, in one group of its values, and could do without.
    [[nodiscard]] std::vector<Item> optional_before(const Item& item, const std::string& group) const {
        std::vector<Item> out;
        if (const auto it = before.links.find(item); it != before.links.end()) {
            for (const auto& l : it->second) if (!l.needed && l.group == group) out.push_back(l.to);
        }
        return out;
    }
    /// Nobody made this change: it followed from deleting what the values named.
    [[nodiscard]] bool cleared(Side s, const Item& item, const std::string& id) const {
        const auto& fields = group(s, item, id);
        const auto names = before.links.find(item);
        if (fields.empty() || names == before.links.end()) return false;
        const auto only_less = [](const FieldChange& f) {
            if (!f.before || !f.after) return false;
            const auto *was = f.before->array(), *is = f.after->array();
            if (was && is) {
                return std::all_of(is->begin(), is->end(), [was](const auto& v) { return std::any_of(was->begin(), was->end(), [&v](const auto& w) { return same(v, w, false); }); });
            }
            const auto* number = std::get_if<double>(&f.after->data);
            return number && *number <= 0.0;
        };
        return std::all_of(fields.begin(), fields.end(), [&](const FieldChange* f) {
            return only_less(*f) && std::any_of(names->second.begin(), names->second.end(), [&](const NamedLink& l) { return !l.needed && l.field == f->field && !sides[at(s)].has(l.to); });
        });
    }
    [[nodiscard]] int shared_number(const Item& item) const {
        for (const Side s : kSides) {
            if (const auto it = sides[at(s)].number.find(item); it != sides[at(s)].number.end()) return it->second;
        }
        const ItemChange* c = change_of(Side::Mine, item);
        return c ? c->number : shared.at(item); // deleted by both
    }

    /// What people call it, with the number that they know.
    [[nodiscard]] std::string name_of(const Item& item) const {
        for (const Side s : kSides) {
            if (is_part(item.first)) {
                if (const auto* c = change_of(s, item)) return c->name;
            } else if (sides[at(s)].has(item)) {
                return record_name(own[at(s)], item.first, sides[at(s)].own_number(item));
            }
        }
        const auto it = base_numbers.find(item);
        return it == base_numbers.end() ? std::string() : record_name(base, item.first, it->second);
    }

    void add(Decision d) {
        const std::size_t i = decisions.size();
        by_id[d.id] = i;
        if (!d.system) {
            const Item item{d.kind, d.key};
            if (d.label.empty()) whole[item] = i;
        }
        decisions.push_back(std::move(d));
    }

    static std::vector<Decision::Value> values(const std::vector<const FieldChange*>& mine, const std::vector<const FieldChange*>& theirs, const std::function<std::string(const std::string&)>& label) {
        std::vector<Decision::Value> out;
        std::vector<std::string> fields;
        for (const auto* all : {&mine, &theirs}) {
            for (const auto* f : *all) if (std::find(fields.begin(), fields.end(), f->field) == fields.end()) fields.push_back(f->field);
        }
        for (const auto& field : fields) {
            const auto in = [&field](const std::vector<const FieldChange*>& all) -> const FieldChange* {
                const auto it = std::find_if(all.begin(), all.end(), [&field](const auto* f) { return f->field == field; });
                return it == all.end() ? nullptr : *it;
            };
            const auto *m = in(mine), *t = in(theirs);
            const std::string before = (m ? m : t)->before_text;
            out.push_back({label(field), before, m ? m->after_text : before, t ? t->after_text : before});
        }
        return out;
    }

    void decide_system() {
        std::vector<std::string> fields;
        for (const auto& c : changes) {
            for (const auto& f : c.system) if (std::find(fields.begin(), fields.end(), f.field) == fields.end()) fields.push_back(f.field);
        }
        for (const auto& field : fields) {
            std::array<std::vector<const FieldChange*>, 2> found;
            for (const Side s : kSides) {
                for (const auto& f : changes[at(s)].system) if (f.field == field) found[at(s)].push_back(&f);
            }
            Decision d;
            d.system = true;
            d.id = "study/" + field;
            d.label = system_field_text(field).value_or(field);
            if (!found[0].empty()) d.mine = What::Changed;
            if (!found[1].empty()) d.theirs = What::Changed;
            d.values = values(found[0], found[1], [](const std::string& f) { return system_field_text(f).value_or(f); });
            d.both = d.mine && d.theirs && equal(found[0], found[1], false);
            d.asks = d.mine && d.theirs && !d.both;
            add(std::move(d));
        }
    }

    /// What one side changed in the parts of a relay group that the other side deleted.
    [[nodiscard]] std::vector<const ItemChange*> changed_parts(const Item& group, Side s) const {
        std::vector<const ItemChange*> out;
        for (const auto& i : changes[at(s)].items) {
            if (is_part(i.kind) && i.number == shared_number(group) && i.topic() == Topic::Model) out.push_back(&i);
        }
        return out;
    }

    void decide(const Item& item) {
        if (with_group(item)) return;
        std::array<const ItemChange*, 2> c{change_of(Side::Mine, item), change_of(Side::Theirs, item)};
        ItemChange of_parts; // for a group in which only a part changed
        std::vector<const ItemChange*> parts;
        if (const auto only = holder(item); only && item.first == RecordKind::RelayGroup && base_numbers.contains(item)) {
            parts = changed_parts(item, *only);
            if (!parts.empty() && !c[at(*only)]) {
                of_parts = *c[at(other(*only))];
                of_parts.what = What::Changed;
                of_parts.fields.clear(); // which makes it about the model
                c[at(*only)] = &of_parts;
            }
        }
        const ItemChange& shown = *(c[0] && c[0]->what != What::Deleted ? c[0] : c[1] ? c[1] : c[0]);
        Decision d;
        d.kind = item.first;
        d.key = item.second;
        d.name = name_of(item);
        d.within = shown.within;
        d.relay = is_part(d.kind) || d.kind == RecordKind::RelayGroup ? shared_number(item) : 0;
        const std::string id = id_of(item);
        const bool in_mine = sides[0].has(item), in_theirs = sides[1].has(item);
        const auto label = [&item](const std::string& f) { return field_text(item.first, f).value_or(f); };

        if (in_mine != in_theirs || (!in_mine && !in_theirs)) {
            // Only one side has it, so it is in or out as a whole.
            d.id = id;
            if (c[0]) d.mine = c[0]->what;
            if (c[1]) d.theirs = c[1]->what;
            d.both = !in_mine && !in_theirs;
            const ItemChange* kept = c[in_mine ? 0 : 1];
            d.topic = (kept ? kept : &shown)->topic();
            // If someone worked on it, it can't just go. A search or a move on the diagram isn't worth a question.
            d.asks = d.mine && d.theirs && !d.both && kept->topic() == Topic::Model;
            if (c[0] && c[0]->what != What::Changed && c[1] && c[1]->what != What::Changed) d.topic = shown.topic();
            if (d.mine && d.theirs) {
                std::vector<const FieldChange*> fields;
                if (kept) for (const auto& f : kept->fields) if (f.topic == Topic::Model) fields.push_back(&f);
                static const std::vector<const FieldChange*> kNone;
                d.values = in_mine ? values(fields, kNone, label) : values(kNone, fields, label);
                for (auto& v : d.values) (in_mine ? v.theirs : v.mine).clear();
                for (const auto* i : parts) {
                    static constexpr const char* kWhat[] = {"added", "deleted", "changed"};
                    Decision::Value v{title(i->kind, i->name), i->what == What::Added ? "" : "there", {}, {}};
                    (in_mine ? v.mine : v.theirs) = kWhat[static_cast<int>(i->what)];
                    d.values.push_back(std::move(v));
                }
            } else {
                for (const auto& f : shown.fields) {
                    if (f.topic != Topic::Model) continue;
                    const bool deleted = shown.what == What::Deleted;
                    d.values.push_back({label(f.field), f.before_text, !c[0] ? f.before_text : deleted ? "" : f.after_text, !c[1] ? f.before_text : deleted ? "" : f.after_text});
                }
            }
            add(std::move(d));
            return;
        }
        std::vector<std::string> ids;
        for (const Side s : kSides) {
            if (const auto it = groups[at(s)].find(item); it != groups[at(s)].end()) {
                for (const auto& [g, fields] : it->second) if (std::find(ids.begin(), ids.end(), g) == ids.end()) ids.push_back(g);
            }
        }
        for (const auto& g : ids) {
            const auto &mine = group(Side::Mine, item, g), &theirs = group(Side::Theirs, item, g);
            Decision v = d;
            v.id = id + "/" + g;
            const FieldChange& first = *(mine.empty() ? theirs : mine).front();
            v.label = group_of(item.first, first).label;
            if (v.label.empty()) v.label = first.field == "number" ? "Number" : label(first.field);
            v.topic = first.topic;
            const auto what = [&c](Side s) { return c[at(s)] ? c[at(s)]->what : What::Changed; };
            if (!mine.empty()) v.mine = what(Side::Mine);
            if (!theirs.empty()) v.theirs = what(Side::Theirs);
            v.values = values(mine, theirs, [&label](const std::string& f) { return f == "number" ? std::string("Number") : label(f); });
            v.both = equal(mine, theirs, rounded);
            // Where something is drawn, in which order relays are listed, and what a search found is never worth a question.
            const bool number = g == "number";
            v.asks = v.mine && v.theirs && !v.both && v.topic == Topic::Model && !g.ends_with(".order") && (!number || item.first == RecordKind::Bus);
            v.asks = v.asks && !cleared(Side::Mine, item, g) && !cleared(Side::Theirs, item, g);
            about[item][g] = decisions.size();
            add(std::move(v));
        }
    }
};

Merge::Merge(const Study& base, const Study& mine, const Study& theirs, Side home) {
    auto p = std::make_unique<Parts>();
    p->base = base;
    edit::derive_identities(p->base);
    auto& own = p->own;
    own = {mine, theirs};
    for (auto& s : own) edit::derive_identities(s);
    p->home = home;
    separate_names(p->base, own[at(other(home))], own[at(home)], home == Side::Theirs ? "Yours" : "The other one", p->notes);

    // Numbers that all three share: those of the base, and new ones for the rest.
    const Keys base_keys = keys_of(p->base);
    const std::array<Keys, 2> keys{keys_of(own[0]), keys_of(own[1])};
    std::map<RecordKind, int> last;
    for (const auto* all : {&base_keys, &keys[0], &keys[1]}) {
        for (const auto& [kind, numbers] : *all) {
            for (const auto& [number, key] : numbers) last[kind] = std::max(last[kind], number);
        }
    }
    for (const auto& [kind, numbers] : base_keys) {
        for (const auto& [number, key] : numbers) p->base_numbers[{kind, key}] = number;
    }
    p->shared = p->base_numbers;
    // Their own numbers where possible, because people see them in what names them.
    std::set<std::pair<RecordKind, int>> used;
    for (const auto& [item, number] : p->shared) used.insert({item.first, number});
    for (const Side s : {home, other(home)}) {
        for (const auto& [kind, numbers] : keys[at(s)]) {
            for (const auto& [number, key] : numbers) {
                if (kind == RecordKind::Coverage || p->shared.contains({kind, key})) continue;
                p->shared[{kind, key}] = used.insert({kind, number}).second ? number : ++last[kind];
            }
        }
    }
    p->before = read(p->base, base_keys, p->shared);
    for (const Side s : kSides) {
        p->sides[at(s)] = read(own[at(s)], keys[at(s)], p->shared);
        p->changes[at(s)] = compare(p->base, p->sides[at(s)].study);
        p->rounded = p->rounded || p->changes[at(s)].other_base;
    }

    std::set<Item> listed;
    for (const Side s : kSides) {
        for (const auto& c : p->changes[at(s)].items) {
            const Item item{c.kind, c.key};
            p->changed[at(s)][item] = &c;
            listed.insert(item);
            for (const auto& f : c.fields) p->groups[at(s)][item][group_of(c.kind, f).id].push_back(&f);
        }
        for (const auto& [item, number] : p->base_numbers) {
            if (item.first == RecordKind::Coverage || item.first == RecordKind::Pair || item.first == RecordKind::PairCase || !p->sides[at(s)].has(item)) continue;
            const int now = p->sides[at(s)].own_number(item);
            if (now == number) continue;
            p->numbers.push_back({"number", Topic::Model, io::json::Value{static_cast<double>(number)}, io::json::Value{static_cast<double>(now)}, std::to_string(number), std::to_string(now)});
            p->groups[at(s)][item]["number"].push_back(&p->numbers.back());
            listed.insert(item);
        }
    }
    // As the panel lists them: by kind, with the parts of relay groups right after these. Within a kind by number.
    std::map<Item, std::size_t> place; // in the files, which is the order that the elements of a relay are shown in
    for (const Side s : {home, other(home)}) {
        for (const auto& c : p->changes[at(s)].items) place.emplace(Item{c.kind, c.key}, place.size());
    }
    const auto rank = [&p, &place](const Item& item) { return std::tuple{numbered(item.first) == RecordKind::RelayGroup ? RecordKind::RelayGroup : item.first, p->shared_number(item), item.first, place.contains(item) ? place.at(item) : 0, item.second}; };
    p->order.assign(listed.begin(), listed.end());
    std::sort(p->order.begin(), p->order.end(), [&rank](const Item& a, const Item& b) { return rank(a) < rank(b); });

    p->decide_system();
    for (const auto& item : p->order) {
        if (p->change_of(Side::Mine, item) || p->change_of(Side::Theirs, item)) {
            p->decide(item);
            continue;
        }
        // Only its number is another one, which the comparisons don't see.
        std::array<std::vector<const FieldChange*>, 2> n{p->group(Side::Mine, item, "number"), p->group(Side::Theirs, item, "number")};
        Decision d;
        d.kind = item.first;
        d.key = item.second;
        d.id = id_of(item) + "/number";
        d.name = p->name_of(item);
        d.relay = d.kind == RecordKind::RelayGroup ? p->shared_number(item) : 0;
        d.label = "Number";
        if (!n[0].empty()) d.mine = What::Changed;
        if (!n[1].empty()) d.theirs = What::Changed;
        d.both = equal(n[0], n[1], false);
        d.values = Parts::values(n[0], n[1], [](const std::string&) { return std::string("Number"); });
        const bool deleted = !p->sides[0].has(item) || !p->sides[1].has(item);
        d.asks = d.mine && d.theirs && !d.both && d.kind == RecordKind::Bus && !deleted;
        p->about[item]["number"] = p->decisions.size();
        p->add(std::move(d));
    }

    // Two people often enter the same new line.
    std::array<std::set<std::pair<RecordKind, std::string>>, 2> added;
    for (const Side s : kSides) {
        for (const auto& c : p->changes[at(s)].items) {
            if (c.what != What::Added || c.kind > RecordKind::RelayGroup || c.name.empty() || p->sides[at(other(s))].has({c.kind, c.key})) continue;
            if (c.kind == RecordKind::RelayGroup) { // these are named after their bus, so only the same breaker means the same
                const auto& relays = p->sides[at(s)].study.relay_groups;
                const auto rg = std::find_if(relays.begin(), relays.end(), [&c](const auto& r) { return r.id == c.number; });
                const bool twice = std::any_of(p->sides[at(other(s))].study.relay_groups.begin(), p->sides[at(other(s))].study.relay_groups.end(),
                                               [&](const auto& r) { return r.branch == rg->branch && r.end == rg->end && r.name == c.name; });
                if (!twice) continue;
            }
            added[at(s)].insert({c.kind, c.name});
        }
    }
    for (const auto& what : added[0]) {
        if (added[1].contains(what)) p->notes.push_back("Both sides added something with the same name: " + title(what.first, what.second) + ". If they are the same, leave one of them out.");
    }
    parts_ = std::move(p);
}

Merge::~Merge() = default;
Merge::Merge(Merge&&) noexcept = default;
Merge& Merge::operator=(Merge&&) noexcept = default;

const std::vector<Decision>& Merge::decisions() const { return parts_->decisions; }
bool Merge::by_number() const {
    return std::any_of(parts_->decisions.begin(), parts_->decisions.end(), [](const Decision& d) {
        return !d.both && d.mine == What::Added && d.theirs == What::Added && !d.system && d.kind != RecordKind::Pair && d.kind != RecordKind::Coverage && from_number({d.key});
    });
}

namespace {

/// What is in the result, while it is being worked out.
struct State {
    Side side{Side::Theirs}; // for what only one side has: that side for "in", the other for "out"
    bool firm{false};        // someone chose it, or something that someone chose needs it
    bool open{false};
    bool fell{false};        // it went with something else, and stays that way
    bool tentative{false};   // in only because something open needs it
    std::string because;
};

} // namespace

Merged Merge::resolve(const Choices& choices) const {
    const Parts& p = *parts_;
    std::vector<State> state(p.decisions.size());
    std::set<Item> gone; // of what both sides have, because nothing is left that it could be connected to
    std::set<Item> later; // not in the result, but something names it that can do without. It goes at the end, as if someone deleted it then
    const auto holder = [&p](const Item& item) { return p.holder(item); };

    for (std::size_t i = 0; i < state.size(); ++i) {
        const Decision& d = p.decisions[i];
        State& s = state[i];
        s.side = d.mine && d.theirs ? p.home : d.theirs ? Side::Theirs : Side::Mine;
        const Item item{d.kind, d.key};
        if (!d.system && !d.label.empty() && d.mine && d.theirs && !d.both) {
            const std::string group = d.id.substr(id_of(item).size() + 1);
            if (p.cleared(p.home, item, group)) s.side = other(p.home);
        }
        const auto kept_by = !d.system && d.label.empty() ? holder(item) : std::nullopt;
        if (d.asks && kept_by) s.side = *kept_by; // for now, so that nothing disappears
        else if (kept_by && d.mine && d.theirs) s.side = other(*kept_by);
        if (d.kind == RecordKind::PairCase && kept_by && !d.system) {
            // What a search found belongs together. If both searched, all of it comes from one of them.
            for (const auto& link : p.sides[at(*kept_by)].links.at(item)) {
                const auto values = p.about.find(link.to);
                if (link.to.first != RecordKind::Pair || values == p.about.end() || !values->second.contains("results")) continue;
                const Decision& search = p.decisions[values->second.at("results")];
                if (search.mine && search.theirs && !search.both && d.topic == Topic::Results) s.side = p.home;
            }
        }
        if (const auto chosen = choices.find(d.id); chosen != choices.end() && !d.both) {
            s.side = chosen->second;
            s.firm = true;
        } else {
            s.open = d.asks;
        }
    }

    const auto whole = [&p](const Item& item) -> std::optional<std::size_t> {
        const auto it = p.whole.find(p.with_group(item).value_or(item));
        return it == p.whole.end() ? std::nullopt : std::optional(it->second);
    };
    const auto present = [&](const Item& item) {
        if (gone.contains(item)) return false;
        if (const auto group = p.with_group(item); group && gone.contains(*group)) return false;
        const auto d = whole(item);
        if (d && !p.decisions[*d].both) return holder(item) == state[*d].side;
        return p.sides[0].has(item) && p.sides[1].has(item);
    };
    const auto value_decision = [&p](const Item& item, const std::string& group) -> std::optional<std::size_t> {
        const auto i = p.about.find(item);
        if (i == p.about.end()) return std::nullopt;
        const auto g = i->second.find(group);
        return g == i->second.end() ? std::nullopt : std::optional(g->second);
    };
    const auto item_title = [&p](const Item& item) { return title(item.first, p.name_of(item)); };

    // Everything that names something else needs it in the result. Where that fails, this settles it, the surest cases first.
    struct Broken {
        Item from;
        std::string group;
        Item to;
        bool needed;
        Side side; // whose version names it
    };
    // It is out, and can't come back: that was chosen for it, or for something that it needs.
    const std::function<bool(const Item&)> impossible = [&](const Item& item) {
        if (present(item)) return false;
        const auto d = whole(item);
        if (!d || gone.contains(item) || p.decisions[*d].both || state[*d].firm || state[*d].fell) return true;
        const auto& links = p.sides[at(*holder(item))].links;
        const auto own = links.find(item);
        return own != links.end() && std::any_of(own->second.begin(), own->second.end(), [&](const NamedLink& l) { return l.needed && impossible(l.to); });
    };
    for (;;) {
        std::array<std::vector<Broken>, 4> broken; // by how it is settled
        enum { Falls, Pulls, Quiet, Opens };
        for (const Side s : kSides) {
            for (const auto& [item, links] : p.sides[at(s)].links) {
                if (!present(item)) continue;
                const auto only = holder(item);
                if (only && *only != s) continue;
                const auto in = whole(item);
                for (const auto& link : links) {
                    const auto about = only ? in : value_decision(item, link.group);
                    const bool used = only || (about ? state[*about].side == s : s == Side::Mine); // both say the same if there is no decision
                    const bool possible = !used && about && state[*about].open; // an answer that nobody has given yet
                    if ((!used && !possible) || present(link.to) || (later.contains(link.to) && !link.needed)) continue;
                    if (!link.needed && !only) {
                        // It named this before someone deleted it, so nobody needs it now.
                        const auto old = p.optional_before(item, link.group);
                        if (std::find(old.begin(), old.end(), link.to) != old.end()) {
                            if (used) broken[Falls].push_back({item, kOwner, link.to, false, s});
                            continue;
                        }
                    }
                    const bool settled = impossible(link.to);
                    const bool found = item.first == RecordKind::Pair || item.first == RecordKind::Coverage || (about && p.decisions[*about].topic != Topic::Model);
                    const bool sure = about && state[*about].firm;
                    const bool waits = about && (state[*about].open || state[*about].tentative);
                    if (possible && !settled) continue;
                    const int how = settled ? Falls : sure || waits ? Pulls : found ? Quiet : Opens;
                    broken[static_cast<std::size_t>(how)].push_back({item, link.group, link.to, link.needed, s});
                }
            }
        }
        const auto worst = std::find_if(broken.begin(), broken.end(), [](const auto& b) { return !b.empty(); });
        if (worst == broken.end()) {
            // Where something stays after all, so does what named it.
            bool more = false;
            for (std::size_t i = 0; i < state.size(); ++i) {
                const Decision& d = p.decisions[i];
                State& st = state[i];
                if (d.system || d.label.empty() || st.firm || st.fell || (d.mine && d.theirs)) continue;
                const Item item{d.kind, d.key};
                const std::string group = d.id.substr(id_of(item).size() + 1);
                if (!p.cleared(st.side, item, group)) continue;
                for (const auto& named : p.optional_before(item, group)) {
                    if (p.sides[at(st.side)].has(named) || !present(named)) continue;
                    st = {other(st.side), false, false, true, false, item_title(named)};
                    more = true;
                    break;
                }
            }
            if (more) continue;
            break;
        }
        const auto how = worst - broken.begin();
        for (const auto& b : *worst) {
            if (how == Falls && !b.needed && b.group == kOwner) {
                later.insert(b.to);
            } else if (how == Falls || how == Quiet) {
                const auto only = holder(b.from);
                const auto about = only ? whole(b.from) : value_decision(b.from, b.group);
                if (!b.needed && (only || !about || state[*about].fell)) {
                    later.insert(b.to);
                    continue;
                }
                if (!about || state[*about].fell) {
                    gone.insert(b.from); // neither version of it has something to be connected to
                    continue;
                }
                State& s = state[*about];
                s = {only ? other(*only) : other(b.side), s.firm, false, true, false, item_title(b.to)};
            } else if (const auto target = whole(b.to); target && !present(b.to)) {
                State& s = state[*target];
                s.side = *holder(b.to);
                s.because = item_title(b.from);
                const auto only = holder(b.from);
                const auto about = only ? whole(b.from) : value_decision(b.from, b.group);
                if (how == Opens) s.open = true;
                else if (about && state[*about].firm) s.firm = true, s.open = false;
                else s.tentative = true;
            }
        }
    }

    std::erase_if(later, present); // something else needed it in the end
    // What is only deleted at the end needs all that it names until then.
    for (bool more = true; more;) {
        more = false;
        for (const Item& item : std::set<Item>(later)) {
            for (const Side s : kSides) {
                const auto links = p.sides[at(s)].links.find(item);
                if (links == p.sides[at(s)].links.end()) continue;
                for (const auto& link : links->second) if (!present(link.to)) more = later.insert(link.to).second || more;
            }
        }
    }
    const auto built = [&](const Item& item) { return present(item) || later.contains(item); };

    // One list of changes from two
    Comparison result;
    result.other_base = p.rounded;
    Merged out;
    out.notes = p.notes;
    std::map<Item, int> wished;
    for (std::size_t i = 0; i < state.size(); ++i) {
        const Decision& d = p.decisions[i];
        const State& s = state[i];
        Taken t{s.side, s.open, s.fell || s.tentative || (s.firm && !choices.contains(d.id)), s.because};
        out.open += t.open;
        out.taken.push_back(std::move(t));
        if (!d.system) continue;
        for (const auto& f : p.changes[at(s.side)].system) if ("study/" + f.field == d.id) result.system.push_back(f);
    }
    for (const auto& item : p.order) {
        const bool was = p.base_numbers.contains(item) || (is_part(item.first) && (!p.change_of(Side::Mine, item) || p.change_of(Side::Mine, item)->what != What::Added) &&
                                                          (!p.change_of(Side::Theirs, item) || p.change_of(Side::Theirs, item)->what != What::Added));
        const bool is = built(item);
        if (!was && !is) continue;
        ItemChange c;
        c.kind = item.first;
        c.key = item.second;
        c.number = p.shared_number(item);
        c.what = !was ? What::Added : !is ? What::Deleted : What::Changed;
        c.name = item.second;
        if (is) {
            const auto take = [&](Side s, const std::string& group) {
                for (const auto* f : p.group(s, item, group)) if (f->field != "number") c.fields.push_back(*f);
            };
            if (const auto only = holder(item)) {
                if (const auto it = p.groups[at(*only)].find(item); it != p.groups[at(*only)].end()) {
                    for (const auto& [group, fields] : it->second) take(*only, group);
                }
            } else if (const auto it = p.about.find(item); it != p.about.end()) {
                for (const auto& [group, d] : it->second) take(state[d].side, group);
            }
        }
        result.items.push_back(std::move(c));
    }
    // What fell because nothing is left to connect it to may not have been changed by anyone.
    for (const auto& item : gone) {
        if (later.contains(item) || std::find(p.order.begin(), p.order.end(), item) != p.order.end()) continue;
        ItemChange c;
        c.what = What::Deleted;
        c.kind = item.first;
        c.key = item.second;
        c.number = p.shared_number(item);
        result.items.push_back(std::move(c));
    }

    // Numbers. Those of the home side come first, then what never changed, and then the others.
    struct Wish {
        int rank;
        int number;
        Item item;
        bool operator<(const Wish& o) const { return std::tie(rank, number, item) < std::tie(o.rank, o.number, o.item); }
    };
    std::map<RecordKind, std::vector<Wish>> wishes;
    std::set<Item> all;
    for (const auto& v : p.sides) for (const auto& [item, number] : v.number) if (!is_part(item.first) && item.first != RecordKind::Coverage) all.insert(item);
    for (const auto& item : all) {
        if (!built(item)) continue;
        const auto only = holder(item);
        const auto d = value_decision(item, "number");
        const Side side = only ? *only : d ? state[*d].side : p.home;
        const int number = p.sides[at(side)].own_number(item);
        const auto base = p.base_numbers.find(item);
        const int rank = !present(item) ? 3 : side == p.home && (base == p.base_numbers.end() || base->second != number) ? 0 : base != p.base_numbers.end() && base->second == number ? 1 : 2;
        wishes[item.first].push_back({rank, number, item});
    }
    std::map<Item, int> final_numbers;
    for (auto& [kind, list] : wishes) {
        std::sort(list.begin(), list.end());
        std::set<int> used;
        std::vector<const Wish*> again;
        for (const auto& w : list) {
            if (used.insert(w.number).second) final_numbers[w.item] = w.number;
            else again.push_back(&w);
        }
        for (const auto* w : again) {
            int number = 1;
            if (kind == RecordKind::Bus) number = w->number; // the next free one after it, which keeps the numbers of an area together
            while (used.contains(number)) ++number;
            used.insert(number);
            final_numbers[w->item] = number;
            if (w->rank == 3) continue;
            if (kind == RecordKind::Bus) {
                out.notes.push_back(item_title(w->item) + " is now number " + std::to_string(number) + ", because " + std::to_string(w->number) + " is another bus on the other side.");
            }
        }
    }
    std::set<Item> there;
    for (auto& c : result.items) {
        if (is_part(c.kind) || c.kind == RecordKind::Coverage) continue;
        there.insert({c.kind, c.key});
        if (const auto it = final_numbers.find({c.kind, c.key}); it != final_numbers.end()) c.after_number = it->second;
    }
    for (const auto& [item, number] : final_numbers) {
        if (there.contains(item) || number == p.shared.at(item)) continue;
        ItemChange c;
        c.kind = item.first;
        c.key = item.second;
        c.number = p.shared.at(item);
        c.after_number = number;
        result.items.push_back(std::move(c));
    }
    out.study = apply(p.base, result);
    std::vector<Ref> equipment;
    for (const auto& item : later) {
        const int number = final_numbers.at(item);
        if (item.first == RecordKind::RelayGroup) {
            edit::remove_relay(out.study.relay_groups, number);
        } else if (item.first == RecordKind::Substation) {
            for (auto& b : out.study.network.buses_mut()) if (b.substation_id == number) b.substation_id = 0;
            std::erase_if(out.study.network.substations_mut(), [number](const auto& x) { return x.id == number; });
        } else {
            for (int k = 0; k <= static_cast<int>(Kind::GroundingBank); ++k) {
                if (edit::record_kind(static_cast<Kind>(k)) == item.first) equipment.push_back({static_cast<Kind>(k), number});
            }
        }
    }
    if (!later.empty()) {
        edit::remove(out.study, equipment);
        study::forget_missing_relays(out.study);
    }
    return out;
}

} // namespace vail::project
