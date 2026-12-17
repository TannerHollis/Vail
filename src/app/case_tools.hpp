#pragma once

#include "document.hpp"

#include <algorithm>
#include <string>

/// Small helpers for the parts of MainWindow that edit lists of cases.
namespace vail::app {

template <class List>
auto* find_case(List& all, int id) {
    const auto it = std::find_if(all.begin(), all.end(), [id](const auto& c) { return c.id == id; });
    return it == all.end() ? nullptr : &*it;
}

template <class List>
int next_id(const List& all) {
    int id = 1;
    for (const auto& c : all) id = std::max(id, c.id + 1);
    return id;
}

/// The wanted name, with a number after it if it is taken.
template <class List>
std::string free_name(const List& all, const std::string& wanted) {
    std::string name = wanted;
    for (int n = 2; std::any_of(all.begin(), all.end(), [&name](const auto& c) { return c.name == name; }); ++n) {
        name = wanted + " " + std::to_string(n);
    }
    return name;
}

/// Solve one case of a pair, and keep the result as the one to compare later ones with.
void accept_pair_case(Study& edited, int case_id);

} // namespace vail::app
