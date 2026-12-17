#include "words.hpp"

#include "field_names.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace vail::project {

using io::json::Object;
using io::json::Value;

namespace {

/// What the list puts in front of fields that mean something else in other records.
const char* prefix_of(RecordKind kind) {
    switch (kind) {
        case RecordKind::Bus: return "Bus.";
        case RecordKind::Transformer2W: return "Transformer2W.";
        case RecordKind::Generator: return "Generator.";
        case RecordKind::GroundingBank: return "GroundingBank.";
        case RecordKind::Zone: return "Zone.";
        case RecordKind::FaultCase: return "FaultCase.";
        case RecordKind::PairCase: return "PairCase.";
        case RecordKind::Study: return "Study.";
        case RecordKind::Pair: return "Pair.";
        default: return "";
    }
}

const Field* find_field(const char* prefix, const std::string& field) {
    const auto with = [](const std::string& key) -> const Field* {
        for (const auto& f : all_fields()) {
            if (key == f.key) return &f;
        }
        return nullptr;
    };
    const Field* own = *prefix ? with(prefix + field) : nullptr;
    return own ? own : with(field);
}

constexpr const char* kCoordination = "coordination.";

const Field* find_system_field(const std::string& field) {
    return find_field("", field.starts_with(kCoordination) ? field.substr(std::strlen(kCoordination)) : field);
}

std::string number_text(double v, bool exact) {
    if (exact) {
        std::string out;
        io::json::write(out, Value{v});
        return out;
    }
    char text[40];
    std::snprintf(text, sizeof text, "%.5g", v);
    return text;
}

double number_in(const Object* record, const char* key, double otherwise) {
    const auto* v = record ? io::json::find(*record, key) : nullptr;
    const auto* d = v ? std::get_if<double>(&v->data) : nullptr;
    return d ? *d : otherwise;
}

std::string with_unit(const std::string& text, const char* unit) {
    if (*unit == '\0') return text;
    const bool close = std::strncmp(unit, "°", std::strlen("°")) == 0 || *unit == '%';
    return text + (close ? "" : " ") + unit;
}

template <class T>
const T* with_number(const std::vector<T>& all, int number) {
    const auto it = std::find_if(all.begin(), all.end(), [number](const T& r) { return r.id == number; });
    return it == all.end() ? nullptr : &*it;
}

std::string equipment_text(const Study& study, const Value& v) {
    const auto* o = v.object();
    if (!o) return {};
    return record_name(study, edit::record_kind(static_cast<Kind>(static_cast<int>(number_in(o, "kind", 0)))), static_cast<int>(number_in(o, "id", 0)));
}

std::string text_of(const Shown* from, const Field* f, const Value& value, bool exact) {
    if (const auto* s = std::get_if<std::string>(&value.data)) return s->empty() ? "none" : *s;
    if (const auto* b = std::get_if<bool>(&value.data)) return *b ? "yes" : "no";
    const Show show = f ? f->show : Show::Number;
    const char* unit = f ? f->unit : "";
    if (const auto* d = std::get_if<double>(&value.data)) {
        const int whole = static_cast<int>(std::clamp(*d, -1e9, 1e9));
        if (show == Show::Enum && whole >= 0 && whole < static_cast<int>(f->words.size())) return f->words[static_cast<std::size_t>(whole)];
        if (show == Show::Record && from) return whole > 0 ? record_name(from->study, f->to, whole) : "none";
        double shown = *d;
        if (from && (show == Show::Nameplate || show == Show::NameplateY)) {
            const double base = from->study.network.base_mva();
            const double own = number_in(from->record, "mva_base", base);
            if (base > 0.0 && own > 0.0) shown *= show == Show::Nameplate ? own / base : base / own;
        }
        if (from && show == Show::BankOhms) {
            const auto at = from->study.network.bus_index(static_cast<int>(number_in(from->record, "bus_id", 0)));
            const double kv = at ? from->study.network.buses()[*at].base_kv : 0.0;
            if (kv > 0.0) shown *= kv * kv / from->study.network.base_mva();
            else unit = "pu";
        }
        return with_unit(number_text(shown, exact), unit);
    }
    if (show == Show::Equipment && from && value.object()) return equipment_text(from->study, value);
    const auto* a = value.array();
    if (!a) return "recorded"; // accepted results
    if (show == Show::Equipment && from) {
        std::string out;
        for (const auto& one : *a) out += (out.empty() ? "" : ", ") + equipment_text(from->study, one);
        return out.empty() ? "nothing" : out;
    }
    const auto on = [a](std::size_t i) {
        const auto* b = std::get_if<bool>(&(*a)[i].data);
        return b && *b;
    };
    if (show == Show::Breaker && a->size() == 3) {
        std::string open;
        for (std::size_t i = 0; i < 3; ++i) {
            if (!on(i)) open += "ABC"[i];
        }
        return open.empty() ? "closed" : open.size() == 3 ? "open" : "open in " + open;
    }
    if (show == Show::FaultTypes && a->size() == 4) {
        static constexpr const char* kTypes[] = {"3LG", "LL", "2LG", "1LG"};
        std::string out;
        for (std::size_t i = 0; i < 4; ++i) {
            if (on(i)) out += (out.empty() ? "" : ", ") + std::string(kTypes[i]);
        }
        return out.empty() ? "none" : out;
    }
    if (show == Show::Complex && a->size() == 2) {
        const auto* re = std::get_if<double>(&(*a)[0].data);
        const auto* im = std::get_if<double>(&(*a)[1].data);
        if (re && im) return with_unit(number_text(*re, exact) + (*im < 0.0 ? " − j" : " + j") + number_text(std::abs(*im), exact), unit);
    }
    return a->empty() ? "none" : std::to_string(a->size());
}

} // namespace

