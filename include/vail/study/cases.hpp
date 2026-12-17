#pragma once

#include <vail/core/equipment_ref.hpp>
#include <vail/core/types.hpp>
#include <vail/powerflow/power_flow_solver.hpp>
#include <vail/protection/pairs.hpp>
#include <vail/shortcircuit/short_circuit_solver.hpp>

#include <array>
#include <optional>
#include <string>
#include <vector>

/// Conditions to study, saved with the model. None of this holds a copy of the model: see run.hpp for solving it, and
/// docs/STUDIES.md and docs/COORDINATION_STUDY.md for how it belongs together.
namespace vail::study {

/// One number that a case gives a piece of equipment, in place of the one in the model.
struct Setting {
    /// The numbers are stored in study files: add new ones at the end.
    enum class What { Mw, Mvar, VoltagePu, TapPrimary, TapSecondary, TapTertiary };
    Ref on;
    What what{What::Mw};
    Real value{0.0};
    bool operator==(const Setting&) const = default;
};

/// What every case and contingency can change about the network before solving.
struct Case {
    int id{0};
    std::string name;
    Real load_scale{1.0};
    Real generation_scale{1.0};    // real power of generators and inverters
    std::vector<Ref> outages;      // anything but buses
    std::vector<Ref> restored;     // put in service, although out of service in the model
    std::vector<Setting> settings; // not scaled
    Identity uid;
    bool operator==(const Case&) const = default;
};

/// How a power flow is solved.
struct FlowSetup {
    powerflow::PowerFlowMethod method{powerflow::PowerFlowMethod::NewtonRaphson};
    bool flat_start{false};
    int max_iterations{50};
    Real tolerance_pu{1e-6};
    bool q_limits{true};
    bool tap_changers{true};
    bool operator==(const FlowSetup&) const = default;
};

/// A fault: where it is and what kind.
struct FaultSetup {
    shortcircuit::FaultLocationKind where{shortcircuit::FaultLocationKind::Bus};
    int bus_id{0};      // for a fault on a bus
    int line_id{0};     // for a fault on a line
    Real percent{50.0}; // along the line from its first bus
    shortcircuit::FaultType type{shortcircuit::FaultType::LLLG};
    Real r_ohm{0.0};
    Real x_ohm{0.0};
    bool from_power_flow{false}; // loads and generation only matter then
    bool inverters{true};
    bool operator==(const FaultSetup&) const = default;

