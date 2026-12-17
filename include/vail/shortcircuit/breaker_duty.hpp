#pragma once

#include <vail/core/network.hpp>
#include <vail/protection/stepped_event.hpp>
#include <vail/shortcircuit/short_circuit_solver.hpp>

#include <string>
#include <vector>

namespace vail::shortcircuit {

struct BreakerRatingSpec {
    int breaker_id{0};
    std::string name;
    int bus_id{0};
    Real rated_kv{138.0};
    Real rated_interrupting_ka_sym{40.0}; // Rated symmetrical interrupting capability (kA RMS)
    Real contact_parting_cycles{2.0};     // Breaker contact parting time (e.g., 2.0 or 3.0 cycles)
};

struct BreakerDutyResult {
    int breaker_id{0};
    std::string breaker_name;
    int bus_id{0};
    std::string bus_name;
    Real base_kv{138.0};

    // Maximum symmetrical RMS fault current (3LG vs 1LG)
    Real i_3lg_sym_ka{0.0};
    Real i_1lg_sym_ka{0.0};
    Real max_sym_ka{0.0};
    Real xr_ratio{0.0};

    // IEEE C37.010 / C37.04 DC decay & asymmetrical multiplying factors
    Real dc_time_constant_ms{0.0};
    Real momentary_asym_factor{1.6};      // First-cycle close & latch RMS multiplier (up to 1.6x)
    Real momentary_asym_ka{0.0};          // Close & latch duty (kA RMS)
    Real interrupting_asym_factor{1.0};   // Contact parting asymmetrical factor S = sqrt(1 + 2 * exp(-2*t/tau))
    Real interrupting_duty_ka{0.0};       // Required interrupting capability (kA)
    Real rated_interrupting_ka{40.0};
    Real duty_pct{0.0};                   // 100 * interrupting_duty_ka / rated_interrupting_ka
    bool exceeded{false};
};

struct ArcFlashStudyResult {
    int bus_id{0};
    std::string bus_name;
    Real nominal_kv{138.0};
    Real bolted_fault_ka{0.0};
    Real estimated_arcing_current_ka{0.0};
    Real clearing_time_sec{0.10};
    Real working_distance_inches{36.0};
    Real incident_energy_cal_cm2{0.0};
    Real arc_flash_boundary_inches{0.0};
    int ppe_category{0}; // 0 (<1.2), 1 (<=4), 2 (<=8), 3 (<=25), 4 (<=40), 5 (>40 Danger)
};

class BreakerDutyAnalyzer {
public:
    /// Evaluate IEEE C37.010 / IEC 60909 circuit breaker interrupting & momentary duty across buses.
    [[nodiscard]] static std::vector<BreakerDutyResult> evaluate_breaker_duty(
        const NetworkModel& net,
        const std::vector<BreakerRatingSpec>& breakers,
        const ShortCircuitOptions& options = ShortCircuitOptions{});

    /// Evaluate IEEE 1584-2018 Arc-Flash Incident Energy and PPE Boundary,
    /// optionally using dynamic Stepped-Event relay clearing times!
    [[nodiscard]] static ArcFlashStudyResult evaluate_arc_flash_ieee1584(
        const NetworkModel& net,
        int bus_id,
        Real clearing_time_sec = 0.083, // default 5 cycles (83.3 ms) if not stepped-event driven
        Real working_distance_inches = 36.0,
        Real electrode_gap_mm = 152.0,
        const ShortCircuitOptions& options = ShortCircuitOptions{});
};

} // namespace vail::shortcircuit
