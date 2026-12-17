#include "document.hpp"

#include <vail/edit/diagram.hpp>
#include <vail/edit/records.hpp>

#include <QFileInfo>
#include <QUndoCommand>

#include <stdexcept>
#include <utility>

namespace vail::app {

/// Holds the study before and after a change. Neighboring commands share the copy between them.
class StudyCommand : public QUndoCommand {
public:
    StudyCommand(Document& doc, const QString& text, std::shared_ptr<const Study> after, Document::Change change)
        : QUndoCommand(text), doc_(doc), before_(doc.study_), after_(std::move(after)), change_(change) {}

    void undo() override { doc_.show(before_, change_); }
    void redo() override { doc_.show(after_, change_); }

private:
    Document& doc_;
    std::shared_ptr<const Study> before_;
    std::shared_ptr<const Study> after_;
    Document::Change change_;
};

Document::Document(QObject* parent)
    : QObject(parent), study_(std::make_shared<Study>()), work_([this] { return WorkCopy::Work{modified() ? study_ : nullptr, path_, file_, base_}; }) {
    undo_.setUndoLimit(200);
    connect(&watch_, &FileWatch::file_changed, this, [this](const project::FileState& now) {
        newer_ = now;
        emit newer_changed();
    });
    connect(&undo_, &QUndoStack::cleanChanged, this, [this](bool clean) {
        if (clean) work_.clear();
    });
}

namespace {

project::ModelCache cache() { return project::ModelCache(local_folder("models").toStdString()); }

} // namespace

void Document::follow(const QString& path, const project::FileState& file, bool thorough) {
    path_ = path;
    file_ = file;
    watch_.watch(path, file, thorough);
    if (std::exchange(newer_, std::nullopt)) emit newer_changed();
}

void Document::show(std::shared_ptr<const Study> study, Change change) {
    study_ = std::move(study);
    ++revision_;
    work_.changed();
    emit changed(change);
}

void Document::commit(const QString& description, Study edited, Change change) {
    edit::settle_identities(edited, study_.get());
    undo_.push(new StudyCommand(*this, description, std::make_shared<const Study>(std::move(edited)), change));
}

void Document::reset(Study study, const QString& path) {
    diagram::place_missing(study.network);
    edit::derive_identities(study);
    undo_.clear();
    work_.clear();
    follow(path, {}, false);
    ++opened_;
    base_ = path.isEmpty() ? nullptr : std::make_shared<const Study>(study);
    show(std::make_shared<const Study>(std::move(study)), Change::Network);
    emit path_changed();
}

void Document::bring_in(Study result, std::shared_ptr<const Study> theirs, const project::FileState& file) {
    edit::settle_identities(result);
    undo_.clear();
    undo_.resetClean(); // nobody has saved this yet
    follow(path_, file, false);
    base_ = std::move(theirs);
    show(std::make_shared<const Study>(std::move(result)), Change::Network);
    emit path_changed();
}

Study Document::read(const QString& path) {
    Study study = io::JsonModelIO::from_json_string(project::read_model(path.toStdString()).text);
    diagram::place_missing(study.network);
    return study;
}

void Document::open(const QString& path) {
    bool from_copy = false;
    const auto model = cache().open(path.toStdString(), &from_copy);
    reset(io::JsonModelIO::from_json_string(model.text), path);
    follow(path, model.state, from_copy);
}

void Document::recover(const WorkCopy::Left& left) {
    const auto work = WorkCopy::read(left);
    reset(*work.study, work.path);
    follow(work.path, work.file, false);
    base_ = work.base;
    watch_.look();
    undo_.resetClean();
    work_.write_now();
    if (work_.wait_written()) WorkCopy::remove(left); // never without another copy
    emit path_changed();
}

void Document::save(const QString& path) {
    const std::string text = io::JsonModelIO::to_json_string(*study_);
    const bool own = file_.known() && !path_.isEmpty() && QFileInfo(path) == QFileInfo(path_);
    project::ModelText saved;
    try {
        saved.state = project::save_model(path.toStdString(), text, own ? &file_ : nullptr, &saved.text);
    } catch (const project::FileChanged& e) {
        newer_ = e.now();
        emit newer_changed();
        throw;
    }
    cache().keep(path.toStdString(), saved);
    follow(path, saved.state, false);
    base_ = study_;
    undo_.setClean();
    work_.clear(); // also if it was clean, as after a crash
    emit path_changed();
}

} // namespace vail::app