    /// The faulted bus or line.
    [[nodiscard]] Ref at() const {
        return where == shortcircuit::FaultLocationKind::Bus ? Ref{Kind::Bus, bus_id} : Ref{Kind::Line, line_id};
    }
};

/// Cases that stand on their own, outside any study.
struct PowerFlowCase : Case, FlowSetup {
    bool operator==(const PowerFlowCase&) const = default;
};
struct FaultCase : Case, FaultSetup {
    bool operator==(const FaultCase&) const = default;
};

// --- Studies ----------------------------------------------------------------

enum class StudyType { Coordination, PowerFlow };

/// A place with relays: one end of a line, or one side or neutral of a transformer. Every relay there belongs to it.
struct StudyTerminal {
    Ref branch{Kind::Line, 0};
    End end{End::First};
    auto operator<=>(const StudyTerminal&) const = default;
};

/// A power flow study is a set of contingencies to look at together. A coordination study is a set of terminals, and
/// shows the pairs of their relays.
struct CaseStudy : FlowSetup { // the setup is for power flow studies
    int id{0};
    std::string name;
    StudyType type{StudyType::Coordination};
    std::vector<StudyTerminal> terminals; // for coordination studies
    std::string notes;
    Identity uid;
    bool operator==(const CaseStudy&) const = default;
};

/// What a power flow comes down to. The buses and the branch are those with the extreme values.
struct FlowNumbers {
    bool converged{false};
    Real loss_mw{0.0};
    Real lowest_pu{0.0};
    int lowest_bus{0};
    Real highest_pu{0.0};
    int highest_bus{0};
    Real loading_pct{0.0};
    Ref loaded{Kind::Line, 0}; // no number if nothing has a rating
    bool operator==(const FlowNumbers&) const = default;
};

/// The base model with some changes, as part of a power flow study.
struct Contingency : Case {
    int study_id{0};
    std::string notes;
    std::optional<FlowNumbers> accepted;
    bool operator==(const Contingency&) const = default;
};

// --- Coordination pairs -----------------------------------------------------

/// A cell of the trip matrix that differs from what it would be by itself.
struct MatrixChange {
    std::string primary;
    std::string backup;
    bool on{true};
    bool operator==(const MatrixChange&) const = default;
};

/// An outage that cannot happen, or does not count for this pair.
struct RuledOut {
    std::vector<Ref> outages;
    std::string note;
    bool operator==(const RuledOut&) const = default;
};

/// Something for each type of fault that pairs are checked with: 3LG, LL, 2LG and 1LG. See kPairFaults.
template <class T>
using ByFault = std::array<T, 4>;

/// What the user decided about a pair of relays. Pairs without any decision are not stored: see study/pairs.hpp.
struct PairSettings {
    int id{0};
    int primary_id{0};
    int backup_id{0};
    protection::PairKind kind{protection::PairKind::Time};
    bool added{false}; // made by hand
    bool off{false};
    std::optional<Real> min_margin_sec; // or else the one for all pairs
    std::vector<MatrixChange> matrix;
    std::vector<RuledOut> ruled_out;
    std::string searched; // what the worst cases were found for; empty if never
    ByFault<bool> searched_types{true, true, true, true}; // the types of fault in that search
    int unsolved{0}; // outages that the search passed over, because their power flow has no solution
    std::string notes;
    bool operator==(const PairSettings&) const = default;
    [[nodiscard]] protection::PairKey key() const { return {primary_id, backup_id, kind}; }
};

/// Conditions and a fault for one check of a pair: the worst ones for a type of fault, or a case that the user added.
struct PairCase : Case, FaultSetup {
    int pair_id{0};
    protection::ElementPair check{protection::kWholeRelay};
    bool custom{false};
    bool fixed{false}; // a worst case that the user chose: a search leaves it alone
    std::string notes;
    std::optional<protection::PairResult> accepted;
    bool operator==(const PairCase&) const = default;
};

/// The outage with which an element covers the least of its own line, or reaches the farthest into another one.
struct CoverageCase {
    std::string element;
    bool high_set{false}; // the instantaneous part of an overcurrent element
    Ref line;
    std::vector<Ref> outages;
    bool operator==(const CoverageCase&) const = default;
};

/// What was found and decided about how far one relay sees. See study/coverage.hpp.
struct CoverageSettings {
    int relay_id{0};
    std::vector<RuledOut> ruled_out;
    std::string searched; // what the worst ones were found for; empty if never
    int unsolved{0};      // as for pairs
    std::vector<CoverageCase> worst;
    bool operator==(const CoverageSettings&) const = default;
};

/// For all pairs, and for how far relays see.
struct CoordinationSetup {
    Real min_margin_sec{0.3};
    int buses_out{1};    // how far from a pair the search takes equipment out
    bool two_out{false}; // also two at a time
    bool from_power_flow{false}; // solve the power flow with each outage, and start the faults from its voltages
    bool far_end_open{true}; // also with the line's far breaker already open
    Real ground_r_ohm{0.0};  // also with this much resistance in faults to ground
    bool check_load{true};   // whether elements stay clear of the maximum load, for lines that have one
    ByFault<bool> fault_types{true, true, true, true}; // those that are off are neither searched nor reported
    bool operator==(const CoordinationSetup&) const = default;
};

struct Cases {
    std::vector<PowerFlowCase> power_flow;
    std::vector<FaultCase> fault;
    std::vector<CaseStudy> studies;
    std::vector<Contingency> contingencies;
    CoordinationSetup coordination;
    std::vector<PairSettings> pairs;
    std::vector<PairCase> pair_cases;
    std::vector<CoverageSettings> coverage;
    bool operator==(const Cases&) const = default;
};

} // namespace vail::study
