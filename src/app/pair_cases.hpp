#pragma once

#include "cases.hpp"

#include <vale/study/results.hpp>

#include <QTimer>
#include <QWidget>

#include <map>
#include <memory>
#include <optional>
#include <set>
#include <thread>
#include <vector>

class QCheckBox;
class QDoubleSpinBox;
class QLabel;
class QProgressBar;
class QPushButton;
class QSpinBox;
class QTableWidget;
class QTreeWidget;
class QTreeWidgetItem;

namespace vale::app {

/// Looks for the worst outages in the background, one search at a time.
class SearchRunner : public QObject {
    Q_OBJECT

public:
    explicit SearchRunner(QObject* parent = nullptr);
    ~SearchRunner() override;

    void start(std::shared_ptr<const Study> study, std::vector<study::Pair> pairs);
    void stop();
    [[nodiscard]] bool busy() const { return thread_.joinable(); }

signals:
    void progress(int done, int total);
    /// Empty if it was stopped.
    void done(const std::vector<vale::study::PairSearch>& found);

private:
    void finished(const std::vector<study::PairSearch>& found);

    QTimer poll_;
    std::thread thread_;
    study::Progress progress_;
};

/// The pairs of a coordination study by terminal, or those of one relay. Each has its checks, and each check its normal,
/// worst and own cases. A tall column: below the list are the details of the selected row and every outage tried for a
/// worst case. It changes nothing itself: the signals ask the window to.
class PairCasesPanel : public QWidget {
    Q_OBJECT

public:
    using Searches = std::map<study::PairKey, study::PairSearch>;

    explicit PairCasesPanel(QWidget* parent = nullptr);

    /// Null results while they are being calculated.
    void set_study(std::shared_ptr<const Study> study, const study::StudyResults* results, const Searches& searches);
    void show_study(int study_id);
    void show_relay(int relay_id);
    [[nodiscard]] int study_id() const { return study_id_; }
    [[nodiscard]] int relay_id() const { return relay_id_; }
    [[nodiscard]] std::vector<study::PairKey> pairs() const { return keys_; }

    struct Row {
        enum class What { Terminal, Pair, Check, Normal, Worst, Custom };
        What what{What::Terminal};
        study::PairKey key{};
        study::ElementPair check{}; // from Check down
        std::size_t type{0}; // one of study::kPairFaults
        int id{0};           // of a custom case, or the number of the terminal
        bool operator==(const Row&) const = default;
    };
    /// Open what the row is in and select it. Says so to the window as if the user had.
    void select(const Row& row);
    [[nodiscard]] std::optional<Row> selected() const;

    void set_searching(bool searching);
    void show_progress(int done, int total);

signals:
    /// The entry says which check it is for.
    void look_requested(const vale::study::PairKey& key, const vale::study::PairCase& entry);
    /// A check without a fault to show.
    void check_chosen(const vale::study::PairKey& key, const vale::study::ElementPair& check, bool to_ground);
    /// Choose the relays of the study on the diagram, or those of a new one with 0.
    void relays_requested(int study_id);
    void settings_requested(int relay_id, const std::string& element);
    void matrix_requested(const vale::study::PairKey& key);
    void find_requested(const std::vector<vale::study::PairKey>& keys);
    void stop_requested();
    void search_setup_changed(const vale::study::CoordinationSetup& setup);
    /// `row` is the worst case that the outage was listed for.
    void rule_out_requested(const vale::app::PairCasesPanel::Row& row, const std::vector<vale::Ref>& outages);
    void bring_back_requested(const vale::app::PairCasesPanel::Row& row, const std::vector<vale::Ref>& outages);
    /// Take these conditions and this fault as the worst case, whatever a search finds.
    void worst_chosen(const vale::app::PairCasesPanel::Row& row, const vale::study::PairCase& entry);
    /// The same, but the user still has to say which conditions.
    void worst_wanted(const vale::app::PairCasesPanel::Row& row);
    void worst_released(const vale::app::PairCasesPanel::Row& row, int case_id);
    void untick_requested(const vale::study::PairKey& key, const vale::study::ElementPair& check);
    void accept_requested(const std::vector<int>& cases);
    void new_case_requested(const vale::study::PairKey& key, const vale::study::ElementPair& check);
    void edit_requested(int case_id);
    void delete_requested(int case_id);

private:
    void fill();
    QTreeWidgetItem* add_row(QTreeWidgetItem* parent, const Row& row, const QString& name, const std::optional<Verdict>& verdict = {},
                             QStringList details = {});
    void add_pair(QTreeWidgetItem* parent, const study::Pair& pair);
    void add_check(QTreeWidgetItem* parent, const study::PairKey& key, const study::ElementPair& check);
    QTreeWidgetItem* add_case(QTreeWidgetItem* parent, const Row& row, const QString& name, const study::PairCase& c);
    void show_menu(const QPoint& global);
    void fill_outages();
    void update_buttons();
    void row_chosen();
    void outage_chosen();
    [[nodiscard]] const study::PairOutcome* outcome(const study::PairKey& key) const;
    [[nodiscard]] const study::PairSettings* settings(const study::PairKey& key) const;
    [[nodiscard]] const study::PairCase* worst(const Row& row) const;
    /// Every outage of the last search for a row, the worst first. Null if there was none.
    [[nodiscard]] const std::vector<study::Tried>* tried(const Row& row) const;
    /// The worst that the last search found and that is not ruled out, or null.
    [[nodiscard]] const study::Tried* found(const Row& row) const;
    /// How far zones reach and how much infeed there is, in words.
    [[nodiscard]] QStringList why(const Row& row, const study::Tried& t) const;
    [[nodiscard]] QString relay_name(int id) const;
    /// The selected row of the table, or -1.
    [[nodiscard]] int outage_row() const;

    std::shared_ptr<const Study> study_;
    study::StudyResults results_;
    Searches searches_;
    bool waiting_{false};
    bool searching_{false};
    int study_id_{0};
    int relay_id_{0};
    std::vector<study::PairKey> keys_;   // of the pairs on show
    std::vector<Row> rows_;              // an item holds its number in here
    std::set<std::pair<study::PairKey, std::optional<study::ElementPair>>> opened_; // pairs and checks the user expanded
    std::vector<std::vector<Ref>> outages_; // by row of the table
    std::vector<int> unaccepted_;
    int problems_{0};
    bool quiet_{false};

    std::optional<Row> filled_; // the row that the list of outages is for

    QLabel* title_;
    QPushButton* relays_;
    QLabel* summary_;
    QSpinBox* buses_;
    QCheckBox* two_;
    QCheckBox* far_;
    QDoubleSpinBox* ohms_;
    QPushButton* find_;
    QProgressBar* progress_;
    QPushButton* accept_;
    QTreeWidget* tree_;
    QLabel* details_;
    QWidget* side_;
    QLabel* side_title_;
    QTableWidget* table_;
    QPushButton* rule_out_;
    QPushButton* bring_back_;
    QPushButton* use_;
    QPushButton* accept_worst_;
};

} // namespace vale::app
