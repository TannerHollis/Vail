#pragma once

#include <vale/core/types.hpp>

namespace vale::units {

/// Compute base current in Amps for a given three-phase MVA base and line-to-line kV base:
/// I_base (A) = (S_base_MVA * 1000) / (sqrt(3) * V_base_kV_LL)
[[nodiscard]] inline Real base_current_amps(Real base_mva, Real base_kv_ll) noexcept {
    if (base_kv_ll <= 0.0) return 0.0;
    return (base_mva * 1000.0) / (kSqrt3 * base_kv_ll);
}

/// Compute base impedance in Ohms for a given three-phase MVA base and line-to-line kV base:
/// Z_base (Ohm) = (V_base_kV_LL)^2 / S_base_MVA
[[nodiscard]] inline Real base_impedance_ohms(Real base_mva, Real base_kv_ll) noexcept {
    if (base_mva <= 0.0) return 0.0;
    return (base_kv_ll * base_kv_ll) / base_mva;
}

/// Convert per-unit phase/sequence voltage to Line-to-Neutral kV (used by ASPEN for phase/seq voltages).
[[nodiscard]] inline Complex pu_to_kv_ln(Complex v_pu, Real base_kv_ll) noexcept {
    return v_pu * (base_kv_ll * kInvSqrt3);
}

/// Convert per-unit voltage to Line-to-Line kV magnitude.
[[nodiscard]] inline Complex pu_to_kv_ll(Complex v_pu, Real base_kv_ll) noexcept {
    return v_pu * base_kv_ll;
}

/// Convert per-unit current to primary Amps.
[[nodiscard]] inline Complex pu_to_amps(Complex i_pu, Real base_mva, Real base_kv_ll) noexcept {
    return i_pu * base_current_amps(base_mva, base_kv_ll);
}

/// Convert Physical Ohms to Per-Unit on system MVA base and bus kV base.
[[nodiscard]] inline Complex ohms_to_pu(Complex z_ohms, Real base_mva, Real base_kv_ll) noexcept {
    const Real zb = base_impedance_ohms(base_mva, base_kv_ll);
    if (zb <= 0.0) return {0.0, 0.0};
    return z_ohms / zb;
}

/// Convert Per-Unit impedance on equipment rating (MVA_old, kV_old) to system base (MVA_new, kV_new).
[[nodiscard]] inline Complex change_impedance_base(
    Complex z_old, Real mva_old, Real kv_old, Real mva_new, Real kv_new) noexcept {
    if (mva_old <= 0.0 || kv_new <= 0.0) return z_old;
    const Real v_ratio = kv_old / kv_new;
    return z_old * (mva_new / mva_old) * (v_ratio * v_ratio);
}

} // namespace vale::units
