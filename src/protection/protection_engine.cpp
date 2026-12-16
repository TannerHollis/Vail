#include <vale/protection/stepped_event.hpp>

#include <vale/protection/coordination.hpp>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <sstream>
#include <tuple>

namespace vale::protection {

std::optional<Real> OvercurrentElement::compute_curve_time_sec(Real multiple_m) const noexcept {
    if (!enabled || multiple_m < 1.001) {
        return std::nullopt;
    }

    // Standard IEEE C37.112 / IEC 60255 curve equation: t = TD * (A / (M^P - 1) + B)
    Real A = 0.0, B = 0.0, P = 1.0, C = 0.0;
    bool use_eq = true;

    switch (curve) {
        case TCCCurveType::DefiniteTime:
            return std::max(min_definite_time_sec, time_dial);

        // IEEE C37.112-2018 Standard Equations (TD typically on 1..15 scale, normalized so TD=1 is base)
        case TCCCurveType::IEEE_ModeratelyInverse_U1:
            A = 0.0515; B = 0.1140; P = 0.0200; break;
        case TCCCurveType::IEEE_VeryInverse_U2:
            A = 19.610; B = 0.4910; P = 2.0000; break;
        case TCCCurveType::IEEE_ExtremelyInverse_U3:
            A = 28.200; B = 0.1217; P = 2.0000; break;

        // IEC 60255 Standard Equations (TMS typically 0.05..1.0)
        case TCCCurveType::IEC_StandardInverse_A:
            A = 0.1400; B = 0.0; P = 0.0200; break;
        case TCCCurveType::IEC_VeryInverse_B:
            A = 13.500; B = 0.0; P = 1.0000; break;
        case TCCCurveType::IEC_ExtremelyInverse_C:
            A = 80.000; B = 0.0; P = 2.0000; break;
        case TCCCurveType::IEC_LongTimeInverse:
            A = 120.00; B = 0.0; P = 1.0000; break;
        case TCCCurveType::IEC_ShortTimeInverse:
            A = 0.0500; B = 0.0; P = 0.0400; break;

        case TCCCurveType::US_U1_ModeratelyInverse:
            A = 0.0104; B = 0.0226; P = 0.0200; break;
        case TCCCurveType::US_U2_Inverse:
            A = 5.9500; B = 0.1800; P = 2.0000; break;
        case TCCCurveType::US_U3_VeryInverse:
            A = 3.8800; B = 0.0963; P = 2.0000; break;
        case TCCCurveType::US_U4_ExtremelyInverse:
            A = 5.6700; B = 0.0352; P = 2.0000; break;
        case TCCCurveType::US_U5_ShortTimeInverse:
            A = 0.00342; B = 0.00262; P = 0.0200; break;

        // US Electromechanical Legacy Curves
        case TCCCurveType::US_CO2_ShortTimeInverse:
            A = 0.16758; B = 0.11858; P = 0.0200; break;
        case TCCCurveType::US_CO8_Duplicate:
        case TCCCurveType::US_CO8_Inverse:
            A = 5.9500; B = 0.1800; P = 2.0000; break;
        case TCCCurveType::US_CO9_VeryInverse:
            A = 3.8800; B = 0.0963; P = 2.0000; break;

        // Fuse K (Fast) and T (Slow) analytical approximations
        case TCCCurveType::Fuse_Fast_K:
            A = 6.0000; B = 0.0100; P = 2.1000; break;
        case TCCCurveType::Fuse_Slow_T:
            A = 14.000; B = 0.0200; P = 2.0500; break;

        case TCCCurveType::CustomEquation:
            A = custom_a; B = custom_b; P = custom_p; C = custom_c; break;

        case TCCCurveType::CustomTabular:
            use_eq = false;
            break;
    }

    if (use_eq) {
        const Real denom = std::pow(multiple_m, P) - 1.0;
        if (denom <= 1e-12) return std::nullopt;
        const Real t = time_dial * ((A / denom) + B) + C;
        return std::max(min_definite_time_sec, t);
    }

    // Custom Tabular Log-Log Interpolation
    if (tabular_points.empty()) return std::nullopt;
    if (multiple_m <= tabular_points.front().first) return std::max(min_definite_time_sec, tabular_points.front().second);
    if (multiple_m >= tabular_points.back().first) return std::max(min_definite_time_sec, tabular_points.back().second);

    for (std::size_t i = 0; i + 1 < tabular_points.size(); ++i) {
        const auto [m0, t0] = tabular_points[i];
        const auto [m1, t1] = tabular_points[i + 1];
        if (multiple_m >= m0 && multiple_m <= m1 && m0 > 0.0 && m1 > m0 && t0 > 0.0 && t1 > 0.0) {
            const Real alpha = (std::log(multiple_m) - std::log(m0)) / (std::log(m1) - std::log(m0));
            const Real log_t = std::log(t0) + alpha * (std::log(t1) - std::log(t0));
            return std::max(min_definite_time_sec, std::exp(log_t));
        }
    }
    return tabular_points.back().second;
}

std::array<Real, 2> DistanceZone::inside_blinders(Complex z) const noexcept {
    const Real angle = (blinder_angle_deg != 0.0 ? blinder_angle_deg : line_angle_deg) * kDegToRad;
    const Real up = std::sin(angle) < 0.0 ? -1.0 : 1.0; // a line has no direction
    const auto right_of = [&](Real r) { return up * ((z.real() - r) * std::sin(angle) - z.imag() * std::cos(angle)); };
    return {blinder_right_ohms > 0.0 ? -right_of(blinder_right_ohms) : 0.0, blinder_left_ohms > 0.0 ? right_of(-blinder_left_ohms) : 0.0};
}

bool DistanceZone::is_impedance_inside(
    Complex z_app_ohms,
    Complex v_loop_fault,
    Complex v_loop_mem) const noexcept {
    if (!enabled) return false;

    // 1. Load encroachment first
    if (load_encroachment_enabled && load_blocking == LoadBlocking::Blinders) {
        const auto [right, left] = inside_blinders(z_app_ohms);
        if (right < 0.0 || left < 0.0) return false;
    } else if (load_encroachment_enabled) {
        const Real z_mag = std::abs(z_app_ohms);
        const Real z_ang = std::abs(angle_deg(z_app_ohms));
        // Load cone is near 0 deg or 180 deg with |Z| >= min_load_impedance_ohms
        if (z_mag >= min_load_impedance_ohms &&
            (z_ang <= max_load_angle_deg || z_ang >= (180.0 - max_load_angle_deg))) {
            return false;
        }
    }

    // Rotate reach axis if Reverse zone
    const Real eff_angle_deg = (direction == DirectionMode::Reverse)
        ? (line_angle_deg + 180.0)
        : line_angle_deg;
    const Complex unit_line = phasor_deg(1.0, eff_angle_deg);

    if (shape == DistanceZoneShape::Mho) {
        // Directional check for non-offset Forward/Reverse Mho zones so memory expansion
        // never causes a forward Mho zone to operate for reverse faults in the third quadrant
        if (reverse_offset_ohms == 0.0 && direction != DirectionMode::NonDirectional) {
            const Real proj = (z_app_ohms * std::conj(unit_line)).real();
            if (proj < 0.0) return false;
        }

        // Forward reach point Z_R on line angle, reverse offset point Z_off
        const Complex z_reach = unit_line * reach_ohms;
        Complex z_origin = -unit_line * reverse_offset_ohms;

        // Positive-sequence memory polarization expansion:
        // When memory voltage V_mem is stronger than fault voltage V_fault for a forward fault,
        // the Mho origin shifts backward by -(memory_factor * (|V_mem|/|V_fault| - 1)) * Z_source
        if (reverse_offset_ohms == 0.0 && memory_polarization_factor > 0.0 && direction == DirectionMode::Forward) {
            const Real vf_mag = std::abs(v_loop_fault);
            const Real vm_mag = std::abs(v_loop_mem);
            if (vm_mag > vf_mag && vf_mag > 1e-6) {
                const Real expansion = std::min(0.35 * reach_ohms,
                    memory_polarization_factor * 0.15 * reach_ohms * ((vm_mag - vf_mag) / vm_mag));
                z_origin = -unit_line * expansion;
            }
        }

        // Standard Mho circle condition: Diameter spans from z_origin to z_reach.
        // A point Z is inside the circle iff the angle between (Z_reach - Z) and (Z - Z_origin) is within [-90, +90] deg,
        // which is equivalent to Re( (Z_reach - Z) * conj(Z - Z_origin) ) >= 0, or |Z - Z_center| <= radius.
        const Complex z_center = (z_reach + z_origin) * 0.5;
        const Real radius = std::abs(z_reach - z_origin) * 0.5;
        return std::abs(z_app_ohms - z_center) <= (radius + 1e-9);
    }

    // Quadrilateral Characteristic on the R-X plane:
    // Project Z_app into coordinates along the directional check and check R/X boundaries
    const Real r_val = z_app_ohms.real();
    const Real x_val = z_app_ohms.imag();

    if (direction == DirectionMode::Forward) {
        // Directional check: torque projection along line angle must be >= -reverse_offset_ohms
        const Real proj = (z_app_ohms * std::conj(unit_line)).real();
        if (proj < -reverse_offset_ohms) return false;

        // Top reactance blinder with optional tilt angle: X <= reach_ohms + R * tan(tilt)
        const Real x_max = reach_ohms + r_val * std::tan(quad_tilt_deg * kDegToRad);
        if (x_val > x_max || x_val < -reverse_offset_ohms) return false;
        if (r_val > quad_r_right_ohms || r_val < -quad_r_left_ohms) return false;
        return true;
    } else if (direction == DirectionMode::Reverse) {
        const Real proj = (z_app_ohms * std::conj(unit_line)).real();
        if (proj < -reverse_offset_ohms) return false;
        if (x_val < -reach_ohms || x_val > reverse_offset_ohms) return false;
        if (r_val > quad_r_right_ohms || r_val < -quad_r_left_ohms) return false;
        return true;
    } else {
        return std::abs(x_val) <= reach_ohms &&
               r_val <= quad_r_right_ohms &&
               r_val >= -quad_r_left_ohms;
    }
}

namespace {

/// Recursive-descent boolean expression parser for SELogic equations:
/// Grammar:
///   Expr   := Term ( ('OR' | '|' | '+') Term )*
///   Term   := Factor ( ('AND' | '&' | '*') Factor )*
///   Factor := ('NOT' | '!') Factor | '(' Expr ')' | Identifier
class BoolParser {
public:
    BoolParser(const std::string& s, const std::unordered_map<std::string, bool>& vars)
        : src_(s), vars_(vars) {}

