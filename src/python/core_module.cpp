// vail._core: the C++ model and solvers, as plain Python values. The friendly interface is in python/vail.
//
// Uses only Python's stable ABI. Every study passed to a solver is copied first, so the interpreter lock can be
// released while solving.

#include <Python.h>

#include <io/study_fields.hpp>
#include <vail/core/benchmarks.hpp>
#include <vail/core/parallel.hpp>
#include <vail/edit/records.hpp>
#include <vail/edit/relay_edit.hpp>
#include <vail/edit/study_edit.hpp>
#include <vail/project/compare.hpp>
#include <vail/project/history.hpp>
#include <vail/project/issued.hpp>
#include <vail/project/merge.hpp>
#include <vail/project/model_file.hpp>
#include <vail/powerflow/power_flow_solver.hpp>
#include <vail/protection/coordination.hpp>
#include <vail/protection/damage.hpp>
#include <vail/protection/stepped_event.hpp>
#include <vail/shortcircuit/short_circuit_solver.hpp>
#include <vail/edit/diagram.hpp>
#include <vail/study/results.hpp>
#include <vail/study/trajectory.hpp>
#include <vail/study/trip_times.hpp>
#include <vail/study/run.hpp>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <exception>
#include <filesystem>
#include <map>
#include <memory>
#include <type_traits>
#include <unordered_map>

using namespace vail;
using edit::Study;

namespace {

PyObject* g_error = nullptr; // vail.StudyError

/// Thrown when a Python exception is already set.
struct PythonError {};

/// Problem with the user's data; becomes vail.StudyError.
struct StudyError : std::runtime_error {
    using std::runtime_error::runtime_error;
};

struct Release {
    void operator()(PyObject* o) const { Py_XDECREF(o); }
};
using Owned = std::unique_ptr<PyObject, Release>;

/// Take ownership of a new reference, or report the failure that produced none.
Owned own(PyObject* o) {
    if (!o) throw PythonError{};
    return Owned(o);
}

// --- C++ to Python ----------------------------------------------------------

Owned to_py(bool v) { return own(PyBool_FromLong(v)); }
Owned to_py(int v) { return own(PyLong_FromLong(v)); }
Owned to_py(Real v) { return own(PyFloat_FromDouble(v)); }
Owned to_py(const char* v) { return own(PyUnicode_FromString(v)); }
Owned to_py(const std::string& v) {
    // Files can hold names in another encoding; show those rather than fail.
    return own(PyUnicode_DecodeUTF8(v.data(), static_cast<Py_ssize_t>(v.size()), "replace"));
}
Owned to_py(const Identity& v) { return to_py(v.text); }
Owned to_py(Complex v) { return own(PyComplex_FromDoubles(v.real(), v.imag())); }
Owned to_py(Owned v) { return v; }
Owned to_py(const std::optional<Real>& v) { return v ? to_py(*v) : own(Py_NewRef(Py_None)); }
Owned to_py(const std::optional<Complex>& v) { return v ? to_py(*v) : own(Py_NewRef(Py_None)); }
Owned to_py(const Seq012& v);

template <class... T>
Owned tuple(T&&... items) {
    Owned t = own(PyTuple_New(sizeof...(T)));
    Py_ssize_t i = 0;
    const auto put = [&](Owned o) { if (PyTuple_SetItem(t.get(), i++, o.release()) < 0) throw PythonError{}; };
    (put(to_py(std::forward<T>(items))), ...);
    return t;
}

Owned to_py(const Seq012& v) { return tuple(v.v0, v.v1, v.v2); }
Owned to_py(DiagramPoint p) { return tuple(p.x, p.y); }

template <class C, class F>
Owned list_of(C&& items, F convert) {
    Owned out = own(PyList_New(0));
    for (auto& item : items) {
        if (PyList_Append(out.get(), Owned(convert(item)).get()) < 0) throw PythonError{};
    }
    return out;
}

void put(PyObject* dict, const char* key, const Owned& value) {
    if (PyDict_SetItemString(dict, key, value.get()) < 0) throw PythonError{};
}

// --- Enum names -------------------------------------------------------------

template <class E> struct Names;
template <> struct Names<BusType> {
    static constexpr const char* list[] = {"PQ", "PV", "Slack", "Isolated"};
};
template <> struct Names<WindingConnection> {
    static constexpr const char* list[] = {"wye-grounded", "wye", "delta-lagging", "delta-leading", "auto"};
};
template <> struct Names<ConductorMetal> {
    static constexpr const char* list[] = {"aluminum", "copper"};
};
template <> struct Names<Kind> { // the first kinds below
    static constexpr const char* list[] = {"bus", "line", "transformer", "transformer3", "generator", "inverter", "load", "shunt", "grounding_bank"};
};
template <> struct Names<End> { // as stored; study_ends() has what they are called on one branch
    static constexpr const char* list[] = {"first", "second", "third", "first neutral", "second neutral", "third neutral"};
};
template <> struct Names<study::StudyType> {
    static constexpr const char* list[] = {"coordination", "power flow"};
};
template <> struct Names<study::Setting::What> {
    static constexpr const char* list[] = {"mw", "mvar", "voltage", "tap primary", "tap secondary", "tap tertiary"};
};
template <> struct Names<powerflow::PowerFlowMethod> {
    static constexpr const char* list[] = {"newton", "fast decoupled", "dc"};
};
template <> struct Names<shortcircuit::FaultLocationKind> {
    static constexpr const char* list[] = {"bus", "line", "from end open", "to end open", "line"}; // the type of fault tells the two apart
};
template <> struct Names<shortcircuit::FaultType> {
    static constexpr const char* list[] = {"3LG", "3L", "1LG-A", "1LG-B", "1LG-C", "LL-BC", "LL-CA", "LL-AB", "2LG-BC", "2LG-CA", "2LG-AB",
                                           "1OPEN-A", "1OPEN-B", "1OPEN-C", "2OPEN-BC", "2OPEN-CA", "2OPEN-AB"};
};
template <> struct Names<protection::TCCCurveType> { // by number, as they are stored
    static constexpr const char* list[] = {
        "definite time", "IEEE moderately inverse", "IEEE very inverse", "IEEE extremely inverse", "CO2", "CO8 (older study)",
        "C1", "C2", "C3", "C4", "CO8", "CO9", "fast fuse", "slow fuse", "equation", "table", "U1", "U2", "U3", "U4", "U5", "C5"};
};
template <> struct Names<protection::OCQuantity> {
    static constexpr const char* list[] = {"phase", "3I0", "3I2", "I1"};
};
template <> struct Names<protection::DirectionMode> {
    static constexpr const char* list[] = {"both", "forward", "reverse"};
};
template <> struct Names<protection::PolarizationMethod> {
    static constexpr const char* list[] = {"quadrature", "V0", "V2", "dual"};
};
template <> struct Names<protection::DistanceLoopType> {
    static constexpr const char* list[] = {"phase", "ground"};
};
template <> struct Names<protection::LoadBlocking> {
    static constexpr const char* list[] = {"area", "blinders"};
};
template <> struct Names<protection::DistanceZoneShape> {
    static constexpr const char* list[] = {"mho", "quadrilateral"};
};
template <> struct Names<protection::PilotSchemeType> {
    static constexpr const char* list[] = {"none", "PUTT", "POTT", "DCB", "DCUB"};
};
template <> struct Names<protection::PilotRole> {
    static constexpr const char* list[] = {"automatic", "none", "underreaching", "overreaching", "blocking"};
};
template <> struct Names<LowVoltageMode> {
    static constexpr const char* list[] = {"hold angle", "follow voltage", "cease"};
};
template <> struct Names<protection::PairKind> {
    static constexpr const char* list[] = {"time", "blocking"};
};
template <> struct Names<study::CoverageVerdict> {
    static constexpr const char* list[] = {"good", "does not cover its line", "sees nothing", "reaches past its line", "sees all of the next line"};
};
template <> struct Names<protection::PairVerdict> {
    static constexpr const char* list[] = {"primary does not operate", "neither operates", "too short", "good", "backup does not operate", "not involved",
                                           "backup overreaches", "backup does not see it"};
};

// --- Python to C++ ----------------------------------------------------------

[[noreturn]] void wrong(const char* key, const std::string& what) { throw StudyError(std::string(key) + " " + what + "."); }

std::string text(PyObject* o, const char* key) {
    Py_ssize_t n = 0;
    const char* s = PyUnicode_Check(o) ? PyUnicode_AsUTF8AndSize(o, &n) : nullptr;
    if (!s) {
        PyErr_Clear();
        wrong(key, "should be text");
    }
    return {s, static_cast<std::size_t>(n)};
}

void assign(Real& v, PyObject* o, const char* key) {
    const double d = PyBool_Check(o) ? -1.0 : PyFloat_AsDouble(o);
    if (PyBool_Check(o) || (d == -1.0 && PyErr_Occurred())) {
        PyErr_Clear();
        wrong(key, "should be a number");
    }
    if (!std::isfinite(d)) wrong(key, "should be a finite number");
    v = d;
}

void assign(int& v, PyObject* o, const char* key) {
    Owned index(PyBool_Check(o) ? nullptr : PyNumber_Index(o));
    const long n = index ? PyLong_AsLong(index.get()) : -1;
    if (!index || (n == -1 && PyErr_Occurred())) {
        PyErr_Clear();
        wrong(key, "should be a whole number");
    }
    v = static_cast<int>(n);
}

void assign(bool& v, PyObject* o, const char* key) {
    // numpy has its own true and false, which are not Python's.
    const Owned type = own(PyObject_GetAttrString(reinterpret_cast<PyObject*>(Py_TYPE(o)), "__name__"));
    const std::string name = text(type.get(), key);
    if (name != "bool" && name != "bool_") wrong(key, "should be True or False");
    v = PyObject_IsTrue(o) == 1;
}

void assign(std::string& v, PyObject* o, const char* key) { v = text(o, key); }
void assign(Identity& v, PyObject* o, const char* key) { v.text = text(o, key); }

void assign(Complex& v, PyObject* o, const char* key) {
    const bool unsuitable = PyUnicode_Check(o) || PyBool_Check(o);
    const double re = unsuitable ? 0.0 : PyComplex_RealAsDouble(o);
    const double im = unsuitable || PyErr_Occurred() ? 0.0 : PyComplex_ImagAsDouble(o);
    if (unsuitable || PyErr_Occurred()) {
        PyErr_Clear();
        wrong(key, "should be a complex number");
    }
    if (!std::isfinite(re) || !std::isfinite(im)) wrong(key, "should be finite");
    v = {re, im};
}

std::vector<Owned> items_of(PyObject* o, const char* key) {
    Owned it(PyUnicode_Check(o) ? nullptr : PyObject_GetIter(o));
    if (!it) {
        PyErr_Clear();
        wrong(key, "should be a list");
    }
    std::vector<Owned> out;
    while (PyObject* next = PyIter_Next(it.get())) out.emplace_back(next);
    if (PyErr_Occurred()) throw PythonError{};
    return out;
}

void assign(std::array<bool, 3>& v, PyObject* o, const char* key) {
    const auto parts = items_of(o, key);
    if (parts.size() != 3) wrong(key, "should list three values, for phases A, B and C");
    for (std::size_t i = 0; i < 3; ++i) assign(v[i], parts[i].get(), key);
}

void assign(study::ByFault<bool>& v, PyObject* o, const char* key) {
    const auto parts = items_of(o, key);
    if (parts.size() != v.size()) wrong(key, "should list four values, for 3LG, LL, 2LG and 1LG");
    for (std::size_t i = 0; i < v.size(); ++i) assign(v[i], parts[i].get(), key);
}

void assign(DiagramPoint& v, PyObject* o, const char* key) {
    const auto parts = items_of(o, key);
    if (parts.size() != 2) wrong(key, "should be a pair of coordinates");
    assign(v.x, parts[0].get(), key);
    assign(v.y, parts[1].get(), key);
}

void assign(std::vector<DiagramPoint>& v, PyObject* o, const char* key) {
    std::vector<DiagramPoint> points;
    for (const auto& p : items_of(o, key)) assign(points.emplace_back(), p.get(), key);
    v = std::move(points);
}

void assign(std::vector<std::pair<Real, Real>>& v, PyObject* o, const char* key) {
    std::vector<std::pair<Real, Real>> pairs;
    for (const auto& item : items_of(o, key)) {
        const auto parts = items_of(item.get(), key);
        if (parts.size() != 2) wrong(key, "should be a list of pairs");
        auto& [a, b] = pairs.emplace_back();
        assign(a, parts[0].get(), key);
        assign(b, parts[1].get(), key);
    }
    v = std::move(pairs);
}

template <class E>
E enum_value(PyObject* o, const char* key) {
    const std::string name = text(o, key);
    std::string allowed;
    int i = 0;
    for (const char* n : Names<E>::list) {
        if (name == n) return static_cast<E>(i);
        allowed += (i++ ? ", " : "") + std::string("\"") + n + "\"";
    }
    wrong(key, "should be one of " + allowed);
}

void assign(Ref& v, PyObject* o, const char* key) {
    const auto parts = items_of(o, key);
    if (parts.size() != 2) wrong(key, "should give equipment as (kind, number)");
    v.kind = enum_value<Kind>(parts[0].get(), key);
    assign(v.id, parts[1].get(), key);
}

void assign(std::vector<Ref>& v, PyObject* o, const char* key) {
    std::vector<Ref> refs;
    for (const auto& item : items_of(o, key)) assign(refs.emplace_back(), item.get(), key);
    v = std::move(refs);
}

// --- Walking the field lists ------------------------------------------------

template <class T>
inline constexpr bool is_struct =
    std::is_same_v<T, BranchGraphic> || std::is_same_v<T, EquipmentGraphic> || std::is_same_v<T, Xfmr3Graphic> ||
    std::is_same_v<T, protection::InstrumentTransformers> || std::is_same_v<T, protection::PilotSchemeConfig>;
template <class T>
inline constexpr bool is_element_list =
    std::is_same_v<T, std::vector<protection::OvercurrentElement>> || std::is_same_v<T, std::vector<protection::DistanceZone>> ||
    std::is_same_v<T, std::vector<protection::DifferentialElement>> || std::is_same_v<T, std::vector<study::Setting>> ||
    std::is_same_v<T, std::vector<study::StudyTerminal>> || std::is_same_v<T, std::vector<protection::RelayDevice>>;
/// Results kept with a study. Only accepting new ones changes them.
template <class T>
inline constexpr bool is_accepted = std::is_same_v<T, std::optional<study::FlowNumbers>> || std::is_same_v<T, std::optional<protection::PairResult>>;

template <class T> Owned to_dict(const T& item);
Owned to_py(const Ref& r) { return tuple(Names<Kind>::list[static_cast<int>(r.kind)], int{r.id}); }

struct Getter {
    const char* want; // null = everything, into dict
    PyObject* dict;
    Owned value{};

