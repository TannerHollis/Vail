#pragma once

#include <vail/project/compare.hpp>
#include <vail/project/model_file.hpp>

#include <cstddef>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

/// The earlier versions of a model, which are at the end of its file. See docs/PROJECTS.md.
namespace vail::project {

/// Changes from another file that went into a version.
struct Brought {
    std::string file;              // its name
    std::string id;                // the version of it
    std::vector<std::string> with; // what else that file had, and this one didn't
    bool operator==(const Brought&) const = default;
};

/// One line of the history.
struct Version {
    Stamp stamp;                  // for a clearing: who and when
    std::string what{};           // what changed, as Vail describes it
    std::string name{};           // that someone gave it
    std::vector<Brought> brought{};
    std::size_t cleared{0};       // the line says that this many versions were cleared. It is no version then
    std::string since{};          // when the first of those was saved

    [[nodiscard]] bool is_clearing() const { return cleared > 0; }

    // How it is stored
    std::string sha256{};         // of its text
    bool whole{false};            // and not as the differences from the next version
    std::string data{};           // empty for the version that the file shows
};

/// What the next save does besides adding the study.
struct Pending {
    bool clear{false};
    std::vector<Brought> brought;
    std::map<std::string, std::string> names; // new ones, by the version
    std::string name;                         // of the version that the save adds
    bool operator==(const Pending&) const = default;
};

class History {
public:
    History() = default;
    /// From the text of a file. Lines that can't be read are left out and counted.
    explicit History(const std::string& file_text);

    /// The newest first. That is the version that the file shows. Empty for a file without a stamp.
    [[nodiscard]] const std::vector<Version>& versions() const { return versions_; }
    /// Lines that couldn't be read.
    [[nodiscard]] std::size_t damaged() const { return damaged_; }
    /// The text of the study that the file shows, without stamp and history.
    [[nodiscard]] const std::string& text() const { return text_; }
    /// The text of any version, exactly as it was saved. Throws std::runtime_error if it can't be restored.
    [[nodiscard]] std::string text_of(std::size_t version) const;
    [[nodiscard]] std::optional<std::size_t> find(const std::string& id) const;
    /// All versions whose changes are in this file, also those from other files.
    [[nodiscard]] std::set<std::string> known() const;

    /// Put a new version on top.
    void add(Version version, std::string study_text);
    /// Leave only one line about all versions so far, and the lines about earlier clearings. Add a version afterwards.
    void clear(const Stamp& by);
    void rename(const std::string& id, const std::string& name);
    /// The whole file, still without its stamp.
    [[nodiscard]] std::string file_text() const;

private:
    std::string text_;
    std::vector<Version> versions_;
    std::size_t damaged_{0};
};

/// The last version that two files have in common.
struct Common {
    Stamp stamp;
    std::string text;
};
[[nodiscard]] std::optional<Common> common_version(const History& a, const History& b);
/// What to note when the changes of one file go into another.
[[nodiscard]] Brought brought_from(const History& other, const std::string& file, const History& into);

/// Such as "Line NORTH 1 added, 2 relay groups changed". Empty if nothing differs.
[[nodiscard]] std::string describe(const Comparison& changes);

/// Save a study as a new version. `before` is the file that it was opened from, or null for a new one. `shown` is
/// the study in it, if that is at hand. If it is its `own` file that is replaced, then throws FileChanged if someone else saved that. A study without changes adds no version.
/// Throws std::runtime_error if it can't be written, or if its own file is an exported one.
ModelText save_version(const std::string& path, const Study& study, const ModelText* before, const Study* shown, bool own, const Pending& pending = {});

/// Write one version to send out, without any history.
void export_version(const std::string& path, const Version& version, const std::string& study_text);

} // namespace vail::project
