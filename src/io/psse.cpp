#include "records.hpp"

#include <vail/edit/records.hpp>
#include <vail/io/model_io.hpp>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <functional>
#include <iomanip>
#include <map>
#include <set>
#include <sstream>
#include <stdexcept>
#include <tuple>

/// PSS/E power flow (RAW) and sequence (SEQ) data.
namespace vail::io {

namespace {

// --- Records ---------------------------------------------------------------------------------------------------------

/// The records of a file, and the sections that they are in. A section ends with a 0, and most programs write the name of
/// the next one behind it. Without a name, the order of the version decides.
class Reader {
public:
    Reader(const std::string& text, int skip) : in_(text) {
        std::string ignored;
        for (int i = 0; i < skip; ++i) next_line(ignored);
    }

    /// The next record. False at the end of the section.
    bool next(Record& out) {
        std::string line;
        while (next_line(line)) {
            if (line.rfind("@!", 0) == 0) continue; // names of columns, from version 34 on
            out = {line_, split(line)};
            if (out.fields.empty()) continue;
            if (out.fields[0] == "Q" || out.fields[0] == "q") break;
            if (out.fields[0] != "0") return true;
            for (char& c : line) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
            const auto begins = line.find("BEGIN ");
            following_ = begins == std::string::npos ? "" : line.substr(begins + 6);
            return false;
        }
        ended_ = true;
        following_.clear();
        return false;
    }

    /// One more line of the same record. It can start with a 0.
    Record more() {
        std::string line;
        while (next_line(line)) {
            if (line.rfind("@!", 0) != 0) return {line_, split(line)};
        }
        throw std::runtime_error("The file ends in the middle of a transformer.");
    }

    [[nodiscard]] bool ended() const { return ended_; }
    [[nodiscard]] const std::string& following() const { return following_; }

private:
    bool next_line(std::string& line) {
        if (!std::getline(in_, line)) return false;
        ++line_;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        return true;
    }

    std::istringstream in_;
    int line_{0};
    bool ended_{false};
    std::string following_;
};

/// Go through a file section by section. `read` gets the name of each.
void sections(Reader& in, const std::vector<std::string>& order, const std::function<void(const std::string&)>& read) {
    std::size_t at = 0;
    std::string name = order[0];
    while (!in.ended()) {
        read(name);
        ++at;
        name = !in.following().empty() ? in.following() : at < order.size() ? order[at] : "OTHER";
    }
}

bool has(const std::string& name, const char* part) { return name.find(part) != std::string::npos; }
bool starts(const std::string& name, const char* with) { return name.rfind(with, 0) == 0; }

bool is_delta(WindingConnection c) { return c == WindingConnection::DeltaLagging || c == WindingConnection::DeltaLeading; }
bool is_grounded(WindingConnection c) { return c == WindingConnection::WyeGrounded || c == WindingConnection::Auto; }

/// Turn the bus angles so that the first side of each two-winding transformer leads the second by this much more, in
/// degrees by index. A power flow in Vail leaves out the 30 degrees of a delta winding, and one in PSS/E has them.
void turn_angles(NetworkModel& net, const std::map<std::size_t, Real>& more) {
    struct Link {
        std::size_t to;
        Real lead;
    };
    const std::size_t n = net.buses().size();
    std::vector<std::vector<Link>> links(n);
    const auto join = [&](int a, int b, Real lead) { // a leads b
        const auto i = net.bus_index(a), k = net.bus_index(b);
        if (!i || !k) return;
        links[*i].push_back({*k, -lead});
        links[*k].push_back({*i, lead});
    };
    for (const auto& l : net.lines()) {
        if (l.in_service) join(l.bus_from, l.bus_to, 0.0);
    }
    for (std::size_t i = 0; i < net.transformers_2w().size(); ++i) {
        const auto& x = net.transformers_2w()[i];
        const auto by = more.find(i);
        if (x.joined_buses().size() == 2) join(x.bus_primary, x.bus_secondary, by == more.end() ? 0.0 : by->second);
    }
    for (const auto& x : net.transformers_3w()) {
        const auto joined = x.joined_buses();
        for (std::size_t i = 1; i < joined.size(); ++i) join(joined[0], joined[i], 0.0);
    }
    // The swing bus keeps its angle.
    std::vector<std::size_t> starts_at;
    for (std::size_t i = 0; i < n; ++i) {
        if (net.buses()[i].type == BusType::Slack) starts_at.push_back(i);
    }
    for (std::size_t i = 0; i < n; ++i) starts_at.push_back(i);
    std::vector<bool> seen(n, false);
    for (const std::size_t start : starts_at) {
        if (seen[start]) continue;
        seen[start] = true;
        std::vector<Link> open{{start, 0.0}};
        while (!open.empty()) {
            const Link here = open.back();
            open.pop_back();
            net.buses_mut()[here.to].v_ang_deg += here.lead;
            for (const Link& link : links[here.to]) {
                if (seen[link.to]) continue;
                seen[link.to] = true;
                open.push_back({link.to, here.lead + link.lead});
            }
        }
    }
}

// --- From a file to the model ------------------------------------------------------------------------------------------

struct Importer {
    using Circuit = std::tuple<int, int, std::string>;

    NetworkModel net;
    std::vector<std::string> warnings;
    int version{33};
    Real base{100.0};

    std::map<std::string, int> counts; // of what a warning mentions
    std::vector<std::string> not_modeled;
    std::map<std::pair<int, std::string>, std::size_t> machines;
    std::map<Circuit, std::size_t> lines, transformers;
    std::map<std::size_t, Real> turned; // the part of a transformer's angle that its windings now account for