const char* kind_text(RecordKind kind) {
    static constexpr const char* kTexts[] = {
        "Substation", "Bus", "Line", "Mutual coupling", "Transformer", "Three-winding transformer", "Generator", "Inverter", "Load", "Shunt", "Grounding bank",
        "Relay group", "Relay", "Overcurrent element", "Distance zone", "Differential element",
        "Power flow case", "Fault case", "Study", "Contingency", "Coordination pair", "Case of a pair", "Reach of a relay"};
    return kTexts[static_cast<int>(kind)];
}

std::optional<std::string> field_text(RecordKind kind, const std::string& field) {
    if (field == "number") return "Number";
    const auto* f = find_field(prefix_of(kind), field);
    return f ? std::optional<std::string>(f->label) : std::nullopt;
}

std::optional<std::string> system_field_text(const std::string& field) {
    const auto* f = find_system_field(field);
    if (!f) return std::nullopt;
    return (field.starts_with(kCoordination) ? "Coordination: " : "") + std::string(f->label);
}

std::string value_text(const Shown& from, RecordKind kind, const std::string& field, const Value& value, bool exact) {
    return text_of(&from, find_field(prefix_of(kind), field), value, exact);
}

std::string system_value_text(const std::string& field, const Value& value, bool exact) { return text_of(nullptr, find_system_field(field), value, exact); }

std::string record_name(const Study& study, RecordKind kind, int number) {
    const auto& net = study.network;
    const auto& cases = study.cases;
    const auto named = [&](const auto& all) {
        const auto* r = with_number(all, number);
        return r && !r->name.empty() ? r->name : kind_text(kind) + (" " + std::to_string(number));
    };
    switch (kind) {
        case RecordKind::Substation: return named(net.substations());
        case RecordKind::Bus: {
            const auto* b = with_number(net.buses(), number);
            return b && !b->name.empty() ? std::to_string(number) + " " + b->name : "Bus " + std::to_string(number);
        }
        case RecordKind::Line: return named(net.lines());
        case RecordKind::Mutual: {
            const auto* m = with_number(net.mutuals(), number);
            return m ? record_name(study, RecordKind::Line, m->line1_id) + " with " + record_name(study, RecordKind::Line, m->line2_id) : "";
        }
        case RecordKind::Transformer2W: return named(net.transformers_2w());
        case RecordKind::Transformer3W: return named(net.transformers_3w());
        case RecordKind::Generator: return named(net.generators());
        case RecordKind::Inverter: return named(net.ibrs());
        case RecordKind::Load: return named(net.loads());
        case RecordKind::Shunt: return named(net.shunts());
        case RecordKind::GroundingBank: return named(net.grounding_banks());
        case RecordKind::RelayGroup: return named(study.relay_groups);
        case RecordKind::Coverage: return record_name(study, RecordKind::RelayGroup, number);
        case RecordKind::PowerFlowCase: return named(cases.power_flow);
        case RecordKind::FaultCase: return named(cases.fault);
        case RecordKind::Study: return named(cases.studies);
        case RecordKind::Contingency: return named(cases.contingencies);
        case RecordKind::Pair: {
            const auto* p = with_number(cases.pairs, number);
            return p ? record_name(study, RecordKind::RelayGroup, p->primary_id) + ", then " + record_name(study, RecordKind::RelayGroup, p->backup_id) : "";
        }
        case RecordKind::PairCase: return named(cases.pair_cases);
        case RecordKind::Device:
        case RecordKind::Overcurrent:
        case RecordKind::Zone:
        case RecordKind::Differential: break;
    }
    return {};
}

} // namespace vail::project
