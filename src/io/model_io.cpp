#include <vail/io/model_io.hpp>

#include <cmath>
#include <fstream>
#include <iomanip>
#include <sstream>

namespace vail::io {

namespace {

std::vector<std::string> split_delim(const std::string& line, char delim) {
    std::vector<std::string> tokens;
    std::stringstream ss(line);
    std::string item;
    while (std::getline(ss, item, delim)) {
        // Trim whitespace and single quotes
        std::size_t start = 0;
        while (start < item.size() && (std::isspace(static_cast<unsigned char>(item[start])) || item[start] == '\'')) {
            ++start;
        }
        std::size_t end = item.size();
        while (end > start && (std::isspace(static_cast<unsigned char>(item[end - 1])) || item[end - 1] == '\'')) {
            --end;
        }
        tokens.push_back(item.substr(start, end - start));
    }
    return tokens;
}

} // namespace

std::string AspenDxtIO::to_dxt_string(
    const NetworkModel& net,
    const std::vector<protection::RelayGroup>& relays) {
    std::ostringstream out;
    out << std::fixed << std::setprecision(5);
    out << "$ASPEN_ONELINER_DXT_V15\n";
    out << "SYSTEM, MVA=" << net.base_mva() << ", FREQ=" << net.frequency_hz() << "\n\n";

    out << "[BUS DATA]\n";
    for (const auto& b : net.buses()) {
        out << b.id << ", '" << b.name << "', " << b.base_kv << ", "
            << static_cast<int>(b.type) << ", " << b.v_mag_pu << ", " << b.v_ang_deg << "\n";
    }
    out << "[END BUS DATA]\n\n";

    out << "[LINE DATA]\n";
    for (const auto& l : net.lines()) {
        out << l.id << ", " << l.bus_from << ", " << l.bus_to << ", '" << l.circuit_id << "', '"
            << l.name << "', " << l.r1_pu << ", " << l.x1_pu << ", " << l.b1_pu << ", "
            << l.r0_pu << ", " << l.x0_pu << ", " << l.b0_pu << ", " << l.length_miles << "\n";
    }
    out << "[END LINE DATA]\n\n";

    out << "[MUTUAL DATA]\n";
    for (const auto& m : net.mutuals()) {
        out << m.id << ", " << m.line1_id << ", " << m.line2_id << ", "
            << m.rm0_pu << ", " << m.xm0_pu << "\n";
    }
    out << "[END MUTUAL DATA]\n\n";

    out << "[TRANSFORMER 2W DATA]\n";
    for (const auto& x : net.transformers_2w()) {
        out << x.id << ", " << x.bus_primary << ", " << x.bus_secondary << ", '" << x.name << "', "
            << x.r1_pu << ", " << x.x1_pu << ", " << x.r0_pu << ", " << x.x0_pu << ", "
            << static_cast<int>(x.conn_primary) << ", " << static_cast<int>(x.conn_secondary) << "\n";
    }
    out << "[END TRANSFORMER 2W DATA]\n\n";

    out << "[GENERATOR DATA]\n";
    for (const auto& g : net.generators()) {
        out << g.id << ", " << g.bus_id << ", '" << g.name << "', " << g.p_mw << ", " << g.q_mvar << ", "
            << g.xd_sub_pu << ", " << g.x2_pu << ", " << g.x0_pu << "\n";
    }
    out << "[END GENERATOR DATA]\n\n";

    out << "[RELAY GROUP DATA]\n";
    for (const auto& rg : relays) {
        if (rg.branch.kind != Kind::Line && rg.branch.kind != Kind::Transformer2W) continue; // it has no place for these
        if (is_neutral(rg.end)) continue;
        // One ratio for each relay is all this format holds.
        const auto ratios = !rg.oc_elements.empty()      ? rg.oc_elements.front().transformers
                            : !rg.distance_zones.empty() ? rg.distance_zones.front().transformers
                                                         : protection::InstrumentTransformers{.ct_primary_amps = 0.0};
        out << rg.id << ", '" << rg.name << "', " << rg.branch.id << ", "
            << (rg.end == End::First ? 1 : 0) << ", " << ratios.ct_primary_amps << ", "
            << ratios.vt_primary_kv_ll << "\n";
    }
    out << "[END RELAY GROUP DATA]\n";
    return out.str();
}

SystemStudyBundle AspenDxtIO::from_dxt_string(const std::string& dxt_text) {
    SystemStudyBundle bundle;
    std::istringstream iss(dxt_text);
    std::string line;
    std::string section;

    while (std::getline(iss, line)) {
        if (line.empty() || line[0] == '$') continue;
        if (line.find("[BUS DATA]") != std::string::npos) { section = "BUS"; continue; }
        if (line.find("[LINE DATA]") != std::string::npos) { section = "LINE"; continue; }
        if (line.find("[MUTUAL DATA]") != std::string::npos) { section = "MUTUAL"; continue; }
        if (line.find("[TRANSFORMER 2W DATA]") != std::string::npos) { section = "XFMR2"; continue; }
        if (line.find("[GENERATOR DATA]") != std::string::npos) { section = "GEN"; continue; }
        if (line.find("[RELAY GROUP DATA]") != std::string::npos) { section = "RELAY"; continue; }
        if (line.find("[END") != std::string::npos) { section.clear(); continue; }

        const auto toks = split_delim(line, ',');
        if (section == "BUS" && toks.size() >= 6) {
            Bus b{};
            b.id = std::stoi(toks[0]);
            b.name = toks[1];
            b.base_kv = std::stod(toks[2]);
            b.type = static_cast<BusType>(std::stoi(toks[3]));
            b.v_mag_pu = std::stod(toks[4]);
            b.v_ang_deg = std::stod(toks[5]);
            bundle.network.add_bus(b);
        } else if (section == "LINE" && toks.size() >= 12) {
            TransmissionLine l{};
            l.id = std::stoi(toks[0]);
            l.bus_from = std::stoi(toks[1]);
            l.bus_to = std::stoi(toks[2]);
            l.circuit_id = toks[3];
            l.name = toks[4];
            l.r1_pu = std::stod(toks[5]);
            l.x1_pu = std::stod(toks[6]);
            l.b1_pu = std::stod(toks[7]);
            l.r2_pu = l.r1_pu; l.x2_pu = l.x1_pu; l.b2_pu = l.b1_pu;
            l.r0_pu = std::stod(toks[8]);
            l.x0_pu = std::stod(toks[9]);
            l.b0_pu = std::stod(toks[10]);
            l.length_miles = std::stod(toks[11]);
            bundle.network.add_line(l);
        } else if (section == "MUTUAL" && toks.size() >= 5) {
            MutualCouplingPair m{};
            m.id = std::stoi(toks[0]);
            m.line1_id = std::stoi(toks[1]);
            m.line2_id = std::stoi(toks[2]);
            m.rm0_pu = std::stod(toks[3]);
            m.xm0_pu = std::stod(toks[4]);
            bundle.network.add_mutual_coupling(m);
        } else if (section == "XFMR2" && toks.size() >= 10) {
            Transformer2W x{};
            x.id = std::stoi(toks[0]);
            x.bus_primary = std::stoi(toks[1]);
            x.bus_secondary = std::stoi(toks[2]);
            x.name = toks[3];
            x.r1_pu = std::stod(toks[4]);
            x.x1_pu = std::stod(toks[5]);
            x.r0_pu = std::stod(toks[6]);
            x.x0_pu = std::stod(toks[7]);
            x.conn_primary = static_cast<WindingConnection>(std::stoi(toks[8]));
            x.conn_secondary = static_cast<WindingConnection>(std::stoi(toks[9]));
            bundle.network.add_transformer_2w(x);
        } else if (section == "GEN" && toks.size() >= 8) {
            Generator g{};
            g.id = std::stoi(toks[0]);
            g.bus_id = std::stoi(toks[1]);
            g.name = toks[2];
            g.p_mw = std::stod(toks[3]);
            g.q_mvar = std::stod(toks[4]);
            g.xd_sub_pu = std::stod(toks[5]);
            g.x2_pu = std::stod(toks[6]);
            g.x0_pu = std::stod(toks[7]);
            bundle.network.add_generator(g);
        } else if (section == "RELAY" && toks.size() >= 6) {
            protection::RelayGroup rg{};
            rg.id = std::stoi(toks[0]);
            rg.name = toks[1];
            rg.branch.id = std::stoi(toks[2]);
            rg.end = std::stoi(toks[3]) != 0 ? End::First : End::Second;
            bundle.relay_groups.push_back(std::move(rg));
        }
    }
    return bundle;
}

std::string PsseRawSeqIO::to_raw_string(const NetworkModel& net) {
    std::ostringstream out;
    out << std::fixed << std::setprecision(5);
    out << "0, " << net.base_mva() << ", 33, 0, 1, " << net.frequency_hz() << " / VAIL PSS/E RAW EXPORT\n";
    out << "VAIL BENCHMARK SYSTEM\n\n";
    for (const auto& b : net.buses()) {
        const int ide = (b.type == BusType::Slack) ? 3 : ((b.type == BusType::PV) ? 2 : 1);
        out << b.id << ", '" << b.name << "', " << b.base_kv << ", " << ide << ", "
            << b.area << ", " << b.zone << ", 1, " << b.v_mag_pu << ", " << b.v_ang_deg << "\n";
    }
    out << "0 / END OF BUS DATA, BEGIN LOAD DATA\n";
    for (const auto& ld : net.loads()) {
        out << ld.bus_id << ", '1 ', 1, 1, 1, " << ld.p_mw << ", " << ld.q_mvar << ", 0.0, 0.0, 0.0, 0.0, 1\n";
    }
    out << "0 / END OF LOAD DATA, BEGIN FIXED SHUNT DATA\n";
    out << "0 / END OF FIXED SHUNT DATA, BEGIN GENERATOR DATA\n";
    for (const auto& g : net.generators()) {
        out << g.bus_id << ", '1 ', " << g.p_mw << ", " << g.q_mvar << ", "
            << g.q_max_mvar << ", " << g.q_min_mvar << ", " << g.v_set_pu << ", 0, " << g.mva_base << "\n";
    }
    out << "0 / END OF GENERATOR DATA, BEGIN BRANCH DATA\n";
    for (const auto& l : net.lines()) {
        out << l.bus_from << ", " << l.bus_to << ", '" << l.circuit_id << "', "
            << l.r1_pu << ", " << l.x1_pu << ", " << l.b1_pu << ", "
            << l.rate_a_mva << ", " << l.rate_b_mva << ", " << l.rate_c_mva << "\n";
    }
    out << "0 / END OF BRANCH DATA\nQ\n";
    return out.str();
}

std::string PsseRawSeqIO::to_seq_string(const NetworkModel& net) {
    std::ostringstream out;
    out << std::fixed << std::setprecision(5);
    out << "0, 33 / VAIL PSS/E SEQ EXPORT\n";
    for (const auto& g : net.generators()) {
        out << g.bus_id << ", '1 ', " << g.ra_pu << ", " << g.xd_sub_pu << ", "
            << g.r2_pu << ", " << g.x2_pu << ", " << g.r0_pu << ", " << g.x0_pu << "\n";
    }
    out << "0 / END OF MACHINE IMPEDANCE DATA, BEGIN ZERO SEQ BRANCH DATA\n";
    for (const auto& l : net.lines()) {
        out << l.bus_from << ", " << l.bus_to << ", '" << l.circuit_id << "', "
            << l.r0_pu << ", " << l.x0_pu << ", " << l.b0_pu << "\n";
    }
    out << "0 / END OF ZERO SEQ BRANCH DATA\nQ\n";
    return out.str();
}

NetworkModel PsseRawSeqIO::from_raw_and_seq_strings(
    const std::string& raw_text,
    const std::string& seq_text) {
    // The first line has IC, SBASE, REV, XFRRAT, NXFRAT, BASFRQ. Older files end before the frequency.
    const auto header = split_delim(raw_text.substr(0, raw_text.find_first_of("/\n")), ',');
    const auto above_zero = [&header](std::size_t at, Real otherwise) {
        const Real given = at < header.size() && !header[at].empty() ? std::stod(header[at]) : 0.0;
        return given > 0.0 ? given : otherwise;
    };
    NetworkModel net(above_zero(1, 100.0), above_zero(5, 60.0));
    std::istringstream iss(raw_text);
    std::string line;
    int line_no = 0;
    int section = 0; // 0 = bus, 1 = load, 2 = shunt, 3 = gen, 4 = branch

    while (std::getline(iss, line)) {
        ++line_no;
        if (line_no <= 3 || line.empty() || line[0] == 'Q') continue;
        if (line.find("END OF BUS DATA") != std::string::npos) { section = 1; continue; }
        if (line.find("END OF LOAD DATA") != std::string::npos) { section = 2; continue; }
        if (line.find("END OF FIXED SHUNT DATA") != std::string::npos) { section = 3; continue; }
        if (line.find("END OF GENERATOR DATA") != std::string::npos) { section = 4; continue; }
        if (line.find("END OF BRANCH DATA") != std::string::npos) { break; }

        const auto toks = split_delim(line, ',');
        if (section == 0 && toks.size() >= 9) {
            Bus b{};
            b.id = std::stoi(toks[0]);
            b.name = toks[1];
            b.base_kv = std::stod(toks[2]);
            const int ide = std::stoi(toks[3]);
            b.type = (ide == 3) ? BusType::Slack : ((ide == 2) ? BusType::PV : BusType::PQ);
            b.v_mag_pu = std::stod(toks[7]);
            b.v_ang_deg = std::stod(toks[8]);
            net.add_bus(b);
        } else if (section == 1 && toks.size() >= 7) {
            Load ld{};
            ld.bus_id = std::stoi(toks[0]);
            ld.p_mw = std::stod(toks[5]);
            ld.q_mvar = std::stod(toks[6]);
            net.add_load(ld);
        } else if (section == 3 && toks.size() >= 7) {
            Generator g{};
            g.bus_id = std::stoi(toks[0]);
            g.p_mw = std::stod(toks[2]);
            g.q_mvar = std::stod(toks[3]);
            g.q_max_mvar = std::stod(toks[4]);
            g.q_min_mvar = std::stod(toks[5]);
            g.v_set_pu = std::stod(toks[6]);
            net.add_generator(g);
        } else if (section == 4 && toks.size() >= 6) {
            TransmissionLine l{};
            l.bus_from = std::stoi(toks[0]);
            l.bus_to = std::stoi(toks[1]);
            l.circuit_id = toks[2];
            l.r1_pu = std::stod(toks[3]);
            l.x1_pu = std::stod(toks[4]);
            l.b1_pu = std::stod(toks[5]);
            l.r2_pu = l.r1_pu; l.x2_pu = l.x1_pu; l.b2_pu = l.b1_pu;
            l.r0_pu = 3.0 * l.r1_pu; l.x0_pu = 3.0 * l.x1_pu;
            net.add_line(l);
        }
    }

    // The zero-sequence impedances of the lines, where the sequence file has them
    std::istringstream seq(seq_text);
    bool in_lines = false;
    while (std::getline(seq, line)) {
        const auto begins = line.find("BEGIN");
        if (line.find("END OF") != std::string::npos) {
            const std::string next = begins == std::string::npos ? "" : line.substr(begins);
            in_lines = next.find("ZERO SEQ") != std::string::npos && next.find("BRANCH") != std::string::npos;
            continue;
        }
        const auto toks = split_delim(line, ',');
        if (!in_lines || toks.size() < 5) continue;
        const int a = std::stoi(toks[0]), b = std::stoi(toks[1]);
        for (auto& l : net.lines_mut()) {
            if (l.circuit_id != toks[2] || !((l.bus_from == a && l.bus_to == b) || (l.bus_from == b && l.bus_to == a))) continue;
            l.r0_pu = std::stod(toks[3]);
            l.x0_pu = std::stod(toks[4]);
            if (toks.size() > 5) l.b0_pu = std::stod(toks[5]);
        }
    }
    return net;
}

std::pair<std::string, std::string> ComtradeWriter::generate_comtrade_strings(
    const NetworkModel& net,
    const shortcircuit::FaultResult& fault_res,
    int monitored_branch_id,
    const WaveformOptions& opts) {
    const Real freq = net.frequency_hz();
    const Real omega = 2.0 * kPi * freq;
    const Real sample_rate = std::max(600.0, opts.sample_rate_hz);
    const Real dt = 1.0 / sample_rate;
    const Real total_time = opts.pre_fault_sec + opts.fault_duration_sec + opts.post_clear_sec;
    const int num_samples = static_cast<int>(std::round(total_time / dt));

    // Locate monitored branch & bus fault states
    PhaseABC v_fault_kv_ln{{79.67, 0.0}, phasor_deg(79.67, -120.0), phasor_deg(79.67, 120.0)};
    PhaseABC i_fault_amps{{0.0, 0.0}, {0.0, 0.0}, {0.0, 0.0}};
    Real base_kv = 138.0;

    for (const auto& br : fault_res.branch_contributions) {
        if (br.branch_id == monitored_branch_id && !br.is_transformer) { // lines and transformers have numbers of their own
            i_fault_amps = br.i_from_abc_amps;
            for (const auto& bs : fault_res.bus_states) {
                if (bs.bus_id == br.bus_from) {
                    v_fault_kv_ln = bs.v_abc_kv_ln;
                    base_kv = bs.base_kv;
                    break;
                }
            }
            break;
        }
    }

    const Real v_pre_ln_peak_kv = (base_kv * kInvSqrt3) * std::sqrt(2.0);
    const Real tau_dc = std::max(0.015, fault_res.xr_ratio / omega);
    const Real phi_inc = opts.fault_inception_angle_deg * kDegToRad;

    // 1. Build IEEE C37.118 / COMTRADE 1999 ASCII .CFG
    std::ostringstream cfg;
    cfg << opts.station_name << "," << opts.device_id << ",1999\n";
    cfg << "7,6A,1D\n";
    cfg << "1,VA,A,,kV,1.0,0.0,0.0,-32767,32767,1.0,1.0,P\n";
    cfg << "2,VB,B,,kV,1.0,0.0,0.0,-32767,32767,1.0,1.0,P\n";
    cfg << "3,VC,C,,kV,1.0,0.0,0.0,-32767,32767,1.0,1.0,P\n";
    cfg << "4,IA,A,,A,1.0,0.0,0.0,-32767,32767,1.0,1.0,P\n";
    cfg << "5,IB,B,,A,1.0,0.0,0.0,-32767,32767,1.0,1.0,P\n";
    cfg << "6,IC,C,,A,1.0,0.0,0.0,-32767,32767,1.0,1.0,P\n";
    cfg << "1,FAULT_TRIP,,,0\n";
    cfg << std::fixed << std::setprecision(1) << freq << "\n";
    cfg << "1\n";
    cfg << sample_rate << "," << num_samples << "\n";
    cfg << "13/10/2026,22:00:00.000000\n";
    cfg << "13/10/2026,22:00:00.050000\n";
    cfg << "ASCII\n";
    cfg << "1.0\n";

    // 2. Build .DAT point-on-wave samples with decaying DC offset
    std::ostringstream dat;
    dat << std::fixed << std::setprecision(4);

    const Real sqrt2 = std::sqrt(2.0);
    const Real va_f_mag = std::abs(v_fault_kv_ln.a) * sqrt2;
    const Real vb_f_mag = std::abs(v_fault_kv_ln.b) * sqrt2;
    const Real vc_f_mag = std::abs(v_fault_kv_ln.c) * sqrt2;
    const Real va_f_ang = std::arg(v_fault_kv_ln.a);
    const Real vb_f_ang = std::arg(v_fault_kv_ln.b);
    const Real vc_f_ang = std::arg(v_fault_kv_ln.c);

    const Real ia_f_mag = std::abs(i_fault_amps.a) * sqrt2;
    const Real ib_f_mag = std::abs(i_fault_amps.b) * sqrt2;
    const Real ic_f_mag = std::abs(i_fault_amps.c) * sqrt2;
    const Real ia_f_ang = std::arg(i_fault_amps.a);
    const Real ib_f_ang = std::arg(i_fault_amps.b);
    const Real ic_f_ang = std::arg(i_fault_amps.c);

    for (int s = 1; s <= num_samples; ++s) {
        const Real t = (s - 1) * dt;
        const std::uint64_t timestamp_us = static_cast<std::uint64_t>(std::llround(t * 1e6));

        Real va = 0.0, vb = 0.0, vc = 0.0;
        Real ia = 0.0, ib = 0.0, ic = 0.0;
        int dig_trip = 0;

        if (t < opts.pre_fault_sec) {
            va = v_pre_ln_peak_kv * std::sin(omega * t + phi_inc);
            vb = v_pre_ln_peak_kv * std::sin(omega * t + phi_inc - 2.0 * kPi / 3.0);
            vc = v_pre_ln_peak_kv * std::sin(omega * t + phi_inc + 2.0 * kPi / 3.0);
        } else if (t < opts.pre_fault_sec + opts.fault_duration_sec) {
            const Real tf = t - opts.pre_fault_sec;
            const Real dc_decay = std::exp(-tf / tau_dc);
            va = va_f_mag * std::sin(omega * tf + va_f_ang + phi_inc);
            vb = vb_f_mag * std::sin(omega * tf + vb_f_ang + phi_inc);
            vc = vc_f_mag * std::sin(omega * tf + vc_f_ang + phi_inc);

            ia = ia_f_mag * (std::sin(omega * tf + ia_f_ang + phi_inc) - std::sin(ia_f_ang + phi_inc) * dc_decay);
            ib = ib_f_mag * (std::sin(omega * tf + ib_f_ang + phi_inc) - std::sin(ib_f_ang + phi_inc) * dc_decay);
            ic = ic_f_mag * (std::sin(omega * tf + ic_f_ang + phi_inc) - std::sin(ic_f_ang + phi_inc) * dc_decay);
            dig_trip = 1;
        } else {
            // Post-breaker clearing
            va = v_pre_ln_peak_kv * std::sin(omega * t + phi_inc);
            vb = v_pre_ln_peak_kv * std::sin(omega * t + phi_inc - 2.0 * kPi / 3.0);
            vc = v_pre_ln_peak_kv * std::sin(omega * t + phi_inc + 2.0 * kPi / 3.0);
            dig_trip = 1;
        }

        dat << s << "," << timestamp_us << ","
            << va << "," << vb << "," << vc << ","
            << ia << "," << ib << "," << ic << "," << dig_trip << "\n";
    }

    return {cfg.str(), dat.str()};
}

bool ComtradeWriter::write_comtrade_files(
    const std::string& base_filepath_no_ext,
    const NetworkModel& net,
    const shortcircuit::FaultResult& fault_res,
    int monitored_branch_id,
    const WaveformOptions& opts) {
    const auto [cfg_str, dat_str] = generate_comtrade_strings(net, fault_res, monitored_branch_id, opts);
    std::ofstream f_cfg(base_filepath_no_ext + ".cfg");
    std::ofstream f_dat(base_filepath_no_ext + ".dat");
    if (!f_cfg || !f_dat) return false;
    f_cfg << cfg_str;
    f_dat << dat_str;
    return true;
}

} // namespace vail::io
