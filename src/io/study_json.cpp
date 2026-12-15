#include <vale/io/json.hpp>
#include <vale/io/model_io.hpp>

#include <array>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <limits>
#include <set>
#include <sstream>
#include <stdexcept>
#include <type_traits>

namespace vale::io {

namespace {

using json::Array;
using json::Object;
using json::Value;

constexpr const char* kFormat = "vale-study";
constexpr int kVersion = 2;

// ---------------------------------------------------------------------------
// Each type's fields are listed once, in a fields() overload. Writer and Reader
// both walk that list, so a field cannot be saved but not loaded. When a struct
// gains a member, add it here.
// ---------------------------------------------------------------------------

template <class V> void fields(V& v, DiagramPoint& o) { v("x", o.x); v("y", o.y); }

template <class V> void fields(V& v, BranchGraphic& o) {
    v("from_offset", o.from_offset); v("to_offset", o.to_offset); v("bends", o.bends); v("placed", o.placed);
}

template <class V> void fields(V& v, EquipmentGraphic& o) {
    v("offset", o.offset); v("side", o.side); v("placed", o.placed);
}

template <class V> void fields(V& v, Xfmr3Graphic& o) {
    v("center", o.center);
    v("offset_p", o.offsets[0]); v("offset_s", o.offsets[1]); v("offset_t", o.offsets[2]);
    v("placed", o.placed);
}

template <class V> void fields(V& v, Substation& o) {
    v("id", o.id); v("name", o.name); v("latitude", o.latitude); v("longitude", o.longitude);
}

template <class V> void fields(V& v, Bus& o) {
    v("id", o.id); v("name", o.name); v("base_kv", o.base_kv); v("type", o.type, BusType::Isolated);
    v("area", o.area); v("zone", o.zone); v("substation_id", o.substation_id);
    v("v_mag_pu", o.v_mag_pu); v("v_ang_deg", o.v_ang_deg); v("v_min_pu", o.v_min_pu); v("v_max_pu", o.v_max_pu);
    v("pos_x", o.pos_x); v("pos_y", o.pos_y); v("has_pos", o.has_position);
    v("bar_length", o.bar_length); v("bar_vertical", o.bar_vertical);
}

template <class V> void fields(V& v, TransmissionLine& o) {
    v("id", o.id); v("name", o.name); v("ckt", o.circuit_id); v("bus_from", o.bus_from); v("bus_to", o.bus_to);
    v("r1_pu", o.r1_pu); v("x1_pu", o.x1_pu); v("b1_pu", o.b1_pu);
    v("r2_pu", o.r2_pu); v("x2_pu", o.x2_pu); v("b2_pu", o.b2_pu);
    v("r0_pu", o.r0_pu); v("x0_pu", o.x0_pu); v("b0_pu", o.b0_pu);
    v("length_miles", o.length_miles); v("long_line_correction", o.use_long_line_correction);
    v("rate_a_mva", o.rate_a_mva); v("rate_b_mva", o.rate_b_mva); v("rate_c_mva", o.rate_c_mva);
    v("breaker_from_closed", o.breaker_from_closed); v("breaker_to_closed", o.breaker_to_closed);
    v("in_service", o.in_service); v("graphic", o.graphic);
}

template <class V> void fields(V& v, MutualCouplingPair& o) {
    v("id", o.id); v("line1_id", o.line1_id); v("line2_id", o.line2_id);
    v("from_pct_1", o.from_pct_1); v("to_pct_1", o.to_pct_1);
    v("from_pct_2", o.from_pct_2); v("to_pct_2", o.to_pct_2);
    v("rm0_pu", o.rm0_pu); v("xm0_pu", o.xm0_pu);
}

template <class V> void fields(V& v, Transformer2W& o) {
    v("id", o.id); v("name", o.name); v("ckt", o.circuit_id);
    v("bus_primary", o.bus_primary); v("bus_secondary", o.bus_secondary);
    v("r1_pu", o.r1_pu); v("x1_pu", o.x1_pu); v("r0_pu", o.r0_pu); v("x0_pu", o.x0_pu);
    v("g_mag_pu", o.g_mag_pu); v("b_mag_pu", o.b_mag_pu);
    v("conn_primary", o.conn_primary, WindingConnection::Auto);
    v("conn_secondary", o.conn_secondary, WindingConnection::Auto);
    v("rg_primary_pu", o.rg_primary_pu); v("xg_primary_pu", o.xg_primary_pu);
    v("rg_secondary_pu", o.rg_secondary_pu); v("xg_secondary_pu", o.xg_secondary_pu);
    v("has_buried_tertiary_delta", o.has_buried_tertiary_delta);
    v("r0_tertiary_pu", o.r0_tertiary_pu); v("x0_tertiary_pu", o.x0_tertiary_pu);
    v("tap_primary_pu", o.tap_primary_pu); v("tap_secondary_pu", o.tap_secondary_pu);
    v("phase_shift_deg", o.phase_shift_deg);
    v("ultc_enabled", o.ultc_enabled); v("controlled_bus", o.controlled_bus);
    v("v_target_pu", o.v_target_pu); v("v_deadband_pu", o.v_deadband_pu);
    v("tap_min_pu", o.tap_min_pu); v("tap_max_pu", o.tap_max_pu); v("tap_step_pu", o.tap_step_pu);
    v("rate_a_mva", o.rate_a_mva); v("mva_base", o.mva_base); v("in_service", o.in_service);
    v("graphic", o.graphic);
}

template <class V> void fields(V& v, Transformer3W& o) {
    v("id", o.id); v("name", o.name);
    v("bus_primary", o.bus_primary); v("bus_secondary", o.bus_secondary); v("bus_tertiary", o.bus_tertiary);
    v("z1_p_pu", o.z1_p_pu); v("z1_s_pu", o.z1_s_pu); v("z1_t_pu", o.z1_t_pu);
    v("z0_p_pu", o.z0_p_pu); v("z0_s_pu", o.z0_s_pu); v("z0_t_pu", o.z0_t_pu);
    v("conn_primary", o.conn_primary, WindingConnection::Auto);
    v("conn_secondary", o.conn_secondary, WindingConnection::Auto);
    v("conn_tertiary", o.conn_tertiary, WindingConnection::Auto);
    v("zg_primary_pu", o.zg_primary_pu); v("zg_secondary_pu", o.zg_secondary_pu);
    v("zg_tertiary_pu", o.zg_tertiary_pu);
    v("tap_primary_pu", o.tap_primary_pu); v("tap_secondary_pu", o.tap_secondary_pu);
    v("tap_tertiary_pu", o.tap_tertiary_pu);
    v("in_service", o.in_service); v("graphic", o.graphic);
}

template <class V> void fields(V& v, Generator& o) {
    v("id", o.id); v("name", o.name); v("bus_id", o.bus_id);
    v("p_mw", o.p_mw); v("q_mvar", o.q_mvar); v("q_min_mvar", o.q_min_mvar); v("q_max_mvar", o.q_max_mvar);
    v("v_set_pu", o.v_set_pu); v("mva_base", o.mva_base);
    v("ra_pu", o.ra_pu); v("xd_sub_pu", o.xd_sub_pu); v("xd_tran_pu", o.xd_tran_pu); v("xd_sync_pu", o.xd_sync_pu);
    v("r2_pu", o.r2_pu); v("x2_pu", o.x2_pu); v("r0_pu", o.r0_pu); v("x0_pu", o.x0_pu);
    v("rn_pu", o.rn_pu); v("xn_pu", o.xn_pu); v("grounded", o.grounded); v("in_service", o.in_service);
    v("graphic", o.graphic);
}

template <class V> void fields(V& v, InverterBasedResource& o) {
    v("id", o.id); v("name", o.name); v("bus_id", o.bus_id);
    v("p_mw", o.p_mw); v("q_mvar", o.q_mvar); v("v_set_pu", o.v_set_pu);
    v("q_min_mvar", o.q_min_mvar); v("q_max_mvar", o.q_max_mvar); v("mva_rating", o.mva_rating);
    v("i_max_pu", o.i_max_pu); v("k_v1", o.k_v1); v("k_v2", o.k_v2);
    v("inject_negative_sequence", o.inject_negative_sequence); v("reactive_priority", o.reactive_priority);
    v("in_service", o.in_service); v("graphic", o.graphic);
}

template <class V> void fields(V& v, Load& o) {
    v("id", o.id); v("name", o.name); v("bus_id", o.bus_id); v("p_mw", o.p_mw); v("q_mvar", o.q_mvar);
    v("zip_z_frac", o.zip_z_frac); v("zip_i_frac", o.zip_i_frac); v("zip_p_frac", o.zip_p_frac);
    v("include_in_short_circuit", o.include_in_short_circuit); v("grounded_wye", o.grounded_wye);
    v("in_service", o.in_service); v("graphic", o.graphic);
}

template <class V> void fields(V& v, Shunt& o) {
    v("id", o.id); v("name", o.name); v("bus_id", o.bus_id); v("g_mw", o.g_mw); v("b_mvar", o.b_mvar);
    v("grounded_wye", o.grounded_wye); v("in_service", o.in_service); v("graphic", o.graphic);
}

template <class V> void fields(V& v, protection::InstrumentTransformers& o) {
    v("ct_primary_amps", o.ct_primary_amps); v("ct_secondary_amps", o.ct_secondary_amps);
    v("vt_primary_kv_ll", o.vt_primary_kv_ll); v("vt_secondary_v_ll", o.vt_secondary_v_ll);
}

template <class V> void fields(V& v, protection::OvercurrentElement& o) {
    v("id", o.id); v("quantity", o.quantity, protection::OCQuantity::PositiveSeqI1);
    v("curve", o.curve, protection::TCCCurveType::CustomTabular);
    v("pickup_sec_amps", o.pickup_sec_amps); v("time_dial", o.time_dial);
    v("min_definite_time_sec", o.min_definite_time_sec);
    v("inst_enabled", o.inst_enabled); v("inst_pickup_sec_amps", o.inst_pickup_sec_amps);
    v("inst_delay_sec", o.inst_delay_sec);
    v("direction", o.direction, protection::DirectionMode::Reverse);
    v("polarization", o.polarization, protection::PolarizationMethod::DualPolarized); v("mta_deg", o.mta_deg);
    v("custom_a", o.custom_a); v("custom_b", o.custom_b); v("custom_p", o.custom_p); v("custom_c", o.custom_c);
    v("tabular_points", o.tabular_points); v("enabled", o.enabled);
}

template <class V> void fields(V& v, protection::DistanceZone& o) {
    v("id", o.id); v("zone_number", o.zone_number);
    v("loop_type", o.loop_type, protection::DistanceLoopType::Ground21G);
    v("shape", o.shape, protection::DistanceZoneShape::Quadrilateral);
    v("direction", o.direction, protection::DirectionMode::Reverse);
    v("reach_ohms", o.reach_ohms); v("line_angle_deg", o.line_angle_deg);
    v("reverse_offset_ohms", o.reverse_offset_ohms); v("delay_sec", o.delay_sec);
    v("in_primary_ohms", o.in_primary_ohms); v("memory_polarization_factor", o.memory_polarization_factor);
    v("quad_r_right_ohms", o.quad_r_right_ohms); v("quad_r_left_ohms", o.quad_r_left_ohms);
    v("quad_tilt_deg", o.quad_tilt_deg);
    v("k0_factor", o.k0_factor); v("k0m_factor", o.k0m_factor);
    v("mutual_parallel_line_id", o.mutual_parallel_line_id);
    v("load_encroachment_enabled", o.load_encroachment_enabled);
    v("min_load_impedance_ohms", o.min_load_impedance_ohms); v("max_load_angle_deg", o.max_load_angle_deg);
    v("enabled", o.enabled);
}

template <class V> void fields(V& v, protection::DifferentialElement& o) {
    v("id", o.id); v("is_alpha_plane", o.is_alpha_plane); v("remote_relay_group_id", o.remote_relay_group_id);
    v("pickup_diff_sec_amps", o.pickup_diff_sec_amps);
    v("alpha_restraint_ratio", o.alpha_restraint_ratio); v("alpha_restraint_angle_deg", o.alpha_restraint_angle_deg);
    v("slope1_pct", o.slope1_pct); v("slope2_pct", o.slope2_pct);
    v("slope_breakpoint_sec_amps", o.slope_breakpoint_sec_amps); v("delay_sec", o.delay_sec); v("enabled", o.enabled);
}

template <class V> void fields(V& v, protection::PilotSchemeConfig& o) {
    v("scheme_type", o.scheme_type, protection::PilotSchemeType::DCUB);
    v("remote_relay_group_id", o.remote_relay_group_id); v("channel_delay_sec", o.channel_delay_sec);
    v("dcb_coord_delay_sec", o.dcb_coord_delay_sec); v("pott_echo_enabled", o.pott_echo_enabled);
    v("breaker_failure_enabled", o.breaker_failure_enabled);
    v("breaker_failure_delay_sec", o.breaker_failure_delay_sec); v("custom_trip_equation", o.custom_trip_equation);
}

template <class V> void fields(V& v, protection::RelayGroup& o) {
    v("id", o.id); v("name", o.name); v("branch_id", o.branch_id); v("is_transformer", o.is_transformer);
    v("at_from_terminal", o.at_from_terminal); v("transformers", o.transformers);
    v("breaker_interrupt_time_sec", o.breaker_interrupt_time_sec);
    v("oc_elements", o.oc_elements); v("distance_zones", o.distance_zones); v("diff_elements", o.diff_elements);
    v("pilot_scheme", o.pilot_scheme); v("in_service", o.in_service);
}

// ---------------------------------------------------------------------------

struct Writer {
    Object out;

