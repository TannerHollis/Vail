#pragma once

#include "cases.hpp"
#include "compare_panel.hpp"
#include "coordination_panel.hpp"
#include "equipment_dialog.hpp"
#include "history_panel.hpp"
#include "issued_panel.hpp"
#include "one_line_scene.hpp"
#include "pair_cases.hpp"
#include "panels.hpp"
#include "relays_panel.hpp"
#include "review_panel.hpp"
#include "results_panel.hpp"
#include "script_assist.hpp"
#include "script_host.hpp"
#include "scripts_panel.hpp"
#include "split_view.hpp"
#include "study_results.hpp"
#include "study_window.hpp"
#include "title_bar.hpp"

#include <QElapsedTimer>
#include <QTimer>

class QActionGroup;
class QDockWidget;
class QFrame;
class QToolBar;
class QLabel;
class QPushButton;
class QListWidget;
class QMenu;
class QTabWidget;

namespace vail::app {

inline constexpr const char* kFilter = QT_TRANSLATE_NOOP("MainWindow", "Vail studies (*.vail *.json)"); // in the dialogs that open a file

class MainWindow : public Window {
    Q_OBJECT

public:
    explicit MainWindow(QWidget* parent = nullptr);
    ~MainWindow() override;

    /// Open a study, reporting any problem to the user.
    bool open_file(const QString& path);
    /// Review the changes of a file that was made from this one with Save As, or that a sync program renamed.
    bool start_bringing_in(const QString& path);
    /// Write one version as a file without the history. Asks where to, without a path.
    bool export_version(const QString& id, QString path = {});
    /// Write the saved version with the results of its studies. Asks where to, without a path.
    bool issue_study(QString path = {});
    /// Solve the cases of the open issued study in the model of another file, in the background.
    bool check_issued(const QString& path, bool search = false);
    bool save_report(QString path = {});
    /// Ask about work that a crash left behind. True if it is open now.
    bool offer_recovery();
    void load_sample(Study study);
    [[nodiscard]] Document& document() { return doc_; }
    /// Open the scripts that were open when the program last closed. Never runs them.
    void restore_scripts();

    /// The windows of the two types of study. They open when there is something to show in them.
    [[nodiscard]] StudyWindow& coordination_window() const { return *coordination_window_; }
    [[nodiscard]] StudyWindow& flow_window() const { return *flow_window_; }

protected:
    void closeEvent(QCloseEvent* event) override;
    void changeEvent(QEvent* event) override;

private:
    void build_panels();
    void build_actions();
    void refresh_icons();
    QAction* with_icon(QAction* action, const QString& icon);
    void update_title();
    void update_actions();
    void update_recent(const QString& added = {});
    /// `relay` is the one whose mark was clicked, or 0.
    /// The menu for what is selected. `relay` is the relay group that was clicked, and `near` the end of a branch that the click
    /// was close to.
    void fill_context_menu(QMenu& menu, const std::optional<study::StudyTerminal>& relay = std::nullopt, const std::optional<study::StudyTerminal>& near = std::nullopt);

