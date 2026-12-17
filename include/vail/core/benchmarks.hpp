#pragma once

#include <vail/core/network.hpp>
#include <vail/protection/relay_models.hpp>

#include <vector>

namespace vail::benchmarks {

/// Build a realistic 6-bus 230/138/13.8 kV transmission & protection benchmark system featuring:
/// - Bus 1 (13.8 kV Slack Generator) -> Transformer T1 (13.8 Delta / 138 kV Yg) -> Bus 2 (138 kV)
/// - Parallel mutually-coupled 138 kV lines L1 & L2 between Bus 2 and Bus 3 (with Z0m coupling)
/// - Bus 3 (138 kV Load + Switched Shunt) -> Auto-Transformer T2 (138 Yg / 230 kV Yg with buried tertiary) -> Bus 4 (230 kV)
/// - Line L3 (230 kV) between Bus 4 and Bus 5 (230 kV PV Synchronous Generator + Load)
/// - Bus 6 (138 kV IEEE 2800 Solar/BESS Inverter-Based Resource connected to Bus 3 via Line L4)
[[nodiscard]] inline NetworkModel create_aspen_benchmark_6bus() {
    NetworkModel net(100.0, 60.0);

    net.add_substation({1, "VAIL_GEN_STA", 37.55, -122.30});
    net.add_substation({2, "VAIL_EAST_138", 37.60, -122.20});
    net.add_substation({3, "VAIL_NORTH_230", 37.70, -122.10});

    // Buses with initial CAD schematic coordinates
    net.add_bus({1, "GEN1_13.8", 13.8,  BusType::Slack, 1, 1, 1, 1.02, 0.0, 0.95, 1.05, 160.0, 260.0, true});
    net.add_bus({2, "SUBA_138",  138.0, BusType::PQ,    1, 1, 1, 1.00, 0.0, 0.95, 1.05, 420.0, 260.0, true});
    net.add_bus({3, "SUBB_138",  138.0, BusType::PQ,    1, 1, 2, 1.00, 0.0, 0.95, 1.05, 860.0, 260.0, true});
    net.add_bus({4, "SUBB_230",  230.0, BusType::PQ,    1, 1, 2, 1.00, 0.0, 0.95, 1.05, 1120.0, 260.0, true});
    net.add_bus({5, "NORTH_230", 230.0, BusType::PV,    1, 1, 3, 1.01, 0.0, 0.95, 1.05, 1380.0, 260.0, true});
    net.add_bus({6, "SOLAR_138", 138.0, BusType::PV,    1, 1, 2, 1.00, 0.0, 0.95, 1.05, 860.0, 540.0, true});

    // Generators & IEEE 2800 IBR
    Generator g1{};
    g1.id = 1; g1.name = "UNIT_1"; g1.bus_id = 1;
    g1.p_mw = 120.0; g1.q_mvar = 30.0; g1.q_min_mvar = -80.0; g1.q_max_mvar = 120.0;
    g1.v_set_pu = 1.02; g1.mva_base = 150.0;
    g1.ra_pu = 0.002; g1.xd_sub_pu = 0.12; g1.x2_pu = 0.12; g1.x0_pu = 0.05;
    g1.rn_pu = 0.0; g1.xn_pu = 0.01; g1.grounded = true;
    net.add_generator(g1);

    Generator g2{};
    g2.id = 2; g2.name = "NORTH_GEN"; g2.bus_id = 5;
    g2.p_mw = 150.0; g2.q_mvar = 40.0; g2.q_min_mvar = -100.0; g2.q_max_mvar = 150.0;
    g2.v_set_pu = 1.01; g2.mva_base = 200.0;
    g2.ra_pu = 0.0015; g2.xd_sub_pu = 0.10; g2.x2_pu = 0.10; g2.x0_pu = 0.04;
    g2.grounded = true;
    net.add_generator(g2);

    InverterBasedResource ibr{};
    ibr.id = 1; ibr.name = "PV_BESS_1"; ibr.bus_id = 6;
    ibr.p_mw = 60.0; ibr.q_mvar = 10.0; ibr.v_set_pu = 1.00;
    ibr.q_min_mvar = -35.0; ibr.q_max_mvar = 35.0; ibr.mva_rating = 75.0;
    ibr.i_max_pu = 1.20; ibr.k_v1 = 2.0; ibr.k_v2 = 2.0;
    ibr.inject_negative_sequence = true;
    net.add_ibr(ibr);

    // Transformers
    Transformer2W t1{};
    t1.id = 1; t1.name = "GSU_T1"; t1.bus_primary = 2; t1.bus_secondary = 1;
    t1.r1_pu = 0.002; t1.x1_pu = 0.065;
    t1.r0_pu = 0.002; t1.x0_pu = 0.065;
    t1.conn_primary = WindingConnection::WyeGrounded;
    t1.conn_secondary = WindingConnection::DeltaLagging;
    t1.rate_a_mva = 180.0;
    net.add_transformer_2w(t1);

    Transformer2W t2{};
    t2.id = 2; t2.name = "AUTO_T2"; t2.bus_primary = 4; t2.bus_secondary = 3;
    t2.r1_pu = 0.0015; t2.x1_pu = 0.050;
    t2.r0_pu = 0.0015; t2.x0_pu = 0.045;
    t2.conn_primary = WindingConnection::Auto;
    t2.conn_secondary = WindingConnection::Auto;
    t2.has_buried_tertiary_delta = true;
    t2.r0_tertiary_pu = 0.003; t2.x0_tertiary_pu = 0.12;
    t2.rate_a_mva = 250.0;
    net.add_transformer_2w(t2);

    // Parallel Mutually-Coupled 138 kV Lines L1 & L2 (Bus 2 -> Bus 3)
    TransmissionLine l1{};
    l1.id = 1; l1.name = "LINE_2_3_CKT1"; l1.circuit_id = "1";
    l1.bus_from = 2; l1.bus_to = 3;
    l1.r1_pu = 0.012; l1.x1_pu = 0.080; l1.b1_pu = 0.020;
    l1.r2_pu = 0.012; l1.x2_pu = 0.080; l1.b2_pu = 0.020;
    l1.r0_pu = 0.036; l1.x0_pu = 0.240; l1.b0_pu = 0.012;
    l1.length_miles = 25.0; l1.rate_a_mva = 150.0;
    net.add_line(l1);

    TransmissionLine l2 = l1;
    l2.id = 2; l2.name = "LINE_2_3_CKT2"; l2.circuit_id = "2";
    net.add_line(l2);

    MutualCouplingPair mut{};
    mut.id = 1; mut.line1_id = 1; mut.line2_id = 2;
    mut.rm0_pu = 0.018; mut.xm0_pu = 0.140;
    net.add_mutual_coupling(mut);

    // 230 kV Line L3 (Bus 4 -> Bus 5)
    TransmissionLine l3{};
    l3.id = 3; l3.name = "LINE_4_5_230"; l3.circuit_id = "1";
    l3.bus_from = 4; l3.bus_to = 5;
    l3.r1_pu = 0.008; l3.x1_pu = 0.060; l3.b1_pu = 0.040;
    l3.r2_pu = 0.008; l3.x2_pu = 0.060; l3.b2_pu = 0.040;
    l3.r0_pu = 0.024; l3.x0_pu = 0.180; l3.b0_pu = 0.024;
    l3.length_miles = 35.0; l3.rate_a_mva = 300.0;
    net.add_line(l3);

    // 138 kV Collector Tie Line L4 (Bus 6 -> Bus 3)
    TransmissionLine l4{};
    l4.id = 4; l4.name = "SOLAR_TIE_6_3"; l4.circuit_id = "1";
    l4.bus_from = 6; l4.bus_to = 3;
    l4.r1_pu = 0.005; l4.x1_pu = 0.035; l4.b1_pu = 0.008;
    l4.r2_pu = 0.005; l4.x2_pu = 0.035; l4.b2_pu = 0.008;
    l4.r0_pu = 0.015; l4.x0_pu = 0.105; l4.b0_pu = 0.005;
    l4.length_miles = 8.0; l4.rate_a_mva = 100.0;
    net.add_line(l4);

    // Loads & Shunts
    net.add_load({1, "LOAD_SUBB_138", 3, 160.0, 55.0, 0.2, 0.3, 0.5, false, true, true});
    net.add_load({2, "LOAD_SUBB_230", 4, 90.0,  30.0, 0.0, 0.0, 1.0, false, true, true});
    net.add_load({3, "LOAD_NORTH_230",5, 70.0,  20.0, 0.0, 0.0, 1.0, false, true, true});
    net.add_shunt({1, "CAP_SUBB_138", 3, 0.0, 25.0, true, true});

    return net;
}

/// Build realistic ASPEN OneLiner RelayGroups on the 6-bus benchmark:
/// - Line 1 (LINE_2_3_CKT1): RG 1 (at Bus 2) & RG 2 (at Bus 3) with Step Distance (Z1 80%, Z2 125% @ 0.30s) + 67P/67N
/// - Line 2 (LINE_2_3_CKT2): RG 3 (at Bus 2) & RG 4 (at Bus 3) with POTT Pilot Scheme + Distance + 67N
[[nodiscard]] inline std::vector<protection::RelayGroup> create_aspen_benchmark_relays() {
    using namespace vail::protection;
    std::vector<RelayGroup> groups;

    const Real z_line_pri_ohms = 15.405;
    const Real line_ang_deg = 81.47;
    const Complex k0{0.6667, 0.0};
    const Complex k0m = Complex{0.018, 0.140} / (3.0 * Complex{0.012, 0.080});

    auto make_line_relay = [&](int id, const std::string& name, int line_id, int par_line_id, bool from_side,
                               PilotSchemeType scheme, int remote_rg_id) {
        RelayGroup rg{};
        rg.id = id;
        rg.name = name;
        rg.branch = {Kind::Line, line_id};
        rg.end = from_side ? End::First : End::Second;
        rg.breaker_interrupt_time_sec = 0.050; // 3 cycles

        // Zone 1 Phase & Ground Mho (80% reach, instantaneous 0.0s)
        DistanceZone z1p{};
        z1p.transformers = {800.0, 5.0, 138.0, 115.0};
        z1p.id = "Z1P"; z1p.zone_number = 1; z1p.loop_type = DistanceLoopType::Phase21P;
        z1p.shape = DistanceZoneShape::Mho; z1p.direction = DirectionMode::Forward;
        z1p.reach_ohms = 0.80 * z_line_pri_ohms; z1p.line_angle_deg = line_ang_deg;
        z1p.delay_sec = 0.0; z1p.in_primary_ohms = true;
        rg.distance_zones.push_back(z1p);

        DistanceZone z1g = z1p;
        z1g.id = "Z1G"; z1g.loop_type = DistanceLoopType::Ground21G;
        z1g.k0_factor = k0; z1g.k0m_factor = k0m; z1g.mutual_parallel_line_id = par_line_id;
        rg.distance_zones.push_back(z1g);

        // Zone 2 Phase & Ground Mho (125% reach, 0.30s time delay)
        DistanceZone z2p = z1p;
        z2p.id = "Z2P"; z2p.zone_number = 2;
        z2p.reach_ohms = 1.25 * z_line_pri_ohms; z2p.delay_sec = 0.30;
        rg.distance_zones.push_back(z2p);

        DistanceZone z2g = z1g;
        z2g.id = "Z2G"; z2g.zone_number = 2;
        z2g.reach_ohms = 1.25 * z_line_pri_ohms; z2g.delay_sec = 0.30;
        rg.distance_zones.push_back(z2g);

        // Inverse-Time Phase (67P) & Ground (67N) Overcurrent Elements
        OvercurrentElement oc_p{};
        oc_p.transformers = z1p.transformers;
        oc_p.id = "67P"; oc_p.quantity = OCQuantity::PhaseMaxABC;
        oc_p.curve = TCCCurveType::IEEE_VeryInverse_U2;
        oc_p.pickup_sec_amps = 5.0; oc_p.time_dial = 1.5;
        oc_p.direction = DirectionMode::Forward;
        oc_p.polarization = PolarizationMethod::Quadrature90Deg;
        oc_p.mta_deg = 60.0;
        rg.oc_elements.push_back(oc_p);

        OvercurrentElement oc_n{};
        oc_n.transformers = z1p.transformers;
        oc_n.id = "67N"; oc_n.quantity = OCQuantity::NeutralResidual3I0;
        oc_n.curve = TCCCurveType::IEEE_VeryInverse_U2;
        oc_n.pickup_sec_amps = 1.5; oc_n.time_dial = 1.2;
        oc_n.direction = DirectionMode::Forward;
        oc_n.polarization = PolarizationMethod::ZeroSeqVoltage;
        oc_n.mta_deg = 75.0;
        rg.oc_elements.push_back(oc_n);

        rg.pilot_scheme.scheme_type = scheme;
        rg.pilot_scheme.remote_relay_group_id = remote_rg_id;
        rg.pilot_scheme.channel_delay_sec = 0.016;
        rg.pilot_scheme.pott_echo_enabled = true;
        return rg;
    };

    // Line 1: Step-Distance + 67P/67N (great for demonstrating sequential Z1 + Z2 clearing!)
    groups.push_back(make_line_relay(1, "RG1_SUBA_L1", 1, 2, true,  PilotSchemeType::StepDistanceAndOC, 2));
    groups.push_back(make_line_relay(2, "RG2_SUBB_L1", 1, 2, false, PilotSchemeType::StepDistanceAndOC, 1));

    // Line 2: POTT Pilot Scheme + Step-Distance + 67P/67N (high-speed carrier-assisted clearing!)
    groups.push_back(make_line_relay(3, "RG3_SUBA_L2", 2, 1, true,  PilotSchemeType::POTT, 4));
    groups.push_back(make_line_relay(4, "RG4_SUBB_L2", 2, 1, false, PilotSchemeType::POTT, 3));

    return groups;
}

/// Build the IEEE 14-Bus 138/69/13.8 kV Transmission & Subtransmission Protection System
/// with full three-sequence parameters (unpositioned by default to showcase topological auto-layout).
[[nodiscard]] inline NetworkModel create_ieee14_protection_benchmark() {
    NetworkModel net(100.0, 60.0);

    net.add_substation({1, "SUB1_138KV_WEST", 38.10, -121.90});
    net.add_substation({2, "SUB2_138KV_SOUTH", 38.05, -121.80});
    net.add_substation({3, "SUB3_138KV_EAST", 38.08, -121.65});
    net.add_substation({4, "SUB4_69KV_NORTH", 38.22, -121.75});

    // 138 kV Transmission Backbone (Buses 1..5)
    net.add_bus({1,  "BUS01_138", 138.0, BusType::Slack, 1, 1, 1, 1.060, 0.0});
    net.add_bus({2,  "BUS02_138", 138.0, BusType::PV,    1, 1, 1, 1.045, 0.0});
    net.add_bus({3,  "BUS03_138", 138.0, BusType::PV,    1, 1, 2, 1.010, 0.0});
    net.add_bus({4,  "BUS04_138", 138.0, BusType::PQ,    1, 1, 3, 1.018, 0.0});
    net.add_bus({5,  "BUS05_138", 138.0, BusType::PQ,    1, 1, 3, 1.020, 0.0});

    // 69 kV Subtransmission Loop & 13.8 kV Synchronous Condenser (Buses 6..14)
    net.add_bus({6,  "BUS06_69",   69.0, BusType::PV,    1, 2, 4, 1.070, 0.0});
    net.add_bus({7,  "BUS07_69",   69.0, BusType::PQ,    1, 2, 3, 1.062, 0.0});
    net.add_bus({8,  "BUS08_13KV8",13.8, BusType::PV,    1, 2, 3, 1.090, 0.0});
    net.add_bus({9,  "BUS09_69",   69.0, BusType::PQ,    1, 2, 4, 1.056, 0.0});
    net.add_bus({10, "BUS10_69",   69.0, BusType::PQ,    1, 2, 4, 1.051, 0.0});
    net.add_bus({11, "BUS11_69",   69.0, BusType::PQ,    1, 2, 4, 1.057, 0.0});
    net.add_bus({12, "BUS12_69",   69.0, BusType::PQ,    1, 2, 4, 1.055, 0.0});
    net.add_bus({13, "BUS13_69",   69.0, BusType::PQ,    1, 2, 4, 1.050, 0.0});
    net.add_bus({14, "BUS14_69",   69.0, BusType::PQ,    1, 2, 4, 1.036, 0.0});

    // Generators
    auto add_gen = [&](int id, const std::string& name, int bus, Real p, Real q, Real vset, Real x1) {
        Generator g{};
        g.id = id; g.name = name; g.bus_id = bus;
        g.p_mw = p; g.q_mvar = q; g.v_set_pu = vset;
        g.xd_sub_pu = x1; g.x2_pu = x1; g.x0_pu = 0.4 * x1; g.grounded = true;
        net.add_generator(g);
    };
    add_gen(1, "GEN_B1_SLACK", 1, 232.4, -16.9, 1.060, 0.080);
    add_gen(2, "GEN_B2_UNIT",  2,  40.0,  42.4, 1.045, 0.120);
    add_gen(3, "COND_B3",      3,   0.0,  23.4, 1.010, 0.150);
    add_gen(4, "COND_B6",      6,   0.0,  12.2, 1.070, 0.160);
    add_gen(5, "COND_B8",      8,   0.0,  17.4, 1.090, 0.180);

    // 2W Transformers (138/69 kV and 69/13.8 kV)
    auto add_xfmr = [&](int id, const std::string& name, int bp, int bs, Real x1, Real tap) {
        Transformer2W x{};
        x.id = id; x.name = name; x.bus_primary = bp; x.bus_secondary = bs;
        x.x1_pu = x1; x.x0_pu = x1; x.tap_primary_pu = tap;
        x.conn_primary = WindingConnection::WyeGrounded;
        x.conn_secondary = WindingConnection::WyeGrounded;
        x.has_buried_tertiary_delta = true;
        net.add_transformer_2w(x);
    };
    add_xfmr(1, "XFMR_5_6", 5, 6, 0.25202, 0.932);
    add_xfmr(2, "XFMR_4_7", 4, 7, 0.20912, 0.978);
    add_xfmr(3, "XFMR_4_9", 4, 9, 0.55618, 0.969);
    add_xfmr(4, "XFMR_7_8", 7, 8, 0.17615, 1.0);

    // Transmission Lines
    auto add_ln = [&](int id, const std::string& name, int f, int t, Real r1, Real x1, Real b1, Real mi) {
        TransmissionLine l{};
        l.id = id; l.name = name; l.bus_from = f; l.bus_to = t;
        l.r1_pu = r1; l.x1_pu = x1; l.b1_pu = b1;
        l.r2_pu = r1; l.x2_pu = x1; l.b2_pu = b1;
        l.r0_pu = 3.0 * r1; l.x0_pu = 3.0 * x1; l.b0_pu = 0.6 * b1;
        l.length_miles = mi; l.rate_a_mva = 150.0;
        net.add_line(l);
    };
    add_ln( 1, "L01_1_2_CKT1", 1,  2, 0.01938, 0.05917, 0.0528, 18.0);
    add_ln( 2, "L02_1_5",      1,  5, 0.05403, 0.22304, 0.0492, 42.0);
    add_ln( 3, "L03_2_3",      2,  3, 0.04699, 0.19797, 0.0438, 36.0);
    add_ln( 4, "L04_2_4",      2,  4, 0.05811, 0.17632, 0.0340, 32.0);
    add_ln( 5, "L05_2_5",      2,  5, 0.05695, 0.17388, 0.0346, 31.0);
    add_ln( 6, "L06_3_4",      3,  4, 0.06701, 0.17103, 0.0128, 29.0);
    add_ln( 7, "L07_4_5",      4,  5, 0.01335, 0.04211, 0.0000,  9.0);
    add_ln( 8, "L08_7_9",      7,  9, 0.00000, 0.11001, 0.0000, 14.0);
    add_ln( 9, "L09_6_11",     6, 11, 0.09498, 0.19890, 0.0000, 16.0);
    add_ln(10, "L10_6_12",     6, 12, 0.12291, 0.25581, 0.0000, 20.0);
    add_ln(11, "L11_6_13",     6, 13, 0.06615, 0.13027, 0.0000, 12.0);
    add_ln(12, "L12_9_10",     9, 10, 0.03181, 0.08450, 0.0000,  8.0);
    add_ln(13, "L13_9_14",     9, 14, 0.12711, 0.27038, 0.0000, 22.0);
    add_ln(14, "L14_10_11",   10, 11, 0.08205, 0.19207, 0.0000, 15.0);
    add_ln(15, "L15_12_13",   12, 13, 0.22092, 0.19988, 0.0000, 18.0);
    add_ln(16, "L16_13_14",   13, 14, 0.17093, 0.34802, 0.0000, 25.0);

    // Loads
    net.add_load({ 1, "LD_B2",  2, 21.7, 12.7});
    net.add_load({ 2, "LD_B3",  3, 94.2, 19.0});
    net.add_load({ 3, "LD_B4",  4, 47.8, -3.9});
    net.add_load({ 4, "LD_B5",  5,  7.6,  1.6});
    net.add_load({ 5, "LD_B6",  6, 11.2,  7.5});
    net.add_load({ 6, "LD_B9",  9, 29.5, 16.6});
    net.add_load({ 7, "LD_B10",10,  9.0,  5.8});
    net.add_load({ 8, "LD_B11",11,  3.5,  1.8});
    net.add_load({ 9, "LD_B12",12,  6.1,  1.6});
    net.add_load({10, "LD_B13",13, 13.5,  5.8});
    net.add_load({11, "LD_B14",14, 14.9,  5.0});
    net.add_shunt({1, "CAP_B9", 9, 0.0, 19.0});

    return net;
}

} // namespace vail::benchmarks
