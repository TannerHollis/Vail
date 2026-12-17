#include "test_harness.hpp"

#include <vail/core/benchmarks.hpp>
#include <vail/io/model_io.hpp>
#include <vail/powerflow/power_flow_solver.hpp>
#include <vail/protection/coordination.hpp>

#include <algorithm>
#include <array>
#include <sstream>

/// The formats of other programs.
namespace vail::tests {

namespace {

using io::PsseRawSeqIO;
using shortcircuit::FaultSpec;
using shortcircuit::FaultType;
using shortcircuit::ShortCircuitSolver;

bool warns(const io::SystemStudyBundle& study, const std::string& part) {
    return std::any_of(study.warnings.begin(), study.warnings.end(), [&](const auto& w) { return w.find(part) != std::string::npos; });
}

std::string refusal(const std::string& raw, const std::string& seq = "") {
    try {
        (void)PsseRawSeqIO::from_raw_and_seq_strings(raw, seq);
    } catch (const std::runtime_error& e) {
        return e.what();
    }
    return "";
}

// Version 33. The impedances and ratios of each transformer are in other units.
const char* const kRaw33 = R"(0, 100.0, 33, 0, 1, 50.0 / Made by hand
FIRST TITLE
SECOND TITLE
1,'WEST, 1/2   ', 138.0,3, 4, 5, 1,1.02000, 0.0000,1.1,0.9,1.1,0.9
2,'LOW', 13.8,1, 1, 1, 1,1.00000,-32.5
3,"EAST",138.0,2,1,1,1
4,'THIRD',34.5,1
5,'OFF',34.5,4
0 / END OF BUS DATA, BEGIN LOAD DATA
2,'1 ',1,1,1, 10.0, 5.0, 2.0, 1.0, 3.0, -1.5,1,1,0
2,'2',0,1,1,7.0
0 / END OF LOAD DATA, BEGIN FIXED SHUNT DATA
2,'1',1, 0.5, 12.0
0 / END OF FIXED SHUNT DATA, BEGIN GENERATOR DATA
1,'A',30.0,5.0,40.0,-20.0,1.02,0,50.0,0.01,0.2,0,0,1,1,100,60,0
3,'1',10.0,0.0,9.0,-9.0,1.01,2,0,0,0.1,0.0,0.05,1.0,0
0 / END OF GENERATOR DATA, BEGIN BRANCH DATA
1,-3,'1 ',0.01,0.1,0.02,200,210,220,0,0.1,0,0,1,1,12.5,1,1.0
3 1 '2' 0.02 0.2 0.03,,,,,,,,0
0 / END OF BRANCH DATA, BEGIN TRANSFORMER DATA
1,2,0,'1 ',2,3,2,50000.0,0.005,2,'T,ONE',1,1,1.0
100000.0,0.10,50.0
141.45,138.0,-30.0,40.0,45.0,50.0,1,2,151.8,124.2,1.02,1.0,33,0,0,0,0
13.8,13.8
3,2,0,'1',3,2,1,0.001,-0.02,2,'TWO',0
0.01,0.08,50.0
1.0,140.0,5.0
1.0,13.8
1,2,4,'1',1,1,1,0,0,2,'THREE',3
0.0,0.10,100.0,0.0,0.20,100.0,0.0,0.15,100.0,1.0,0.0
1.05,0,0
1.0,0,0
1.0,0,0
0 / END OF TRANSFORMER DATA, BEGIN AREA DATA
4,1,0,10,'AREA'
0 / END OF AREA DATA, BEGIN TWO-TERMINAL DC DATA
'DC1',1,8.2
1,2,3
2,2,3
0 / END OF TWO-TERMINAL DC DATA, BEGIN VSC DC LINE DATA
0 / END OF VSC DC LINE DATA, BEGIN IMPEDANCE CORRECTION DATA
0 / END OF IMPEDANCE CORRECTION DATA, BEGIN MULTI-TERMINAL DC DATA
0 / END OF MULTI-TERMINAL DC DATA, BEGIN MULTI-SECTION LINE DATA
0 / END OF MULTI-SECTION LINE DATA, BEGIN ZONE DATA
0 / END OF ZONE DATA, BEGIN INTER-AREA TRANSFER DATA
0 / END OF INTER-AREA TRANSFER DATA, BEGIN OWNER DATA
0 / END OF OWNER DATA, BEGIN FACTS DEVICE DATA
0 / END OF FACTS DEVICE DATA, BEGIN SWITCHED SHUNT DATA
3,1,0,1,1.05,0.95,0,100.0,' ',-25.0,1,50
0 / END OF SWITCHED SHUNT DATA, BEGIN GNE DATA
0 / END OF GNE DATA
Q
)";

const char* const kSeq33 = R"(0, 33
1,'A',0.012,0.21,0.3,1.8
3,'1',0.0,0.1
0 / END OF POSITIVE SEQ. MACHINE IMPEDANCE DATA, BEGIN NEGATIVE SEQ. MACHINE IMPEDANCE DATA
1,'A',0.013,0.22
0 / END OF NEGATIVE SEQ. MACHINE IMPEDANCE DATA, BEGIN ZERO SEQ. MACHINE IMPEDANCE DATA
1,'A',0.004,0.05
3,'1',0,0
0 / END OF ZERO SEQ. MACHINE IMPEDANCE DATA, BEGIN NEGATIVE SEQ. SHUNT DATA
0 / END OF NEGATIVE SEQ. SHUNT DATA, BEGIN ZERO SEQ. SHUNT DATA
0 / END OF ZERO SEQ. SHUNT DATA, BEGIN ZERO SEQ. NON-TRANSFORMER BRANCH DATA
1,3,'1',0.04,0.31,0.015
3,1,'2',0.07,0.62,0.016
0 / END OF ZERO SEQ. NON-TRANSFORMER BRANCH DATA, BEGIN ZERO SEQ. MUTUAL DATA
1,3,'1',1,3,'2',0.01,0.12,0.1,0.6,0.2,0.7
0 / END OF ZERO SEQ. MUTUAL DATA, BEGIN ZERO SEQ. TRANSFORMER DATA
1,2,0,'1',1,1,3,0,0,0.005,0.17
0 / END OF ZERO SEQ. TRANSFORMER DATA
)";

