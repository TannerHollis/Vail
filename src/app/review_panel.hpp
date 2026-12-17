#pragma once

#include "one_line_scene.hpp"

#include <vail/project/merge.hpp>

#include <QWidget>

#include <set>
#include <string>

class QLabel;
class QPushButton;
class QTreeWidget;
class QTreeWidgetItem;

namespace vail::app {

/// Your changes and those of someone else who saved the same file, side by side. A tick shows which version goes into the result.
class ReviewPanel : public QWidget {
    Q_OBJECT

public:
    explicit ReviewPanel(QWidget* parent = nullptr);

    /// `who` is the other person, or empty if that isn't known. Both objects have to outlast the next call, or clear().
    /// With `file`, `who` is the name of another file, whose changes go into the open study.
    void show_review(const QString& title, const QString& who, bool file, const project::Merge& merge, const project::Merged& result);
    void clear();
    [[nodiscard]] QPushButton* save_button() const { return save_; }

signals:
    /// Take this version for these decisions.
    void chosen(const QStringList& ids, vail::project::Side side);
    void pointed_at(const vail::project::Decision& decision);
    void save_requested();
    void save_as_requested();
    void stop_requested();

private:
    void fill();

    const project::Merge* merge_{nullptr};
    const project::Merged* result_{nullptr};
    QString who_;
    std::set<std::string> asked_; // stay at the top once they are answered, so that nothing jumps
    std::set<QString> folded_;    // rows that the user closed or opened against the default
    QLabel* title_;
    QLabel* summary_;
    QLabel* notes_;
    QPushButton* all_mine_;
    QPushButton* all_theirs_;
    QPushButton* save_;
    QPushButton* save_as_;
    QTreeWidget* tree_;
    bool filling_{false};
    bool file_{false};
};

} // namespace vail::app
