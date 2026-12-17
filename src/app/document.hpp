#pragma once

#include "local_copies.hpp"

#include <vail/edit/study_edit.hpp>
#include <vail/project/history.hpp>

#include <QObject>
#include <QString>
#include <QUndoStack>

#include <memory>
#include <optional>

namespace vail::app {

using edit::Kind;
using edit::Ref;
using edit::Study;

/// The open study. All changes go through commit(), which makes them undoable.
class Document : public QObject {
    Q_OBJECT

public:
    enum class Change {
        Network, // equipment or its data changed; earlier results no longer apply
        Drawing, // only positions changed
        Relays,  // only relays changed; results still apply, but not operating times
        Cases    // only saved cases changed
    };
    Q_ENUM(Change)

    explicit Document(QObject* parent = nullptr);

    [[nodiscard]] const Study& study() const { return *study_; }
    /// For those that need this version to outlast the next change.
    [[nodiscard]] std::shared_ptr<const Study> shared_study() const { return study_; }
    [[nodiscard]] const NetworkModel& network() const { return study_->network; }
    [[nodiscard]] QUndoStack& undo_stack() { return undo_; }
    [[nodiscard]] const QString& path() const { return path_; }
    /// Goes up with every change, undo and redo included.
    [[nodiscard]] int revision() const { return revision_; }
    /// Goes up when another study takes the place of this one.
    [[nodiscard]] int opened() const { return opened_; }
    [[nodiscard]] bool modified() const { return !undo_.isClean(); }

    /// Replace the current study with an edited copy of it, as one undo step.
    void commit(const QString& description, Study edited, Change change = Change::Network);
    /// The same, also with something else that the next save has to do.
    void commit(const QString& description, Study edited, project::Pending pending, Change change);

    /// Start over with another study. Anything not yet drawn is given a position.
    void reset(Study study, const QString& path = {});

    /// A study from a file, as open() would show it. Throws like the next two.
    [[nodiscard]] static Study read(const QString& path);
    /// Both throw std::runtime_error with a message for the user, leaving the current study untouched.
    void open(const QString& path);
    /// Throws project::FileChanged instead if someone else has saved the open file. Another file is replaced.
    void save(const QString& path);

    /// The open file as it was when it was opened or last saved here.
    [[nodiscard]] const project::FileState& file() const { return file_; }
    /// The version that someone else has saved since then, as far as this is known.
    [[nodiscard]] const std::optional<project::FileState>& newer() const { return newer_; }
    /// The study in that version of the file, where a review starts from. Nothing if it isn't known.
    [[nodiscard]] std::shared_ptr<const Study> base() const { return base_; }
    /// Go on with the changes of someone else in the study, who saved this version of the file. Undo can't go back behind that, because it
    /// would take their changes out again.
    void bring_in(Study result, std::shared_ptr<const Study> theirs, project::ModelText file);

    /// The versions in the open file, as it was opened or last saved here.
    [[nodiscard]] const project::History& history() const;
    /// The whole text of that file, or null.
    [[nodiscard]] const std::string* text() const { return text_.get(); }
    [[nodiscard]] const project::Pending& pending() const { return pending_; }
    /// With what the next save adds to them, to find out what another file has in common with this study.
    [[nodiscard]] project::History history_to_come() const;
    /// Copies of the file that a sync program made, with changes that this study doesn't have.
    [[nodiscard]] const std::vector<project::OtherCopy>& copies() const { return copies_; }
    /// Go on with work that a crash left behind. It counts as not saved.
    void recover(const WorkCopy::Left& left);
    [[nodiscard]] WorkCopy& work_copy() { return work_; }
    [[nodiscard]] FileWatch& watch() { return watch_; }

signals:
    void changed(vail::app::Document::Change change);
    void path_changed();
    /// newer() is another one.
    void newer_changed();
    void copies_changed();

private:
    friend class StudyCommand;
    void show(std::shared_ptr<const Study> study, Change change);
    void set_text(std::shared_ptr<const std::string> text);
    void check_copies();
    void follow(const QString& path, const project::FileState& file, bool thorough);

    std::shared_ptr<const Study> study_;
    std::shared_ptr<const Study> base_;
    std::shared_ptr<const std::string> text_; // of the file that base_ is from
    mutable std::optional<project::History> history_; // read when someone asks for it
    project::Pending pending_;
    std::vector<project::OtherCopy> found_; // all copies, and those with something new
    std::vector<project::OtherCopy> copies_;
    WorkCopy work_; // before the undo list, which still reports to it when it goes
    QUndoStack undo_;
    QString path_;
    int revision_{0};
    int opened_{0};
    project::FileState file_;
    std::optional<project::FileState> newer_;
    FileWatch watch_;
};

} // namespace vail::app