void version_33() {
    const auto study = PsseRawSeqIO::from_raw_and_seq_strings(kRaw33);
    const auto& net = study.network;
    VAIL_CHECK(net.base_mva() == 100.0 && net.frequency_hz() == 50.0 && net.buses().size() == 5);
    VAIL_CHECK(net.buses()[0].name == "WEST, 1/2   " || net.buses()[0].name == "WEST, 1/2");
    VAIL_CHECK(net.buses()[0].type == BusType::Slack && net.buses()[0].area == 4 && net.buses()[0].zone == 5);
    VAIL_CHECK(net.buses()[2].type == BusType::PV && net.buses()[4].type == BusType::Isolated);
    VAIL_CHECK_NEAR(net.buses()[1].v_ang_deg, -32.5, 1e-12);

    // Three loads from the first record, by what stays constant, and one from the second
    const auto& loads = net.loads();
    VAIL_CHECK(loads.size() == 4);
    VAIL_CHECK(loads[0].p_mw == 10.0 && loads[0].q_mvar == 5.0 && loads[0].zip_p_frac == 1.0);
    VAIL_CHECK(loads[1].p_mw == 2.0 && loads[1].q_mvar == 1.0 && loads[1].zip_i_frac == 1.0 && loads[1].zip_p_frac == 0.0);
    VAIL_CHECK(loads[2].p_mw == 3.0 && loads[2].q_mvar == 1.5 && loads[2].zip_z_frac == 1.0);
    VAIL_CHECK(!loads[3].in_service);

    // From the base of the machine, 50 MVA, to that of the system. A machine base of 0 is that of the system.
    const auto& g = net.generators();
    VAIL_CHECK(g.size() == 2 && g[0].in_service && !g[1].in_service && g[1].mva_base == 100.0);
    VAIL_CHECK_NEAR(g[0].ra_pu, 0.02, 1e-12);
    VAIL_CHECK_NEAR(g[0].xd_sub_pu, 0.4, 1e-12);
    VAIL_CHECK(g[0].q_max_mvar == 40.0 && g[0].q_min_mvar == -20.0 && g[0].v_set_pu == 1.02);

    const auto& l = net.lines();
    VAIL_CHECK(l.size() == 2 && l[0].bus_to == 3 && l[0].rate_a_mva == 200.0 && l[0].rate_b_mva == 210.0 && l[0].rate_c_mva == 220.0);
    VAIL_CHECK(l[0].length_miles == 12.5 && l[0].in_service && !l[1].in_service && l[1].circuit_id == "2" && l[1].x1_pu == 0.2);
    VAIL_CHECK_NEAR(l[0].x0_pu, 0.3, 1e-12);

    // The fixed shunt, the one at the end of the line, and the switched one
    const auto& s = net.shunts();
    VAIL_CHECK(s.size() == 3 && s[0].g_mw == 0.5 && s[0].b_mvar == 12.0 && s[1].bus_id == 1 && s[2].bus_id == 3 && s[2].b_mvar == -25.0);
    VAIL_CHECK_NEAR(s[1].b_mvar, 10.0, 1e-12);

    // Ratios in kV, the impedance as 100 kW and 10% at 50 MVA, the magnetizing branch as 50 kW and 0.5%
    const auto& x = net.transformers_2w();
    VAIL_CHECK(x.size() == 2 && x[0].name == "T,ONE" && x[0].mva_base == 50.0 && x[0].rate_a_mva == 40.0 && x[0].phase_shift_deg == -30.0);
    VAIL_CHECK_NEAR(x[0].tap_primary_pu, 1.025, 1e-12);
    VAIL_CHECK_NEAR(x[0].tap_secondary_pu, 1.0, 1e-12);
    VAIL_CHECK_NEAR(x[0].r1_pu, 0.004, 1e-12);
    VAIL_CHECK_NEAR(x[0].x1_pu, 2.0 * std::sqrt(0.01 - 0.002 * 0.002), 1e-12);
    VAIL_CHECK_NEAR(x[0].g_mag_pu, 0.0005 * 1.025 * 1.025, 1e-12);
    VAIL_CHECK_NEAR(x[0].b_mag_pu, -std::sqrt(0.0025 * 0.0025 - 0.0005 * 0.0005) * 1.025 * 1.025, 1e-12);
    VAIL_CHECK(x[0].ultc_enabled && x[0].controlled_bus == 2);
    VAIL_CHECK_NEAR(x[0].tap_max_pu, 1.1, 1e-12);
    VAIL_CHECK_NEAR(x[0].tap_min_pu, 0.9, 1e-12);
    VAIL_CHECK_NEAR(x[0].tap_step_pu, 0.00625, 1e-12);
    VAIL_CHECK_NEAR(x[0].v_target_pu, 1.01, 1e-12);
    VAIL_CHECK_NEAR(x[0].v_deadband_pu, 0.01, 1e-12);
    // Ratios in per unit of the windings' own kV, and the impedance on 50 MVA
    VAIL_CHECK(!x[1].in_service && !x[1].ultc_enabled && x[1].phase_shift_deg == 5.0);
    VAIL_CHECK_NEAR(x[1].tap_primary_pu, 140.0 / 138.0, 1e-12);
    VAIL_CHECK_NEAR(x[1].r1_pu, 0.02, 1e-12);
    VAIL_CHECK_NEAR(x[1].x1_pu, 0.16, 1e-12);

    // From pairs of windings to a star
    const auto& three = net.transformers_3w();
    VAIL_CHECK(three.size() == 1 && three[0].bus_tertiary == 4 && three[0].in_service && three[0].tap_primary_pu == 1.05);
    VAIL_CHECK(!three[0].breaker_tertiary_closed && three[0].breaker_primary_closed && three[0].breaker_secondary_closed);
    VAIL_CHECK_NEAR(std::abs(three[0].z1_p_pu - Complex(0.0, 0.025)), 0.0, 1e-12);
    VAIL_CHECK_NEAR(std::abs(three[0].z1_s_pu - Complex(0.0, 0.075)), 0.0, 1e-12);
    VAIL_CHECK_NEAR(std::abs(three[0].z1_t_pu - Complex(0.0, 0.125)), 0.0, 1e-12);

    for (const char* part : {"direct current lines", "Switched shunts", "voltage of another bus", "step-up", "ends of lines", "Without sequence data"}) {
        VAIL_CHECK(warns(study, part));
    }
}

