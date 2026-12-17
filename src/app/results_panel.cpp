#include "results_panel.hpp"

#include "theme.hpp"

#include <QApplication>
#include <QClipboard>
#include <QFileDialog>
#include <QGraphicsPixmapItem>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QMessageBox>
#include <QPainter>
#include <QPushButton>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSortFilterProxyModel>
#include <QTabBar>
#include <QTabWidget>
#include <QTableView>
#include <QToolButton>
#include <QVBoxLayout>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace vail::app {

namespace {

constexpr qreal kMostZoom = 8.0;
constexpr int kValue = Qt::UserRole; // for sorting

void write_file(const QString& path, const QByteArray& bytes) {
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit()) {
        throw std::runtime_error(file.errorString().toStdString());
    }
}

/// Short enough to read in a column. The full value is in the tooltip, the clipboard and saved files.
QString short_text(double v) {
    if (v == std::floor(v) && std::abs(v) < 1e15) return QString::number(v, 'f', 0);
    return std::abs(v) < 1000.0 ? QString::number(v, 'g', 5) : QString::number(v, 'f', 1);
}

/// A picture that stays clear when it is drawn much smaller than it is, which Qt's own scaling while drawing does not manage.
class Picture : public QGraphicsPixmapItem {
public:
    explicit Picture(const QPixmap& pixmap) : QGraphicsPixmapItem(pixmap) { setTransformationMode(Qt::SmoothTransformation); }

    void paint(QPainter* painter, const QStyleOptionGraphicsItem* option, QWidget* widget) override {
        const qreal ratio = painter->device()->devicePixelRatioF();
        const qreal scale = painter->worldTransform().m11() * ratio;
        if (scale >= 1.0) {
            QGraphicsPixmapItem::paint(painter, option, widget);
            return;
        }
        const QSize size = (QSizeF(pixmap().size()) * scale).toSize().expandedTo({1, 1});
        if (small_.size() != size) small_ = pixmap().scaled(size, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
        small_.setDevicePixelRatio(ratio);
        // Whole pixels, or it would be blurred again.
        const QPointF at = painter->worldTransform().map(QPointF(0, 0)) * ratio;
        painter->save();
        painter->resetTransform();
        painter->drawPixmap(QPointF(std::round(at.x()), std::round(at.y())) / ratio, small_);
        painter->restore();
    }

private:
    QPixmap small_;
};

/// Empty cells stay at the bottom, whichever way the rest is sorted.
class Order : public QSortFilterProxyModel {
public:
    using QSortFilterProxyModel::QSortFilterProxyModel;

protected:
    bool lessThan(const QModelIndex& a, const QModelIndex& b) const override {
        const QVariant x = a.data(kValue);
        const QVariant y = b.data(kValue);
        if (x.isNull() || y.isNull()) return x.isNull() != y.isNull() && y.isNull() == (sortOrder() == Qt::AscendingOrder);
        const bool x_text = x.typeId() == QMetaType::QString;
        const bool y_text = y.typeId() == QMetaType::QString;
        if (x_text != y_text) return y_text;
        return x_text ? QString::localeAwareCompare(x.toString(), y.toString()) < 0 : x.toDouble() < y.toDouble();
    }
};

} // namespace

void save_csv(const QString& path, const QList<QStringList>& rows) {
    static const QRegularExpression special("[,\"\r\n]");
    QString out;
    for (QStringList row : rows) {
        for (QString& text : row) {
            if (text.contains(special)) text = '"' + text.replace("\"", "\"\"") + '"';
        }
        out += row.join(',') + "\r\n";
    }
    write_file(path, "\xEF\xBB\xBF" + out.toUtf8()); // the mark at the start makes Excel read it as UTF-8
}

// --- Plots -----------------------------------------------------------------

PlotView::PlotView(QWidget* parent) : QGraphicsView(parent) {
    setScene(new QGraphicsScene(this));
    setFrameShape(QFrame::NoFrame);
    setDragMode(ScrollHandDrag);
    setTransformationAnchor(AnchorUnderMouse);
    setRenderHint(QPainter::SmoothPixmapTransform);
    const auto recolor = [this] { setBackgroundBrush(ThemeManager::instance().current().window); };
    recolor();
    connect(&ThemeManager::instance(), &ThemeManager::changed, this, recolor);
}

