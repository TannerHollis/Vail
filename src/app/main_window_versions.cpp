#include "main_window.hpp"

#include <vail/edit/diagram.hpp>

#include <QDateTime>
#include <QDir>
#include <QDockWidget>
#include <QFileDialog>
#include <QFileInfo>
#include <QInputDialog>
#include <QMessageBox>
#include <QPushButton>
#include <QStatusBar>
#include <QToolButton>

#include <algorithm>
#include <set>

// What others saved, the review of their changes, and the versions in the file.

namespace vail::app {

namespace {

/// Such as "Ana saved this file at 10:32".
QString who_saved(const project::Stamp& stamp) {
    const QString by = QString::fromStdString(stamp.by);
    const QDateTime at = QDateTime::fromString(QString::fromStdString(stamp.at), Qt::ISODate).toLocalTime();
    if (by.isEmpty() || !at.isValid()) return MainWindow::tr("Someone else changed this file");
    const bool today = at.date() == QDate::currentDate();
    return MainWindow::tr("%1 saved this file %2").arg(by, today ? MainWindow::tr("at %1").arg(QLocale().toString(at.time(), QLocale::ShortFormat))
                                                                 : MainWindow::tr("on %1").arg(QLocale().toString(at, QLocale::ShortFormat)));
}

} // namespace

bool MainWindow::ask_about_newer() {
    if (!doc_.newer()) return false;
    if (theirs_) { // already decided to review
        start_review();
        return false;
    }
    const bool mine = doc_.modified();
    const bool can_review = mine && doc_.base();
    QMessageBox box(QMessageBox::Information, tr("Newer Version"), tr("%1, after you opened it.").arg(who_saved(doc_.newer()->stamp)), QMessageBox::Cancel, this);
    box.setInformativeText(!mine        ? tr("You have no unsaved changes, so you can go on with the newer version.")
                           : can_review ? tr("Review the changes to keep both versions in one file, or save yours as another file.")
                                        : tr("You have unsaved changes. Save them as another file, so that neither version is lost."));
    auto* review = can_review ? box.addButton(tr("Review Changes"), QMessageBox::AcceptRole) : nullptr;
    auto* newest = mine ? nullptr : box.addButton(tr("Open Newer Version"), QMessageBox::AcceptRole);
    auto* other = mine ? box.addButton(tr("Save As..."), can_review ? QMessageBox::ActionRole : QMessageBox::AcceptRole) : nullptr;
    auto* differences = can_review ? nullptr : box.addButton(tr("Show Differences"), QMessageBox::ActionRole);
    box.setDefaultButton(review ? review : newest ? newest : other);
    box.exec();
    const auto* clicked = box.clickedButton();
    if (!clicked) return false;
    if (clicked == review) start_review();
    else if (clicked == newest) open_file(doc_.path());
    else if (clicked == differences) compare_with(doc_.path());
    else if (clicked == other) return save_as();
    return false;
}

bool MainWindow::start_review() {
    try {
        const auto file = project::read_model(doc_.path().toStdString());
        Study study = io::JsonModelIO::from_json_string(file.text);
        diagram::place_missing(study.network);
        theirs_ = std::make_shared<const Study>(std::move(study));
        theirs_file_ = file;
        review_base_ = doc_.base();
        if (bringing_) choices_.clear(); // they were about another file
        bringing_.reset();
    } catch (const std::exception& e) {
        QMessageBox::warning(this, tr("Review Changes"), tr("%1 could not be opened.\n\n%2").arg(QFileInfo(doc_.path()).fileName(), QString::fromUtf8(e.what())));
        return false;
    }
    return open_review();
}

bool MainWindow::open_review() {
    stop_comparing();
    review_open_ = doc_.opened();
    review_path_ = doc_.path();
    update_review();
    if (!theirs_) return false;
    const bool first = review_dock_->isHidden();
    review_dock_->show();
    review_dock_->raise();
    if (first && !review_dock_->isFloating()) resizeDocks({review_dock_}, {std::max(review_dock_->height(), height() * 40 / 100)}, Qt::Vertical);
    return true;
}

void MainWindow::update_review() {
    review_wait_.stop();
    if (!theirs_) return;
    try {
        auto merge = std::make_unique<const project::Merge>(*review_base_, doc_.study(), *theirs_, bringing_ ? project::Side::Mine : project::Side::Theirs);
        merged_ = merge->resolve(choices_);
        std::swap(merge_, merge); // the panel still looks at the old one until the next line
        show_review();
    } catch (const std::exception& e) {
        stop_review();
        QMessageBox::warning(this, tr("Review Changes"), tr("The two versions could not be brought together. Nothing was changed.\n\n%1").arg(QString::fromUtf8(e.what())));
    }
}

void MainWindow::show_review() {
    const auto& stamp = theirs_file_.state.stamp;
    if (bringing_) {
        const QString file = QString::fromStdString(bringing_->file);
        review_->show_review(stamp.at.empty() ? file : tr("%1, saved %2").arg(file, time_text(stamp.at)), file, true, *merge_, merged_);
    } else {
        const bool self = stamp.by == project::user_name(); // on another computer, or in another window
        review_->show_review(who_saved(stamp), self ? QString() : QString::fromStdString(stamp.by), false, *merge_, merged_);
    }
    scene_->set_differences(differences_to_come(doc_.study(), std::make_shared<const Study>(merged_.study)));
}

void MainWindow::stop_review() {
    if (!theirs_) return;
    theirs_.reset();
    review_base_.reset();
    bringing_.reset();
    theirs_file_ = {};
    review_wait_.stop();
    review_->clear();
    merge_.reset();
    merged_ = {};
    choices_.clear();
    scene_->set_differences({});
    review_dock_->hide();
}

void MainWindow::finish_review() {
    if (review_wait_.isActive()) update_review(); // an edit of a moment ago
    if (!merge_ || merged_.open) return;
    // Each version can be fine, and both together not, such as two swing buses.
    const auto texts = [](const Study& s) {
        std::set<std::string> all;
        for (const auto& i : edit::check(s.network)) all.insert(i.text);
        return all;
    };
    const auto mine = texts(doc_.study()), theirs = texts(*theirs_);
    QStringList found;
    for (const auto& t : texts(merged_.study)) if (!mine.contains(t) && !theirs.contains(t)) found << QString::fromStdString(t);
    if (!found.isEmpty()) {
        QMessageBox box(QMessageBox::Warning, bringing_ ? tr("Bring In Changes") : tr("Save Both"), tr("Both versions together have a problem that neither of them has."), QMessageBox::Cancel, this);
        const int more = static_cast<int>(found.size()) - 5;
        box.setInformativeText(QStringList(found.mid(0, 5)).join("\n") + (more > 0 ? tr("\nand %1 more").arg(more) : QString()));
        auto* anyway = box.addButton(bringing_ ? tr("Bring In Anyway") : tr("Save Anyway"), QMessageBox::AcceptRole);
        box.setDefaultButton(QMessageBox::Cancel);
        box.exec();
        if (box.clickedButton() != anyway) return;
    }
    if (bringing_) {
        Study result = merged_.study;
        auto pending = doc_.pending();
        pending.brought.push_back(*bringing_);
        const QString file = QString::fromStdString(bringing_->file);
        stop_review();
        doc_.commit(tr("Bring In Changes from %1").arg(file), std::move(result), std::move(pending), Document::Change::Network);
        statusBar()->showMessage(tr("The changes from %1 are in this study. Save to keep them.").arg(file), 8000);
        return;
    }
    // The file can have changed again. Then this version stays as it is here, and the next review starts from it.
    try {
        if (project::changed_since(doc_.path().toStdString(), theirs_file_.state)) {
            QMessageBox::information(this, tr("Save Both"), tr("The file was saved again in the meantime. The list now shows its newest version, and keeps what you chose."));
            start_review();
            return;
        }
    } catch (const std::exception& e) {
        QMessageBox::warning(this, tr("Save Both"), tr("The study was not saved.\n\n%1").arg(QString::fromUtf8(e.what())));
        return;
    }
    Study result = merged_.study;
    const auto theirs_study = theirs_;
    auto file = std::move(theirs_file_);
    stop_review();
    doc_.bring_in(std::move(result), theirs_study, std::move(file));
    save();
}

void MainWindow::show_decision(const project::Decision& decision) {
    if (decision.system) return;
    // Numbers can differ between the versions, so look for the item by its identity.
    const auto find = [&decision](const Study& in) -> std::optional<Ref> {
        Study s = in;
        std::optional<Ref> found;
        int number = 0;
        edit::for_each_identity(s, [&](edit::RecordKind kind, int n, const std::string&, Identity& uid) {
            if (kind == decision.kind && uid.text == decision.key) number = n;
        });
        if (!number) return found;
        for (int k = 0; k <= static_cast<int>(Kind::GroundingBank); ++k) {
            if (edit::record_kind(static_cast<Kind>(k)) == decision.kind) found = Ref{static_cast<Kind>(k), number};
        }
        if (decision.relay) {
            if (const auto* rg = find_number(s.relay_groups, number)) found = rg->branch;
        }
        return found;
    };
    if (const auto here = find(doc_.study())) {
        show_equipment(*here);
    } else if (const auto there = find(merged_.study)) {
        scene_->clearSelection();
        if (const auto place = scene_->place_of_gone(*there)) split_->active()->ensureVisible(*place, 100, 100);
    }
}

void MainWindow::update_newer() {
    newer_->setVisible(doc_.newer().has_value());
    if (doc_.newer()) newer_->setText(who_saved(doc_.newer()->stamp));
}

// --- Versions ----------------------------------------------------------------------------------------------------------------

void MainWindow::update_history() {
    if (history_dock_->isHidden()) return;
    history_->show_history(doc_.path().isEmpty() ? QString() : QFileInfo(doc_.path()).fileName(), doc_.history(), doc_.pending());
}

std::optional<MainWindow::OldVersion> MainWindow::version(const QString& id) {
    const auto& history = doc_.history();
    const auto at = history.find(id.toStdString());
    if (!at) return std::nullopt;
    try {
        OldVersion v{history.versions()[*at], history.text_of(*at), {}};
        v.study = io::JsonModelIO::from_json_string(v.text);
        diagram::place_missing(v.study.network);
        if (const auto name = doc_.pending().names.find(v.version.stamp.id); name != doc_.pending().names.end()) v.version.name = name->second;
        return v;
    } catch (const std::exception& e) {
        QMessageBox::warning(this, tr("Version History"), QString::fromUtf8(e.what()));
        return std::nullopt;
    }
}

void MainWindow::compare_version(const QString& id) {
    if (auto v = version(id)) compare_to(std::move(v->study), version_text(v->version), false);
}

void MainWindow::open_version(const QString& id) {
    auto v = version(id);
    if (!v) return;
    const QString name = version_text(v->version);
    if (project::compare(doc_.study(), v->study).empty()) {
        statusBar()->showMessage(tr("The open study is already the same as this version."), 5000);
        return;
    }
    doc_.commit(tr("Open %1").arg(name), std::move(v->study));
    statusBar()->showMessage(tr("This is an earlier version. Undo goes back, and saving makes it the newest one."), 8000);
}

void MainWindow::export_study() {
    if (doc_.modified() || doc_.path().isEmpty() || doc_.history().versions().empty()) {
        QMessageBox box(QMessageBox::Information, tr("Export Study"), tr("Save the study first, so that you can find this version in its history later."), QMessageBox::Save | QMessageBox::Cancel, this);
        box.setDefaultButton(QMessageBox::Save);
        if (box.exec() != QMessageBox::Save || !save()) return;
    }
    if (doc_.history().versions().empty()) return;
    export_version(QString::fromStdString(doc_.history().versions().front().stamp.id));
}

bool MainWindow::export_version(const QString& id, QString path) {
    const auto v = version(id);
    if (!v) return false;
    const QFileInfo open(doc_.path());
    if (path.isEmpty()) {
        QString name = v->version.name.empty() ? v->version.stamp.at.empty() ? tr("first version") : QString::fromStdString(v->version.stamp.at).left(10) : QString::fromStdString(v->version.name);
        for (QChar& c : name) if (QStringLiteral("<>:\"/\\|?*").contains(c) || c.unicode() < 32) c = '-';
        path = QFileDialog::getSaveFileName(this, tr("Export Study"), open.dir().filePath(QString("%1 - %2.json").arg(open.completeBaseName(), name)), tr(kFilter));
        if (path.isEmpty()) return false;
    }
    if (QFileInfo(path) == open) {
        QMessageBox::information(this, tr("Export Study"), tr("This is the file that is open. Export to another one, so that your study and its history stay as they are."));
        return false;
    }
    try {
        project::export_version(path.toStdString(), v->version, v->text);
    } catch (const std::exception& e) {
        QMessageBox::warning(this, tr("Export Study"), tr("The study was not exported.\n\n%1").arg(QString::fromUtf8(e.what())));
        return false;
    }
    statusBar()->showMessage(tr("Exported to %1, without the history.").arg(QFileInfo(path).fileName()), 5000);
    return true;
}

void MainWindow::name_version(const QString& id) {
    const auto& history = doc_.history();
    const auto at = history.find(id.toStdString());
    if (!at) return;
    auto pending = doc_.pending();
    const auto& v = history.versions()[*at];
    const auto now = pending.names.find(v.stamp.id);
    bool ok = false;
    const QString name = QInputDialog::getText(this, tr("Name Version"), tr("Name of the version of %1:").arg(time_text(v.stamp.at)), QLineEdit::Normal,
                                               QString::fromStdString(now == pending.names.end() ? v.name : now->second), &ok).trimmed();
    if (!ok) return;
    pending.names[v.stamp.id] = name.toStdString();
    doc_.commit(tr("Name Version"), doc_.study(), std::move(pending), Document::Change::Drawing);
    statusBar()->showMessage(tr("The name gets into the file when you save."), 5000);
}

void MainWindow::clear_history() {
    const auto& versions = doc_.history().versions();
    std::size_t count = 0;
    std::string since;
    for (const auto& v : versions) {
        if (v.is_clearing()) continue;
        ++count;
        if (!v.stamp.at.empty()) since = v.stamp.at;
    }
    QMessageBox box(QMessageBox::Warning, tr("Clear History"), tr("Remove %1 versions from this file?").arg(count), QMessageBox::Cancel, this);
    box.setInformativeText(tr("They go back to %1. After you save, nobody can get them back from this file.\n\n"
                              "Changes from copies that were made earlier with Save As can then only be compared, and no longer brought in.\n\n"
                              "The history will show that you cleared it. If you only want to send the study to someone, export it instead. An exported file has no history.")
                               .arg(time_text(since)));
    auto* clear = box.addButton(tr("Clear History"), QMessageBox::DestructiveRole);
    auto* instead = box.addButton(tr("Export Instead..."), QMessageBox::ActionRole);
    box.setDefaultButton(QMessageBox::Cancel);
    box.exec();
    if (box.clickedButton() == instead) export_study();
    if (box.clickedButton() != clear) return;
    auto pending = doc_.pending();
    pending.clear = true;
    pending.names.clear();
    doc_.commit(tr("Clear History"), doc_.study(), std::move(pending), Document::Change::Drawing);
    statusBar()->showMessage(tr("The next save clears the history. Until then, you can undo it."), 8000);
}

void MainWindow::update_copies() {
    copies_->setVisible(!doc_.copies().empty());
    if (!doc_.copies().empty()) copies_->setText(tr("%1 has other changes").arg(QFileInfo(QString::fromStdString(doc_.copies().front().path)).fileName()));
}

bool MainWindow::start_bringing_in(const QString& path) {
    const QString title = tr("Bring In Changes"), name = QFileInfo(path).fileName();
    if (QFileInfo(path) == QFileInfo(doc_.path())) {
        QMessageBox::information(this, title, tr("This is the file that is open. Choose a copy of it."));
        return false;
    }
    try {
        auto file = project::read_model(path.toStdString());
        Study study = io::JsonModelIO::from_json_string(file.text);
        diagram::place_missing(study.network);
        const project::History theirs(file.text), mine = doc_.history_to_come();
        const auto known = mine.known();
        if (!file.state.stamp.id.empty() && known.contains(file.state.stamp.id)) {
            QMessageBox::information(this, title, tr("%1 has no changes that this study hasn't had already.").arg(name));
            return false;
        }
        const auto common = project::common_version(mine, theirs);
        if (!common) {
            QMessageBox box(QMessageBox::Information, title, tr("%1 and this study have no version in common.").arg(name), QMessageBox::Cancel, this);
            box.setInformativeText(tr("It was not made from this study with Save As, or the history of one of them was cleared. You can see what differs, but Vail can't tell who changed it."));
            auto* differences = box.addButton(tr("Show Differences"), QMessageBox::AcceptRole);
            box.setDefaultButton(differences);
            box.exec();
            if (box.clickedButton() == differences) compare_with(path);
            return false;
        }
        Study base = io::JsonModelIO::from_json_string(common->text);
        diagram::place_missing(base.network);
        stop_review();
        review_base_ = std::make_shared<const Study>(std::move(base));
        theirs_ = std::make_shared<const Study>(std::move(study));
        theirs_file_ = std::move(file);
        bringing_ = project::brought_from(theirs, name.toStdString(), mine);
    } catch (const std::exception& e) {
        QMessageBox::warning(this, title, tr("%1 could not be opened.\n\n%2").arg(name, QString::fromUtf8(e.what())));
        return false;
    }
    return open_review();
}

} // namespace vail::app
