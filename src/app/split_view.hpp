#pragma once

#include "one_line_scene.hpp"

#include <QWidget>

#include <vector>

class QSplitter;

namespace vail::app {

/// One or two views of the same diagram. A second view is pulled out of a handle at the end of either scroll bar.
class SplitView : public QWidget {
    Q_OBJECT

public:
    explicit SplitView(OneLineScene* scene, QWidget* parent = nullptr);

    /// The view that commands act on: the one last used.
    [[nodiscard]] OneLineView* active() const { return active_; }
    [[nodiscard]] const std::vector<OneLineView*>& views() const { return views_; }
    [[nodiscard]] bool is_split() const { return views_.size() > 1; }

    /// Open the second view (Horizontal = side by side), or rearrange the two that are open.
    void split(Qt::Orientation orientation);
    /// Go back to one view, keeping the given one, or else the active one.
    void unsplit(OneLineView* keep = nullptr);

    // Used by the pull-out handles; `at` is measured along the split, from the near edge.
    void pull(Qt::Orientation orientation, int at);
    void release();

signals:
    void context_menu_requested(vail::app::OneLineView* view, const QPoint& at);
    void pointer_moved(const QPointF& scene_position);
    void split_changed();

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    OneLineView* add_view();
    void set_active(OneLineView* view);
    void update_frames();

    OneLineScene* scene_;
    QSplitter* splitter_;
    std::vector<OneLineView*> views_;
    OneLineView* active_{nullptr};
    std::vector<QWidget*> handles_;
};

} // namespace vail::app