void PlotView::set_picture(const QByteArray& png, const QByteArray& svg) {
    QPixmap picture;
    if (!picture.loadFromData(png, "PNG")) throw std::runtime_error("The figure could not be read.");
    png_ = png;
    svg_ = svg;
    picture_ = picture;
    picture_.setDevicePixelRatio(1.0);
    scene()->clear();
    scene()->addItem(new Picture(picture_));
    scene()->setSceneRect(picture_.rect());
    fit();
}

void PlotView::fit() {
    fitted_ = true;
    if (!picture_.isNull()) fitInView(sceneRect(), Qt::KeepAspectRatio);
}

void PlotView::zoom_by(qreal factor) {
    const qreal smallest = std::min(viewport()->width() / sceneRect().width(), viewport()->height() / sceneRect().height());
    const qreal now = transform().m11();
    if (now * factor <= smallest) {
        fit();
        return;
    }
    const qreal to = std::min(now * factor, kMostZoom);
    fitted_ = false;
    scale(to / now, to / now);
}

void PlotView::resizeEvent(QResizeEvent* event) {
    QGraphicsView::resizeEvent(event);
    if (fitted_) fit();
}

void PlotView::wheelEvent(QWheelEvent* event) {
    if (event->angleDelta().y() != 0) zoom_by(std::pow(1.0015, event->angleDelta().y()));
    event->accept();
}

void PlotView::mouseDoubleClickEvent(QMouseEvent*) { fit(); }

void PlotView::save(const QString& path) const { write_file(path, path.endsWith(".svg", Qt::CaseInsensitive) ? svg_ : png_); }

// --- Tables ----------------------------------------------------------------

ResultModel::ResultModel(const QStringList& columns, const QJsonArray& rows, QObject* parent) : QAbstractTableModel(parent), columns_(columns) {
    rows_.reserve(static_cast<std::size_t>(rows.size()));
    for (const QJsonValue& row : rows) {
        const QJsonArray cells = row.toArray();
        auto& out = rows_.emplace_back(static_cast<std::size_t>(columns.size()));
        for (qsizetype i = 0; i < std::min(cells.size(), columns.size()); ++i) {
            const QJsonValue& v = cells[i];
            if (!v.isNull()) out[static_cast<std::size_t>(i)] = v.isDouble() ? QVariant(v.toDouble()) : v.isBool() ? QVariant(v.toBool()) : QVariant(v.toString());
        }
    }
}

int ResultModel::rowCount(const QModelIndex& parent) const { return parent.isValid() ? 0 : static_cast<int>(rows_.size()); }
int ResultModel::columnCount(const QModelIndex& parent) const { return parent.isValid() ? 0 : static_cast<int>(columns_.size()); }

QString ResultModel::full_text(int row, int column) const {
    const QVariant& v = rows_[static_cast<std::size_t>(row)][static_cast<std::size_t>(column)];
    if (v.typeId() == QMetaType::Double) return QString::number(v.toDouble(), 'g', QLocale::FloatingPointShortest);
    return v.toString();
}

QVariant ResultModel::data(const QModelIndex& index, int role) const {
    const QVariant& v = rows_[static_cast<std::size_t>(index.row())][static_cast<std::size_t>(index.column())];
    const bool number = v.typeId() == QMetaType::Double;
    switch (role) {
        case kValue: return v;
        case Qt::DisplayRole: return number ? short_text(v.toDouble()) : v.toString();
        case Qt::ToolTipRole: return full_text(index.row(), index.column());
        case Qt::TextAlignmentRole: return QVariant(Qt::AlignVCenter | (number ? Qt::AlignRight : Qt::AlignLeft));
        default: return {};
    }
}

QVariant ResultModel::headerData(int section, Qt::Orientation orientation, int role) const {
    if (role != Qt::DisplayRole) return {};
    return orientation == Qt::Horizontal ? QVariant(columns_[section]) : QVariant(section + 1);
}

TableView::TableView(QWidget* parent) : QWidget(parent), view_(new QTableView), count_(new QLabel), order_(new Order(this)) {
    order_->setSortRole(kValue);
    order_->setFilterKeyColumn(-1);
    order_->setFilterCaseSensitivity(Qt::CaseInsensitive);
    view_->setModel(order_);
    view_->setFrameShape(QFrame::NoFrame);
    view_->setShowGrid(false);
    view_->setAlternatingRowColors(true);
    view_->setWordWrap(false);
    view_->verticalHeader()->hide();
    view_->verticalHeader()->setDefaultSectionSize(view_->fontMetrics().height() + 8);
    view_->horizontalHeader()->setHighlightSections(false);
    view_->setHorizontalScrollMode(QAbstractItemView::ScrollPerPixel);
    view_->installEventFilter(this);
    auto* filter = new QLineEdit;
    filter->setPlaceholderText(tr("Filter rows"));
    filter->setClearButtonEnabled(true);
    connect(filter, &QLineEdit::textChanged, this, &TableView::set_filter);
    count_->setProperty("role", "muted");
    auto* row = new QHBoxLayout;
    row->setContentsMargins(8, 6, 8, 6);
    row->addWidget(filter, 1);
    row->addWidget(count_);
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    layout->addLayout(row);
    layout->addWidget(view_, 1);
}