    void take(const char* key, Owned v) {
        if (want) value = std::move(v);
        else put(dict, key, v);
    }
    bool skip(const char* key) const { return want && std::strcmp(want, key) != 0; }

    template <class T> void operator()(const char* key, T& v) {
        if (skip(key)) return;
        if constexpr (is_struct<T>) take(key, to_dict(v));
        else if constexpr (is_accepted<T>) take(key, v ? to_dict(*v) : own(Py_NewRef(Py_None)));
        else if constexpr (is_element_list<T>) take(key, list_of(v, [](const auto& e) { return to_dict(e); }));
        else if constexpr (std::is_same_v<T, std::vector<std::pair<Real, Real>>>) take(key, list_of(v, [](const auto& p) { return tuple(Real{p.first}, Real{p.second}); }));
        else if constexpr (std::is_same_v<T, std::array<bool, 3>>) take(key, tuple(bool{v[0]}, bool{v[1]}, bool{v[2]}));
        else if constexpr (std::is_same_v<T, study::ByFault<bool>>) take(key, tuple(bool{v[0]}, bool{v[1]}, bool{v[2]}, bool{v[3]}));
        else if constexpr (std::is_same_v<T, std::vector<DiagramPoint>>) take(key, list_of(v, [](DiagramPoint p) { return to_py(p); }));
        else if constexpr (std::is_same_v<T, std::vector<Ref>>) take(key, list_of(v, [](const Ref& r) { return to_py(r); }));
        else take(key, to_py(v));
    }
    template <class E> void operator()(const char* key, E& v, E) {
        if (!skip(key)) take(key, to_py(Names<E>::list[static_cast<int>(v)]));
    }
};

struct Setter {
    const char* want;
    PyObject* value;
    bool found{false};
    bool within{false}; // a part of a relay, which comes as a whole

    template <class T> void operator()(const char* key, T& v) {
        if (std::strcmp(want, key) != 0) return;
        found = true;
        if constexpr (std::is_same_v<T, Identity>) {
            if (!within) wrong(key, "never changes");
            assign(v, value, key);
        } else if constexpr (is_struct<T>) {
            if (!PyDict_Check(value)) wrong(key, "should be a dictionary");
            T draft = v;
            fill(draft, value);
            v = draft;
        } else if constexpr (is_accepted<T>) {
            wrong(key, "is only set by accepting results");
        } else if constexpr (is_element_list<T>) {
            T all;
            for (const auto& item : items_of(value, key)) {
                if (!PyDict_Check(item.get())) wrong(key, "should list dictionaries");
                fill(all.emplace_back(), item.get(), true);
            }
            v = std::move(all);
        } else {
            assign(v, value, key);
        }
    }
    template <class E> void operator()(const char* key, E& v, E) {
        if (std::strcmp(want, key) != 0) return;
        found = true;
        v = enum_value<E>(value, key);
    }

    template <class T> static void one(T& item, const std::string& key, PyObject* value, bool within = false) {
        Setter set{key.c_str(), value, false, within};
        io::fields(set, item);
        if (!set.found) throw StudyError("There is no field called \"" + key + "\".");
    }
    template <class T> static void fill(T& item, PyObject* dict, bool within = false) {
        PyObject *key = nullptr, *value = nullptr; // borrowed
        for (Py_ssize_t at = 0; PyDict_Next(dict, &at, &key, &value);) one(item, text(key, "A field name"), value, within);
    }
};

/// (name, type, default, allowed values) for each field.
struct Describer {
    PyObject* out;

