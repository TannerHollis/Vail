#pragma once

#include <vale/io/model_io.hpp>

#include <compare>
#include <set>
#include <string>
#include <vector>

/// Editing operations that must keep a whole study consistent. Independent of any GUI toolkit.
namespace vale::edit {

using Study = io::SystemStudyBundle;

enum class Kind { Bus, Line, Transformer2W, Transformer3W, Generator, Inverter, Load, Shunt };

struct Ref {
    Kind kind{Kind::Bus};
    int id{0};
    auto operator<=>(const Ref&) const = default;
};

[[nodiscard]] bool exists(const NetworkModel& net, Ref ref);

/// Delete equipment, plus everything that cannot exist without it: branches and equipment on a deleted bus,
/// and mutual couplings and relay groups on a deleted branch.
void remove(Study& study, const std::vector<Ref>& refs);

/// Copy the given buses with the equipment on them and the branches that run entirely between them.
[[nodiscard]] Study extract(const Study& study, const std::vector<Ref>& refs);

/// Add a copy of `clip` under new numbers, shifted on the diagram. Returns the new equipment.
std::vector<Ref> paste(Study& study, const Study& clip, Real dx, Real dy);

/// New equipment without made-up impedances: they stay zero, which the model checks report, until someone enters them.
[[nodiscard]] TransmissionLine blank_line();
[[nodiscard]] Transformer2W blank_transformer(Real mva_base);
[[nodiscard]] Transformer3W blank_transformer3();
[[nodiscard]] Generator blank_generator();

/// Buses reachable from bus_id through lines alone, itself included. These must share one base voltage.
[[nodiscard]] std::set<int> line_connected(const NetworkModel& net, int bus_id);

/// Change the system MVA base and convert every per-unit value, leaving the physical network unchanged.
void rebase_mva(NetworkModel& net, Real new_base);

struct Issue {
    bool blocks_solution{false};
    std::string text;
    std::vector<Ref> refs;
};

/// Problems that would stop a power flow or quietly give wrong answers.
[[nodiscard]] std::vector<Issue> check(const NetworkModel& net);

/// Missing data that would make fault currents meaningless. Zero-sequence data only matters for ground faults.
[[nodiscard]] std::vector<Issue> check_fault_data(const NetworkModel& net, bool ground_fault);

} // namespace vale::edit
