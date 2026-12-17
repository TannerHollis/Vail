#pragma once

#include <vail/compute/gpu_backend.hpp>
#include <vail/core/network.hpp>
#include <vail/core/types.hpp>

#include <array>
#include <optional>
#include <string>
#include <vector>

namespace vail::shortcircuit {

enum class FaultType : std::uint8_t {
    LLLG = 0,         // 3-Phase to Ground
    LLL = 1,          // 3-Phase Clear of Ground
    LG_A = 2,         // Single-Line-to-Ground (A-G)
    LG_B = 3,         // Single-Line-to-Ground (B-G)
    LG_C = 4,         // Single-Line-to-Ground (C-G)
    LL_BC = 5,        // Line-to-Line (B-C)
    LL_CA = 6,        // Line-to-Line (C-A)
    LL_AB = 7,        // Line-to-Line (A-B)
    LLG_BC = 8,       // Double-Line-to-Ground (B-C-G)
    LLG_CA = 9,       // Double-Line-to-Ground (C-A-G)
    LLG_AB = 10,      // Double-Line-to-Ground (A-B-G)
    Open1Phase_A = 11,// Series 1-Phase Open (Phase A)
    Open1Phase_B = 12,// Series 1-Phase Open (Phase B)
    Open1Phase_C = 13,// Series 1-Phase Open (Phase C)
    Open2Phase_BC = 14,// Series 2-Phase Open (Phases B & C)
    Open2Phase_CA = 15,// Series 2-Phase Open (Phases C & A)
    Open2Phase_AB = 16 // Series 2-Phase Open (Phases A & B)
};

[[nodiscard]] constexpr bool is_open_phase(FaultType t) noexcept { return t >= FaultType::Open1Phase_A; }

enum class FaultLocationKind : std::uint8_t {
    Bus = 0,          // Bus or Close-In fault
    SlidingLine = 1,  // Intermediate fault at location_pct in (0, 100) along a line
    LineEndFrom = 2,  // Line-end fault near bus_from with breaker at bus_from open
    LineEndTo = 3,    // Line-end fault near bus_to with breaker at bus_to open
    SeriesLine = 4    // Open conductors at location_pct along a line. Nothing flows to ground there
};

enum class PreFaultCondition : std::uint8_t {
    FlatStart = 0,    // Classical 1.0 < 0 deg pu pre-fault profile
    PowerFlow = 1     // Superposition on solved Power Flow bus voltages
};

struct FaultSpec {
    FaultLocationKind location_kind{FaultLocationKind::Bus};
    FaultType fault_type{FaultType::LLLG};
    int target_bus_id{0};
    int target_line_id{0};
    Real line_location_pct{50.0}; // For SlidingLine and SeriesLine: (0.0, 100.0) from bus_from
    Real r_fault_ohms{0.0};       // Physical fault resistance in Ohms (if use_ohms == true)
    Real x_fault_ohms{0.0};
    Complex z_fault_pu{0.0, 0.0}; // Fault impedance in pu on system MVA base
    bool use_physical_ohms{false};
    int outage_line_id{-1};       // Optional N-1 line outage applied simultaneously

    [[nodiscard]] static FaultSpec bus_fault(
        int bus_id,
        FaultType type = FaultType::LLLG,
        Complex zf_pu = {0.0, 0.0}) noexcept {
        FaultSpec s{};
        s.location_kind = FaultLocationKind::Bus;
        s.fault_type = type;
        s.target_bus_id = bus_id;
        s.z_fault_pu = zf_pu;
        return s;
    }

    [[nodiscard]] static FaultSpec sliding_fault(
        int line_id,
        Real pct,
        FaultType type = FaultType::LG_A,
        Complex zf_pu = {0.0, 0.0}) noexcept {
        FaultSpec s{};
        s.location_kind = FaultLocationKind::SlidingLine;
        s.fault_type = type;
        s.target_line_id = line_id;
        s.line_location_pct = pct;
        s.z_fault_pu = zf_pu;
        return s;
    }

    [[nodiscard]] static FaultSpec line_end_fault(
        int line_id,
        bool open_at_to_end,
        FaultType type = FaultType::LG_A,
        Complex zf_pu = {0.0, 0.0}) noexcept {
        FaultSpec s{};
        s.location_kind = open_at_to_end ? FaultLocationKind::LineEndTo : FaultLocationKind::LineEndFrom;
        s.fault_type = type;
        s.target_line_id = line_id;
        s.z_fault_pu = zf_pu;
        return s;
    }

    [[nodiscard]] static FaultSpec open_phase_fault(
        int line_id,
        FaultType open_type = FaultType::Open1Phase_A,
        Real pct = 50.0) noexcept {
        FaultSpec s{};
        s.location_kind = FaultLocationKind::SeriesLine;
        s.fault_type = open_type;
        s.target_line_id = line_id;
        s.line_location_pct = pct;
        return s;
    }
};

struct ShortCircuitOptions {
    PreFaultCondition pre_fault{PreFaultCondition::FlatStart};
    bool include_transformer_phase_shift{true};
    bool include_ibr_contributions{true};
    int max_ibr_iterations{200};
    bool prefer_gpu{true};
};

struct BusFaultState {
    int bus_id{0};
    std::string bus_name;
    Real base_kv{138.0};
    Seq012 v_012_pu{};
    PhaseABC v_abc_pu{};
    PhaseABC v_abc_kv_ln{};
    Complex v1_pre_pu{1.0, 0.0}; // before the fault, on the same angle reference
};

struct BranchFaultContribution {
    int branch_id{0};
    bool is_transformer{false};
    std::string name;
    int bus_from{0};
    int bus_to{0};

