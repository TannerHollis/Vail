#include "test_harness.hpp"

#include <vail/core/benchmarks.hpp>
#include <vail/edit/coupling.hpp>
#include <vail/shortcircuit/short_circuit_solver.hpp>

#include <algorithm>
#include <cmath>
#include <random>

namespace vail::tests {

namespace {

using shortcircuit::FaultSpec;
using shortcircuit::FaultType;

struct Section {
    Real from_1, to_1, from_2, to_2;
};

/// The sample with one coupled section and no line charging, which a section cannot be moved along exactly.
NetworkModel with_section(const Section& s, Complex zm) {
    NetworkModel net = benchmarks::create_aspen_benchmark_6bus();
    for (auto& l : net.lines_mut()) l.b1_pu = l.b2_pu = l.b0_pu = 0.0;
    auto& m = net.mutuals_mut().at(0);
    m.from_pct_1 = s.from_1; m.to_pct_1 = s.to_1;
    m.from_pct_2 = s.from_2; m.to_pct_2 = s.to_2;
    m.rm0_pu = zm.real(); m.xm0_pu = zm.imag();
    return net;
}

/// The same, with a real bus wherever the section starts and ends, so that whole lines are coupled.
/// Line 1 becomes 101, 102, 103, and line 2 becomes 201, 202, 203.
NetworkModel in_pieces(const NetworkModel& net, const Section& s) {
    NetworkModel out = net;
    out.mutuals_mut().clear();
    out.lines_mut().clear();
    const auto cut = [&out, &net](const TransmissionLine& l, Real from, Real to) {
        const Real at[] = {0.0, from, to, 100.0};
        int bus = l.bus_from;
        for (int i = 0; i < 3; ++i) {
            TransmissionLine piece = l;
            const Real share = (at[i + 1] - at[i]) / 100.0;
            piece.id = 100 * l.id + i + 1;
            for (Real* v : {&piece.r1_pu, &piece.x1_pu, &piece.r2_pu, &piece.x2_pu, &piece.r0_pu, &piece.x0_pu}) *v *= share;
            piece.bus_from = bus;
            if (i < 2) {
                Bus b = net.bus_by_id(l.bus_from);
                b.id = 1000 * l.id + i;
                b.type = BusType::PQ;
                out.add_bus(b);
                bus = b.id;
                piece.bus_to = bus;
            }
            out.add_line(piece);
        }
    };
    for (const auto& l : net.lines()) {
        if (l.id == 1) cut(l, s.from_1, s.to_1);
        else if (l.id == 2) cut(l, s.from_2, s.to_2);
        else out.add_line(l);
    }
    MutualCouplingPair m = net.mutuals().at(0);
    m.line1_id = 102; m.line2_id = 202;
    m.from_pct_1 = m.from_pct_2 = 0.0;
    m.to_pct_1 = m.to_pct_2 = 100.0;
    out.add_mutual_coupling(m);
    return out;
}

const shortcircuit::BranchFaultContribution& branch(const shortcircuit::FaultResult& r, int id) {
    const auto it = std::find_if(r.branch_contributions.begin(), r.branch_contributions.end(), [id](const auto& b) { return !b.is_transformer && b.branch_id == id; });
    VAIL_CHECK(it != r.branch_contributions.end());
    return *it;
}

void sections_count_where_they_are() {
    shortcircuit::ShortCircuitOptions options;
    std::mt19937 random(7);
    const auto pick = [&random](Real low, Real high) { return std::uniform_real_distribution<Real>(low, high)(random); };
    Real largest_effect = 0.0;
    for (int round = 0; round < 60; ++round) {
        Section s{pick(2, 60), 0, pick(2, 60), 0};
        s.to_1 = s.from_1 + pick(5, 37);
        s.to_2 = s.from_2 + pick(5, 37);
        const Real share = std::sqrt((s.to_1 - s.from_1) * (s.to_2 - s.from_2)) / 100.0;
        const Complex zm = (round % 2 ? -1.0 : 1.0) * share * Complex{0.018, 0.14}; // half of them run the opposite way
        const NetworkModel net = with_section(s, zm);
        const NetworkModel pieces = in_pieces(net, s);

        // Before, inside, and after the section, on either line.
        const int line = round % 3 == 0 ? 2 : 1;
        const Real from = line == 1 ? s.from_1 : s.from_2, to = line == 1 ? s.to_1 : s.to_2;
        for (const Real at : {0.5 * from, from + pick(0.1, 0.9) * (to - from), 0.5 * (to + 100.0)}) {
            const int piece = at < from ? 1 : at < to ? 2 : 3;
            const Real start = piece == 1 ? 0.0 : piece == 2 ? from : to, end = piece == 1 ? from : piece == 2 ? to : 100.0;
            const auto type = round % 4 == 1 ? FaultType::LLG_BC : FaultType::LG_A;
            const auto got = shortcircuit::ShortCircuitSolver::simulate_fault(net, FaultSpec::sliding_fault(line, at, type), options);
            const auto want = shortcircuit::ShortCircuitSolver::simulate_fault(pieces, FaultSpec::sliding_fault(100 * line + piece, 100.0 * (at - start) / (end - start), type), options);
            VAIL_CHECK(got.success && want.success);
            const auto same = [](Complex a, Complex b) { VAIL_CHECK_NEAR(std::abs(a - b), 0.0, 1e-6 * (1.0 + std::abs(b))); };
            same(got.i_fault_012_pu.v0, want.i_fault_012_pu.v0);
            // What the relays at both ends of the other line get. Nothing of it is cut by the fault.
            const int other = 3 - line;
            same(branch(got, other).i_from_012_pu.v0, branch(want, 100 * other + 1).i_from_012_pu.v0);
            same(branch(got, other).i_to_012_pu.v0, branch(want, 100 * other + 3).i_to_012_pu.v0);

            NetworkModel spread = net; // as if evenly along the whole line
            spread.mutuals_mut()[0].from_pct_1 = spread.mutuals_mut()[0].from_pct_2 = 0.0;
            spread.mutuals_mut()[0].to_pct_1 = spread.mutuals_mut()[0].to_pct_2 = 100.0;
            const auto even = shortcircuit::ShortCircuitSolver::simulate_fault(spread, FaultSpec::sliding_fault(line, at, type), options);
            largest_effect = std::max(largest_effect, std::abs(even.i_fault_012_pu.v0 / want.i_fault_012_pu.v0 - 1.0));
        }
        // The batch of many faults takes another path to the same results.
        const auto sweep = shortcircuit::ShortCircuitSolver::run_fault_sweep(net, {FaultSpec::sliding_fault(1, 33.0, FaultType::LG_A)}, options);
        const auto alone = shortcircuit::ShortCircuitSolver::simulate_fault(net, FaultSpec::sliding_fault(1, 33.0, FaultType::LG_A), options);
        VAIL_CHECK_NEAR(std::abs(sweep.at(0).i_fault_012_pu.v0 - alone.i_fault_012_pu.v0), 0.0, 1e-9);
    }
    VAIL_CHECK(largest_effect > 0.003); // or the comparison above would prove nothing
}

/// Line 1 runs next to line 2 at its start and next to line 4 at its end.
void one_line_next_to_two_others() {
    NetworkModel net = with_section({0.0, 40.0, 0.0, 40.0}, 0.4 * Complex{0.018, 0.14});
    const auto tie = std::find_if(net.lines().begin(), net.lines().end(), [](const auto& l) { return l.id == 4; });
    VAIL_CHECK(tie != net.lines().end());
    MutualCouplingPair second;
    second.line1_id = 1; second.line2_id = 4;
    second.from_pct_1 = second.from_pct_2 = 60.0;
    second.xm0_pu = 0.4 * 0.5 * std::sqrt(std::abs(tie->z0_pu()) * 0.24);
    net.add_mutual_coupling(second);
    VAIL_CHECK(!edit::coupling_problem(net, net.mutuals()[0]) && !edit::coupling_problem(net, net.mutuals()[1]));
    VAIL_CHECK(!edit::couplings_overlap(net.mutuals()[0], net.mutuals()[1]));

    // The same with real buses at 40% and 60% of all three.
    NetworkModel pieces = net;
    pieces.lines_mut().clear();
    for (const auto& l : net.lines()) {
        if (l.id == 3) {
            pieces.add_line(l);
            continue;
        }
        const Real shares[] = {0.4, 0.2, 0.4};
        int bus = l.bus_from;
        for (int i = 0; i < 3; ++i) {
            TransmissionLine piece = l;
            piece.id = 100 * l.id + i + 1;
            for (Real* v : {&piece.r1_pu, &piece.x1_pu, &piece.r2_pu, &piece.x2_pu, &piece.r0_pu, &piece.x0_pu}) *v *= shares[i];
            piece.bus_from = bus;
            if (i < 2) {
                Bus b = net.bus_by_id(l.bus_from);
                b.id = 1000 * l.id + i;
                b.type = BusType::PQ;
                pieces.add_bus(b);
                piece.bus_to = bus = b.id;
            }
            pieces.add_line(piece);
        }
    }
    for (auto& m : pieces.mutuals_mut()) {
        const int part = m.line2_id == 2 ? 1 : 3;
        m.line1_id = 100 + part;
        m.line2_id = 100 * m.line2_id + part;
        m.from_pct_1 = m.from_pct_2 = 0.0;
        m.to_pct_1 = m.to_pct_2 = 100.0;
    }
    for (const auto& [at, piece, within] : {std::tuple{20.0, 101, 50.0}, std::tuple{50.0, 102, 50.0}, std::tuple{90.0, 103, 75.0}}) {
        const auto got = shortcircuit::ShortCircuitSolver::simulate_fault(net, FaultSpec::sliding_fault(1, at, FaultType::LG_A), {});
        const auto want = shortcircuit::ShortCircuitSolver::simulate_fault(pieces, FaultSpec::sliding_fault(piece, within, FaultType::LG_A), {});
        VAIL_CHECK(got.success && want.success);
        VAIL_CHECK_NEAR(std::abs(got.i_fault_012_pu.v0 - want.i_fault_012_pu.v0), 0.0, 1e-6);
        for (const int other : {2, 4}) VAIL_CHECK_NEAR(std::abs(branch(got, other).i_from_012_pu.v0 - branch(want, 100 * other + 1).i_from_012_pu.v0), 0.0, 1e-6);
    }
}

void rules() {
    NetworkModel net = benchmarks::create_aspen_benchmark_6bus();
    auto& m = net.mutuals_mut().at(0);
    const auto reset = [&m, first = m] { m = first; };
    VAIL_CHECK(!edit::coupling_problem(net, m) && !edit::runs_opposite(m));
    VAIL_CHECK_NEAR(*edit::coupling_strength(net, m), std::abs(Complex{0.018, 0.14}) / std::abs(Complex{0.036, 0.24}), 1e-12);
    VAIL_CHECK_NEAR(edit::coupling_base_ohms(net, net.lines()[0], net.lines()[1]), 190.44, 1e-9);
    m.to_pct_1 = m.to_pct_2 = 50.0; // all of it in half of the line is more than there can be
    VAIL_CHECK(edit::coupling_problem(net, m)->find("not possible") != std::string::npos);
    reset();
    m.from_pct_2 = 100.0;
    VAIL_CHECK(edit::coupling_problem(net, m)->find("end after") != std::string::npos);
    reset();
    m.rm0_pu = m.xm0_pu = 0.0;
    VAIL_CHECK(edit::coupling_problem(net, m)->find("no mutual impedance") != std::string::npos);
    const auto issues = edit::check(net);
    VAIL_CHECK(std::any_of(issues.begin(), issues.end(), [](const auto& i) { return !i.blocks_solution && i.text.find("no mutual impedance") != std::string::npos && i.refs.size() == 2; }));
    reset();

    // The same pair the other way around still overlaps. One after the other does not.
    MutualCouplingPair a = m, b = m;
    a.to_pct_1 = a.to_pct_2 = 40.0;
    b.from_pct_1 = b.from_pct_2 = 40.0;
    std::swap(b.line1_id, b.line2_id);
    VAIL_CHECK(!edit::couplings_overlap(a, b));
    b.from_pct_1 = 30.0; // of line 2 now
    VAIL_CHECK(edit::couplings_overlap(a, b));

    // Parallel lines come first, then those that share a bus.
    net.mutuals_mut().clear();
    VAIL_CHECK(edit::neighbor_lines(net, 1).front() == 2 && edit::neighbor_lines(net, 1).size() == net.lines().size() - 1);
}

void compensation_of_a_zone() {
    // With the factor of the lines, a zone measures the line up to a fault at the next bus, from either end and however the
    // lines were drawn.
    for (const bool turned : {false, true}) {
        auto net = benchmarks::create_aspen_benchmark_6bus();
        for (auto& l : net.lines_mut()) l.b1_pu = l.b2_pu = l.b0_pu = 0.0;
        if (turned) {
            auto& l = net.lines_mut()[1];
            std::swap(l.bus_from, l.bus_to);
            net.mutuals_mut()[0].rm0_pu *= -1.0;
            net.mutuals_mut()[0].xm0_pu *= -1.0;
            VAIL_CHECK(edit::runs_opposite(net.mutuals()[0]) && edit::likely_opposite(net.lines()[0], net.lines()[1]));
        }
        for (const End end : {End::First, End::Second}) {
            const auto k0m = edit::line_k0m(net, {{Kind::Line, 1}, end}, 2);
            const auto& l = net.lines()[0];
            VAIL_CHECK(k0m && std::abs(*k0m - Complex{0.018, 0.14} / (3.0 * l.z1_pu())) < 1e-12);
            const int here = end == End::First ? l.bus_from : l.bus_to, there = end == End::First ? l.bus_to : l.bus_from;
            const auto r = shortcircuit::ShortCircuitSolver::simulate_fault(net, FaultSpec::bus_fault(there, FaultType::LG_A), {});
            const auto leaving = [&](int id) {
                const auto& b = branch(r, id);
                return b.bus_from == here ? b.i_from_012_pu : b.i_to_012_pu;
            };
            const auto i = leaving(1);
            const Complex k0 = (l.z0_pu() - l.z1_pu()) / (3.0 * l.z1_pu());
            const auto& buses = r.bus_states;
            const auto at = std::find_if(buses.begin(), buses.end(), [here](const auto& b) { return b.bus_id == here; });
            VAIL_CHECK(at != buses.end());
            const Complex z = at->v_012_pu.to_abc().a / (i.to_abc().a + 3.0 * k0 * i.v0 + 3.0 * *k0m * leaving(2).v0);
            VAIL_CHECK_NEAR(std::abs(z - l.z1_pu()), 0.0, 1e-6);
        }
    }
    const auto net = benchmarks::create_aspen_benchmark_6bus();
    VAIL_CHECK(!edit::line_k0m(net, {{Kind::Line, 1}, End::First}, 3)); // not coupled
}

} // namespace

void run_coupling_tests() {
    sections_count_where_they_are();
    one_line_next_to_two_others();
    rules();
    compensation_of_a_zone();
}

} // namespace vail::tests
