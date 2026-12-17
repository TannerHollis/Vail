#include "document.hpp"

#include <vail/edit/diagram.hpp>
#include <vail/edit/records.hpp>
#include <vail/io/model_io.hpp>

#include <QFileInfo>
#include <QUndoCommand>

#include <stdexcept>
#include <utility>

namespace vail::app {

/// Holds the study before and after a change. Neighboring commands share the copy between them.
class StudyCommand : public QUndoCommand {
public:
    StudyCommand(Document& doc, const QString& text, std::shared_ptr<const Study> after, project::Pending pending, Document::Change change)
        : QUndoCommand(text), doc_(doc), before_(doc.study_), after_(std::move(after)), pending_before_(doc.pending_), pending_after_(std::move(pending)),
          change_(change) {}

    void undo() override { show(before_, pending_before_); }
    void redo() override { show(after_, pending_after_); }

private:
    Document& doc_;
    std::shared_ptr<const Study> before_;
    std::shared_ptr<const Study> after_;
    project::Pending pending_before_;
    project::Pending pending_after_;
    Document::Change change_;

    void show(const std::shared_ptr<const Study>& study, const project::Pending& pending) {
        doc_.pending_ = pending;
        doc_.show(study, change_);
    }
};

Document::Document(QObject* parent)
    : QObject(parent), study_(std::make_shared<Study>()), work_([this] { return WorkCopy::Work{modified() ? study_ : nullptr, path_, file_, text_, pending_}; }) {
    undo_.setUndoLimit(200);
    connect(&watch_, &FileWatch::file_changed, this, [this](const project::FileState& now) {
        // If it is the same version, then someone only named one. Saving takes care of that, and looks closer.
        if (!now.stamp.id.empty() && now.stamp.id == file_.stamp.id) return;
        newer_ = now;
        emit newer_changed();
    });
    connect(&watch_, &FileWatch::copies_found, this, [this](const std::vector<project::OtherCopy>& found) {
        found_ = found;
        check_copies();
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

void Document::set_text(std::shared_ptr<const std::string> text) {
    text_ = std::move(text);
    history_.reset();
}

const project::History& Document::history() const {
    if (!history_) history_ = text_ ? project::History(*text_) : project::History();
    return *history_;
}

project::History Document::history_to_come() const {
    project::History all = history();
    if (pending_.brought.empty()) return all;
    project::Version next;
    next.stamp = project::new_stamp();
    next.brought = pending_.brought;
    all.add(std::move(next), io::JsonModelIO::to_json_string(*study_));
    return all;
}

void Document::check_copies() {
    auto known = history().known();
    for (const auto& b : pending_.brought) {
        known.insert(b.id);
        known.insert(b.with.begin(), b.with.end());
    }
    std::vector<project::OtherCopy> news;
    for (const auto& c : found_) if (!known.contains(c.stamp.id)) news.push_back(c);
    if (news.empty() && copies_.empty()) return;
    copies_ = std::move(news);
    emit copies_changed();
}

void Document::show(std::shared_ptr<const Study> study, Change change) {
    study_ = std::move(study);
    ++revision_;
    work_.changed();
    if (!found_.empty()) check_copies();
    emit changed(change);
}

void Document::commit(const QString& description, Study edited, Change change) { commit(description, std::move(edited), pending_, change); }

void Document::commit(const QString& description, Study edited, project::Pending pending, Change change) {
    edit::settle_identities(edited, study_.get());
    undo_.push(new StudyCommand(*this, description, std::make_shared<const Study>(std::move(edited)), std::move(pending), change));
}

void Document::reset(Study study, const QString& path) {
    diagram::place_missing(study.network);
    edit::derive_identities(study);
    undo_.clear();
    work_.clear();
    follow(path, {}, false);
    ++opened_;
    base_ = path.isEmpty() ? nullptr : std::make_shared<const Study>(study);
    set_text(nullptr);
    pending_ = {};
    found_.clear();
    check_copies();
    show(std::make_shared<const Study>(std::move(study)), Change::Network);
    emit path_changed();
}

void Document::bring_in(Study result, std::shared_ptr<const Study> theirs, project::ModelText file) {
    edit::settle_identities(result);
    undo_.clear();
    undo_.resetClean(); // nobody has saved this yet
    follow(path_, file.state, false);
    base_ = std::move(theirs);
    set_text(std::make_shared<const std::string>(std::move(file.text)));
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
    auto model = cache().open(path.toStdString(), &from_copy);
    reset(io::JsonModelIO::from_json_string(model.text), path);
    set_text(std::make_shared<const std::string>(std::move(model.text)));
    follow(path, model.state, from_copy);
    watch_.look(); // also for copies beside it
    emit path_changed();
}

void Document::recover(const WorkCopy::Left& left) {
    const auto work = WorkCopy::read(left);
    reset(*work.study, work.path);
    follow(work.path, work.file, false);
    base_.reset();
    if (work.text) {
        try {
            Study base = io::JsonModelIO::from_json_string(*work.text);
            diagram::place_missing(base.network);
            base_ = std::make_shared<const Study>(std::move(base));
            set_text(work.text);
        } catch (const std::exception&) {
            // Then there is no review, and saving goes on from what the file has.
        }
    }
    pending_ = work.pending;
    watch_.look();
    undo_.resetClean();
    work_.write_now();
    if (work_.wait_written()) WorkCopy::remove(left); // never without another copy
    emit path_changed();
}

void Document::save(const QString& path) {
    const bool own = file_.known() && !path_.isEmpty() && QFileInfo(path) == QFileInfo(path_);
    project::ModelText saved;
    try {
        // Without the text, such as after a crash, the file itself has it. It is refused below if it isn't the same any more.
        std::optional<project::ModelText> before;
        if (text_) before = project::ModelText{*text_, file_};
        else if (own && QFileInfo::exists(path)) before = project::ModelText{project::read_model(path.toStdString()).text, file_};
        saved = project::save_version(path.toStdString(), *study_, before ? &*before : nullptr, base_.get(), own, pending_);
    } catch (const project::FileChanged& e) {
        newer_ = e.now();
        emit newer_changed();
        throw;
    }
    cache().keep(path.toStdString(), saved);
    follow(path, saved.state, false);
    base_ = study_;
    set_text(std::make_shared<const std::string>(std::move(saved.text)));
    pending_ = {};
    if (!own) found_.clear();
    check_copies();
    undo_.setClean();
    work_.clear(); // also if it was clean, as after a crash
    emit path_changed();
}

} // namespace vail::app