    // Currents flowing out of bus_from toward bus_to
    Seq012 i_from_012_pu{};
    PhaseABC i_from_abc_pu{};
    PhaseABC i_from_abc_amps{};

    // Currents flowing out of bus_to toward bus_from
    Seq012 i_to_012_pu{};
    PhaseABC i_to_abc_pu{};
    PhaseABC i_to_abc_amps{};

    // Apparent positive-sequence impedance seen from bus_from (V1_from / I1_from) in pu
    Complex z1_apparent_from_pu{0.0, 0.0};
};

/// Currents from each bus into a three-winding transformer, ordered primary, secondary, tertiary.
struct Transformer3WContribution {
    int id{0};
    std::array<Seq012, 3> i_012_pu{};
    std::array<PhaseABC, 3> i_abc_amps{};
};

/// Current from a bus into its grounding bank. It is all zero sequence.
struct GroundingBankContribution {
    int id{0};
    Seq012 i_012_pu{};
    PhaseABC i_abc_amps{};
};

/// Current from a generator or inverter into its bus.
struct SourceContribution {
    int id{0};
    bool is_inverter{false};
    int bus_id{0};
    Seq012 i_012_pu{};
    PhaseABC i_abc_amps{};
};

struct FaultResult {
    bool success{false};
    /// False when the currents of the inverters and the voltages did not agree in the end. The currents are only approximate then.
    bool inverters_settled{true};
    /// Whether the two sides of a transformer are turned against each other by its windings, as in the options.
    bool phase_shifts_included{true};
    FaultSpec spec{};
    int effective_fault_bus_id{0};
    Real fault_base_kv{138.0};

    // Driving-point Thevenin sequence impedances at the fault location (pu). With open conductors, those across the opening
    Complex z0_thevenin_pu{0.0, 0.0};
    Complex z1_thevenin_pu{0.0, 0.0};
    Complex z2_thevenin_pu{0.0, 0.0};
    Real xr_ratio{0.0};

    // Total fault current at the fault point. With open conductors, what still flows through the line there from its first bus
    Seq012 i_fault_012_pu{};
    PhaseABC i_fault_abc_pu{};
    PhaseABC i_fault_abc_amps{};
    Real max_phase_fault_amps{0.0};

    // Post-fault voltages at the fault point. With open conductors, on the side of the line's first bus
    Seq012 v_fault_012_pu{};
    PhaseABC v_fault_abc_pu{};

    // Full network post-fault bus voltages and branch contributions
    std::vector<BusFaultState> bus_states;
    std::vector<BranchFaultContribution> branch_contributions;
    std::vector<Transformer3WContribution> transformer3_contributions;
    std::vector<GroundingBankContribution> bank_contributions;
    /// Only filled in for a flat pre-fault profile; with a power flow profile the load current is not separated out.
    std::vector<SourceContribution> source_contributions;
};

/// Sequence currents (pu) leaving the two ends of a line or two-winding transformer. An end whose breaker the fault
/// location holds open has no value. Works on a faulted line too, which the solver splits in two.
struct BranchEndCurrents {
    std::optional<Seq012> from;
    std::optional<Seq012> to;
};
[[nodiscard]] BranchEndCurrents branch_end_currents(const FaultResult& fault, const BranchFaultContribution& branch);

struct FaultSweepSummaryItem {
    FaultSpec spec{};
    int fault_bus_id{0};
    Real base_kv{138.0};
    Complex z0_th_pu{};
    Complex z1_th_pu{};
    Complex z2_th_pu{};
    Seq012 i_fault_012_pu{};
    PhaseABC i_fault_abc_pu{};
    PhaseABC i_fault_abc_amps{};
    PhaseABC v_fault_abc_pu{};
    Real max_fault_amps{0.0};
};

class ShortCircuitSolver {
public:
    /// Simulate a single fault (Bus, Sliding Line, Line-End, or Open-Phase Series Fault).
    [[nodiscard]] static FaultResult simulate_fault(
        const NetworkModel& net,
        const FaultSpec& spec,
        const ShortCircuitOptions& options = ShortCircuitOptions{});

    /// Simulate simultaneous multiple faults (e.g., cross-country double 1LG on two lines/buses)
    /// using exact Multi-Port Phase-Domain (3M x 3M) Thevenin Compensation.
    [[nodiscard]] static FaultResult simulate_simultaneous_faults(
        const NetworkModel& net,
        const std::vector<FaultSpec>& specs,
        const ShortCircuitOptions& options = ShortCircuitOptions{});

    /// Execute a high-speed GPU / Multi-Core CPU batch sweep over arbitrary fault specs
    /// (bus faults, sliding line sweeps, fault impedance sweeps, and N-1 outages). With inverters in service, each fault runs
    /// through simulate_fault instead, on all processor cores.
    [[nodiscard]] static std::vector<FaultSweepSummaryItem> run_fault_sweep(
        const NetworkModel& net,
        const std::vector<FaultSpec>& sweep_specs,
        const ShortCircuitOptions& options = ShortCircuitOptions{},
        const compute::GpuComputeBackend* gpu_backend = nullptr);
};

} // namespace vail::shortcircuit