void sequence_data() {
    const auto study = PsseRawSeqIO::from_raw_and_seq_strings(kRaw33, kSeq33);
    const auto& net = study.network;
    const auto& g = net.generators();
    VAIL_CHECK_NEAR(g[0].xd_sub_pu, 0.42, 1e-12);
    VAIL_CHECK_NEAR(g[0].xd_tran_pu, 0.6, 1e-12);
    VAIL_CHECK_NEAR(g[0].xd_sync_pu, 3.6, 1e-12);
    VAIL_CHECK_NEAR(g[0].r2_pu, 0.026, 1e-12);
    VAIL_CHECK_NEAR(g[0].x2_pu, 0.44, 1e-12);
    VAIL_CHECK_NEAR(g[0].x0_pu, 0.1, 1e-12);
    VAIL_CHECK(g[0].grounded && !g[1].grounded);

    const auto& l = net.lines();
    VAIL_CHECK(l[0].r0_pu == 0.04 && l[0].x0_pu == 0.31 && l[0].b0_pu == 0.015 && l[1].x0_pu == 0.62);
    // The second line is the other way around in this record, so the coupling changes its sign and the stretch its ends.
    const auto& m = net.mutuals();
    VAIL_CHECK(m.size() == 1 && m[0].line1_id == 1 && m[0].line2_id == 2);
    VAIL_CHECK_NEAR(m[0].xm0_pu, -0.12, 1e-12);
    VAIL_CHECK_NEAR(m[0].from_pct_1, 10.0, 1e-9);
    VAIL_CHECK_NEAR(m[0].to_pct_1, 60.0, 1e-9);
    VAIL_CHECK_NEAR(m[0].from_pct_2, 30.0, 1e-9);
    VAIL_CHECK_NEAR(m[0].to_pct_2, 80.0, 1e-9);

    // The delta at the first winding accounts for the 30 degrees.
    const auto& x = net.transformers_2w()[0];
    VAIL_CHECK(x.conn_primary == WindingConnection::DeltaLagging && x.conn_secondary == WindingConnection::WyeGrounded);
    VAIL_CHECK(x.x0_pu == 0.17 && x.r0_pu == 0.005);
    VAIL_CHECK_NEAR(x.phase_shift_deg, 0.0, 1e-9);
    VAIL_CHECK_NEAR(NetworkModel::xfmr2w_shift_deg(x), -30.0, 1e-9);
    VAIL_CHECK(!warns(study, "Without sequence data") && warns(study, "ungrounded") && warns(study, "Compare the windings") && warns(study, "over a part of their length"));
}