    bool parse() {
        const bool res = parse_expr();
        return res;
    }

private:
    const std::string& src_;
    const std::unordered_map<std::string, bool>& vars_;
    std::size_t pos_{0};

    void skip_ws() {
        while (pos_ < src_.size() && std::isspace(static_cast<unsigned char>(src_[pos_]))) {
            ++pos_;
        }
    }

    std::string peek_word() {
        skip_ws();
        std::size_t p = pos_;
        while (p < src_.size() &&
               (std::isalnum(static_cast<unsigned char>(src_[p])) || src_[p] == '_' || src_[p] == '.')) {
            ++p;
        }
        return src_.substr(pos_, p - pos_);
    }

    bool parse_expr() {
        bool left = parse_term();
        while (true) {
            skip_ws();
            if (pos_ >= src_.size()) break;
            if (src_[pos_] == '|' || src_[pos_] == '+') {
                ++pos_;
                if (pos_ < src_.size() && src_[pos_] == '|') ++pos_;
                const bool right = parse_term();
                left = left || right;
                continue;
            }
            const std::string w = peek_word();
            if (w == "OR" || w == "or") {
                pos_ += w.size();
                const bool right = parse_term();
                left = left || right;
                continue;
            }
            break;
        }
        return left;
    }

    bool parse_term() {
        bool left = parse_factor();
        while (true) {
            skip_ws();
            if (pos_ >= src_.size()) break;
            if (src_[pos_] == '&' || src_[pos_] == '*') {
                ++pos_;
                if (pos_ < src_.size() && src_[pos_] == '&') ++pos_;
                const bool right = parse_factor();
                left = left && right;
                continue;
            }
            const std::string w = peek_word();
            if (w == "AND" || w == "and") {
                pos_ += w.size();
                const bool right = parse_factor();
                left = left && right;
                continue;
            }
            break;
        }
        return left;
    }

