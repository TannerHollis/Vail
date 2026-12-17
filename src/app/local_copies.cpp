#include "local_copies.hpp"

#include <vail/io/model_io.hpp>

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QStandardPaths>
#include <QUuid>

#include <algorithm>
#include <mutex>
#include <utility>

namespace vail::app {

namespace {

constexpr int kKeepAfter = 5000;   // ms. While someone works without a pause, it is still written this often
constexpr int kLookEvery = 30000;
constexpr int kCopiesEvery = 10;   // looks. A folder on a server can be large

void write(const QString& path, const QByteArray& bytes) {
    QSaveFile file(path);
    if (file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size()) file.commit();
}

QJsonObject to_json(const project::Pending& p) {
    QJsonArray brought;
    for (const auto& b : p.brought) {
        QJsonArray with;
        for (const auto& id : b.with) with.append(QString::fromStdString(id));
        brought.append(QJsonObject{{"file", QString::fromStdString(b.file)}, {"id", QString::fromStdString(b.id)}, {"with", with}});
    }
    QJsonObject names;
    for (const auto& [id, name] : p.names) names[QString::fromStdString(id)] = QString::fromStdString(name);
    return {{"clear", p.clear}, {"brought", brought}, {"names", names}};
}
project::Pending pending_from(const QJsonObject& o) {
    project::Pending p;
    p.clear = o["clear"].toBool();
    for (const auto& item : o["brought"].toArray()) {
        const QJsonObject b = item.toObject();
        project::Brought one{b["file"].toString().toStdString(), b["id"].toString().toStdString(), {}};
        for (const auto& id : b["with"].toArray()) one.with.push_back(id.toString().toStdString());
        p.brought.push_back(std::move(one));
    }
    const auto names = o["names"].toObject();
    for (auto it = names.begin(); it != names.end(); ++it) p.names[it.key().toStdString()] = it.value().toString().toStdString();
    return p;
}

QByteArray read_all(const QString& path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

} // namespace

QString local_folder(const QString& name) { return QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation) + "/" + name; }

// --- Unsaved work ----------------------------------------------------------------------------------------------------------

WorkCopy::WorkCopy(std::function<Work()> work, QObject* parent) : QObject(parent), work_(std::move(work)) {
    wait_.setSingleShot(true);
    wait_.setInterval(kKeepAfter);
    connect(&wait_, &QTimer::timeout, this, &WorkCopy::write_now);
}

WorkCopy::~WorkCopy() { clear(); }

void WorkCopy::join() {
    if (thread_.joinable()) thread_.join();
}

void WorkCopy::changed() {
    if (!wait_.isActive()) wait_.start();
}

void WorkCopy::write_now() {
    wait_.stop();
    const Work work = work_();
    if (!work.study) return;
    join(); // it only writes to this computer
    if (folder_.isEmpty()) {
        folder_ = local_folder("unsaved") + "/" + QUuid::createUuid().toString(QUuid::Id128);
        if (!QDir().mkpath(folder_)) {
            folder_.clear();
            return;
        }
        lock_ = std::make_unique<QLockFile>(folder_ + "/open");
        lock_->setStaleLockTime(0); // only the end of this program makes it stale, not its age
        lock_->tryLock();
    }
    const bool new_text = std::exchange(text_, work.text) != work.text;
    thread_ = std::thread([folder = folder_, work, new_text] {
        try {
            const std::string text = io::JsonModelIO::to_json_string(*work.study);
            const auto& f = work.file;
            const QJsonObject about{{"path", work.path},
                                    {"id", QString::fromStdString(f.stamp.id)},
                                    {"by", QString::fromStdString(f.stamp.by)},
                                    {"at", QString::fromStdString(f.stamp.at)},
                                    {"file", QString::fromStdString(f.stamp.file)},
                                    {"exported", QString::fromStdString(f.stamp.exported)},
                                    {"size", QString::number(f.size)},
                                    {"modified", QString::number(f.modified)},
                                    {"sha256", QString::fromStdString(f.sha256)},
                                    {"pending", to_json(work.pending)}};
            if (new_text && work.text) write(folder + "/base.json", QByteArray::fromStdString(*work.text));
            else if (new_text) QFile::remove(folder + "/base.json");
            write(folder + "/about.json", QJsonDocument(about).toJson());
            write(folder + "/study.json", QByteArray::fromStdString(text)); // last, because it is what counts
        } catch (const std::exception&) {
            // The work is still in the window.
        }
    });
}

bool WorkCopy::wait_written() {
    join();
    return !folder_.isEmpty() && QFile::exists(folder_ + "/study.json");
}

void WorkCopy::clear() {
    wait_.stop();
    join();
    lock_.reset();
    if (!folder_.isEmpty()) QDir(folder_).removeRecursively();
    folder_.clear();
    text_.reset();
}

std::vector<WorkCopy::Left> WorkCopy::left_behind() {
    std::vector<Left> all;
    for (const QFileInfo& entry : QDir(local_folder("unsaved")).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        const QString folder = entry.absoluteFilePath();
        QLockFile lock(folder + "/open");
        lock.setStaleLockTime(0);
        if (!lock.tryLock(0)) continue; // another window is at work there
        lock.unlock();
        const QFileInfo study(folder + "/study.json");
        if (!study.exists()) {
            if (entry.lastModified().secsTo(QDateTime::currentDateTime()) > 3600) QDir(folder).removeRecursively();
            continue;
        }
        const auto about = QJsonDocument::fromJson(read_all(folder + "/about.json")).object();
        all.push_back({folder, about["path"].toString(), study.lastModified()});
    }
    std::sort(all.begin(), all.end(), [](const Left& a, const Left& b) { return a.when > b.when; });
    return all;
}

WorkCopy::Work WorkCopy::read(const Left& left) {
    const auto about = QJsonDocument::fromJson(read_all(left.folder + "/about.json")).object();
    const auto text = [&about](const char* key) { return about[key].toString().toStdString(); };
    Work work;
    work.path = left.path;
    work.file = {{text("id"), text("by"), text("at"), text("file"), text("exported")}, about["size"].toString().toULongLong(), about["modified"].toString().toLongLong(), text("sha256")};
    work.study = std::make_shared<const edit::Study>(io::JsonModelIO::from_json_string(read_all(left.folder + "/study.json").toStdString()));
    work.pending = pending_from(about["pending"].toObject());
    if (const auto base = read_all(left.folder + "/base.json"); !base.isEmpty()) work.text = std::make_shared<const std::string>(base.toStdString());
    return work;
}

void WorkCopy::remove(const Left& left) { QDir(left.folder).removeRecursively(); }

// --- Changes by others -----------------------------------------------------------------------------------------------------

struct FileWatch::Shared {
    std::mutex guard;
    FileWatch* watch; // null once it is gone
};

FileWatch::FileWatch(QObject* parent) : QObject(parent), shared_(std::make_shared<Shared>()) {
    shared_->watch = this;
    timer_.setInterval(kLookEvery);
    connect(&timer_, &QTimer::timeout, this, &FileWatch::look);
}

FileWatch::~FileWatch() {
    const std::lock_guard hold(shared_->guard);
    shared_->watch = nullptr;
}

void FileWatch::watch(const QString& path, const project::FileState& state, bool thorough) {
    ++turn_;
    path_ = path;
    state_ = state;
    thorough_ = thorough;
    told_.clear();
    looking_ = false; // one that is under way says nothing about this file
    looks_ = 0;
    if (path.isEmpty() || !state.known()) {
        timer_.stop();
        return;
    }
    timer_.start();
    if (thorough) look();
}

void FileWatch::look() {
    if (looking_ || !timer_.isActive()) return;
    looking_ = true;
    // A server that doesn't answer can take minutes, so nobody waits for this thread.
    std::thread([shared = shared_, path = path_.toStdString(), state = state_, thorough = std::exchange(thorough_, false), turn = turn_, copies = looks_++ % kCopiesEvery == 0] {
        std::optional<project::FileState> now;
        try {
            now = project::changed_since(path, state, thorough);
        } catch (const std::exception&) {
            // It can't be reached just now. Saving will say so.
        }
        const auto found = copies ? project::other_copies(path) : std::vector<project::OtherCopy>();
        const std::lock_guard hold(shared->guard);
        if (!shared->watch) return;
        QMetaObject::invokeMethod(shared->watch, [watch = shared->watch, now, turn, found] {
            if (turn != watch->turn_) return;
            watch->looking_ = false;
            if (!found.empty()) emit watch->copies_found(found);
            if (turn != watch->turn_) return;
            if (!now || watch->told_ == QString::fromStdString(now->sha256)) return;
            watch->told_ = QString::fromStdString(now->sha256);
            emit watch->file_changed(*now);
        }, Qt::QueuedConnection);
    }).detach();
}

} // namespace vail::app