    /// Offer to save changes. Returns false if the user wants to stay.
    bool ready_to_replace();
    bool save();
    bool save_as();
    bool save_to(const QString& path);
    /// Someone else saved the open file. True if the study is saved now, under another name.
    bool ask_about_newer();
    void update_newer();
    void export_pdf();
    void show_equipment(Ref ref);
    void edit_system();
    /// List problems for the user. Returns false if any of them stops a solution.
    bool show_issues(const std::vector<edit::Issue>& found);
    void check_model();
    /// List and mark what differs from the version in a file, until the user stops it or opens another study.
    void compare_with(const QString& path);
    void compare_to(Study other, const QString& name, bool other_file);
    /// Bring together what you and someone else changed in the open file.
    bool start_review();
    bool open_review();
    // The versions in the file: main_window_versions.cpp
    struct OldVersion {
        project::Version version;
        std::string text;
        Study study;
    };
    /// Tells the user if it can't be restored.
    [[nodiscard]] std::optional<OldVersion> version(const QString& id);
    void update_history();
    void update_copies();
    void compare_version(const QString& id);
    void open_version(const QString& id);
    void export_study();
    void name_version(const QString& id);
    /// Where to write a study. Empty if the user cancels.
    QString ask_where(const QString& title, const QString& suggestion);
    /// Only a saved version can be sent out. False if the user does not save.
    bool saved_first(const QString& title);
    // Issued studies: main_window_issued.cpp
    void build_issued_panel();
    void update_issued();
    void choose_model_to_check();
    void clear_history();
    void update_review();
    void show_review();
    void stop_review();
    void finish_review();
    void show_decision(const project::Decision& decision);
    void update_comparison();
    void mark_differences();
    void stop_comparing();
    void show_change(const project::ItemChange& change);
    /// Returns what went wrong, or nothing. The user is told too, unless `quiet`.
    QString solve_power_flow(const study::PowerFlowCase& c = {}, bool quiet = false);
    QString run_case(CaseRef ref, bool quiet = false);
    QString show_fault_case(const study::FaultCase& c);
    // Studies and cases: main_window_cases.cpp
    [[nodiscard]] const study::Contingency* contingency() const; // the open one, or null
    [[nodiscard]] const study::CaseStudy* open_study() const;    // the one it belongs to
    /// The conditions everything on screen is solved for, or null for the base model.
    [[nodiscard]] const study::Case* conditions() const;
    [[nodiscard]] const NetworkModel& network() const;
    /// Look at the base model under a contingency, or as it is with 0. Clears the result on screen.
    void open_contingency(int id);
    void apply_conditions();
    /// Back to the base model without a result, before something else is shown.
    void leave_conditions();
    /// After a change: keep up with the open contingency. True if the result on screen no longer has its conditions.
    bool follow_contingency(bool network_changed);
    /// Take the selected equipment out in the open contingency or case of a pair, or put it in service there.
    void switch_service();
    /// The saved case that is on screen under this number, and the same for a power flow.
    [[nodiscard]] std::optional<study::FaultCase> saved_fault(int id) const;
    [[nodiscard]] std::optional<study::PowerFlowCase> saved_flow(int id) const;
    [[nodiscard]] study::PowerFlowCase flow_to_solve() const;
    void show_study_results(int study_id);
    void solve_studies();
    void follow_cases(bool conditions_changed);
    void update_shown();
    [[nodiscard]] int chosen_study() const;
    [[nodiscard]] int chosen_contingency() const;
    void update_case_actions();
    void commit_cases(const QString& what, Study edited, std::optional<CaseRef> select = std::nullopt);
    void new_flow_study();
    void new_contingency();
    void add_outages();
    void accept_results(int study_id);
    void new_power_flow_case();
    /// Store the fault on screen: in the open contingency or the case it came from, or else in a new case.
    void save_fault();
    void save_fault_case();
    void edit_case(CaseRef ref);
    void duplicate_case(CaseRef ref);
    void delete_case(CaseRef ref);