    [[nodiscard]] std::size_t index(int bus, int line) const {
        const auto at = net.bus_index(bus);
        if (!at) throw std::runtime_error("Line " + std::to_string(line) + ": there is no bus " + std::to_string(bus) + ".");
        return *at;
    }
    void require_bus(int bus, int line) const { (void)index(bus, line); }
    [[nodiscard]] Real kv(int bus, int line) const { return net.buses()[index(bus, line)].base_kv; }
    [[nodiscard]] std::string bus_name(int bus) const {
        const auto& given = net.buses()[*net.bus_index(bus)].name;
        return given.empty() ? std::to_string(bus) : given;
    }
    [[nodiscard]] std::string between(int a, int b, const std::string& circuit) const {
        return bus_name(a) + " - " + bus_name(b) + (circuit == "1" ? "" : " " + circuit);
    }

    // --- Power flow data

    void header(const std::string& text) {
        const Record first{1, split(text.substr(0, text.find('\n')))};
        version = first.whole(2);
        if (version == 0) throw std::runtime_error("The first line does not say which version of PSS/E the file is for.");
        if (version < 29) throw std::runtime_error("The file is for PSS/E " + std::to_string(version) + ". Vail reads version 29 and later.");
        if (version > 35) {
            warnings.push_back("The file is for PSS/E " + std::to_string(version) + ", which is newer than the versions that Vail knows. Check what it imported.");
        }
        base = first.number(1, 100.0);
        if (base <= 0.0) base = 100.0;
        const Real frequency = first.number(5, 60.0);
        net = NetworkModel(base, frequency > 0.0 ? frequency : 60.0);
    }

    void read_buses(Reader& in) {
        const bool shunts_here = version <= 30;
        for (Record r; in.next(r);) {
            if (net.buses().empty() && r.fields[0].find_first_not_of("0123456789") != std::string::npos) continue; // options of the whole system
            Bus b{};
            b.id = r.whole(0);
            b.name = r.text(1);
            b.base_kv = r.number(2);
            const int type = r.whole(3, 1);
            b.type = type == 4 ? BusType::Isolated : type == 3 ? BusType::Slack : type == 2 ? BusType::PV : BusType::PQ;
            b.area = r.whole(shunts_here ? 6 : 4, 1);
            b.zone = r.whole(shunts_here ? 7 : 5, 1);
            b.v_mag_pu = r.number(shunts_here ? 8 : 7, 1.0);
            b.v_ang_deg = r.number(shunts_here ? 9 : 8);
            if (!shunts_here) {
                const Real high = r.number(9, 1.1), low = r.number(10, 0.9);
                if (high > low && low > 0.0) {
                    b.v_max_pu = high;
                    b.v_min_pu = low;
                }
            }
            const int id = b.id;
            net.add_bus(std::move(b));
            if (shunts_here) add_shunt(id, r.number(4), r.number(5), true, "Shunt");
        }
    }

    /// The numbers of these records only count them, so a line more would change all that follow. The buses and the circuit stay.
    static std::string place(const char* what, int from, int to, const std::string& circuit) {
        return what + ("-" + std::to_string(from)) + "/" + std::to_string(to) + "/" + circuit;
    }

    void add_shunt(int bus, Real mw, Real mvar, bool in_service, const std::string& name) {
        if (mw == 0.0 && mvar == 0.0) return;
        Shunt s{};
        s.id = static_cast<int>(net.shunts().size()) + 1;
        s.name = name;
        s.bus_id = bus;
        s.g_mw = mw;
        s.b_mvar = mvar;
        s.in_service = in_service;
        s.uid.text = "shunt-" + std::to_string(bus) + "/" + name;
        net.add_shunt(std::move(s));
    }

    void read_loads(Reader& in) {
        for (Record r; in.next(r);) {
            const int bus = r.whole(0);
            require_bus(bus, r.line);
            // Constant power, current, and impedance each have MW and Mvar of their own, so each becomes a load of its own.
            // The Mvar of the impedance count the other way.
            for (std::size_t part = 0; part < 3; ++part) {
                Load ld{};
                ld.p_mw = r.number(5 + 2 * part);
                ld.q_mvar = r.number(6 + 2 * part) * (part == 2 ? -1.0 : 1.0);
                if (ld.p_mw == 0.0 && ld.q_mvar == 0.0) continue;
                ld.id = static_cast<int>(net.loads().size()) + 1;
                ld.bus_id = bus;
                ld.name = bus_name(bus) + " load " + r.text(1, "1");
                ld.zip_p_frac = part == 0 ? 1.0 : 0.0;
                ld.zip_i_frac = part == 1 ? 1.0 : 0.0;
                ld.zip_z_frac = part == 2 ? 1.0 : 0.0;
                ld.in_service = r.whole(2, 1) != 0;
                ld.uid.text = "load-" + std::to_string(bus) + "/" + r.text(1, "1") + "/" + std::to_string(part);
                net.add_load(std::move(ld));
            }
        }
    }

    void read_fixed_shunts(Reader& in) {
        for (Record r; in.next(r);) {
            require_bus(r.whole(0), r.line);
            add_shunt(r.whole(0), r.number(3), r.number(4), r.whole(2, 1) != 0, "Shunt " + r.text(1, "1"));
        }
    }

    void read_switched_shunts(Reader& in) {
        const std::size_t status = version >= 35 ? 4 : 3;
        const std::size_t now = version >= 35 ? 11 : version >= 32 ? 9 : 7;
        for (Record r; in.next(r);) {
            require_bus(r.whole(0), r.line);
            add_shunt(r.whole(0), 0.0, r.number(now), version < 32 || r.whole(status, 1) != 0, "Switched shunt");
            ++counts["switched"];
        }
    }

