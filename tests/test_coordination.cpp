#include "test_harness.hpp"

#include <vail/protection/pairs.hpp>

#include <vail/core/benchmarks.hpp>
#include <vail/edit/relay_edit.hpp>
#include <vail/io/model_io.hpp>
#include <vail/protection/damage.hpp>
#include <vail/protection/stepped_event.hpp>

#include <algorithm>

namespace vail::tests {

namespace {

using namespace vail::protection;
using shortcircuit::FaultSpec;
using shortcircuit::FaultType;

void curves() {
    OvercurrentElement oc;
    oc.pickup_sec_amps = 5.0;
    oc.time_dial = 3.0;
    oc.curve = TCCCurveType::US_U3_VeryInverse;
    VAIL_CHECK_NEAR(*operate_time_sec(oc, 25.0), 3.0 * (3.88 / 24.0 + 0.0963), 1e-9);
    VAIL_CHECK(!operate_time_sec(oc, 4.9));

    // The instantaneous setting takes over where it is faster, and works without a curve.
    oc.inst_enabled = true;
    oc.inst_pickup_sec_amps = 40.0;
    oc.inst_delay_sec = 0.02;
    VAIL_CHECK(*operate_time_sec(oc, 39.9) > 0.1);
    VAIL_CHECK_NEAR(*operate_time_sec(oc, 40.0), 0.02, 1e-12);
    OvercurrentElement only = oc;
    only.pickup_sec_amps = 0.0;
    VAIL_CHECK(!operate_time_sec(only, 39.0));
    VAIL_CHECK_NEAR(*operate_time_sec(only, 50.0), 0.02, 1e-12);
    only.inst_enabled = false;
    VAIL_CHECK(!operate_time_sec(only, 1e4)); // nothing entered yet: never operates

    // Points are in primary amps, never go up in time, and agree with the times themselves.
    const auto points = curve_points(oc, 160.0, 20000.0);
    VAIL_CHECK(points.size() > 100);
    VAIL_CHECK_NEAR(points.front().amps, 800.0, 1.0);
    VAIL_CHECK_NEAR(points.back().amps, 20000.0, 1e-6);
    bool before_step = false;
    for (std::size_t i = 1; i < points.size(); ++i) {
        VAIL_CHECK(points[i].amps >= points[i - 1].amps);
        VAIL_CHECK(points[i].seconds <= points[i - 1].seconds);
        VAIL_CHECK_NEAR(points[i].seconds, *operate_time_sec(oc, points[i].amps / 160.0), 1e-6);
        before_step = before_step || (std::abs(points[i].amps - 6400.0) < 1e-3 && points[i].seconds > 0.1);
    }
    VAIL_CHECK(before_step); // the step is drawn straight down
    VAIL_CHECK(curve_points(oc, 160.0, 700.0).empty());
    VAIL_CHECK(curve_points(oc, 0.0, 700.0).empty());

    // Finding the dial undoes the curve, for every curve that has one.
    for (int i = 0; i <= static_cast<int>(TCCCurveType::IEC_ShortTimeInverse); ++i) {
        OvercurrentElement e;
        e.curve = static_cast<TCCCurveType>(i);
        e.time_dial = 1.7;
        e.custom_c = 0.05;
        e.tabular_points = {{2.0, 4.0}, {8.0, 1.0}};
        const auto dial = dial_for_time(e, 4.0, *e.compute_curve_time_sec(4.0));
        if (e.curve == TCCCurveType::CustomTabular) VAIL_CHECK(!dial);
        else VAIL_CHECK_NEAR(*dial, 1.7, 1e-9);
    }
    VAIL_CHECK(!dial_for_time(oc, 0.5, 1.0));

    // The shortest allowed time holds at both ends of a table too.
    OvercurrentElement table;
    table.curve = TCCCurveType::CustomTabular;
    table.tabular_points = {{2.0, 4.0}, {8.0, 0.1}};
    table.min_definite_time_sec = 0.5;
    VAIL_CHECK_NEAR(*table.compute_curve_time_sec(20.0), 0.5, 1e-12);
}

/// With load blocked too, the outline holds every impedance that the engine trips for and no other.
void blocking_load() {
    const auto in_outline = [](const std::vector<Complex>& o, Complex z) {
        bool in = false;
        for (std::size_t i = 0, k = o.size() - 1; i < o.size(); k = i++) {
            if ((o[i].imag() > z.imag()) != (o[k].imag() > z.imag()) &&
                z.real() < (o[k].real() - o[i].real()) * (z.imag() - o[i].imag()) / (o[k].imag() - o[i].imag()) + o[i].real()) in = !in;
        }
        return in;
    };
    const auto far_from_edge = [](const std::vector<Complex>& o, Complex z) {
        for (std::size_t i = 0, k = o.size() - 1; i < o.size(); k = i++) {
            const Complex d = o[i] - o[k];
            const Real t = std::norm(d) > 0.0 ? std::clamp(((z - o[k]) * std::conj(d)).real() / std::norm(d), 0.0, 1.0) : 0.0;
            if (std::abs(z - o[k] - d * t) < 0.03) return false;
        }
        return true;
    };
    for (const auto shape : {DistanceZoneShape::Mho, DistanceZoneShape::Quadrilateral}) {
        for (const auto direction : {DirectionMode::Forward, DirectionMode::Reverse, DirectionMode::NonDirectional}) {
            for (const Real offset : {0.0, 2.0}) {
                for (int way = 0; way < 4; ++way) {
                    DistanceZone z;
                    z.shape = shape;
                    z.direction = direction;
                    z.reach_ohms = 10.0;
                    z.reverse_offset_ohms = offset;
                    z.line_angle_deg = 65.0;
                    z.load_encroachment_enabled = true;
                    z.load_blocking = way < 2 ? LoadBlocking::Blinders : LoadBlocking::Area;
                    z.blinder_right_ohms = 2.0;
                    z.blinder_left_ohms = way == 0 ? 1.5 : 0.0; // one side open
                    z.blinder_angle_deg = way == 0 ? 0.0 : 80.0;
                    z.min_load_impedance_ohms = way == 2 ? 3.0 : 4.5;
                    z.max_load_angle_deg = way == 2 ? 50.0 : 35.0;
                    const auto outline = zone_outline(z);
                    VAIL_CHECK(outline.size() >= 3);
                    VAIL_CHECK(load_limits(z).size() == (way == 1 ? 1u : 2u));
                    for (const auto& line : load_limits(z)) { // blocked on one side only
                        for (std::size_t i = 0; i + 1 < line.size(); ++i) {
                            const Complex on = line[i] + 0.4 * (line[i + 1] - line[i]);
                            const Complex aside = Complex{0.0, 0.02} * (line[i + 1] - line[i]) / std::abs(line[i + 1] - line[i]);
                            DistanceZone wide = z; // so that only the blocking matters
                            wide.shape = DistanceZoneShape::Quadrilateral;
                            wide.direction = DirectionMode::NonDirectional;
                            wide.reach_ohms = wide.quad_r_right_ohms = wide.quad_r_left_ohms = 1e4;
                            VAIL_CHECK(wide.is_impedance_inside(on + aside) != wide.is_impedance_inside(on - aside));
                        }
                    }
                    DistanceZone open = z;
                    open.load_encroachment_enabled = false;
                    VAIL_CHECK(whole_zone_outline(z) == zone_outline(open) && load_limits(open).empty());
                    for (Real r = -16.0; r < 16.0; r += 0.317) {
                        for (Real x = -11.0; x < 11.0; x += 0.293) {
                            if (far_from_edge(outline, {r, x})) VAIL_CHECK(in_outline(outline, {r, x}) == z.is_impedance_inside({r, x}));
                        }
                    }
                }
            }
        }
    }

    // Blinders along the reach leave the line itself alone, whatever their width.
    DistanceZone z;
    z.reach_ohms = 10.0;
    z.load_encroachment_enabled = true;
    z.load_blocking = LoadBlocking::Blinders;
    z.blinder_right_ohms = z.blinder_left_ohms = 0.5;
    VAIL_CHECK(z.is_impedance_inside(phasor_deg(9.0, z.line_angle_deg)));
    VAIL_CHECK(!z.is_impedance_inside(phasor_deg(3.0, 45.0)));
    z.blinder_right_ohms = 0.0;
    VAIL_CHECK(z.is_impedance_inside(phasor_deg(3.0, 45.0)));

    // One zone's settings for all, each in its own ohms.
    RelayGroup rg;
    z.id = "A";
    z.in_primary_ohms = true;
    z.transformers = {1200.0, 5.0, 138.0, 115.0};
    rg.distance_zones = {z, z};
    rg.distance_zones[1].id = "B";
    rg.distance_zones[1].load_encroachment_enabled = false;
    VAIL_CHECK(edit::convert_zone_ohms(rg.distance_zones[1], false));
    const Real reach = rg.distance_zones[1].reach_ohms;
    rg.distance_zones[0].blinder_right_ohms = 6.0;
    VAIL_CHECK(edit::share_load_blocking(rg, "A"));
    const DistanceZone other = rg.distance_zones[1];
    VAIL_CHECK(other.load_encroachment_enabled && other.load_blocking == LoadBlocking::Blinders && !other.in_primary_ohms && other.reach_ohms == reach);
    VAIL_CHECK_NEAR(other.blinder_right_ohms, 6.0 * other.transformers.z_ohms_pri_to_sec_factor(), 1e-9);
    VAIL_CHECK(!edit::share_load_blocking(rg, "C"));
}

/// The outline must be where the engine's own test changes its mind.
void zones() {
    const auto check = [](const DistanceZone& z) {
        const auto outline = zone_outline(z);
        VAIL_CHECK(outline.size() >= 3);
        Complex middle{0.0, 0.0};
        for (const Complex p : outline) middle += p / static_cast<Real>(outline.size());
        for (std::size_t i = 0; i < outline.size(); ++i) {
            const Complex edge = 0.5 * (outline[i] + outline[(i + 1) % outline.size()]);
            VAIL_CHECK(z.is_impedance_inside(middle + (edge - middle) * 0.995));
            VAIL_CHECK(!z.is_impedance_inside(middle + (edge - middle) * 1.005));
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
    VAIL_CHECK(zone_outline(none).empty());
}

void pairs() {
    const NetworkModel net = benchmarks::create_aspen_benchmark_6bus();
    auto relays = benchmarks::create_aspen_benchmark_relays();
    const auto end = terminal_of(net, relays[1]);
    VAIL_CHECK(end && end->bus == 3 && end->remote_bus == 2);

    // A solid fault at the relay's own bus leaves it no voltage. It still knows which way the current flows.
    const auto at_bus = shortcircuit::ShortCircuitSolver::simulate_fault(net, FaultSpec::bus_fault(end->bus, FaultType::LLLG));
    auto both = relays[1];
    both.oc_elements.resize(1);
    both.oc_elements[0].quantity = OCQuantity::PhaseMaxABC;
    both.oc_elements[0].polarization = PolarizationMethod::Quadrature90Deg;
    both.oc_elements[0].pickup_sec_amps = 0.1;
    both.oc_elements.push_back(both.oc_elements[0]);
    both.oc_elements[0].direction = DirectionMode::Forward;
    both.oc_elements[1].direction = DirectionMode::Reverse;
    const auto behind = ProtectionEngine::evaluate_relays(net, {both}, at_bus).front();
    VAIL_CHECK(!behind.element_ops[0].picked_up && behind.element_ops[1].picked_up);

    // A relay whose breaker the fault holds open sees nothing.
    const auto open = shortcircuit::ShortCircuitSolver::simulate_fault(net, FaultSpec::line_end_fault(1, true, FaultType::LLLG));
    const auto seen = ProtectionEngine::evaluate_relays(net, relays, open);
    VAIL_CHECK(seen[0].will_trip);
    VAIL_CHECK(!seen[1].will_trip && seen[1].element_ops.empty());
}

/// Changes to relays, as the window and scripts make them.
void editing() {
    const NetworkModel net = benchmarks::create_aspen_benchmark_6bus();
    auto relays = benchmarks::create_aspen_benchmark_relays();
    VAIL_CHECK(!edit::blank_relay(net, {Kind::Line, 99}, End::First));
    {
        auto more = relays;
        VAIL_CHECK(edit::add_relay(net, more, {Kind::Line, 4}, End::Second) == 5 && more.back().name == "RG5_" + net.bus_by_id(net.lines()[3].bus_to).name);
        VAIL_CHECK(edit::add_relay(net, more, {Kind::Line, 99}, End::First) == 0 && more.size() == relays.size() + 1);

        // A relay group is also a breaker, of a line or a transformer. A neutral has none.
        NetworkModel n = net;
        for (const Ref branch : {Ref{Kind::Line, 1}, Ref{Kind::Transformer2W, 1}}) {
            edit::set_breaker(n, branch, End::Second, false);
            VAIL_CHECK(edit::breaker_closed(n, branch, End::First) == true && edit::breaker_closed(n, branch, End::Second) == false);
        }
        Transformer3W x;
        x.bus_primary = 4;
        x.bus_secondary = 3;
        x.bus_tertiary = 1;
        const Ref three{Kind::Transformer3W, n.add_transformer_3w(x)};
        edit::set_breaker(n, three, End::Third, false);
        VAIL_CHECK(!n.transformers_3w()[0].breaker_tertiary_closed && n.transformers_3w()[0].breaker_primary_closed);
        VAIL_CHECK(!edit::breaker_closed(n, {Kind::Transformer2W, 1}, End::SecondNeutral) && !edit::breaker_closed(n, {Kind::Line, 99}, End::First));
    }
    auto added = edit::blank_relay(net, {Kind::Line, 4}, End::Second);
    VAIL_CHECK(added.has_value());
    const auto ratios = edit::blank_overcurrent(net, *added).transformers;
    VAIL_CHECK(ratios.ct_primary_amps == 0.0 && ratios.vt_primary_kv_ll == 138.0);

    // A new zone takes its angle and compensation from the line, and has no reach yet.
    const auto& line = net.lines()[0];
    const Complex z1{line.r1_pu, line.x1_pu}, z0{line.r0_pu, line.x0_pu};
    const auto zone = edit::blank_zone(net, relays[0]);
    VAIL_CHECK(zone.reach_ohms == 0.0);
    VAIL_CHECK_NEAR(zone.line_angle_deg, angle_deg(z1), 1e-9);
    VAIL_CHECK_NEAR(std::abs(zone.k0_factor - (z0 - z1) / (3.0 * z1)), 0.0, 1e-12);
    VAIL_CHECK(edit::free_element_name(relays[0], "Z1P") == "Z1P_2" && edit::free_element_name(relays[0], "51P") == "51P");

    // Other units, same zone.
    auto converted = relays[0].distance_zones[0];
    VAIL_CHECK(edit::convert_zone_ohms(converted, !converted.in_primary_ohms));
    VAIL_CHECK(std::abs(converted.reach_ohms - relays[0].distance_zones[0].reach_ohms) > 0.1);
    VAIL_CHECK(edit::convert_zone_ohms(converted, !converted.in_primary_ohms));
    VAIL_CHECK_NEAR(converted.reach_ohms, relays[0].distance_zones[0].reach_ohms, 1e-9);
    converted.transformers = ratios;
    VAIL_CHECK(!edit::convert_zone_ohms(converted, !converted.in_primary_ohms));

    for (const auto& rg : relays) VAIL_CHECK(!edit::relay_problem(net, relays, rg));
    const auto refused = [&](auto change) {
        auto rg = relays[0];
        change(rg);
        return edit::relay_problem(net, relays, rg).has_value();
    };
    VAIL_CHECK(refused([](RelayGroup& r) { r.branch.id = 99; }));
    VAIL_CHECK(refused([](RelayGroup& r) { r.oc_elements[0].id = "Z1P"; }));
    VAIL_CHECK(refused([](RelayGroup& r) { r.oc_elements[0].id.clear(); }));
    VAIL_CHECK(refused([](RelayGroup& r) { r.pilot_scheme.remote_relay_group_id = r.id; }));
    VAIL_CHECK(refused([](RelayGroup& r) { r.pilot_scheme.remote_relay_group_id = 77; }));
    VAIL_CHECK(refused([](RelayGroup& r) { r.distance_zones[0].transformers.ct_secondary_amps = 0.0; }));
    VAIL_CHECK(refused([](RelayGroup& r) { r.oc_elements[0].tabular_points = {{3.0, 1.0}, {2.0, 2.0}}; }));

    // A differential element without a pickup is not entered yet, so it does not trip for everything.
    auto d = edit::blank_differential(net, relays[0]);
    d.id = "87L";
    d.transformers = {800.0, 5.0, 138.0, 115.0};
    d.remote_relay_group_id = 2;
    relays[0].diff_elements = {d};
    const auto fault = shortcircuit::ShortCircuitSolver::simulate_fault(net, FaultSpec::sliding_fault(1, 50.0, FaultType::LLLG));
    const auto differential = [&] {
        const auto seen = ProtectionEngine::evaluate_relays(net, relays, fault);
        for (const auto& op : seen[0].element_ops) {
            if (op.element_id == "87L") return op.silent_because.empty();
        }
        return false;
    };
    VAIL_CHECK(!differential());
    relays[0].diff_elements[0].pickup_diff_sec_amps = 1.0;
    VAIL_CHECK(differential());

    // Every element measures through its own CT. Half the ratio is twice the current at its terminals.
    const auto seen_with = [&](auto change) {
        auto changed = relays;
        change(changed);
        return ProtectionEngine::evaluate_relays(net, changed, fault);
    };
    const auto op_of = [](const std::vector<RelayGroupEvaluation>& all, std::size_t relay, const std::string& id) {
        for (const auto& op : all[relay].element_ops) {
            if (op.element_id == id) return std::optional(op);
        }
        return std::optional<ElementOperation>();
    };
    const auto same = seen_with([](auto&) {});
    const auto other = seen_with([](auto& r) { r[0].oc_elements[0].transformers.ct_primary_amps = 400.0; });
    VAIL_CHECK_NEAR(op_of(other, 0, "67P")->operating_quantity, 2.0 * op_of(same, 0, "67P")->operating_quantity, 1e-9);
    VAIL_CHECK_NEAR(op_of(other, 0, "Z1P")->operating_quantity, op_of(same, 0, "Z1P")->operating_quantity, 1e-12);
    VAIL_CHECK_NEAR(std::abs(other[0].i_abc_amps.a), std::abs(same[0].i_abc_amps.a), 1e-9);
    const auto none = seen_with([](auto& r) { r[0].oc_elements[0].transformers.ct_primary_amps = 0.0; });
    VAIL_CHECK(!op_of(none, 0, "67P") && op_of(none, 0, "Z1P")->picked_up); // the others go on

    // A differential element sees the other end through the CT of its partner there.
    auto partner = relays[0].diff_elements[0];
    partner.remote_relay_group_id = 1;
    partner.transformers.ct_primary_amps = 1200.0;
    const auto paired = seen_with([&](auto& r) { r[1].diff_elements = {partner}; });
    const auto& a = paired[0].i_abc_amps;
    const auto& b = paired[1].i_abc_amps;
    VAIL_CHECK_NEAR(op_of(paired, 0, "87L")->operating_quantity,
                    std::max({std::abs(a.a / 160.0 + b.a / 240.0), std::abs(a.b / 160.0 + b.b / 240.0), std::abs(a.c / 160.0 + b.c / 240.0)}), 1e-9);
    partner.transformers.ct_primary_amps = 0.0;
    const auto blind = op_of(seen_with([&](auto& r) { r[1].diff_elements = {partner}; }), 0, "87L");
    VAIL_CHECK(blind && !blind->picked_up && blind->silent_because == relays[1].name + " has no CT ratio");

    // A pair is judged with only the relays it needs. A signal from any other relay they listen to must still arrive.
    const auto some = with_remotes(relays, {1, 3});
    VAIL_CHECK(some.size() > 2 && some[0].id == 1 && some[1].id == 3);
    const auto whole = ProtectionEngine::evaluate_relays(net, relays, fault), part = ProtectionEngine::evaluate_relays(net, some, fault);
    VAIL_CHECK(whole[0].fastest_element_id == part[0].fastest_element_id && whole[2].fastest_element_id == part[1].fastest_element_id);

    edit::remove_relay(relays, 2);
    VAIL_CHECK(relays.size() == 3 && relays[0].pilot_scheme.remote_relay_group_id == -1 && relays[0].diff_elements[0].remote_relay_group_id == -1);
}

/// Elements that work only while another picks up, and those that do not trip.
void enabling() {
    const NetworkModel net = benchmarks::create_aspen_benchmark_6bus();
    const auto relays = benchmarks::create_aspen_benchmark_relays();
    const auto fault = shortcircuit::ShortCircuitSolver::simulate_fault(net, FaultSpec::sliding_fault(1, 50.0, FaultType::LLLG));
    const auto op = [&](const RelayGroup& rg, const std::string& id) {
        const auto seen = ProtectionEngine::evaluate_relays(net, {rg}, fault);
        for (const auto& o : seen[0].element_ops) {
            if (o.element_id == id) return o;
        }
        throw std::runtime_error("no " + id);
    };
    const auto element = [](auto& all, const std::string& id) -> auto& { return *std::find_if(all.begin(), all.end(), [&id](const auto& e) { return e.id == id; }); };

    auto rg = relays[0];
    rg.pilot_scheme = {};
    const auto plain = op(rg, "Z2P");
    VAIL_CHECK(plain.picked_up && plain.relay_operate_time_sec);
    auto detector = rg.oc_elements[0];
    detector.id = "50P";
    detector.direction = DirectionMode::NonDirectional;
    detector.trips = false;
    detector.inst_enabled = false;
    rg.oc_elements.push_back(detector);
    element(rg.distance_zones, "Z2P").enabled_by = "50P";
    auto& level = element(rg.oc_elements, "50P").pickup_sec_amps;

    // It picks up without a time, and the zone is as fast as before.
    const Real measured = op(rg, "50P").operating_quantity;
    level = measured * 0.99;
    VAIL_CHECK(op(rg, "50P").picked_up && !op(rg, "50P").relay_operate_time_sec);
    VAIL_CHECK(op(rg, "Z2P").relay_operate_time_sec == plain.relay_operate_time_sec && op(rg, "Z2P").held_by.empty());
    level = measured * 1.01;
    VAIL_CHECK(!op(rg, "50P").picked_up && !op(rg, "Z2P").picked_up && !op(rg, "Z2P").relay_operate_time_sec && op(rg, "Z2P").held_by == "50P");
    VAIL_CHECK(op(rg, "Z1P").picked_up); // it has no condition

    // The time of what enables does not count, and it has to be in use.
    level = measured * 0.5;
    element(rg.oc_elements, "50P").trips = true;
    element(rg.oc_elements, "50P").curve = TCCCurveType::DefiniteTime;
    element(rg.oc_elements, "50P").time_dial = 9.0;
    VAIL_CHECK(op(rg, "Z2P").relay_operate_time_sec == plain.relay_operate_time_sec);
    element(rg.oc_elements, "50P").enabled = false;
    VAIL_CHECK(op(rg, "Z2P").held_by == "50P");
    element(rg.oc_elements, "50P").enabled = true;

    // An overcurrent behind a zone, which waits for another overcurrent. The whole row has to see the fault.
    element(rg.oc_elements, "67P").enabled_by = "Z2P";
    VAIL_CHECK(!edit::relay_problem(net, {rg}, rg) && op(rg, "67P").picked_up);
    level = measured * 1.01;
    VAIL_CHECK(op(rg, "67P").held_by == "Z2P");
    VAIL_CHECK((edit::possible_enablers(rg, "50P") == std::vector<std::string>{"67N", "Z1P", "Z1G", "Z2G"}));

    // Not itself, not in a ring, and only what is there. The engine stops in any case.
    auto bad = rg;
    element(bad.oc_elements, "50P").enabled_by = "67P";
    VAIL_CHECK(edit::relay_problem(net, {bad}, bad).has_value());
    element(bad.oc_elements, "50P").pickup_sec_amps = measured * 0.5;
    VAIL_CHECK(!op(bad, "67P").picked_up && !op(bad, "50P").picked_up && op(bad, "Z1P").picked_up);
    bad = rg;
    element(bad.oc_elements, "50P").enabled_by = "50P";
    VAIL_CHECK(edit::relay_problem(net, {bad}, bad).has_value());
    element(bad.oc_elements, "50P").enabled_by = "51X";
    VAIL_CHECK(edit::relay_problem(net, {bad}, bad).has_value() && !op(bad, "50P").picked_up);

    // A pilot scheme hears a zone that does not trip itself, unless it is held back.
    auto two = relays;
    two[0].distance_zones = rg.distance_zones;
    two[0].oc_elements = {element(rg.oc_elements, "50P")};
    two[0].oc_elements[0].pickup_sec_amps = measured * 0.5;
    std::erase_if(two[0].distance_zones, [](const auto& z) { return z.id != "Z2P"; });
    two[0].distance_zones[0].trips = false;
    two[0].pilot_scheme = {PilotSchemeType::POTT, two[1].id};
    two[1].pilot_scheme = {PilotSchemeType::POTT, two[0].id};
    const auto fastest = [&] { return ProtectionEngine::evaluate_relays(net, two, fault)[0].fastest_element_id; };
    two[0].oc_elements[0].trips = false;
    VAIL_CHECK(fastest() == "POTT_TRIP");
    two[0].oc_elements[0].pickup_sec_amps = measured * 1.01;
    VAIL_CHECK(fastest().empty());

    // Names are followed within the relay. Only whole words in the equation.
    rg.pilot_scheme.custom_trip_equation = "50P AND (Z2P OR 50P_2) OR NOT 50P";
    edit::rename_element(rg, "50P", "FD");
    VAIL_CHECK(element(rg.distance_zones, "Z2P").enabled_by == "FD" && rg.pilot_scheme.custom_trip_equation == "FD AND (Z2P OR 50P_2) OR NOT FD");
    edit::remove_element(rg, "FD");
    VAIL_CHECK(element(rg.distance_zones, "Z2P").enabled_by.empty() && !edit::relay_problem(net, {rg}, rg) && op(rg, "Z2P").picked_up);
}

void damage() {
    const auto at = [](const std::vector<CurvePoint>& points, Real amps) { return damage_time_sec({points}, amps); };
    // Category II, 1 MVA and 6 %: the published points are 2 s at 1/Z and 4.08 s at 0.7/Z.
    const auto two = transformer_damage(1.0, 0.06, true);
    VAIL_CHECK_NEAR(two.back().amps, 1.0 / 0.06, 1e-9);
    VAIL_CHECK_NEAR(two.back().seconds, 2.0, 1e-9);
    VAIL_CHECK_NEAR(*at(two, 0.7 / 0.06), 4.0816, 1e-3);
    VAIL_CHECK_NEAR(*at(two, 0.6999 / 0.06), 2551.0 * 0.06 * 0.06, 0.2); // just below, heat decides
    VAIL_CHECK_NEAR(*at(two, 3.0), 300.0, 1e-6);
    VAIL_CHECK(!at(two, 1.9));
    const auto seldom = transformer_damage(1.0, 0.06, false);
    VAIL_CHECK_NEAR(seldom.back().seconds, 1250.0 * 0.06 * 0.06, 0.1);
    // Categories III and IV: 8 s at 0.5/Z. Mechanical damage always counts above 30 MVA, and never up to 0.5 MVA.
    VAIL_CHECK_NEAR(*at(transformer_damage(10.0, 0.08, true), 0.5 / 0.08), 8.0, 1e-6);
    VAIL_CHECK_NEAR(transformer_damage(10.0, 0.08, false).back().seconds, 8.0, 0.2); // 1250 x 0.08^2
    VAIL_CHECK_NEAR(transformer_damage(50.0, 0.10, false).back().seconds, 2.0, 1e-9);
    VAIL_CHECK_NEAR(transformer_damage(0.3, 1.0 / 35.0, true).back().seconds, 1.02, 0.001);
    for (const Real mva : {0.1, 1.0, 10.0, 50.0}) {
        for (const Real z : {0.02, 0.045, 0.08, 0.2, 0.3}) {
            const auto points = transformer_damage(mva, z, true);
            VAIL_CHECK(points.size() >= 2);
            for (std::size_t i = 1; i < points.size(); ++i) {
                VAIL_CHECK(points[i].amps >= points[i - 1].amps && points[i].seconds <= points[i - 1].seconds + 1e-9);
            }
        }
    }
    VAIL_CHECK(transformer_damage(0.0, 0.1, true).empty() && transformer_damage(10.0, 0.0, true).empty() && transformer_damage(10.0, 0.6, true).empty());

    // Copper, 500 kcmil, 90 C to 250 C, one second, worked out by hand: 500000 x sqrt(0.0297 x log10(484 / 324)).
    const auto cable = conductor_damage(ConductorMetal::Copper, 500.0, 1, 90.0, 250.0);
    VAIL_CHECK_NEAR(*at(cable, 35974.0), 1.0, 1e-3);
    VAIL_CHECK_NEAR(conductor_damage(ConductorMetal::Copper, 500.0, 2, 90.0, 250.0)[0].amps, 2.0 * cable[0].amps, 1e-6);
    VAIL_CHECK(conductor_damage(ConductorMetal::Aluminum, 500.0, 1, 90.0, 250.0)[0].amps < cable[0].amps);
    VAIL_CHECK(conductor_damage(ConductorMetal::Copper, 500.0, 1, 90.0, 90.0).empty() && conductor_damage(ConductorMetal::Copper, 0.0, 1, 90.0, 250.0).empty());

    // In a network: nothing until the data is there. The current is the fault solver's own.
    NetworkModel net = benchmarks::create_aspen_benchmark_6bus();
    auto& x = net.transformers_2w_mut()[0];
    VAIL_CHECK(!damage_curve(net, {Kind::Transformer2W, x.id}) && !damage_curve(net, {Kind::Transformer2W, 99}) && !damage_curve(net, {Kind::Line, 99}));
    x.self_cooled_mva = 60.0;
    const auto curve = damage_curve(net, {Kind::Transformer2W, x.id});
    const Real kv = net.bus_by_id(x.bus_primary).base_kv;
    VAIL_CHECK(curve && curve->base_kv == kv);
    // Above 5 MVA the curve ends at the largest current in this network. Below that, at what an unlimited source would drive.
    const Real unlimited = net.base_mva() * 1000.0 / (std::sqrt(3.0) * kv) / std::abs(Complex{x.r1_pu, x.x1_pu});
    const auto through = through_fault_amps(net, x.id);
    VAIL_CHECK(through && *through < unlimited);
    VAIL_CHECK_NEAR(curve->points.back().amps, *through, 1e-6);
    VAIL_CHECK_NEAR(damage_curve(net, {Kind::Transformer2W, x.id}, false)->points.back().amps, unlimited, 1e-6);
    // Counting the system never allows more time.
    for (const Real amps : {0.3 * *through, 0.5 * *through, 0.8 * *through, *through}) {
        const auto strict = damage_time_sec(*curve, amps), loose = damage_time_sec(*damage_curve(net, {Kind::Transformer2W, x.id}, false), amps);
        VAIL_CHECK(!loose || (strict && *strict <= *loose + 1e-9));
    }
    VAIL_CHECK(transformer_damage(1.0, 0.06, true, 5.0).back().amps == 1.0 / 0.06);  // category II: the transformer alone
    VAIL_CHECK(transformer_damage(10.0, 0.08, true, 1.5).back().amps == 1.0 / 0.08); // too weak a system to matter
    x.in_service = false;
    VAIL_CHECK(!through_fault_amps(net, x.id) && damage_curve(net, {Kind::Transformer2W, x.id}));
    x.in_service = true;
    const auto fault = shortcircuit::ShortCircuitSolver::simulate_fault(net, FaultSpec::bus_fault(x.bus_secondary, FaultType::LLLG));
    for (const auto& b : fault.branch_contributions) {
        if (!b.is_transformer || b.branch_id != x.id) continue;
        VAIL_CHECK_NEAR(*branch_fault_amps(net, fault, {Kind::Transformer2W, x.id}), std::abs(b.i_from_abc_amps.a), 1e-3);
    }
}

} // namespace

void run_coordination_tests() {
    curves();
    zones();
    blocking_load();
    pairs();
    editing();
    enabling();
    damage();
}

} // namespace vail::tests
