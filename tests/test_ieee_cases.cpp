#include "ieee_cases.hpp"
#include "test_harness.hpp"

#include <vail/powerflow/power_flow_solver.hpp>

#include <algorithm>
#include <complex>
#include <map>
#include <numbers>
#include <stdexcept>
#include <string>

// Larger networks, solved in every way and checked without the code of Vail: the voltages go into the equations of each branch, which are
// written out here, and what flows into each bus has to match its loads and sources.

namespace vail::tests {

namespace {

NetworkModel network_of(const ieee::Case& c) {
    NetworkModel net(100.0, 60.0);
    int shunt = 0, load = 0, generator = 0, branch = 0;
    const auto add_shunt = [&](int bus, Real g_mw, Real b_mvar) {
        Shunt s{};
        s.id = ++shunt; s.bus_id = bus; s.g_mw = g_mw; s.b_mvar = b_mvar;
        net.add_shunt(s);
    };
    for (const auto& b : c.buses) {
        const auto type = b.type == 3 ? BusType::Slack : b.type == 2 ? BusType::PV : BusType::PQ;
        net.add_bus({b.id, "BUS " + std::to_string(b.id), b.kv, type, 1, 1, 0, b.v, b.angle});
        if (b.p_load != 0.0 || b.q_load != 0.0) net.add_load({.id = ++load, .bus_id = b.id, .p_mw = b.p_load, .q_mvar = b.q_load});
        if (b.g_shunt != 0.0 || b.b_shunt != 0.0) add_shunt(b.id, b.g_shunt, b.b_shunt);
    }
    for (const auto& g : c.generators) {
        Generator made{};
        made.id = ++generator; made.bus_id = g.bus;
        made.p_mw = g.p; made.q_mvar = g.q; made.q_max_mvar = g.q_max; made.q_min_mvar = g.q_min; made.v_set_pu = g.v_set;
        net.add_generator(made);
    }
    for (const auto& b : c.branches) {
        ++branch;
        if (b.ratio == 0.0) {
            TransmissionLine line{};
            line.id = branch; line.bus_from = b.from; line.bus_to = b.to;
            line.r1_pu = b.r; line.x1_pu = b.x; line.b1_pu = b.b;
            net.add_line(line);
            continue;
        }
        Transformer2W x{};
        x.id = branch; x.bus_primary = b.from; x.bus_secondary = b.to;
        x.conn_primary = x.conn_secondary = WindingConnection::WyeGrounded;
        x.r1_pu = b.r; x.x1_pu = b.x; x.tap_primary_pu = b.ratio;
        net.add_transformer_2w(x);
        if (b.b != 0.0) { // half of the charging at each end, behind the ratio
            add_shunt(b.from, 0.0, 50.0 * b.b / (b.ratio * b.ratio));
            add_shunt(b.to, 0.0, 50.0 * b.b);
        }
    }
    return net;
}

/// What leaves each bus into the network, MVA.
std::map<int, std::complex<double>> leaving(const ieee::Case& c, const std::map<int, std::complex<double>>& v) {
    std::map<int, std::complex<double>> out;
    for (const auto& b : c.buses) out[b.id] = std::norm(v.at(b.id)) * std::complex<double>(b.g_shunt, -b.b_shunt);
    for (const auto& b : c.branches) {
        const double ratio = b.ratio == 0.0 ? 1.0 : b.ratio;
        const std::complex<double> y = 1.0 / std::complex<double>(b.r, b.x), charging(0.0, b.b / 2.0);
        const auto start = v.at(b.from) / ratio, end = v.at(b.to); // an ideal transformer, and then a pi circuit
        out[b.from] += 100.0 * start * std::conj((start - end) * y + start * charging);
        out[b.to] += 100.0 * end * std::conj((end - start) * y + end * charging);
    }
    return out;
}

/// `load` multiplies every load and the MW of every source.
void check_case(ieee::Case c, bool solved_in_file, double load = 1.0, bool may_fail = false) {
    for (auto& b : c.buses) b.p_load *= load, b.q_load *= load;
    for (auto& g : c.generators) g.p *= load;
    for (const bool limits : {false, true}) {
        std::map<int, std::complex<double>> first;
        for (const bool flat : {false, true}) {
            const std::string where = std::string(c.name) + " at " + std::to_string(load) + (limits ? ", with limits" : "") + (flat ? ", from 1.0 pu" : "") + ": ";
            const auto need = [&where](bool ok, const std::string& what) {
                if (!ok) throw std::runtime_error(where + what);
            };
            NetworkModel net = network_of(c);
            powerflow::PowerFlowOptions options{};
            options.tolerance_pu = 1e-9;
            options.enforce_q_limits = limits;
            options.flat_start = flat;
            const auto r = powerflow::PowerFlowSolver::solve(net, options, false);
            if (may_fail && !r.converged) continue;
            need(r.converged, "no solution");

            std::map<int, std::complex<double>> v, sources;
            for (const auto& b : r.bus_results) v[b.bus_id] = std::polar(b.v_mag_pu, b.v_ang_deg * std::numbers::pi / 180.0);
            const auto out = leaving(c, v);
            double losses = 0.0;
            for (const auto& b : c.buses) {
                sources[b.id] = out.at(b.id) + std::complex<double>(b.p_load, b.q_load);
                losses += out.at(b.id).real() - std::norm(v.at(b.id)) * b.g_shunt;
            }
            std::map<int, ieee::GeneratorRow> at; // all sources of a bus together
            for (const auto& g : c.generators) {
                const auto [place, added] = at.try_emplace(g.bus, g);
                if (added) continue;
                place->second.p += g.p; place->second.q_max += g.q_max; place->second.q_min += g.q_min;
            }
            for (const auto& b : c.buses) {
                const std::string bus = "bus " + std::to_string(b.id);
                const auto s = sources.at(b.id);
                const double size = std::abs(v.at(b.id));
                const auto g = at.find(b.id);
                if (b.type != 3) need(std::abs(s.real() - (g == at.end() ? 0.0 : g->second.p)) < 1e-5, bus + " has the wrong MW");
                if (b.type == 1) need(std::abs(s.imag()) < 1e-5, bus + " has the wrong Mvar");
                if (b.type == 1) continue;
                const double above = size - g->second.v_set;
                if (b.type == 3 || !limits) {
                    need(std::abs(above) < 1e-9, bus + " doesn't hold its voltage");
                } else if (std::abs(above) < 1e-6) {
                    need(s.imag() < g->second.q_max + 1e-3 && s.imag() > g->second.q_min - 1e-3, bus + " is beyond its limits");
                } else { // the voltage only gives way at the limit that explains it
                    need(std::abs(s.imag() - (above < 0.0 ? g->second.q_max : g->second.q_min)) < 1e-3, bus + " gave up its voltage without a reason");
                }
            }
            need(std::abs(losses - r.total_loss_mw) < 1e-3, "the losses are wrong");
            if (solved_in_file && !limits) {
                for (const auto& b : c.buses) need(std::abs(v.at(b.id) - std::polar(b.v, b.angle * std::numbers::pi / 180.0)) < 1e-7, "not the solution of MATPOWER");
            }
            if (first.empty()) first = v;
            for (const auto& [bus, value] : v) need(std::abs(value - first.at(bus)) < 1e-6, "the start changes the solution at bus " + std::to_string(bus));
        }
    }
}

} // namespace

void run_ieee_case_tests() {
    check_case(ieee::case39(), true);
    check_case(ieee::case118(), false); // the voltages in these two files are rounded, so they prove nothing
    check_case(ieee::case300(), false);
    // With other loads, other sources are at their limits.
    for (const double load : {0.4, 0.6, 0.8, 0.9, 1.1, 1.2, 1.3, 1.4}) check_case(ieee::case118(), false, load);
    // With little load, the sources of this network can't take in enough Mvar. No answer is right, but a wrong one is not.
    for (const double load : {0.42, 0.5, 0.56}) check_case(ieee::case39(), false, load, true);
}

} // namespace vail::tests
