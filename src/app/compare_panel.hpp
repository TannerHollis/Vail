#pragma once

#include "one_line_scene.hpp"

#include <vail/project/compare.hpp>

#include <QWidget>

#include <map>
#include <memory>
#include <set>
#include <vector>

class QCheckBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QTreeWidget;
class QTreeWidgetItem;

namespace vail::app {

/// What differs between the open study and another version of it, as a list by type. The window says what to compare.
class ComparePanel : public QWidget {
    Q_OBJECT

public:
    explicit ComparePanel(QWidget* parent = nullptr);

    /// `other` names the version that the open study is compared with. `matched_by_number` is worth a warning then.
    void show_changes(const QString& other, project::Comparison changes, bool other_file);
    void clear();
    [[nodiscard]] const project::Comparison& changes() const { return changes_; }
    /// Those that the filters leave.
    [[nodiscard]] std::vector<const project::ItemChange*> shown() const;
    /// One row for each value that differs, with headings, as shown.
    [[nodiscard]] QList<QStringList> rows() const;

signals:
    void chosen(const vail::project::ItemChange& change);
    void filtered();
    void stop_requested();

private:
    void fill();
    void save_table();
    [[nodiscard]] bool wanted(project::Topic topic) const;
    [[nodiscard]] bool wanted(const project::ItemChange& change) const;

    project::Comparison changes_;
    QString other_;
    bool other_file_{false};
    QLabel* title_;
    QLabel* summary_;
    QLabel* note_;
    QLineEdit* search_;
    QCheckBox* drawing_;
    QCheckBox* results_;
    QPushButton* save_;
    QTreeWidget* tree_;
    std::set<std::string> folded_; // rows that the user closed or opened against the default, by what they stand for
};

/// What to mark on the diagram for these changes.
[[nodiscard]] Differences differences_of(const std::vector<const project::ItemChange*>& changes, std::shared_ptr<const Study> before, const Study& after);

/// The same for what a review will change in the open study.
[[nodiscard]] Differences differences_to_come(const Study& now, std::shared_ptr<const Study> result);

} // namespace vail::app
