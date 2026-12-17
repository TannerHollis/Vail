#pragma once

#include "document.hpp"

#include <vail/project/issued.hpp>

#include <QTimer>
#include <QWidget>

#include <memory>
#include <optional>
#include <thread>

class QCheckBox;
class QLabel;
class QProgressBar;
class QPushButton;
class QTreeWidget;

namespace vail::app {

/// Solves the cases of an issued study in the background. A newer request replaces the one at work.
class IssuedRunner : public QObject {
    Q_OBJECT

public:
    struct Job {
        std::shared_ptr<const Study> study;
        std::shared_ptr<const project::Issued> issued;
        std::shared_ptr<const Study> model;
        bool search{false};
    };

    explicit IssuedRunner(QObject* parent = nullptr);
    ~IssuedRunner() override;

    void start(Job job);
    void stop();
    [[nodiscard]] bool busy() const { return wanted_ || thread_.joinable(); }

signals:
    void progress(int done, int total);
    /// Not for one that was stopped or replaced. Without a result, `problem` says why.
    void done(std::shared_ptr<const vail::project::IssuedCheck> check, const QString& problem);

private:
    void run(Job job);

    QTimer poll_;
    std::thread thread_;
    study::Progress progress_;
    std::optional<Job> wanted_;
};

/// The results of an issued study as they were sent out, beside those of now.
class IssuedPanel : public QWidget {
    Q_OBJECT

public:
    explicit IssuedPanel(QWidget* parent = nullptr);

    /// Null if the results in the file can't be read.
    void show_issued(std::shared_ptr<const Study> study, std::shared_ptr<const project::Issued> issued);
    /// It is being solved, in the model of another file or, without a name, in the issued study itself.
    void set_checking(const QString& model);
    void show_progress(int done, int total);
    void show_check(std::shared_ptr<const project::IssuedCheck> check, const QString& problem);
    /// It was stopped. The last results stay.
    void stopped();
    void clear();

    /// The same as a document to print.
    [[nodiscard]] QString report(const QString& file) const;

signals:
    void check_requested();
    /// In the same model, with the worst cases searched for again.
    void search_requested();
    void stop_requested();
    void differences_requested();
    void report_requested();
    void chosen(vail::Ref equipment);

private:
    void fill();
    void filter();
    void update_buttons();
    [[nodiscard]] QString verdict() const;
    [[nodiscard]] QString now_title() const;

    std::shared_ptr<const Study> study_;
    std::shared_ptr<const project::Issued> issued_;
    std::shared_ptr<const project::IssuedCheck> check_;
    std::vector<project::ResultLine> lines_;
    QString problem_;
    QString model_;    // that check_ is about. Empty for the issued study itself
    QString checking_; // the same for the one at work
    bool waiting_{false};

    QLabel* title_;
    QLabel* summary_;
    QLabel* note_;
    QCheckBox* only_;
    QProgressBar* progress_;
    QPushButton* stop_;
    QPushButton* search_;
    QPushButton* differences_;
    QPushButton* report_;
    QPushButton* against_;
    QTreeWidget* tree_;
};

} // namespace vail::app
