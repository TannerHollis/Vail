#include <vail/shortcircuit/breaker_duty.hpp>

#include <algorithm>
#include <cmath>

namespace vail::shortcircuit {

std::vector<BreakerDutyResult> BreakerDutyAnalyzer::evaluate_breaker_duty(
    const NetworkModel& net,
    const std::vector<BreakerRatingSpec>& breakers,
    const ShortCircuitOptions& options) {
    std::vector<BreakerDutyResult> results;
    results.reserve(breakers.size());

    const Real freq = net.frequency_hz();
    const Real omega = 2.0 * kPi * freq;

    for (const auto& brk : breakers) {
        auto idx = net.bus_index(brk.bus_id);
        if (!idx) continue;
        const auto& bus = net.buses()[*idx];

        const auto f3lg = ShortCircuitSolver::simulate_fault(
            net, FaultSpec::bus_fault(brk.bus_id, FaultType::LLLG), options);
        const auto f1lg = ShortCircuitSolver::simulate_fault(
            net, FaultSpec::bus_fault(brk.bus_id, FaultType::LG_A), options);

        BreakerDutyResult r{};
        r.breaker_id = brk.breaker_id;
        r.breaker_name = brk.name;
        r.bus_id = brk.bus_id;
        r.bus_name = bus.name;
        r.base_kv = bus.base_kv;

        r.i_3lg_sym_ka = f3lg.max_phase_fault_amps / 1000.0;
        r.i_1lg_sym_ka = f1lg.max_phase_fault_amps / 1000.0;
        r.max_sym_ka = std::max(r.i_3lg_sym_ka, r.i_1lg_sym_ka);
        r.xr_ratio = std::max(1.0, f3lg.xr_ratio);

        // DC decay time constant tau = (X/R) / (2 * pi * f)
        const Real tau_sec = r.xr_ratio / omega;
        r.dc_time_constant_ms = tau_sec * 1000.0;

        // First half-cycle (0.5 cycle = 8.33 ms at 60 Hz) momentary / close-and-latch RMS factor:
        // M_mom = sqrt(1 + 2 * exp(-2 * t_half / tau))
        const Real t_half_sec = 0.5 / freq;
        r.momentary_asym_factor = std::sqrt(1.0 + 2.0 * std::exp(-2.0 * t_half_sec / tau_sec));
        r.momentary_asym_ka = r.max_sym_ka * r.momentary_asym_factor;

        // Contact parting time interrupting factor per IEEE C37.010:
        // Standard breakers are rated up to X/R = 17 (tau_std = 17 / (2*pi*60) = 45 ms);
        // when network X/R > 17, interrupting duty is scaled by S_actual / S_std
        const Real t_part_sec = std::max(1.0, brk.contact_parting_cycles) / freq;
        const Real tau_std_sec = 17.0 / omega;
        const Real s_act = std::sqrt(1.0 + 2.0 * std::exp(-2.0 * t_part_sec / tau_sec));
        const Real s_std = std::sqrt(1.0 + 2.0 * std::exp(-2.0 * t_part_sec / tau_std_sec));
        r.interrupting_asym_factor = std::max(1.0, s_act / s_std);

        r.interrupting_duty_ka = r.max_sym_ka * r.interrupting_asym_factor;
        r.rated_interrupting_ka = brk.rated_interrupting_ka_sym;
        r.duty_pct = (brk.rated_interrupting_ka_sym > 0.0)
            ? (100.0 * r.interrupting_duty_ka / brk.rated_interrupting_ka_sym)
            : 0.0;
        r.exceeded = (r.duty_pct > 100.0);

        results.push_back(std::move(r));
    }

    return results;
}

} // namespace vail::shortcircuit
