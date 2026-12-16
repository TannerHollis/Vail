#pragma once

#include "cases.hpp"
#include "coordination_panel.hpp"
#include "one_line_scene.hpp"
#include "panels.hpp"
#include "results_panel.hpp"
#include "script_assist.hpp"
#include "script_host.hpp"
#include "scripts_panel.hpp"
#include "split_view.hpp"

#include <QElapsedTimer>
#include <QMainWindow>

class QActionGroup;
class QDockWidget;
class QLabel;
class QListWidget;
class QMenu;
class QTabWidget;

namespace vale::app {

class MainWindow : public QMainWindow {
    Q_OBJECT

public:
    explicit MainWindow(QWidget* parent = nullptr);
    ~MainWindow() override;

    /// Open a study, reporting any problem to the user.
    bool open_file(const QString& path);
    void load_sample(Study study);
    [[nodiscard]] Document& document() { return doc_; }
    /// Open the scripts that were open when the program last closed. Never runs them.
    void restore_scripts();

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
    void show_context_menu(const QPoint& global);

    /// Offer to save changes. Returns false if the user wants to stay.
    bool ready_to_replace();
    bool save();
    bool save_as();
    void export_pdf();
    void show_equipment(Ref ref);
    void edit_system();
    /// List problems for the user. Returns false if any of them stops a solution.
    bool show_issues(const std::vector<edit::Issue>& found);
    void check_model();
    /// Returns what went wrong, or nothing. The user is told too, unless `quiet`.
    QString solve_power_flow(const study::PowerFlowCase& c = {}, bool quiet = false);
    QString run_case(CaseRef ref, bool quiet = false);
    QString show_fault_case(const study::FaultCase& c);
    void new_power_flow_case();
    /// Store the fault on screen: in the case it came from, or else in a new one.
    void save_fault_case();
    void edit_case(CaseRef ref);
    void duplicate_case(CaseRef ref);
    void delete_case(CaseRef ref);
    /// After the study changed, drop or reload a case on screen that no longer matches the saved one.
    void follow_cases();
    void update_shown();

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
    void show_coordination();
    bool damage_tab_{false}; // where the next equipment dialog opens

    Document doc_;
    OneLineScene* scene_;
    SplitView* split_;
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
    QDockWidget* scripts_dock_;
    QDockWidget* output_dock_;
    QDockWidget* results_dock_;
    QDockWidget* coordination_dock_;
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
    std::vector<std::vector<Ref>> issue_refs_;
    std::optional<study::PowerFlowCase> shown_flow_; // what the power flow on screen was solved for

    std::vector<std::pair<QAction*, QString>> icons_;
    QByteArray default_layout_;
    QMenu* recent_menu_{nullptr};
    QActionGroup* tool_group_{nullptr};
    QAction* copy_{nullptr};
    QAction* delete_{nullptr};
    QAction* rotate_{nullptr};
    QAction* unbend_{nullptr};
    QAction* properties_{nullptr};
    QAction* save_fault_{nullptr};
    QAction* run_script_{nullptr};
    QAction* run_selection_{nullptr};
    QAction* stop_script_{nullptr};
    QAction* save_script_as_{nullptr};
    QMenu* script_menu_{nullptr};
    QMenu* python_menu_{nullptr};
    QElapsedTimer script_time_;
};

} // namespace vale::app