    void read_generators(Reader& in) {
        const std::size_t more = version >= 35 ? 1 : 0; // a node number behind the controlled bus
        for (Record r; in.next(r);) {
            const int bus = r.whole(0);
            require_bus(bus, r.line);
            Generator g{};
            g.id = static_cast<int>(net.generators().size()) + 1;
            g.bus_id = bus;
            g.name = bus_name(bus) + " " + r.text(1, "1");
            g.p_mw = r.number(2);
            g.q_mvar = r.number(3);
            g.q_max_mvar = r.number(4, 9999.0);
            g.q_min_mvar = r.number(5, -9999.0);
            g.v_set_pu = r.number(6, 1.0);
            if (const int held = r.whole(7); held != 0 && held != bus) ++counts["remote"];
            g.mva_base = r.number(8 + more, base);
            if (g.mva_base <= 0.0) g.mva_base = base;
            const Real to_system = base / g.mva_base;
            g.ra_pu = g.r2_pu = r.number(9 + more) * to_system;
            g.xd_sub_pu = g.x2_pu = r.number(10 + more, 1.0) * to_system;
            if (r.number(11 + more) != 0.0 || r.number(12 + more) != 0.0) ++counts["step-up"];
            g.in_service = r.whole(14 + more, 1) != 0;
            g.uid.text = "generator-" + std::to_string(bus) + "/" + r.text(1, "1");
            machines[{bus, r.text(1, "1")}] = net.generators().size();
            net.add_generator(std::move(g));
        }
    }

    void read_branches(Reader& in) {
        const std::size_t rates = version >= 34 ? 7 : 6;   // a name comes before them from version 34 on
        const std::size_t behind = version >= 34 ? 19 : 9; // and there are 12 of them
        for (Record r; in.next(r);) {
            TransmissionLine l{};
            l.id = static_cast<int>(net.lines().size()) + 1;
            l.bus_from = r.whole(0);
            l.bus_to = std::abs(r.whole(1)); // a minus marks the metered end in old files
            require_bus(l.bus_from, r.line);
            require_bus(l.bus_to, r.line);
            l.circuit_id = r.text(2, "1");
            l.name = version >= 34 && !r.text(6).empty() ? r.text(6) : between(l.bus_from, l.bus_to, l.circuit_id);
            l.uid.text = place("line", l.bus_from, l.bus_to, l.circuit_id);
            l.r1_pu = l.r2_pu = r.number(3);
            l.x1_pu = l.x2_pu = r.number(4);
            l.b1_pu = l.b2_pu = r.number(5);
            // A common guess for overhead lines, until sequence data says more
            l.r0_pu = 3.0 * l.r1_pu;
            l.x0_pu = 3.0 * l.x1_pu;
            l.rate_a_mva = r.number(rates);
            l.rate_b_mva = r.number(rates + 1);
            l.rate_c_mva = r.number(rates + 2);
            l.in_service = r.whole(behind + 4, 1) != 0;
            if (const Real length = r.number(behind + (version >= 31 ? 6 : 5)); length > 0.0) l.length_miles = length;
            for (const int end : {0, 1}) {
                const std::size_t at = behind + static_cast<std::size_t>(2 * end);
                if (r.number(at) == 0.0 && r.number(at + 1) == 0.0) continue;
                add_shunt(end == 0 ? l.bus_from : l.bus_to, r.number(at) * base, r.number(at + 1) * base, l.in_service, l.name);
                ++counts["line shunt"];
            }
            lines[{l.bus_from, l.bus_to, l.circuit_id}] = net.lines().size();
            net.add_line(std::move(l));
        }
    }

    /// Two windings against each other, in per unit on the base of the system.
    [[nodiscard]] Complex leakage(const Record& r, std::size_t at, int units) const {
        Real re = r.number(at), x = r.number(at + 1);
        const Real mva = r.number(at + 2, base);
        if (units == 3) { // the loss at full load in watts, and the size of the impedance
            re = mva > 0.0 ? re * 1e-6 / mva : 0.0;
            x = std::copysign(std::sqrt(std::max(0.0, x * x - re * re)), x);
        }
        // The impedance is between two ideal ratios, there as in Vail, so only the power base changes.
        return Complex{re, x} * (units == 1 || mva <= 0.0 ? 1.0 : base / mva);
    }

    /// A ratio, or a limit of one, in per unit of the bus voltage.
    [[nodiscard]] static Real ratio(Real given, int units, Real nominal_kv, Real bus_kv) {
        if (bus_kv <= 0.0) return units == 1 ? given : 1.0;
        if (units == 2) return given / bus_kv;
        if (units == 3 && nominal_kv > 0.0) return given * nominal_kv / bus_kv;
        return given;
    }

