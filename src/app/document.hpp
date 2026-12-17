#pragma once

#include <vail/edit/study_edit.hpp>

#include <QObject>
#include <QString>
#include <QUndoStack>

#include <memory>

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

    /// Start over with another study. Anything not yet drawn is given a position.
    void reset(Study study, const QString& path = {});

    /// A study from a file, as open() would show it. Throws like the next two.
    [[nodiscard]] static Study read(const QString& path);
    /// Both throw std::runtime_error with a message for the user, leaving the current study untouched.
    void open(const QString& path);
    void save(const QString& path);

signals:
    void changed(vail::app::Document::Change change);
    void path_changed();

private:
    friend class StudyCommand;
    void show(std::shared_ptr<const Study> study, Change change);

    std::shared_ptr<const Study> study_;
    QUndoStack undo_;
    QString path_;
    int revision_{0};
    int opened_{0};
};

} // namespace vail::app
