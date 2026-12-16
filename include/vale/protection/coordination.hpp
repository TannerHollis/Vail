#pragma once

#include <vale/core/network.hpp>
#include <vale/protection/relay_models.hpp>
#include <vale/shortcircuit/short_circuit_solver.hpp>

#include <optional>
#include <string>
#include <vector>

/// What the coordination viewer draws and checks. Independent of any GUI toolkit.
namespace vale::protection {

/// The bus a relay sits at, and the one at the far end of its branch.
struct Terminal {
    int bus{0};
    int remote_bus{0};
};
/// Nothing if the branch is not in the network.
[[nodiscard]] std::optional<Terminal> terminal_of(const NetworkModel& net, const RelayGroup& relay);

/// Time for a current in secondary amps, from the curve and the instantaneous setting together. Ignores direction.
[[nodiscard]] std::optional<Real> operate_time_sec(const OvercurrentElement& element, Real secondary_amps);

/// The time dial that makes the curve pass through a time at a multiple of pickup. Nothing if no dial above zero does,
/// or if the curve has no dial.
[[nodiscard]] std::optional<Real> dial_for_time(const OvercurrentElement& element, Real multiple, Real seconds);

struct CurvePoint {
    Real amps{0.0}; // primary
    Real seconds{0.0};
};
/// The whole characteristic, from a vertical line at pickup to `to_amps`. Empty if the element cannot operate below that.
[[nodiscard]] std::vector<CurvePoint> curve_points(const OvercurrentElement& element, Real ct_ratio, Real to_amps);

/// Corners of the area where a zone operates, in the zone's own ohms, without load blocking or the extra reach that
/// memory polarization gives during a fault. Empty if the zone has no area.
[[nodiscard]] std::vector<Complex> zone_outline(const DistanceZone& zone);

/// One relay behind another, for one fault.
struct PairCheck {
    enum class Verdict {
        Short,
        PrimarySilent,
        BackupSilent, // although it feeds the fault
        Good,
        NotFeeding    // the backup does not operate, and carries no current towards the fault either
    };

    int primary_id{0};
    int backup_id{0};
    shortcircuit::FaultSpec fault{};
    std::string primary_element; // the fastest
    std::string backup_element;
    std::optional<Real> primary_sec; // relay time, without the breaker
    std::optional<Real> backup_sec;
    Verdict verdict{Verdict::Good};

    [[nodiscard]] std::optional<Real> margin_sec() const {
        if (!primary_sec || !backup_sec) return std::nullopt;
        return *backup_sec - *primary_sec;
    }
};

struct PairOptions {
    Real min_margin_sec{0.3};
    std::vector<Real> percents{10.0, 50.0, 90.0}; // along the line, from the primary relay
    std::vector<shortcircuit::FaultType> types{shortcircuit::FaultType::LLLG, shortcircuit::FaultType::LG_A};
    shortcircuit::ShortCircuitOptions solver{};
};

/// Check every relay on a line against the relays that back it up: those on other branches that look towards its bus.
/// The worst come first.
[[nodiscard]] std::vector<PairCheck> check_pairs(
    const NetworkModel& net, const std::vector<RelayGroup>& relays, const PairOptions& options = {});

} // namespace vale::protection
