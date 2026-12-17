#pragma once

#include <QAbstractTableModel>
#include <QGraphicsView>
#include <QJsonArray>
#include <QWidget>

#include <vector>

class QLabel;
class QSortFilterProxyModel;
class QTableView;
class QTabWidget;

namespace vail::app {

/// Save rows as a table that Excel opens. Throws std::runtime_error.
void save_csv(const QString& path, const QList<QStringList>& rows);

/// A figure from a script. The wheel zooms, dragging moves, and a double click shows all of it.
class PlotView : public QGraphicsView {
    Q_OBJECT

public:
    explicit PlotView(QWidget* parent = nullptr);
    void set_picture(const QByteArray& png, const QByteArray& svg);
    void zoom_by(qreal factor);
    void fit();
    [[nodiscard]] const QPixmap& picture() const { return picture_; }
    [[nodiscard]] bool fitted() const { return fitted_; }
    /// Save as PNG or SVG, by the ending of the name. Throws std::runtime_error.
    void save(const QString& path) const;

protected:
    void resizeEvent(QResizeEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    void mouseDoubleClickEvent(QMouseEvent* event) override;

private:
    QPixmap picture_;
    QByteArray png_;
    QByteArray svg_;
    bool fitted_{true}; // follows the size of the view until the user zooms
};

/// The contents of a table from a script.
class ResultModel : public QAbstractTableModel {
    Q_OBJECT

public:
    /// `rows` is an array of arrays of numbers, texts, true or false, and null.
    ResultModel(const QStringList& columns, const QJsonArray& rows, QObject* parent = nullptr);

    [[nodiscard]] int rowCount(const QModelIndex& parent = {}) const override;
    [[nodiscard]] int columnCount(const QModelIndex& parent = {}) const override;
    [[nodiscard]] QVariant data(const QModelIndex& index, int role) const override;
    [[nodiscard]] QVariant headerData(int section, Qt::Orientation orientation, int role) const override;
    /// A value in full, for files and the clipboard.
    [[nodiscard]] QString full_text(int row, int column) const;

private:
    QStringList columns_;
    std::vector<std::vector<QVariant>> rows_;
};

/// A table from a script: sort by clicking a heading, filter by typing, copy to Excel, save as CSV.
class TableView : public QWidget {
    Q_OBJECT

public:
    explicit TableView(QWidget* parent = nullptr);
    void set_table(const QStringList& columns, const QJsonArray& rows);
    void set_filter(const QString& text);
    [[nodiscard]] int rows_shown() const;
    /// The selected cells, or everything shown, with headings, separated by tabs.
    [[nodiscard]] QString copied_text() const;
    /// Save what is shown, in the order shown. Throws std::runtime_error.
    void save(const QString& path) const;

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    void update_count();

    QTableView* view_;
    QLabel* count_;
    ResultModel* model_{nullptr};
    QSortFilterProxyModel* order_;
};

/// The plots and tables that scripts have made, in tabs.
class ResultsPanel : public QWidget {
    Q_OBJECT

public:
    explicit ResultsPanel(QWidget* parent = nullptr);

    /// A script has started. What it shows under a name already in use replaces what an earlier script showed.
    void begin_run() { ++run_; }
    void show_plot(const QString& name, const QByteArray& png, const QByteArray& svg);
    void show_table(const QString& name, const QStringList& columns, const QJsonArray& rows);
    [[nodiscard]] QStringList names() const;
    [[nodiscard]] QWidget* current() const; // a PlotView or a TableView

private:
    template <typename View>
    View* view_for(const QString& name);
    void save_as(QWidget* page);

    QTabWidget* tabs_;
    QLabel* empty_;
    int run_{0};
};

} // namespace vail::app