    template <class T> static const char* type_name() {
        if constexpr (std::is_same_v<T, bool>) return "bool";
        else if constexpr (std::is_same_v<T, int>) return "int";
        else if constexpr (std::is_same_v<T, Real>) return "float";
        else if constexpr (std::is_same_v<T, std::string>) return "str";
        else if constexpr (std::is_same_v<T, Complex>) return "complex";
        else if constexpr (std::is_same_v<T, std::array<bool, 3>>) return "tuple[bool, bool, bool]";
        else if constexpr (std::is_same_v<T, std::vector<Ref>> || is_element_list<T>) return "list";
        else if constexpr (std::is_same_v<T, std::vector<std::pair<Real, Real>>>) return "list[tuple[float, float]]";
        else return "dict";
    }
    void operator()(const char*, Identity&) {} // not a setting
    template <class T> void operator()(const char* key, T& v) {
        Getter get{key, nullptr};
        get(key, v);
        add(tuple(key, type_name<T>(), std::move(get.value), own(PyList_New(0))));
    }
    template <class E> void operator()(const char* key, E& v, E) {
        add(tuple(key, "enum", Names<E>::list[static_cast<int>(v)], list_of(Names<E>::list, [](const char* n) { return to_py(n); })));
    }
    void add(const Owned& row) const {
        if (PyList_Append(out, row.get()) < 0) throw PythonError{};
    }
};

template <class T>
Owned to_dict(const T& item) {
    Owned dict = own(PyDict_New());
    T copy = item;
    Getter get{nullptr, dict.get()};
    io::fields(get, copy);
    return dict;
}

/// The place that is called `name` on this branch.
End end_called(const NetworkModel& net, Ref branch, const std::string& name) {
    std::string known;
    for (const End end : protection::ends_of(net, branch)) {
        const std::string called = protection::end_name(net, branch, end);
        if (name == called) return end;
        known += (known.empty() ? "\"" : ", \"") + called + "\"";
    }
    if (known.empty()) throw StudyError("A relay should be at a line, transformer or grounding bank in this study.");
    throw StudyError("There is no end \"" + name + "\" there. It has " + known + ".");
}

/// Fill in a relay, whose end goes by the name that it has on its branch.
void fill_relay(const NetworkModel& net, protection::RelayGroup& rg, PyObject* values) {
    Owned rest = own(PyDict_Copy(values));
    PyObject* end = PyDict_GetItemString(rest.get(), "end"); // borrowed
    const std::string called = end ? text(end, "end") : std::string();
    if (end && PyDict_DelItemString(rest.get(), "end") < 0) throw PythonError{};
    Setter::fill(rg, rest.get());
    if (!called.empty()) rg.end = end_called(net, rg.branch, called);
}

// --- The study --------------------------------------------------------------

/// The first ones match vail::Kind.
constexpr const char* kKinds[] = {"bus", "line", "transformer", "transformer3", "generator",
                                  "inverter", "load", "shunt", "grounding_bank", "mutual", "substation", "power_flow_case", "fault_case", "relay",
                                  "case_study", "contingency", "pair_case"};
constexpr int kMutual = 9, kSubstation = 10, kPowerFlowCase = 11, kFaultCase = 12, kRelay = 13, kCaseStudy = 14, kContingency = 15, kPairCase = 16;
constexpr int kKindCount = 17;

struct Model {
    Study study;
    std::array<std::unordered_map<int, std::size_t>, kKindCount> index; // rebuilt when found to be out of date
    std::map<study::PairKey, study::PairSearch> searches; // the last one of each pair
    std::map<int, study::CoverageSearch> coverage;        // and of each relay
    std::string path;         // the file that it was opened from or saved to
    project::ModelText file; // as it was then
    project::Pending pending; // for the next save
};

int kind_number(const std::string& name) {
    for (int i = 0; i < kKindCount; ++i) {
        if (name == kKinds[i]) return i;
    }
    throw StudyError("There is no equipment kind called \"" + name + "\".");
}

/// Call f with the list of one kind of equipment or case.
template <class F>
auto with(Study& s, int kind, F f) {
    NetworkModel& n = s.network;
    switch (kind) {
        case 0: return f(n.buses_mut());
        case 1: return f(n.lines_mut());
        case 2: return f(n.transformers_2w_mut());
        case 3: return f(n.transformers_3w_mut());
        case 4: return f(n.generators_mut());
        case 5: return f(n.ibrs_mut());
        case 6: return f(n.loads_mut());
        case 7: return f(n.shunts_mut());
        case 8: return f(n.grounding_banks_mut());
        case kMutual: return f(n.mutuals_mut());
        case kSubstation: return f(n.substations_mut());
        case kPowerFlowCase: return f(s.cases.power_flow);
        case kFaultCase: return f(s.cases.fault);
        case kCaseStudy: return f(s.cases.studies);
        case kContingency: return f(s.cases.contingencies);
        case kPairCase: return f(s.cases.pair_cases);
        default: return f(s.relay_groups);
    }
}

template <class T>
T* find(Model& m, int kind, std::vector<T>& all, int id) {
    auto& index = m.index[static_cast<std::size_t>(kind)];
    const auto valid = [&](auto it) { return it != index.end() && it->second < all.size() && all[it->second].id == id; };
    auto it = index.find(id);
    if (valid(it)) return &all[it->second];
    // The size says nothing: a bus with another number leaves it as it was.
    if (std::none_of(all.begin(), all.end(), [id](const T& e) { return e.id == id; })) return nullptr;
    index.clear();
    for (std::size_t i = 0; i < all.size(); ++i) index[all[i].id] = i;
    it = index.find(id);
    return valid(it) ? &all[it->second] : nullptr;
}

template <class T>
T& need(Model& m, int kind, std::vector<T>& all, int id) {
    if (T* found = find(m, kind, all, id)) return *found;
    throw StudyError(std::string("There is no ") + kKinds[kind] + " " + std::to_string(id) + " in this study.");
}

void need_buses(const NetworkModel& n, std::initializer_list<int> buses) {
    for (const int* a = buses.begin(); a != buses.end(); ++a) {
        if (!n.bus_index(*a)) throw StudyError("There is no bus " + std::to_string(*a) + " in this study.");
        if (std::find(buses.begin(), a, *a) != a) throw StudyError("Its ends should be different buses.");
    }
}

template <class T>
void check_links(Model& m, const T& e) {
    NetworkModel& n = m.study.network;
    if constexpr (std::is_base_of_v<study::Case, T>) {
        if (const auto problem = study::conditions_problem(n, e)) throw StudyError(*problem);
        if constexpr (std::is_same_v<T, study::FaultCase> || std::is_same_v<T, study::PairCase>) {
            if (!edit::exists(n, e.at())) throw StudyError("The faulted bus or line is not in this study.");
        }
        if constexpr (std::is_same_v<T, study::Contingency>) {
            if (need(m, kCaseStudy, m.study.cases.studies, e.study_id).type != study::StudyType::PowerFlow) {
                throw StudyError("Only power flow studies have contingencies. A coordination study shows the pairs of its terminals.");
            }
        }
    } else if constexpr (std::is_same_v<T, study::CaseStudy>) {
        if (e.type != study::StudyType::Coordination && !e.terminals.empty()) throw StudyError("Only coordination studies have terminals.");
        for (const auto& at : e.terminals) {
            if (!protection::terminal_of(n, at.branch, at.end)) throw StudyError("A terminal should be at a line, transformer or grounding bank in this study.");
        }
        if (e.max_iterations < 1 || !(e.tolerance_pu > 0.0)) throw StudyError("max_iterations and tolerance_pu should be greater than zero.");
    } else if constexpr (std::is_same_v<T, protection::RelayGroup>) {
        if (const auto problem = edit::relay_problem(n, m.study.relay_groups, e)) throw StudyError(*problem);
    } else if constexpr (std::is_same_v<T, TransmissionLine>) {
        need_buses(n, {e.bus_from, e.bus_to});
        if (e.conductor_kcmil < 0.0) throw StudyError("conductor_kcmil should not be negative.");
        if (e.conductors_per_phase < 1) throw StudyError("conductors_per_phase should be at least 1.");
    } else if constexpr (std::is_same_v<T, Transformer2W>) {
        need_buses(n, {e.bus_primary, e.bus_secondary});
        if (e.self_cooled_mva < 0.0) throw StudyError("self_cooled_mva should not be negative.");
        if (e.controlled_bus) need_buses(n, {e.controlled_bus});
    } else if constexpr (std::is_same_v<T, Transformer3W>) {
        need_buses(n, {e.bus_primary, e.bus_secondary, e.bus_tertiary});
    } else if constexpr (std::is_same_v<T, MutualCouplingPair>) {
        need(m, 1, n.lines_mut(), e.line1_id);
        need(m, 1, n.lines_mut(), e.line2_id);
        if (e.line1_id == e.line2_id) throw StudyError("A line cannot be coupled to itself.");
    } else if constexpr (std::is_same_v<T, Bus>) {
        if (!(e.base_kv > 0.0)) throw StudyError("base_kv should be greater than zero.");
        if (e.substation_id) need(m, kSubstation, n.substations_mut(), e.substation_id);
    } else if constexpr (requires { e.bus_id; }) {
        need_buses(n, {e.bus_id});
    }
}

/// Cases are found by name, so no two of a kind may share one. In a study, that goes for each study or contingency.
template <class T>
void check_name(const std::vector<T>& all, const T& item) {
    if constexpr (std::is_base_of_v<study::Case, T> || std::is_same_v<T, study::CaseStudy>) {
        const char* what = std::is_same_v<T, study::CaseStudy>     ? "study"
                           : std::is_same_v<T, study::Contingency> ? "contingency"
                                                                   : "case";
        if (item.name.empty()) throw StudyError(std::string("A ") + what + " needs a name.");
        for (const T& o : all) {
            if (o.id == item.id || o.name != item.name) continue;
            if constexpr (requires { o.study_id; }) {
                if (o.study_id != item.study_id) continue;
            }
            if constexpr (requires { o.pair_id; }) { // the worst cases are named after their outage, so several can be the same
                if (o.pair_id != item.pair_id || !o.custom || !item.custom) continue;
            }
            throw StudyError(std::string("There is already a ") + what + " called \"" + item.name + "\".");
        }
    }
}

template <class T>
T blank(const NetworkModel& n) {
    if constexpr (std::is_same_v<T, TransmissionLine>) return edit::blank_line();
    else if constexpr (std::is_same_v<T, Transformer2W>) return edit::blank_transformer(n.base_mva());
    else if constexpr (std::is_same_v<T, Transformer3W>) return edit::blank_transformer3();
    else if constexpr (std::is_same_v<T, Generator>) return edit::blank_generator();
    else return T{};
}

struct StudyObject {
    PyObject_HEAD
    Model* model;
};

Model& model(PyObject* self) { return *reinterpret_cast<StudyObject*>(self)->model; }

Owned wrap(PyTypeObject* type, Study study) {
    auto m = std::make_unique<Model>();
    m->study = std::move(study);
    Owned self = own(PyType_GenericAlloc(type, 0));
    reinterpret_cast<StudyObject*>(self.get())->model = m.release();
    return self;
}

/// Run f, turning C++ exceptions into Python ones.
template <class F>
PyObject* guarded(F f) {
    try {
        return f().release();
    } catch (const PythonError&) {
    } catch (const std::bad_alloc&) {
        PyErr_NoMemory();
    } catch (const std::exception& e) {
        PyErr_SetString(g_error, e.what());
    }
    return nullptr;
}

Owned none() {
    Py_INCREF(Py_None);
    return Owned(Py_None);
}

template <class... Out>
void parse(PyObject* args, const char* format, Out... out) {
    if (!PyArg_ParseTuple(args, format, out...)) throw PythonError{};
}

// --- Study methods: model ---------------------------------------------------

Study with_identities(Study sample) {
    edit::derive_identities(sample);
    return sample;
}

PyObject* study_new(PyTypeObject* type, PyObject* args, PyObject*) {
    return guarded([&] {
        const char* source = nullptr;
        const char* value = nullptr;
        parse(args, "s|s", &source, &value);
        const std::string from = source;
        if (from == "new") return wrap(type, {});
        if (from == "file" && value) {
            auto read = project::read_model(value);
            Owned made = wrap(type, io::JsonModelIO::from_json_string(read.text));
            model(made.get()).path = value;
            model(made.get()).file = std::move(read);
            return made;
        }
        if (from == "text" && value) return wrap(type, io::JsonModelIO::from_json_string(value));
        if (from == "6-bus") return wrap(type, with_identities({benchmarks::create_aspen_benchmark_6bus(), benchmarks::create_aspen_benchmark_relays(), {}}));
        if (from == "14-bus") return wrap(type, with_identities({benchmarks::create_ieee14_protection_benchmark(), {}, {}}));
        throw StudyError("There is no sample called \"" + from + "\".");
    });
}

void study_free(PyObject* self) {
    PyTypeObject* type = Py_TYPE(self);
    delete reinterpret_cast<StudyObject*>(self)->model;
    PyObject_Free(self);
    Py_DECREF(type);
}

/// The study, with an identity for everything that was added to it.
Study& settled(PyObject* self) {
    Study& s = model(self).study;
    edit::settle_identities(s);
    return s;
}

PyObject* study_copy(PyObject* self, PyObject*) {
    return guarded([&] {
        Owned made = wrap(Py_TYPE(self), settled(self));
        model(made.get()).path = model(self).path;
        model(made.get()).file = model(self).file;
        model(made.get()).pending = model(self).pending;
        return made;
    });
}

PyObject* study_restore(PyObject* self, PyObject* args) {
    return guarded([&] {
        PyObject* from = nullptr;
        parse(args, "O!", Py_TYPE(self), &from);
        model(self).study = model(from).study;
        return none();
    });
}

/// Give a diagram position to anything without one.
PyObject* study_place_missing(PyObject* self, PyObject*) {
    return guarded([&] {
        diagram::place_missing(model(self).study.network);
        return none();
    });
}

PyObject* study_to_text(PyObject* self, PyObject*) {
    return guarded([&] {
        const Study& s = settled(self);
        return to_py(io::JsonModelIO::to_json_string(s));
    });
}

bool same_file(const std::string& a, const std::string& b) {
    const auto file = [](const std::string& p) { return std::filesystem::path(std::u8string(p.begin(), p.end())); };
    std::error_code ec;
    return a == b || std::filesystem::equivalent(file(a), file(b), ec);
}

PyObject* study_save(PyObject* self, PyObject* args) {
    return guarded([&] {
        const char *path = nullptr, *name = nullptr;
        parse(args, "ss", &path, &name);
        Model& m = model(self);
        const bool known = m.file.state.known();
        m.pending.name = name;
        try {
            m.file = project::save_version(path, settled(self), known ? &m.file : nullptr, nullptr, known && same_file(m.path, path), m.pending);
            m.pending = {};
        } catch (const project::FileChanged& e) {
            throw StudyError(std::string(e.what()) + " Save under another name, or bring both together with vail.merge().");
        }
        m.path = path;
        return none();
    });
}

PyObject* study_warnings(PyObject* self, PyObject*) {
    return guarded([&] { return list_of(model(self).study.warnings, [](const std::string& w) { return to_py(w); }); });
}

PyObject* study_system(PyObject* self, PyObject*) {
    return guarded([&] {
        const NetworkModel& n = model(self).study.network;
        return tuple(n.base_mva(), n.frequency_hz());
    });
}

PyObject* study_set_system(PyObject* self, PyObject* args) {
    return guarded([&] {
        double mva = 0.0;
        double hz = 0.0;
        parse(args, "dd", &mva, &hz);
        if (!(mva > 0.0) || !(hz > 0.0) || !std::isfinite(mva) || !std::isfinite(hz)) {
            throw StudyError("The base MVA and frequency should be greater than zero.");
        }
        NetworkModel& n = model(self).study.network;
        if (mva != n.base_mva()) edit::rebase_mva(n, mva);
        n.set_frequency_hz(hz);
        return none();
    });
}

PyObject* study_ids(PyObject* self, PyObject* args) {
    return guarded([&] {
        const char* kind = nullptr;
        parse(args, "s", &kind);
        return with(model(self).study, kind_number(kind), [](auto& all) {
            return list_of(all, [](const auto& e) { return to_py(e.id); });
        });
    });
}

PyObject* study_has(PyObject* self, PyObject* args) {
    return guarded([&] {
        const char* kind = nullptr;
        int id = 0;
        parse(args, "si", &kind, &id);
        const int k = kind_number(kind);
        return to_py(with(model(self).study, k, [&](auto& all) { return find(model(self), k, all, id) != nullptr; }));
    });
}

template <class T>
Owned field_of(T& item, const char* field) {
    Getter get{field, nullptr};
    io::fields(get, item);
    if (!get.value) throw StudyError(std::string("There is no field called \"") + field + "\".");
    return std::move(get.value);
}

PyObject* study_get(PyObject* self, PyObject* args) {
    return guarded([&] {
        const char* kind = nullptr;
        const char* field = nullptr;
        int id = 0;
        parse(args, "sis", &kind, &id, &field);
        const int k = kind_number(kind);
        if (std::strcmp(field, "uid") == 0) settled(self);
        return with(model(self).study, k, [&](auto& all) { return field_of(need(model(self), k, all, id), field); });
    });
}

/// One field of every item, in order. Much faster than asking item by item.
PyObject* study_column(PyObject* self, PyObject* args) {
    return guarded([&] {
        const char* kind = nullptr;
        const char* field = nullptr;
        parse(args, "ss", &kind, &field);
        return with(model(self).study, kind_number(kind), [&](auto& all) {
            return list_of(all, [&](auto& e) { return field_of(e, field); });
        });
    });
}

/// Open conductors are in series with a line and start from the power flow. Every other fault on a line connects to it.
void settle(study::FaultSetup& fault) {
    using Where = shortcircuit::FaultLocationKind;
    const bool open = shortcircuit::is_open_phase(fault.type);
    if (open && (fault.where == Where::LineEndFrom || fault.where == Where::LineEndTo || fault.where == Where::Bus)) {
        throw StudyError("Open conductors need a point on a line, such as line.point(50).");
    }
    if (fault.where == Where::SlidingLine || fault.where == Where::SeriesLine) fault.where = open ? Where::SeriesLine : Where::SlidingLine;
    if (open) fault.from_power_flow = true;
}

PyObject* study_set(PyObject* self, PyObject* args) {
    return guarded([&] {
        const char* kind = nullptr;
        int id = 0;
        PyObject* values = nullptr;
        parse(args, "siO!", &kind, &id, &PyDict_Type, &values);
        const int k = kind_number(kind);
        Study& study = model(self).study;
        with(study, k, [&](auto& all) {
            using T = typename std::decay_t<decltype(all)>::value_type;
            T& item = need(model(self), k, all, id);
            T draft = item;
            if constexpr (std::is_same_v<T, protection::RelayGroup>) fill_relay(study.network, draft, values);
            else Setter::fill(draft, values);
            if (draft.id != item.id) {
                if constexpr (std::is_same_v<T, Bus>) {
                    if (!edit::renumber_bus(study, item.id, draft.id)) {
                        throw StudyError("Bus number " + std::to_string(draft.id) + " is taken or not valid.");
                    }
                    return 0;
                } else {
                    throw StudyError("Only buses can be renumbered.");
                }
            }
            if constexpr (std::is_same_v<T, TransmissionLine>) {
                // A line's negative sequence equals its positive sequence. Keep it so unless someone made them differ.
                const auto given = [&](const char* key) { return PyDict_GetItemString(values, key) != nullptr; };
                if (given("r1_pu") && !given("r2_pu") && item.r2_pu == item.r1_pu) draft.r2_pu = draft.r1_pu;
                if (given("x1_pu") && !given("x2_pu") && item.x2_pu == item.x1_pu) draft.x2_pu = draft.x1_pu;
                if (given("b1_pu") && !given("b2_pu") && item.b2_pu == item.b1_pu) draft.b2_pu = draft.b1_pu;
            }
            if constexpr (std::is_same_v<T, study::CaseStudy>) {
                if (draft.type != item.type) throw StudyError("The type of a study cannot be changed. Add another study instead.");
            }
            if constexpr (std::is_base_of_v<study::FaultSetup, T>) settle(draft);
            check_links(model(self), draft);
            check_name(all, draft);
            item = std::move(draft);
            return 0;
        });
        return none();
    });
}

PyObject* study_add(PyObject* self, PyObject* args) {
    return guarded([&] {
        const char* kind = nullptr;
        PyObject* values = nullptr;
        parse(args, "sO!", &kind, &PyDict_Type, &values);
        const int k = kind_number(kind);
        Model& m = model(self);
        NetworkModel& net = m.study.network;
        const auto given = [&](const char* key) { return PyDict_GetItemString(values, key) != nullptr; };
        return with(m.study, k, [&](auto& all) {
            using T = typename std::decay_t<decltype(all)>::value_type;
            T item = blank<T>(net);
            if constexpr (std::is_same_v<T, protection::RelayGroup>) { // the starting values depend on where it is
                fill_relay(net, item, values);
                const auto start = edit::blank_relay(net, item.branch, item.end);
                if (!start) throw StudyError("The line or transformer of this relay is not in the study.");
                item = *start;
                fill_relay(net, item, values);
            } else {
                Setter::fill(item, values);
            }
            if (given("id")) {
                if (item.id < 1) throw StudyError("id should be 1 or more.");
                if (find(m, k, all, item.id)) throw StudyError(std::string("There is already a ") + kind + " " + std::to_string(item.id) + ".");
            } else {
                for (const T& o : all) item.id = std::max(item.id, o.id);
                ++item.id;
            }
            if constexpr (std::is_base_of_v<study::FaultSetup, T>) settle(item);
            check_links(m, item);

            if constexpr (std::is_same_v<T, TransmissionLine>) {
                if (!given("r2_pu") && !given("x2_pu")) {
                    item.r2_pu = item.r1_pu;
                    item.x2_pu = item.x1_pu;
                }
                if (!given("b2_pu")) item.b2_pu = item.b1_pu;
                if (!given("ckt")) {
                    const auto parallel = std::count_if(all.begin(), all.end(), [&](const T& o) {
                        return std::minmax(o.bus_from, o.bus_to) == std::minmax(item.bus_from, item.bus_to);
                    });
                    item.circuit_id = std::to_string(parallel + 1);
                }
            }
            if constexpr (std::is_same_v<T, Bus>) {
                // As when drawing one: the first bus is the swing bus.
                const bool has_slack = std::any_of(all.begin(), all.end(), [](const Bus& b) { return b.type == BusType::Slack; });
                if (!given("type") && !has_slack) item.type = BusType::Slack;
                if (given("pos_x") && given("pos_y")) item.has_position = true;
            }
            if constexpr (requires { item.name; }) {
                const char* prefix[] = {"Bus ", "Line ", "T", "T3-", "G", "INV", "Load ", "Shunt ", "ZZ", "", "Substation ", "Case ", "Case ", "Relay ",
                                        "Study ", "Contingency ", "Case "};
                if (!given("name")) item.name = prefix[k] + std::to_string(item.id);
            }
            check_name(all, item);
            if constexpr (std::is_same_v<T, Generator> || std::is_same_v<T, InverterBasedResource>) {
                // As when drawing one: a source makes an ordinary bus hold its voltage.
                Bus& bus = net.bus_by_id(item.bus_id);
                if (bus.type == BusType::PQ) bus.type = BusType::PV;
            }
            const int id = item.id;
            if constexpr (std::is_same_v<T, Bus>) net.add_bus(std::move(item)); // keeps the model's own bus lookup current
            else all.push_back(std::move(item));
            auto& index = m.index[static_cast<std::size_t>(k)];
            if (index.size() + 1 == all.size()) index[id] = all.size() - 1;
            return to_py(id);
        });
    });
}

PyObject* study_remove(PyObject* self, PyObject* args) {
    return guarded([&] {
        const char* kind = nullptr;
        int id = 0;
        parse(args, "si", &kind, &id);
        const int k = kind_number(kind);
        Model& m = model(self);
        NetworkModel& net = m.study.network;
        with(m.study, k, [&](auto& all) {
            need(m, k, all, id);
            if (k == kPowerFlowCase || k == kFaultCase || k == kPairCase) std::erase_if(all, [&](const auto& e) { return e.id == id; });
            return 0;
        });
        if (k == kRelay) {
            edit::remove_relay(m.study.relay_groups, id);
            study::forget_missing_relays(m.study);
        } else if (k == kCaseStudy) {
            study::remove_study(m.study.cases, id);
        } else if (k == kContingency) {
            study::remove_contingency(m.study.cases, id);
        } else if (k > kSubstation) {
            study::tidy_pairs(m.study.cases);
        } else if (k < kMutual) {
            edit::remove(m.study, {{static_cast<edit::Kind>(k), id}});
        } else if (k == kMutual) {
            std::erase_if(net.mutuals_mut(), [&](const auto& e) { return e.id == id; });
        } else {
            std::erase_if(net.substations_mut(), [&](const auto& e) { return e.id == id; });
            for (Bus& b : net.buses_mut()) {
                if (b.substation_id == id) b.substation_id = 0;
            }
        }
        for (auto& index : m.index) index.clear();
        return none();
    });
}

PyObject* study_check(PyObject* self, PyObject* args) {
    return guarded([&] {
        const char* what = nullptr;
        parse(args, "s", &what);
        const NetworkModel& n = model(self).study.network;
        const auto found = std::string(what) == "power flow" ? edit::check(n) : edit::check_fault_data(n, true);
        return list_of(found, [](const edit::Issue& i) {
            return tuple(bool{i.blocks_solution}, i.text, list_of(i.refs, [](const edit::Ref& r) {
                return tuple(kKinds[static_cast<int>(r.kind)], int{r.id});
            }));
        });
    });
}

// --- Study methods: elements of relays --------------------------------------

protection::RelayGroup& need_relay(PyObject* self, int id) { return need(model(self), kRelay, model(self).study.relay_groups, id); }

template <class T>
T& need_element(std::vector<T>& all, const char* name) {
    const auto it = std::find_if(all.begin(), all.end(), [name](const T& e) { return e.id == name; });
    if (it == all.end()) throw StudyError(std::string("This relay has no element called \"") + name + "\" any more.");
    return *it;
}

template <class T>
Real need_ct_ratio(const protection::RelayGroup& rg, const T& element) {
    const Real ratio = element.transformers.ct_ratio();
    if (!(ratio > 0.0)) throw StudyError(rg.name + " " + element.id + " has no CT ratio yet. Set ct_primary_amps.");
    return ratio;
}

/// A new element as a dictionary, with the same starting values as in the window. Does not add it.
PyObject* study_blank_element(PyObject* self, PyObject* args) {
    return guarded([&] {
        int id = 0;
        const char* list = nullptr;
        parse(args, "is", &id, &list);
        const auto& rg = need_relay(self, id);
        const std::string which = list;
        if (which == "oc_elements") return to_dict(edit::blank_overcurrent(model(self).study.network, rg));
        if (which == "distance_zones") return to_dict(edit::blank_zone(model(self).study.network, rg));
        return to_dict(edit::blank_differential(model(self).study.network, rg));
    });
}

PyObject* study_rename_element(PyObject* self, PyObject* args) {
    return guarded([&] {
        int id = 0;
        const char* from = nullptr;
        const char* to = nullptr;
        parse(args, "iss", &id, &from, &to);
        Model& m = model(self);
        protection::RelayGroup changed = need_relay(self, id);
        if (std::string(from) == to) return none();
        if (edit::free_element_name(changed, to) != to) throw StudyError(std::string("This relay already has an element called \"") + to + "\".");
        edit::rename_element(changed, from, to);
        if (const auto problem = edit::relay_problem(m.study.network, m.study.relay_groups, changed)) throw StudyError(*problem);
        study::rename_element(m.study, id, from, to);
        return none();
    });
}

/// The relays at a breaker. Arguments: breaker, and names.
PyObject* study_add_device(PyObject* self, PyObject* args) {
    return guarded([&] {
        int id = 0;
        const char* name = nullptr;
        parse(args, "is", &id, &name);
        (void)need_relay(self, id);
        if (const auto problem = edit::device_name_problem(name)) throw StudyError(*problem);
        if (!study::add_device(model(self).study, id, name)) throw StudyError(std::string("The name \"") + name + "\" is in use at this breaker.");
        return none();
    });
}

PyObject* study_rename_device(PyObject* self, PyObject* args) {
    return guarded([&] {
        int id = 0;
        const char* from = nullptr;
        const char* to = nullptr;
        parse(args, "iss", &id, &from, &to);
        (void)need_element(need_relay(self, id).devices, from);
        if (const auto problem = edit::device_name_problem(to)) throw StudyError(*problem);
        if (!study::rename_device(model(self).study, id, from, to)) throw StudyError(std::string("The name \"") + to + "\" is in use at this breaker.");
        return none();
    });
}

PyObject* study_remove_device(PyObject* self, PyObject* args) {
    return guarded([&] {
        int id = 0;
        const char* name = nullptr;
        parse(args, "is", &id, &name);
        edit::remove_device(need_relay(self, id), name);
        return none();
    });
}

/// Returns the new name of the element.
PyObject* study_move_element(PyObject* self, PyObject* args) {
    return guarded([&] {
        int id = 0;
        const char* element = nullptr;
        const char* device = nullptr;
        parse(args, "iss", &id, &element, &device);
        (void)need_relay(self, id);
        const auto name = study::move_element(model(self).study, id, element, device);
        if (!name) throw StudyError(std::string("There is no relay \"") + device + "\" at this breaker, or no element \"" + element + "\".");
        return to_py(*name);
    });
}

PyObject* study_remove_element(PyObject* self, PyObject* args) {
    return guarded([&] {
        int id = 0;
        const char* name = nullptr;
        parse(args, "is", &id, &name);
        edit::remove_element(need_relay(self, id), name);
        return none();
    });
}

/// Seconds for a current in primary amps, or None.
PyObject* study_curve_time(PyObject* self, PyObject* args) {
    return guarded([&] {
        int id = 0;
        const char* name = nullptr;
        double amps = 0.0;
        parse(args, "isd", &id, &name, &amps);
        auto& rg = need_relay(self, id);
        const auto& e = need_element(rg.oc_elements, name);
        return to_py(protection::operate_time_sec(e, amps / need_ct_ratio(rg, e)));
    });
}

/// The time dial for a time at a current in primary amps, or None.
PyObject* study_curve_dial(PyObject* self, PyObject* args) {
    return guarded([&] {
        int id = 0;
        const char* name = nullptr;
        double amps = 0.0, seconds = 0.0;
        parse(args, "isdd", &id, &name, &amps, &seconds);
        auto& rg = need_relay(self, id);
        const auto& e = need_element(rg.oc_elements, name);
        const Real ratio = need_ct_ratio(rg, e);
        if (!(e.pickup_sec_amps > 0.0)) throw StudyError(rg.name + " " + e.id + " has no pickup yet.");
        return to_py(protection::dial_for_time(e, amps / ratio / e.pickup_sec_amps, seconds));
    });
}

/// [(end as stored, what it is called, bus)] for every place on a branch that a relay can be.
PyObject* study_ends(PyObject* self, PyObject* args) {
    return guarded([&] {
        PyObject* of = nullptr;
        parse(args, "O", &of);
        Ref branch;
        assign(branch, of, "branch");
        const NetworkModel& net = model(self).study.network;
        return list_of(protection::ends_of(net, branch), [&](End end) {
            return tuple(Names<End>::list[static_cast<int>(end)], protection::end_name(net, branch, end), int{protection::terminal_of(net, branch, end)->bus});
        });
    });
}

/// The damage curve of a line or transformer: (points, kV of its amps, ground shift or None), or None without the data.
PyObject* study_damage(PyObject* self, PyObject* args) {
    return guarded([&] {
        int id = 0, is_transformer = 0;
        parse(args, "ip", &id, &is_transformer);
        const auto curve = protection::damage_curve(model(self).study.network, {is_transformer ? Kind::Transformer2W : Kind::Line, id});
        if (!curve) return none();
        return tuple(list_of(curve->points, [](const auto& p) { return tuple(Real{p.amps}, Real{p.seconds}); }), Real{curve->base_kv}, curve->ground_shift);
    });
}

/// Seconds until damage at a current in amps at the voltage of the curve, or None.
PyObject* study_damage_time(PyObject* self, PyObject* args) {
    return guarded([&] {
        int id = 0, is_transformer = 0;
        double amps = 0.0;
        parse(args, "ipd", &id, &is_transformer, &amps);
        const auto curve = protection::damage_curve(model(self).study.network, {is_transformer ? Kind::Transformer2W : Kind::Line, id});
        return curve ? to_py(protection::damage_time_sec(*curve, amps)) : none();
    });
}

PyObject* study_curve_points(PyObject* self, PyObject* args) {
    return guarded([&] {
        int id = 0;
        const char* name = nullptr;
        double to = 0.0;
        parse(args, "isd", &id, &name, &to);
        auto& rg = need_relay(self, id);
        const auto& e = need_element(rg.oc_elements, name);
        const auto points = protection::curve_points(e, need_ct_ratio(rg, e), to);
        return list_of(points, [](const auto& p) { return tuple(Real{p.amps}, Real{p.seconds}); });
    });
}

protection::DistanceZone zone_in_primary_ohms(PyObject* self, int id, const char* name) {
    auto& rg = need_relay(self, id);
    auto zone = need_element(rg.distance_zones, name);
    if (!zone.in_primary_ohms) need_ct_ratio(rg, zone);
    edit::convert_zone_ohms(zone, true);
    return zone;
}

/// Corners of a zone in primary ohms.
PyObject* study_zone_outline(PyObject* self, PyObject* args) {
    return guarded([&] {
        int id = 0, whole = 0;
        const char* name = nullptr;
        parse(args, "isp", &id, &name, &whole);
        const auto zone = zone_in_primary_ohms(self, id, name);
        return list_of(whole ? protection::whole_zone_outline(zone) : protection::zone_outline(zone), [](Complex z) { return to_py(z); });
    });
}

PyObject* study_load_limits(PyObject* self, PyObject* args) {
    return guarded([&] {
        int id = 0;
        const char* name = nullptr;
        parse(args, "is", &id, &name);
        return list_of(protection::load_limits(zone_in_primary_ohms(self, id, name)),
                       [](const std::vector<Complex>& line) { return list_of(line, [](Complex z) { return to_py(z); }); });
    });
}

PyObject* study_convert_zone(PyObject* self, PyObject* args) {
    return guarded([&] {
        int id = 0, primary = 0;
        const char* name = nullptr;
        parse(args, "isp", &id, &name, &primary);
        auto& rg = need_relay(self, id);
        auto& zone = need_element(rg.distance_zones, name);
        if (zone.in_primary_ohms != (primary != 0)) need_ct_ratio(rg, zone);
        if (!edit::convert_zone_ohms(zone, primary != 0)) throw StudyError(rg.name + " " + zone.id + " has no VT ratio yet.");
        return none();
    });
}

// --- Study methods: solving -------------------------------------------------

/// Run f without holding the interpreter lock. f must not touch Python.
template <class F>
void unlocked(F f) {
    std::exception_ptr failed;
    Py_BEGIN_ALLOW_THREADS
    try {
        f();
    } catch (...) {
        failed = std::current_exception();
    }
    Py_END_ALLOW_THREADS
    if (failed) std::rethrow_exception(failed);
}

void refuse_if_blocked(const std::vector<edit::Issue>& found) {
    std::string problems;
    int count = 0;
    for (const auto& i : found) {
        if (i.blocks_solution && ++count <= 10) problems += "\n  " + i.text;
    }
    if (count > 10) problems += "\n  and " + std::to_string(count - 10) + " more";
    if (count) throw StudyError("The study cannot be solved yet:" + problems);
}

/// (load scale, generation scale, outages as [(kind, id)], (method, flat start, iterations, tolerance, Q limits, taps),
/// what is put in service as [(kind, id)], settings as dictionaries)
study::PowerFlowCase read_conditions(PyObject* o) {
    study::PowerFlowCase c;
    PyObject *outages = nullptr, *restored = nullptr, *settings = nullptr;
    int method = 0, flat = 0, q_limits = 0, taps = 0;
    parse(o, "ddO(ipidpp)OO", &c.load_scale, &c.generation_scale, &outages, &method, &flat, &c.max_iterations, &c.tolerance_pu,
          &q_limits, &taps, &restored, &settings);
    if (!std::isfinite(c.load_scale) || !std::isfinite(c.generation_scale)) throw StudyError("The scales should be finite numbers.");
    if (c.max_iterations < 1 || !(c.tolerance_pu > 0.0)) throw StudyError("max_iterations and tolerance_pu should be greater than zero.");
    c.method = static_cast<powerflow::PowerFlowMethod>(method);
    c.flat_start = flat != 0;
    c.q_limits = q_limits != 0;
    c.tap_changers = taps != 0;
    assign(c.outages, outages, "outages");
    assign(c.restored, restored, "restored");
    Setter{"changes", settings}("changes", c.settings);
    return c;
}

PyObject* study_power_flow(PyObject* self, PyObject* args) {
    return guarded([&] {
        const auto c = read_conditions(args);
        Model work;
        work.study.network = study::with_conditions(model(self).study.network, c);
        auto issues = edit::check(work.study.network);
        refuse_if_blocked(issues);
        powerflow::PowerFlowResult r;
        unlocked([&] { r = powerflow::PowerFlowSolver::solve(work.study.network, study::options_of(c)); });
        if (c.q_limits && c.method != powerflow::PowerFlowMethod::DC) {
            if (auto swing = study::swing_issue(work.study.network, r)) issues.push_back(std::move(*swing));
        }
        Owned out = own(PyDict_New());
        put(out.get(), "warnings", list_of(issues, [](const edit::Issue& i) { return to_py(i.text); }));
        put(out.get(), "summary", tuple(bool{r.converged}, int{r.iterations}, int{r.ultc_adjustments}, Real{r.max_p_mismatch_mw},
                                        Real{r.max_q_mismatch_mvar}, Real{r.total_gen_mw}, Real{r.total_gen_mvar}, Real{r.total_load_mw},
                                        Real{r.total_load_mvar}, Real{r.total_loss_mw}));
        put(out.get(), "buses", list_of(r.bus_results, [](const auto& b) {
            return tuple(b.bus_id, b.v_mag_pu, b.v_ang_deg, b.v_kv_ll, b.p_gen_mw, b.q_gen_mvar, b.p_load_mw, b.q_load_mvar);
        }));
        put(out.get(), "branches", list_of(r.branch_results, [](const auto& b) {
            return tuple(b.is_transformer, b.branch_id, Complex{b.p_from_to_mw, b.q_from_to_mvar},
                         Complex{b.p_to_from_mw, b.q_to_from_mvar}, b.loading_pct);
        }));
        put(out.get(), "transformers3", list_of(r.transformer3_results, [](const auto& t) {
            return tuple(t.id, t.s_mva[0], t.s_mva[1], t.s_mva[2]);
        }));
        return out;
    });
}

Seq012 scaled(const Seq012& v, Real k) { return {v.v0 * k, v.v1 * k, v.v2 * k}; }

template <class F>
void each_element(const protection::RelayGroup& rg, F f) {
    for (const auto& e : rg.oc_elements) f(e);
    for (const auto& z : rg.distance_zones) f(z);
    for (const auto& d : rg.diff_elements) f(d);
}

/// Why a relay measures nothing, or nothing.
const char* silent_because(const protection::RelayGroup& rg, const protection::RelayGroupEvaluation& seen) {
    if (!rg.in_service) return "out of service";
    if (!seen.terminal_bus_id) return "branch out of service or breaker open";
    bool any = false, ct = false, vt = false;
    each_element(rg, [&](const auto& e) {
        if (!e.enabled) return;
        any = true;
        ct = ct || e.transformers.ct_ratio() > 0.0;
        vt = vt || e.transformers.known();
    });
    return !any ? "" : !ct ? "no CT ratio" : !vt ? "no VT ratio" : "";
}

/// What each relay measures and does during one fault.
Owned relay_rows(const std::vector<protection::RelayGroup>& relays, const std::vector<protection::RelayGroupEvaluation>& seen) {
    Owned rows = own(PyList_New(0));
    for (std::size_t i = 0; i < seen.size(); ++i) {
        const auto& rg = relays[i];
        const auto& ev = seen[i];
        const auto elements = list_of(ev.element_ops, [&rg](const protection::ElementOperation& op) {
            const bool distance = op.element_type == "DIST";
            const bool pilot = op.element_type == "SCHEME";
            std::optional<Real> amps, multiple;
            std::optional<Complex> ohms;
            if (distance && op.operating_quantity < 1e5) { // otherwise it had too little current to measure
                const auto zone = std::find_if(rg.distance_zones.begin(), rg.distance_zones.end(), [&op](const auto& z) { return z.id == op.element_id; });
                const bool primary = zone == rg.distance_zones.end() || zone->in_primary_ohms;
                ohms = op.apparent_impedance_ohms / (primary ? 1.0 : zone->transformers.z_ohms_pri_to_sec_factor());
            }
            if (!distance && !pilot) {
                each_element(rg, [&](const auto& e) {
                    if (e.id == op.element_id) amps = op.operating_quantity * e.transformers.ct_ratio();
                });
                multiple = op.multiple_of_pickup;
            }
            const char* type = distance ? "distance" : pilot ? "pilot" : op.element_type == "DIFF" ? "differential" : "overcurrent";
            const bool operates = op.picked_up && op.relay_operate_time_sec;
            return tuple(op.element_id, type, bool{operates}, bool{op.directional_ok}, op.active_loop, amps, multiple, ohms,
                         operates ? op.relay_operate_time_sec : std::nullopt, operates ? op.breaker_clear_time_sec : std::nullopt, bool{op.picked_up}, op.held_by, op.silent_because);
        });
        const auto when = [&ev](Real t) { return ev.will_trip ? std::optional(t) : std::nullopt; };
        const Owned row = tuple(int{rg.id}, silent_because(rg, ev), ev.fastest_element_id, when(ev.fastest_relay_time_sec),
                                when(ev.fastest_breaker_clear_time_sec), ev.i_012_amps, ev.v_012_kv, own(Py_NewRef(elements.get())));
        if (PyList_Append(rows.get(), row.get()) < 0) throw PythonError{};
    }
    return rows;
}

/// What one loop of a zone measures while a fault moves along its line, in unbroken pieces of (percent, ohms).
PyObject* study_trajectory(PyObject* self, PyObject* args) {
    return guarded([&] {
        PyObject* conditions = nullptr;
        study::FaultCase fault;
        int where = 0, type = 0, from_flow = 0, inverters = 0, id = 0;
        const char* name = nullptr;
        const char* loop = nullptr;
        parse(args, "O!(iiiiddd)ppiss", &PyTuple_Type, &conditions, &where, &type, &fault.bus_id, &fault.line_id, &fault.percent, &fault.r_ohm, &fault.x_ohm,
              &from_flow, &inverters, &id, &name, &loop);
        static_cast<study::Case&>(fault) = read_conditions(conditions);
        fault.where = static_cast<shortcircuit::FaultLocationKind>(where);
        fault.type = static_cast<shortcircuit::FaultType>(type);
        fault.from_power_flow = from_flow != 0;
        fault.inverters = inverters != 0;
        auto& rg = need_relay(self, id);
        (void)need_element(rg.distance_zones, name);
        if (fault.where == shortcircuit::FaultLocationKind::Bus) throw StudyError("This fault is not on a line.");
        const auto& study = model(self).study;
        std::vector<study::FaultStep> steps;
        unlocked([&] { steps = study::slide_fault(study.network, study.relay_groups, fault); });
        return list_of(study::trajectory(steps, id, name, loop, study::counts_from_first_bus(study.network, rg, fault.line_id)),
                       [](const auto& piece) { return list_of(piece, [](const auto& p) { return tuple(p.percent, p.ohms); }); });
    });
}

/// When relays trip for a fault anywhere on some lines. Arguments: those of the fault, [(relay, element or nothing)], [line], or
/// no lines for that of the fault. Returns (line, whether it counts from its first bus, [(percent, [(seconds, element) or None])]).
PyObject* study_trip_times(PyObject* self, PyObject* args) {
    return guarded([&] {
        PyObject* conditions = nullptr;
        PyObject* wanted = nullptr;
        PyObject* on = nullptr;
        study::TimesRequest request;
        study::FaultCase& fault = request.fault;
        int where = 0, type = 0, from_flow = 0, inverters = 0;
        parse(args, "O!(iiiiddd)ppOO", &PyTuple_Type, &conditions, &where, &type, &fault.bus_id, &fault.line_id, &fault.percent, &fault.r_ohm, &fault.x_ohm,
              &from_flow, &inverters, &wanted, &on);
        static_cast<study::Case&>(fault) = read_conditions(conditions);
        fault.type = static_cast<shortcircuit::FaultType>(type);
        if (shortcircuit::is_open_phase(fault.type)) fault.where = shortcircuit::FaultLocationKind::SeriesLine;
        fault.from_power_flow = from_flow != 0;
        fault.inverters = inverters != 0;
        for (const auto& item : items_of(wanted, "elements")) {
            const char* element = nullptr;
            study::TimedElement e;
            parse(item.get(), "is", &e.relay_id, &element);
            (void)need_relay(self, e.relay_id);
            e.element = element;
            request.elements.push_back(std::move(e));
        }
        auto& study = model(self).study;
        std::vector<int> lines;
        for (const auto& item : items_of(on, "lines")) assign(lines.emplace_back(), item.get(), "lines");
        if (lines.empty()) {
            if (static_cast<shortcircuit::FaultLocationKind>(where) == shortcircuit::FaultLocationKind::Bus) throw StudyError("This fault is not on a line. Give the lines to move it along.");
            lines = {fault.line_id};
        }
        const auto path = study::follow(study.network, lines);
        if (!path) throw StudyError("These lines do not follow each other.");
        request.path = *path;
        for (const auto& l : request.path) {
            const auto& line = need(model(self), 1, study.network.lines_mut(), l.line_id);
            if (!line.in_service) throw StudyError("Line " + line.name + " is out of service, so it cannot be faulted.");
        }
        std::vector<study::LineTimes> times;
        unlocked([&] { times = study::times_along(study.network, study.relay_groups, request); });
        return list_of(times, [](const auto& l) {
            return tuple(l.line.line_id, l.line.from_first, list_of(l.places, [](const auto& place) {
                return tuple(place.percent, list_of(place.trips, [](const auto& trip) { return trip ? tuple(trip->seconds, trip->element) : none(); }));
            }));
        });
    });
}

/// Solve faults. Arguments: conditions, [(where, type, bus, line, percent, r ohm, x ohm)], from power flow, inverters,
/// whole network, relays. Returns one dictionary per fault.
PyObject* study_faults(PyObject* self, PyObject* args) {
    return guarded([&] {
        using namespace shortcircuit;
        PyObject* conditions = nullptr;
        PyObject* wanted = nullptr;
        int from_flow = 0, inverters = 0, whole = 0, with_relays = 0;
        parse(args, "O!Opppp", &PyTuple_Type, &conditions, &wanted, &from_flow, &inverters, &whole, &with_relays);
        const auto c = read_conditions(conditions);
        Model work;
        work.study.network = study::with_conditions(model(self).study.network, c);
        NetworkModel& net = work.study.network;
        if (with_relays) work.study.relay_groups = model(self).study.relay_groups;
        const auto& relays = work.study.relay_groups;

        std::vector<FaultSpec> specs;
        bool ground = false;
        for (const auto& item : items_of(wanted, "faults")) {
            int where = 0, type = 0;
            FaultSpec s{};
            parse(item.get(), "iiiiddd", &where, &type, &s.target_bus_id, &s.target_line_id, &s.line_location_pct, &s.r_fault_ohms, &s.x_fault_ohms);
            s.location_kind = static_cast<FaultLocationKind>(where);
            s.fault_type = static_cast<FaultType>(type);
            s.use_physical_ohms = true;
            if (!std::isfinite(s.r_fault_ohms) || !std::isfinite(s.x_fault_ohms)) throw StudyError("The fault impedance should be finite.");
            if (s.location_kind == FaultLocationKind::Bus) {
                need_buses(net, {s.target_bus_id});
            } else if (const auto& line = need(work, 1, net.lines_mut(), s.target_line_id); !line.in_service) {
                throw StudyError("Line " + line.name + " is out of service, so it cannot be faulted.");
            }
            ground = ground || study::needs_zero_sequence(s.fault_type);
            specs.push_back(s);
        }
        refuse_if_blocked(edit::check_fault_data(net, ground));
        if (from_flow) refuse_if_blocked(edit::check(net));

        ShortCircuitOptions options;
        options.include_ibr_contributions = inverters != 0;
        std::vector<FaultResult> results(specs.size());
        std::vector<std::vector<protection::RelayGroupEvaluation>> seen(specs.size());
        unlocked([&] {
            if (from_flow) {
                if (!powerflow::PowerFlowSolver::solve(net, study::options_of(c)).converged) {
                    throw StudyError("The power flow did not converge, so there are no pre-fault voltages.");
                }
                options.pre_fault = PreFaultCondition::PowerFlow;
            }
            in_parallel(specs.size(), [&](std::size_t i) {
                results[i] = ShortCircuitSolver::simulate_fault(net, specs[i], options);
                if (!results[i].success) throw StudyError("A fault could not be solved.");
                if (with_relays) seen[i] = protection::ProtectionEngine::evaluate_relays(net, relays, results[i]);
                if (!whole) { // a long sweep would otherwise hold every bus of every fault in memory
                    results[i].bus_states = {};
                    results[i].branch_contributions = {};
                    results[i].transformer3_contributions = {};
                    results[i].source_contributions = {};
                    results[i].bank_contributions = {};
                }
            });
        });

        const auto amps = [&](int bus) { return units::base_current_amps(net.base_mva(), net.bus_by_id(bus).base_kv); };
        return list_of(results, [&](const FaultResult& r) {
            Owned out = own(PyDict_New());
            const Real base = units::base_current_amps(net.base_mva(), r.fault_base_kv);
            put(out.get(), "point", tuple(r.fault_base_kv, scaled(r.i_fault_012_pu, base), r.v_fault_012_pu, r.z0_thevenin_pu,
                                          r.z1_thevenin_pu, r.z2_thevenin_pu, r.xr_ratio, r.inverters_settled));
            if (with_relays) put(out.get(), "relays", relay_rows(relays, seen[static_cast<std::size_t>(&r - results.data())]));
            if (!whole) return out;

            // Along a line, the solver adds a bus at the fault and a second piece of line. Leave those out.
            std::vector<const BusFaultState*> buses;
            for (const auto& b : r.bus_states) {
                if (net.bus_index(b.bus_id)) buses.push_back(&b);
            }
            std::vector<const BranchFaultContribution*> branches;
            for (const auto& b : r.branch_contributions) {
                if (b.is_transformer || find(work, 1, net.lines_mut(), b.branch_id)) branches.push_back(&b);
            }
            put(out.get(), "buses", list_of(buses, [](const BusFaultState* b) { return tuple(b->bus_id, b->base_kv, b->v_012_pu); }));
            put(out.get(), "branches", list_of(branches, [&](const BranchFaultContribution* b) {
                const auto ends = branch_end_currents(r, *b);
                std::pair<int, int> at;
                if (b->is_transformer) {
                    const auto& x = need(work, 2, net.transformers_2w_mut(), b->branch_id);
                    at = {x.bus_primary, x.bus_secondary};
                } else {
                    const auto& l = need(work, 1, net.lines_mut(), b->branch_id);
                    at = {l.bus_from, l.bus_to};
                }
                return tuple(b->is_transformer, b->branch_id, scaled(ends.from.value_or(Seq012{}), amps(at.first)),
                             scaled(ends.to.value_or(Seq012{}), amps(at.second)));
            }));
            put(out.get(), "transformers3", list_of(r.transformer3_contributions, [&](const auto& t) {
                const auto& x = need(work, 3, net.transformers_3w_mut(), t.id);
                return tuple(t.id, scaled(t.i_012_pu[0], amps(x.bus_primary)), scaled(t.i_012_pu[1], amps(x.bus_secondary)),
                             scaled(t.i_012_pu[2], amps(x.bus_tertiary)));
            }));
            put(out.get(), "sources", list_of(r.source_contributions, [&](const auto& s) {
                return tuple(s.is_inverter, s.id, scaled(s.i_012_pu, amps(s.bus_id)));
            }));
            Owned neutrals = own(PyList_New(0));
            const auto neutrals_of = [&](Kind kind, const auto& items) {
                for (const auto& e : items) {
                    const Ref ref{kind, e.id};
                    for (const End end : protection::ends_of(net, ref)) {
                        const auto up = is_neutral(end) ? protection::current_at(net, r, ref, end) : std::nullopt;
                        if (!up) continue;
                        const Owned row = tuple(to_py(ref), protection::end_name(net, ref, end), Complex{up->residual_3i0()});
                        if (PyList_Append(neutrals.get(), row.get()) < 0) throw PythonError{};
                    }
                }
            };
            neutrals_of(Kind::Transformer2W, net.transformers_2w());
            neutrals_of(Kind::Transformer3W, net.transformers_3w());
            neutrals_of(Kind::GroundingBank, net.grounding_banks());
            put(out.get(), "neutrals", neutrals);
            return out;
        });
    });
}

// --- Study methods: coordination pairs --------------------------------------

study::PairKey read_key(PyObject* o) {
    const char* kind = nullptr;
    study::PairKey key;
    parse(o, "iis", &key.primary_id, &key.backup_id, &kind);
    key.kind = enum_value<protection::PairKind>(to_py(kind).get(), "kind");
    return key;
}
Owned to_py(const study::PairKey& k) { return tuple(int{k.primary_id}, int{k.backup_id}, Names<protection::PairKind>::list[static_cast<int>(k.kind)]); }

study::Pair need_pair(const Study& study, const study::PairKey& key) {
    if (auto pair = study::pair_of(study, key)) return std::move(*pair);
    throw StudyError("These two relays are not a coordination pair. Add one with study.pairs.add().");
}
std::vector<study::Pair> read_pairs(const Study& study, PyObject* keys) {
    std::vector<study::Pair> pairs;
    for (const auto& k : items_of(keys, "pairs")) pairs.push_back(need_pair(study, read_key(k.get())));
    return pairs;
}
Owned refs_of(const std::vector<Ref>& refs) { return list_of(refs, [](const Ref& r) { return to_py(r); }); }

/// Every pair: (key, found by Vail, on, own margin or None, notes, searched, [(outages ruled out, note)], [numbers of its cases], outages without a solution).
PyObject* study_pairs(PyObject* self, PyObject*) {
    return guarded([&] {
        const Study& s = model(self).study;
        return list_of(study::pairs_of(s), [&](const study::Pair& p) {
            std::vector<int> cases;
            for (const auto& c : s.cases.pair_cases) {
                if (c.pair_id == p.settings.id) cases.push_back(c.id);
            }
            return tuple(to_py(p.key()), bool{p.found}, p.on(), p.settings.min_margin_sec, p.settings.notes, !p.settings.searched.empty(),
                         list_of(p.settings.ruled_out, [](const study::RuledOut& r) { return tuple(refs_of(r.outages), r.note); }),
                         list_of(cases, [](int id) { return to_py(id); }), int{p.settings.unsolved});
        });
    });
}

/// Change what is stored about a pair: any of on, added, min_margin_sec, notes and matrix. Returns its stored number.
PyObject* study_set_pair(PyObject* self, PyObject* args) {
    return guarded([&] {
        PyObject *wanted = nullptr, *values = nullptr;
        parse(args, "O!O!", &PyTuple_Type, &wanted, &PyDict_Type, &values);
        Study edited = model(self).study;
        const auto key = read_key(wanted);
        const bool adding = PyDict_GetItemString(values, "added") != nullptr;
        if (adding) {
            if (const auto problem = study::pair_problem(edited, key)) throw StudyError(*problem);
            if (study::pair_of(edited, key)) throw StudyError("There is already a pair of these two.");
        } else {
            need_pair(edited, key);
        }
        study::PairSettings pair = study::settings_for(edited.cases, key);
        PyObject *name = nullptr, *value = nullptr; // borrowed
        for (Py_ssize_t at = 0; PyDict_Next(values, &at, &name, &value);) {
            const std::string what = text(name, "A field name");
            if (what == "on") {
                bool on = true;
                assign(on, value, "on");
                pair.off = !on;
            } else if (what == "added") {
                pair.added = true;
            } else if (what == "notes") {
                assign(pair.notes, value, "notes");
            } else if (what == "min_margin_sec") {
                pair.min_margin_sec.reset();
                if (value == Py_None) continue;
                Real margin = 0.0;
                assign(margin, value, "min_margin_sec");
                if (!(margin > 0.0)) throw StudyError("min_margin_sec should be greater than zero, or None.");
                pair.min_margin_sec = margin;
            } else if (what == "matrix") {
                const auto has = [&](int relay, const std::string& element) {
                    if (element == protection::kAnyElement && key.kind == protection::PairKind::Time) return true;
                    const auto all = protection::matrix_elements(need(model(self), kRelay, model(self).study.relay_groups, relay), key.kind);
                    return std::any_of(all.begin(), all.end(), [&](const auto& e) { return e.id == element; });
                };
                std::vector<study::ElementPair> ticked;
                for (const auto& cell : items_of(value, "matrix")) {
                    const auto two = items_of(cell.get(), "matrix");
                    if (two.size() != 2) wrong("matrix", "should list two element names for each tick");
                    const study::ElementPair e{text(two[0].get(), "matrix"), text(two[1].get(), "matrix")};
                    if (e == protection::kBackupSees && key.kind == protection::PairKind::Time) {
                        ticked.push_back(e);
                        continue;
                    }
                    if (!has(key.primary_id, e.primary)) throw StudyError("The primary has no element " + e.primary + " in use.");
                    if (!has(key.backup_id, e.backup)) throw StudyError("The backup has no element " + e.backup + " in use.");
                    ticked.push_back(e);
                }
                study::set_matrix(edited, pair, ticked);
            } else {
                throw StudyError("A pair has no " + what + ".");
            }
        }
        const int id = pair.id;
        study::settings_for(edited.cases, key) = std::move(pair);
        if (PyDict_Size(values) > 0) study::tidy_pairs(edited.cases); // nothing to change: the number is wanted, for a case
        model(self).study = std::move(edited);
        return to_py(id);
    });
}

PyObject* study_remove_pair(PyObject* self, PyObject* args) {
    return guarded([&] {
        PyObject* wanted = nullptr;
        parse(args, "O!", &PyTuple_Type, &wanted);
        Model& m = model(self);
        const auto key = read_key(wanted);
        need_pair(m.study, key);
        study::remove_pair(m.study.cases, key);
        for (auto& index : m.index) index.clear();
        return none();
    });
}

Owned to_py(const study::ElementPair& e) { return tuple(e.primary, e.backup); }

/// (elements of the primary, elements of the backup, [(ticked pair of them, what that check is called)]).
PyObject* study_matrix(PyObject* self, PyObject* args) {
    return guarded([&] {
        PyObject* wanted = nullptr;
        parse(args, "O!", &PyTuple_Type, &wanted);
        Model& m = model(self);
        const auto pair = need_pair(m.study, read_key(wanted));
        const auto names = [&](int relay) {
            return list_of(protection::matrix_elements(need(m, kRelay, m.study.relay_groups, relay), pair.key().kind), [](const auto& e) { return to_py(e.id); });
        };
        return tuple(names(pair.settings.primary_id), names(pair.settings.backup_id),
                     list_of(study::matrix_of(m.study, pair.settings),
                             [&](const study::ElementPair& e) { return tuple(to_py(e), study::check_name(m.study, pair.key(), e)); }));
    });
}

/// A fault and how a check of a pair came out, with the case it belongs to or 0.
Owned pair_row(int case_id, const std::string& problem, const study::ElementPair& check, const study::Tried& t, const std::optional<study::PairResult>& r,
               const std::vector<std::string>& changes) {
    const study::FaultSetup& f = t.fault;
    const study::PairResult& has = r ? *r : study::PairResult{};
    return tuple(int{case_id}, problem, to_py(check), refs_of(t.outages), Names<shortcircuit::FaultLocationKind>::list[static_cast<int>(f.where)], int{f.at().id}, Real{f.percent}, Real{f.r_ohm},
                 Names<shortcircuit::FaultType>::list[static_cast<int>(f.type)], r ? to_py(Names<protection::PairVerdict>::list[static_cast<int>(has.verdict)]) : none(),
                 has.primary_element, has.primary_sec, has.backup_element, has.backup_sec, has.margin, t.primary_reach, t.backup_reach, t.share,
                 list_of(changes, [](const std::string& w) { return to_py(w); }), bool{f.from_power_flow});
}

/// [(key, problem, has to be searched, rows)], with a row for each case.
PyObject* study_evaluate_pairs(PyObject* self, PyObject* args) {
    return guarded([&] {
        PyObject* keys = nullptr;
        int keep = 0;
        parse(args, "Op", &keys, &keep);
        const Study copy = model(self).study;
        const auto pairs = read_pairs(copy, keys);
        study::StudyResults r;
        unlocked([&] { r.pairs = study::evaluate_pairs(copy, pairs); });
        if (keep) study::accept(model(self).study.cases, r);
        return list_of(r.pairs, [&](const study::PairOutcome& o) {
            Owned rows = own(PyList_New(0));
            const auto add = [&rows](const Owned& row) {
                if (PyList_Append(rows.get(), row.get()) < 0) throw PythonError{};
            };
            for (const auto& c : o.cases) {
                const auto of = std::find_if(copy.cases.pair_cases.begin(), copy.cases.pair_cases.end(), [&c](const auto& e) { return e.id == c.case_id; });
                add(pair_row(c.case_id, c.problem, of->check, {of->outages, *of, {}, {}, {}, c.share}, c.result, c.changes));
            }
            return tuple(to_py(o.key), o.problem, bool{o.problem.empty() && (!o.searched || o.search_again)}, std::move(rows));
        });
    });
}

/// Search, and keep the worst cases. Returns [(key, problem, [every outage tried, the worst first, for each type of fault])].
PyObject* study_find_worst(PyObject* self, PyObject* args) {
    return guarded([&] {
        PyObject* keys = nullptr;
        parse(args, "O", &keys);
        Model& m = model(self);
        const Study copy = m.study;
        const auto pairs = read_pairs(copy, keys);
        std::vector<study::PairSearch> found;
        unlocked([&] { found = study::find_worst(copy, pairs); });
        for (const auto& s : found) {
            study::store_worst(m.study, s);
            m.searches[s.key] = s;
        }
        for (auto& index : m.index) index.clear();
        return list_of(found, [](const study::PairSearch& s) {
            Owned rows = own(PyList_New(0));
            for (const auto& check : s.checks) {
                for (const auto& type : check.tried) {
                    for (const auto& t : type) {
                        if (PyList_Append(rows.get(), pair_row(0, {}, check.check, t, t.result, {}).get()) < 0) throw PythonError{};
                    }
                }
            }
            return tuple(to_py(s.key), s.problem, std::move(rows), list_of(s.unsolved, [](const auto& o) { return refs_of(o); }));
        });
    });
}

/// Put the worst cases of the last search in place, if it still holds. Otherwise the pair has to be searched again.
void follow_search(Model& m, const study::PairKey& key) {
    const auto search = m.searches.find(key);
    const auto pair = study::pair_of(m.study, key);
    if (search != m.searches.end() && pair && search->second.signature == study::signature_of(m.study, pair->settings)) study::store_worst(m.study, search->second);
    study::tidy_pairs(m.study.cases);
    for (auto& index : m.index) index.clear();
}

/// Make a case of a pair the worst one of its check and type of fault, whatever a search finds. Returns its new number.
PyObject* study_choose_worst(PyObject* self, PyObject* args) {
    return guarded([&] {
        int id = 0;
        parse(args, "i", &id);
        Model& m = model(self);
        const study::PairCase from = need(m, kPairCase, m.study.cases.pair_cases, id);
        const auto pair = std::find_if(m.study.cases.pairs.begin(), m.study.cases.pairs.end(), [&from](const auto& p) { return p.id == from.pair_id; });
        const auto ticked = study::matrix_of(m.study, *pair);
        if (std::find(ticked.begin(), ticked.end(), from.check) == ticked.end()) throw StudyError("This check is not ticked in the trip matrix.");
        std::size_t type = 0; // the phases do not matter for which row it is
        const auto name = [](shortcircuit::FaultType t) { return std::string(Names<shortcircuit::FaultType>::list[static_cast<int>(t)]).substr(0, 3); };
        while (type < study::kPairFaults.size() && name(study::kPairFaults[type]) != name(from.type)) ++type;
        if (type < study::kPairFaults.size() && !m.study.cases.coordination.fault_types[type]) throw StudyError("This type of fault is turned off. See study.pairs.fault_types.");
        if (type == study::kPairFaults.size() || !study::faults_of(m.study, pair->key(), from.check)[type]) throw StudyError("This type of fault does not test this check.");
        const auto key = pair->key();
        std::erase_if(m.study.cases.pair_cases, [id](const auto& c) { return c.id == id; });
        const int made = study::choose_worst(m.study, key, from.check, study::kPairFaults[type], from, from);
        for (auto& c : m.study.cases.pair_cases) {
            if (c.id == made) c.notes = from.notes;
        }
        for (auto& index : m.index) index.clear();
        return to_py(made);
    });
}

PyObject* study_release_worst(PyObject* self, PyObject* args) {
    return guarded([&] {
        int id = 0;
        parse(args, "i", &id);
        Model& m = model(self);
        const auto& c = need(m, kPairCase, m.study.cases.pair_cases, id);
        if (!c.fixed) throw StudyError("This worst case was found, not chosen.");
        const auto pair = std::find_if(m.study.cases.pairs.begin(), m.study.cases.pairs.end(), [&c](const auto& p) { return p.id == c.pair_id; });
        const auto key = pair->key();
        study::release_worst(m.study.cases, id);
        follow_search(m, key);
        return none();
    });
}

/// Rule an outage out for a pair, or bring it back with None for the note. The next worst case takes its place if the last
/// search still holds. Otherwise the pair has to be searched again.
PyObject* study_rule_out(PyObject* self, PyObject* args) {
    return guarded([&] {
        PyObject *wanted = nullptr, *items = nullptr;
        const char* note = nullptr;
        parse(args, "O!Oz", &PyTuple_Type, &wanted, &items, &note);
        Model& m = model(self);
        const auto key = read_key(wanted);
        const auto pair = need_pair(m.study, key);
        std::vector<Ref> outages;
        assign(outages, items, "outages");
        if (outages.empty()) throw StudyError("Name the equipment that is out.");
        if (note) study::rule_out(m.study.cases, key, outages, note);
        else if (!study::ruled_out(pair.settings, outages)) throw StudyError("This outage is not ruled out.");
        else study::bring_back(m.study.cases, key, outages);
        follow_search(m, key);
        return none();
    });
}

std::vector<int> read_relays(const Study& study, PyObject* items) {
    std::vector<int> ids;
    for (const auto& i : items_of(items, "relays")) {
        int id = 0;
        assign(id, i.get(), "relays");
        if (std::none_of(study.relay_groups.begin(), study.relay_groups.end(), [id](const auto& r) { return r.id == id; })) throw StudyError("There is no relay " + std::to_string(id) + ".");
        ids.push_back(id);
    }
    return ids;
}

Owned coverage_row(study::CoverageRow row, const study::Reach& reach) {
    row.worst = reach;
    return tuple(row.element, bool{row.high_set}, int{row.line.line.id}, bool{row.line.own}, Real{reach.percent}, Names<study::CoverageVerdict>::list[static_cast<int>(reach.verdict)], bool{row.good()},
                 Names<shortcircuit::FaultType>::list[static_cast<int>(reach.fault.type)], Real{reach.fault.percent}, refs_of(reach.outages), bool{reach.fault.from_power_flow});
}

/// [(relay, problem, has to be searched, the worst row of each element and line, [(element, percent of the maximum load, its amperes, good)])].
PyObject* study_evaluate_coverage(PyObject* self, PyObject* args) {
    return guarded([&] {
        PyObject* items = nullptr;
        parse(args, "O", &items);
        const Study copy = model(self).study;
        const auto ids = read_relays(copy, items);
        std::vector<study::CoverageOutcome> all;
        unlocked([&] { all = study::evaluate_coverage(copy, ids); });
        return list_of(all, [](const study::CoverageOutcome& o) {
            std::vector<study::CoverageRow> known;
            for (const auto& r : o.rows) {
                if (r.worst) known.push_back(r);
            }
            return tuple(int{o.relay_id}, o.problem, bool{o.problem.empty() && (!o.searched || o.search_again)}, list_of(known, [](const auto& r) { return coverage_row(r, *r.worst); }),
                         list_of(o.load, [](const auto& l) { return tuple(l.element, l.percent, Real{l.amps}, bool{l.good()}); }));
        });
    });
}

/// Search, and keep the worst outages. Returns [(relay, problem, [every outage tried, the worst first, for each element and line])].
PyObject* study_find_coverage(PyObject* self, PyObject* args) {
    return guarded([&] {
        PyObject* items = nullptr;
        parse(args, "O", &items);
        Model& m = model(self);
        const Study copy = m.study;
        const auto ids = read_relays(copy, items);
        std::vector<study::CoverageSearch> found;
        unlocked([&] { found = study::find_coverage(copy, ids); });
        for (const auto& s : found) {
            study::store_coverage(m.study, s);
            m.coverage[s.relay_id] = s;
        }
        return list_of(found, [](const study::CoverageSearch& s) {
            Owned rows = own(PyList_New(0));
            for (const auto& [row, tried] : s.rows) {
                for (const auto& reach : tried) {
                    if (PyList_Append(rows.get(), coverage_row(row, reach).get()) < 0) throw PythonError{};
                }
            }
            return tuple(int{s.relay_id}, s.problem, std::move(rows), list_of(s.unsolved, [](const auto& o) { return refs_of(o); }));
        });
    });
}

/// Rule an outage out for how far a relay sees, or bring it back with None for the note. Without outages, only returns those that
/// are ruled out: [(outages, note)].
PyObject* study_rule_out_coverage(PyObject* self, PyObject* args) {
    return guarded([&] {
        int id = 0;
        PyObject* items = nullptr;
        const char* note = nullptr;
        parse(args, "i|Oz", &id, &items, &note);
        Model& m = model(self);
        need(m, kRelay, m.study.relay_groups, id);
        if (items) {
            std::vector<Ref> outages;
            assign(outages, items, "outages");
            if (outages.empty()) throw StudyError("Name the equipment that is out.");
            const auto* now = study::coverage_of(m.study.cases, id);
            if (note) study::rule_out(m.study.cases, id, outages, note);
            else if (!now || !study::ruled_out(*now, outages)) throw StudyError("This outage is not ruled out.");
            else study::bring_back(m.study.cases, id, outages);
            // As with pairs: the next worst takes its place if the last search still holds.
            const auto search = m.coverage.find(id);
            if (search != m.coverage.end() && search->second.signature == study::coverage_signature(m.study, id)) study::store_coverage(m.study, search->second);
        }
        const auto* now = study::coverage_of(m.study.cases, id);
        return list_of(now ? now->ruled_out : std::vector<study::RuledOut>(), [](const study::RuledOut& r) { return tuple(refs_of(r.outages), r.note); });
    });
}

/// [(branch, end, keys of the pairs that are listed under it)] for a coordination study.
PyObject* study_terminal_pairs(PyObject* self, PyObject* args) {
    return guarded([&] {
        int id = 0;
        parse(args, "i", &id);
        Model& m = model(self);
        const auto& in = need(m, kCaseStudy, m.study.cases.studies, id);
        return list_of(study::pairs_in(m.study, in, study::pairs_of(m.study)), [](const study::TerminalPairs& t) {
            return tuple(to_py(t.terminal.branch), Names<End>::list[static_cast<int>(t.terminal.end)], list_of(t.pairs, [](const study::Pair& p) { return to_py(p.key()); }));
        });
    });
}

/// With a dictionary, changes the settings for all pairs. Returns them.
PyObject* study_coordination(PyObject* self, PyObject* args) {
    return guarded([&] {
        PyObject* values = nullptr;
        parse(args, "|O!", &PyDict_Type, &values);
        auto& setup = model(self).study.cases.coordination;
        if (values) {
            study::CoordinationSetup draft = setup;
            Setter::fill(draft, values);
            if (!(draft.min_margin_sec > 0.0)) throw StudyError("min_margin_sec should be greater than zero.");
            if (draft.buses_out < 0) throw StudyError("buses_out should not be negative.");
            if (!(draft.ground_r_ohm >= 0.0)) throw StudyError("ground_r_ohm should not be negative.");
            if (draft.fault_types == study::ByFault<bool>{}) throw StudyError("fault_types should have at least one type of fault.");
            setup = draft;
        }
        return to_dict(setup);
    });
}

// --- Study methods: studies and contingencies -------------------------------

/// Solve the power flows of a study or of one contingency, with 0 for the number not wanted.
PyObject* study_results(PyObject* self, PyObject* args) {
    return guarded([&] {
        study::Scope scope;
        int keep = 0;
        parse(args, "iip", &scope.study, &scope.contingency, &keep);
        const Study copy = model(self).study;
        study::StudyResults r;
        unlocked([&] { r = study::evaluate(copy, scope); });
        if (keep) study::accept(model(self).study.cases, r);
        return list_of(r.flows, [&](const study::FlowOutcome& o) {
            return tuple(int{o.contingency_id}, o.problem, o.numbers ? to_dict(*o.numbers) : none(), list_of(o.changes, [](const std::string& w) { return to_py(w); }),
                         int{o.low}, int{o.high}, int{o.overloaded}, bool{o.swing_over});
        });
    });
}

/// One contingency for each outage. Returns their numbers.
PyObject* study_add_outages(PyObject* self, PyObject* args) {
    return guarded([&] {
        int from = 0;
        PyObject* items = nullptr;
        parse(args, "iO", &from, &items);
        Model& m = model(self);
        need(m, kContingency, m.study.cases.contingencies, from);
        std::vector<Ref> refs;
        assign(refs, items, "outages");
        for (const Ref& r : refs) {
            if (!study::can_be_out(r.kind)) throw StudyError("A bus cannot be taken out of service. Take out what is connected to it.");
        }
        std::vector<int> before;
        for (const auto& c : m.study.cases.contingencies) before.push_back(c.id);
        study::add_outages(m.study, from, refs);
        for (auto& index : m.index) index.clear();
        Owned added = own(PyList_New(0));
        for (const auto& c : m.study.cases.contingencies) {
            if (std::find(before.begin(), before.end(), c.id) != before.end()) continue;
            if (PyList_Append(added.get(), to_py(c.id).get()) < 0) throw PythonError{};
        }
        return added;
    });
}

PyObject* study_duplicate(PyObject* self, PyObject* args) {
    return guarded([&] {
        const char* kind = nullptr;
        int id = 0;
        parse(args, "si", &kind, &id);
        Model& m = model(self);
        const int made = kind_number(kind) == kCaseStudy ? study::duplicate_study(m.study.cases, id) : study::duplicate_contingency(m.study.cases, id);
        if (!made) throw StudyError(std::string("There is no ") + kind + " " + std::to_string(id) + " in this study.");
        for (auto& index : m.index) index.clear();
        return to_py(made);
    });
}

// --- Comparing ----------------------------------------------------------------

/// ([(what, kind, name, within, number, identity, about, [(field, before, after, about, name in the file)])], other base, by number)
PyObject* study_compare(PyObject* self, PyObject* args) {
    return guarded([&] {
        PyObject* other = nullptr;
        parse(args, "O!", Py_TYPE(self), &other);
        const auto found = project::compare(settled(self), settled(other));
        static constexpr const char* kAbout[] = {"model", "drawing", "results"};
        static constexpr const char* kWhat[] = {"added", "deleted", "changed"};
        const auto about = [](project::Topic t) { return kAbout[static_cast<int>(t)]; };
        const auto fields = [&about](const std::vector<project::FieldChange>& all, auto label) {
            return list_of(all, [&](const project::FieldChange& f) { return tuple(label(f.field).value_or(f.field), f.before_text, f.after_text, about(f.topic), f.field); });
        };
        Owned out = own(PyList_New(0));
        const auto add = [&out](const Owned& row) {
            if (PyList_Append(out.get(), row.get()) < 0) throw PythonError{};
        };
        if (!found.system.empty()) {
            add(tuple("changed", "Study", "", "", 0, "", "model", fields(found.system, [](const std::string& f) { return project::system_field_text(f); })));
        }
        for (const auto& i : found.items) {
            const bool part = i.kind == edit::RecordKind::Pair || i.kind == edit::RecordKind::PairCase || i.kind == edit::RecordKind::Coverage;
            add(tuple(kWhat[static_cast<int>(i.what)], project::kind_text(i.kind), i.name, i.within, int{i.after_number ? i.after_number : i.before_number},
                      part && i.key.find(" > ") != std::string::npos ? std::string() : i.key, about(i.topic()),
                      fields(i.fields, [&i](const std::string& f) { return project::field_text(i.kind, f); })));
        }
        return tuple(std::move(out), bool{found.other_base}, bool{found.by_number});
    });
}

/// What became of the changes of two studies, with the choices so far as {id: "mine" or "theirs"}:
/// ([(id, kind, name, within, label, about, mine, theirs, side, open, because, [(value, base, mine, theirs)])], notes, by number, study or None)
Owned merged(PyTypeObject* type, const Study& base, PyObject* mine, PyObject* theirs, PyObject* chosen, const std::optional<project::Brought>& brought) {
    project::Choices choices;
    PyObject *id = nullptr, *side = nullptr;
    for (Py_ssize_t at = 0; PyDict_Next(chosen, &at, &id, &side);) {
        const char* key = PyUnicode_AsUTF8AndSize(id, nullptr);
        const char* value = key ? PyUnicode_AsUTF8AndSize(side, nullptr) : nullptr;
        if (!value) throw PythonError{};
        choices[key] = std::string_view(value) == "mine" ? project::Side::Mine : project::Side::Theirs;
    }
    const project::Merge merge(base, settled(mine), settled(theirs), brought ? project::Side::Mine : project::Side::Theirs);
    const auto result = merge.resolve(choices);
    static constexpr const char* kAbout[] = {"model", "drawing", "results"};
    static constexpr const char* kWhat[] = {"added", "deleted", "changed"};
    const auto did = [](const auto& what) { return what ? kWhat[static_cast<int>(*what)] : ""; };
    Owned out = own(PyList_New(0));
    for (std::size_t i = 0; i < result.taken.size(); ++i) {
        const auto& d = merge.decisions()[i];
        const auto& t = result.taken[i];
        const auto row = tuple(d.id, d.system ? std::string("Study") : std::string(project::kind_text(d.kind)), d.name, d.within, d.label, kAbout[static_cast<int>(d.topic)],
                               did(d.mine), did(d.theirs), d.both ? "both" : t.side == project::Side::Mine ? "mine" : "theirs", bool{t.open}, t.because,
                               list_of(d.values, [](const auto& v) { return tuple(v.label, v.base, v.mine, v.theirs); }));
        if (PyList_Append(out.get(), row.get()) < 0) throw PythonError{};
    }
    Owned made = none();
    if (!result.open) {
        made = wrap(type, result.study);
        const Model& from = model(brought ? mine : theirs); // the file that the result goes on from
        Model& to = model(made.get());
        to.path = from.path;
        to.file = from.file;
        if (brought) {
            to.pending = from.pending;
            to.pending.brought.push_back(*brought);
        }
    }
    return tuple(std::move(out), list_of(result.notes, [](const std::string& n) { return to_py(n); }), merge.by_number(), std::move(made));
}

/// This is where both started from.
PyObject* study_merge(PyObject* self, PyObject* args) {
    return guarded([&] {
        PyObject *mine = nullptr, *theirs = nullptr, *chosen = nullptr;
        parse(args, "O!O!O!", Py_TYPE(self), &mine, Py_TYPE(self), &theirs, &PyDict_Type, &chosen);
        return merged(Py_TYPE(self), settled(self), mine, theirs, chosen, std::nullopt);
    });
}

// --- Versions -----------------------------------------------------------------

/// The versions in the file of a study, and what the next save adds to them.
project::History history_of(PyObject* self) {
    const Model& m = model(self);
    project::History h(m.file.text);
    if (m.pending.brought.empty()) return h;
    project::Version next;
    next.stamp = project::new_stamp();
    next.brought = m.pending.brought;
    h.add(std::move(next), io::JsonModelIO::to_json_string(settled(self)));
    return h;
}

/// The same as merge(), from the last version that both have in common. None if there isn't any.
PyObject* study_bring_in(PyObject* self, PyObject* args) {
    return guarded([&] {
        PyObject *other = nullptr, *chosen = nullptr;
        parse(args, "O!O!", Py_TYPE(self), &other, &PyDict_Type, &chosen);
        const project::History mine = history_of(self), theirs = history_of(other);
        const auto common = project::common_version(mine, theirs);
        if (!common) return none();
        const Study base = io::JsonModelIO::from_json_string(common->text);
        return merged(Py_TYPE(self), base, self, other, chosen, project::brought_from(theirs, project::file_name(model(other).path), mine));
    });
}

/// [(id, by, at, what, name, [files that it has changes from], cleared, since)], the newest first
PyObject* study_history(PyObject* self, PyObject*) {
    return guarded([&] {
        const project::History h(model(self).file.text);
        return list_of(h.versions(), [](const project::Version& v) {
            return tuple(v.stamp.id, v.stamp.by, v.stamp.at, v.what, v.name, list_of(v.brought, [](const project::Brought& b) { return to_py(b.file); }), static_cast<int>(v.cleared), v.since);
        });
    });
}

PyObject* study_version(PyObject* self, PyObject* args) {
    return guarded([&] {
        const char* id = nullptr;
        parse(args, "s", &id);
        const project::History h(model(self).file.text);
        const auto at = h.find(id);
        if (!at) throw StudyError("The file has no such version.");
        return wrap(Py_TYPE(self), io::JsonModelIO::from_json_string(h.text_of(*at)));
    });
}

PyObject* study_export(PyObject* self, PyObject* args) {
    return guarded([&] {
        const char* path = nullptr;
        parse(args, "s", &path);
        const Model& m = model(self);
        const std::string text = io::JsonModelIO::to_json_string(settled(self));
        const project::History h(m.file.text);
        if (h.versions().empty() || h.text() != text) throw StudyError("Save the study first. Only a saved version can be exported.");
        if (same_file(m.path, path)) throw StudyError("This is the file of the study itself. Export to another one.");
        project::export_version(path, h.versions().front(), text);
        return none();
    });
}

// --- Issued studies -----------------------------------------------------------

/// [(about, state, subject, item, conditions, was, now, was_bad, now_bad, [notes])]
Owned lines_to_py(const std::vector<project::ResultLine>& lines) {
    static constexpr const char* kAbout[] = {"power flow", "pair", "coverage", "load"};
    static constexpr const char* kState[] = {"same", "changed", "worse", "gone", "new"};
    return list_of(lines, [](const project::ResultLine& l) {
        return tuple(std::string(kAbout[static_cast<int>(l.about)]), std::string(kState[static_cast<int>(l.state)]), l.subject, l.item, l.conditions, l.was, l.now,
                     bool{l.was_bad}, bool{l.now_bad}, list_of(l.notes, [](const std::string& n) { return to_py(n); }));
    });
}

/// Write the saved version with its results. Returns reasons to look at it again.
PyObject* study_issue(PyObject* self, PyObject* args) {
    return guarded([&] {
        const char* path = nullptr;
        parse(args, "s", &path);
        const Model& m = model(self);
        const Study copy = settled(self);
        const std::string text = io::JsonModelIO::to_json_string(copy);
        const project::History h(m.file.text);
        if (h.versions().empty() || h.text() != text) throw StudyError("Save the study first. Only a saved version can be issued.");
        if (same_file(m.path, path)) throw StudyError("This is the file of the study itself. Issue to another one.");
        project::keep_issued(path);
        study::StudyResults r;
        unlocked([&] { r = study::evaluate(copy); });
        project::issue_version(path, h.versions().front(), text, r);
        return list_of(project::issue_warnings(copy, r), [](const std::string& w) { return to_py(w); });
    });
}

/// (by, at, version of Vail, intact, lines), or None
PyObject* study_issued(PyObject* self, PyObject*) {
    return guarded([&] {
        const std::string& text = model(self).file.text;
        const auto issued = project::issued_of(text);
        if (!issued) return none();
        return tuple(issued->by, issued->at, issued->vail, bool{issued->intact}, lines_to_py(project::lines_of(io::JsonModelIO::from_json_string(text), issued->results)));
    });
}

/// (lines, searched, search_again). Without another model, the issued study itself is solved again.
PyObject* study_check_issued(PyObject* self, PyObject* args) {
    return guarded([&] {
        PyObject* other = nullptr;
        int search = 0;
        parse(args, "Op", &other, &search);
        const std::string& text = model(self).file.text;
        const auto issued = project::issued_of(text);
        if (!issued) throw StudyError("This is not an issued study.");
        const Study own = io::JsonModelIO::from_json_string(text);
        const Study in = other == Py_None ? own : settled(other);
        std::optional<project::IssuedCheck> check;
        unlocked([&] { check = project::check_issued(own, issued->results, in, search != 0); });
        return tuple(lines_to_py(check->lines), bool{check->searched}, bool{check->search_again});
    });
}

PyObject* study_clear_history(PyObject* self, PyObject*) {
    return guarded([&] {
        model(self).pending.clear = true;
        return none();
    });
}

// --- Module -----------------------------------------------------------------

template <class T>
Owned describe(T item) {
    Owned rows = own(PyList_New(0));
    Describer describer{rows.get()};
    io::fields(describer, item);
    return rows;
}

/// {kind: [(field, type, default, allowed values)]}; the typed Python classes are generated from this.
/// The parts of a relay are listed as "relay." and the field that holds them.
PyObject* module_schema(PyObject*, PyObject*) {
    return guarded([&] {
        Owned out = own(PyDict_New());
        put(out.get(), "relay.pilot_scheme", describe(protection::PilotSchemeConfig{}));
        put(out.get(), "relay.devices", describe(protection::RelayDevice{}));
        put(out.get(), "relay.oc_elements", describe(protection::OvercurrentElement{}));
        put(out.get(), "relay.distance_zones", describe(protection::DistanceZone{}));
        put(out.get(), "relay.diff_elements", describe(protection::DifferentialElement{}));
        Study empty;
        for (int k = 0; k < kKindCount; ++k) {
            put(out.get(), kKinds[k], with(empty, k, [&](auto& all) {
                return describe(blank<typename std::decay_t<decltype(all)>::value_type>(empty.network));
            }));
        }
        return out;
    });
}

PyMethodDef study_methods[] = {
    {"copy", study_copy, METH_NOARGS, nullptr},
    {"restore", study_restore, METH_VARARGS, nullptr},
    {"compare", study_compare, METH_VARARGS, nullptr},
    {"merge", study_merge, METH_VARARGS, nullptr},
    {"bring_in", study_bring_in, METH_VARARGS, nullptr},
    {"history", study_history, METH_NOARGS, nullptr},
    {"version", study_version, METH_VARARGS, nullptr},
    {"export", study_export, METH_VARARGS, nullptr},
    {"clear_history", study_clear_history, METH_NOARGS, nullptr},
    {"issue", study_issue, METH_VARARGS, nullptr},
    {"issued", study_issued, METH_NOARGS, nullptr},
    {"check_issued", study_check_issued, METH_VARARGS, nullptr},
    {"place_missing", study_place_missing, METH_NOARGS, nullptr},
    {"to_text", study_to_text, METH_NOARGS, nullptr},
    {"save", study_save, METH_VARARGS, nullptr},
    {"warnings", study_warnings, METH_NOARGS, nullptr},
    {"system", study_system, METH_NOARGS, nullptr},
    {"set_system", study_set_system, METH_VARARGS, nullptr},
    {"ids", study_ids, METH_VARARGS, nullptr},
    {"has", study_has, METH_VARARGS, nullptr},
    {"get", study_get, METH_VARARGS, nullptr},
    {"column", study_column, METH_VARARGS, nullptr},
    {"set", study_set, METH_VARARGS, nullptr},
    {"add", study_add, METH_VARARGS, nullptr},
    {"remove", study_remove, METH_VARARGS, nullptr},
    {"check", study_check, METH_VARARGS, nullptr},
    {"power_flow", study_power_flow, METH_VARARGS, nullptr},
    {"faults", study_faults, METH_VARARGS, nullptr},
    {"pairs", study_pairs, METH_NOARGS, nullptr},
    {"set_pair", study_set_pair, METH_VARARGS, nullptr},
    {"remove_pair", study_remove_pair, METH_VARARGS, nullptr},
    {"matrix", study_matrix, METH_VARARGS, nullptr},
    {"evaluate_pairs", study_evaluate_pairs, METH_VARARGS, nullptr},
    {"find_worst", study_find_worst, METH_VARARGS, nullptr},
    {"rule_out", study_rule_out, METH_VARARGS, nullptr},
    {"evaluate_coverage", study_evaluate_coverage, METH_VARARGS, nullptr},
    {"find_coverage", study_find_coverage, METH_VARARGS, nullptr},
    {"rule_out_coverage", study_rule_out_coverage, METH_VARARGS, nullptr},
    {"choose_worst", study_choose_worst, METH_VARARGS, nullptr},
    {"release_worst", study_release_worst, METH_VARARGS, nullptr},
    {"terminal_pairs", study_terminal_pairs, METH_VARARGS, nullptr},
    {"coordination", study_coordination, METH_VARARGS, nullptr},
    {"results", study_results, METH_VARARGS, nullptr},
    {"add_outages", study_add_outages, METH_VARARGS, nullptr},
    {"duplicate", study_duplicate, METH_VARARGS, nullptr},
    {"blank_element", study_blank_element, METH_VARARGS, nullptr},
    {"add_device", study_add_device, METH_VARARGS, nullptr},
    {"rename_device", study_rename_device, METH_VARARGS, nullptr},
    {"remove_device", study_remove_device, METH_VARARGS, nullptr},
    {"move_element", study_move_element, METH_VARARGS, nullptr},
    {"rename_element", study_rename_element, METH_VARARGS, nullptr},
    {"remove_element", study_remove_element, METH_VARARGS, nullptr},
    {"curve_time", study_curve_time, METH_VARARGS, nullptr},
    {"curve_dial", study_curve_dial, METH_VARARGS, nullptr},
    {"ends", study_ends, METH_VARARGS, nullptr},
    {"damage", study_damage, METH_VARARGS, nullptr},
    {"damage_time", study_damage_time, METH_VARARGS, nullptr},
    {"curve_points", study_curve_points, METH_VARARGS, nullptr},
    {"zone_outline", study_zone_outline, METH_VARARGS, nullptr},
    {"load_limits", study_load_limits, METH_VARARGS, nullptr},
    {"trajectory", study_trajectory, METH_VARARGS, nullptr},
    {"trip_times", study_trip_times, METH_VARARGS, nullptr},
    {"convert_zone", study_convert_zone, METH_VARARGS, nullptr},
    {nullptr, nullptr, 0, nullptr},
};

PyType_Slot study_slots[] = {
    {Py_tp_new, reinterpret_cast<void*>(study_new)},
    {Py_tp_dealloc, reinterpret_cast<void*>(study_free)},
    {Py_tp_methods, study_methods},
    {0, nullptr},
};
PyType_Spec study_spec = {"vail._core.Study", sizeof(StudyObject), 0, Py_TPFLAGS_DEFAULT, study_slots};

PyMethodDef module_methods[] = {
    {"schema", module_schema, METH_NOARGS, nullptr},
    {nullptr, nullptr, 0, nullptr},
};
PyModuleDef module_def = {PyModuleDef_HEAD_INIT, "vail._core", nullptr, -1, module_methods, nullptr, nullptr, nullptr, nullptr};

} // namespace

PyMODINIT_FUNC PyInit__core() {
    Owned module(PyModule_Create(&module_def));
    if (!module) return nullptr;
    g_error = PyErr_NewExceptionWithDoc("vail.StudyError", "Something in the study or the request needs fixing first.", PyExc_ValueError, nullptr);
    Owned type(PyType_FromSpec(&study_spec));
    if (!g_error || !type) return nullptr;
    Py_INCREF(g_error); // one reference for this file, one for the module
    if (PyModule_AddObject(module.get(), "StudyError", g_error) < 0) return nullptr;
    if (PyModule_AddObject(module.get(), "Study", type.release()) < 0) return nullptr;
    return module.release();
}
