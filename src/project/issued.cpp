#include <vail/project/issued.hpp>

#include "records.hpp"

#include <vail/io/model_io.hpp>
#include <vail/study/run.hpp>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <map>
#include <set>
#include <stdexcept>
#include <utility>

namespace vail::project {

namespace {

using About = ResultLine::About;
using State = ResultLine::State;
using Numbers = std::map<RecordKind, std::map<int, int>>;
using io::json::Object;
using io::json::Value;
using study::PairVerdict;

constexpr std::string_view kStart = "\n  \"issued\": ";

std::string fixed(Real value, int decimals) {
    char buffer[64];
    std::snprintf(buffer, sizeof buffer, "%.*f", decimals, value);
    return buffer;
}

std::string counted(std::size_t n, const std::string& one, const std::string& more) { return n == 1 ? "1 " + one : std::to_string(n) + " " + more; }

template <class T>
const T* with_id(const std::vector<T>& all, int id) {
    const auto it = std::find_if(all.begin(), all.end(), [id](const T& t) { return t.id == id; });
    return it == all.end() ? nullptr : &*it;
}

/// The study alone, whatever a program did to the ends of the lines.
std::string plain_text(const std::string& file_text) {
    std::string text = io::JsonModelIO::study_text(file_text);
    std::erase(text, '\r');
    return without_stamp(text);
}

std::string seal(const std::string& plain, const std::string& results) { return sha256(plain + results); }

} // namespace

std::string program_version() { return VAIL_VERSION; }

// --- The file --------------------------------------------------------------------------------------------------------------

std::optional<Issued> issued_of(const std::string& file_text) {
    const auto start = file_text.find(kStart);
    if (start == std::string::npos) return std::nullopt;
    const auto from = start + kStart.size();
    const auto end = file_text.find_first_of("\r\n", from);
    Issued out;
    try {
        const Value block = io::json::parse(file_text.substr(from, end == std::string::npos ? end : end - from));
        if (!block.object()) throw std::runtime_error("no object");
        const auto text = [&block](const char* key) {
            const auto* v = io::json::find(*block.object(), key);
            const auto* s = v ? std::get_if<std::string>(&v->data) : nullptr;
            return s ? *s : std::string();
        };
        const auto* results = io::json::find(*block.object(), "results");
        if (!results) throw std::runtime_error("no results");
        out.by = text("by");
        out.at = text("at");
        out.vail = text("vail");
        out.results = io::JsonModelIO::results_from_json(*results);
        std::string written;
        io::json::write(written, *results);
        out.intact = text("sha256") == seal(plain_text(file_text), written);
    } catch (const std::runtime_error&) {
        throw std::runtime_error("The results in this issued study are damaged.");
    }
    return out;
}

void keep_issued(const std::string& path) {
    std::error_code ec;
    if (!std::filesystem::exists(std::filesystem::path(std::u8string(path.begin(), path.end())), ec)) return;
    bool issued = false;
    try {
        issued = !glance(path).stamp.exported.empty() && read_model(path).text.find(kStart) != std::string::npos;
    } catch (const std::runtime_error&) {
        return; // whoever writes it finds out what is wrong
    }
    if (issued) throw std::runtime_error(file_name(path) + " is an issued study, which stays as it is. Choose another name.");
}

void issue_version(const std::string& path, const Version& version, const std::string& study_text, const study::StudyResults& results) {
    if (results.flows.empty() && results.pairs.empty() && results.coverage.empty()) throw std::runtime_error("There are no studies with results to issue.");
    keep_issued(path);
    Stamp stamp = version.stamp;
    const Stamp now = new_stamp();
    if (stamp.id.empty()) stamp = now;
    stamp.exported = now.at;

    const std::string plain = plain_text(study_text);
    const auto end = plain.rfind("\n}");
    if (end == std::string::npos) throw std::runtime_error("This is not the text of a study.");
    const Value stored = io::JsonModelIO::results_to_json(results);
    std::string written;
    io::json::write(written, stored);
    std::string text = plain.substr(0, end) + "," + std::string(kStart);
    io::json::write(text, Value{Object{{"by", Value{now.by}}, {"at", Value{now.at}}, {"vail", Value{program_version()}}, {"sha256", Value{seal(plain, written)}}, {"results", stored}}});
    save_model(path, text + "\n}\n", nullptr, nullptr, &stamp);
}

std::vector<std::string> issue_warnings(const Study& study, const study::StudyResults& results) {
    std::size_t unsearched = 0, old = 0, unsolved = 0, unaccepted = 0;
    const auto& cases = study.cases;
    for (const auto& r : results.flows) {
        const auto* c = with_id(cases.contingencies, r.contingency_id);
        if (!r.numbers) ++unsolved;
        else if (c && (!c->accepted || !r.changes.empty())) ++unaccepted;
    }
    for (const auto& p : results.pairs) {
        if (!p.problem.empty()) {
            ++unsolved;
            continue;
        }
        unsearched += !p.searched;
        old += p.search_again;
        for (const auto& r : p.cases) {
            const auto* c = with_id(cases.pair_cases, r.case_id);
            if (!r.result) ++unsolved;
            else if (c && (!c->accepted || !r.changes.empty())) ++unaccepted;
        }
    }
    for (const auto& r : results.coverage) {
        if (!r.problem.empty()) continue; // such as a relay without elements that look into a line
        unsearched += !r.searched;
        old += r.search_again;
    }
    std::vector<std::string> out;
    if (unsearched) out.push_back("The worst cases were never searched for " + counted(unsearched, "pair or relay.", "pairs and relays."));
    if (old) out.push_back("The model changed since the search for " + counted(old, "pair or relay.", "pairs and relays."));
    if (unsolved) out.push_back(counted(unsolved, "case has no solution.", "cases have no solution."));
    if (unaccepted) out.push_back("Nobody accepted " + counted(unaccepted, "result.", "results."));
    return out;
}

// --- Words -----------------------------------------------------------------------------------------------------------------

namespace {

const char* fault_name(shortcircuit::FaultType type) {
    static constexpr const char* kNames[] = {"3LG", "3L", "1LG A", "1LG B", "1LG C", "LL B-C", "LL C-A", "LL A-B", "2LG B-C", "2LG C-A", "2LG A-B",
                                             "1 open A", "1 open B", "1 open C", "2 open B-C", "2 open C-A", "2 open A-B"};
    const auto i = static_cast<std::size_t>(type);
    return i < std::size(kNames) ? kNames[i] : "Fault";
}

std::string place_of(const NetworkModel& net, const study::FaultSetup& f) {
    using Where = shortcircuit::FaultLocationKind;
    std::string out = "fault on " + study::name_of(net, f.at());
    if (f.where == Where::LineEndFrom || f.where == Where::LineEndTo) out += " at its far end, with the breaker there open";
    else if (f.where != Where::Bus) out += " at " + fixed(f.percent, 0) + "%";
    if (f.r_ohm > 0.0) out += " through " + fixed(f.r_ohm, 1) + " ohms";
    return out;
}

std::string conditions_of(const NetworkModel& net, const study::Case& c) {
    std::vector<std::string> parts;
    if (c.load_scale != 1.0) parts.push_back("load " + fixed(100.0 * c.load_scale, 0) + "%");
    if (c.generation_scale != 1.0) parts.push_back("generation " + fixed(100.0 * c.generation_scale, 0) + "%");
    parts.push_back(c.outages.empty() ? "nothing out" : study::outages_name(net, c.outages));
    for (const Ref& r : c.restored) parts.push_back(study::name_of(net, r) + " in service");
    if (!c.settings.empty()) parts.push_back(counted(c.settings.size(), "value of its own", "values of its own"));
    std::string out;
    for (const auto& p : parts) out += (out.empty() ? "" : ", ") + p;
    return out;
}

std::string relay_name(const Study& s, int id) {
    const auto* rg = with_id(s.relay_groups, id);
    return rg && !rg->name.empty() ? rg->name : "Relay " + std::to_string(id);
}

std::string pair_text(const Study& s, const study::PairKey& key) {
    return relay_name(s, key.primary_id) + (key.kind == study::PairKind::Time ? ", then " : " blocks ") + relay_name(s, key.backup_id);
}

bool bad(const study::PairResult& r) {
    using V = PairVerdict;
    return r.verdict == V::PrimarySilent || r.verdict == V::BothSilent || r.verdict == V::Short || r.verdict == V::Overreach;
}

std::string text_of(study::PairKind kind, const study::ElementPair& check, const study::PairResult& r) {
    using V = PairVerdict;
    const bool time = kind == study::PairKind::Time;
    const std::string margin = !r.margin ? "" : protection::in_seconds(kind, check) ? fixed(*r.margin, 3) + " s" : fixed(*r.margin, 2) + " x";
    const auto with = [&margin](const std::string& text) { return margin.empty() ? text : margin + ", " + text; };
    switch (r.verdict) {
        case V::PrimarySilent: return time ? "The primary does not operate" : "The reverse element does not pick up";
        case V::BothSilent: return "Neither relay operates";
        case V::Short: return with(time ? "margin too short" : "less sensitive than the other end");
        case V::Overreach: return with("the backup's zone reaches past the primary's");
        case V::Unseen: return "The backup does not see the fault";
        case V::Good: return with(check == protection::kBackupSees ? "seen by the backup" : "good");
        case V::BackupSilent: return time ? "The backup does not operate" : "The other end does not pick up";
        case V::NotInvolved: break;
    }
    return "Not involved";
}

std::string limits_text(const study::FlowOutcome& r) {
    std::vector<std::string> parts;
    if (r.low) parts.push_back(counted(static_cast<std::size_t>(r.low), "low voltage", "low voltages"));
    if (r.high) parts.push_back(counted(static_cast<std::size_t>(r.high), "high voltage", "high voltages"));
    if (r.overloaded) parts.push_back(counted(static_cast<std::size_t>(r.overloaded), "overload", "overloads"));
    if (r.swing_over) parts.emplace_back("swing bus beyond its Mvar limits");
    std::string out;
    for (const auto& p : parts) out += (out.empty() ? "" : ", ") + p;
    return out;
}

std::string text_of(const study::FlowOutcome& r, const study::FlowNumbers& n) {
    if (!n.converged) return "No solution";
    std::string out = fixed(n.lowest_pu, 4) + " to " + fixed(n.highest_pu, 4) + " pu";
    if (n.loaded.id) out += ", " + fixed(n.loading_pct, 1) + "% loading";
    out += ", " + fixed(n.loss_mw, 2) + " MW losses";
    const std::string limits = limits_text(r);
    return limits.empty() ? out : out + "; " + limits;
}

std::string text_of(const study::CoverageRow& row) {
    using V = study::CoverageVerdict;
    if (!row.worst) return "Not tested by these types of fault";
    const std::string percent = fixed(row.worst->percent, 0) + "% of the line";
    switch (row.worst->verdict) {
        case V::Partly: return percent;
        case V::Nothing: return "Sees no fault on the line";
        case V::PastLine: return percent + ", trips without a delay past the line it protects";
        case V::Beyond: return "Reaches past the far end of the line";
        case V::Good: break;
    }
    return percent;
}

std::string text_of(const study::LoadRow& row) {
    return row.percent ? "Picks up at " + fixed(*row.percent, 0) + "% of the maximum load" : "Clear of load";
}

// --- Lines -----------------------------------------------------------------------------------------------------------------

/// A line, with what it takes to find the same one in other results and to compare them.
struct Entry {
    std::string key;
    std::string pair; // the same for all of a pair or relay
    bool placeholder{false}; // only says that nothing was searched
    ResultLine line;  // `was` and `was_bad` are about these results, whichever they are
    const study::FlowOutcome* flow{nullptr};
    std::optional<study::FlowNumbers> numbers;
    study::PairKind kind{};
    study::ElementPair check;
    std::optional<study::PairResult> result;
    bool worst{false}; // found by a search, so that another one can take its place
    const study::CoverageRow* row{nullptr};
    const study::LoadRow* load{nullptr};
};

std::string key_text(const study::PairKey& k) {
    return "pair/" + std::to_string(k.primary_id) + "/" + std::to_string(k.backup_id) + "/" + std::to_string(static_cast<int>(k.kind));
}

/// The numbers in the results have to be those of the study.
std::vector<Entry> entries_of(const Study& s, const study::StudyResults& results) {
    std::vector<Entry> all;
    const auto branch_of = [&s](int relay) {
        const auto* rg = with_id(s.relay_groups, relay);
        return rg ? rg->branch : Ref{Kind::Line, 0};
    };
    for (const auto& r : results.flows) {
        const auto* c = with_id(s.cases.contingencies, r.contingency_id);
        if (!c) continue;
        const auto* in = with_id(s.cases.studies, c->study_id);
        Entry e;
        e.key = "flow/" + std::to_string(c->id);
        e.line.about = About::PowerFlow;
        e.line.subject = in ? in->name : "";
        e.line.item = c->name;
        e.line.conditions = conditions_of(s.network, *c);
        e.line.was = r.numbers ? text_of(r, *r.numbers) : r.problem;
        e.line.was_bad = !r.numbers || !r.numbers->converged || !limits_text(r).empty();
        e.flow = &r;
        e.numbers = r.numbers;
        all.push_back(std::move(e));
    }
    for (const auto& p : results.pairs) {
        Entry blank;
        blank.pair = key_text(p.key);
        blank.kind = p.key.kind;
        blank.line.subject = pair_text(s, p.key);
        blank.line.place = branch_of(p.key.primary_id);
        for (const auto& r : p.cases) {
            const auto* c = with_id(s.cases.pair_cases, r.case_id);
            if (!c) continue;
            Entry e = blank;
            e.check = r.check;
            e.key = e.pair + "/" + (c->custom ? "own " + std::to_string(c->id) : r.check.primary + "/" + r.check.backup + "/" + std::to_string(static_cast<int>(c->type)));
            e.line.item = study::check_name(s, p.key, r.check) + ", " + fault_name(c->type) + (c->custom ? ", " + c->name : "");
            e.line.conditions = conditions_of(s.network, *c) + ", " + place_of(s.network, *c);
            e.line.was = r.result ? text_of(p.key.kind, r.check, *r.result) : r.problem;
            e.line.was_bad = !r.result || bad(*r.result);
            e.result = r.result;
            e.worst = !c->custom;
            all.push_back(std::move(e));
        }
        if (p.cases.empty()) {
            blank.key = blank.pair;
            blank.placeholder = true;
            blank.line.item = "Worst cases";
            blank.line.was = !p.problem.empty() ? p.problem : p.searched ? "No fault involves both relays" : "Not searched";
            blank.line.was_bad = !p.problem.empty();
            all.push_back(std::move(blank));
        }
    }
    for (const auto& r : results.coverage) {
        if (!r.problem.empty()) continue;
        Entry blank;
        blank.pair = "coverage/" + std::to_string(r.relay_id);
        blank.line.subject = relay_name(s, r.relay_id);
        blank.line.place = branch_of(r.relay_id);
        if (!r.searched && !r.rows.empty()) {
            Entry e = blank;
            e.key = e.pair;
            e.placeholder = true;
            e.line.about = About::Coverage;
            e.line.item = "How far it sees";
            e.line.was = "Not searched";
            all.push_back(std::move(e));
        }
        for (const auto& row : r.rows) {
            if (!r.searched) break;
            Entry e = blank;
            e.key = e.pair + "/" + row.element + (row.high_set ? "/high/" : "/") + std::to_string(static_cast<int>(row.line.line.kind)) + "/" + std::to_string(row.line.line.id);
            e.line.about = About::Coverage;
            e.line.item = row.element + (row.high_set ? ", instantaneous" : "") + " on " + study::name_of(s.network, row.line.line);
            if (row.worst) e.line.conditions = row.worst->outages.empty() ? "nothing out" : study::outages_name(s.network, row.worst->outages);
            e.line.was = text_of(row);
            e.line.was_bad = row.worst && !row.good();
            e.row = &row;
            e.worst = row.worst.has_value();
            all.push_back(std::move(e));
        }
        for (const auto& row : r.load) {
            Entry e = blank;
            e.key = e.pair + "/" + row.element + "/load";
            e.line.about = About::Load;
            e.line.item = row.element + " and load";
            e.line.was = text_of(row);
            e.line.was_bad = !row.good();
            e.load = &row;
            all.push_back(std::move(e));
        }
    }
    return all;
}

/// Whether the two say something else, with notes on the first one. Differences too small to matter don't count.
bool differ(const Study& s, Entry& was, const Entry& now) {
    auto& notes = was.line.notes;
    if (was.flow && now.flow) {
        if (was.numbers.has_value() != now.numbers.has_value()) return true;
        if (was.numbers) notes = study::differences(s, *was.numbers, *now.numbers);
        return !notes.empty() || limits_text(*was.flow) != limits_text(*now.flow);
    }
    if (was.row && now.row) {
        const auto &a = was.row->worst, &b = now.row->worst;
        return a.has_value() != b.has_value() || (a && (a->verdict != b->verdict || std::abs(a->percent - b->percent) > 0.5));
    }
    if (was.load && now.load) {
        const auto &a = was.load->percent, &b = now.load->percent;
        return a.has_value() != b.has_value() || (a && std::abs(*a - *b) > 0.5);
    }
    if (was.placeholder || now.placeholder) return was.line.was != now.line.was;
    if (was.result.has_value() != now.result.has_value()) return true;
    if (!was.result) return was.line.was != now.line.was;
    if (study::differences(was.kind, was.check, *was.result, *now.result).empty()) return false;
    return true;
}

// --- Into another model ----------------------------------------------------------------------------------------------------

/// The cases of the issued study with the numbers and names that the model has for the same things.
struct Carried {
    Study issued;  // all of it, with those numbers. What the model no longer has gets numbers that are free in both
    Study model;   // with these cases
    study::StudyResults results;
    Numbers back;  // {number here: number in the issued study}
    std::map<std::string, std::string> gone; // {key of an entry, or of a whole pair: why}
};

std::string no_longer(const std::string& name) { return name + " is no longer in the model."; }

Carried carry(Study issued, study::StudyResults results, Study model) {
    Carried out;
    // Names of elements first: they go by their names within a relay, also in the cases.
    const Keys from = keys_of(issued), to = keys_of(model);
    Numbers numbers;
    for (const auto& [kind, own] : from) {
        if (kind > RecordKind::RelayGroup) continue; // the cases come along as they are
        std::map<std::string, int> theirs;
        int free = 0;
        if (const auto it = to.find(kind); it != to.end()) {
            for (const auto& [number, key] : it->second) {
                theirs[key] = number;
                free = std::max(free, number);
            }
        }
        for (const auto& [number, key] : own) free = std::max(free, number);
        for (const auto& [number, key] : own) {
            const auto it = theirs.find(key);
            const int there = it == theirs.end() ? ++free : it->second;
            numbers[kind][number] = there;
            out.back[kind][there] = number;
        }
    }
    const auto moved = [&numbers](RecordKind kind, int number) {
        const auto& all = numbers[kind];
        const auto it = all.find(number);
        return it == all.end() ? number : it->second;
    };
    const auto move = [&moved](Ref& r) { r.id = moved(edit::record_kind(r.kind), r.id); };

    // The numbers of the results travel with the cases.
    study::accept(issued.cases, results);
    edit::renumber(issued, numbers);
    for (auto& p : results.pairs) {
        p.key.primary_id = moved(RecordKind::RelayGroup, p.key.primary_id);
        p.key.backup_id = moved(RecordKind::RelayGroup, p.key.backup_id);
    }
    for (auto& r : results.coverage) {
        r.relay_id = moved(RecordKind::RelayGroup, r.relay_id);
        for (auto& row : r.rows) {
            move(row.line.line);
            if (row.worst) for (Ref& o : row.worst->outages) move(o);
        }
    }

    std::map<int, std::map<std::string, std::string>> renamed; // by relay
    for (const auto& rg : issued.relay_groups) {
        const auto* now = with_id(model.relay_groups, rg.id);
        if (!now) continue;
        const auto names = [](const protection::RelayGroup& relay) {
            std::map<std::string, std::string> all;
            for (const auto& e : relay.oc_elements) all[e.uid.text] = e.id;
            for (const auto& e : relay.distance_zones) all[e.uid.text] = e.id;
            for (const auto& e : relay.diff_elements) all[e.uid.text] = e.id;
            return all;
        };
        const auto theirs = names(*now);
        for (const auto& [uid, name] : names(rg)) {
            if (const auto it = theirs.find(uid); it != theirs.end() && it->second != name) renamed[rg.id][name] = it->second;
        }
    }
    for (const auto& [relay, names] : renamed) {
        // By way of other names, because two can have changed places.
        for (const auto& [name, next] : names) study::rename_element(issued, relay, name, "\x01" + next);
        for (const auto& [name, next] : names) study::rename_element(issued, relay, "\x01" + next, next);
        const auto rename = [&names = names](std::string& element) {
            if (const auto it = names.find(element); it != names.end()) element = it->second;
        };
        for (auto& r : results.coverage) {
            if (r.relay_id != relay) continue;
            for (auto& row : r.rows) rename(row.element);
            for (auto& row : r.load) rename(row.element);
        }
    }
    // The results as the cases have them now, after the renaming.
    for (auto& r : results.flows) {
        if (const auto* c = with_id(issued.cases.contingencies, r.contingency_id)) r.numbers = c->accepted;
    }
    for (auto& p : results.pairs) {
        for (auto& r : p.cases) {
            const auto* c = with_id(issued.cases.pair_cases, r.case_id);
            if (!c) continue;
            r.check = c->check;
            r.result = c->accepted;
        }
    }

    // Leave out what names something that the model no longer has.
    study::Cases cases = issued.cases;
    const auto missing = [&](Ref r) { return !edit::exists(model.network, r); };
    const auto name = [&](Ref r) { return study::name_of(issued.network, r); };
    const auto why_not = [&](const study::Case& c) -> std::string {
        for (const Ref& r : c.outages) if (missing(r)) return no_longer(name(r));
        for (const Ref& r : c.restored) if (missing(r)) return no_longer(name(r));
        for (const auto& v : c.settings) if (missing(v.on)) return no_longer(name(v.on));
        return study::conditions_problem(model.network, c).value_or("");
    };
    std::erase_if(cases.contingencies, [&](const auto& c) {
        const std::string why = why_not(c);
        if (!why.empty()) out.gone["flow/" + std::to_string(c.id)] = why;
        return !why.empty();
    });
    std::set<int> without; // pairs
    std::erase_if(cases.pairs, [&](const auto& p) {
        for (const int id : {p.primary_id, p.backup_id}) {
            if (with_id(model.relay_groups, id)) continue;
            out.gone[key_text(p.key())] = no_longer(relay_name(issued, id));
            without.insert(p.id);
            return true;
        }
        return false;
    });
    std::erase_if(cases.pair_cases, [&](const auto& c) {
        if (without.contains(c.pair_id)) return true;
        const std::string why = missing(c.at()) ? no_longer(name(c.at())) : why_not(c);
        if (why.empty()) return false;
        for (const auto& p : cases.pairs) {
            if (p.id != c.pair_id) continue;
            out.gone[key_text(p.key()) + "/" + (c.custom ? "own " + std::to_string(c.id) : c.check.primary + "/" + c.check.backup + "/" + std::to_string(static_cast<int>(c.type)))] = why;
        }
        return true;
    });
    for (const auto& p : results.pairs) { // those without any decision
        for (const int id : {p.key.primary_id, p.key.backup_id}) {
            if (!with_id(model.relay_groups, id)) out.gone[key_text(p.key)] = no_longer(relay_name(issued, id));
        }
    }
    for (auto& s : cases.studies) std::erase_if(s.terminals, [&](const auto& t) { return missing(t.branch); });
    std::erase_if(cases.coverage, [&](const auto& c) { return !with_id(model.relay_groups, c.relay_id); });
    for (auto& c : cases.coverage) {
        std::erase_if(c.worst, [&](const auto& w) { return missing(w.line) || std::any_of(w.outages.begin(), w.outages.end(), missing); });
    }
    for (const auto& r : results.coverage) {
        if (!with_id(model.relay_groups, r.relay_id)) out.gone["coverage/" + std::to_string(r.relay_id)] = no_longer(relay_name(issued, r.relay_id));
    }
    // Single cases are no part of an issued study, and can name something that is gone.
    cases.power_flow.clear();
    cases.fault.clear();

    out.model = std::move(model);
    out.model.cases = std::move(cases);
    out.issued = std::move(issued);
    out.results = std::move(results);
    return out;
}

} // namespace

std::vector<ResultLine> lines_of(const Study& issued, const study::StudyResults& results) {
    std::vector<ResultLine> out;
    for (auto& e : entries_of(issued, results)) out.push_back(std::move(e.line));
    return out;
}

std::size_t IssuedCheck::count(State state) const {
    return static_cast<std::size_t>(std::count_if(lines.begin(), lines.end(), [state](const ResultLine& l) { return l.state == state; }));
}

std::optional<IssuedCheck> check_issued(const Study& issued, const study::StudyResults& results, const Study& model, bool search, study::Progress* progress) {
    study::Progress own;
    if (!progress) progress = &own;
    Carried c = carry(issued, results, model);
    auto now = study::evaluate(c.model, {}, &progress->stop);
    if (progress->stop) return std::nullopt;

    IssuedCheck out;
    if (search) {
        std::vector<study::Pair> pairs;
        for (const auto& p : now.pairs) {
            if (auto pair = study::pair_of(c.model, p.key); pair && p.problem.empty()) pairs.push_back(std::move(*pair));
        }
        std::vector<int> relays;
        for (const auto& r : now.coverage) if (r.problem.empty()) relays.push_back(r.relay_id);
        const auto found = study::find_worst(c.model, pairs, progress);
        if (progress->stop) return std::nullopt;
        const auto reaches = study::find_coverage(c.model, relays, progress);
        if (progress->stop) return std::nullopt;
        for (const auto& f : found) if (f.problem.empty()) study::store_worst(c.model, f);
        for (const auto& f : reaches) if (f.problem.empty()) study::store_coverage(c.model, f);
        now = study::evaluate(c.model, {}, &progress->stop);
        if (progress->stop) return std::nullopt;
        out.searched = true;
    } else {
        out.search_again = std::any_of(now.pairs.begin(), now.pairs.end(), [](const auto& p) { return p.search_again; }) ||
                           std::any_of(now.coverage.begin(), now.coverage.end(), [](const auto& r) { return r.search_again; });
    }

    auto before = entries_of(c.issued, c.results);
    auto after = entries_of(c.model, now);
    std::map<std::string, const Entry*> there;
    std::set<std::string> pairs_now, known;
    for (const auto& e : after) {
        there[e.key] = &e;
        if (!e.placeholder) pairs_now.insert(e.pair);
    }
    const auto place = [&c](ResultLine& l) {
        if (!l.place.id) return;
        const auto& back = c.back[edit::record_kind(l.place.kind)];
        const auto it = back.find(l.place.id);
        l.place.id = it == back.end() ? 0 : it->second;
    };
    for (auto& e : before) {
        known.insert(e.key);
        const auto it = there.find(e.key);
        ResultLine& l = e.line;
        if (it != there.end()) {
            const Entry& n = *it->second;
            const bool changed = differ(c.model, e, n);
            // A search can have found other conditions, and then the result is about those.
            if (changed && search && e.worst && n.worst && l.conditions != n.line.conditions) l.notes.push_back("Now with " + n.line.conditions + ".");
            l.now = n.line.was;
            l.now_bad = n.line.was_bad;
            l.state = !changed ? State::Same : l.now_bad && !l.was_bad ? State::Worse : State::Changed;
        } else {
            if (e.placeholder && pairs_now.contains(e.pair)) continue; // its cases follow as new ones
            l.state = State::Gone;
            const auto own_reason = c.gone.find(e.key), all = c.gone.find(e.pair);
            l.notes = {own_reason != c.gone.end() ? own_reason->second
                       : all != c.gone.end()      ? all->second
                       : e.row && pairs_now.contains(e.pair) ? "This element or line is no longer there."
                       : out.searched && e.worst  ? "No outage that was tried says anything about this any more."
                                                  : "The model no longer has this."};
        }
        place(l);
        out.lines.push_back(std::move(l));
    }
    for (auto& e : after) {
        if (known.contains(e.key)) continue;
        // That nothing was searched is no news about a pair whose cases are all gone.
        if (e.placeholder && std::any_of(before.begin(), before.end(), [&e](const Entry& b) { return b.pair == e.pair; })) continue;
        ResultLine& l = e.line;
        l.now = std::exchange(l.was, {});
        l.now_bad = std::exchange(l.was_bad, false);
        l.state = State::New;
        place(l);
        out.lines.push_back(std::move(l));
    }
    return out;
}

} // namespace vail::project
