#include <vail/study/results.hpp>

#include <algorithm>
#include <set>

namespace vail::study {

namespace {

template <class T>
int next_id(const std::vector<T>& all) {
    int id = 1;
    for (const auto& e : all) id = std::max(id, e.id + 1);
    return id;
}

template <class T>
const T* find_id(const std::vector<T>& items, int id) {
    const auto it = std::find_if(items.begin(), items.end(), [id](const T& t) { return t.id == id; });
    return it == items.end() ? nullptr : &*it;
}

/// `among` says which entries may not share a name.
template <class T, class F>
std::string free_name(const std::vector<T>& all, const std::string& wanted, F among) {
    std::string name = wanted;
    const auto taken = [&](const T& e) { return among(e) && e.name == name; };
    for (int n = 2; std::any_of(all.begin(), all.end(), taken); ++n) name = wanted + " " + std::to_string(n);
    return name;
}

} // namespace

void remove_contingency(Cases& cases, int id) {
    std::erase_if(cases.contingencies, [id](const Contingency& c) { return c.id == id; });
}

void remove_study(Cases& cases, int id) {
    std::set<int> gone;
    for (const auto& c : cases.contingencies) {
        if (c.study_id == id) gone.insert(c.id);
    }
    for (const int c : gone) remove_contingency(cases, c);
    std::erase_if(cases.studies, [id](const CaseStudy& s) { return s.id == id; });
}

int duplicate_contingency(Cases& cases, int id) {
    const auto* from = find_id(cases.contingencies, id);
    if (!from) return 0;
    Contingency copy = *from;
    copy.id = next_id(cases.contingencies);
    copy.uid = new_identity();
    copy.name = free_contingency_name(cases, copy.study_id, copy.name + " copy");
    const int added = copy.id;
    cases.contingencies.push_back(std::move(copy));
    return added;
}

int duplicate_study(Cases& cases, int id) {
    const auto* from = find_id(cases.studies, id);
    if (!from) return 0;
    CaseStudy copy = *from;
    copy.id = next_id(cases.studies);
    copy.uid = new_identity();
    copy.name = free_study_name(cases, copy.name + " copy");
    const int added = copy.id;
    cases.studies.push_back(std::move(copy));
    const std::size_t count = cases.contingencies.size();
    for (std::size_t i = 0; i < count; ++i) {
        if (cases.contingencies[i].study_id != id) continue;
        Contingency c = cases.contingencies[i];
        c.id = next_id(cases.contingencies);
        c.uid = new_identity();
        c.study_id = added;
        cases.contingencies.push_back(std::move(c));
    }
    return added;
}

int add_outages(edit::Study& study, int from_contingency, const std::vector<Ref>& equipment) {
    Cases& cases = study.cases;
    const auto* found = find_id(cases.contingencies, from_contingency);
    if (!found) return 0;
    const Contingency from = *found;
    const NetworkModel net = with_conditions(study.network, from);
    int added = 0;
    for (const Ref& ref : equipment) {
        if (!can_be_out(ref.kind) || !in_service(net, ref)) continue;
        Contingency c = from;
        c.id = next_id(cases.contingencies);
        c.uid = new_identity();
        c.name = free_contingency_name(cases, c.study_id, name_of(net, ref) + " out");
        c.notes.clear();
        c.accepted.reset();
        std::erase(c.restored, ref);
        std::erase_if(c.settings, [&ref](const Setting& s) { return s.on == ref; });
        c.outages.push_back(ref);
        cases.contingencies.push_back(std::move(c));
        ++added;
    }
    return added;
}

std::string free_study_name(const Cases& cases, const std::string& wanted) {
    return free_name(cases.studies, wanted, [](const CaseStudy&) { return true; });
}

std::string free_contingency_name(const Cases& cases, int study_id, const std::string& wanted) {
    return free_name(cases.contingencies, wanted, [study_id](const Contingency& c) { return c.study_id == study_id; });
}

} // namespace vail::study