    void read_transformers(Reader& in) {
        const std::size_t control = version >= 34 ? 15 : 6; // behind the ratings
        const std::size_t range = control + (version >= 35 ? 3 : 2);
        for (Record r; in.next(r);) {
            const int a = r.whole(0), b = r.whole(1), c = r.whole(2);
            const std::string circuit = r.text(3, "1");
            const int cw = r.whole(4, 1), cz = r.whole(5, 1), cm = r.whole(6, 1), status = r.whole(11, 1);
            const Real kv_a = kv(a, r.line), kv_b = kv(b, r.line), kv_c = c == 0 ? 0.0 : kv(c, r.line);
            const std::string name = r.text(10, between(a, b, circuit));
            const Record z = in.more(), w1 = in.more(), w2 = in.more();
            if (c == 0) {
                Transformer2W x{};
                x.id = static_cast<int>(net.transformers_2w().size()) + 1;
                x.name = name;
                x.circuit_id = circuit;
                x.bus_primary = a;
                x.bus_secondary = b;
                x.uid.text = place("transformer", a, b, circuit);
                const Complex z1 = leakage(z, 0, cz);
                x.r1_pu = x.r0_pu = z1.real();
                x.x1_pu = x.x0_pu = z1.imag();
                const Real nominal = w1.number(1);
                x.tap_primary_pu = ratio(w1.number(0, 1.0), cw, nominal, kv_a);
                x.tap_secondary_pu = ratio(w2.number(0, 1.0), cw, w2.number(1), kv_b);
                x.phase_shift_deg = w1.number(2);
                x.rate_a_mva = w1.number(3);
                const Real mva = z.number(2, base);
                if (mva > 0.0) x.mva_base = mva;

                // The magnetizing branch is at the first bus there, and behind the first ratio in Vail.
                Real g = r.number(7), bm = r.number(8);
                if (cm == 2) { // the loss without load in watts, and the exciting current on the base of the windings
                    const Real square = nominal > 0.0 && kv_a > 0.0 ? kv_a * kv_a / (nominal * nominal) : 1.0;
                    const Real whole = std::abs(bm) * mva / base * square;
                    g = g * 1e-6 / base * square;
                    bm = -std::sqrt(std::max(0.0, whole * whole - g * g));
                }
                x.g_mag_pu = g * x.tap_primary_pu * x.tap_primary_pu;
                x.b_mag_pu = bm * x.tap_primary_pu * x.tap_primary_pu;

                const int mode = w1.whole(control), controlled = std::abs(w1.whole(control + 1));
                if (mode == 1 && controlled != 0 && net.bus_index(controlled)) {
                    const Real most = ratio(w1.number(range, 1.1), cw, nominal, kv_a), least = ratio(w1.number(range + 1, 0.9), cw, nominal, kv_a);
                    const Real high = w1.number(range + 2, 1.1), low = w1.number(range + 3, 0.9);
                    const int positions = w1.whole(range + 4, 33);
                    if (most > least && high > low && positions > 1) {
                        x.ultc_enabled = true;
                        x.controlled_bus = controlled;
                        x.tap_max_pu = most;
                        x.tap_min_pu = least;
                        x.tap_step_pu = (most - least) / (positions - 1);
                        x.v_target_pu = (high + low) / 2.0;
                        x.v_deadband_pu = (high - low) / 2.0;
                    }
                } else if (mode > 1) {
                    ++counts["flow control"];
                }
                if (w1.whole(range + 5) != 0) ++counts["impedance table"];
                x.in_service = status != 0;
                transformers[{a, b, circuit}] = net.transformers_2w().size();
                net.add_transformer_2w(std::move(x));
                continue;
            }
            const Record w3 = in.more();
            Transformer3W x{};
            x.id = static_cast<int>(net.transformers_3w().size()) + 1;
            x.name = name;
            x.bus_primary = a;
            x.bus_secondary = b;
            x.bus_tertiary = c;
            x.uid.text = place("transformer3", a, b, circuit) + "/" + std::to_string(c);
            const Complex ab = leakage(z, 0, cz), bc = leakage(z, 3, cz), ca = leakage(z, 6, cz);
            x.z1_p_pu = x.z0_p_pu = (ab + ca - bc) / 2.0;
            x.z1_s_pu = x.z0_s_pu = (ab + bc - ca) / 2.0;
            x.z1_t_pu = x.z0_t_pu = (bc + ca - ab) / 2.0;
            x.tap_primary_pu = ratio(w1.number(0, 1.0), cw, w1.number(1), kv_a);
            x.tap_secondary_pu = ratio(w2.number(0, 1.0), cw, w2.number(1), kv_b);
            x.tap_tertiary_pu = ratio(w3.number(0, 1.0), cw, w3.number(1), kv_c);
            x.in_service = status != 0;
            x.breaker_primary_closed = status != 4;
            x.breaker_secondary_closed = status != 2;
            x.breaker_tertiary_closed = status != 3;
            if (w1.number(2) != 0.0 || w2.number(2) != 0.0 || w3.number(2) != 0.0) ++counts["three-winding angle"];
            if (r.number(7) != 0.0 || r.number(8) != 0.0) ++counts["three-winding magnetizing"];
            net.add_transformer_3w(std::move(x));
        }
    }

    void raw(const std::string& text) {
        header(text);
        std::vector<std::string> order{"BUS", "LOAD"};
        if (version >= 31) order.push_back("FIXED SHUNT");
        order.insert(order.end(), {"GENERATOR", "BRANCH"});
        if (version >= 34) order.push_back("SYSTEM SWITCHING DEVICE");
        order.insert(order.end(), {"TRANSFORMER", "AREA", "TWO-TERMINAL DC", "VSC DC"});
        if (version <= 30) order.push_back("SWITCHED SHUNT");
        order.insert(order.end(), {"IMPEDANCE CORRECTION", "MULTI-TERMINAL DC", "MULTI-SECTION LINE", "ZONE", "INTER-AREA TRANSFER", "OWNER", "FACTS DEVICE"});
        if (version >= 31) order.push_back("SWITCHED SHUNT");
        if (version >= 32) order.push_back("GNE DEVICE");
        if (version >= 33) order.push_back("INDUCTION MACHINE");

        Reader in(text, 3);
        sections(in, order, [&](const std::string& name) {
            if (starts(name, "BUS")) return read_buses(in);
            if (starts(name, "LOAD")) return read_loads(in);
            if (has(name, "FIXED SHUNT")) return read_fixed_shunts(in);
            if (has(name, "SWITCHED SHUNT")) return read_switched_shunts(in);
            if (starts(name, "GENERATOR")) return read_generators(in);
            if (starts(name, "BRANCH") || has(name, "TRANSFORMER BRANCH")) return read_branches(in);
            if (starts(name, "TRANSFORMER")) return read_transformers(in);
            int records = 0;
            for (Record r; in.next(r);) ++records;
            if (records == 0) return;
            static const std::vector<std::pair<const char*, const char*>> lost{
                {"SWITCHING DEVICE", "switches between buses"}, {"DC", "direct current lines"}, {"FACTS", "FACTS devices"},
                {"INDUCTION", "induction machines"}, {"GNE", "GNE devices"}};
            for (const auto& [part, called] : lost) {
                if (!has(name, part)) continue;
                if (std::find(not_modeled.begin(), not_modeled.end(), called) == not_modeled.end()) not_modeled.emplace_back(called);
                break;
            }
        });
        if (net.buses().empty()) throw std::runtime_error("The file has no buses.");
    }

    // --- Sequence data

    template <typename F>
    void each_machine(Reader& in, const F& use) {
        for (Record r; in.next(r);) {
            const auto at = machines.find({r.whole(0), r.text(1, "1")});
            if (at == machines.end()) {
                ++counts["unknown in sequence data"];
                continue;
            }
            auto& g = net.generators_mut()[at->second];
            use(g, r, base / g.mva_base);
        }
    }

