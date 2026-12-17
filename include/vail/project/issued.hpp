#pragma once

#include <vail/project/history.hpp>
#include <vail/study/results.hpp>

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

/// Issued studies: one version of a model to send out, together with its results. See docs/PROJECTS.md.
namespace vail::project {

/// The version of this program, such as "0.1.0".
[[nodiscard]] std::string program_version();

/// What a file holds besides the study if it was issued.
struct Issued {
    std::string by;
    std::string at;   // in UTC
    std::string vail; // the version of Vail that solved it
    study::StudyResults results;
    bool intact{true}; // false if someone changed the study or the results in the file afterwards
};
/// Nothing for any other file. Throws std::runtime_error if the results can't be read.
[[nodiscard]] std::optional<Issued> issued_of(const std::string& file_text);

/// Reasons to wait before issuing, as sentences: pairs without worst cases, and results that nobody accepted.
[[nodiscard]] std::vector<std::string> issue_warnings(const Study& study, const study::StudyResults& results);

/// Write one version with its results, and without any history. An issued study never takes the place of another one.
/// Throws std::runtime_error if there are no results, or if it can't be written.
void issue_version(const std::string& path, const Version& version, const std::string& study_text, const study::StudyResults& results);

/// Throws std::runtime_error if the file at this path is an issued study, which stays as it is.
void keep_issued(const std::string& path);

/// One result in words, and what became of it.
struct ResultLine {
    enum class About { PowerFlow, Pair, Coverage, Load };
    enum class State {
        Same,
        Changed,
        Worse, // it was good, and needs a look now
        Gone,  // it can't be solved any more, or isn't there
        New    // it wasn't in the issued study
    };
    About about{About::Pair};
    State state{State::Same};
    std::string subject; // the study, the pair, or the relay
    std::string item;    // the contingency, the check with its type of fault, or the element with its line
    std::string conditions; // what is out, and where the fault is. As issued, or as they are now for a new one
    std::string was;     // empty for a new one
    std::string now;     // empty if it wasn't solved again
    bool was_bad{false}; // it needs a look
    bool now_bad{false};
    std::vector<std::string> notes; // what changed, or why there is nothing to compare
    Ref place{Kind::Line, 0}; // equipment in the issued study. No number if there is none
};

/// The results as they were issued.
[[nodiscard]] std::vector<ResultLine> lines_of(const Study& issued, const study::StudyResults& results);

struct IssuedCheck {
    std::vector<ResultLine> lines;
    bool searched{false};     // worst cases were searched for again, and not only solved
    bool search_again{false}; // otherwise: another outage may be the worst one now
    [[nodiscard]] std::size_t count(ResultLine::State state) const;
    [[nodiscard]] bool same() const { return count(ResultLine::State::Same) == lines.size(); }
};
/// Solve the cases of an issued study in a model, which can be the study itself. Its equipment and relay settings count, and the cases
/// and search settings of the issued study. Equipment is recognized by its identity. With `search`, look for the worst cases again.
/// Nothing if progress->stop was set.
[[nodiscard]] std::optional<IssuedCheck> check_issued(const Study& issued, const study::StudyResults& results, const Study& model, bool search = false,
                                                      study::Progress* progress = nullptr);

} // namespace vail::project