void TableView::set_table(const QStringList& columns, const QJsonArray& rows) {
    view_->setSortingEnabled(false);
    auto* old = model_;
    model_ = new ResultModel(columns, rows, this);
    order_->setSourceModel(model_);
    delete old;
    order_->sort(-1); // the order the script gave, until a heading is clicked
    view_->horizontalHeader()->setSortIndicator(-1, Qt::AscendingOrder);
    view_->setSortingEnabled(true);
    view_->resizeColumnsToContents();
    update_count();
}

void TableView::set_filter(const QString& text) {
    order_->setFilterFixedString(text);
    update_count();
}

int TableView::rows_shown() const { return order_->rowCount(); }

void TableView::update_count() {
    const int all = model_ ? model_->rowCount() : 0;
    count_->setText(rows_shown() == all ? (all == 1 ? tr("1 row") : tr("%1 rows").arg(all)) : tr("%1 of %2 rows").arg(rows_shown()).arg(all));
}

QString TableView::copied_text() const {
    QModelIndexList cells = view_->selectionModel()->selectedIndexes();
    QList<int> rows;
    QList<int> columns;
    if (cells.size() > 1) {
        for (const QModelIndex& i : cells) {
            rows << i.row();
            columns << i.column();
        }
        for (QList<int>* list : {&rows, &columns}) {
            std::sort(list->begin(), list->end());
            list->erase(std::unique(list->begin(), list->end()), list->end());
        }
    } else {
        for (int r = 0; r < order_->rowCount(); ++r) rows << r;
        for (int c = 0; c < order_->columnCount(); ++c) columns << c;
    }
    QStringList lines;
    QStringList head;
    for (const int c : columns) head << order_->headerData(c, Qt::Horizontal).toString();
    lines << head.join('\t');
    for (const int r : rows) {
        QStringList line;
        for (const int c : columns) line << model_->full_text(order_->mapToSource(order_->index(r, c)).row(), c).replace(QRegularExpression("[\t\r\n]+"), " ");
        lines << line.join('\t');
    }
    return lines.join('\n') + '\n';
}

void TableView::save(const QString& path) const {
    QList<QStringList> rows;
    for (int r = -1; r < order_->rowCount(); ++r) {
        QStringList line;
        for (int c = 0; c < order_->columnCount(); ++c) {
            line << (r < 0 ? order_->headerData(c, Qt::Horizontal).toString() : model_->full_text(order_->mapToSource(order_->index(r, c)).row(), c));
        }
        rows << line;
    }
    save_csv(path, rows);
}

bool TableView::eventFilter(QObject* watched, QEvent* event) {
    if (event->type() == QEvent::ShortcutOverride || event->type() == QEvent::KeyPress) {
        if (static_cast<QKeyEvent*>(event)->matches(QKeySequence::Copy)) {
            event->accept();
            if (event->type() == QEvent::KeyPress) QApplication::clipboard()->setText(copied_text());
            return true;
        }
    }
    return QWidget::eventFilter(watched, event);
}

// --- Both ------------------------------------------------------------------

ResultsPanel::ResultsPanel(QWidget* parent) : QWidget(parent), tabs_(new QTabWidget), empty_(new QLabel) {
    tabs_->setDocumentMode(true);
    tabs_->setTabsClosable(true);
    tabs_->setMovable(true);
    tabs_->setElideMode(Qt::ElideNone); // long names are cut below
    tabs_->tabBar()->setExpanding(false);
    tabs_->hide();
    empty_->setText(tr("Plots and tables from scripts appear here. Try study.power_flow().plot() or vail.view.show(study.buses.table())."));
    empty_->setWordWrap(true);
    empty_->setProperty("role", "muted");
    empty_->setContentsMargins(12, 12, 12, 12);
    empty_->setAlignment(Qt::AlignTop | Qt::AlignLeft);
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(empty_);
    layout->addWidget(tabs_);
    connect(tabs_, &QTabWidget::tabCloseRequested, this, [this](int i) {
        QWidget* page = tabs_->widget(i);
        tabs_->removeTab(i);
        page->deleteLater();
        tabs_->setVisible(tabs_->count() > 0);
        empty_->setVisible(tabs_->count() == 0);
    });
}