void other_versions() {
    // In version 30, the shunt of a bus is in its own record, and the switched shunts come earlier. No section has a name here.
    const auto old = PsseRawSeqIO::from_raw_and_seq_strings(R"(0 100.0 30 / No names
A
B
1,'ONE',138.0,3,1.5,-20.0,2,3,1.03,4.0,1
2,'TWO',138.0,1
0
2,'1',1,1,1,50,10
0
1,'1',50,0,99,-99,1.0,0,100,0,0.2
0
1,2,'1',0.01,0.1,0.02,100,110,120,0,0,0,0,1,7.0
0
0
0
0
0
2,1,1.1,0.9,0,100,' ',30.0,3,10
0
)");
    const auto& o = old.network;
    VAIL_CHECK(o.frequency_hz() == 60.0 && o.buses()[0].area == 2 && o.buses()[0].zone == 3 && o.buses()[0].v_mag_pu == 1.03 && o.buses()[0].v_ang_deg == 4.0);
    VAIL_CHECK(o.shunts().size() == 2 && o.shunts()[0].g_mw == 1.5 && o.shunts()[0].b_mvar == -20.0 && o.shunts()[1].b_mvar == 30.0);
    VAIL_CHECK(o.lines().size() == 1 && o.lines()[0].length_miles == 7.0 && o.lines()[0].in_service && o.generators().size() == 1);

    const auto recent = PsseRawSeqIO::from_raw_and_seq_strings(R"(0, 100.0, 35, 0, 0, 60.0
A
B
GENERAL, THRSHZ=0.0001, PQBRAK=0.7
0 / END OF SYSTEM-WIDE DATA, BEGIN BUS DATA
@! I,'NAME', BASKV, IDE
1,'ONE',138.0,3,1,1,1,1.0,0.0
2,'TWO',13.8,1,1,1,1,1.0,0.0
0 / END OF BUS DATA, BEGIN LOAD DATA
0 / END OF LOAD DATA, BEGIN FIXED SHUNT DATA
0 / END OF FIXED SHUNT DATA, BEGIN GENERATOR DATA
1,'1',50,0,99,-99,1.0,0,0,200.0,0,0.2,0,0,1,1
0 / END OF GENERATOR DATA, BEGIN BRANCH DATA
1,2,'1',0.01,0.1,0.02,'A LINE',100,110,120,0,0,0,0,0,0,0,0,0,0,0,0,0,1,1,3.5
0 / END OF BRANCH DATA, BEGIN SYSTEM SWITCHING DEVICE DATA
1,2,'9',0.0001
0 / END OF SYSTEM SWITCHING DEVICE DATA, BEGIN TRANSFORMER DATA
1,2,0,'2',1,1,1,0,0,2,'X',1
0.0,0.1,100
1.0,0,0,60,0,0,0,0,0,0,0,0,0,0,0,1,2,0,1.1,0.9,1.03,1.01,17,0
1.0,0
0 / END OF TRANSFORMER DATA, BEGIN AREA DATA
0 / END OF AREA DATA, BEGIN SWITCHED SHUNT DATA
2,'1',1,0,1,1.05,0.95,0,0,100,' ',15.0,1,1,15.0
0 / END OF SWITCHED SHUNT DATA
Q
)");
    const auto& r = recent.network;
    VAIL_CHECK(r.lines()[0].name == "A LINE" && r.lines()[0].rate_c_mva == 120.0 && r.lines()[0].in_service && r.lines()[0].length_miles == 3.5);
    VAIL_CHECK_NEAR(r.generators()[0].xd_sub_pu, 0.1, 1e-12);
    const auto& x = r.transformers_2w()[0];
    VAIL_CHECK(x.ultc_enabled && x.controlled_bus == 2 && x.rate_a_mva == 60.0);
    VAIL_CHECK_NEAR(x.tap_step_pu, 0.0125, 1e-12);
    VAIL_CHECK_NEAR(x.v_target_pu, 1.02, 1e-12);
    VAIL_CHECK(r.shunts().size() == 1 && r.shunts()[0].b_mvar == 15.0 && warns(recent, "switches between buses"));

    VAIL_CHECK(refusal("0, 100.0, 23\nA\nB\n").find("version 29") != std::string::npos);
    VAIL_CHECK(refusal("hello").find("version") != std::string::npos);
    VAIL_CHECK(refusal("0, 100.0, 33\nA\nB\n0\n").find("no buses") != std::string::npos);
    VAIL_CHECK(refusal("0, 100.0, 33\nA\nB\n1,'A',138,3\n0\n7,'1',1,1,1,5\n0\n").find("Line 6: there is no bus 7") != std::string::npos);
    VAIL_CHECK(refusal("0, 100.0, 33\nA\nB\n1,'A',13x,3\n0\n").find("Line 4: \"13x\"") != std::string::npos);
}

