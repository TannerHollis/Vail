#pragma once

#include "cases.hpp"

#include <vail/study/results.hpp>

#include <QTimer>
#include <QWidget>

#include <atomic>
#include <memory>
#include <thread>

class QLabel;
class QPushButton;
class QTableWidget;

namespace vail::app {

/// Solves every study in the background, shortly after the last request. A newer request replaces the one at work.
class StudyRunner : public QObject {
    Q_OBJECT

public:
    explicit StudyRunner(QObject* parent = nullptr);
    ~StudyRunner() override;

    void request(std::shared_ptr<const Study> study, const study::Scope& scope = {});
    [[nodiscard]] bool busy() const { return wanted_ || thread_.joinable(); }

signals:
    void done(const vail::study::StudyResults& results);

private:
    void start();
    void finished(std::shared_ptr<const study::StudyResults> results);

    QTimer wait_;
    std::shared_ptr<const Study> wanted_; // not started yet
    study::Scope scope_;
    std::thread thread_;
    std::atomic<bool> stop_{false};
};

/// One power flow study as a table, with a row for each contingency. Coordination studies are in PairCasesPanel.
class StudyResultsPanel : public QWidget {
    Q_OBJECT

public:
    explicit StudyResultsPanel(QWidget* parent = nullptr);

    /// Null results while they are being calculated: the table keeps what it can still say.
    void show_study(std::shared_ptr<const Study> study, int study_id, const study::StudyResults* results);
    [[nodiscard]] int study_id() const { return study_id_; }

signals:
    void run_requested(vail::app::CaseRef ref);
    void accept_requested(int study_id);

private:
    void fill();
    void fill_flows(const study::CaseStudy& in);
    void add_row(CaseRef ref, const QStringList& columns, const std::optional<Verdict>& verdict);
    void show_details();

    std::shared_ptr<const Study> study_;
    study::StudyResults results_;
    int study_id_{0};
    bool waiting_{false};
    int problems_{0};
    int unaccepted_{0};

    QLabel* title_;
    QLabel* summary_;
    QPushButton* accept_;
    QTableWidget* table_;
    QLabel* details_;
};

} // namespace vail::app
