#pragma once

#include <vale/core/equipment_ref.hpp>
#include <vale/core/types.hpp>
#include <vale/powerflow/power_flow_solver.hpp>
#include <vale/shortcircuit/short_circuit_solver.hpp>

#include <string>
#include <vector>

/// Named conditions to study, saved with the model. A case holds no results. See run.hpp for solving them.
namespace vale::study {

/// What both kinds of case change about the network before solving.
struct Case {
    int id{0};
    std::string name;
    Real load_scale{1.0};
    Real generation_scale{1.0}; // real power of generators and inverters
    std::vector<Ref> outages;   // anything but buses
    bool operator==(const Case&) const = default;
};

struct PowerFlowCase : Case {
    powerflow::PowerFlowMethod method{powerflow::PowerFlowMethod::NewtonRaphson};
    bool flat_start{false};
    int max_iterations{50};
    Real tolerance_pu{1e-6};
    bool q_limits{true};
    bool tap_changers{true};
    bool operator==(const PowerFlowCase&) const = default;
};

struct FaultCase : Case {
    shortcircuit::FaultLocationKind where{shortcircuit::FaultLocationKind::Bus};
    int bus_id{0};      // for a fault on a bus
    int line_id{0};     // for a fault on a line
    Real percent{50.0}; // along the line from its first bus
    shortcircuit::FaultType type{shortcircuit::FaultType::LLLG};
    Real r_ohm{0.0};
    Real x_ohm{0.0};
    bool from_power_flow{false}; // the scales only matter then
    bool inverters{true};
    bool operator==(const FaultCase&) const = default;

    /// The faulted bus or line.
    [[nodiscard]] Ref at() const {
        return where == shortcircuit::FaultLocationKind::Bus ? Ref{Kind::Bus, bus_id} : Ref{Kind::Line, line_id};
    }
};

struct Cases {
    std::vector<PowerFlowCase> power_flow;
    std::vector<FaultCase> fault;
};

} // namespace vale::study