    // Coordination pairs: main_window_pairs.cpp
    void build_pair_panel();
    void follow_pairs(Document::Change change);
    /// Show a fault with the pair's conditions and curves. Returns what went wrong, or nothing.
    QString look_at(const study::PairKey& key, const study::PairCase& entry);
    void show_pair_cases(const study::PairKey& key);
    /// The case of a pair that is on screen and can be changed, or null.
    [[nodiscard]] const study::PairCase* open_pair_case() const;
    void change_pair(const QString& what, const study::PairKey& key, const std::function<void(study::PairSettings&)>& change);
    void new_pair(int relay_id);
    void edit_matrix(const study::PairKey& key);
    /// Open a relay group, or let the user fill in a new one, which is only added if they accept.
    void edit_relay_group(int id);
    void add_relay_group(const study::StudyTerminal& at);
    void finish_relay_group(Study edited, int id, bool is_new);
    void switch_breaker(const study::StudyTerminal& at, bool closed);
    /// One of the relays at a breaker, or a new one without a name.
    void edit_device(int relay_id, const std::string& device);
    /// Go on showing elements that are about to get other names.
    void follow_renames(int relay_id, const std::vector<std::pair<std::string, std::string>>& renames);
    void find_worst(const std::vector<study::PairKey>& keys, const std::vector<int>& relays);
    void worst_found(const std::vector<study::PairSearch>& found, const std::vector<study::CoverageSearch>& coverage);
    void rule_out(const PairCasesPanel::Row& row, const std::vector<Ref>& outages);
    void bring_back(const PairCasesPanel::Row& row, const std::vector<Ref>& outages);
    /// The user's own worst case for a check and fault type.
    void choose_worst(const PairCasesPanel::Row& row, const study::PairCase& entry);
    void set_worst(const PairCasesPanel::Row& row);
    void release_worst(const PairCasesPanel::Row& row, int case_id);
    void untick(const study::PairKey& key, const study::ElementPair& check);
    /// What is on screen for this pair, or else a fault in the base model, to start a case from.
    [[nodiscard]] std::optional<study::PairCase> started_case(const study::PairKey& key) const;
    void accept_pair_cases(const std::vector<int>& ids);
    void new_pair_case(const study::PairKey& key, const study::ElementPair& check);
    void save_pair_case();
    /// Both ends of a line or transformer.
    /// Every place on it that a relay can be.
    [[nodiscard]] std::vector<study::StudyTerminal> terminals_of(Ref branch) const;
    void add_terminals(int study_id, const std::vector<study::StudyTerminal>& terminals);
    void remove_terminal(int study_id, const study::StudyTerminal& terminal);
    /// Let the user choose the relays of a study on the diagram, or those of a new one with 0.
    void pick_relays(int study_id, const std::vector<study::StudyTerminal>& start = {});
    void finish_picking(bool accepted);
    void update_picking();
    /// Show the panel with relays, on this one.
    void open_relay(int relay_id);
    /// Show a coordination study in its window's tree.
    void list_study(int study_id);
    /// Mark on the diagram which relays the study in that tree has.
    void mark_study();

    void build_script_actions();
    void show_script(const QString& file, int line);
    void add_assist(ScriptTab* tab);
    void run_script();
    void run_selection();
    void update_script_actions();
    void list_pythons();
    /// Do what a running script asks. Exceptions become errors in the script.
    QJsonObject answer_script(const QJsonObject& request);
    /// Returns what went wrong, or nothing.
    QString run_fault();
    void clear_fault();
    void show_fault_levels();
    void build_study_windows();
    void show_window(StudyWindow* window);
    /// The window the user is working in, for a dialog to open over.
    [[nodiscard]] QWidget* front();
    /// Say something about coordination where the user can see it, in either window.
    void tell(const QString& text);
    DialogStart dialog_start_; // where the next equipment dialog opens

