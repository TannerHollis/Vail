#include <vale/core/network.hpp>

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace vale {

int NetworkModel::add_substation(Substation sub) {
    if (sub.id == 0) {
        int max_id = 0;
        for (const auto& s : substations_) max_id = std::max(max_id, s.id);
        sub.id = max_id + 1;
    }
    substations_.push_back(std::move(sub));
    return substations_.back().id;
}

int NetworkModel::add_bus(Bus bus) {
    if (bus.id == 0) {
        int max_id = 0;
        for (const auto& b : buses_) max_id = std::max(max_id, b.id);
        bus.id = max_id + 1;
    }
    if (bus_id_to_idx_.find(bus.id) != bus_id_to_idx_.end()) {
        throw std::invalid_argument("Duplicate bus ID: " + std::to_string(bus.id));
    }
    const std::size_t idx = buses_.size();
    bus_id_to_idx_[bus.id] = idx;
    buses_.push_back(std::move(bus));
    return buses_.back().id;
}

int NetworkModel::add_line(TransmissionLine line) {
    if (line.id == 0) {
        int max_id = 0;
        for (const auto& l : lines_) max_id = std::max(max_id, l.id);
        line.id = max_id + 1;
    }
    lines_.push_back(std::move(line));
    return lines_.back().id;
}

int NetworkModel::add_mutual_coupling(MutualCouplingPair mutual) {
    if (mutual.id == 0) {
        int max_id = 0;
        for (const auto& m : mutuals_) max_id = std::max(max_id, m.id);
        mutual.id = max_id + 1;
    }
    mutuals_.push_back(std::move(mutual));
    return mutuals_.back().id;
}

int NetworkModel::add_transformer_2w(Transformer2W xfmr) {
    if (xfmr.id == 0) {
        int max_id = 0;
        for (const auto& x : transformers_2w_) max_id = std::max(max_id, x.id);
        xfmr.id = max_id + 1;
    }
    transformers_2w_.push_back(std::move(xfmr));
    return transformers_2w_.back().id;
}

int NetworkModel::add_transformer_3w(Transformer3W xfmr) {
    if (xfmr.id == 0) {
        int max_id = 0;
        for (const auto& x : transformers_3w_) max_id = std::max(max_id, x.id);
        xfmr.id = max_id + 1;
    }
    transformers_3w_.push_back(std::move(xfmr));
    return transformers_3w_.back().id;
}

int NetworkModel::add_generator(Generator gen) {
    if (gen.id == 0) {
        int max_id = 0;
        for (const auto& g : generators_) max_id = std::max(max_id, g.id);
        gen.id = max_id + 1;
    }
    generators_.push_back(std::move(gen));
    return generators_.back().id;
}

int NetworkModel::add_ibr(InverterBasedResource ibr) {
    if (ibr.id == 0) {
        int max_id = 0;
        for (const auto& i : ibrs_) max_id = std::max(max_id, i.id);
        ibr.id = max_id + 1;
    }
    ibrs_.push_back(std::move(ibr));
    return ibrs_.back().id;
}

int NetworkModel::add_load(Load load) {
    if (load.id == 0) {
        int max_id = 0;
        for (const auto& l : loads_) max_id = std::max(max_id, l.id);
        load.id = max_id + 1;
    }
    loads_.push_back(std::move(load));
    return loads_.back().id;
}

int NetworkModel::add_shunt(Shunt shunt) {
    if (shunt.id == 0) {
        int max_id = 0;
        for (const auto& s : shunts_) max_id = std::max(max_id, s.id);
        shunt.id = max_id + 1;
    }
    shunts_.push_back(std::move(shunt));
    return shunts_.back().id;
}

bool NetworkModel::remove_bus(int bus_id) {
    auto it = std::remove_if(buses_.begin(), buses_.end(),
                             [bus_id](const Bus& b) { return b.id == bus_id; });
    if (it == buses_.end()) return false;
    buses_.erase(it, buses_.end());

    // Rebuild index map
    bus_id_to_idx_.clear();
    for (std::size_t i = 0; i < buses_.size(); ++i) {
        bus_id_to_idx_[buses_[i].id] = i;
    }

    // Remove connected lines, transformers, and shunt/source equipment
    std::vector<int> removed_lines;
    for (const auto& l : lines_) {
        if (l.bus_from == bus_id || l.bus_to == bus_id) removed_lines.push_back(l.id);
    }
    for (int lid : removed_lines) remove_line(lid);

    transformers_2w_.erase(
        std::remove_if(transformers_2w_.begin(), transformers_2w_.end(),
                       [bus_id](const Transformer2W& x) { return x.bus_primary == bus_id || x.bus_secondary == bus_id; }),
        transformers_2w_.end());

    std::erase_if(transformers_3w_, [bus_id](const Transformer3W& x) {
        return x.bus_primary == bus_id || x.bus_secondary == bus_id || x.bus_tertiary == bus_id;
    });
    for (auto& x : transformers_2w_) {
        if (x.controlled_bus == bus_id) x.controlled_bus = 0;
    }

    generators_.erase(
        std::remove_if(generators_.begin(), generators_.end(),
                       [bus_id](const Generator& g) { return g.bus_id == bus_id; }),
        generators_.end());

    ibrs_.erase(
        std::remove_if(ibrs_.begin(), ibrs_.end(),
                       [bus_id](const InverterBasedResource& i) { return i.bus_id == bus_id; }),
        ibrs_.end());

    loads_.erase(
        std::remove_if(loads_.begin(), loads_.end(),
                       [bus_id](const Load& l) { return l.bus_id == bus_id; }),
        loads_.end());

    shunts_.erase(
        std::remove_if(shunts_.begin(), shunts_.end(),
                       [bus_id](const Shunt& s) { return s.bus_id == bus_id; }),
        shunts_.end());

    return true;
}

bool NetworkModel::remove_line(int line_id) {
    auto it = std::remove_if(lines_.begin(), lines_.end(),
                             [line_id](const TransmissionLine& l) { return l.id == line_id; });
    if (it == lines_.end()) return false;
    lines_.erase(it, lines_.end());

    mutuals_.erase(
        std::remove_if(mutuals_.begin(), mutuals_.end(),
                       [line_id](const MutualCouplingPair& m) { return m.line1_id == line_id || m.line2_id == line_id; }),
        mutuals_.end());
    return true;
}

bool NetworkModel::remove_transformer_2w(int xfmr_id) {
    auto it = std::remove_if(transformers_2w_.begin(), transformers_2w_.end(),
                             [xfmr_id](const Transformer2W& x) { return x.id == xfmr_id; });
    if (it == transformers_2w_.end()) return false;
    transformers_2w_.erase(it, transformers_2w_.end());
    return true;
}

bool NetworkModel::remove_transformer_3w(int xfmr_id) {
    return std::erase_if(transformers_3w_, [xfmr_id](const Transformer3W& x) { return x.id == xfmr_id; }) > 0;
}

bool NetworkModel::renumber_bus(int old_id, int new_id) {
    const auto idx = bus_index(old_id);
    if (!idx) return false;
    if (old_id == new_id) return true;
    if (new_id < 1 || bus_index(new_id)) return false;

    buses_[*idx].id = new_id;
    bus_id_to_idx_.erase(old_id);
    bus_id_to_idx_[new_id] = *idx;

    const auto fix = [old_id, new_id](int& id) {
        if (id == old_id) id = new_id;
    };
    for (auto& l : lines_) { fix(l.bus_from); fix(l.bus_to); }
    for (auto& x : transformers_2w_) { fix(x.bus_primary); fix(x.bus_secondary); fix(x.controlled_bus); }
    for (auto& x : transformers_3w_) { fix(x.bus_primary); fix(x.bus_secondary); fix(x.bus_tertiary); }
    for (auto& g : generators_) fix(g.bus_id);
    for (auto& i : ibrs_) fix(i.bus_id);
    for (auto& l : loads_) fix(l.bus_id);
    for (auto& sh : shunts_) fix(sh.bus_id);
    return true;
}

std::optional<std::size_t> NetworkModel::bus_index(int bus_id) const noexcept {
    auto it = bus_id_to_idx_.find(bus_id);
    if (it == bus_id_to_idx_.end()) {
        return std::nullopt;
    }
    return it->second;
}

const Bus& NetworkModel::bus_by_id(int bus_id) const {
    auto idx = bus_index(bus_id);
    if (!idx) {
        throw std::out_of_range("Bus ID not found: " + std::to_string(bus_id));
    }
    return buses_[*idx];
}

Bus& NetworkModel::bus_by_id(int bus_id) {
    auto idx = bus_index(bus_id);
    if (!idx) {
        throw std::out_of_range("Bus ID not found: " + std::to_string(bus_id));
    }
    return buses_[*idx];
}

void NetworkModel::compute_line_pi_params(
    const TransmissionLine& line,
    int seq,
    Complex& y_series,
    Complex& y_shunt_from,
    Complex& y_shunt_to) noexcept {
    Complex z_total{0.0, 0.0};
    Complex y_total{0.0, 0.0};

    if (seq == 0) {
        z_total = line.z0_pu();
        y_total = Complex{0.0, line.b0_pu};
    } else if (seq == 2) {
        z_total = line.z2_pu();
        const Real b2 = (line.b2_pu == 0.0) ? line.b1_pu : line.b2_pu;
        y_total = Complex{0.0, b2};
    } else {
        z_total = line.z1_pu();
        y_total = Complex{0.0, line.b1_pu};
    }

    if (std::abs(z_total) < 1e-12) {
        z_total = Complex{0.0, 1e-6};
    }

    // Long-line distributed hyperbolic correction if requested and charging > 0
    if (line.use_long_line_correction && std::abs(y_total) > 1e-12) {
        const Complex gamma_l = std::sqrt(z_total * y_total);
        if (std::abs(gamma_l) > 1e-9) {
            const Complex f_z = std::sinh(gamma_l) / gamma_l;
            const Complex half_gl = gamma_l * 0.5;
            const Complex f_y = std::tanh(half_gl) / half_gl;
            z_total *= f_z;
            y_total *= f_y;
        }
    }

    y_series = Complex{1.0, 0.0} / z_total;
    y_shunt_from = y_total * 0.5;
    y_shunt_to = y_total * 0.5;
}

Real NetworkModel::winding_shift_deg(WindingConnection connection) noexcept {
    if (connection == WindingConnection::DeltaLagging) return -30.0;
    if (connection == WindingConnection::DeltaLeading) return 30.0;
    return 0.0;
}

Real NetworkModel::xfmr2w_shift_deg(const Transformer2W& xfmr) noexcept {
    if (std::abs(xfmr.phase_shift_deg) >= 1e-6) return xfmr.phase_shift_deg;
    const auto is_delta = [](WindingConnection c) {
        return c == WindingConnection::DeltaLagging || c == WindingConnection::DeltaLeading;
    };
    if (is_delta(xfmr.conn_primary) == is_delta(xfmr.conn_secondary)) return 0.0;
    return winding_shift_deg(xfmr.conn_primary) - winding_shift_deg(xfmr.conn_secondary);
}

std::array<std::array<Complex, 3>, 3> NetworkModel::compute_xfmr3w_nodal_stamp(
    const Transformer3W& xfmr,
    int seq,
    bool include_phase_shift) noexcept {
    std::array<std::array<Complex, 3>, 3> y{};
    if (!xfmr.in_service) return y;

    const std::array<WindingConnection, 3> conn{xfmr.conn_primary, xfmr.conn_secondary, xfmr.conn_tertiary};
    const std::array<Real, 3> taps{xfmr.tap_primary_pu, xfmr.tap_secondary_pu, xfmr.tap_tertiary_pu};
    const std::array<Complex, 3> z = seq == 0
        ? std::array<Complex, 3>{xfmr.z0_p_pu + 3.0 * xfmr.zg_primary_pu, xfmr.z0_s_pu + 3.0 * xfmr.zg_secondary_pu,
                                 xfmr.z0_t_pu + 3.0 * xfmr.zg_tertiary_pu}
        : std::array<Complex, 3>{xfmr.z1_p_pu, xfmr.z1_s_pu, xfmr.z1_t_pu};

    // Each winding is one leg of a star. In zero sequence a grounded wye joins its bus to the star point, a delta
    // ties the star point to ground, and an ungrounded wye is open.
    std::array<Complex, 3> leg{};  // admittance into the star point
    std::array<Complex, 3> ratio{}; // terminal voltage = ratio * star-side voltage; 0 where no bus is joined
    Complex total{0.0, 0.0};
    for (std::size_t i = 0; i < 3; ++i) {
        const bool delta = conn[i] == WindingConnection::DeltaLagging || conn[i] == WindingConnection::DeltaLeading;
        if (seq == 0 && conn[i] == WindingConnection::WyeUngrounded) continue;
        leg[i] = Complex{1.0, 0.0} / (std::abs(z[i]) < 1e-6 ? Complex{0.0, 1e-6} : z[i]);
        total += leg[i];
        if (seq == 0 && delta) continue;
        Real shift = include_phase_shift && seq != 0 ? winding_shift_deg(conn[i]) : 0.0;
        if (seq == 2) shift = -shift;
        ratio[i] = phasor_deg(taps[i] > 0.0 ? taps[i] : 1.0, shift);
    }
    if (std::abs(total) < 1e-12) return y;

    for (std::size_t i = 0; i < 3; ++i) {
        for (std::size_t j = 0; j < 3; ++j) {
            if (ratio[i] == Complex{} || ratio[j] == Complex{}) continue;
            const Complex inner = (i == j ? leg[i] : Complex{}) - leg[i] * leg[j] / total;
            y[i][j] = inner / (std::conj(ratio[i]) * ratio[j]);
        }
    }
    return y;
}

void NetworkModel::compute_xfmr2w_nodal_stamp(
    const Transformer2W& xfmr,
    int seq,
    bool include_phase_shift,
    Complex& y_pp,
    Complex& y_ps,
    Complex& y_sp,
    Complex& y_ss) noexcept {
    y_pp = {0.0, 0.0};
    y_ps = {0.0, 0.0};
    y_sp = {0.0, 0.0};
    y_ss = {0.0, 0.0};

    if (!xfmr.in_service) return;

    const Real tp = (xfmr.tap_primary_pu > 0.0) ? xfmr.tap_primary_pu : 1.0;
    const Real ts = (xfmr.tap_secondary_pu > 0.0) ? xfmr.tap_secondary_pu : 1.0;

    if (seq == 1 || seq == 2) {
        Complex z_leak{xfmr.r1_pu, xfmr.x1_pu};
        if (std::abs(z_leak) < 1e-12) z_leak = {0.0, 1e-6};
        const Complex y_leak = Complex{1.0, 0.0} / z_leak;
        const Complex y_mag{xfmr.g_mag_pu, xfmr.b_mag_pu};

        Real shift_deg = include_phase_shift ? xfmr2w_shift_deg(xfmr) : 0.0;
        // Negative sequence undergoes opposite phase shift (-shift_deg)
        if (seq == 2) {
            shift_deg = -shift_deg;
        }

        const Complex tap_p = phasor_deg(tp, shift_deg);
        const Complex tap_s = Complex{ts, 0.0};

        const Real tp2 = tp * tp;
        const Real ts2 = ts * ts;

        y_pp = (y_leak + y_mag) / tp2;
        y_ss = y_leak / ts2;
        y_ps = -y_leak / (std::conj(tap_p) * tap_s);
        y_sp = -y_leak / (tap_p * std::conj(tap_s));
        return;
    }

    // Zero-sequence (seq == 0) transformer model (exact ASPEN OneLiner rules)
    Complex z0_leak{xfmr.r0_pu, xfmr.x0_pu};
    if (std::abs(z0_leak) < 1e-12) z0_leak = {xfmr.r1_pu, xfmr.x1_pu};
    if (std::abs(z0_leak) < 1e-12) z0_leak = {0.0, 1e-6};

    const Complex z0_p_gnd{3.0 * xfmr.rg_primary_pu, 3.0 * xfmr.xg_primary_pu};
    const Complex z0_s_gnd{3.0 * xfmr.rg_secondary_pu, 3.0 * xfmr.xg_secondary_pu};

    const bool p_gnd = (xfmr.conn_primary == WindingConnection::WyeGrounded ||
                        xfmr.conn_primary == WindingConnection::Auto);
    const bool s_gnd = (xfmr.conn_secondary == WindingConnection::WyeGrounded ||
                        xfmr.conn_secondary == WindingConnection::Auto);
    const bool p_delta = (xfmr.conn_primary == WindingConnection::DeltaLagging ||
                          xfmr.conn_primary == WindingConnection::DeltaLeading);
    const bool s_delta = (xfmr.conn_secondary == WindingConnection::DeltaLagging ||
                          xfmr.conn_secondary == WindingConnection::DeltaLeading);

    const Real tp2 = tp * tp;
    const Real ts2 = ts * ts;

    // Case 1: Both sides Wye-Grounded (or Auto)
    if (p_gnd && s_gnd) {
        if (!xfmr.has_buried_tertiary_delta) {
            // Series zero-sequence impedance = z0_leak + 3*Zg_p + 3*Zg_s
            const Complex z_total = z0_leak + z0_p_gnd + z0_s_gnd;
            const Complex y0 = Complex{1.0, 0.0} / z_total;
            y_pp = y0 / tp2;
            y_ss = y0 / ts2;
            y_ps = -y0 / (tp * ts);
            y_sp = -y0 / (tp * ts);
        } else {
            // T-equivalent with buried tertiary delta shunt to ground
            const Complex z_p_arm = z0_leak * 0.5 + z0_p_gnd;
            const Complex z_s_arm = z0_leak * 0.5 + z0_s_gnd;
            Complex z_t_shunt{xfmr.r0_tertiary_pu, xfmr.x0_tertiary_pu};
            if (std::abs(z_t_shunt) < 1e-12) z_t_shunt = {0.0, 0.05};

            // Star-to-Mesh (Y-Delta) transformation of (z_p_arm, z_s_arm, z_t_shunt)
            const Complex z_sum = z_p_arm * z_s_arm + z_s_arm * z_t_shunt + z_t_shunt * z_p_arm;
            const Complex y_series = z_t_shunt / z_sum;
            const Complex y_shunt_p = z_s_arm / z_sum;
            const Complex y_shunt_s = z_p_arm / z_sum;

            y_pp = (y_series + y_shunt_p) / tp2;
            y_ss = (y_series + y_shunt_s) / ts2;
            y_ps = -y_series / (tp * ts);
            y_sp = -y_series / (tp * ts);
        }
        return;
    }

    // Case 2: Primary Wye-Grounded, Secondary Delta (or ungrounded Wye with buried delta)
    if (p_gnd && (s_delta || xfmr.has_buried_tertiary_delta)) {
        Complex z_path = z0_leak + z0_p_gnd;
        if (!s_delta && xfmr.has_buried_tertiary_delta) {
            z_path += Complex{xfmr.r0_tertiary_pu, xfmr.x0_tertiary_pu};
        }
        y_pp = (Complex{1.0, 0.0} / z_path) / tp2;
        return;
    }

    // Case 3: Secondary Wye-Grounded, Primary Delta (or ungrounded Wye with buried delta)
    if (s_gnd && (p_delta || xfmr.has_buried_tertiary_delta)) {
        Complex z_path = z0_leak + z0_s_gnd;
        if (!p_delta && xfmr.has_buried_tertiary_delta) {
            z_path += Complex{xfmr.r0_tertiary_pu, xfmr.x0_tertiary_pu};
        }
        y_ss = (Complex{1.0, 0.0} / z_path) / ts2;
        return;
    }
    // Otherwise (e.g., Yg-Y without delta, Y-Y, D-D): open circuit in zero-sequence
}

} // namespace vale
