#include "records.hpp"

#include <vail/edit/records.hpp>
#include <vail/io/model_io.hpp>
#include <vail/protection/coordination.hpp>
#include <vail/study/run.hpp>

#include <array>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <limits>
#include <sstream>
#include <stdexcept>

namespace vail::io {

// --- Equipment as text -----------------------------------------------------------------------------------------------

std::string EquipmentTextIO::to_text(const NetworkModel& net, const std::vector<protection::RelayGroup>& relays) {
    std::ostringstream out;
    out << std::setprecision(std::numeric_limits<Real>::max_digits10 - 2);
    out << "VAIL EQUIPMENT TEXT 1\n";
    out << "SYSTEM, " << net.base_mva() << ", " << net.frequency_hz() << "\n\n";

    out << "[BUS DATA]\n";
    for (const auto& b : net.buses()) {
        out << b.id << ", " << quoted(b.name) << ", " << b.base_kv << ", " << static_cast<int>(b.type) << ", " << b.v_mag_pu << ", " << b.v_ang_deg << "\n";
    }
    out << "[END BUS DATA]\n\n[LINE DATA]\n";
    for (const auto& l : net.lines()) {
        out << l.id << ", " << l.bus_from << ", " << l.bus_to << ", " << quoted(l.circuit_id) << ", " << quoted(l.name) << ", " << l.r1_pu << ", " << l.x1_pu << ", "
            << l.b1_pu << ", " << l.r0_pu << ", " << l.x0_pu << ", " << l.b0_pu << ", " << l.length_miles << "\n";
    }
    out << "[END LINE DATA]\n\n[MUTUAL DATA]\n";
    for (const auto& m : net.mutuals()) {
        out << m.id << ", " << m.line1_id << ", " << m.line2_id << ", " << m.rm0_pu << ", " << m.xm0_pu << "\n";
    }
    out << "[END MUTUAL DATA]\n\n[TRANSFORMER 2W DATA]\n";
    for (const auto& x : net.transformers_2w()) {
        out << x.id << ", " << x.bus_primary << ", " << x.bus_secondary << ", " << quoted(x.name) << ", " << x.r1_pu << ", " << x.x1_pu << ", " << x.r0_pu << ", "
            << x.x0_pu << ", " << static_cast<int>(x.conn_primary) << ", " << static_cast<int>(x.conn_secondary) << "\n";
    }
    out << "[END TRANSFORMER 2W DATA]\n\n[GENERATOR DATA]\n";
    for (const auto& g : net.generators()) {
        out << g.id << ", " << g.bus_id << ", " << quoted(g.name) << ", " << g.p_mw << ", " << g.q_mvar << ", " << g.xd_sub_pu << ", " << g.x2_pu << ", " << g.x0_pu << "\n";
    }
    out << "[END GENERATOR DATA]\n\n[RELAY GROUP DATA]\n";
    for (const auto& rg : relays) {
        if (rg.branch.kind != Kind::Line && rg.branch.kind != Kind::Transformer2W) continue; // the others are not in the file
        out << rg.id << ", " << quoted(rg.name) << ", " << (rg.branch.kind == Kind::Line ? "LINE" : "TRANSFORMER") << ", " << rg.branch.id << ", "
            << static_cast<int>(rg.end) + 1 << "\n";
    }
    out << "[END RELAY GROUP DATA]\n";
    return out.str();
}

SystemStudyBundle EquipmentTextIO::from_text(const std::string& text) {
    SystemStudyBundle bundle;
    std::istringstream in(text);
    std::string line, section;
    for (int at = 1; std::getline(in, line); ++at) {
        if (line.rfind("[END", 0) == 0) {
            section.clear();
            continue;
        }
        if (line.rfind("[", 0) == 0) {
            section = line.substr(1, line.find(" DATA") - 1);
            continue;
        }
        const Record r{at, split(line)};
        if (r.text(0) == "SYSTEM") bundle.network = NetworkModel(r.number(1, 100.0), r.number(2, 60.0));
        if (section.empty() || r.fields.empty()) continue;
        if (section == "BUS") {
            Bus b{};
            b.id = r.whole(0);
            b.name = r.text(1);
            b.base_kv = r.number(2);
            b.type = static_cast<BusType>(r.whole(3));
            b.v_mag_pu = r.number(4, 1.0);
            b.v_ang_deg = r.number(5);
            bundle.network.add_bus(std::move(b));
        } else if (section == "LINE") {
            TransmissionLine l{};
            l.id = r.whole(0);
            l.bus_from = r.whole(1);
            l.bus_to = r.whole(2);
            l.circuit_id = r.text(3, "1");
            l.name = r.text(4);
            l.r1_pu = l.r2_pu = r.number(5);
            l.x1_pu = l.x2_pu = r.number(6);
            l.b1_pu = l.b2_pu = r.number(7);
            l.r0_pu = r.number(8);
            l.x0_pu = r.number(9);
            l.b0_pu = r.number(10);
            l.length_miles = r.number(11, l.length_miles);
            bundle.network.add_line(std::move(l));
        } else if (section == "MUTUAL") {
            MutualCouplingPair m{};
            m.id = r.whole(0);
            m.line1_id = r.whole(1);
            m.line2_id = r.whole(2);
            m.rm0_pu = r.number(3);
            m.xm0_pu = r.number(4);
            bundle.network.add_mutual_coupling(m);
        } else if (section == "TRANSFORMER 2W") {
            Transformer2W x{};
            x.id = r.whole(0);
            x.bus_primary = r.whole(1);
            x.bus_secondary = r.whole(2);
            x.name = r.text(3);
            x.r1_pu = r.number(4);
            x.x1_pu = r.number(5);
            x.r0_pu = r.number(6);
            x.x0_pu = r.number(7);
            x.conn_primary = static_cast<WindingConnection>(r.whole(8));
            x.conn_secondary = static_cast<WindingConnection>(r.whole(9));
            bundle.network.add_transformer_2w(std::move(x));
        } else if (section == "GENERATOR") {
            Generator g{};
            g.id = r.whole(0);
            g.bus_id = r.whole(1);
            g.name = r.text(2);
            g.p_mw = r.number(3);
            g.q_mvar = r.number(4);
            g.xd_sub_pu = r.number(5);
            g.x2_pu = r.number(6);
            g.x0_pu = r.number(7);
            bundle.network.add_generator(std::move(g));
        } else if (section == "RELAY GROUP") {
            protection::RelayGroup rg{};
            rg.id = r.whole(0);
            rg.name = r.text(1);
            rg.branch = {r.text(2) == "TRANSFORMER" ? Kind::Transformer2W : Kind::Line, r.whole(3)};
            const int end = r.whole(4, 1);
            if (end < 1 || end > 6) throw std::runtime_error("Line " + std::to_string(at) + ": a relay can't be at end " + std::to_string(end) + ".");
            rg.end = static_cast<End>(end - 1);
            bundle.relay_groups.push_back(std::move(rg));
        }
    }
    edit::derive_identities(bundle);
    return bundle;
}

// --- COMTRADE ----------------------------------------------------------------------------------------------------------

namespace {

/// The bus at an end of a line or transformer, or of the winding whose neutral it is.
std::optional<int> bus_at(const NetworkModel& net, Ref branch, End end) {
    const std::size_t at = index_of(end);
    const auto of = [&](const auto& list, const auto& buses) -> std::optional<int> {
        for (const auto& item : list) {
            if (item.id != branch.id) continue;
            const auto all = buses(item);
            return at < all.size() ? std::optional(all[at]) : std::nullopt;
        }
        return std::nullopt;
    };
    switch (branch.kind) {
        case Kind::Line: return of(net.lines(), [](const auto& l) { return std::vector{l.bus_from, l.bus_to}; });
        case Kind::Transformer2W: return of(net.transformers_2w(), [](const auto& x) { return std::vector{x.bus_primary, x.bus_secondary}; });
        case Kind::Transformer3W: return of(net.transformers_3w(), [](const auto& x) { return std::vector{x.bus_primary, x.bus_secondary, x.bus_tertiary}; });
        case Kind::GroundingBank: return of(net.grounding_banks(), [](const auto& b) { return std::vector{b.bus_id}; });
        default: return std::nullopt;
    }
}

std::array<Complex, 3> voltages(const shortcircuit::FaultResult& fault, int bus) {
    for (const auto& b : fault.bus_states) {
        if (b.bus_id == bus) return {b.v_abc_kv_ln.a, b.v_abc_kv_ln.b, b.v_abc_kv_ln.c};
    }
    return {};
}

/// Commas separate the fields there, so a name can't have one.
std::string plain(std::string name) {
    for (char& c : name) {
        if (c == ',' || c == '\r' || c == '\n') c = ' ';
    }
    return name.substr(0, 64);
}

std::string date_and_time(std::chrono::system_clock::time_point at) {
    using namespace std::chrono;
    const auto exact = time_point_cast<microseconds>(at);
    const auto day = floor<days>(exact);
    const year_month_day date{day};
    const hh_mm_ss time{exact - day};
    std::ostringstream out;
    out << std::setfill('0') << std::setw(2) << static_cast<unsigned>(date.day()) << '/' << std::setw(2) << static_cast<unsigned>(date.month()) << '/' << std::setw(4)
        << static_cast<int>(date.year()) << ',' << std::setw(2) << time.hours().count() << ':' << std::setw(2) << time.minutes().count() << ':' << std::setw(2)
        << time.seconds().count() << '.' << std::setw(6) << time.subseconds().count();
    return out.str();
}

} // namespace

std::pair<std::string, std::string> ComtradeWriter::generate_comtrade_strings(
    const NetworkModel& net,
    const shortcircuit::FaultSpec& fault,
    const shortcircuit::ShortCircuitOptions& solver_options,
    Ref branch,
    End end,
    const WaveformOptions& opts) {
    using shortcircuit::FaultLocationKind;
    using shortcircuit::ShortCircuitSolver;
    const auto bus = bus_at(net, branch, end);
    if (!bus) throw std::runtime_error("There is no such end of a line or transformer.");

    // The state before the fault is that of a fault with so much impedance that nothing flows through it. An open conductor has
    // no impedance, so that state comes from a bus of its line.
    shortcircuit::FaultSpec nothing = fault;
    if (fault.location_kind == FaultLocationKind::SeriesLine) {
        const auto& lines = net.lines();
        const auto line = std::find_if(lines.begin(), lines.end(), [&](const auto& l) { return l.id == fault.target_line_id; });
        if (line == lines.end()) throw std::runtime_error("The line with the open conductor does not exist.");
        nothing = shortcircuit::FaultSpec::bus_fault(line->bus_from);
        nothing.outage_line_id = fault.outage_line_id;
    }
    nothing.use_physical_ohms = false;
    nothing.z_fault_pu = {1e9, 0.0};

    const auto during = ShortCircuitSolver::simulate_fault(net, fault, solver_options);
    const auto before = ShortCircuitSolver::simulate_fault(net, nothing, solver_options);
    if (!during.success || !before.success) throw std::runtime_error("The fault has no solution.");
    const auto i_during = protection::current_at(net, during, branch, end), i_before = protection::current_at(net, before, branch, end);
    if (!i_during && !i_before) throw std::runtime_error("No current can flow at that end, because it is open or out of service.");
    const auto phases = [](const std::optional<PhaseABC>& i) { return i ? std::array{i->a, i->b, i->c} : std::array<Complex, 3>{}; };

    struct Channel {
        Complex before, during;
        bool current{false};
        std::vector<Real> samples{};
    };
    std::array<Channel, 6> channels;
    const auto v_during = voltages(during, *bus), v_before = voltages(before, *bus);
    for (std::size_t p = 0; p < 3; ++p) {
        channels[p] = {v_before[p], v_during[p]};
        channels[p + 3] = {phases(i_before)[p], phases(i_during)[p], true};
    }

    const Real omega = 2.0 * kPi * net.frequency_hz();
    const Real rate = std::max(600.0, opts.sample_rate_hz);
    const Real starts = std::max(0.0, opts.pre_fault_sec), clears = starts + std::max(0.0, opts.fault_duration_sec);
    const auto count = static_cast<std::size_t>(std::llround((clears + std::max(0.0, opts.post_clear_sec)) * rate));
    if (count == 0) throw std::runtime_error("The recording has no length.");
    const auto time = [&](std::size_t sample) { return static_cast<Real>(sample) / rate; };
    const Real tau = during.xr_ratio / omega; // of the direct current
    const Real turn = opts.fault_inception_angle_deg * kDegToRad - (std::abs(v_before[0]) > 0.0 ? std::arg(v_before[0]) : 0.0);
    const auto wave = [&](Complex phasor, Real since) { return std::sqrt(2.0) * std::abs(phasor) * std::sin(omega * since + std::arg(phasor) + turn); };

    for (auto& c : channels) {
        // The current can't jump, so the difference at the first moment decays.
        const Real offset = c.current ? wave(c.before, 0.0) - wave(c.during, 0.0) : 0.0;
        c.samples.resize(count);
        for (std::size_t s = 0; s < count; ++s) {
            const Real since = time(s) - starts;
            if (since < 0.0) c.samples[s] = wave(c.before, since);
            else if (time(s) < clears) c.samples[s] = wave(c.during, since) + (tau > 0.0 ? offset * std::exp(-since / tau) : 0.0);
            else c.samples[s] = c.current ? 0.0 : wave(c.before, since);
        }
    }

    // Samples are whole numbers, and each channel has a factor that turns them back into kV or A.
    constexpr int kFull = 32767;
    std::array<Real, 6> factor{};
    std::ostringstream cfg;
    cfg << plain(opts.station_name) << ',' << plain(opts.device_id) << ",1999\r\n7,6A,1D\r\n";
    const std::string part = plain(study::name_of(net, branch)), place = plain(study::name_of(net, {Kind::Bus, *bus}));
    for (std::size_t c = 0; c < channels.size(); ++c) {
        Real most = 0.0;
        for (const Real v : channels[c].samples) most = std::max(most, std::abs(v));
        factor[c] = most > 1e-9 ? most / kFull : 1.0;
        const char phase = static_cast<char>('A' + c % 3);
        cfg << c + 1 << ',' << (channels[c].current ? 'I' : 'V') << phase << ',' << phase << ',' << (channels[c].current ? part : place) << ','
            << (channels[c].current ? "A" : "kV") << ',' << std::setprecision(10) << factor[c] << ",0,0," << -kFull << ',' << kFull << ",1,1,P\r\n";
    }
    cfg << "1,FAULT,," << part << ",0\r\n" << net.frequency_hz() << "\r\n1\r\n" << rate << ',' << count << "\r\n";
    cfg << date_and_time(opts.start) << "\r\n";
    cfg << date_and_time(opts.start + std::chrono::duration_cast<std::chrono::system_clock::duration>(std::chrono::duration<Real>(starts))) << "\r\n";
    cfg << "ASCII\r\n1\r\n";

    std::ostringstream dat;
    for (std::size_t s = 0; s < count; ++s) {
        dat << s + 1 << ',' << std::llround(time(s) * 1e6);
        for (std::size_t c = 0; c < channels.size(); ++c) dat << ',' << std::lround(channels[c].samples[s] / factor[c]);
        dat << ',' << (time(s) >= starts && time(s) < clears) << "\r\n";
    }
    return {cfg.str(), dat.str()};
}

bool ComtradeWriter::write_comtrade_files(
    const std::string& base_filepath_no_ext,
    const NetworkModel& net,
    const shortcircuit::FaultSpec& fault,
    const shortcircuit::ShortCircuitOptions& solver_options,
    Ref branch,
    End end,
    const WaveformOptions& opts) {
    const auto [cfg, dat] = generate_comtrade_strings(net, fault, solver_options, branch, end, opts);
    const auto write = [&](const char* extension, const std::string& text) {
        const std::string path = base_filepath_no_ext + extension;
        std::ofstream out(std::filesystem::path(std::u8string(path.begin(), path.end())), std::ios::binary);
        out << text;
        out.flush();
        return static_cast<bool>(out);
    };
    return write(".cfg", cfg) && write(".dat", dat);
}

} // namespace vail::io
