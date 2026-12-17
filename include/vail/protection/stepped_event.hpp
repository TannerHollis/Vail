#pragma once

#include <vail/protection/relay_models.hpp>
#include <vail/shortcircuit/short_circuit_solver.hpp>

#include <string>
#include <vector>

namespace vail::protection {

enum class SteppedEventType : std::uint8_t {
    FaultInception = 0,
    RelayPickup = 1,
    PilotSignalAsserted = 2,
    RelayTripCommand = 3,
    BreakerOpened = 4,
    FaultCleared = 5
};

struct SteppedEventRecord {
    int step_index{0};
    Real time_sec{0.0};
    Real time_cycles{0.0};
    SteppedEventType event_type{SteppedEventType::FaultInception};
    int relay_group_id{-1};
    std::string relay_group_name;
    std::string element_id;
    int branch_id{-1};
    int terminal_bus_id{-1};
    Real fault_current_amps{0.0};
    Real relay_operating_quantity{0.0};
    std::string description;
};

struct SteppedEventStepSnapshot {
    int step_index{0};
    Real time_sec{0.0};
    shortcircuit::FaultResult fault_state{};
    std::vector<RelayGroupEvaluation> relay_evaluations;
};

struct SteppedEventReport {
    bool fault_isolated{false};
    int total_steps{0};
    Real total_clearing_time_sec{0.0};
    Real total_clearing_cycles{0.0};
    std::vector<SteppedEventRecord> timeline;
    std::vector<SteppedEventStepSnapshot> snapshots;
};

class ProtectionEngine {
public:
    /// Evaluate all relay groups for a given solved FaultResult (including pilot scheme interactions).
    [[nodiscard]] static std::vector<RelayGroupEvaluation> evaluate_relays(
        const NetworkModel& net,
        const std::vector<RelayGroup>& relay_groups,
        const shortcircuit::FaultResult& fault_result);

    /// Execute a full ASPEN-style Stepped-Event Simulation:
    /// Solves fault -> evaluates relays & pilot channels -> trips fastest breaker -> re-solves network -> repeats!
    [[nodiscard]] static SteppedEventReport run_stepped_event(
        const NetworkModel& net,
        const std::vector<RelayGroup>& relay_groups,
        const shortcircuit::FaultSpec& fault_spec,
        const shortcircuit::ShortCircuitOptions& sc_options = shortcircuit::ShortCircuitOptions{},
        int max_steps = 8);
};

} // namespace vail::protection
