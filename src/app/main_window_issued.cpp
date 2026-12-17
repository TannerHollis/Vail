#include "main_window.hpp"

#include <QApplication>
#include <QDir>
#include <QDockWidget>
#include <QFileDialog>
#include <QFileInfo>
#include <QMessageBox>
#include <QPageLayout>
#include <QPdfWriter>
#include <QPushButton>
#include <QStatusBar>
#include <QTextDocument>

#include <algorithm>

// Studies that were sent out with their results.

namespace vail::app {

bool MainWindow::saved_first(const QString& title) {
    if (doc_.modified() || doc_.path().isEmpty() || doc_.history().versions().empty()) {
        QMessageBox box(QMessageBox::Information, title, tr("Save the study first, so that you can find this version in its history later."), QMessageBox::Save | QMessageBox::Cancel, this);
        box.setDefaultButton(QMessageBox::Save);
        if (box.exec() != QMessageBox::Save || !save()) return false;
    }
    return !doc_.history().versions().empty();
}

bool MainWindow::issue_study(QString path) {
    const QString title = tr("Issue Study");
    if (issued_) {
        QMessageBox::information(this, title, tr("This study is issued already. To correct it, open the study that it came from, and issue that again under another name."));
        return false;
    }
    if (!saved_first(title)) return false;
    QApplication::setOverrideCursor(Qt::WaitCursor);
    study::StudyResults results;
    QString failed;
    try {
        results = study::evaluate(doc_.study());
    } catch (const std::exception& e) {
        failed = QString::fromUtf8(e.what());
    }
    QApplication::restoreOverrideCursor();
    if (!failed.isEmpty()) {
        QMessageBox::warning(this, title, tr("The study was not issued.\n\n%1").arg(failed));
        return false;
    }
    if (results.flows.empty() && results.pairs.empty() && results.coverage.empty()) {
        QMessageBox::information(this, title, tr("There are no results to issue yet. Add a coordination study or a power flow study first. To send only the model, export it."));
        return false;
    }
    if (const auto reasons = project::issue_warnings(doc_.study(), results); !reasons.empty()) {
        QMessageBox box(QMessageBox::Warning, title, tr("This study may not be ready to issue."), QMessageBox::Cancel, this);
        QStringList words;
        for (const auto& r : reasons) words << QString::fromStdString(r);
        box.setInformativeText(words.join("\n"));
        auto* anyway = box.addButton(tr("Issue Anyway"), QMessageBox::AcceptRole);
        box.setDefaultButton(QMessageBox::Cancel);
        box.exec();
        if (box.clickedButton() != anyway) return false;
    }
    const QFileInfo open(doc_.path());
    if (path.isEmpty()) {
        const QString name = tr("%1 - issued %2").arg(open.completeBaseName(), QDate::currentDate().toString(Qt::ISODate));
        QString free = open.dir().filePath(name + ".json");
        for (int n = 2; QFileInfo::exists(free); ++n) free = open.dir().filePath(QString("%1 (%2).json").arg(name).arg(n));
        path = QFileDialog::getSaveFileName(this, title, free, tr(kFilter));
        if (path.isEmpty()) return false;
    }
    if (QFileInfo(path) == open) {
        QMessageBox::information(this, title, tr("This is the file that is open. Choose another one, so that your study and its history stay as they are."));
        return false;
    }
    try {
        project::issue_version(path.toStdString(), doc_.history().versions().front(), doc_.history().text(), results);
    } catch (const std::exception& e) {
        QMessageBox::warning(this, title, tr("The study was not issued.\n\n%1").arg(QString::fromUtf8(e.what())));
        return false;
    }
    statusBar()->showMessage(tr("Issued as %1, with its results.").arg(QFileInfo(path).fileName()), 8000);
    return true;
}

void MainWindow::update_issued() {
    std::shared_ptr<const project::Issued> now;
    bool damaged = false;
    if (doc_.text() && doc_.base()) {
        if (issued_ && issued_open_ == doc_.opened() && !doc_.file().stamp.exported.empty()) return; // still the same file
        try {
            if (auto found = project::issued_of(*doc_.text())) now = std::make_shared<const project::Issued>(std::move(*found));
        } catch (const std::exception&) {
            damaged = true;
        }
    }
    const bool was = issued_ || issued_open_ >= 0;
    issued_runner_->stop();
    issued_ = now;
    issued_model_.reset();
    issued_path_.clear();
    issued_open_ = now || damaged ? doc_.opened() : -1;
    issued_action_->setEnabled(now || damaged);
    if (!now && !damaged) {
        issued_study_.reset();
        if (!was) return;
        issued_panel_->clear();
        issued_dock_->hide();
        return;
    }
    issued_study_ = doc_.base();
    issued_panel_->show_issued(issued_study_, issued_);
    issued_dock_->show();
    issued_dock_->raise();
    if (!now) return;
    resizeDocks({issued_dock_}, {std::max(issued_dock_->height(), height() * 40 / 100)}, Qt::Vertical);
    // Whether this version of Vail still gets the same numbers.
    issued_panel_->set_checking({});
    issued_runner_->start({issued_study_, issued_, issued_study_, false});
}

bool MainWindow::check_issued(const QString& path, bool search) {
    if (!issued_) return false;
    try {
        issued_model_ = std::make_shared<const Study>(Document::read(path));
    } catch (const std::exception& e) {
        QMessageBox::warning(this, tr("Check Against a Model"), tr("%1 could not be opened.\n\n%2").arg(QFileInfo(path).fileName(), QString::fromUtf8(e.what())));
        return false;
    }
    issued_path_ = path;
    issued_panel_->set_checking(QFileInfo(path).fileName());
    issued_runner_->start({issued_study_, issued_, issued_model_, search});
    return true;
}

void MainWindow::choose_model_to_check() {
    // Start at the file that the study came from, if it is still beside this one.
    const QDir folder = QFileInfo(doc_.path()).dir();
    const QString from = folder.filePath(QString::fromStdString(doc_.file().stamp.file));
    const QString path = QFileDialog::getOpenFileName(this, tr("Check Against a Model"), !doc_.file().stamp.file.empty() && QFileInfo::exists(from) ? from : folder.path(), tr(kFilter));
    if (!path.isEmpty()) check_issued(path);
}

bool MainWindow::save_report(QString path) {
    const QFileInfo open(doc_.path());
    if (path.isEmpty()) path = QFileDialog::getSaveFileName(this, tr("Save Report"), open.dir().filePath(open.completeBaseName() + ".pdf"), tr("PDF files (*.pdf)"));
    if (path.isEmpty()) return false;
    QPdfWriter writer(path);
    writer.setPageSize(QPageSize(QPageSize::Letter));
    writer.setPageOrientation(QPageLayout::Landscape);
    writer.setPageMargins(QMarginsF(0, 0, 0, 0)); // the document has its own
    writer.setTitle(open.completeBaseName());
    QTextDocument page;
    page.setDefaultFont(QFont(font().family(), 8));
    page.setHtml(issued_panel_->report(open.fileName()));
    {
        QPainter test;
        if (!test.begin(&writer)) {
            QMessageBox::warning(this, tr("Save Report"), tr("The PDF could not be written. Is it open in another program?"));
            return false;
        }
        test.end();
    }
    page.print(&writer);
    statusBar()->showMessage(tr("Saved %1.").arg(QFileInfo(path).fileName()), 5000);
    return true;
}

void MainWindow::build_issued_panel() {
    issued_runner_ = new IssuedRunner(this);
    issued_panel_ = new IssuedPanel;
    issued_dock_ = new QDockWidget(tr("Issued Results"), this);
    issued_dock_->setObjectName("issued");
    issued_dock_->setWidget(issued_panel_);
    addDockWidget(Qt::BottomDockWidgetArea, issued_dock_);
    tabifyDockWidget(compare_dock_, issued_dock_);
    connect(&doc_, &Document::path_changed, this, &MainWindow::update_issued);
    connect(issued_runner_, &IssuedRunner::progress, issued_panel_, &IssuedPanel::show_progress);
    connect(issued_runner_, &IssuedRunner::done, issued_panel_, &IssuedPanel::show_check);
    connect(issued_panel_, &IssuedPanel::check_requested, this, &MainWindow::choose_model_to_check);
    connect(issued_panel_, &IssuedPanel::search_requested, this, [this] { check_issued(issued_path_, true); });
    connect(issued_panel_, &IssuedPanel::stop_requested, this, [this] {
        issued_runner_->stop();
        issued_panel_->stopped();
    });
    connect(issued_panel_, &IssuedPanel::differences_requested, this, [this] { compare_with(issued_path_); });
    connect(issued_panel_, &IssuedPanel::report_requested, this, [this] { save_report(); });
    connect(issued_panel_, &IssuedPanel::chosen, this, &MainWindow::show_equipment);
}

} // namespace vail::app