/// What goes out as PSS/E data and comes back has to give the same voltages and the same fault currents.
void round_trip(NetworkModel net) {
    // These have no place in the files.
    net.ibrs_mut().clear();
    net.grounding_banks_mut().clear();
    for (auto& x : net.transformers_2w_mut()) x.has_buried_tertiary_delta = false;
    VAIL_CHECK(powerflow::PowerFlowSolver::solve(net).converged);
    auto back = PsseRawSeqIO::from_raw_and_seq_strings(PsseRawSeqIO::to_raw_string(net), PsseRawSeqIO::to_seq_string(net)).network;
    VAIL_CHECK(back.buses().size() == net.buses().size() && back.mutuals().size() == net.mutuals().size() && back.shunts().size() == net.shunts().size());
    VAIL_CHECK(back.transformers_2w().size() == net.transformers_2w().size() && back.transformers_3w().size() == net.transformers_3w().size());
    for (std::size_t i = 0; i < net.buses().size(); ++i) VAIL_CHECK_NEAR(back.buses()[i].v_ang_deg, net.buses()[i].v_ang_deg, 1e-7);

    shortcircuit::ShortCircuitOptions options;
    options.pre_fault = shortcircuit::PreFaultCondition::PowerFlow;
    for (const auto& bus : net.buses()) {
        for (const auto type : {FaultType::LLLG, FaultType::LG_A, FaultType::LL_BC}) {
            const auto spec = FaultSpec::bus_fault(bus.id, type);
            const Real a = ShortCircuitSolver::simulate_fault(net, spec, options).max_phase_fault_amps;
            const Real b = ShortCircuitSolver::simulate_fault(back, spec, options).max_phase_fault_amps;
            VAIL_CHECK_NEAR((b - a) / std::max(a, 1.0), 0.0, 1e-7);
        }
    }
    VAIL_CHECK(powerflow::PowerFlowSolver::solve(back).converged);
    for (std::size_t i = 0; i < net.buses().size(); ++i) {
        VAIL_CHECK_NEAR(back.buses()[i].v_mag_pu, net.buses()[i].v_mag_pu, 1e-6);
        VAIL_CHECK_NEAR(back.buses()[i].v_ang_deg, net.buses()[i].v_ang_deg, 1e-4);
    }
}

