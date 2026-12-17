#pragma once

#include <vail/project/history.hpp>

#include <QWidget>

class QCheckBox;
class QLabel;
class QPushButton;
class QTreeWidget;

namespace vail::app {

/// Such as "12/17/2026 10:32 AM", from the time in a file.
[[nodiscard]] QString time_text(const std::string& at);
/// What to call a version: its name, or when it was saved.
[[nodiscard]] QString version_text(const project::Version& version);

/// All saved versions of the open study, the newest first.
class HistoryPanel : public QWidget {
    Q_OBJECT

public:
    explicit HistoryPanel(QWidget* parent = nullptr);

    /// `file` is empty for a study that was never saved.
    void show_history(const QString& file, const project::History& history, const project::Pending& pending);

signals:
    // With the identity of the version
    void compare_requested(const QString& id);
    void open_requested(const QString& id);
    void export_requested(const QString& id);
    void name_requested(const QString& id);
    void clear_requested();

private:
    void filter();
    void update_buttons();
    [[nodiscard]] QString chosen() const;

    QLabel* title_;
    QLabel* summary_;
    QLabel* note_;
    QCheckBox* named_;
    QPushButton* compare_;
    QPushButton* open_;
    QPushButton* export_;
    QPushButton* name_;
    QPushButton* clear_;
    QTreeWidget* tree_;
};

} // namespace vail::app
