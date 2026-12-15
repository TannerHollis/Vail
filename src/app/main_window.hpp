#pragma once

#include "one_line_scene.hpp"

#include <QMainWindow>

class QActionGroup;
class QDockWidget;
class QLabel;
class QListWidget;
class QMenu;

namespace vale::app {

class MainWindow : public QMainWindow {
    Q_OBJECT

public:
    explicit MainWindow(QWidget* parent = nullptr);
    ~MainWindow() override;

    /// Open a study, reporting any problem to the user.
    bool open_file(const QString& path);
    void load_sample(Study study);

protected:
    void closeEvent(QCloseEvent* event) override;

private:
    void build_actions();
    void update_title();
    void update_actions();
    void update_recent(const QString& added = {});
    void show_context_menu(const QPoint& global);

    /// Offer to save changes. Returns false if the user wants to stay.
    bool ready_to_replace();
    bool save();
    bool save_as();
    void export_pdf();
    void find_bus();
    void edit_system();
    bool check_model(bool report_success);
    void solve_power_flow();

    Document doc_;
    OneLineScene* scene_;
    OneLineView* view_;
    QLabel* counts_;
    QDockWidget* issues_dock_;
    QListWidget* issues_;
    std::vector<std::vector<Ref>> issue_refs_;

    QMenu* recent_menu_{nullptr};
    QActionGroup* tool_group_{nullptr};
    QAction* copy_{nullptr};
    QAction* delete_{nullptr};
    QAction* rotate_{nullptr};
    QAction* unbend_{nullptr};
    QAction* properties_{nullptr};
};

} // namespace vale::app
