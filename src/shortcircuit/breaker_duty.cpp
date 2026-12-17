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

ArcFlashStudyResult BreakerDutyAnalyzer::evaluate_arc_flash_ieee1584(
    const NetworkModel& net,
    int bus_id,
    Real clearing_time_sec,
    Real working_distance_inches,
    Real electrode_gap_mm,
    const ShortCircuitOptions& options) {
    ArcFlashStudyResult res{};
    res.bus_id = bus_id;
    res.clearing_time_sec = std::max(0.010, clearing_time_sec);
    res.working_distance_inches = std::max(12.0, working_distance_inches);

    auto idx = net.bus_index(bus_id);
    if (!idx) return res;
    const auto& bus = net.buses()[*idx];
    res.bus_name = bus.name;
    res.nominal_kv = bus.base_kv;

    const auto f3lg = ShortCircuitSolver::simulate_fault(
        net, FaultSpec::bus_fault(bus_id, FaultType::LLLG), options);
    res.bolted_fault_ka = std::max(0.1, f3lg.max_phase_fault_amps / 1000.0);

    // Estimate arcing current I_arc (kA):
    // For V <= 15 kV, IEEE 1584-2018 empirical reduction; for HV transmission (> 15 kV), I_arc ~ 0.96 * I_bf (open air)
    if (res.nominal_kv <= 15.0) {
        res.estimated_arcing_current_ka = 0.85 * res.bolted_fault_ka;
    } else {
        res.estimated_arcing_current_ka = 0.96 * res.bolted_fault_ka;
    }

    // Incident Energy E (cal/cm^2) using IEEE 1584 / Ralph Lee open-air & switchgear model:
    // Distance in mm: D_mm = working_distance_inches * 25.4
    const Real d_mm = res.working_distance_inches * 25.4;
    const Real gap_factor = 1.0 + 0.0015 * std::clamp(electrode_gap_mm, 13.0, 400.0);

    // Normalized incident energy at 610 mm (24 in) and t = 0.2 s, scaled by distance exponent x = 2.0 (open air) / 1.641 (box)
    const Real dist_exp = (res.nominal_kv > 15.0) ? 2.0 : 1.641;
    const Real e_base = 1.45 * res.estimated_arcing_current_ka * gap_factor * (res.clearing_time_sec / 0.20);
    res.incident_energy_cal_cm2 = e_base * std::pow(610.0 / d_mm, dist_exp);

    // Arc-Flash Boundary (where E = 1.2 cal/cm^2) in inches:
    // 1.2 = E_work * (D_work / D_afb)^dist_exp => D_afb = D_work * (E_work / 1.2)^(1 / dist_exp)
    if (res.incident_energy_cal_cm2 > 0.01) {
        res.arc_flash_boundary_inches =
            res.working_distance_inches * std::pow(res.incident_energy_cal_cm2 / 1.2, 1.0 / dist_exp);
    }

    if (res.incident_energy_cal_cm2 <= 1.2) res.ppe_category = 0;
    else if (res.incident_energy_cal_cm2 <= 4.0) res.ppe_category = 1;
    else if (res.incident_energy_cal_cm2 <= 8.0) res.ppe_category = 2;
    else if (res.incident_energy_cal_cm2 <= 25.0) res.ppe_category = 3;
    else if (res.incident_energy_cal_cm2 <= 40.0) res.ppe_category = 4;
    else res.ppe_category = 5;

    return res;
}

} // namespace vail::shortcircuit
