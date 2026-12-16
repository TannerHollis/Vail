#pragma once

#include <vale/protection/coordination.hpp>

#include <optional>
#include <vector>

/// How long equipment withstands fault current.
namespace vale::protection {

/// Liquid-immersed three-phase transformer, after IEEE C57.109. Currents are multiples of the self-cooled rating, and
/// the curve ends at the largest current the transformer lets through, 1 / impedance.
/// `impedance_pu` is on the self-cooled rating. Empty without a rating of at least 15 kVA and an impedance.
[[nodiscard]] std::vector<CurvePoint> transformer_damage(Real self_cooled_mva, Real impedance_pu, bool frequent_faults);

/// Conductor that keeps all the heat of the fault, after ICEA P-32-382. Amps in one phase, from 10 s down to 0.01 s.
/// Empty without a size, or a limit above the starting temperature.
[[nodiscard]] std::vector<CurvePoint> conductor_damage(ConductorMetal metal, Real kcmil, int per_phase, Real start_c, Real limit_c);

/// The damage curve of a line or two-winding transformer.
struct DamageCurve {
    std::vector<CurvePoint> points; // primary amps at base_kv
    Real base_kv{0.0};              // the line's voltage, or that of the transformer's primary bus
    /// For a transformer with one delta and one grounded-wye side: how much of a ground fault on the wye side the line
    /// current on the delta side shows, 1 / sqrt(3). A relay on the delta side has to clear the curve moved by this much.
    std::optional<Real> ground_shift{};
};
/// Nothing if the branch is not there or its data has not been entered.
[[nodiscard]] std::optional<DamageCurve> damage_curve(const NetworkModel& net, int branch_id, bool is_transformer);

/// Seconds until damage, or nothing if the curve does not reach down to this current. Above the curve's largest current
/// the last part goes on at the same I2t.
[[nodiscard]] std::optional<Real> damage_time_sec(const DamageCurve& curve, Real amps);

/// The largest phase current in the branch during a fault, in amps at the voltage of its damage curve.
[[nodiscard]] std::optional<Real> branch_fault_amps(const NetworkModel& net, const shortcircuit::FaultResult& fault, int branch_id, bool is_transformer);

} // namespace vale::protection