    void operator()(const char* key, bool& v) { out.emplace_back(key, Value{v}); }
    void operator()(const char* key, int& v) { out.emplace_back(key, Value{static_cast<double>(v)}); }
    void operator()(const char* key, double& v) { out.emplace_back(key, Value{v}); }
    void operator()(const char* key, std::string& v) { out.emplace_back(key, Value{v}); }
    void operator()(const char* key, Complex& v) { out.emplace_back(key, pair(v.real(), v.imag())); }
    void operator()(const char* key, std::array<bool, 3>& v) {
        out.emplace_back(key, Value{Array{Value{v[0]}, Value{v[1]}, Value{v[2]}}});
    }
    void operator()(const char* key, std::vector<std::pair<Real, Real>>& v) {
        Array arr;
        for (const auto& p : v) arr.push_back(pair(p.first, p.second));
        out.emplace_back(key, Value{std::move(arr)});
    }
    template <class E>
    void operator()(const char* key, E& v, E /*last*/) {
        static_assert(std::is_enum_v<E>);
        out.emplace_back(key, Value{static_cast<double>(v)});
    }
    template <class T>
    void operator()(const char* key, T& v) { out.emplace_back(key, describe(v)); }
    template <class T>
    void operator()(const char* key, std::vector<T>& v) {
        Array arr;
        for (const auto& item : v) arr.push_back(describe(item));
        out.emplace_back(key, Value{std::move(arr)});
    }

