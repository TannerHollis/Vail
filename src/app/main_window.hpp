#pragma once

#include "cases.hpp"
#include "one_line_scene.hpp"
#include "panels.hpp"
#include "split_view.hpp"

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

protected:
    void closeEvent(QCloseEvent* event) override;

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
    void solve_power_flow(const study::PowerFlowCase& c = {});
    void run_case(CaseRef ref);
    void new_power_flow_case();
    /// Store the fault on screen: in the case it came from, or else in a new one.
    void save_fault_case();
    void edit_case(CaseRef ref);
    void duplicate_case(CaseRef ref);
    void delete_case(CaseRef ref);
    /// After the study changed, drop or reload a case on screen that no longer matches the saved one.
    void follow_cases();
    void update_shown();
    void run_fault();
    void clear_fault();
    void show_fault_levels();

    Document doc_;
    OneLineScene* scene_;
    SplitView* split_;
    QLabel* counts_;
    QLabel* position_;
    QLabel* showing_;
    EquipmentList* equipment_;
    CaseList* cases_;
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
};

} // namespace vale::app