    /// The line between two buses, and whether the record has its ends the other way around.
    std::pair<TransmissionLine*, bool> line(int a, int b, const std::string& circuit) {
        for (const bool around : {false, true}) {
            const auto at = lines.find(around ? Circuit{b, a, circuit} : Circuit{a, b, circuit});
            if (at != lines.end()) return {&net.lines_mut()[at->second], around};
        }
        ++counts["unknown in sequence data"];
        return {nullptr, false};
    }

    void zero_sequence_lines(Reader& in) {
        for (Record r; in.next(r);) {
            auto* l = line(r.whole(0), std::abs(r.whole(1)), r.text(2, "1")).first;
            if (!l) continue;
            l->r0_pu = r.number(3);
            l->x0_pu = r.number(4);
            l->b0_pu = r.number(5);
            ++counts["lines with zero sequence"];
        }
    }

    void read_mutuals(Reader& in) {
        for (Record r; in.next(r);) {
            const auto one = line(r.whole(0), std::abs(r.whole(1)), r.text(2, "1"));
            const auto two = line(r.whole(3), std::abs(r.whole(4)), r.text(5, "1"));
            if (!one.first || !two.first) continue;
            MutualCouplingPair m{};
            m.id = static_cast<int>(net.mutuals().size()) + 1;
            m.line1_id = one.first->id;
            m.line2_id = two.first->id;
            const Real sign = one.second == two.second ? 1.0 : -1.0;
            m.rm0_pu = sign * r.number(6);
            m.xm0_pu = sign * r.number(7);
            const auto part = [&r](std::size_t at, bool around, Real& from, Real& to) {
                const Real first = 100.0 * r.number(at), last = 100.0 * r.number(at + 1, 1.0);
                from = around ? 100.0 - last : first;
                to = around ? 100.0 - first : last;
            };
            part(8, one.second, m.from_pct_1, m.to_pct_1);
            part(10, two.second, m.from_pct_2, m.to_pct_2);
            if (m.from_pct_1 > 0.0 || m.to_pct_1 < 100.0 || m.from_pct_2 > 0.0 || m.to_pct_2 < 100.0) ++counts["part of a line"];
            net.add_mutual_coupling(m);
        }
    }

    void zero_sequence_transformers(Reader& in, int seq_version) {
        const std::size_t code_at = seq_version >= 33 ? 6 : 4; // two codes for units come before it from version 33 on
        for (Record r; in.next(r);) {
            ++counts["transformers with zero sequence"];
            if (r.whole(2) != 0) continue; // three windings
            const std::string circuit = r.text(3, "1");
            auto at = transformers.find({r.whole(0), r.whole(1), circuit});
            const bool around = at == transformers.end();
            if (around) at = transformers.find({r.whole(1), r.whole(0), circuit});
            if (at == transformers.end()) {
                ++counts["unknown in sequence data"];
                continue;
            }
            auto& x = net.transformers_2w_mut()[at->second];
            int code = r.whole(code_at);
            if (around && (code == 2 || code == 3)) code = 5 - code;
            if (code < 1 || code > 4) {
                ++counts["connection code"];
                continue;
            }
            if (r.number(code_at + 1) != 0.0 || r.number(code_at + 2) != 0.0) ++counts["neutral of a transformer"];
            if (const Complex z{r.number(code_at + 3), r.number(code_at + 4)}; std::abs(z) > 0.0) {
                if (seq_version >= 33 && r.whole(4, 1) != 1) {
                    ++counts["zero sequence units"];
                } else {
                    x.r0_pu = z.real();
                    x.x0_pu = z.imag();
                }
            }
            if (code == 1) continue; // both grounded, as it already is
            if (code == 4) {         // no path for zero sequence at either side
                x.conn_primary = x.conn_secondary = WindingConnection::DeltaLagging;
                continue;
            }
            auto& delta = code == 2 ? x.conn_secondary : x.conn_primary;
            delta = WindingConnection::DeltaLagging;
            const Real angle = x.phase_shift_deg;
            if (std::abs(angle) < 15.0) continue; // the file leaves out the 30 degrees of the windings
            const Real lagging = NetworkModel::connection_shift_deg(x);
            if (std::abs(angle - lagging) > std::abs(angle + lagging)) delta = WindingConnection::DeltaLeading;
            const Real shift = NetworkModel::connection_shift_deg(x);
            x.phase_shift_deg = angle - shift;
            turned[at->second] = -shift;
        }
    }

    void sequence(const std::string& text) {
        const Record first{1, split(text.substr(0, text.find('\n')))};
        const int seq_version = first.whole(1) > 0 ? first.whole(1) : version;
        const std::vector<std::string> order{"POSITIVE SEQ. MACHINE", "NEGATIVE SEQ. MACHINE", "ZERO SEQ. MACHINE", "NEGATIVE SEQ. SHUNT",
                                             "ZERO SEQ. SHUNT", "ZERO SEQ. BRANCH", "ZERO SEQ. MUTUAL", "ZERO SEQ. TRANSFORMER"};
        Reader in(text, 1);
        sections(in, order, [&](const std::string& name) {
            const bool machine = (has(name, "MACHINE") || has(name, "GENERATOR")) && !has(name, "INDUCTION");
            if (machine && has(name, "POSITIVE")) {
                return each_machine(in, [this](Generator& g, const Record& r, Real k) {
                    g.ra_pu = r.number(2) * k;
                    g.xd_sub_pu = r.number(3) * k;
                    if (r.number(4) > 0.0) g.xd_tran_pu = r.number(4) * k;
                    if (r.number(5) > 0.0) g.xd_sync_pu = r.number(5) * k;
                    ++counts["machines with sequence data"];
                });
            }
            if (machine && has(name, "NEGATIVE")) {
                return each_machine(in, [](Generator& g, const Record& r, Real k) {
                    g.r2_pu = r.number(2) * k;
                    g.x2_pu = r.number(3) * k;
                });
            }
            if (machine && has(name, "ZERO")) {
                return each_machine(in, [this](Generator& g, const Record& r, Real k) {
                    g.r0_pu = r.number(2) * k;
                    g.x0_pu = r.number(3) * k;
                    g.grounded = g.r0_pu != 0.0 || g.x0_pu != 0.0;
                    if (!g.grounded) ++counts["ungrounded"];
                    if (r.number(5) != 0.0 || r.number(6) != 0.0) ++counts["neutral of a machine"];
                });
            }
            if (has(name, "MUTUAL")) return read_mutuals(in);
            if (has(name, "BRANCH")) return zero_sequence_lines(in);
            if (has(name, "TRANSFORMER")) return zero_sequence_transformers(in, seq_version);
            int records = 0;
            for (Record r; in.next(r);) ++records;
            if (records > 0) ++counts["other sequence data"];
        });
        if (!turned.empty()) turn_angles(net, turned);
    }