QStringList ResultsPanel::names() const {
    QStringList all;
    for (int i = 0; i < tabs_->count(); ++i) all << tabs_->widget(i)->property("name").toString();
    return all;
}

QWidget* ResultsPanel::current() const {
    QWidget* page = tabs_->currentWidget();
    if (!page) return nullptr;
    if (auto* plot = page->findChild<PlotView*>()) return plot;
    return page->findChild<TableView*>();
}

template <typename View>
View* ResultsPanel::view_for(const QString& name) {
    for (int i = 0; i < tabs_->count(); ++i) {
        QWidget* page = tabs_->widget(i);
        if (page->property("name").toString() != name || page->property("run").toInt() == run_) continue;
        if (auto* view = page->findChild<View*>()) {
            page->setProperty("run", run_);
            tabs_->setCurrentIndex(i);
            return view;
        }
    }
    auto* page = new QWidget;
    page->setProperty("name", name);
    page->setProperty("run", run_);
    auto* view = new View;
    auto* buttons = new QHBoxLayout;
    buttons->setContentsMargins(8, 6, 8, 6);
    const auto add = [&](const QString& text, const QString& tip, auto slot) {
        auto* b = new QPushButton(text);
        b->setToolTip(tip);
        connect(b, &QPushButton::clicked, view, slot);
        buttons->addWidget(b);
    };
    if constexpr (std::is_same_v<View, PlotView>) {
        const auto icon = [&](const QString& image, const QString& tip, auto slot) {
            auto* b = new QToolButton;
            b->setAutoRaise(true);
            b->setToolTip(tip);
            const auto draw = [b, image] { b->setIcon(themed_icon(image)); };
            draw();
            connect(&ThemeManager::instance(), &ThemeManager::changed, b, draw);
            connect(b, &QToolButton::clicked, view, slot);
            buttons->addWidget(b);
        };
        icon("zoom_in", tr("Zoom in (mouse wheel)"), [view] { view->zoom_by(1.25); });
        icon("zoom_out", tr("Zoom out (mouse wheel)"), [view] { view->zoom_by(0.8); });
        icon("zoom_fit", tr("Show all of it (double click)"), [view] { view->fit(); });
        buttons->addStretch(1);
        add(tr("Copy"), tr("Copy the picture"), [view] { QApplication::clipboard()->setPixmap(view->picture()); });
    } else {
        buttons->addStretch(1);
        add(tr("Copy"), tr("Copy the selected cells, or the whole table, to paste into Excel"), [view] { QApplication::clipboard()->setText(view->copied_text()); });
    }
    add(tr("Save..."), {}, [this, page] { save_as(page); });
    auto* layout = new QVBoxLayout(page);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    layout->addLayout(buttons);
    layout->addWidget(view, 1);
    const QString label = QString(name).replace("&", "&&");
    const int i = tabs_->addTab(page, label.size() > 28 ? label.left(27) + QChar(0x2026) : label);
    tabs_->setTabToolTip(i, name);
    tabs_->show();
    empty_->hide();
    tabs_->setCurrentIndex(i);
    return view;
}

void ResultsPanel::show_plot(const QString& name, const QByteArray& png, const QByteArray& svg) { view_for<PlotView>(name)->set_picture(png, svg); }

void ResultsPanel::show_table(const QString& name, const QStringList& columns, const QJsonArray& rows) {
    view_for<TableView>(name)->set_table(columns, rows);
}

void ResultsPanel::save_as(QWidget* page) {
    const auto* plot = page->findChild<PlotView*>();
    QString name = page->property("name").toString().replace(QRegularExpression("[<>:\"/\\\\|?*]+"), " ").simplified();
    while (name.endsWith('.')) name.chop(1);
    const QString path = QFileDialog::getSaveFileName(this, plot ? tr("Save Plot") : tr("Save Table"), name + (plot ? ".png" : ".csv"),
                                                      plot ? tr("Picture (*.png);;Drawing that scales (*.svg)") : tr("CSV file (*.csv)"));
    if (path.isEmpty()) return;
    try {
        if (plot) plot->save(path);
        else page->findChild<TableView*>()->save(path);
    } catch (const std::exception& e) {
        QMessageBox::warning(this, tr("Save"), tr("It was not saved.\n\n%1").arg(QString::fromUtf8(e.what())));
    }
}

} // namespace vail::app