    static Value pair(double a, double b) { return Value{Array{Value{a}, Value{b}}}; }

    template <class T>
    static Value describe(T item) {
        Writer w;
        fields(w, item);
        return Value{std::move(w.out)};
    }
};

/// Missing keys keep the struct's default, so files from older versions still open.
struct Reader {
    const Object& in;
    std::string where;

    [[noreturn]] void fail(const std::string& key, const char* what) const {
        throw std::runtime_error((where.empty() ? "" : where + ": ") + "\"" + key + "\" " + what);
    }

    double number(const Value& v, const char* key) const {
        const auto* d = std::get_if<double>(&v.data);
        if (!d) fail(key, "should be a number");
        return *d;
    }

    int integer(const Value& v, const char* key) const {
        const double d = number(v, key);
        if (d != std::floor(d) || std::abs(d) > std::numeric_limits<int>::max()) fail(key, "should be a whole number");
        return static_cast<int>(d);
    }

    const Array& list(const Value& v, const char* key) const {
        if (!v.array()) fail(key, "should be a list");
        return *v.array();
    }

    std::pair<double, double> pair(const Value& v, const char* key) const {
        const Array& a = list(v, key);
        if (a.size() != 2) fail(key, "should be a pair of numbers");
        return {number(a[0], key), number(a[1], key)};
    }