void equipment_text() {
    NetworkModel net(200.0, 50.0);
    net.add_bus({1, "ONE, WEST", 138.0, BusType::Slack, 1, 1, 0, 1.0, 0.0});
    net.add_bus({2, "TWO", 13.8, BusType::PQ, 1, 1, 0, 1.0, 0.0});
    TransmissionLine l{};
    l.id = 4; l.bus_from = 1; l.bus_to = 2; l.x1_pu = 0.000001234567; l.name = "TIE";
    net.add_line(l);
    Transformer2W x{};
    x.id = 4; x.bus_primary = 1; x.bus_secondary = 2; x.name = "T";
    net.add_transformer_2w(x);
    protection::RelayGroup rg{};
    rg.id = 3; rg.name = "R, 3"; rg.branch = {Kind::Transformer2W, 4}; rg.end = End::SecondNeutral;
    const std::string text = io::EquipmentTextIO::to_text(net, {rg});
    const auto back = io::EquipmentTextIO::from_text(text);
    VAIL_CHECK(back.network.base_mva() == 200.0 && back.network.frequency_hz() == 50.0 && back.network.buses()[0].name == "ONE, WEST");
    VAIL_CHECK_NEAR(back.network.lines()[0].x1_pu / 0.000001234567, 1.0, 1e-12);
    VAIL_CHECK(back.relay_groups[0].branch == rg.branch && back.relay_groups[0].end == End::SecondNeutral && back.relay_groups[0].name == "R, 3");
    VAIL_CHECK(io::EquipmentTextIO::to_text(back.network, back.relay_groups) == text);
}

std::vector<std::string> cut(const std::string& text, char at) {
    std::vector<std::string> out;
    std::istringstream in(text);
    for (std::string part; std::getline(in, part, at);) out.push_back(part);
    return out;
}

struct Recording {
    std::vector<std::string> cfg;
    std::vector<std::array<Real, 8>> rows; // seconds, three kV, three A, the fault

