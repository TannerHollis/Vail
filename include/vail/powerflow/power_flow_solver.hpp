#pragma once

#include <vail/core/network.hpp>
#include <vail/core/types.hpp>

#include <array>
#include <string>
#include <vector>

namespace vail::powerflow {

enum class PowerFlowMethod : std::uint8_t {
    NewtonRaphson = 0,
    FastDecoupled = 1,
    DC = 2
};

struct PowerFlowOptions {
    PowerFlowMethod method{PowerFlowMethod::NewtonRaphson};
    bool flat_start{false};
    int max_iterations{50};
    Real tolerance_pu{1e-6};
    bool enforce_q_limits{true};
    bool enable_ultc{true};
    int max_ultc_outer_loops{40}; // each moves every tap by one step at most
};

struct BusPowerFlowResult {
    int bus_id{0};
    std::string bus_name;
    BusType effective_type{BusType::PQ};
    Real v_mag_pu{1.0};
    Real v_ang_deg{0.0};
    Real v_kv_ll{0.0};
    Real p_gen_mw{0.0};
    Real q_gen_mvar{0.0};
    Real p_load_mw{0.0};
    Real q_load_mvar{0.0};
    Real p_mismatch_mw{0.0};
    Real q_mismatch_mvar{0.0};
};

struct BranchPowerFlowResult {
    int branch_id{0};
    bool is_transformer{false};
    std::string name;
    int bus_from{0};
    int bus_to{0};
    Real p_from_to_mw{0.0};
    Real q_from_to_mvar{0.0};
    Real s_from_to_mva{0.0};
    Real p_to_from_mw{0.0};
    Real q_to_from_mvar{0.0};
    Real s_to_from_mva{0.0};
    Real p_loss_mw{0.0};
    Real q_loss_mvar{0.0};
    Real i_from_amps{0.0};
    Real loading_pct{0.0};
};

/// Power into each winding from its bus, ordered primary, secondary, tertiary.
struct Transformer3WPowerFlowResult {
    int id{0};
    std::array<Complex, 3> s_mva{};
};

struct PowerFlowResult {
    bool converged{false};
    int iterations{0};
    int ultc_adjustments{0};
    Real max_p_mismatch_mw{0.0};
    Real max_q_mismatch_mvar{0.0};
    Real total_gen_mw{0.0};
    Real total_gen_mvar{0.0};
    Real total_load_mw{0.0};
    Real total_load_mvar{0.0};
    Real total_loss_mw{0.0};
    std::vector<BusPowerFlowResult> bus_results;
    std::vector<BranchPowerFlowResult> branch_results;
    std::vector<Transformer3WPowerFlowResult> transformer3_results;
};

class PowerFlowSolver {
public:
    /// Solve power flow on the network model. If update_network_state == true, writes solved V & angle to net.buses().
    [[nodiscard]] static PowerFlowResult solve(
        NetworkModel& net,
        const PowerFlowOptions& options = PowerFlowOptions{},
        bool update_network_state = true);
};

} // namespace vail::powerflow
