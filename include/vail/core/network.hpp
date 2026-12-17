#pragma once

#include <vail/core/identity.hpp>
#include <vail/core/types.hpp>
#include <vail/core/units.hpp>

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace vail {

enum class BusType : std::uint8_t {
    PQ = 0,
    PV = 1,
    Slack = 2,
    Isolated = 3
};

enum class WindingConnection : std::uint8_t {
    WyeGrounded = 0,   // YG
    WyeUngrounded = 1, // Y
    DeltaLagging = 2,  // D1 (-30 deg phase shift)
    DeltaLeading = 3,  // D11 (+30 deg phase shift)
    Auto = 4           // Autotransformer common/series winding
};

/// Point on the one-line diagram, in scene units.
struct DiagramPoint {
    Real x{0.0};
    Real y{0.0};
    bool operator==(const DiagramPoint&) const = default;
};

/// How a two-terminal branch is drawn: where it lands along each bus bar, and any user-placed bends.
struct BranchGraphic {
    Real from_offset{0.0};
    Real to_offset{0.0};
    std::vector<DiagramPoint> bends; // empty = routed automatically
    bool placed{false};
};

/// How bus-connected equipment is drawn: position along the bar and which side it hangs from
/// (+1 = right of a vertical bar / below a horizontal bar, -1 = the opposite side).
struct EquipmentGraphic {
    Real offset{0.0};
    int side{1};
    bool placed{false};
};

/// A three-winding transformer is drawn as a symbol joined to each of its buses.
struct Xfmr3Graphic {
    DiagramPoint center;
    std::array<Real, 3> offsets{0.0, 0.0, 0.0};
    bool placed{false};
};

struct Substation {
    int id{0};
    std::string name;
    Real latitude{0.0};
    Real longitude{0.0};
    Identity uid;
};

struct Bus {
    int id{0};
    std::string name;
    Real base_kv{138.0};
    BusType type{BusType::PQ};
    int area{1};
    int zone{1};
    int substation_id{0};

    // Power Flow state / initial condition
    Real v_mag_pu{1.0};
    Real v_ang_deg{0.0};
    Real v_min_pu{0.95};
    Real v_max_pu{1.05};

    // Schematic One-Line Coordinates (CAD scene units)
    Real pos_x{0.0};
    Real pos_y{0.0};
    bool has_position{false};
    Real bar_length{0.0}; // 0 = not drawn yet
    bool bar_vertical{false};

    [[nodiscard]] Complex v_phasor_pu() const noexcept {
        return phasor_deg(v_mag_pu, v_ang_deg);
    }
    Identity uid;
};

enum class ConductorMetal : std::uint8_t { Aluminum = 0, Copper = 1 };

struct TransmissionLine {
    int id{0};
    std::string name;
    std::string circuit_id{"1"};
    int bus_from{0};
    int bus_to{0};

    // Positive, negative, and zero-sequence impedances & charging susceptances in pu on system MVA base
    Real r1_pu{0.0};
    Real x1_pu{0.01};
    Real b1_pu{0.0};

    Real r2_pu{0.0};
    Real x2_pu{0.01};
    Real b2_pu{0.0};

    Real r0_pu{0.0};
    Real x0_pu{0.03};
    Real b0_pu{0.0};

    Real length_miles{1.0};
    bool use_long_line_correction{false};

    Real rate_a_mva{100.0};
    Real rate_b_mva{120.0};
    Real rate_c_mva{150.0};

    // The most that relays have to let through, at rated voltage. Zero means not entered.
    Real max_load_mva{0.0};
    Real max_load_angle_deg{30.0}; // of the load current, leading or lagging
    Real max_load_v_pu{0.85};      // how low the voltage may be with that current

    // For the conductor's damage curve. Zero means not entered.
    ConductorMetal conductor_metal{ConductorMetal::Aluminum};
    Real conductor_kcmil{0.0};       // of one conductor, without any steel
    int conductors_per_phase{1};
    Real conductor_start_c{0.0};     // before the fault
    Real conductor_limit_c{0.0};     // the hottest it may get during a fault

    // Per-pole terminal breaker status (A, B, C) for close-in, line-end, and stepped-event simulation
    std::array<bool, 3> breaker_from_closed{true, true, true};
    std::array<bool, 3> breaker_to_closed{true, true, true};
    bool in_service{true};

    BranchGraphic graphic;

    [[nodiscard]] Complex z1_pu() const noexcept { return {r1_pu, x1_pu}; }
    [[nodiscard]] Complex z2_pu() const noexcept {
        return (r2_pu == 0.0 && x2_pu == 0.0) ? Complex{r1_pu, x1_pu} : Complex{r2_pu, x2_pu};
    }
    [[nodiscard]] Complex z0_pu() const noexcept { return {r0_pu, x0_pu}; }
    Identity uid;
};

/// Zero-sequence mutual coupling between two transmission lines (supports partial-line sections like ASPEN).
struct MutualCouplingPair {
    int id{0};
    int line1_id{0};
    int line2_id{0};
    // Section percentages along line 1 and line 2 [0, 100]
    Real from_pct_1{0.0};
    Real to_pct_1{100.0};
    Real from_pct_2{0.0};
    Real to_pct_2{100.0};
    // Total zero-sequence mutual impedance across the coupled section in pu on system MVA base
    Real rm0_pu{0.0};
    Real xm0_pu{0.0};

    [[nodiscard]] Complex zm0_pu() const noexcept { return {rm0_pu, xm0_pu}; }
    Identity uid;
};

struct Transformer2W {
    int id{0};
    std::string name;
    std::string circuit_id{"1"};
    int bus_primary{0};
    int bus_secondary{0};

    // Leakage impedances in pu on system MVA base
    Real r1_pu{0.0};
    Real x1_pu{0.05};
    Real r0_pu{0.0};
    Real x0_pu{0.05};

    // Magnetizing branch in pu on system MVA base
    Real g_mag_pu{0.0};
    Real b_mag_pu{0.0};

    WindingConnection conn_primary{WindingConnection::WyeGrounded};
    WindingConnection conn_secondary{WindingConnection::WyeGrounded};

    // Neutral grounding impedances in pu on system MVA base (3*Zg enters zero-sequence path). An autotransformer has one
    // neutral for both windings: the primary's counts, or the secondary's if only that one is entered.
    Real rg_primary_pu{0.0};
    Real xg_primary_pu{0.0};
    Real rg_secondary_pu{0.0};
    Real xg_secondary_pu{0.0};

    // Optional buried delta tertiary (provides zero-sequence ground path in Yg-Y or Yg-Yg units)
    bool has_buried_tertiary_delta{false};
    Real r0_tertiary_pu{0.0};
    Real x0_tertiary_pu{0.10};

    // Off-nominal tap ratios (pu) and phase shift angle (degrees: V_primary leads V_secondary by this much more than the
    // winding connections make it)
    Real tap_primary_pu{1.0};
    Real tap_secondary_pu{1.0};
    Real phase_shift_deg{0.0};

    // Under-Load Tap Changer (ULTC) control parameters
    bool ultc_enabled{false};
    int controlled_bus{0};
    Real v_target_pu{1.0};
    Real v_deadband_pu{0.01};
    Real tap_min_pu{0.90};
    Real tap_max_pu{1.10};
    Real tap_step_pu{0.00625}; // 5/8% standard step

    Real rate_a_mva{100.0};
    bool breaker_primary_closed{true}; // an open side is cut off from its bus
    bool breaker_secondary_closed{true};
    bool in_service{true};

    // For its damage curve. Zero means not entered.
    Real self_cooled_mva{0.0}; // three-phase, the lowest cooling stage
    bool frequent_faults{true}; // through faults happen often enough for mechanical damage to add up

    Real mva_base{100.0}; // Nameplate base used for data entry; impedances above stay on the system base
    BranchGraphic graphic;

    /// The buses that it joins to each other as it is now.
    [[nodiscard]] std::vector<int> joined_buses() const {
        std::vector<int> out;
        if (in_service && breaker_primary_closed) out.push_back(bus_primary);
        if (in_service && breaker_secondary_closed) out.push_back(bus_secondary);
        return out;
    }
    Identity uid;
};

struct Transformer3W {
    int id{0};
    std::string name;
    int bus_primary{0};
    int bus_secondary{0};
    int bus_tertiary{0};

    // Star-equivalent branch impedances in pu on system MVA base
    Complex z1_p_pu{0.0, 0.03};
    Complex z1_s_pu{0.0, 0.03};
    Complex z1_t_pu{0.0, 0.03};

    Complex z0_p_pu{0.0, 0.03};
    Complex z0_s_pu{0.0, 0.03};
    Complex z0_t_pu{0.0, 0.03};

    WindingConnection conn_primary{WindingConnection::WyeGrounded};
    WindingConnection conn_secondary{WindingConnection::WyeGrounded};
    WindingConnection conn_tertiary{WindingConnection::DeltaLagging};

    // Neutral to ground. Autotransformer windings share one neutral: the first of them with an impedance counts.
    Complex zg_primary_pu{0.0, 0.0};
    Complex zg_secondary_pu{0.0, 0.0};
    Complex zg_tertiary_pu{0.0, 0.0};

    Real tap_primary_pu{1.0};
    Real tap_secondary_pu{1.0};
    Real tap_tertiary_pu{1.0};
    bool breaker_primary_closed{true};
    bool breaker_secondary_closed{true};
    bool breaker_tertiary_closed{true};
    bool in_service{true};

    Xfmr3Graphic graphic;

    [[nodiscard]] std::vector<int> joined_buses() const {
        std::vector<int> out;
        if (in_service && breaker_primary_closed) out.push_back(bus_primary);
        if (in_service && breaker_secondary_closed) out.push_back(bus_secondary);
        if (in_service && breaker_tertiary_closed) out.push_back(bus_tertiary);
        return out;
    }
    Identity uid;
};

struct Generator {
    int id{0};
    std::string name;
    int bus_id{0};

    Real p_mw{0.0};
    Real q_mvar{0.0};
    Real q_min_mvar{-9999.0};
    Real q_max_mvar{9999.0};
    Real v_set_pu{1.0};
    Real mva_base{100.0};

    // Impedances in pu on system MVA base
    Real ra_pu{0.0};
    Real xd_sub_pu{0.15}; // Subtransient X''d (default for short-circuit)
    Real xd_tran_pu{0.22}; // Transient X'd
    Real xd_sync_pu{1.20}; // Synchronous Xd
    Real r2_pu{0.0};
    Real x2_pu{0.15};
    Real r0_pu{0.0};
    Real x0_pu{0.05};

    // Neutral grounding impedance in pu on system MVA base
    Real rn_pu{0.0};
    Real xn_pu{0.0};
    bool grounded{true};
    bool in_service{true};

    EquipmentGraphic graphic;

    [[nodiscard]] Complex z1_fault_pu() const noexcept { return {ra_pu, xd_sub_pu}; }
    [[nodiscard]] Complex z2_fault_pu() const noexcept { return {r2_pu, x2_pu}; }
    [[nodiscard]] Complex z0_fault_pu() const noexcept {
        if (!grounded) return {1e9, 1e9};
        return {r0_pu + 3.0 * rn_pu, x0_pu + 3.0 * xn_pu};
    }
    Identity uid;
};

/// What an inverter does when a fault takes away the voltage that its controls follow. The numbers are stored in study files.
enum class LowVoltageMode : std::uint8_t {
    HoldAngle = 0,     // keeps the angle from before the fault
    FollowVoltage = 1, // follows what is left, although that may be only what its own current makes
    Cease = 2          // supplies nothing below a set voltage (momentary cessation)
};

/// IEEE 2800 Inverter-Based Resource (Type 3 / Type 4 Wind, Solar PV, BESS)
/// Modeled as a voltage-dependent current source during short-circuit studies.
struct InverterBasedResource {
    int id{0};
    std::string name;
    int bus_id{0};

    Real p_mw{0.0};
    Real q_mvar{0.0};
    Real v_set_pu{1.0};
    Real q_min_mvar{-50.0};
    Real q_max_mvar{50.0};
    Real mva_rating{100.0};

    // Short-circuit current limit parameters (IEEE 2800)
    Real i_max_pu{1.20};             // Max total phase current in pu of inverter MVA rating
    Real k_v1{2.0};                  // Positive-sequence reactive current factor: dIq1 = k_v1 * (0.9 - V1)
    Real k_v2{2.0};                  // Negative-sequence current factor: Iq2 = k_v2 * V2
    bool inject_negative_sequence{true};
    bool reactive_priority{true};    // True = Q-priority, False = P-priority
    LowVoltageMode low_voltage_mode{LowVoltageMode::HoldAngle};
    Real cease_below_pu{0.50};       // for Cease: of the positive-sequence voltage that the grid leaves
    bool in_service{true};

    EquipmentGraphic graphic;
    Identity uid;
};

struct Load {
    int id{0};
    std::string name;
    int bus_id{0};

    Real p_mw{0.0};
    Real q_mvar{0.0};

    // ZIP fractions (sum = 1.0): Constant-Z, Constant-I, Constant-P
    Real zip_z_frac{0.0};
    Real zip_i_frac{0.0};
    Real zip_p_frac{1.0};

    bool include_in_short_circuit{false};
    bool grounded_wye{true};
    bool in_service{true};

    EquipmentGraphic graphic;
    Identity uid;
};

struct Shunt {
    int id{0};
    std::string name;
    int bus_id{0};

    // Nominal MW conductance and MVar susceptance at V = 1.0 pu (positive B = capacitor)
    Real g_mw{0.0};
    Real b_mvar{0.0};
    bool grounded_wye{true};
    bool in_service{true};

    EquipmentGraphic graphic;
    Identity uid;
};

/// A zigzag or other grounding transformer: a path to ground for zero sequence, and nothing else. The impedance is per
/// phase, in pu on the system MVA base.
struct GroundingBank {
    int id{0};
    std::string name;
    int bus_id{0};

    Real r0_pu{0.0};
    Real x0_pu{0.0};
    Real rn_pu{0.0}; // neutral to ground
    Real xn_pu{0.0};
    bool in_service{true};

    EquipmentGraphic graphic;

    [[nodiscard]] Complex z0_fault_pu() const noexcept { return {r0_pu + 3.0 * rn_pu, x0_pu + 3.0 * xn_pu}; }
    Identity uid;
};

/// Thread-safe, cloneable power network model supporting both Power Flow and Short-Circuit analysis.
class NetworkModel {
public:
    NetworkModel() = default;
    explicit NetworkModel(Real base_mva, Real freq_hz = 60.0)
        : base_mva_(base_mva), frequency_hz_(freq_hz) {}

    [[nodiscard]] Real base_mva() const noexcept { return base_mva_; }
    void set_base_mva(Real mva) noexcept { base_mva_ = mva; }

    [[nodiscard]] Real frequency_hz() const noexcept { return frequency_hz_; }
    void set_frequency_hz(Real freq) noexcept { frequency_hz_ = freq; }

    int add_substation(Substation sub);
    int add_bus(Bus bus);
    int add_line(TransmissionLine line);
    int add_mutual_coupling(MutualCouplingPair mutual);
    int add_transformer_2w(Transformer2W xfmr);
    int add_transformer_3w(Transformer3W xfmr);
    int add_generator(Generator gen);
    int add_ibr(InverterBasedResource ibr);
    int add_load(Load load);
    int add_shunt(Shunt shunt);
    int add_grounding_bank(GroundingBank bank);

    bool remove_bus(int bus_id);
    bool remove_line(int line_id);
    bool remove_transformer_2w(int xfmr_id);
    bool remove_transformer_3w(int xfmr_id);

    /// Change a bus number and every reference to it. Fails if old_id is missing or new_id is taken or < 1.
    bool renumber_bus(int old_id, int new_id);

    [[nodiscard]] std::optional<std::size_t> bus_index(int bus_id) const noexcept;
    [[nodiscard]] const Bus& bus_by_id(int bus_id) const;
    [[nodiscard]] Bus& bus_by_id(int bus_id);

    [[nodiscard]] const std::vector<Substation>& substations() const noexcept { return substations_; }
    [[nodiscard]] std::vector<Substation>& substations_mut() noexcept { return substations_; }
    [[nodiscard]] const std::vector<Bus>& buses() const noexcept { return buses_; }
    [[nodiscard]] std::vector<Bus>& buses_mut() noexcept { return buses_; }
    [[nodiscard]] const std::vector<TransmissionLine>& lines() const noexcept { return lines_; }
    [[nodiscard]] std::vector<TransmissionLine>& lines_mut() noexcept { return lines_; }
    [[nodiscard]] const std::vector<MutualCouplingPair>& mutuals() const noexcept { return mutuals_; }
    [[nodiscard]] std::vector<MutualCouplingPair>& mutuals_mut() noexcept { return mutuals_; }
    [[nodiscard]] const std::vector<Transformer2W>& transformers_2w() const noexcept { return transformers_2w_; }
    [[nodiscard]] std::vector<Transformer2W>& transformers_2w_mut() noexcept { return transformers_2w_; }
    [[nodiscard]] const std::vector<Transformer3W>& transformers_3w() const noexcept { return transformers_3w_; }
    [[nodiscard]] std::vector<Transformer3W>& transformers_3w_mut() noexcept { return transformers_3w_; }
    [[nodiscard]] const std::vector<Generator>& generators() const noexcept { return generators_; }
    [[nodiscard]] std::vector<Generator>& generators_mut() noexcept { return generators_; }
    [[nodiscard]] const std::vector<InverterBasedResource>& ibrs() const noexcept { return ibrs_; }
    [[nodiscard]] std::vector<InverterBasedResource>& ibrs_mut() noexcept { return ibrs_; }
    [[nodiscard]] const std::vector<Load>& loads() const noexcept { return loads_; }
    [[nodiscard]] std::vector<Load>& loads_mut() noexcept { return loads_; }
    [[nodiscard]] const std::vector<Shunt>& shunts() const noexcept { return shunts_; }
    [[nodiscard]] std::vector<Shunt>& shunts_mut() noexcept { return shunts_; }
    [[nodiscard]] const std::vector<GroundingBank>& grounding_banks() const noexcept { return grounding_banks_; }
    [[nodiscard]] std::vector<GroundingBank>& grounding_banks_mut() noexcept { return grounding_banks_; }

    /// Compute exact two-port pi-equivalent (y_series, y_shunt_from, y_shunt_to) for a line in sequence s (0,1,2)
    static void compute_line_pi_params(
        const TransmissionLine& line,
        int seq,
        Complex& y_series,
        Complex& y_shunt_from,
        Complex& y_shunt_to) noexcept;

    /// Compute 2x2 nodal admittance stamp (Y_pp, Y_ps, Y_sp, Y_ss) for a 2W transformer in sequence s (0,1,2)
    /// For short-circuit zero-sequence (seq == 0), accurately handles Yg-Yg, Yg-D, Yg-Y, buried delta, 3*Zg, and the
    /// neutral that the windings of an autotransformer share.
    void compute_xfmr2w_nodal_stamp(
        const Transformer2W& xfmr,
        int seq,
        bool include_phase_shift,
        Complex& y_pp,
        Complex& y_ps,
        Complex& y_sp,
        Complex& y_ss) const noexcept;

    /// Nodal admittance stamp for a three-winding transformer in sequence s (0,1,2), ordered primary, secondary, tertiary.
    [[nodiscard]] std::array<std::array<Complex, 3>, 3> compute_xfmr3w_nodal_stamp(
        const Transformer3W& xfmr,
        int seq,
        bool include_phase_shift) const noexcept;

    /// Angle by which the primary voltage leads the secondary because of the winding connections.
    [[nodiscard]] static Real connection_shift_deg(const Transformer2W& xfmr) noexcept;

    /// The same with the entered shift added.
    [[nodiscard]] static Real xfmr2w_shift_deg(const Transformer2W& xfmr) noexcept;

    /// Angle of a winding's terminal voltage relative to a wye winding of the same transformer.
    [[nodiscard]] static Real winding_shift_deg(WindingConnection connection) noexcept;

private:
    Real base_mva_{100.0};
    Real frequency_hz_{60.0};

    std::vector<Substation> substations_;
    std::vector<Bus> buses_;
    std::unordered_map<int, std::size_t> bus_id_to_idx_;

    std::vector<TransmissionLine> lines_;
    std::vector<MutualCouplingPair> mutuals_;
    std::vector<Transformer2W> transformers_2w_;
    std::vector<Transformer3W> transformers_3w_;
    std::vector<Generator> generators_;
    std::vector<InverterBasedResource> ibrs_;
    std::vector<Load> loads_;
    std::vector<Shunt> shunts_;
    std::vector<GroundingBank> grounding_banks_;
};

} // namespace vail
