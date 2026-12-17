#pragma once

#include <vail/core/network.hpp>
#include <vail/protection/stepped_event.hpp>
#include <vail/shortcircuit/short_circuit_solver.hpp>
#include <vail/io/json.hpp>
#include <vail/study/cases.hpp>

#include <chrono>
#include <string>
#include <utility>
#include <vector>

namespace vail::io {

struct SystemStudyBundle {
    NetworkModel network;
    std::vector<protection::RelayGroup> relay_groups;
    std::vector<std::string> warnings; // anything the reader could not recover; not saved
    study::Cases cases;
};

} // namespace vail::io

namespace vail::study {
struct StudyResults;
}

namespace vail::io {

/// Lossless, human-readable JSON study files (one piece of equipment per line).
/// Reading throws std::runtime_error on malformed files, duplicate IDs or references to missing equipment.
/// File paths are UTF-8.
class JsonModelIO {
public:
    [[nodiscard]] static std::string to_json_string(const SystemStudyBundle& study);
    /// Parts of a study.
    [[nodiscard]] static std::string to_json_string(
        const NetworkModel& net,
        const std::vector<protection::RelayGroup>& relays = {},
        const study::Cases& cases = {});

    [[nodiscard]] static SystemStudyBundle from_json_string(const std::string& json_text);
    /// The text of a file without the history or the issued results at its end, so that damage there can't keep the study from opening.
    [[nodiscard]] static std::string study_text(const std::string& file_text);

    static bool save_file(
        const std::string& filepath,
        const NetworkModel& net,
        const std::vector<protection::RelayGroup>& relays = {},
        const study::Cases& cases = {});

    /// Cases on their own, written as in a study file. Does not check that the equipment they name exists.
    [[nodiscard]] static study::Cases cases_from_json_string(const std::string& json_text);

    /// Results as an issued study stores them. What changed since they were accepted is left out.
    [[nodiscard]] static json::Value results_to_json(const study::StudyResults& results);
    /// Throws std::runtime_error if they are not such results.
    [[nodiscard]] static study::StudyResults results_from_json(const json::Value& value);

    [[nodiscard]] static SystemStudyBundle load_file(const std::string& filepath);

    /// For telling whether a model is the same as before. It never changes with the version of the file, and leaves identities out.
    /// Studies store hashes of it, so it has to stay as it is: another text would make every search look out of date.
    [[nodiscard]] static std::string fingerprint_text(const NetworkModel& net, const std::vector<protection::RelayGroup>& relays = {});

private:
    static std::string to_text(const NetworkModel& net, const std::vector<protection::RelayGroup>& relays, const study::Cases& cases, int version);
};

/// The main equipment of a study as plain text, one piece in each line, for reading and for small conversions. The layout is
/// Vail's own. It holds less than a study file does, so it does not replace one.
class EquipmentTextIO {
public:
    [[nodiscard]] static std::string to_text(const NetworkModel& net, const std::vector<protection::RelayGroup>& relays = {});

    /// Throws std::runtime_error with the number of the line when a value is not a number.
    [[nodiscard]] static SystemStudyBundle from_text(const std::string& text);
};

/// PSS/E power flow (RAW) and sequence (SEQ) data. Reads versions 29 to 35 and writes version 33.
class PsseRawSeqIO {
public:
    /// Inverters, grounding banks, buried tertiary deltas, the windings of three-winding transformers, relays, and cases have
    /// no place in these files. A line with one open breaker is written as out of service.
    [[nodiscard]] static std::string to_raw_string(const NetworkModel& net);
    [[nodiscard]] static std::string to_seq_string(const NetworkModel& net);

    /// Without sequence data, the zero sequence of the result is a guess. The warnings of the result say so, and name what
    /// else the model could not take over. Throws std::runtime_error on a file that it can't read.
    [[nodiscard]] static SystemStudyBundle from_raw_and_seq_strings(const std::string& raw_text, const std::string& seq_text = "");
};

/// What a recording holds. Outside the class, because GCC and Clang do not take it as a default argument there.
struct ComtradeOptions {
    std::string station_name{"VAIL"};
    std::string device_id{"CALCULATED"};
    Real sample_rate_hz{4800.0}; // 80 samples per cycle at 60 Hz
    Real pre_fault_sec{0.050};
    Real fault_duration_sec{0.150};
    Real post_clear_sec{0.050};
    Real fault_inception_angle_deg{0.0}; // of the voltage of phase A, from its rise through zero
    std::chrono::system_clock::time_point start{std::chrono::system_clock::now()}; // of the recording, in UTC
};

/// Makes a recording of a fault in the format of fault recorders: COMTRADE, IEEE C37.111-1999, as text.
class ComtradeWriter {
public:
    using WaveformOptions = ComtradeOptions;

    /// The voltages to ground (kV) and the currents into the branch (A) at one end of any line or transformer, with the
    /// decaying direct current after the fault starts. Returns the contents of the .cfg and the .dat file.
    /// The state before the fault comes from the same solver, so it holds load current with a power flow profile.
    /// Throws std::runtime_error when the fault has no solution or nothing is connected at that end.
    [[nodiscard]] static std::pair<std::string, std::string> generate_comtrade_strings(
        const NetworkModel& net,
        const shortcircuit::FaultSpec& fault,
        const shortcircuit::ShortCircuitOptions& solver_options,
        Ref branch,
        End end,
        const WaveformOptions& opts = WaveformOptions{});

    /// Write both files, with .cfg and .dat added to this UTF-8 path. False if that fails.
    static bool write_comtrade_files(
        const std::string& base_filepath_no_ext,
        const NetworkModel& net,
        const shortcircuit::FaultSpec& fault,
        const shortcircuit::ShortCircuitOptions& solver_options,
        Ref branch,
        End end,
        const WaveformOptions& opts = WaveformOptions{});
};

} // namespace vail::io
