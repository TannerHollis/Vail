#include "test_harness.hpp"

#include <vale/core/benchmarks.hpp>
#include <vale/io/model_io.hpp>
#include <vale/protection/coordination.hpp>
#include <vale/protection/stepped_event.hpp>

namespace vale::tests {

namespace {

using namespace vale::protection;
using shortcircuit::FaultSpec;
using shortcircuit::FaultType;

void curves() {
    OvercurrentElement oc;
    oc.pickup_sec_amps = 5.0;
    oc.time_dial = 3.0;
    oc.curve = TCCCurveType::US_U3_VeryInverse;
    VALE_CHECK_NEAR(*operate_time_sec(oc, 25.0), 3.0 * (3.88 / 24.0 + 0.0963), 1e-9);
    VALE_CHECK(!operate_time_sec(oc, 4.9));

    // The instantaneous setting takes over where it is faster, and works without a curve.
    oc.inst_enabled = true;
    oc.inst_pickup_sec_amps = 40.0;
    oc.inst_delay_sec = 0.02;
    VALE_CHECK(*operate_time_sec(oc, 39.9) > 0.1);
    VALE_CHECK_NEAR(*operate_time_sec(oc, 40.0), 0.02, 1e-12);
    OvercurrentElement only = oc;
    only.pickup_sec_amps = 0.0;
    VALE_CHECK(!operate_time_sec(only, 39.0));
    VALE_CHECK_NEAR(*operate_time_sec(only, 50.0), 0.02, 1e-12);
    only.inst_enabled = false;
    VALE_CHECK(!operate_time_sec(only, 1e4)); // nothing entered yet: never operates

    // Points are in primary amps, never go up in time, and agree with the times themselves.
    const auto points = curve_points(oc, 160.0, 20000.0);
    VALE_CHECK(points.size() > 100);
    VALE_CHECK_NEAR(points.front().amps, 800.0, 1.0);
    VALE_CHECK_NEAR(points.back().amps, 20000.0, 1e-6);
    bool before_step = false;
    for (std::size_t i = 1; i < points.size(); ++i) {
        VALE_CHECK(points[i].amps >= points[i - 1].amps);
        VALE_CHECK(points[i].seconds <= points[i - 1].seconds);
        VALE_CHECK_NEAR(points[i].seconds, *operate_time_sec(oc, points[i].amps / 160.0), 1e-6);
        before_step = before_step || (std::abs(points[i].amps - 6400.0) < 1e-3 && points[i].seconds > 0.1);
    }
    VALE_CHECK(before_step); // the step is drawn straight down
    VALE_CHECK(curve_points(oc, 160.0, 700.0).empty());
    VALE_CHECK(curve_points(oc, 0.0, 700.0).empty());

    // Finding the dial undoes the curve, for every curve that has one.
    for (int i = 0; i <= static_cast<int>(TCCCurveType::IEC_ShortTimeInverse); ++i) {
        OvercurrentElement e;
        e.curve = static_cast<TCCCurveType>(i);
        e.time_dial = 1.7;
        e.custom_c = 0.05;
        e.tabular_points = {{2.0, 4.0}, {8.0, 1.0}};
        const auto dial = dial_for_time(e, 4.0, *e.compute_curve_time_sec(4.0));
        if (e.curve == TCCCurveType::CustomTabular) VALE_CHECK(!dial);
        else VALE_CHECK_NEAR(*dial, 1.7, 1e-9);
    }
    VALE_CHECK(!dial_for_time(oc, 0.5, 1.0));

    // The shortest allowed time holds at both ends of a table too.
    OvercurrentElement table;
    table.curve = TCCCurveType::CustomTabular;
    table.tabular_points = {{2.0, 4.0}, {8.0, 0.1}};
    table.min_definite_time_sec = 0.5;
    VALE_CHECK_NEAR(*table.compute_curve_time_sec(20.0), 0.5, 1e-12);
}

/// The outline must be where the engine's own test changes its mind.
void zones() {
    const auto check = [](const DistanceZone& z) {
        const auto outline = zone_outline(z);
        VALE_CHECK(outline.size() >= 3);
        Complex middle{0.0, 0.0};
        for (const Complex p : outline) middle += p / static_cast<Real>(outline.size());
        for (std::size_t i = 0; i < outline.size(); ++i) {
            const Complex edge = 0.5 * (outline[i] + outline[(i + 1) % outline.size()]);
            VALE_CHECK(z.is_impedance_inside(middle + (edge - middle) * 0.995));
            VALE_CHECK(!z.is_impedance_inside(middle + (edge - middle) * 1.005));
        }
    };
    for (const auto shape : {DistanceZoneShape::Mho, DistanceZoneShape::Quadrilateral}) {
        for (const auto direction : {DirectionMode::Forward, DirectionMode::Reverse, DirectionMode::NonDirectional}) {
            for (const Real offset : {0.0, 2.0}) {
                DistanceZone z;
                z.shape = shape;
                z.direction = direction;
                z.reach_ohms = 10.0;
                z.reverse_offset_ohms = offset;
                z.quad_tilt_deg = -4.0;
                check(z);
            }
        }
    }
    DistanceZone none;
    none.reach_ohms = 0.0;
    VALE_CHECK(zone_outline(none).empty());
}

void pairs() {
    const NetworkModel net = benchmarks::create_aspen_benchmark_6bus();
    auto relays = benchmarks::create_aspen_benchmark_relays();
    const auto end = terminal_of(net, relays[1]);
    VALE_CHECK(end && end->bus == 3 && end->remote_bus == 2);

    const auto find = [](const std::vector<PairCheck>& all, int primary, int backup, Real percent, FaultType type) {
        for (const auto& c : all) {
            if (c.primary_id == primary && c.backup_id == backup && c.fault.line_location_pct == percent && c.fault.fault_type == type) return c;
        }
        throw std::runtime_error("pair not found");
    };

    // Each end of one line backs up the far end of the other: four pairs, three places, two types.
    const auto all = check_pairs(net, relays);
    VALE_CHECK(all.size() == 24);
    for (const auto& c : all) {
        // The same fault, solved by itself, must give the same times.
        const auto fault = shortcircuit::ShortCircuitSolver::simulate_fault(net, c.fault);
        const auto seen = ProtectionEngine::evaluate_relays(net, relays, fault);
        const auto& p = seen[static_cast<std::size_t>(c.primary_id - 1)];
        const auto& b = seen[static_cast<std::size_t>(c.backup_id - 1)];
        VALE_CHECK(p.will_trip == c.primary_sec.has_value() && b.will_trip == c.backup_sec.has_value());
        if (p.will_trip) VALE_CHECK_NEAR(*c.primary_sec, p.fastest_relay_time_sec, 1e-9);
        if (b.will_trip) VALE_CHECK_NEAR(*c.backup_sec, b.fastest_relay_time_sec, 1e-9);
        if (c.verdict == PairCheck::Verdict::Good) VALE_CHECK(*c.margin_sec() >= 0.3 - 1e-9);
        if (c.verdict == PairCheck::Verdict::Short) VALE_CHECK(*c.margin_sec() < 0.3);
    }
    for (std::size_t i = 1; i < all.size(); ++i) VALE_CHECK(all[i - 1].verdict <= all[i].verdict);
    // Near its far end a line is fed straight from there, and its twin carries current the same way, not back to its near end.
    VALE_CHECK(find(all, 1, 4, 90.0, FaultType::LLLG).verdict == PairCheck::Verdict::NotFeeding);
    // Near its own end the twin does bring current from the other side. Too little for this pickup, so it is a gap.
    auto deaf = relays;
    for (auto& z : deaf[3].distance_zones) z.enabled = false;
    for (auto& e : deaf[3].oc_elements) e.pickup_sec_amps = 100.0;
    VALE_CHECK(find(check_pairs(net, deaf), 1, 4, 10.0, FaultType::LLLG).verdict == PairCheck::Verdict::BackupSilent);

    // A relay on a transformer backs up the lines beyond it.
    RelayGroup t;
    t.id = 9;
    t.name = "GSU";
    t.branch_id = 1;
    t.is_transformer = true;
    t.at_from_terminal = false; // at bus 1, looking to bus 2
    t.transformers.ct_primary_amps = 8000.0;
    OvercurrentElement oc;
    oc.pickup_sec_amps = 1.0;
    t.oc_elements.push_back(oc);
    relays.push_back(t);
    const auto with_gsu = find(check_pairs(net, relays), 1, 9, 10.0, FaultType::LLLG);
    VALE_CHECK(with_gsu.backup_sec && *with_gsu.backup_sec > 0.0);

    // Without a CT ratio a relay sees nothing, rather than an infinite current.
    relays.back().transformers.ct_primary_amps = 0.0;
    VALE_CHECK(find(check_pairs(net, relays), 1, 9, 10.0, FaultType::LLLG).verdict == PairCheck::Verdict::BackupSilent);

    // A relay whose breaker the fault holds open sees nothing.
    const auto open = shortcircuit::ShortCircuitSolver::simulate_fault(net, FaultSpec::line_end_fault(1, true, FaultType::LLLG));
    const auto seen = ProtectionEngine::evaluate_relays(net, relays, open);
    VALE_CHECK(seen[0].will_trip);
    VALE_CHECK(!seen[1].will_trip && seen[1].element_ops.empty());
}

} // namespace

void run_coordination_tests() {
    curves();
    zones();
    pairs();
}

} // namespace vale::tests
