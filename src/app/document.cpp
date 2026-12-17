#include "document.hpp"

#include <vail/edit/diagram.hpp>

#include <QFile>
#include <QSaveFile>
#include <QUndoCommand>

#include <stdexcept>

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

Document::Document(QObject* parent) : QObject(parent), study_(std::make_shared<Study>()) {
    undo_.setUndoLimit(200);
}

void Document::show(std::shared_ptr<const Study> study, Change change) {
    study_ = std::move(study);
    ++revision_;
    emit changed(change);
}

void Document::commit(const QString& description, Study edited, Change change) {
    undo_.push(new StudyCommand(*this, description, std::make_shared<const Study>(std::move(edited)), change));
}

void Document::reset(Study study, const QString& path) {
    diagram::place_missing(study.network);
    undo_.clear();
    path_ = path;
    ++opened_;
    show(std::make_shared<const Study>(std::move(study)), Change::Network);
    emit path_changed();
}

void Document::open(const QString& path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) throw std::runtime_error(file.errorString().toStdString());
    reset(io::JsonModelIO::from_json_string(file.readAll().toStdString()), path);
}

void Document::save(const QString& path) {
    const std::string text = io::JsonModelIO::to_json_string(*study_);
    // QSaveFile swaps the finished file into place, so a failed save keeps the previous version.
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(text.data(), static_cast<qint64>(text.size())) < 0 || !file.commit()) {
        throw std::runtime_error(file.errorString().toStdString());
    }
    path_ = path;
    undo_.setClean();
    emit path_changed();
}

} // namespace vail::app
