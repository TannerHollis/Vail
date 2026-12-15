#pragma once

#include <vale/core/network.hpp>
#include <vale/protection/stepped_event.hpp>
#include <vale/shortcircuit/short_circuit_solver.hpp>
#include <vale/study/cases.hpp>

#include <string>
#include <vector>

namespace vale::io {

struct SystemStudyBundle {
    NetworkModel network;
    std::vector<protection::RelayGroup> relay_groups;
    std::vector<std::string> warnings; // anything the reader could not recover; not saved
    study::Cases cases;
};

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

    static bool save_file(
        const std::string& filepath,
        const NetworkModel& net,
        const std::vector<protection::RelayGroup>& relays = {},
        const study::Cases& cases = {});

    /// Cases on their own, written as in a study file. Does not check that the equipment they name exists.
    [[nodiscard]] static study::Cases cases_from_json_string(const std::string& json_text);

    [[nodiscard]] static SystemStudyBundle load_file(const std::string& filepath);
};

/// ASPEN OneLiner .DXT text format exporter & importer.
class AspenDxtIO {
public:
    [[nodiscard]] static std::string to_dxt_string(
        const NetworkModel& net,
        const std::vector<protection::RelayGroup>& relays = {});

    [[nodiscard]] static SystemStudyBundle from_dxt_string(const std::string& dxt_text);
};

/// PSS/E .RAW (Power Flow) + .SEQ (Sequence Short-Circuit Data) parser & exporter.
class PsseRawSeqIO {
public:
    [[nodiscard]] static std::string to_raw_string(const NetworkModel& net);
    [[nodiscard]] static std::string to_seq_string(const NetworkModel& net);
    [[nodiscard]] static NetworkModel from_raw_and_seq_strings(
        const std::string& raw_text,
        const std::string& seq_text = "");
};

/// IEEE C37.94 / C37.118 COMTRADE (1999 ASCII .cfg + .dat) Transient Fault Waveform Synthesizer.
class ComtradeWriter {
public:
    struct WaveformOptions {
        std::string station_name{"VALE_SUBSTATION"};
        std::string device_id{"DIGITAL_FAULT_RECORDER_1"};
        Real sample_rate_hz{4800.0}; // 80 samples per cycle at 60 Hz
        Real pre_fault_sec{0.050};   // 3 cycles pre-fault
        Real fault_duration_sec{0.150};
        Real post_clear_sec{0.050};
        Real fault_inception_angle_deg{0.0};
    };

    /// Synthesize transient point-on-wave 3-phase voltages (kV_LN) and currents (Amps, including decaying DC offset)
    /// for a monitored branch terminal during a fault, returning pair of {cfg_content, dat_content}.
    [[nodiscard]] static std::pair<std::string, std::string> generate_comtrade_strings(
        const NetworkModel& net,
        const shortcircuit::FaultResult& fault_res,
        int monitored_branch_id,
        const WaveformOptions& opts = WaveformOptions{});

    static bool write_comtrade_files(
        const std::string& base_filepath_no_ext,
        const NetworkModel& net,
        const shortcircuit::FaultResult& fault_res,
        int monitored_branch_id,
        const WaveformOptions& opts = WaveformOptions{});
};

} // namespace vale::io
