#pragma once

#include <vail/core/equipment_ref.hpp>
#include <vail/core/network.hpp>
#include <vail/core/types.hpp>
#include <vail/shortcircuit/short_circuit_solver.hpp>

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace vail::protection {

/// Standard Time-Current Characteristic (TCC) curve families (IEEE C37.112, IEC 60255, US CO, Recloser/Fuse).
/// The numbers are stored in study files: add new curves at the end.
enum class TCCCurveType : std::uint8_t {
    DefiniteTime = 0,
    IEEE_ModeratelyInverse_U1 = 1,
    IEEE_VeryInverse_U2 = 2,
    IEEE_ExtremelyInverse_U3 = 3,
    US_CO2_ShortTimeInverse = 4,
    US_CO8_Duplicate = 5, // was called IEEE long-time inverse, but has always had the CO8 equation
    IEC_StandardInverse_A = 6,
    IEC_VeryInverse_B = 7,
    IEC_ExtremelyInverse_C = 8,
    IEC_LongTimeInverse = 9,
    US_CO8_Inverse = 10,
    US_CO9_VeryInverse = 11,
    Fuse_Fast_K = 12,
    Fuse_Slow_T = 13,
    CustomEquation = 14,
    CustomTabular = 15,
    // The US equations as most digital relays have them, on their own time dial scale
    US_U1_ModeratelyInverse = 16,
    US_U2_Inverse = 17,
    US_U3_VeryInverse = 18,
    US_U4_ExtremelyInverse = 19,
    US_U5_ShortTimeInverse = 20,
    IEC_ShortTimeInverse = 21
};

enum class OCQuantity : std::uint8_t {
    PhaseMaxABC = 0,       // 50P / 51P / 67P (max of |Ia|, |Ib|, |Ic|)
    NeutralResidual3I0 = 1,// 50N / 51N / 67N (|3*I0|)
    NegativeSeq3I2 = 2,    // 50Q / 51Q / 67Q (|3*I2|)
    PositiveSeqI1 = 3      // 51_I1 (|I1|)
};

enum class DirectionMode : std::uint8_t {
    NonDirectional = 0,
    Forward = 1,
    Reverse = 2
};

enum class PolarizationMethod : std::uint8_t {
    Quadrature90Deg = 0,   // Phase 67: Ia polarized by Vbc at MTA
    ZeroSeqVoltage = 1,    // Ground 67N: 3I0 polarized by -3V0 at MTA
    NegativeSeqVoltage = 2,// Negative-Seq 67Q: 3I2 polarized by -3V2 at MTA
    DualPolarized = 3      // Ground 67N: 3I0 polarized by the current in a neutral, or by -3V0 at MTA while that has none
};

/// Current Transformer (CT) and Voltage Transformer (VT) configuration on a branch terminal.
/// The CT and VT ratio of one relay element. Elements at the same breaker may have different ones.
struct InstrumentTransformers {
    Real ct_primary_amps{600.0};
    Real ct_secondary_amps{5.0};
    Real vt_primary_kv_ll{138.0};
    Real vt_secondary_v_ll{115.0};

    [[nodiscard]] Real ct_ratio() const noexcept {
        return (ct_secondary_amps > 0.0) ? (ct_primary_amps / ct_secondary_amps) : 1.0;
    }

    /// Whether both ratios have been entered.
    [[nodiscard]] bool known() const noexcept { return ct_ratio() > 0.0 && vt_ratio() > 0.0; }

    [[nodiscard]] Real vt_ratio() const noexcept {
        return (vt_secondary_v_ll > 0.0) ? ((vt_primary_kv_ll * 1000.0) / vt_secondary_v_ll) : 1.0;
    }

    /// Secondary base impedance Z_sec = Z_pri * (CT_ratio / VT_ratio)
    [[nodiscard]] Real z_ohms_pri_to_sec_factor() const noexcept {
        const Real vr = vt_ratio();
        return (vr > 0.0) ? (ct_ratio() / vr) : 1.0;
    }
};

/// What an element does in a pilot scheme. The numbers are stored in study files.
enum class PilotRole : std::uint8_t {
    Automatic = 0,     // by the zone number and the direction
    None = 1,
    Underreaching = 2, // sees only its own line: sends the permissive signal
    Overreaching = 3,  // sees past the far end: sends the permissive signal (not for PUTT), and trips with the scheme
    Blocking = 4       // sees faults behind the relay: sends the blocking signal
};

/// Overcurrent Element (50 / 51 / 50N / 51N / 50Q / 51Q / 67 / 67N / 67Q)
struct OvercurrentElement {
    std::string id{"51P"};
    InstrumentTransformers transformers{};
    OCQuantity quantity{OCQuantity::PhaseMaxABC};
    TCCCurveType curve{TCCCurveType::IEEE_VeryInverse_U2};

    // Pickup in secondary Amps (converted to primary Amps via CT ratio)
    Real pickup_sec_amps{4.0};
    Real time_dial{2.0};
    Real min_definite_time_sec{0.0};

    // High-set instantaneous (50) element in secondary Amps (0 = disabled)
    bool inst_enabled{false};
    Real inst_pickup_sec_amps{25.0};
    Real inst_delay_sec{0.02};

    // Directional supervision (67 / 67N / 67Q)
    DirectionMode direction{DirectionMode::NonDirectional};
    PolarizationMethod polarization{PolarizationMethod::Quadrature90Deg};
    int polarizing_relay_group_id{-1}; // for DualPolarized: the relay in the neutral whose current it compares with
    Real mta_deg{45.0}; // Maximum Torque Angle (e.g., 45 deg or 60 deg for phase, -60 deg or 75 deg for ground)

    // Custom equation parameters: t = TD * (A / (M^P - 1) + B) + C
    Real custom_a{1.0};
    Real custom_b{0.0};
    Real custom_p{2.0};
    Real custom_c{0.0};

    // Custom tabular points: pairs of (Multiple_of_Pickup M, Time_sec)
    std::vector<std::pair<Real, Real>> tabular_points;
    bool enabled{true};
    std::string enabled_by; // it only works while this zone or overcurrent element of the same relay picks up; empty for always
    bool trips{true};       // false: it picks up for other elements, pilot schemes and the trip equation, without a time of its own
    PilotRole pilot_role{PilotRole::Automatic};

    /// Evaluate operating time in seconds for a given multiple of pickup M = I / I_pickup.
    /// Returns std::nullopt if M < 1.0.
    [[nodiscard]] std::optional<Real> compute_curve_time_sec(Real multiple_m) const noexcept;
    Identity uid;
};

enum class DistanceZoneShape : std::uint8_t {
    Mho = 0,          // Self-polarized, Memory-polarized, or Offset Mho circle
    Quadrilateral = 1 // Reactance line + resistive blinders + directional lines
};

enum class DistanceLoopType : std::uint8_t {
    Phase21P = 0,     // AB, BC, CA phase-to-phase loops
    Ground21G = 1     // AG, BG, CG phase-to-ground loops with k0 & k0m compensation
};

/// What keeps a zone from tripping for load.
enum class LoadBlocking : std::uint8_t {
    Area = 0,    // blocks an area: from an impedance outwards, up to an angle, in both directions
    Blinders = 1 // blocks everything outside two parallel lines, one to the right of the origin and one to the left
};

/// Distance Protection Zone (Zone 1, Zone 2, Zone 3, Zone 4 Reverse, etc.)
struct DistanceZone {
    std::string id{"Z1P"};
    InstrumentTransformers transformers{};
    int zone_number{1};
    DistanceLoopType loop_type{DistanceLoopType::Phase21P};
    DistanceZoneShape shape{DistanceZoneShape::Mho};
    DirectionMode direction{DirectionMode::Forward};

    // Reach in secondary Ohms (or primary Ohms if in_primary_ohms == true)
    Real reach_ohms{5.0};
    Real line_angle_deg{80.0};       // Maximum torque / line impedance angle (deg)
    Real reverse_offset_ohms{0.0};   // For Zone 3 offset Mho
    Real delay_sec{0.0};             // Intentional zone timer delay (e.g. Z1 = 0.0s, Z2 = 0.30s, Z3 = 0.80s)
    bool in_primary_ohms{true};
    // Least current in the faulted phases, percent of the CT rating. With less, the impedance is not reliable and relays
    // block the zone.
    Real min_current_pct{10.0};

    // Positive-sequence memory polarization factor (0.0 = self-polarized, 0.8 = 80% pre-fault memory V1)
    Real memory_polarization_factor{0.5};

    // Quadrilateral resistive reach blinders (Ohms) and reactance line tilt (deg)
    Real quad_r_right_ohms{15.0};
    Real quad_r_left_ohms{15.0};
    Real quad_tilt_deg{0.0};

    // Zero-sequence residual compensation k0 = (Z0 - Z1) / (3 * Z1) and mutual k0m = Z0m / (3 * Z1)
    Complex k0_factor{0.667, 0.0};
    Complex k0m_factor{0.0, 0.0};
    int mutual_parallel_line_id{-1};

    // Load encroachment blocking
    bool load_encroachment_enabled{false};
    LoadBlocking load_blocking{LoadBlocking::Area};
    // Blinders: where they cross the R axis, in the same ohms as the reach. Zero leaves that side open.
    Real blinder_right_ohms{0.0};
    Real blinder_left_ohms{0.0};
    Real blinder_angle_deg{0.0}; // zero: the same as line_angle_deg
    // Load area
    Real min_load_impedance_ohms{50.0};
    Real max_load_angle_deg{30.0};
    bool enabled{true};
    std::string enabled_by; // as for overcurrent elements
    bool trips{true};
    PilotRole pilot_role{PilotRole::Automatic};

    /// How far z is inside each blinder, right and left. Negative is outside. Linear in z.
    [[nodiscard]] std::array<Real, 2> inside_blinders(Complex z_ohms) const noexcept;

    /// Check if an apparent impedance Z_app (in same Ohms base as reach_ohms) is inside this zone,
    /// accounting for dynamic Mho expansion when memory polarization voltage V_pol is provided.
    [[nodiscard]] bool is_impedance_inside(
        Complex z_app_ohms,
        Complex v_loop_fault = {1.0, 0.0},
        Complex v_loop_mem = {1.0, 0.0}) const noexcept;
    Identity uid;
};

/// The role that an element has in the pilot scheme. Automatic: what looks in reverse blocks, zone 1 underreaches and zone 2
/// overreaches. How far an overcurrent element sees depends on the system, so one that does not look in reverse has no role then.
[[nodiscard]] inline PilotRole role_in_scheme(const DistanceZone& z) noexcept {
    if (z.pilot_role != PilotRole::Automatic) return z.pilot_role;
    if (z.direction == DirectionMode::Reverse) return PilotRole::Blocking;
    return z.zone_number == 1 ? PilotRole::Underreaching : z.zone_number == 2 ? PilotRole::Overreaching : PilotRole::None;
}
[[nodiscard]] inline PilotRole role_in_scheme(const OvercurrentElement& e) noexcept {
    if (e.pilot_role != PilotRole::Automatic) return e.pilot_role;
    return e.direction == DirectionMode::Reverse ? PilotRole::Blocking : PilotRole::None;
}

/// Line Current Differential (87L Alpha-Plane) & Percentage Differential (87T) Element
struct DifferentialElement {
    std::string id{"87L"};
    InstrumentTransformers transformers{};
    bool is_alpha_plane{true};
    int remote_relay_group_id{-1};
    int second_remote_relay_group_id{-1}; // at a three-winding transformer, which has two other sides

    // Minimum differential pickup in secondary Amps
    Real pickup_diff_sec_amps{1.0};
    // Alpha-plane restraint radius ratio R_max (e.g. 6.0) and restraint angle sector (e.g. 195 deg)
    Real alpha_restraint_ratio{6.0};
    Real alpha_restraint_angle_deg{195.0}; // width of the sector around 180 degrees that restrains

    // Percentage differential dual-slope settings
    Real slope1_pct{25.0};
    Real slope2_pct{60.0};
    Real slope_breakpoint_sec_amps{10.0};
    Real delay_sec{0.016}; // ~1 cycle high-speed differential
    bool enabled{true};
    Identity uid;
};

/// Pilot / Teleprotection Logic Scheme type (ASPEN OneLiner Scheme parity)
enum class PilotSchemeType : std::uint8_t {
    StepDistanceAndOC = 0, // Standard non-pilot stepped zones & overcurrent
    PUTT = 1,              // Permissive Underreaching Transfer Trip (Z1 sends, Z2 + RX trips)
    POTT = 2,              // Permissive Overreaching Transfer Trip (Z2/67N sends, Z2/67N + RX trips + Echo)
    DCB = 3,               // Directional Comparison Blocking (Reverse Z3R/67R sends block, Z2 trips after coord delay)
    DCUB = 4               // Directional Comparison Unblocking
};

struct PilotSchemeConfig {
    PilotSchemeType scheme_type{PilotSchemeType::StepDistanceAndOC};
    int remote_relay_group_id{-1};
    Real channel_delay_sec{0.016};      // Teleprotection channel propagation time (~1 cycle = 16.7 ms)
    Real dcb_coord_delay_sec{0.025};    // DCB coordination wait time before unblocked Z2 trips
    bool pott_echo_enabled{true};       // Echo permissive back if local breaker is open or reverse element silent
    bool breaker_failure_enabled{false};
    Real breaker_failure_delay_sec{0.150}; // 50BF backup trip timer (9 cycles)

    // Optional custom SELogic-style boolean trip equation (e.g., "Z1P OR Z1G OR (Z2G AND RX_PERM)")
    std::string custom_trip_equation;
};

/// One of the relays at a breaker: what it is, for the records, and whether it is in service. Its elements are those of the
/// group whose names start with its own: "A.Z1P" is the Z1P of relay A.
struct RelayDevice {
    std::string id; // letters, digits and underscores, so that the names of its elements work in a trip equation
    std::string role;
    std::string manufacturer;
    std::string model;
    std::string serial_number;
    std::string firmware;
    std::string settings_date;
    std::string notes;
    bool in_service{true};
    Identity uid;
};

/// The relays at one place: at one end of a line or transformer, looking into it, or in the neutral of a transformer winding
/// or grounding bank. In a neutral there is only one current, so only elements that measure 3I0 work there.
struct RelayGroup {
    int id{0};
    std::string name;
    Ref branch{Kind::Line, 0};
    End end{End::First};

    Real breaker_interrupt_time_sec{0.050}; // Standard 3-cycle (50 ms at 60 Hz) breaker interrupting time

    std::vector<OvercurrentElement> oc_elements;
    std::vector<DistanceZone> distance_zones;
    std::vector<DifferentialElement> diff_elements;
    PilotSchemeConfig pilot_scheme{};
    std::vector<RelayDevice> devices; // may be empty: nobody has written down which relays these are
    bool in_service{true};

    /// The relay that an element is in, or null if that is not recorded.
    [[nodiscard]] const RelayDevice* device_of(const std::string& element) const {
        for (const auto& d : devices) {
            if (element.size() > d.id.size() && element[d.id.size()] == '.' && element.starts_with(d.id)) return &d;
        }
        return nullptr;
    }
    /// The name of an element within its relay.
    [[nodiscard]] std::string short_name(const std::string& element) const {
        const auto* d = device_of(element);
        return d ? element.substr(d->id.size() + 1) : element;
    }
    /// Whether an element is in use, and the relay that it is in also.
    template <class Element>
    [[nodiscard]] bool uses(const Element& e) const {
        if (!e.enabled) return false;
        const auto* d = device_of(e.id);
        return !d || d->in_service;
    }
    Identity uid;
};

/// Evaluation result of a single protective element for a specific fault condition.
struct ElementOperation {
    std::string element_id;
    std::string element_type; // "OC", "DIST", "DIFF", "SCHEME"
    bool picked_up{false}; // without a time if the element does not trip
    bool directional_ok{true};
    std::string silent_because; // why a differential element cannot compare anything, or nothing
    std::string held_by; // it would have picked up, but this element, which enables it, has not
    Real operating_quantity{0.0}; // Secondary Amps (for OC/Diff) or Apparent Ohms (for Distance)
    Real multiple_of_pickup{0.0};
    Complex apparent_impedance_ohms{0.0, 0.0};
    std::string active_loop;      // e.g., "AG", "BC", "3I0"
    // For a distance zone: what its loops AB, BC and CA, or AG, BG and CG, come to in primary ohms, whether the fault is on
    // those phases or not. 1e6 where there is less current than the zone needs.
    std::array<Complex, 3> loops_pri_ohms{};
    std::optional<Real> relay_operate_time_sec;
    std::optional<Real> breaker_clear_time_sec;
};

struct RelayGroupEvaluation {
    int relay_group_id{0};
    std::string relay_group_name;
    int branch_id{0};
    int terminal_bus_id{0};

    // Primary voltages to ground at this end and currents into the branch. Each element scales them by its own ratios.
    // In a neutral the current is the one that comes up from ground, as 3I0, so each phase here is a third of it.
    PhaseABC v_abc_kv{};
    Seq012 v_012_kv{};
    PhaseABC i_abc_amps{};
    Seq012 i_012_amps{};

    // Measured primary apparent impedances for all 6 distance loops (AG, BG, CG, AB, BC, CA)
    std::array<Complex, 3> z_ground_loops_pri_ohms{};
    std::array<Complex, 3> z_phase_loops_pri_ohms{};

    std::vector<ElementOperation> element_ops;

    // Fastest tripping element in this relay group
    bool will_trip{false};
    std::string fastest_element_id;
    Real fastest_relay_time_sec{1e9};
    Real fastest_breaker_clear_time_sec{1e9};

    // Teleprotection pilot signals asserted by this relay group
    bool asserts_permissive_tx{false};
    bool asserts_blocking_tx{false};
};

/// Evaluates SELogic-style boolean expressions (AND, OR, NOT, parentheses) over element pickup states.
class SELogicEvaluator {
public:
    [[nodiscard]] static bool evaluate(
        const std::string& expr,
        const std::unordered_map<std::string, bool>& variables);
};

} // namespace vail::protection
