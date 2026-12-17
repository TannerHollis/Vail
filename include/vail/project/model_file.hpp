#pragma once

#include <cstdint>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

/// Model files that several people open and save. See docs/PROJECTS.md. Paths are UTF-8.
/// The files are compressed. One whose name ends in .json is plain text. Reading goes by the contents, so a renamed file opens too.
namespace vail::project {

/// Who saved a version of a model, and when. It is in the first lines of the file, so it can be read without the rest.
struct Stamp {
    std::string id; // random, so no two versions share one. Empty for files that were saved without
    std::string by;
    std::string at; // in UTC, such as 2026-12-17T08:32:10Z
    std::string file{};     // the name that it was saved under. A sync program can have renamed it since
    std::string exported{}; // when it was written to send it out. Empty for a model that people work on
    bool operator==(const Stamp&) const = default;
};

/// A file as it was when it was read or written.
struct FileState {
    Stamp stamp;
    std::uint64_t size{0}; // on the disk
    std::int64_t modified{0}; // as the file system counts. Only good for telling that it is the same
    std::string sha256;       // of the text in it. Empty if only the first lines were read

    [[nodiscard]] bool known() const { return !sha256.empty(); }
};

struct ModelText {
    std::string text;
    FileState state;
};

/// Someone else saved the file. Nothing was written.
class FileChanged : public std::runtime_error {
public:
    explicit FileChanged(FileState now);
    [[nodiscard]] const FileState& now() const { return now_; }

private:
    FileState now_;
};

[[nodiscard]] std::string sha256(std::string_view bytes);

/// A new version by the user of this computer, now.
[[nodiscard]] Stamp new_stamp();
/// The stamp in the text of a file, and the text without it.
[[nodiscard]] Stamp stamp_of(std::string_view file_text);
[[nodiscard]] std::string without_stamp(const std::string& file_text);
/// The last part of a path.
[[nodiscard]] std::string file_name(const std::string& path);

/// Throws std::runtime_error if the file can't be read.
[[nodiscard]] ModelText read_model(const std::string& path);
/// Reads the first lines only, which is quick also over a slow network. Throws like read_model().
[[nodiscard]] FileState glance(const std::string& path);
/// Whether a glance shows the same file. With anything in doubt, the answer is no, and the contents decide.
[[nodiscard]] bool looks_same(const FileState& before, const FileState& glance);
/// What the file is now if it is no longer as it was, and nothing otherwise, also if it is gone. `thorough` compares the contents even
/// if it looks the same. Throws like read_model().
[[nodiscard]] std::optional<FileState> changed_since(const std::string& path, const FileState& before, bool thorough = false);

/// A file beside this one that was saved under its name and is called something else now, as OneDrive does it if two people save at about
/// the same time.
struct OtherCopy {
    std::string path;
    Stamp stamp;
};
/// Never throws. Only looks at files whose name starts alike.
[[nodiscard]] std::vector<OtherCopy> other_copies(const std::string& path);

/// Write the text of a study with a new stamp. The finished file takes the place of the old one in one step, so a failure leaves that
/// as it was. With `expected`, throws FileChanged if the file is no longer that one. Others who save it at the same moment wait.
/// Throws std::runtime_error if it can't be written. `written` gets the text with its stamp, which is a new one unless it is given.
FileState save_model(const std::string& path, const std::string& study_text, const FileState* expected = nullptr, std::string* written = nullptr,
                     const Stamp* as = nullptr);

/// The name of the user on this computer.
[[nodiscard]] std::string user_name();

/// Copies of model files on this computer, so that a large model on a slow server opens quickly. Only ever a copy: if something is wrong
/// with it, the file itself is read.
class ModelCache {
public:
    explicit ModelCache(std::string folder) : folder_(std::move(folder)) {}

    /// Reads the first lines of the file, and the rest only if there is no copy of this version. Throws like read_model().
    [[nodiscard]] ModelText open(const std::string& path, bool* from_copy = nullptr) const;
    /// Remember what a file contains. Failures don't matter.
    void keep(const std::string& path, const ModelText& model) const;

    static constexpr std::size_t kMost = 30; // models; the one that was used longest ago goes first

private:
    [[nodiscard]] std::string place(const std::string& path) const;
    void tidy() const;

    std::string folder_;
};

} // namespace vail::project