    explicit Recording(const std::pair<std::string, std::string>& files) {
        const auto lines = [](const std::string& text) {
            auto out = cut(text, '\n');
            for (auto& line : out) {
                VAIL_CHECK(!line.empty() && line.back() == '\r');
                line.pop_back();
            }
            return out;
        };
        cfg = lines(files.first);
        std::array<Real, 6> factor{};
        for (std::size_t c = 0; c < 6; ++c) factor[c] = std::stod(cut(cfg[2 + c], ',')[5]);
        for (const auto& line : lines(files.second)) {
            const auto n = cut(line, ',');
            VAIL_CHECK(n.size() == 9);
            std::array<Real, 8> row{std::stod(n[1]) * 1e-6};
            for (std::size_t c = 0; c < 6; ++c) {
                VAIL_CHECK(std::abs(std::stoi(n[2 + c])) <= 32767 && n[2 + c].find('.') == std::string::npos);
                row[1 + c] = std::stoi(n[2 + c]) * factor[c];
            }
            row[7] = std::stod(n[8]);
            rows.push_back(row);
        }
    }
    [[nodiscard]] Real rms(std::size_t column, std::size_t from, std::size_t to) const { // over whole cycles of 80 samples
        Real sum = 0.0;
        for (std::size_t i = from; i < to; ++i) sum += rows[i][column] * rows[i][column];
        return std::sqrt(sum / static_cast<Real>(to - from));
    }
};

void waveforms() {
    NetworkModel net = benchmarks::create_aspen_benchmark_6bus();
    const auto flow = powerflow::PowerFlowSolver::solve(net);
    VAIL_CHECK(flow.converged);
    shortcircuit::ShortCircuitOptions options;
    options.pre_fault = shortcircuit::PreFaultCondition::PowerFlow;
    const auto fault = FaultSpec::bus_fault(3, FaultType::LG_A);
    const auto solved = ShortCircuitSolver::simulate_fault(net, fault, options);
    io::ComtradeWriter::WaveformOptions o;
    o.station_name = "A, B";
    o.fault_duration_sec = 0.5; // long enough for the direct current to go
    o.start = std::chrono::sys_days{std::chrono::year{2025} / 3 / 9} + std::chrono::hours{4} + std::chrono::milliseconds{59975};

    const auto& l = net.lines()[0];
    std::vector<std::pair<Ref, End>> places{{{Kind::Line, l.id}, End::First}, {{Kind::Line, l.id}, End::Second}};
    for (const auto& x : net.transformers_2w()) places.push_back({{Kind::Transformer2W, x.id}, End::First});
    for (const auto& x : net.transformers_3w()) places.push_back({{Kind::Transformer3W, x.id}, End::Third});
    VAIL_CHECK(places.size() > 2);
    for (const auto& [branch, end] : places) {
        const Recording r(io::ComtradeWriter::generate_comtrade_strings(net, fault, options, branch, end, o));
        VAIL_CHECK(r.cfg[0] == "A  B,CALCULATED,1999" && r.cfg[1] == "7,6A,1D" && r.rows.size() == 2880);
        VAIL_CHECK(r.cfg[12] == "09/03/2025,04:00:59.975000" && r.cfg[13] == "09/03/2025,04:01:00.025000");
        const auto now = protection::current_at(net, solved, branch, end);
        VAIL_CHECK(now.has_value());
        // The fault runs from sample 240 to 2640. Its last six cycles are steady.
        VAIL_CHECK_NEAR(r.rms(4, 2160, 2640), std::abs(now->a), 0.002 * std::abs(now->a) + 0.05);
        VAIL_CHECK_NEAR(r.rms(5, 2160, 2640), std::abs(now->b), 0.002 * std::abs(now->b) + 0.05);
        VAIL_CHECK(r.rows[239][7] == 0.0 && r.rows[240][7] == 1.0 && r.rows[2639][7] == 1.0 && r.rows[2640][7] == 0.0);
        VAIL_CHECK(r.rows[2640][4] == 0.0 && r.rows.back()[4] == 0.0);
        // No current jumps when the fault starts: it changes by no more than the waves do in one sample.
        const Real turn = std::sqrt(2.0) * 2.0 * kPi * 60.0 / 4800.0;
        VAIL_CHECK(std::abs(r.rows[240][4] - r.rows[239][4]) <= 1.1 * turn * r.rms(4, 0, 240) + 0.1);
    }

    // Before the fault, the line carries what the power flow says, and the voltage of phase A rises through zero as it starts.
    const Recording line(io::ComtradeWriter::generate_comtrade_strings(net, fault, options, places[0].first, End::First, o));
    const auto result = std::find_if(flow.branch_results.begin(), flow.branch_results.end(), [&](const auto& b) { return b.branch_id == l.id && !b.is_transformer; });
    VAIL_CHECK(result != flow.branch_results.end());
    const auto& bus = net.buses()[*net.bus_index(l.bus_from)];
    const Real amps = result->i_from_amps;
    VAIL_CHECK(amps > 10.0);
    VAIL_CHECK_NEAR(line.rms(4, 0, 240), amps, 0.002 * amps);
    VAIL_CHECK_NEAR(line.rms(1, 0, 240), bus.base_kv * bus.v_mag_pu / std::sqrt(3.0), 0.05);
    VAIL_CHECK(line.rows[239][1] < 0.0 && std::abs(line.rows[239][1]) < 0.12 * bus.base_kv);

    // An open conductor has a state before it as well.
    const Recording open(io::ComtradeWriter::generate_comtrade_strings(net, FaultSpec::open_phase_fault(l.id), options, places[0].first, End::First, o));
    VAIL_CHECK_NEAR(open.rms(4, 0, 240), amps, 0.002 * amps);
    VAIL_CHECK(open.rms(4, 2160, 2640) < 0.2 * amps);

    bool refused = false;
    try {
        (void)io::ComtradeWriter::generate_comtrade_strings(net, fault, options, {Kind::Line, 999}, End::First);
    } catch (const std::runtime_error&) {
        refused = true;
    }
    VAIL_CHECK(refused);
}