    bool parse_factor() {
        skip_ws();
        if (pos_ >= src_.size()) return false;

        if (src_[pos_] == '!') {
            ++pos_;
            return !parse_factor();
        }
        if (src_[pos_] == '(') {
            ++pos_;
            const bool val = parse_expr();
            skip_ws();
            if (pos_ < src_.size() && src_[pos_] == ')') ++pos_;
            return val;
        }

        const std::string w = peek_word();
        if (w == "NOT" || w == "not") {
            pos_ += w.size();
            return !parse_factor();
        }
        if (!w.empty()) {
            pos_ += w.size();
            if (w == "TRUE" || w == "1") return true;
            if (w == "FALSE" || w == "0") return false;
            auto it = vars_.find(w);
            return (it != vars_.end()) ? it->second : false;
        }
        return false;
    }
};

/// The CT ratio of a differential element's partner in the relay at the other end. A relay without one counts as having
/// the same CTs as this end.
Real remote_ct_ratio(const RelayGroup& remote, const DifferentialElement& local) {
    const DifferentialElement* partner = nullptr;
    for (const auto& d : remote.diff_elements) {
        if (d.enabled && (!partner || d.id == local.id)) partner = &d;
    }
    return (partner ? *partner : local).transformers.ct_ratio();
}

/// Check directional supervision for an OvercurrentElement
bool check_oc_direction(
    const OvercurrentElement& oc,
    const PhaseABC& v_sec_abc,
    const Seq012& v_sec_012,
    const PhaseABC& v_memory_sec_abc,
    const PhaseABC& i_sec_abc,
    const Seq012& i_sec_012) noexcept {
    if (oc.direction == DirectionMode::NonDirectional) return true;

    Complex v_pol{0.0, 0.0};
    Complex i_op{0.0, 0.0};

    if (oc.quantity == OCQuantity::NeutralResidual3I0 ||
        oc.polarization == PolarizationMethod::ZeroSeqVoltage ||
        oc.polarization == PolarizationMethod::DualPolarized) {
        // Zero-sequence directional element: V_pol = -3*V0, I_op = 3*I0
        v_pol = -3.0 * v_sec_012.v0;
        i_op = 3.0 * i_sec_012.v0;
    } else if (oc.quantity == OCQuantity::NegativeSeq3I2 ||
               oc.polarization == PolarizationMethod::NegativeSeqVoltage) {
        // Negative-sequence directional element: V_pol = -3*V2, I_op = 3*I2
        v_pol = -3.0 * v_sec_012.v2;
        i_op = 3.0 * i_sec_012.v2;
    } else {
        // 90-degree Quadrature Phase Polarization: pick phase with largest current
        const std::array<Complex, 3> i{i_sec_abc.a, i_sec_abc.b, i_sec_abc.c};
        std::size_t p = 0;
        for (const std::size_t other : {std::size_t{1}, std::size_t{2}}) {
            if (std::abs(i[other]) > std::abs(i[p])) p = other;
        }
        i_op = i[p];
        // V_BC rotated by +90 deg aligns with V_A at unity PF
        const auto quadrature = [p](const PhaseABC& v) {
            const std::array<Complex, 3> phases{v.a, v.b, v.c};
            return (phases[(p + 1) % 3] - phases[(p + 2) % 3]) * Complex{0.0, 1.0};
        };
        v_pol = quadrature(v_sec_abc);
        // A fault at the relay leaves no voltage, so it goes by the one from before the fault.
        if (std::abs(v_pol) < 1e-6) v_pol = quadrature(v_memory_sec_abc);
    }

    if (std::abs(v_pol) < 1e-6 || std::abs(i_op) < 1e-6) {
        // If polarizing voltage collapses completely, allow forward trip for safety
        return oc.direction == DirectionMode::Forward;
    }

    // Torque T = Re( I_op * conj(V_pol * e^{j * MTA}) )
    // Note: For inductive faults, I_op lags V_pol by ~line_angle (~60..85 deg), so MTA is set around -60 or +45 depending on convention.
    // Using standard convention where forward fault current lags reference voltage by |MTA|:
    const Complex v_ref = v_pol * phasor_deg(1.0, -std::abs(oc.mta_deg));
    const Real torque = (i_op * std::conj(v_ref)).real();
    const bool seq_dir_ok = (oc.direction == DirectionMode::Forward) ? (torque >= 0.0) : (torque < 0.0);

    // Supervise residual 3I0 directional check with positive-sequence directional check (32P)
    // to prevent false forward operation during zero-sequence mutual induction current reversal on parallel lines
    if (std::abs(i_sec_012.v1) > 1e-4 && std::abs(v_sec_012.v1) > 1e-4) {
        const Complex v1_ref = v_sec_012.v1 * phasor_deg(1.0, -std::abs(oc.mta_deg));
        const Real t_pos = (i_sec_012.v1 * std::conj(v1_ref)).real();
        const bool pos_dir_ok = (oc.direction == DirectionMode::Forward) ? (t_pos >= 0.0) : (t_pos < 0.0);
        return seq_dir_ok && pos_dir_ok;
    }
    return seq_dir_ok;
}

/// Hold back what is not enabled, and take the time from what does not trip. Goes by pickup: timers of the element that
/// enables do not count.
void apply_enabling(const RelayGroup& rg, std::vector<ElementOperation>& ops) {
    struct Rule {
        const std::string* enabled_by;
        bool trips;
    };
    std::unordered_map<std::string, Rule> rules;
    for (const auto& e : rg.oc_elements) rules[e.id] = {&e.enabled_by, e.trips};
    for (const auto& z : rg.distance_zones) rules[z.id] = {&z.enabled_by, z.trips};
    std::unordered_map<std::string, bool> measured;
    for (const auto& op : ops) measured[op.element_id] = op.picked_up;

    // An element that is not there or not in use has not picked up. Neither have elements that wait for each other.
    const auto works = [&](const std::string& id) {
        const std::string* at = &id;
        for (std::size_t steps = 0; steps <= rules.size(); ++steps) {
            const auto seen = measured.find(*at);
            const auto rule = rules.find(*at);
            if (seen == measured.end() || !seen->second || rule == rules.end()) return false;
            if (rule->second.enabled_by->empty()) return true;
            at = rule->second.enabled_by;
        }
        return false;
    };
    for (auto& op : ops) {
        const Rule rule = rules.at(op.element_id);
        if (op.picked_up && !rule.enabled_by->empty() && !works(*rule.enabled_by)) {
            op.picked_up = false;
            op.held_by = *rule.enabled_by;
        }
        if (op.picked_up && rule.trips) continue;
        op.relay_operate_time_sec.reset();
        op.breaker_clear_time_sec.reset();
    }
}

} // namespace

bool SELogicEvaluator::evaluate(
    const std::string& expr,
    const std::unordered_map<std::string, bool>& variables) {
    if (expr.empty()) return false;
    BoolParser p(expr, variables);
    return p.parse();
}

std::vector<RelayGroupEvaluation> ProtectionEngine::evaluate_relays(
    const NetworkModel& net,
    const std::vector<RelayGroup>& relay_groups,
    const shortcircuit::FaultResult& fault_result) {
    const std::size_t num_rg = relay_groups.size();
    std::vector<RelayGroupEvaluation> evals(num_rg);
    if (!fault_result.success || num_rg == 0) return evals;

    // Map branch_id -> BranchFaultContribution separately for lines and transformers
    std::unordered_map<int, const shortcircuit::BranchFaultContribution*> line_branch_map;
    std::unordered_map<int, const shortcircuit::BranchFaultContribution*> xfmr_branch_map;
    for (const auto& br : fault_result.branch_contributions) {
        if (br.is_transformer) xfmr_branch_map[br.branch_id] = &br;
        else                   line_branch_map[br.branch_id] = &br;
    }

    // Map bus_id -> BusFaultState
    std::unordered_map<int, const shortcircuit::BusFaultState*> bus_map;
    for (const auto& bs : fault_result.bus_states) {
        bus_map[bs.bus_id] = &bs;
    }

    // Map relay_group_id -> index in evals
    std::unordered_map<int, std::size_t> rg_id_to_idx;
    for (std::size_t i = 0; i < num_rg; ++i) {
        rg_id_to_idx[relay_groups[i].id] = i;
    }

    // Pass 1: Extract CT/VT secondary phasors and evaluate local Overcurrent (50/51/67) & Distance (21P/21G) elements
    for (std::size_t idx = 0; idx < num_rg; ++idx) {
        const auto& rg = relay_groups[idx];
        auto& ev = evals[idx];
        ev.relay_group_id = rg.id;
        ev.relay_group_name = rg.name;
        ev.branch_id = rg.branch_id;

        if (!rg.in_service) continue;

        const auto& target_map = rg.is_transformer ? xfmr_branch_map : line_branch_map;
        auto it_br = target_map.find(rg.branch_id);
        if (it_br == target_map.end()) continue;
        const auto& br = *(it_br->second);
        const auto ends = shortcircuit::branch_end_currents(fault_result, br);
        if (!(rg.at_from_terminal ? ends.from : ends.to)) continue; // the fault holds this breaker open

        ev.terminal_bus_id = rg.at_from_terminal ? br.bus_from : br.bus_to;
        auto it_bus = bus_map.find(ev.terminal_bus_id);
        if (it_bus == bus_map.end()) continue;
        const auto& bus_state = *(it_bus->second);

        // Primary currents (Amps) and voltages (Volts LN)
        const PhaseABC i_pri_amps = rg.at_from_terminal ? br.i_from_abc_amps : br.i_to_abc_amps;
        ev.i_abc_amps = i_pri_amps;
        ev.i_012_amps = i_pri_amps.to_012();
        ev.v_abc_kv = bus_state.v_abc_kv_ln;
        ev.v_012_kv = ev.v_abc_kv.to_012();

        // Pre-fault positive-sequence voltage at this bus for memory polarization
        const PhaseABC v_pre_kv_ln = Seq012{{0.0, 0.0}, units::pu_to_kv_ln(bus_state.v1_pre_pu, bus_state.base_kv), {0.0, 0.0}}.to_abc();

        const auto scaled = [](const PhaseABC& v, Real k) { return PhaseABC{v.a * k, v.b * k, v.c * k}; };

        // 1A. Evaluate Overcurrent Elements (50 / 51 / 67)
        for (const auto& oc : rg.oc_elements) {
            if (!oc.enabled || !oc.transformers.known()) continue;

            const Real to_sec_v = 1000.0 / oc.transformers.vt_ratio();
            const PhaseABC i_sec_abc = scaled(ev.i_abc_amps, 1.0 / oc.transformers.ct_ratio());
            const Seq012 i_sec_012 = i_sec_abc.to_012();
            const PhaseABC v_sec_abc = scaled(ev.v_abc_kv, to_sec_v);

            Real i_op_sec = 0.0;
            std::string loop_label = "ABC";
            if (oc.quantity == OCQuantity::PhaseMaxABC) {
                const Real ia = std::abs(i_sec_abc.a);
                const Real ib = std::abs(i_sec_abc.b);
                const Real ic = std::abs(i_sec_abc.c);
                i_op_sec = std::max({ia, ib, ic});
                loop_label = (ia >= ib && ia >= ic) ? "A" : ((ib >= ic) ? "B" : "C");
            } else if (oc.quantity == OCQuantity::NeutralResidual3I0) {
                i_op_sec = std::abs(3.0 * i_sec_012.v0);
                loop_label = "3I0";
            } else if (oc.quantity == OCQuantity::NegativeSeq3I2) {
                i_op_sec = std::abs(3.0 * i_sec_012.v2);
                loop_label = "3I2";
            } else {
                i_op_sec = std::abs(i_sec_012.v1);
                loop_label = "I1";
            }

            const bool dir_ok = check_oc_direction(oc, v_sec_abc, v_sec_abc.to_012(), scaled(v_pre_kv_ln, to_sec_v), i_sec_abc, i_sec_012);
            const Real mult = (oc.pickup_sec_amps > 0.0) ? (i_op_sec / oc.pickup_sec_amps) : 0.0;

            ElementOperation op{};
            op.element_id = oc.id;
            op.element_type = "OC";
            op.directional_ok = dir_ok;
            op.operating_quantity = i_op_sec;
            op.multiple_of_pickup = mult;
            op.active_loop = loop_label;

            if (dir_ok && !oc.trips) {
                op.picked_up = oc.pickup_sec_amps > 0.0 && mult >= 1.0; // it has no curve
            } else if (dir_ok) {
                if (const auto best_t = operate_time_sec(oc, i_op_sec)) {
                    op.picked_up = true;
                    op.relay_operate_time_sec = *best_t;
                    op.breaker_clear_time_sec = *best_t + rg.breaker_interrupt_time_sec;
                }
            }
            ev.element_ops.push_back(std::move(op));
        }

        // 1B. Compute Phase-to-Phase Apparent Impedances (AB, BC, CA) in Primary Ohms
        const std::array<Complex, 3> v_pri_v = {
            bus_state.v_abc_kv_ln.a * 1000.0,
            bus_state.v_abc_kv_ln.b * 1000.0,
            bus_state.v_abc_kv_ln.c * 1000.0
        };
        const std::array<Complex, 3> v_mem_v = {
            v_pre_kv_ln.a * 1000.0,
            v_pre_kv_ln.b * 1000.0,
            v_pre_kv_ln.c * 1000.0
        };
        const std::array<Complex, 3> i_pri_a = {i_pri_amps.a, i_pri_amps.b, i_pri_amps.c};
        const Complex i0_pri_a = (i_pri_a[0] + i_pri_a[1] + i_pri_a[2]) / 3.0;

        for (std::size_t p = 0; p < 3; ++p) {
            const std::size_t q = (p + 1) % 3;
            const Complex dv = v_pri_v[p] - v_pri_v[q];
            const Complex di = i_pri_a[p] - i_pri_a[q];
            ev.z_phase_loops_pri_ohms[p] = (std::abs(di) > 1e-3) ? (dv / di) : Complex{1e6, 1e6};
        }

        // Default k0 = (Z0 - Z1)/(3*Z1) for ground loop summary
        Complex default_k0{0.667, 0.0};
        if (!rg.distance_zones.empty()) {
            default_k0 = rg.distance_zones.front().k0_factor;
        }
        for (std::size_t p = 0; p < 3; ++p) {
            const Complex i_comp = i_pri_a[p] + 3.0 * default_k0 * i0_pri_a;
            ev.z_ground_loops_pri_ohms[p] = (std::abs(i_comp) > 1e-3) ? (v_pri_v[p] / i_comp) : Complex{1e6, 1e6};
        }

        // Evaluate Distance Zones (21P / 21G)
        for (const auto& dz : rg.distance_zones) {
            if (!dz.enabled || !dz.transformers.known()) continue;
            const Real pri_to_sec_z = dz.transformers.z_ohms_pri_to_sec_factor();
            const Real least_amps = dz.min_current_pct / 100.0 * dz.transformers.ct_primary_amps;

            // Optional parallel-line zero-sequence mutual current compensation 3*k0m*I0_parallel
            // Blocked when |I0_par| > |I0_local| (external fault on the parallel line per IEEE C37.113)
            Complex i0_par_pri_a{0.0, 0.0};
            if (dz.mutual_parallel_line_id >= 0) {
                auto it_par = line_branch_map.find(dz.mutual_parallel_line_id);
                if (it_par != line_branch_map.end()) {
                    const auto& par_br = *(it_par->second);
                    const PhaseABC i_par = (par_br.bus_from == ev.terminal_bus_id)
                        ? par_br.i_from_abc_amps : par_br.i_to_abc_amps;
                    const Complex i0_cand = (i_par.a + i_par.b + i_par.c) / 3.0;
                    if (std::abs(i0_pri_a) >= std::abs(i0_cand) * 0.95) {
                        i0_par_pri_a = i0_cand;
                    }
                }
            }

            // Local sequence directional supervision (32P) using uncompensated local terminal current
            bool dir_32_ok = true;
            if (dz.direction != DirectionMode::NonDirectional && std::abs(ev.i_012_amps.v1) > 1e-4 * dz.transformers.ct_ratio()) {
                const Complex v1_ref = ev.v_012_kv.v1 * phasor_deg(1.0, -dz.line_angle_deg);
                const Real t_32 = (ev.i_012_amps.v1 * std::conj(v1_ref)).real();
                dir_32_ok = (dz.direction == DirectionMode::Forward) ? (t_32 >= 0.0) : (t_32 < 0.0);
            }

            ElementOperation op{};
            op.element_id = dz.id;
            op.element_type = "DIST";
            op.directional_ok = dir_32_ok;
            op.operating_quantity = 1e6;

            const char* phase_names[3] = {"AB", "BC", "CA"};
            const char* gnd_names[3]   = {"AG", "BG", "CG"};
            const Real max_i_pri = std::max({std::abs(i_pri_a[0]), std::abs(i_pri_a[1]), std::abs(i_pri_a[2])});

            for (std::size_t p = 0; p < 3; ++p) {
                const Complex i_comp = i_pri_a[p] + 3.0 * dz.k0_factor * i0_pri_a + 3.0 * dz.k0m_factor * i0_par_pri_a;
                const bool phases = dz.loop_type == DistanceLoopType::Phase21P;
                const bool enough = std::abs(i_pri_a[p]) >= least_amps && (!phases || std::abs(i_pri_a[(p + 1) % 3]) >= least_amps);
                op.loops_pri_ohms[p] = !enough                   ? Complex{1e6, 1e6}
                                       : phases                  ? ev.z_phase_loops_pri_ohms[p]
                                       : std::abs(i_comp) > 1e-3 ? v_pri_v[p] / i_comp
                                                                 : Complex{1e6, 1e6};
            }

            for (std::size_t p = 0; p < 3; ++p) {
                if (!dir_32_ok) break;
                if (std::abs(i_pri_a[p]) < least_amps) continue;
                Complex z_loop_pri{1e6, 1e6};
                Complex v_fault_loop{1.0, 0.0};
                Complex v_mem_loop{1.0, 0.0};
                const char* lbl = "";

                if (dz.loop_type == DistanceLoopType::Phase21P) {
                    const std::size_t q = (p + 1) % 3;
                    if (std::abs(i_pri_a[q]) < least_amps) continue;
                    // Faulted-phase supervision: both phases p and q must carry significant fault current
                    if (std::abs(i_pri_a[p]) >= 0.35 * max_i_pri && std::abs(i_pri_a[q]) >= 0.35 * max_i_pri) {
                        z_loop_pri = op.loops_pri_ohms[p];
                    }
                    v_fault_loop = v_pri_v[p] - v_pri_v[q];
                    v_mem_loop = v_mem_v[p] - v_mem_v[q];
                    lbl = phase_names[p];
                } else {
                    if (std::abs(i_pri_a[p]) >= 0.35 * max_i_pri) z_loop_pri = op.loops_pri_ohms[p];
                    v_fault_loop = v_pri_v[p];
                    v_mem_loop = v_mem_v[p];
                    lbl = gnd_names[p];
                }

                const Complex z_eval = dz.in_primary_ohms ? z_loop_pri : (z_loop_pri * pri_to_sec_z);
                if ( std::abs(z_eval) < op.operating_quantity ) {
                    op.operating_quantity = std::abs(z_eval);
                    op.apparent_impedance_ohms = z_eval;
                    op.active_loop = lbl;
                    op.multiple_of_pickup = (dz.reach_ohms > 0.0) ? (dz.reach_ohms / std::max(1e-6, std::abs(z_eval))) : 0.0;
                }

                if (dz.is_impedance_inside(z_eval, v_fault_loop, v_mem_loop)) {
                    op.picked_up = true;
                    op.apparent_impedance_ohms = z_eval;
                    op.operating_quantity = std::abs(z_eval);
                    op.active_loop = lbl;
                    op.relay_operate_time_sec = dz.delay_sec;
                    op.breaker_clear_time_sec = dz.delay_sec + rg.breaker_interrupt_time_sec;
                    break;
                }
            }
            ev.element_ops.push_back(std::move(op));
        }

        apply_enabling(rg, ev.element_ops);

        // Determine pilot transmit assertions (Permissive TX from Zone 2 / Forward 67N, Blocking TX from Reverse Z3/67R)
        for (const auto& op : ev.element_ops) {
            if (!op.picked_up) continue;
            if (rg.pilot_scheme.scheme_type == PilotSchemeType::PUTT) {
                if (op.element_id.find("Z1") != std::string::npos) {
                    ev.asserts_permissive_tx = true;
                }
            } else if (rg.pilot_scheme.scheme_type == PilotSchemeType::POTT ||
                       rg.pilot_scheme.scheme_type == PilotSchemeType::DCUB) {
                if (op.element_id.find("Z2") != std::string::npos ||
                    op.element_id.find("67") != std::string::npos ||
                    op.element_id.find("Z1") != std::string::npos) {
                    ev.asserts_permissive_tx = true;
                }
            } else if (rg.pilot_scheme.scheme_type == PilotSchemeType::DCB) {
                // Reverse elements send blocking carrier
                if (op.element_id.find("R") != std::string::npos ||
                    op.element_id.find("Z3") != std::string::npos ||
                    op.element_id.find("Z4") != std::string::npos) {
                    ev.asserts_blocking_tx = true;
                }
            }
        }
    }

    // Pass 2: Evaluate Line Differential (87L) & Pilot Logic Schemes (PUTT, POTT, DCB, Custom SELogic)
    for (std::size_t idx = 0; idx < num_rg; ++idx) {
        const auto& rg = relay_groups[idx];
        auto& ev = evals[idx];
        if (!rg.in_service) continue;

        // 2A. Differential Elements (87L / 87T)
        for (const auto& df : rg.diff_elements) {
            if (!df.enabled || df.pickup_diff_sec_amps <= 0.0 || !df.transformers.known()) continue; // not entered yet
            const Real ct_local = df.transformers.ct_ratio();
            ElementOperation op{};
            op.element_id = df.id;
            op.element_type = "DIFF";

            Complex i_loc = ev.i_abc_amps.a / ct_local;
            Complex i_rem{0.0, 0.0};
            if (df.remote_relay_group_id >= 0) {
                auto it_rem = rg_id_to_idx.find(df.remote_relay_group_id);
                if (it_rem != rg_id_to_idx.end()) {
                    // Find phase with largest differential current |I_loc + I_rem|
                    const auto& rem_ev = evals[it_rem->second];
                    const auto [loc, rem] = std::pair{ev.i_abc_amps, rem_ev.i_abc_amps};
                    const Real ct_remote = remote_ct_ratio(relay_groups[it_rem->second], df);
                    if (ct_remote <= 0.0) continue; // not entered yet
                    const std::array<std::tuple<Complex, Complex, const char*>, 3> phases{{
                        {loc.a / ct_local, rem.a / ct_remote, "A"}, {loc.b / ct_local, rem.b / ct_remote, "B"}, {loc.c / ct_local, rem.c / ct_remote, "C"}}};
                    Real most = -1.0;
                    for (const auto& [l, r, phase] : phases) {
                        if (std::abs(l + r) <= most) continue;
                        most = std::abs(l + r);
                        i_loc = l;
                        i_rem = r;
                        op.active_loop = phase;
                    }
                }
            }

            const Real i_diff = std::abs(i_loc + i_rem);
            const Real i_rest = 0.5 * (std::abs(i_loc) + std::abs(i_rem));
            op.operating_quantity = i_diff;
            op.multiple_of_pickup = (df.pickup_diff_sec_amps > 0.0) ? (i_diff / df.pickup_diff_sec_amps) : 0.0;

            if (i_diff >= df.pickup_diff_sec_amps) {
                if (df.is_alpha_plane) {
                    // Alpha-plane ratio r = I_rem / I_loc. For an external through-fault, I_rem = -I_loc => r = 1.0 angle(180 deg).
                    // Restraint region is centered around 180 deg with radius [1/R_max, R_max] and angle sector.
                    if (std::abs(i_loc) < 1e-4) {
                        op.picked_up = true;
                    } else {
                        const Complex ratio = i_rem / i_loc;
                        const Real r_mag = std::abs(ratio);
                        const Real r_ang = std::abs(angle_deg(ratio)); // 180 deg = external through fault
                        const Real half_sector = (360.0 - df.alpha_restraint_angle_deg) * 0.5;
                        const bool inside_restraint =
                            (r_mag >= (1.0 / df.alpha_restraint_ratio) && r_mag <= df.alpha_restraint_ratio) &&
                            (r_ang >= (180.0 - half_sector));
                        op.picked_up = !inside_restraint;
                    }
                } else {
                    // Percentage restraint
                    const Real req_diff = (i_rest <= df.slope_breakpoint_sec_amps)
                        ? ((df.slope1_pct / 100.0) * i_rest)
                        : ((df.slope1_pct / 100.0) * df.slope_breakpoint_sec_amps +
                           (df.slope2_pct / 100.0) * (i_rest - df.slope_breakpoint_sec_amps));
                    op.picked_up = (i_diff >= req_diff);
                }

                if (op.picked_up) {
                    op.relay_operate_time_sec = df.delay_sec;
                    op.breaker_clear_time_sec = df.delay_sec + rg.breaker_interrupt_time_sec;
                }
            }
            ev.element_ops.push_back(std::move(op));
        }

        // 2B. Pilot Scheme & Custom SELogic Evaluation
        const auto& ps = rg.pilot_scheme;
        bool rx_permissive = false;
        bool rx_blocking = false;
        bool remote_breaker_open = false;

        if (ps.remote_relay_group_id >= 0) {
            auto it_rem = rg_id_to_idx.find(ps.remote_relay_group_id);
            if (it_rem != rg_id_to_idx.end()) {
                rx_permissive = evals[it_rem->second].asserts_permissive_tx;
                rx_blocking = evals[it_rem->second].asserts_blocking_tx;
            }
        }
        // Check if remote terminal breaker of this line is open (for POTT Echo logic!)
        for (const auto& l : net.lines()) {
            if (!rg.is_transformer && l.id == rg.branch_id) {
                remote_breaker_open = rg.at_from_terminal ? (!l.breaker_to_closed[0]) : (!l.breaker_from_closed[0]);
                break;
            }
        }
        if (ps.pott_echo_enabled && remote_breaker_open && ev.asserts_permissive_tx) {
            rx_permissive = true;
        }

        if (ps.scheme_type != PilotSchemeType::StepDistanceAndOC) {
            bool local_z2_or_67_picked_up = false;
            for (const auto& op : ev.element_ops) {
                if (op.picked_up && (op.element_id.find("Z2") != std::string::npos ||
                                     op.element_id.find("67") != std::string::npos)) {
                    local_z2_or_67_picked_up = true;
                    break;
                }
            }

            if ((ps.scheme_type == PilotSchemeType::PUTT ||
                 ps.scheme_type == PilotSchemeType::POTT ||
                 ps.scheme_type == PilotSchemeType::DCUB) &&
                local_z2_or_67_picked_up && rx_permissive) {
                ElementOperation scheme_op{};
                scheme_op.element_id = (ps.scheme_type == PilotSchemeType::PUTT) ? "PUTT_TRIP" : "POTT_TRIP";
                scheme_op.element_type = "SCHEME";
                scheme_op.picked_up = true;
                scheme_op.relay_operate_time_sec = ps.channel_delay_sec;
                scheme_op.breaker_clear_time_sec = ps.channel_delay_sec + rg.breaker_interrupt_time_sec;
                ev.element_ops.push_back(std::move(scheme_op));
            } else if (ps.scheme_type == PilotSchemeType::DCB && local_z2_or_67_picked_up && !rx_blocking) {
                ElementOperation scheme_op{};
                scheme_op.element_id = "DCB_UNBLOCKED_TRIP";
                scheme_op.element_type = "SCHEME";
                scheme_op.picked_up = true;
                scheme_op.relay_operate_time_sec = ps.dcb_coord_delay_sec;
                scheme_op.breaker_clear_time_sec = ps.dcb_coord_delay_sec + rg.breaker_interrupt_time_sec;
                ev.element_ops.push_back(std::move(scheme_op));
            }
        }

        // Custom SELogic Boolean Equation Evaluation
        if (!ps.custom_trip_equation.empty()) {
            std::unordered_map<std::string, bool> logic_vars;
            logic_vars["RX_PERM"] = rx_permissive;
            logic_vars["RX_BLK"] = rx_blocking;
            for (const auto& op : ev.element_ops) {
                logic_vars[op.element_id] = op.picked_up;
            }
            if (SELogicEvaluator::evaluate(ps.custom_trip_equation, logic_vars)) {
                ElementOperation sel_op{};
                sel_op.element_id = "SELOGIC_TRIP";
                sel_op.element_type = "SCHEME";
                sel_op.picked_up = true;
                sel_op.relay_operate_time_sec = ps.channel_delay_sec;
                sel_op.breaker_clear_time_sec = ps.channel_delay_sec + rg.breaker_interrupt_time_sec;
                ev.element_ops.push_back(std::move(sel_op));
            }
        }

        // Identify fastest operating element in this RelayGroup
        for (const auto& op : ev.element_ops) {
            if (op.picked_up && op.relay_operate_time_sec && *op.relay_operate_time_sec < ev.fastest_relay_time_sec) {
                ev.will_trip = true;
                ev.fastest_element_id = op.element_id;
                ev.fastest_relay_time_sec = *op.relay_operate_time_sec;
                ev.fastest_breaker_clear_time_sec = *op.breaker_clear_time_sec;
            }
        }
    }

    return evals;
}

SteppedEventReport ProtectionEngine::run_stepped_event(
    const NetworkModel& net,
    const std::vector<RelayGroup>& relay_groups,
    const shortcircuit::FaultSpec& fault_spec,
    const shortcircuit::ShortCircuitOptions& sc_options,
    int max_steps) {
    SteppedEventReport report{};
    NetworkModel work_net = net;
    std::vector<RelayGroup> active_relays = relay_groups;
    shortcircuit::FaultSpec current_spec = fault_spec;

    const Real freq = work_net.frequency_hz();
    Real current_time_sec = 0.0;

    for (int step = 0; step < max_steps; ++step) {
        const auto fault_res = shortcircuit::ShortCircuitSolver::simulate_fault(work_net, current_spec, sc_options);
        if (!fault_res.success) break;

        if (step == 0) {
            report.timeline.push_back(SteppedEventRecord{
                0, 0.0, 0.0, SteppedEventType::FaultInception, -1, "SYSTEM", "FAULT",
                current_spec.target_line_id, fault_res.effective_fault_bus_id,
                fault_res.max_phase_fault_amps, 0.0,
                "Fault inception (" + std::to_string(static_cast<int>(fault_res.max_phase_fault_amps)) + " A)"
            });
        }

        // Check if fault current has dropped to ~0 (fault isolated!)
        if (fault_res.max_phase_fault_amps < 1.0) {
            report.fault_isolated = true;
            report.total_clearing_time_sec = current_time_sec;
            report.total_clearing_cycles = current_time_sec * freq;
            report.timeline.push_back(SteppedEventRecord{
                step, current_time_sec, current_time_sec * freq, SteppedEventType::FaultCleared,
                -1, "SYSTEM", "CLEARED", current_spec.target_line_id, fault_res.effective_fault_bus_id,
                0.0, 0.0, "Fault completely isolated from all sources"
            });
            break;
        }

        auto evals = evaluate_relays(work_net, active_relays, fault_res);
        report.snapshots.push_back(SteppedEventStepSnapshot{step, current_time_sec, fault_res, evals});
        report.total_steps = step + 1;

        // Find the earliest breaker clearing event among all active relays that haven't tripped yet
        Real earliest_clear_dt = 1e9;
        for (const auto& ev : evals) {
            if (ev.will_trip && ev.fastest_breaker_clear_time_sec < earliest_clear_dt) {
                earliest_clear_dt = ev.fastest_breaker_clear_time_sec;
            }
        }

        if (earliest_clear_dt >= 1e8) {
            // No remaining relays will trip
            break;
        }

        // Trip all relays that assert a trip command before the earliest breaker finishes parting its contacts
        bool any_breaker_opened = false;
        Real step_max_clear_dt = earliest_clear_dt;
        for (std::size_t idx = 0; idx < evals.size(); ++idx) {
            const auto& ev = evals[idx];
            if (!ev.will_trip) continue;
            if (ev.fastest_relay_time_sec <= earliest_clear_dt + 0.002) {
                step_max_clear_dt = std::max(step_max_clear_dt, ev.fastest_breaker_clear_time_sec);
                const Real t_trip = current_time_sec + ev.fastest_relay_time_sec;
                const Real t_open = current_time_sec + ev.fastest_breaker_clear_time_sec;

                report.timeline.push_back(SteppedEventRecord{
                    step + 1, t_trip, t_trip * freq, SteppedEventType::RelayTripCommand,
                    ev.relay_group_id, ev.relay_group_name, ev.fastest_element_id,
                    ev.branch_id, ev.terminal_bus_id, fault_res.max_phase_fault_amps,
                    0.0, ev.relay_group_name + " element " + ev.fastest_element_id + " asserted TRIP"
                });

                report.timeline.push_back(SteppedEventRecord{
                    step + 1, t_open, t_open * freq, SteppedEventType::BreakerOpened,
                    ev.relay_group_id, ev.relay_group_name, ev.fastest_element_id,
                    ev.branch_id, ev.terminal_bus_id, fault_res.max_phase_fault_amps,
                    0.0, "Breaker opened at " + ev.relay_group_name
                });

                // Open the corresponding branch terminal in work_net and disable this relay group
                active_relays[idx].in_service = false;
                const bool from_side = active_relays[idx].at_from_terminal;
                const int br_id = active_relays[idx].branch_id;

                for (auto& line : work_net.lines_mut()) {
                    if (line.id == br_id) {
                        if (from_side) line.breaker_from_closed = {false, false, false};
                        else           line.breaker_to_closed   = {false, false, false};

                        if ((current_spec.location_kind == shortcircuit::FaultLocationKind::SlidingLine ||
                             current_spec.location_kind == shortcircuit::FaultLocationKind::LineEndFrom ||
                             current_spec.location_kind == shortcircuit::FaultLocationKind::LineEndTo) &&
                            current_spec.target_line_id == br_id) {
                            if (!line.breaker_from_closed[0] && !line.breaker_to_closed[0]) {
                                // Both ends of the faulted line are now open => Fault is cleared!
                                report.fault_isolated = true;
                                report.total_clearing_time_sec = current_time_sec + step_max_clear_dt;
                                report.total_clearing_cycles = report.total_clearing_time_sec * freq;
                                report.timeline.push_back(SteppedEventRecord{
                                    step + 1, report.total_clearing_time_sec, report.total_clearing_cycles, SteppedEventType::FaultCleared,
                                    -1, "SYSTEM", "CLEARED", br_id, fault_res.effective_fault_bus_id,
                                    0.0, 0.0, "Both line terminals opened — fault isolated"
                                });
                            }
                        }
                    }
                }
                any_breaker_opened = true;
            }
        }

        current_time_sec += step_max_clear_dt;
        if (report.fault_isolated || !any_breaker_opened) break;
    }

    return report;
}

} // namespace vale::protection