    bool flag(const Value& v, const char* key) const {
        if (const auto* b = std::get_if<bool>(&v.data)) return *b;
        return number(v, key) != 0.0; // version 1 wrote some flags as 0/1
    }

    void operator()(const char* key, bool& v) {
        if (const auto* f = json::find(in, key)) v = flag(*f, key);
    }
    void operator()(const char* key, int& v) {
        if (const auto* f = json::find(in, key)) v = integer(*f, key);
    }
    void operator()(const char* key, double& v) {
        if (const auto* f = json::find(in, key)) v = number(*f, key);
    }
    void operator()(const char* key, std::string& v) {
        const auto* f = json::find(in, key);
        if (!f) return;
        const auto* s = std::get_if<std::string>(&f->data);
        if (!s) fail(key, "should be text");
        v = *s;
    }
    void operator()(const char* key, Complex& v) {
        if (const auto* f = json::find(in, key)) {
            const auto p = pair(*f, key);
            v = {p.first, p.second};
        }
    }
    void operator()(const char* key, std::array<bool, 3>& v) {
        const auto* f = json::find(in, key);
        if (!f) return;
        const Array& a = list(*f, key);
        if (a.size() != 3) fail(key, "should list three true/false values");
        for (std::size_t i = 0; i < 3; ++i) v[i] = flag(a[i], key);
    }
    void operator()(const char* key, std::vector<std::pair<Real, Real>>& v) {
        const auto* f = json::find(in, key);
        if (!f) return;
        v.clear();
        for (const auto& item : list(*f, key)) v.push_back(pair(item, key));
    }
    template <class E>
    void operator()(const char* key, E& v, E last) {
        const auto* f = json::find(in, key);
        if (!f) return;
        const int i = integer(*f, key);
        if (i < 0 || i > static_cast<int>(last)) fail(key, "has an unknown value");
        v = static_cast<E>(i);
    }
    template <class T>
    void operator()(const char* key, T& v) {
        const auto* f = json::find(in, key);
        if (!f) return;
        if (!f->object()) fail(key, "should be an object");
        Reader r{*f->object(), where};
        fields(r, v);
    }
    template <class T>
    void operator()(const char* key, std::vector<T>& v) {
        const auto* f = json::find(in, key);
        if (!f) return;
        const Array& a = list(*f, key);
        v.clear();
        for (std::size_t i = 0; i < a.size(); ++i) {
            if (!a[i].object()) fail(key, "should contain objects");
            Reader r{*a[i].object(), (where.empty() ? "" : where + ", ") + key + " entry " + std::to_string(i + 1)};
            T item{};
            fields(r, item);
            v.push_back(std::move(item));
        }
    }
};

template <class T>
void write_section(std::string& out, const char* name, const std::vector<T>& items, bool last = false) {
    out += "  \"";
    out += name;
    out += "\": [";
    for (std::size_t i = 0; i < items.size(); ++i) {
        out += i ? ",\n    " : "\n    ";
        json::write(out, Writer::describe(items[i]));
    }
    out += items.empty() ? "]" : "\n  ]";
    out += last ? "\n" : ",\n";
}

template <class T>
std::set<int> unique_ids(const std::vector<T>& items, const std::string& what) {
    std::set<int> ids;
    for (const auto& item : items) {
        if (item.id < 1) throw std::runtime_error("A " + what + " has no valid number.");
        if (!ids.insert(item.id).second) {
            throw std::runtime_error("Two entries share " + what + " number " + std::to_string(item.id) + ".");
        }
    }
    return ids;
}

void check_references(const SystemStudyBundle& s) {
    const auto& net = s.network;
    const auto need = [&net](int bus, const std::string& what, int id) {
        if (!net.bus_index(bus)) {
            throw std::runtime_error(what + " " + std::to_string(id) + " is connected to bus " + std::to_string(bus) +
                                     ", which is not in the file.");
        }
    };
    unique_ids(net.substations(), "substation");
    const auto line_ids = unique_ids(net.lines(), "line");
    const auto xfmr_ids = unique_ids(net.transformers_2w(), "transformer");
    unique_ids(net.transformers_3w(), "three-winding transformer");
    unique_ids(net.generators(), "generator");
    unique_ids(net.ibrs(), "inverter");
    unique_ids(net.loads(), "load");
    unique_ids(net.shunts(), "shunt");
    unique_ids(net.mutuals(), "mutual coupling");
    unique_ids(s.relay_groups, "relay group");

    for (const auto& l : net.lines()) {
        need(l.bus_from, "Line", l.id);
        need(l.bus_to, "Line", l.id);
    }
    for (const auto& x : net.transformers_2w()) {
        need(x.bus_primary, "Transformer", x.id);
        need(x.bus_secondary, "Transformer", x.id);
    }
    for (const auto& x : net.transformers_3w()) {
        need(x.bus_primary, "Three-winding transformer", x.id);
        need(x.bus_secondary, "Three-winding transformer", x.id);
        need(x.bus_tertiary, "Three-winding transformer", x.id);
    }
    for (const auto& g : net.generators()) need(g.bus_id, "Generator", g.id);
    for (const auto& i : net.ibrs()) need(i.bus_id, "Inverter", i.id);
    for (const auto& l : net.loads()) need(l.bus_id, "Load", l.id);
    for (const auto& sh : net.shunts()) need(sh.bus_id, "Shunt", sh.id);
    for (const auto& m : net.mutuals()) {
        if (!line_ids.count(m.line1_id) || !line_ids.count(m.line2_id)) {
            throw std::runtime_error("Mutual coupling " + std::to_string(m.id) +
                                     " refers to a line that is not in the file.");
        }
    }
    for (const auto& rg : s.relay_groups) {
        if (!(rg.is_transformer ? xfmr_ids : line_ids).count(rg.branch_id)) {
            throw std::runtime_error("Relay group " + std::to_string(rg.id) +
                                     " refers to a branch that is not in the file.");
        }
    }
}

std::filesystem::path utf8_path(const std::string& p) {
    return std::filesystem::path(std::u8string(p.begin(), p.end()));
}

} // namespace

std::string JsonModelIO::to_json_string(
    const NetworkModel& net,
    const std::vector<protection::RelayGroup>& relays) {
    std::string out = std::string("{\n  \"format\": \"") + kFormat + "\",\n  \"version\": " +
                      std::to_string(kVersion) + ",\n  \"base_mva\": ";
    json::write(out, Value{net.base_mva()});
    out += ",\n  \"frequency_hz\": ";
    json::write(out, Value{net.frequency_hz()});
    out += ",\n";
    write_section(out, "substations", net.substations());
    write_section(out, "buses", net.buses());
    write_section(out, "lines", net.lines());
    write_section(out, "mutuals", net.mutuals());
    write_section(out, "transformers_2w", net.transformers_2w());
    write_section(out, "transformers_3w", net.transformers_3w());
    write_section(out, "generators", net.generators());
    write_section(out, "ibrs", net.ibrs());
    write_section(out, "loads", net.loads());
    write_section(out, "shunts", net.shunts());
    write_section(out, "relay_groups", relays, true);
    out += "}\n";
    return out;
}

SystemStudyBundle JsonModelIO::from_json_string(const std::string& json_text) {
    const Value doc = json::parse(json_text);
    if (!doc.object()) throw std::runtime_error("This is not a Vale study file.");
    Reader r{*doc.object(), ""};

    std::string format;
    int version = 1;
    r("format", format);
    r("version", version);
    const bool recognized = format.empty() ? json::find(*doc.object(), "buses") != nullptr : format == kFormat;
    if (!recognized) throw std::runtime_error("This is not a Vale study file.");
    if (version > kVersion) throw std::runtime_error("This file was saved by a newer version of Vale.");

    SystemStudyBundle s;
    double base = 100.0;
    double freq = 60.0;
    r("base_mva", base);
    r("frequency_hz", freq);
    if (base <= 0.0 || freq <= 0.0) throw std::runtime_error("The system base MVA and frequency must be positive.");
    s.network.set_base_mva(base);
    s.network.set_frequency_hz(freq);

    std::vector<Bus> buses;
    r("buses", buses);
    unique_ids(buses, "bus");
    for (auto& b : buses) s.network.add_bus(std::move(b));
    r("substations", s.network.substations_mut());
    r("lines", s.network.lines_mut());
    r("mutuals", s.network.mutuals_mut());
    r("transformers_2w", s.network.transformers_2w_mut());
    r("transformers_3w", s.network.transformers_3w_mut());
    r("generators", s.network.generators_mut());
    r("ibrs", s.network.ibrs_mut());
    r("loads", s.network.loads_mut());
    r("shunts", s.network.shunts_mut());

    if (version < 2) {
        for (auto& l : s.network.lines_mut()) {
            l.r2_pu = l.r1_pu;
            l.x2_pu = l.x1_pu;
            l.b2_pu = l.b1_pu;
        }
        s.warnings.emplace_back(
            "This file was saved by an early version of Vale, which did not store loads, shunts, inverters, "
            "substations, three-winding transformers, transformer taps, tertiaries and ratings, or relay settings. "
            "Re-enter them before relying on any results.");
    } else {
        r("relay_groups", s.relay_groups);
    }
    check_references(s);
    return s;
}

bool JsonModelIO::save_file(
    const std::string& filepath,
    const NetworkModel& net,
    const std::vector<protection::RelayGroup>& relays) {
    // Write beside the target and swap, so a failed save never destroys the previous file.
    const std::string text = to_json_string(net, relays);
    const auto target = utf8_path(filepath);
    auto temp = target;
    temp += ".tmp";
    std::error_code ec;
    {
        std::ofstream ofs(temp, std::ios::binary | std::ios::trunc);
        ofs << text;
        ofs.close();
        if (!ofs) {
            std::filesystem::remove(temp, ec);
            return false;
        }
    }
    std::filesystem::rename(temp, target, ec);
    if (!ec) return true;
    std::error_code ignored;
    std::filesystem::remove(temp, ignored);
    return false;
}

SystemStudyBundle JsonModelIO::load_file(const std::string& filepath) {
    std::ifstream ifs(utf8_path(filepath), std::ios::binary);
    if (!ifs) throw std::runtime_error("The file could not be opened.");
    std::ostringstream ss;
    ss << ifs.rdbuf();
    return from_json_string(ss.str());
}

} // namespace vale::io