    Document doc_;
    OneLineScene* scene_;
    SplitView* split_;
    QToolButton* newer_;
    QLabel* counts_;
    QLabel* position_;
    QLabel* showing_;
    EquipmentList* equipment_;
    CaseList* cases_;
    ScriptHost* host_;
    AssistHost* assist_;
    ScriptsPanel* scripts_;
    OutputPanel* output_;
    ResultsPanel* results_;
    CoordinationPanel* coordination_;
    RelaysPanel* relays_;
    QDockWidget* relays_dock_;
    QDockWidget* scripts_dock_;
    QDockWidget* output_dock_;
    QDockWidget* results_dock_;
    StudyWindow* coordination_window_;
    StudyWindow* flow_window_;
    PropertiesPanel* properties_panel_;
    FaultPanel* fault_panel_;
    FaultSummary* fault_levels_;
    QTabWidget* inspector_;
    QDockWidget* equipment_dock_;
    QDockWidget* cases_dock_;
    QDockWidget* inspector_dock_;
    QDockWidget* issues_dock_;
    QDockWidget* levels_dock_;
    QListWidget* issues_;
    ComparePanel* compare_;
    QDockWidget* compare_dock_;
    ReviewPanel* review_;
    QDockWidget* review_dock_;
    HistoryPanel* history_;
    QDockWidget* history_dock_;
    QToolButton* copies_;
    IssuedRunner* issued_runner_;
    IssuedPanel* issued_panel_;
    QDockWidget* issued_dock_;
    std::shared_ptr<const project::Issued> issued_; // what came with the open file; null if it isn't an issued study
    std::shared_ptr<const Study> issued_study_;     // as it was issued
    std::shared_ptr<const Study> issued_model_;     // the other one it is checked against
    QString issued_path_;
    int issued_open_{-1}; // see Document::opened()
    QTimer review_wait_;
    std::shared_ptr<const Study> theirs_; // the version to review; null without a review
    project::ModelText theirs_file_;
    std::shared_ptr<const Study> review_base_; // where both started from
    std::optional<project::Brought> bringing_; // another file than the open one
    int review_open_{-1}; // see Document::opened()
    QString review_path_;
    project::Choices choices_;
    std::unique_ptr<const project::Merge> merge_;
    project::Merged merged_;
    QTimer compare_wait_;
    std::shared_ptr<const Study> compared_; // the other version; null when nothing is compared
    QString compared_name_;
    bool compared_file_{false}; // not the one that is open
    int compared_open_{-1};     // see Document::opened()
    std::vector<std::vector<Ref>> issue_refs_;
    QToolBar* banner_row_;
    QFrame* banner_;
    QLabel* banner_text_;
    QPushButton* edit_open_;
    QToolBar* picking_row_; // says what to do while relays are chosen for a study
    QLabel* picking_text_;
    QPushButton* picking_done_;
    int picking_for_{0};    // the study, or 0 for a new one
    int picking_file_{-1};  // see Document::opened()
    StudyRunner* runner_;
    StudyResultsPanel* study_results_;
    study::StudyResults solved_;                  // of all studies, as last calculated
    int contingency_{0};                          // the open one
    /// The case of a pair that is on screen. The entry is a copy: outages that were only tried are not stored.
    struct PairLook {
        study::PairKey key;
        study::PairCase entry;
    };
    std::optional<PairLook> look_; // never together with a contingency
    PairCasesPanel* pair_cases_;
    QDockWidget* pair_cases_dock_;
    SearchRunner* searcher_;
    PairCasesPanel::Searches searches_;           // those that still hold
    int pairs_relay_{0};                          // whose pairs the coordination window lists
    study::Case applied_;                         // its conditions, as everything on screen has them
    std::shared_ptr<const NetworkModel> working_; // the base model with those conditions; null without any
    int opened_study_file_{-1};                   // see Document::opened()
    std::optional<study::PowerFlowCase> shown_flow_; // what the power flow on screen was solved for

    std::vector<std::pair<QAction*, QString>> icons_;
    QByteArray default_layout_;
    QMenu* recent_menu_{nullptr};
    QActionGroup* tool_group_{nullptr};
    QAction* copy_{nullptr};
    QAction* compare_saved_{nullptr};
    QAction* history_action_{nullptr};
    QAction* bring_in_{nullptr};
    QAction* issued_action_{nullptr};
    QAction* delete_{nullptr};
    QAction* rotate_{nullptr};
    QAction* unbend_{nullptr};
    QAction* properties_{nullptr};
    QAction* save_fault_{nullptr};
    QAction* new_contingency_{nullptr};
    QAction* add_outages_{nullptr};
    QAction* switch_service_{nullptr};
    QAction* run_script_{nullptr};
    QAction* run_selection_{nullptr};
    QAction* stop_script_{nullptr};
    QAction* save_script_as_{nullptr};
    QMenu* script_menu_{nullptr};
    QMenu* python_menu_{nullptr};
    QElapsedTimer script_time_;
};

} // namespace vail::app