/// With inverters, every fault of a sweep has to be what the full solver finds.
void sweep_with_inverters() {
    const NetworkModel net = benchmarks::create_aspen_benchmark_6bus();
    VAIL_CHECK(!net.ibrs().empty());
    std::vector<FaultSpec> specs;
    for (const auto& b : net.buses()) {
        for (const auto type : {FaultType::LLLG, FaultType::LG_A}) specs.push_back(FaultSpec::bus_fault(b.id, type));
    }
    specs.push_back(FaultSpec::sliding_fault(net.lines()[0].id, 30.0, FaultType::LLG_BC));
    const shortcircuit::ShortCircuitOptions with;
    auto without = with;
    without.include_ibr_contributions = false;
    const auto sweep = ShortCircuitSolver::run_fault_sweep(net, specs, with);
    bool inverters_matter = false;
    for (std::size_t k = 0; k < specs.size(); ++k) {
        const auto one = ShortCircuitSolver::simulate_fault(net, specs[k], with);
        VAIL_CHECK_NEAR(sweep[k].max_fault_amps, one.max_phase_fault_amps, 1e-6 * one.max_phase_fault_amps);
        VAIL_CHECK(sweep[k].spec.target_bus_id == specs[k].target_bus_id && sweep[k].fault_bus_id == one.effective_fault_bus_id);
        const Real alone = ShortCircuitSolver::simulate_fault(net, specs[k], without).max_phase_fault_amps;
        if (std::abs(alone - one.max_phase_fault_amps) > 0.01 * alone) inverters_matter = true;
    }
    VAIL_CHECK(inverters_matter);
}

} // namespace

void run_exchange_tests() {
    version_33();
    sequence_data();
    other_versions();
    round_trip(benchmarks::create_aspen_benchmark_6bus());
    round_trip(benchmarks::create_ieee14_protection_benchmark());
    equipment_text();
    waveforms();
    sweep_with_inverters();
}

} // namespace vail::tests
