#pragma once

#include <vail/edit/study_edit.hpp>
#include <vail/project/history.hpp>

#include <QDateTime>
#include <QLockFile>
#include <QObject>
#include <QString>
#include <QTimer>

#include <functional>
#include <memory>
#include <optional>
#include <thread>
#include <vector>

namespace vail::app {

/// Where this program keeps copies of models on this computer.
[[nodiscard]] QString local_folder(const QString& name);

/// Unsaved work, so that it outlives a crash. Each open window has a folder of its own, which is gone once the work is saved.
class WorkCopy : public QObject {
    Q_OBJECT

public:
    /// What to write: the study if it has unsaved changes, the file that it belongs to, and how that file was when it was opened.
    struct Work {
        std::shared_ptr<const edit::Study> study;
        QString path;
        project::FileState file;
        std::shared_ptr<const std::string> text; // what was in it, with its history. Null if that isn't known
        project::Pending pending;
    };
    /// What a program that ended without saving left behind.
    struct Left {
        QString folder;
        QString path; // empty if it never had a file
        QDateTime when;
    };

    explicit WorkCopy(std::function<Work()> work, QObject* parent = nullptr);
    ~WorkCopy() override;

    /// There is something new to keep. It is written a few seconds later, in the background.
    void changed();
    /// Nothing is unsaved any more.
    void clear();
    void write_now();
    /// Wait until it is written. False if there is no copy.
    bool wait_written();
    void set_interval(int ms) { wait_.setInterval(ms); }

    /// The newest first.
    [[nodiscard]] static std::vector<Left> left_behind();
    /// Throws std::runtime_error if it can't be read. It stays where it is.
    [[nodiscard]] static Work read(const Left& left);
    static void remove(const Left& left);

private:
    void join();

    std::function<Work()> work_;
    QTimer wait_;
    std::thread thread_;
    QString folder_; // made with the first change
    std::shared_ptr<const std::string> text_; // the one that is written there
    std::unique_ptr<QLockFile> lock_; // shows other windows that this one is alive
};

/// Looks now and then whether someone else saved the open file. A server that doesn't answer never holds up the window.
class FileWatch : public QObject {
    Q_OBJECT

public:
    explicit FileWatch(QObject* parent = nullptr);
    ~FileWatch() override;

    /// Watch this file from now on, or none with an empty path. `thorough` also compares the contents once, for a file that was opened
    /// from its copy on this computer.
    void watch(const QString& path, const project::FileState& state, bool thorough);
    void look();
    void set_interval(int ms) { timer_.setInterval(ms); }

signals:
    /// Once for each version that someone else saves.
    void file_changed(const vail::project::FileState& now);
    /// Copies that a sync program left beside the file. Each time that there are any.
    void copies_found(const std::vector<vail::project::OtherCopy>& copies);

private:
    struct Shared;
    std::shared_ptr<Shared> shared_; // with the looks that are under way
    QTimer timer_;
    QString path_;
    project::FileState state_;
    QString told_; // the contents that were reported
    bool thorough_{false};
    bool looking_{false};
    int looks_{0};
    int turn_{0}; // goes up when another file is watched
};

} // namespace vail::app