    // --- What to tell the user

    void tell(bool with_sequence) {
        const auto count = [this](const char* what) {
            const auto at = counts.find(what);
            return at == counts.end() ? 0 : at->second;
        };
        const auto say = [&](const char* what, const std::string& text) {
            if (const int n = count(what); n > 0) warnings.push_back(text + " (" + std::to_string(n) + ").");
        };
        if (!not_modeled.empty()) {
            std::string list;
            for (std::size_t i = 0; i < not_modeled.size(); ++i) list += (i == 0 ? "" : i + 1 == not_modeled.size() ? " and " : ", ") + not_modeled[i];
            warnings.push_back("Not imported, because Vail has no model for them: " + list + ".");
        }
        say("switched", "Switched shunts stay at their present step");
        say("remote", "Generators that hold the voltage of another bus now hold that of their own");
        say("step-up", "Generators with a step-up transformer in their own record lose it");
        say("line shunt", "Shunts at the ends of lines are now shunts at the bus, and stay when the line goes out");
        say("flow control", "Transformers that control a flow stay at their present angle and tap");
        say("impedance table", "Transformers whose impedance depends on the tap keep the present one");
        const auto threes = net.transformers_3w().size();
        if (threes > 0) warnings.push_back("Three-winding transformers have no ratings in Vail, and their taps are fixed (" + std::to_string(threes) + ").");
        say("three-winding angle", "Phase angles of three-winding transformers are left out");
        say("three-winding magnetizing", "Three-winding transformers lose their magnetizing branch");

        if (!with_sequence) {
            warnings.push_back("Without sequence data, ground faults are guesses. Lines have three times their positive-sequence impedance in zero sequence, "
                               "generators have a typical one, and the windings of transformers count as grounded wye. Enter the real data first.");
            return;
        }
        const auto missing = [&](std::size_t all, const char* with, const std::string& text) {
            const auto got = static_cast<std::size_t>(count(with));
            if (got < all) warnings.push_back(text + " (" + std::to_string(all - got) + ").");
        };
        missing(net.generators().size(), "machines with sequence data", "Generators without sequence data keep the impedance of the power flow file");
        missing(net.lines().size(), "lines with zero sequence", "Lines without zero-sequence data have three times their positive-sequence impedance");
        if (count("transformers with zero sequence") > 0) {
            warnings.push_back("Compare the windings and zero-sequence impedances of the transformers with PSS/E. Vail could not be checked against its manual there.");
        }
        missing(net.transformers_2w().size() + threes, "transformers with zero sequence", "Transformers without zero-sequence data count as grounded wye at both sides");
        say("part of a line", "Lines that are coupled over a part of their length count as coupled evenly over all of it");
        say("connection code", "Transformers with a connection that Vail does not know count as grounded wye at both sides");
        say("zero sequence units", "Transformers whose zero-sequence impedance is not on the system base keep their positive-sequence one");
        if (threes > 0) warnings.push_back("Three-winding transformers count as grounded wye, grounded wye, and delta, with their positive-sequence impedances (" + std::to_string(threes) + ").");
        say("neutral of a transformer", "Neutral impedances of transformers are left out, so ground faults come out too high");
        say("neutral of a machine", "Neutral impedances of generators are left out, so ground faults come out too high");
        say("ungrounded", "Generators with a zero-sequence impedance of 0 count as ungrounded");
        say("other sequence data", "Sections of the sequence data that Vail does not read, such as those for shunts");
        say("unknown in sequence data", "Records of the sequence data that belong to nothing in the power flow file");
    }
};

// --- From the model to a file --------------------------------------------------------------------------------------------

/// Each machine of a bus needs an identifier of its own.
std::vector<std::string> machine_ids(const NetworkModel& net) {
    std::map<int, int> seen;
    std::vector<std::string> out;
    for (const auto& g : net.generators()) out.push_back(std::to_string(++seen[g.bus_id]));
    return out;
}

/// So does each branch between the same two buses.
std::vector<std::string> transformer_circuits(const NetworkModel& net) {
    std::set<std::tuple<int, int, std::string>> used;
    for (const auto& l : net.lines()) used.insert({std::min(l.bus_from, l.bus_to), std::max(l.bus_from, l.bus_to), l.circuit_id});
    std::vector<std::string> out;
    for (const auto& x : net.transformers_2w()) {
        const int a = std::min(x.bus_primary, x.bus_secondary), b = std::max(x.bus_primary, x.bus_secondary);
        std::string id = x.circuit_id;
        for (int n = 1; !used.insert({a, b, id}).second; ++n) id = std::to_string(n);
        out.push_back(id);
    }
    return out;
}

} // namespace

std::string PsseRawSeqIO::to_raw_string(const NetworkModel& given) {
    NetworkModel net = given;
    std::map<std::size_t, Real> windings;
    for (std::size_t i = 0; i < net.transformers_2w().size(); ++i) windings[i] = NetworkModel::connection_shift_deg(net.transformers_2w()[i]);
    turn_angles(net, windings);

    std::ostringstream out;
    out << std::setprecision(12);
    out << "0, " << net.base_mva() << ", 33, 0, 1, " << net.frequency_hz() << " / Written by Vail\n\n\n";
    for (const auto& b : net.buses()) {
        const int type = b.type == BusType::Isolated ? 4 : b.type == BusType::Slack ? 3 : b.type == BusType::PV ? 2 : 1;
        out << b.id << ", " << quoted(b.name) << ", " << b.base_kv << ", " << type << ", " << b.area << ", " << b.zone << ", 1, " << b.v_mag_pu << ", "
            << b.v_ang_deg << ", " << b.v_max_pu << ", " << b.v_min_pu << ", " << b.v_max_pu << ", " << b.v_min_pu << "\n";
    }
    out << "0 / END OF BUS DATA, BEGIN LOAD DATA\n";
    std::map<int, int> loads_at;
    for (const auto& ld : net.loads()) {
        out << ld.bus_id << ", '" << ++loads_at[ld.bus_id] << "', " << ld.in_service << ", 1, 1, " << ld.p_mw * ld.zip_p_frac << ", " << ld.q_mvar * ld.zip_p_frac << ", "
            << ld.p_mw * ld.zip_i_frac << ", " << ld.q_mvar * ld.zip_i_frac << ", " << ld.p_mw * ld.zip_z_frac << ", " << -ld.q_mvar * ld.zip_z_frac << ", 1, 1, 0\n";
    }
    out << "0 / END OF LOAD DATA, BEGIN FIXED SHUNT DATA\n";
    std::map<int, int> shunts_at;
    for (const auto& s : net.shunts()) {
        out << s.bus_id << ", '" << ++shunts_at[s.bus_id] << "', " << s.in_service << ", " << s.g_mw << ", " << s.b_mvar << "\n";
    }
    out << "0 / END OF FIXED SHUNT DATA, BEGIN GENERATOR DATA\n";
    const auto ids = machine_ids(net);
    for (std::size_t i = 0; i < ids.size(); ++i) {
        const auto& g = net.generators()[i];
        const Real to_machine = g.mva_base / net.base_mva();
        out << g.bus_id << ", '" << ids[i] << "', " << g.p_mw << ", " << g.q_mvar << ", " << g.q_max_mvar << ", " << g.q_min_mvar << ", " << g.v_set_pu << ", 0, "
            << g.mva_base << ", " << g.ra_pu * to_machine << ", " << g.xd_sub_pu * to_machine << ", 0, 0, 1, " << g.in_service << ", 100, 9999, -9999, 1, 1\n";
    }
    out << "0 / END OF GENERATOR DATA, BEGIN BRANCH DATA\n";
    for (const auto& l : net.lines()) {
        const bool closed = l.in_service && l.breaker_from_closed[0] && l.breaker_to_closed[0];
        out << l.bus_from << ", " << l.bus_to << ", " << quoted(l.circuit_id) << ", " << l.r1_pu << ", " << l.x1_pu << ", " << l.b1_pu << ", " << l.rate_a_mva << ", "
            << l.rate_b_mva << ", " << l.rate_c_mva << ", 0, 0, 0, 0, " << closed << ", 1, " << l.length_miles << ", 1, 1\n";
    }
    out << "0 / END OF BRANCH DATA, BEGIN TRANSFORMER DATA\n";
    const auto circuits = transformer_circuits(net);
    for (std::size_t i = 0; i < circuits.size(); ++i) {
        const auto& x = net.transformers_2w()[i];
        const Real square = x.tap_primary_pu * x.tap_primary_pu;
        out << x.bus_primary << ", " << x.bus_secondary << ", 0, " << quoted(circuits[i]) << ", 1, 1, 1, " << x.g_mag_pu / square << ", " << x.b_mag_pu / square << ", 2, "
            << quoted(x.name) << ", " << (x.joined_buses().size() == 2) << ", 1, 1\n";
        out << x.r1_pu << ", " << x.x1_pu << ", " << x.mva_base << "\n";
        out << x.tap_primary_pu << ", 0, " << NetworkModel::xfmr2w_shift_deg(x) << ", " << x.rate_a_mva << ", 0, 0, ";
        if (x.ultc_enabled && x.tap_step_pu > 0.0) {
            out << "1, " << (x.controlled_bus != 0 ? x.controlled_bus : x.bus_secondary) << ", " << x.tap_max_pu << ", " << x.tap_min_pu << ", "
                << x.v_target_pu + x.v_deadband_pu << ", " << x.v_target_pu - x.v_deadband_pu << ", "
                << std::lround((x.tap_max_pu - x.tap_min_pu) / x.tap_step_pu) + 1;
        } else {
            out << "0, 0, 1.1, 0.9, 1.1, 0.9, 33";
        }
        out << ", 0, 0, 0, 0\n" << x.tap_secondary_pu << ", 0\n";
    }
    for (const auto& x : net.transformers_3w()) {
        const int open = !x.breaker_primary_closed + !x.breaker_secondary_closed + !x.breaker_tertiary_closed;
        const int status = !x.in_service || open > 1 ? 0 : !x.breaker_primary_closed ? 4 : !x.breaker_secondary_closed ? 2 : !x.breaker_tertiary_closed ? 3 : 1;
        out << x.bus_primary << ", " << x.bus_secondary << ", " << x.bus_tertiary << ", '1', 1, 1, 1, 0, 0, 2, " << quoted(x.name) << ", " << status << ", 1, 1\n";
        for (const Complex z : {x.z1_p_pu + x.z1_s_pu, x.z1_s_pu + x.z1_t_pu, x.z1_t_pu + x.z1_p_pu}) {
            out << z.real() << ", " << z.imag() << ", " << net.base_mva() << ", ";
        }
        out << "1, 0\n";
        for (const Real tap : {x.tap_primary_pu, x.tap_secondary_pu, x.tap_tertiary_pu}) out << tap << ", 0, 0, 0, 0, 0, 0, 0, 1.1, 0.9, 1.1, 0.9, 33, 0, 0, 0, 0\n";
    }
    out << "0 / END OF TRANSFORMER DATA, BEGIN AREA DATA\n";
    const std::vector<std::string> empty{"AREA", "TWO-TERMINAL DC", "VSC DC LINE", "IMPEDANCE CORRECTION", "MULTI-TERMINAL DC", "MULTI-SECTION LINE", "ZONE",
                                         "INTER-AREA TRANSFER", "OWNER", "FACTS DEVICE", "SWITCHED SHUNT", "GNE", "INDUCTION MACHINE"};
    for (std::size_t i = 0; i < empty.size(); ++i) {
        out << "0 / END OF " << empty[i] << " DATA" << (i + 1 < empty.size() ? ", BEGIN " + empty[i + 1] + " DATA" : "") << "\n";
    }
    out << "Q\n";
    return out.str();
}

std::string PsseRawSeqIO::to_seq_string(const NetworkModel& net) {
    std::ostringstream out;
    out << std::setprecision(12);
    out << "0, 33 / Written by Vail\n";
    const auto ids = machine_ids(net);
    const auto machines = [&](const auto& values) {
        for (std::size_t i = 0; i < ids.size(); ++i) {
            const auto& g = net.generators()[i];
            out << g.bus_id << ", '" << ids[i] << "'";
            for (const Real value : values(g)) out << ", " << value * g.mva_base / net.base_mva();
            out << "\n";
        }
    };
    machines([](const Generator& g) { return std::vector<Real>{g.ra_pu, g.xd_sub_pu, g.xd_tran_pu, g.xd_sync_pu}; });
    out << "0 / END OF POSITIVE SEQ. MACHINE IMPEDANCE DATA, BEGIN NEGATIVE SEQ. MACHINE IMPEDANCE DATA\n";
    machines([](const Generator& g) { return std::vector<Real>{g.r2_pu, g.x2_pu}; });
    out << "0 / END OF NEGATIVE SEQ. MACHINE IMPEDANCE DATA, BEGIN ZERO SEQ. MACHINE IMPEDANCE DATA\n";
    // With the neutral in it, as in the zero-sequence network
    machines([](const Generator& g) {
        return g.grounded ? std::vector<Real>{g.z0_fault_pu().real(), g.z0_fault_pu().imag()} : std::vector<Real>{0.0, 0.0};
    });
    out << "0 / END OF ZERO SEQ. MACHINE IMPEDANCE DATA, BEGIN NEGATIVE SEQ. SHUNT DATA\n";
    out << "0 / END OF NEGATIVE SEQ. SHUNT DATA, BEGIN ZERO SEQ. SHUNT DATA\n";
    out << "0 / END OF ZERO SEQ. SHUNT DATA, BEGIN ZERO SEQ. NON-TRANSFORMER BRANCH DATA\n";
    for (const auto& l : net.lines()) {
        out << l.bus_from << ", " << l.bus_to << ", " << quoted(l.circuit_id) << ", " << l.r0_pu << ", " << l.x0_pu << ", " << l.b0_pu << ", 0, 0, 0, 0\n";
    }
    out << "0 / END OF ZERO SEQ. NON-TRANSFORMER BRANCH DATA, BEGIN ZERO SEQ. MUTUAL DATA\n";
    for (const auto& m : net.mutuals()) {
        const auto find = [&net](int id) { return std::find_if(net.lines().begin(), net.lines().end(), [id](const auto& l) { return l.id == id; }); };
        const auto one = find(m.line1_id), two = find(m.line2_id);
        if (one == net.lines().end() || two == net.lines().end()) continue;
        for (const auto& l : {one, two}) out << l->bus_from << ", " << l->bus_to << ", " << quoted(l->circuit_id) << ", ";
        out << m.rm0_pu << ", " << m.xm0_pu << ", " << m.from_pct_1 / 100.0 << ", " << m.to_pct_1 / 100.0 << ", " << m.from_pct_2 / 100.0 << ", " << m.to_pct_2 / 100.0 << "\n";
    }
    out << "0 / END OF ZERO SEQ. MUTUAL DATA, BEGIN ZERO SEQ. TRANSFORMER DATA\n";
    const auto circuits = transformer_circuits(net);
    for (std::size_t i = 0; i < circuits.size(); ++i) {
        const auto& x = net.transformers_2w()[i];
        const bool first = is_grounded(x.conn_primary), second = is_grounded(x.conn_secondary);
        const int code = first && second ? 1 : first && is_delta(x.conn_secondary) ? 2 : second && is_delta(x.conn_primary) ? 3 : 4;
        Complex z{x.r0_pu, x.x0_pu};
        if (first) z += 3.0 * Complex{x.rg_primary_pu, x.xg_primary_pu};
        if (second) z += 3.0 * Complex{x.rg_secondary_pu, x.xg_secondary_pu};
        out << x.bus_primary << ", " << x.bus_secondary << ", 0, " << quoted(circuits[i]) << ", 1, 1, " << code << ", 0, 0, " << z.real() << ", " << z.imag()
            << ", 0, 0, 0, 0, 0, 0\n";
    }
    out << "0 / END OF ZERO SEQ. TRANSFORMER DATA\nQ\n";
    return out.str();
}

SystemStudyBundle PsseRawSeqIO::from_raw_and_seq_strings(const std::string& raw_text, const std::string& seq_text) {
    Importer in;
    in.raw(raw_text);
    const bool with_sequence = seq_text.find_first_not_of(" \t\r\n") != std::string::npos;
    if (with_sequence) {
        try {
            in.sequence(seq_text);
        } catch (const std::runtime_error& e) {
            throw std::runtime_error(std::string("Sequence data: ") + e.what());
        }
    }
    in.tell(with_sequence);
    SystemStudyBundle out;
    out.network = std::move(in.net);
    out.warnings = std::move(in.warnings);
    edit::derive_identities(out);
    return out;
}

} // namespace vail::io
