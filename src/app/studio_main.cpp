#include <vale/compute/gpu_backend.hpp>
#include <vale/compute/sparse_solver.hpp>
#include <vale/core/benchmarks.hpp>
#include <vale/core/network.hpp>
#include <vale/core/schematic_layout.hpp>
#include <vale/core/units.hpp>
#include <vale/io/model_io.hpp>
#include <vale/powerflow/power_flow_solver.hpp>
#include <vale/protection/stepped_event.hpp>
#include <vale/shortcircuit/breaker_duty.hpp>
#include <vale/shortcircuit/short_circuit_solver.hpp>

#include <QAbstractSpinBox>
#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QContextMenuEvent>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDockWidget>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFont>
#include <QFormLayout>
#include <QFrame>
#include <QGraphicsItem>
#include <QGraphicsScene>
#include <QGraphicsSceneContextMenuEvent>
#include <QGraphicsSceneMouseEvent>
#include <QGraphicsView>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QKeyEvent>
#include <QKeySequence>
#include <QLabel>
#include <QLineEdit>
#include <QMainWindow>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QPainter>
#include <QPainterPath>
#include <QPalette>
#include <QPushButton>
#include <QResizeEvent>
#include <QSlider>
#include <QSplitter>
#include <QStatusBar>
#include <QStyleFactory>
#include <QTabWidget>
#include <QTableWidget>
#include <QTimer>
#include <QToolBar>
#include <QVBoxLayout>
#include <QWheelEvent>
#include <QWidget>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <fstream>
#include <functional>
#include <iomanip>
#include <iostream>
#include <map>
#include <sstream>
#include <string>
#include <unordered_map>
#include <vector>

namespace vale::studio {

static QString fmt_num(double v, int decimals = 2) {
    return QString::number(v, 'f', decimals);
}

static QString fmt_phasor(const Complex& c, int mag_dec = 2, int ang_dec = 1) {
    return QString("%1 ∠ %2°")
        .arg(std::abs(c), 0, 'f', mag_dec)
        .arg(angle_deg(c), 0, 'f', ang_dec);
}

static QColor kv_class_color(double kv) {
    if (kv >= 200.0) return QColor(0xf5, 0x9e, 0x0b); // 230+ kV Amber
    if (kv >= 100.0) return QColor(0x38, 0xbd, 0xf8); // 115-161 kV Sky Blue
    if (kv >= 45.0)  return QColor(0xa8, 0x55, 0xf7); // 69 kV Violet
    return QColor(0x10, 0xb9, 0x81);                  // <=34.5 kV Emerald
}

// ============================================================================
// Global Dark Engineering Theme & Stylesheet (Strict Design Guideline Tokens)
// ============================================================================
static void apply_engineering_theme(QApplication& app) {
    app.setStyle(QStyleFactory::create("Fusion"));

    QPalette dark;
    dark.setColor(QPalette::Window, QColor(0x25, 0x25, 0x26));
    dark.setColor(QPalette::WindowText, QColor(0xe2, 0xe8, 0xf0));
    dark.setColor(QPalette::Base, QColor(0x1e, 0x1e, 0x1e));
    dark.setColor(QPalette::AlternateBase, QColor(0x25, 0x25, 0x26));
    dark.setColor(QPalette::ToolTipBase, QColor(0x25, 0x25, 0x26));
    dark.setColor(QPalette::ToolTipText, QColor(0xe2, 0xe8, 0xf0));
    dark.setColor(QPalette::Text, QColor(0xe2, 0xe8, 0xf0));
    dark.setColor(QPalette::Button, QColor(0x2d, 0x2d, 0x30));
    dark.setColor(QPalette::ButtonText, QColor(0xe2, 0xe8, 0xf0));
    dark.setColor(QPalette::BrightText, QColor(0xf4, 0x43, 0x36));
    dark.setColor(QPalette::Highlight, QColor(0x00, 0x7a, 0xcc));
    dark.setColor(QPalette::HighlightedText, Qt::white);
    app.setPalette(dark);

    const QString qss = R"(
        QMainWindow {
            background-color: #1e1e1e;
        }
        QMainWindow::separator {
            background-color: #3f3f46;
            width: 2px;
            height: 2px;
        }
        QMainWindow::separator:hover {
            background-color: #007acc;
        }
        QMenuBar {
            background-color: #252526;
            color: #e2e8f0;
            border-bottom: 1px solid #3f3f46;
            font-family: "Segoe UI";
            font-size: 9pt;
            padding: 2px 4px;
        }
        QMenuBar::item {
            background: transparent;
            padding: 4px 8px;
        }
        QMenuBar::item:selected {
            background-color: #094771;
            color: #ffffff;
        }
        QMenu {
            background-color: #252526;
            color: #e2e8f0;
            border: 1px solid #3f3f46;
            font-family: "Segoe UI";
            font-size: 9pt;
        }
        QMenu::item {
            padding: 5px 24px 5px 24px;
        }
        QMenu::item:selected {
            background-color: #094771;
            color: #ffffff;
        }
        QMenu::separator {
            height: 1px;
            background: #3f3f46;
            margin: 3px 6px;
        }
        QToolBar {
            background-color: #252526;
            border-bottom: 1px solid #3f3f46;
            spacing: 5px;
            padding: 4px 8px;
        }
        QDockWidget {
            color: #e2e8f0;
            font-family: "Segoe UI";
            font-size: 9pt;
            font-weight: bold;
            titlebar-close-icon: url(none);
            titlebar-normal-icon: url(none);
        }
        QDockWidget::title {
            background-color: #2d2d30;
            border-top: 1px solid #3f3f46;
            border-bottom: 1px solid #3f3f46;
            padding: 5px 8px;
            text-align: left;
        }
        QTabWidget::pane {
            border: 1px solid #3f3f46;
            background-color: #1e1e1e;
        }
        QTabBar::tab {
            background-color: #2d2d30;
            color: #94a3b8;
            border: 1px solid #3f3f46;
            border-bottom: none;
            padding: 5px 12px;
            font-family: "Segoe UI";
            font-size: 8.5pt;
            font-weight: bold;
        }
        QTabBar::tab:selected {
            background-color: #1e1e1e;
            color: #ffffff;
            border-top: 2px solid #007acc;
        }
        QTabBar::tab:hover:!selected {
            background-color: #333337;
            color: #e2e8f0;
        }
        QTableWidget {
            background-color: #1e1e1e;
            alternate-background-color: #252526;
            color: #e2e8f0;
            gridline-color: #333337;
            border: 1px solid #3f3f46;
            selection-background-color: #094771;
            selection-color: #ffffff;
        }
        QHeaderView::section {
            background-color: #2d2d30;
            color: #cccccc;
            border: none;
            border-right: 1px solid #3f3f46;
            border-bottom: 1px solid #3f3f46;
            padding: 4px 6px;
            font-family: "Segoe UI";
            font-size: 8.5pt;
            font-weight: bold;
        }
        QComboBox, QLineEdit, QSpinBox, QDoubleSpinBox {
            background-color: #1e1e1e;
            color: #e2e8f0;
            border: 1px solid #3f3f46;
            padding: 3px 6px;
            font-family: "Segoe UI";
            font-size: 8.5pt;
            min-height: 20px;
        }
        QSpinBox, QDoubleSpinBox, QLineEdit {
            font-family: "Consolas";
        }
        QComboBox:focus, QLineEdit:focus, QSpinBox:focus, QDoubleSpinBox:focus,
        QComboBox:hover, QLineEdit:hover, QSpinBox:hover, QDoubleSpinBox:hover {
            border: 1px solid #007acc;
        }
        QComboBox::drop-down {
            border-left: 1px solid #3f3f46;
            width: 18px;
            background-color: #2d2d30;
        }
        QComboBox QAbstractItemView {
            background-color: #252526;
            color: #e2e8f0;
            border: 1px solid #3f3f46;
            selection-background-color: #094771;
            selection-color: #ffffff;
        }
        QPushButton {
            background-color: #2d2d30;
            color: #e2e8f0;
            border: 1px solid #3f3f46;
            padding: 4px 10px;
            font-family: "Segoe UI";
            font-size: 8.5pt;
            font-weight: bold;
            min-height: 20px;
        }
        QPushButton:hover {
            background-color: #37373d;
            border: 1px solid #007acc;
        }
        QPushButton:pressed {
            background-color: #094771;
            color: #ffffff;
        }
        QPushButton[accent="primary"] {
            background-color: #0e639c;
            border: 1px solid #007acc;
            color: #ffffff;
        }
        QPushButton[accent="primary"]:hover {
            background-color: #1177bb;
        }
        QSlider::groove:horizontal {
            border: 1px solid #3f3f46;
            height: 4px;
            background: #1e1e1e;
        }
        QSlider::sub-page:horizontal {
            background: #007acc;
        }
        QSlider::handle:horizontal {
            background: #e2e8f0;
            border: 1px solid #007acc;
            width: 10px;
            margin-top: -4px;
            margin-bottom: -4px;
        }
        QCheckBox {
            color: #cccccc;
            font-family: "Segoe UI";
            font-size: 8.5pt;
            spacing: 6px;
        }
        QCheckBox::indicator {
            width: 13px;
            height: 13px;
            background-color: #1e1e1e;
            border: 1px solid #3f3f46;
        }
        QCheckBox::indicator:checked {
            background-color: #007acc;
            border: 1px solid #007acc;
        }
        QStatusBar {
            background-color: #252526;
            color: #cccccc;
            border-top: 1px solid #3f3f46;
            font-family: "Consolas";
            font-size: 8.5pt;
        }
        QScrollBar:vertical {
            background: #1e1e1e;
            width: 10px;
            margin: 0px;
        }
        QScrollBar::handle:vertical {
            background: #3f3f46;
            min-height: 20px;
        }
        QScrollBar::handle:vertical:hover {
            background: #52525b;
        }
        QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical {
            height: 0px;
        }
        QScrollBar:horizontal {
            background: #1e1e1e;
            height: 10px;
            margin: 0px;
        }
        QScrollBar::handle:horizontal {
            background: #3f3f46;
            min-width: 20px;
        }
        QScrollBar::handle:horizontal:hover {
            background: #52525b;
        }
        QScrollBar::add-line:horizontal, QScrollBar::sub-line:horizontal {
            width: 0px;
        }
    )";
    app.setStyleSheet(qss);
}

// ============================================================================
// 1. Non-Invasive Top Study Advisory Banner (Design Guideline Section 3.4)
// ============================================================================
class StudyAdvisoryBanner : public QFrame {
public:
    std::function<void()> on_inspect_clicked;

    explicit StudyAdvisoryBanner(QWidget* parent = nullptr) : QFrame(parent) {
        setObjectName("StudyAdvisoryBanner");
        setStyleSheet(
            "#StudyAdvisoryBanner { background-color: #252526; border-bottom: 1px solid #3f3f46; }");

        QHBoxLayout* layout = new QHBoxLayout(this);
        layout->setContentsMargins(10, 4, 10, 4);
        layout->setSpacing(10);

        badge_lbl_ = new QLabel("[NOTICE]", this);
        badge_lbl_->setFont(QFont("Consolas", 8, QFont::Bold));
        badge_lbl_->setStyleSheet(
            "QLabel { background-color: #094771; color: #ffffff; padding: 2px 6px; border: 1px solid #007acc; }");
        layout->addWidget(badge_lbl_);

        msg_lbl_ = new QLabel(this);
        msg_lbl_->setFont(QFont("Segoe UI", 8));
        msg_lbl_->setStyleSheet("QLabel { color: #e2e8f0; }");
        layout->addWidget(msg_lbl_, 1);

        QPushButton* action_btn = new QPushButton("Open Relay Inspector (F4)", this);
        action_btn->setCursor(Qt::PointingHandCursor);
        connect(action_btn, &QPushButton::clicked, this, [this]() {
            if (on_inspect_clicked) on_inspect_clicked();
        });
        layout->addWidget(action_btn);

        suppress_cb_ = new QCheckBox("Don't show again", this);
        suppress_cb_->setCursor(Qt::PointingHandCursor);
        layout->addWidget(suppress_cb_);

        QPushButton* close_btn = new QPushButton("x", this);
        close_btn->setFixedSize(22, 20);
        close_btn->setCursor(Qt::PointingHandCursor);
        close_btn->setToolTip("Dismiss advisory banner");
        connect(close_btn, &QPushButton::clicked, this, [this]() {
            if (suppress_cb_->isChecked()) {
                suppressed_ = true;
            }
            hide();
        });
        layout->addWidget(close_btn);
    }

    void update_banner(const QString& severity, const QString& text, bool is_warning) {
        if (suppressed_) return;
        badge_lbl_->setText(severity);
        if (is_warning) {
            badge_lbl_->setStyleSheet(
                "QLabel { background-color: #7c2d12; color: #ffedd5; padding: 2px 6px; border: 1px solid #ff9800; }");
        } else {
            badge_lbl_->setStyleSheet(
                "QLabel { background-color: #094771; color: #ffffff; padding: 2px 6px; border: 1px solid #007acc; }");
        }
        msg_lbl_->setText(text);
        show();
    }

private:
    QLabel* badge_lbl_{nullptr};
    QLabel* msg_lbl_{nullptr};
    QCheckBox* suppress_cb_{nullptr};
    bool suppressed_{false};
};

// ============================================================================
// 2. Custom R-X Impedance Plane Widget (Distance 21P/21G Mho & Apparent Z)
// ============================================================================
class RxMhoWidget : public QWidget {
public:
    explicit RxMhoWidget(QWidget* parent = nullptr) : QWidget(parent) {
        setMinimumSize(340, 260);
    }

    void update_loci(
        Complex z_line_ohms,
        double z1_reach_ohms,
        double z2_reach_ohms,
        double z3_reach_ohms,
        double mta_deg,
        Complex z_app_from_ohms,
        Complex z_app_to_ohms,
        const QString& from_label,
        const QString& to_label,
        bool show_apparent) {
        z_line_ = z_line_ohms;
        z1_reach_ = z1_reach_ohms;
        z2_reach_ = z2_reach_ohms;
        z3_reach_ = z3_reach_ohms;
        mta_rad_ = mta_deg * (kPi / 180.0);
        z_app_from_ = z_app_from_ohms;
        z_app_to_ = z_app_to_ohms;
        from_label_ = from_label;
        to_label_ = to_label;
        show_app_ = show_apparent;
        update();
    }

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);

        const QRectF full = rect();
        p.fillRect(full, QColor(0x1e, 0x1e, 0x1e));

        const QRectF hdr(0, 0, full.width(), 24);
        p.fillRect(hdr, QColor(0x2d, 0x2d, 0x30));
        p.setPen(QColor(0x3f, 0x3f, 0x46));
        p.drawLine(0, 24, static_cast<int>(full.width()), 24);

        p.setPen(QColor(0xe2, 0xe8, 0xf0));
        p.setFont(QFont("Segoe UI", 8, QFont::Bold));
        p.drawText(hdr.adjusted(8, 0, -8, 0), Qt::AlignVCenter | Qt::AlignLeft,
                   "DISTANCE 21P / 21G R-X IMPEDANCE PLANE (PRIMARY OHMS)");

        const double pad_l = 46.0, pad_r = 16.0, pad_t = 34.0, pad_b = 30.0;
        const QRectF plot(pad_l, pad_t, full.width() - pad_l - pad_r, full.height() - pad_t - pad_b);
        if (plot.width() <= 20 || plot.height() <= 20) return;

        p.fillRect(plot, QColor(0x18, 0x18, 0x1b));
        p.setPen(QPen(QColor(0x3f, 0x3f, 0x46), 1.0));
        p.drawRect(plot);

        const double max_z = std::max(28.0, z3_reach_ * 1.15);
        const double r_min = -0.35 * max_z, r_max = 0.85 * max_z;
        const double x_min = -0.20 * max_z, x_max = 1.00 * max_z;

        auto to_screen = [&](double r, double x) -> QPointF {
            const double u = (r - r_min) / (r_max - r_min);
            const double v = (x - x_min) / (x_max - x_min);
            return QPointF(plot.left() + u * plot.width(), plot.bottom() - v * plot.height());
        };

        p.save();
        p.setClipRect(plot);

        p.setFont(QFont("Consolas", 7));
        for (int g = -20; g <= 40; g += 10) {
            const QPointF pv = to_screen(g, 0);
            p.setPen(QPen(g == 0 ? QColor(0x52, 0x52, 0x5b) : QColor(0x27, 0x27, 0x2a), g == 0 ? 1.3 : 1.0));
            p.drawLine(QPointF(pv.x(), plot.top()), QPointF(pv.x(), plot.bottom()));

            const QPointF ph = to_screen(0, g);
            p.drawLine(QPointF(plot.left(), ph.y()), QPointF(plot.right(), ph.y()));
        }

        auto draw_mho = [&](double reach, const QColor& stroke, const QColor& fill, Qt::PenStyle style) {
            if (reach <= 0.1) return;
            QPolygonF poly;
            const double cx = 0.5 * reach * std::cos(mta_rad_);
            const double cy = 0.5 * reach * std::sin(mta_rad_);
            const double rad = 0.5 * reach;
            for (int i = 0; i <= 72; ++i) {
                const double th = (2.0 * kPi * i) / 72.0;
                poly << to_screen(cx + rad * std::cos(th), cy + rad * std::sin(th));
            }
            p.setPen(QPen(stroke, 1.6, style));
            p.setBrush(fill);
            p.drawPolygon(poly);
        };

        draw_mho(z3_reach_, QColor(0x64, 0x74, 0x8b), QColor(0x64, 0x74, 0x8b, 18), Qt::DashLine);
        draw_mho(z2_reach_, QColor(0xf5, 0x9e, 0x0b), QColor(0xf5, 0x9e, 0x0b, 26), Qt::DashLine);
        draw_mho(z1_reach_, QColor(0x10, 0xb9, 0x81), QColor(0x10, 0xb9, 0x81, 38), Qt::SolidLine);

        const QPointF p0 = to_screen(0.0, 0.0);
        const QPointF p_line = to_screen(z_line_.real(), z_line_.imag());
        p.setPen(QPen(QColor(0xe2, 0xe8, 0xf0), 2.2));
        p.drawLine(p0, p_line);
        p.setBrush(QColor(0xe2, 0xe8, 0xf0));
        p.drawEllipse(p_line, 3.5, 3.5);

        if (show_app_) {
            if (std::abs(z_app_from_) < 250.0) {
                const QPointF pf = to_screen(z_app_from_.real(), z_app_from_.imag());
                p.setPen(QPen(QColor(0x38, 0xbd, 0xf8), 1.4, Qt::DotLine));
                p.drawLine(p0, pf);
                p.setPen(QPen(Qt::white, 1.2));
                p.setBrush(QColor(0x00, 0x7a, 0xcc));
                p.drawEllipse(pf, 5.5, 5.5);
                p.setPen(QColor(0x38, 0xbd, 0xf8));
                p.setFont(QFont("Consolas", 8, QFont::Bold));
                p.drawText(pf + QPointF(8, -6),
                           QString("%1: %2+j%3")
                               .arg(from_label_)
                               .arg(z_app_from_.real(), 0, 'f', 1)
                               .arg(z_app_from_.imag(), 0, 'f', 1));
            }
            if (std::abs(z_app_to_) < 250.0) {
                const QPointF pt = to_screen(z_app_to_.real(), z_app_to_.imag());
                p.setPen(QPen(Qt::white, 1.2));
                p.setBrush(QColor(0xa8, 0x55, 0xf7));
                p.drawEllipse(pt, 5.0, 5.0);
                p.setPen(QColor(0xd8, 0xb4, 0xfe));
                p.setFont(QFont("Consolas", 8, QFont::Bold));
                p.drawText(pt + QPointF(8, 12),
                           QString("%1: %2+j%3")
                               .arg(to_label_)
                               .arg(z_app_to_.real(), 0, 'f', 1)
                               .arg(z_app_to_.imag(), 0, 'f', 1));
            }
        }

        const QRectF leg(plot.left() + 8, plot.top() + 8, 152, 54);
        p.fillRect(leg, QColor(0x25, 0x25, 0x26, 225));
        p.setPen(QColor(0x3f, 0x3f, 0x46));
        p.drawRect(leg);
        p.setFont(QFont("Consolas", 7.5));
        p.setPen(QColor(0x10, 0xb9, 0x81));
        p.drawText(leg.left() + 6, leg.top() + 14, QString("Z1 Reach: %1 Ohm").arg(z1_reach_, 0, 'f', 1));
        p.setPen(QColor(0xf5, 0x9e, 0x0b));
        p.drawText(leg.left() + 6, leg.top() + 30, QString("Z2 Reach: %1 Ohm").arg(z2_reach_, 0, 'f', 1));
        p.setPen(QColor(0x94, 0xa3, 0xb8));
        p.drawText(leg.left() + 6, leg.top() + 46, QString("Z3 Reach: %1 Ohm").arg(z3_reach_, 0, 'f', 1));

        p.restore();

        p.setPen(QColor(0x94, 0xa3, 0xb8));
        p.setFont(QFont("Segoe UI", 8));
        p.drawText(QRectF(plot.left(), plot.bottom() + 4, plot.width(), 20),
                   Qt::AlignCenter, "Resistance R (Ohms Primary)");
    }

private:
    Complex z_line_{1.82, 15.30};
    double z1_reach_{12.32};
    double z2_reach_{18.49};
    double z3_reach_{33.89};
    double mta_rad_{81.47 * (kPi / 180.0)};
    Complex z_app_from_{1.4, 11.2};
    Complex z_app_to_{0.4, 4.1};
    QString from_label_{"RG1"};
    QString to_label_{"RG2"};
    bool show_app_{true};
};

// ============================================================================
// 3. Custom Log-Log TCC Coordination Plot Widget (50/51/67 Overcurrent)
// ============================================================================
class TccCoordinationWidget : public QWidget {
public:
    explicit TccCoordinationWidget(QWidget* parent = nullptr) : QWidget(parent) {
        setMinimumSize(340, 260);
    }

    void update_settings(
        protection::OvercurrentElement primary_oc,
        protection::OvercurrentElement backup_oc,
        double fault_amps_pri) {
        primary_oc_ = primary_oc;
        backup_oc_ = backup_oc;
        fault_amps_ = fault_amps_pri;
        update();
    }

protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing, true);

        const QRectF full = rect();
        p.fillRect(full, QColor(0x1e, 0x1e, 0x1e));

        const QRectF hdr(0, 0, full.width(), 24);
        p.fillRect(hdr, QColor(0x2d, 0x2d, 0x30));
        p.setPen(QColor(0x3f, 0x3f, 0x46));
        p.drawLine(0, 24, static_cast<int>(full.width()), 24);

        p.setPen(QColor(0xe2, 0xe8, 0xf0));
        p.setFont(QFont("Segoe UI", 8, QFont::Bold));
        p.drawText(hdr.adjusted(8, 0, -8, 0), Qt::AlignVCenter | Qt::AlignLeft,
                   "TIME-CURRENT COORDINATION (TCC LOG-LOG: 100 A - 100 kA)");

        const double pad_l = 46.0, pad_r = 16.0, pad_t = 34.0, pad_b = 30.0;
        const QRectF plot(pad_l, pad_t, full.width() - pad_l - pad_r, full.height() - pad_t - pad_b);
        if (plot.width() <= 20 || plot.height() <= 20) return;

        p.fillRect(plot, QColor(0x18, 0x18, 0x1b));
        p.setPen(QPen(QColor(0x3f, 0x3f, 0x46), 1.0));
        p.drawRect(plot);

        const double log_i_min = 2.0, log_i_max = 5.0;
        const double log_t_min = -2.0, log_t_max = 2.0;

        auto to_screen = [&](double amps, double sec) -> QPointF {
            const double li = std::log10(std::clamp(amps, 100.0, 100000.0));
            const double lt = std::log10(std::clamp(sec, 0.01, 100.0));
            const double u = (li - log_i_min) / (log_i_max - log_i_min);
            const double v = (lt - log_t_min) / (log_t_max - log_t_min);
            return QPointF(plot.left() + u * plot.width(), plot.bottom() - v * plot.height());
        };

        p.save();
        p.setClipRect(plot);

        for (int e = 2; e <= 5; ++e) {
            const double base = std::pow(10.0, e);
            for (int m = 1; m <= 9; ++m) {
                const QPointF pt = to_screen(base * m, 1.0);
                p.setPen(QPen(m == 1 ? QColor(0x3f, 0x3f, 0x46) : QColor(0x25, 0x25, 0x29), 1.0));
                p.drawLine(QPointF(pt.x(), plot.top()), QPointF(pt.x(), plot.bottom()));
            }
        }
        for (int e = -2; e <= 2; ++e) {
            const double base = std::pow(10.0, e);
            for (int m = 1; m <= 9; ++m) {
                const QPointF pt = to_screen(100.0, base * m);
                p.setPen(QPen(m == 1 ? QColor(0x3f, 0x3f, 0x46) : QColor(0x25, 0x25, 0x29), 1.0));
                p.drawLine(QPointF(plot.left(), pt.y()), QPointF(plot.right(), pt.y()));
            }
        }

        const double ct_ratio = 160.0;
        auto eval_oc_sec = [&](const protection::OvercurrentElement& el, double i_pri) -> double {
            const double i_sec = i_pri / ct_ratio;
            const double m = (el.pickup_sec_amps > 0.0) ? (i_sec / el.pickup_sec_amps) : 0.0;
            const auto opt_t = el.compute_curve_time_sec(m);
            return opt_t.value_or(-1.0);
        };

        auto draw_tcc = [&](const protection::OvercurrentElement& oc, double td_scale, const QColor& col) {
            protection::OvercurrentElement el = oc;
            el.time_dial *= td_scale;
            QPainterPath path;
            bool first = true;
            const double i_pickup_pri = el.pickup_sec_amps * ct_ratio * 1.03;
            for (int k = 0; k <= 120; ++k) {
                const double i_pri = i_pickup_pri * std::pow(100000.0 / i_pickup_pri, k / 120.0);
                const double t = eval_oc_sec(el, i_pri);
                if (t > 0.0 && t < 120.0) {
                    const QPointF pt = to_screen(i_pri, t);
                    if (first) { path.moveTo(pt); first = false; }
                    else { path.lineTo(pt); }
                }
            }
            p.setPen(QPen(col, 2.0));
            p.setBrush(Qt::NoBrush);
            p.drawPath(path);
        };

        draw_tcc(primary_oc_, 1.0, QColor(0x38, 0xbd, 0xf8));
        draw_tcc(backup_oc_, 1.55, QColor(0xf5, 0x9e, 0x0b));

        if (fault_amps_ > 100.0) {
            const QPointF pf = to_screen(fault_amps_, 1.0);
            p.setPen(QPen(QColor(0xf4, 0x43, 0x36), 1.6, Qt::DashLine));
            p.drawLine(QPointF(pf.x(), plot.top()), QPointF(pf.x(), plot.bottom()));

            const double t1 = eval_oc_sec(primary_oc_, fault_amps_);
            protection::OvercurrentElement b_oc = backup_oc_;
            b_oc.time_dial *= 1.55;
            const double t2 = eval_oc_sec(b_oc, fault_amps_);

            if (t1 > 0.0 && t2 > t1) {
                const QPointF pt1 = to_screen(fault_amps_, t1);
                const QPointF pt2 = to_screen(fault_amps_, t2);
                p.setBrush(QColor(0x38, 0xbd, 0xf8));
                p.setPen(Qt::white);
                p.drawEllipse(pt1, 4.5, 4.5);
                p.setBrush(QColor(0xf5, 0x9e, 0x0b));
                p.drawEllipse(pt2, 4.5, 4.5);

                const QRectF cti_box(plot.left() + 8, plot.top() + 8, 210, 44);
                p.fillRect(cti_box, QColor(0x25, 0x25, 0x26, 230));
                p.setPen(QColor(0x3f, 0x3f, 0x46));
                p.drawRect(cti_box);
                p.setFont(QFont("Consolas", 7.5, QFont::Bold));
                p.setPen(QColor(0x38, 0xbd, 0xf8));
                p.drawText(cti_box.left() + 6, cti_box.top() + 16,
                           QString("Primary 67P/51P : %1 s").arg(t1, 0, 'f', 3));
                p.setPen(QColor(0x4c, 0xaf, 0x50));
                p.drawText(cti_box.left() + 6, cti_box.top() + 34,
                           QString("Backup CTI      : +%1 s [OK]").arg(t2 - t1, 0, 'f', 3));
            }
        }
        p.restore();

        p.setPen(QColor(0x94, 0xa3, 0xb8));
        p.setFont(QFont("Segoe UI", 8));
        p.drawText(QRectF(plot.left(), plot.bottom() + 4, plot.width(), 20),
                   Qt::AlignCenter, "Primary Fault Current (A) [Log10]");
    }

private:
    protection::OvercurrentElement primary_oc_{};
    protection::OvercurrentElement backup_oc_{};
    double fault_amps_{4200.0};
};

// ============================================================================
// 4. Interactive Draggable CAD Busbar Node (ItemIsMovable + 20 px Grid Snap)
// ============================================================================
class DraggableBusNode : public QGraphicsItem {
public:
    std::function<void(int, double, double)> on_bus_moved;

    DraggableBusNode(
        int bus_id,
        const QString& name,
        double base_kv,
        double scene_x,
        double scene_y,
        const QColor& kv_color,
        const QString& row1,
        const QString& row2,
        const QString& row3,
        bool is_faulted,
        bool is_selected)
        : bus_id_(bus_id),
          name_(name),
          base_kv_(base_kv),
          kv_color_(kv_color),
          row1_(row1),
          row2_(row2),
          row3_(row3),
          is_faulted_(is_faulted),
          is_selected_(is_selected) {
        setPos(scene_x, scene_y);
        setFlags(QGraphicsItem::ItemIsMovable |
                 QGraphicsItem::ItemIsSelectable |
                 QGraphicsItem::ItemSendsGeometryChanges);
        setCursor(Qt::PointingHandCursor);
        setZValue(8);
        setData(0, 1); // Item type 1 = Bus
        setData(1, bus_id_);
    }

    QRectF boundingRect() const override {
        return QRectF(-92, -68, 184, 206);
    }

    void paint(QPainter* p, const QStyleOptionGraphicsItem*, QWidget*) override {
        p->setRenderHint(QPainter::Antialiasing, true);

        // 1. Selection / Fault Halo around Vertical Busbar (-52 .. +52)
        if (is_faulted_) {
            p->setPen(QPen(QColor(0xf4, 0x43, 0x36, 170), 14.0, Qt::SolidLine, Qt::RoundCap));
            p->drawLine(QPointF(0, -50), QPointF(0, 50));
        } else if (is_selected_ || isSelected()) {
            p->setPen(QPen(QColor(0x00, 0x7a, 0xcc, 150), 12.0, Qt::SolidLine, Qt::RoundCap));
            p->drawLine(QPointF(0, -50), QPointF(0, 50));
        }

        // 2. Heavy CAD Busbar Spine + End Caps
        p->setPen(QPen(kv_color_, 6.0, Qt::SolidLine, Qt::FlatCap));
        p->drawLine(QPointF(0, -50), QPointF(0, 50));
        p->setPen(QPen(kv_color_, 2.5));
        p->drawLine(QPointF(-8, -50), QPointF(8, -50));
        p->drawLine(QPointF(-8, 50), QPointF(8, 50));

        // 3. Anchored Telemetry Card Below Bottom Busbar Cap (-86, +58, 172, 72)
        const QRectF card(-86, 58, 172, 72);
        const QColor border_col = is_faulted_
            ? QColor(0xf4, 0x43, 0x36)
            : ((is_selected_ || isSelected()) ? QColor(0x00, 0x7a, 0xcc) : QColor(0x3f, 0x3f, 0x46));
        p->setPen(QPen(border_col, (is_faulted_ || is_selected_ || isSelected()) ? 1.5 : 1.0));
        p->setBrush(QColor(0x25, 0x25, 0x26, 245));
        p->drawRect(card);

        const QRectF hdr(card.left(), card.top(), card.width(), 19);
        p->fillRect(hdr, QColor(0x2d, 0x2d, 0x30));
        p->setPen(QColor(0x3f, 0x3f, 0x46));
        p->drawLine(hdr.bottomLeft(), hdr.bottomRight());

        p->setPen(kv_color_);
        p->setFont(QFont("Segoe UI", 7.5, QFont::Bold));
        p->drawText(hdr.adjusted(5, 0, -5, 0), Qt::AlignVCenter | Qt::AlignLeft,
                    QString("B%1 %2 (%3kV)").arg(bus_id_).arg(name_).arg(base_kv_, 0, 'f', 1));

        p->setFont(QFont("Consolas", 7.5));
        p->setPen(QColor(0xe2, 0xe8, 0xf0));
        p->drawText(QPointF(card.left() + 5, card.top() + 33), row1_);
        p->setPen(QColor(0xcb, 0xd5, 0xe1));
        p->drawText(QPointF(card.left() + 5, card.top() + 48), row2_);
        p->setPen(QColor(0x38, 0xbd, 0xf8));
        p->drawText(QPointF(card.left() + 5, card.top() + 63), row3_);
    }

protected:
    QVariant itemChange(GraphicsItemChange change, const QVariant& value) override {
        if (change == ItemPositionChange && scene()) {
            const QPointF pt = value.toPointF();
            const double gx = layout::SchematicAutoLayout::snap_to_grid(pt.x());
            const double gy = layout::SchematicAutoLayout::snap_to_grid(pt.y());
            return QPointF(gx, gy);
        }
        if (change == ItemPositionHasChanged && scene()) {
            if (on_bus_moved) {
                on_bus_moved(bus_id_, pos().x(), pos().y());
            }
        }
        return QGraphicsItem::itemChange(change, value);
    }

private:
    int bus_id_;
    QString name_;
    double base_kv_;
    QColor kv_color_;
    QString row1_;
    QString row2_;
    QString row3_;
    bool is_faulted_;
    bool is_selected_;
};

// ============================================================================
// 5. Interactive Pan/Zoom/Context-Menu CAD View for the One-Line Schematic
// ============================================================================
class OneLineGraphicsView : public QGraphicsView {
public:
    std::function<void(int)> on_bus_clicked;
    std::function<void(int, double)> on_line_clicked;
    std::function<void(int, const QPoint&)> on_bus_context_menu;
    std::function<void(int, double, const QPoint&)> on_line_context_menu;
    std::function<void(const QPointF&, const QPoint&)> on_canvas_context_menu;
    std::function<void()> on_spacebar_step;

    explicit OneLineGraphicsView(QGraphicsScene* scene, QWidget* parent = nullptr)
        : QGraphicsView(scene, parent) {
        setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing | QPainter::SmoothPixmapTransform);
        setDragMode(QGraphicsView::ScrollHandDrag);
        setTransformationAnchor(QGraphicsView::AnchorUnderMouse);
        setViewportUpdateMode(QGraphicsView::FullViewportUpdate);
        setBackgroundBrush(QColor(0x16, 0x16, 0x18));
        setFrameShape(QFrame::NoFrame);
        setFocusPolicy(Qt::StrongFocus);
    }

    void fit_schematic() {
        if (!scene()) return;
        const QRectF bounds = scene()->itemsBoundingRect();
        if (bounds.isEmpty()) return;
        resetTransform();
        fitInView(bounds.adjusted(-80, -80, 80, 80), Qt::KeepAspectRatio);
    }

protected:
    void resizeEvent(QResizeEvent* event) override {
        QGraphicsView::resizeEvent(event);
        if (first_resize_) {
            first_resize_ = false;
            fit_schematic();
        }
    }

    void wheelEvent(QWheelEvent* event) override {
        const double factor = (event->angleDelta().y() > 0) ? 1.15 : (1.0 / 1.15);
        scale(factor, factor);
    }

    void keyPressEvent(QKeyEvent* event) override {
        if (event->key() == Qt::Key_Space && on_spacebar_step) {
            on_spacebar_step();
            event->accept();
            return;
        }
        QGraphicsView::keyPressEvent(event);
    }

    static double project_line_pct(const QPointF& sp, QGraphicsItem* item) {
        const double x1 = item->data(2).toDouble();
        const double y1 = item->data(3).toDouble();
        const double x2 = item->data(4).toDouble();
        const double y2 = item->data(5).toDouble();
        const double dx = x2 - x1;
        const double dy = y2 - y1;
        const double len2 = dx * dx + dy * dy;
        if (len2 < 1.0) return 50.0;
        const double t = ((sp.x() - x1) * dx + (sp.y() - y1) * dy) / len2;
        return std::clamp(t * 100.0, 5.0, 95.0);
    }

    void mousePressEvent(QMouseEvent* event) override {
        const QPointF sp = mapToScene(event->pos());
        const auto items_at = scene()->items(sp);

        if (event->button() == Qt::LeftButton) {
            for (QGraphicsItem* item : items_at) {
                const int kind = item->data(0).toInt();
                if (kind == 1) {
                    const int bus_id = item->data(1).toInt();
                    if (on_bus_clicked) on_bus_clicked(bus_id);
                    // Pass event to base so DraggableBusNode can be dragged!
                    QGraphicsView::mousePressEvent(event);
                    return;
                } else if (kind == 2) {
                    const int line_id = item->data(1).toInt();
                    const double pct = project_line_pct(sp, item);
                    if (on_line_clicked) on_line_clicked(line_id, pct);
                    return;
                }
            }
        }
        QGraphicsView::mousePressEvent(event);
    }

    void contextMenuEvent(QContextMenuEvent* event) override {
        const QPointF sp = mapToScene(event->pos());
        const auto items_at = scene()->items(sp);
        for (QGraphicsItem* item : items_at) {
            const int kind = item->data(0).toInt();
            if (kind == 1) {
                if (on_bus_context_menu) on_bus_context_menu(item->data(1).toInt(), event->globalPos());
                return;
            } else if (kind == 2) {
                const double pct = project_line_pct(sp, item);
                if (on_line_context_menu) on_line_context_menu(item->data(1).toInt(), pct, event->globalPos());
                return;
            }
        }
        if (on_canvas_context_menu) {
            on_canvas_context_menu(sp, event->globalPos());
        }
    }

private:
    bool first_resize_{true};
};

// ============================================================================
// 6. Main Vale Studio Desktop Workstation (Qt 6 QMainWindow)
// ============================================================================
class ValeStudioMainWindow : public QMainWindow {
public:
    ValeStudioMainWindow() {
        setWindowTitle("Vale Studio — C++20/GPU Three-Sequence Short-Circuit, Protection & Power Flow Workstation");
        resize(1680, 960);

        net_ = benchmarks::create_aspen_benchmark_6bus();
        relays_ = benchmarks::create_aspen_benchmark_relays();
        layout::SchematicAutoLayout::compute_layout(net_, false);

        build_menus_and_toolbar();
        build_central_and_docks();
        setup_stepped_event_timer();

        rebuild_target_And_relay_combos();
        run_simulation();
        populate_inspector_table();
    }

    // Programmatic Self-Audit for Section 6 of design_guideline.md
    bool run_design_guideline_self_audit(std::ostream& log) {
        bool ok = true;

        // 1. Check all SpinBoxes have QAbstractSpinBox::NoButtons
        const auto d_spins = findChildren<QDoubleSpinBox*>();
        for (const auto* sb : d_spins) {
            if (sb->buttonSymbols() != QAbstractSpinBox::NoButtons) {
                log << "[AUDIT FAIL] QDoubleSpinBox missing NoButtons\n";
                ok = false;
            }
        }

        // 2. Check all Tables enforce minimum 165 px width on Column 0
        const std::vector<QTableWidget*> tables = {
            inspector_table_, stepped_table_, bus_table_, branch_table_, breaker_table_
        };
        for (const auto* tbl : tables) {
            if (!tbl || tbl->columnWidth(0) < 165) {
                log << "[AUDIT FAIL] Table column 0 width < 165 px (" << (tbl ? tbl->columnWidth(0) : 0) << ")\n";
                ok = false;
            }
        }

        // 3. Check View > Panels actions & Reset Dock Layout
        reset_dock_layout();
        if (!inspector_dock_->isVisible() || !relay_plots_dock_->isVisible() || !study_tables_dock_->isVisible()) {
            log << "[AUDIT FAIL] reset_dock_layout() did not restore all primary docks\n";
            ok = false;
        }

        // 4. Check zero emojis in all buttons and actions
        const auto buttons = findChildren<QPushButton*>();
        for (const auto* btn : buttons) {
            for (QChar ch : btn->text()) {
                if (ch.unicode() >= 0x2600) {
                    log << "[AUDIT FAIL] Prohibited symbol/emoji in button: " << btn->text().toStdString() << "\n";
                    ok = false;
                }
            }
        }

        // 5. Verify Dynamic Auto-Layout works on arbitrary 14-bus network
        NetworkModel ieee14 = benchmarks::create_ieee14_protection_benchmark();
        layout::SchematicAutoLayout::compute_layout(ieee14, true);
        for (const auto& b : ieee14.buses()) {
            if (!b.has_position) {
                log << "[AUDIT FAIL] SchematicAutoLayout left bus unpositioned\n";
                ok = false;
            }
        }

        if (ok) {
            log << "[AUDIT PASS] All Vale Studio Design Guideline & Dynamic Schematic Layout checks passed.\n";
        }
        return ok;
    }

    void reset_dock_layout() {
        for (QDockWidget* dock : {inspector_dock_, relay_plots_dock_, study_tables_dock_}) {
            if (!dock) continue;
            dock->setFloating(false);
            dock->setVisible(true);
        }
        addDockWidget(Qt::LeftDockWidgetArea, inspector_dock_);
        addDockWidget(Qt::RightDockWidgetArea, relay_plots_dock_);
        addDockWidget(Qt::BottomDockWidgetArea, study_tables_dock_);

        resizeDocks({inspector_dock_}, {350}, Qt::Horizontal);
        resizeDocks({relay_plots_dock_}, {410}, Qt::Horizontal);
        resizeDocks({study_tables_dock_}, {250}, Qt::Vertical);

        if (view_) view_->fit_schematic();
    }

private:
    NetworkModel net_;
    std::vector<protection::RelayGroup> relays_;
    compute::GpuComputeBackend gpu_backend_;

    powerflow::PowerFlowResult last_pf_;
    shortcircuit::FaultResult last_fault_;
    protection::SteppedEventReport last_stepped_event_;
    shortcircuit::ArcFlashStudyResult last_arc_flash_;

    int selected_bus_id_{1};
    int selected_line_id_{1};
    bool suppress_scene_rebuild_{false};

    // Toolbar Controls
    QComboBox* mode_combo_{nullptr};
    QComboBox* target_combo_{nullptr};
    QSlider* pct_slider_{nullptr};
    QDoubleSpinBox* pct_spin_{nullptr};
    QComboBox* fault_type_combo_{nullptr};
    QDoubleSpinBox* rf_spin_{nullptr};
    QComboBox* prefault_combo_{nullptr};

    // Docks
    QDockWidget* inspector_dock_{nullptr};
    QDockWidget* relay_plots_dock_{nullptr};
    QDockWidget* study_tables_dock_{nullptr};

    // Central Workspace & Plots
    StudyAdvisoryBanner* banner_{nullptr};
    QGraphicsScene* scene_{nullptr};
    OneLineGraphicsView* view_{nullptr};
    RxMhoWidget* rx_widget_{nullptr};
    TccCoordinationWidget* tcc_widget_{nullptr};

    // Inspector Controls (Selected Equipment + Active Relay Group)
    QLineEdit* eq_bus_name_edit_{nullptr};
    QDoubleSpinBox* eq_bus_kv_spin_{nullptr};
    QDoubleSpinBox* eq_line_r1_spin_{nullptr};
    QDoubleSpinBox* eq_line_x1_spin_{nullptr};
    QDoubleSpinBox* eq_line_x0_spin_{nullptr};

    QComboBox* relay_select_combo_{nullptr};
    QDoubleSpinBox* rg_oc_pickup_spin_{nullptr};
    QDoubleSpinBox* rg_oc_td_spin_{nullptr};
    QDoubleSpinBox* rg_z1_reach_spin_{nullptr};
    QDoubleSpinBox* rg_z2_reach_spin_{nullptr};
    QLineEdit* rg_selogic_edit_{nullptr};
    QTableWidget* inspector_table_{nullptr};

    QTableWidget* stepped_table_{nullptr};
    QLabel* arc_flash_banner_{nullptr};
    QTableWidget* bus_table_{nullptr};
    QTableWidget* branch_table_{nullptr};
    QTableWidget* breaker_table_{nullptr};

    // Stepped-Event Breaker Animation State
    QTimer* anim_timer_{nullptr};
    int anim_step_{0};
    std::unordered_map<int, bool> breaker_open_map_;

    void rebuild_target_And_relay_combos() {
        if (!target_combo_) return;
        const int prev_code = target_combo_->currentData().toInt();
        target_combo_->blockSignals(true);
        target_combo_->clear();

        for (const auto& l : net_.lines()) {
            target_combo_->addItem(
                QString("Line %1: %2 (%3 -> %4)")
                    .arg(l.id)
                    .arg(QString::fromStdString(l.name))
                    .arg(l.bus_from)
                    .arg(l.bus_to),
                QVariant::fromValue(1000 + l.id));
        }
        for (const auto& b : net_.buses()) {
            target_combo_->addItem(
                QString("Bus %1: %2 (%3 kV)")
                    .arg(b.id)
                    .arg(QString::fromStdString(b.name))
                    .arg(b.base_kv, 0, 'f', 1),
                QVariant::fromValue(b.id));
        }

        const int restored_idx = target_combo_->findData(prev_code);
        target_combo_->setCurrentIndex(restored_idx >= 0 ? restored_idx : 0);
        target_combo_->blockSignals(false);

        if (relay_select_combo_) {
            relay_select_combo_->blockSignals(true);
            relay_select_combo_->clear();
            for (std::size_t i = 0; i < relays_.size(); ++i) {
                relay_select_combo_->addItem(
                    QString("RG%1: %2 (Line %3)")
                        .arg(relays_[i].id)
                        .arg(QString::fromStdString(relays_[i].name))
                        .arg(relays_[i].branch_id),
                    static_cast<int>(i));
            }
            relay_select_combo_->blockSignals(false);
            if (!relays_.empty()) {
                load_relay_into_inspector(0);
            }
        }

        if (!net_.buses().empty() && !net_.bus_index(selected_bus_id_)) {
            selected_bus_id_ = net_.buses().front().id;
        }
        if (!net_.lines().empty()) {
            bool found_l = false;
            for (const auto& l : net_.lines()) {
                if (l.id == selected_line_id_) { found_l = true; break; }
            }
            if (!found_l) selected_line_id_ = net_.lines().front().id;
        }
        load_equipment_into_inspector();
    }

    void build_menus_and_toolbar() {
        // 1. File Menu
        QMenu* file_menu = menuBar()->addMenu("&File");

        QAction* act_bench6 = file_menu->addAction("Load Benchmark 6-Bus 138/230 kV Protection System");
        connect(act_bench6, &QAction::triggered, this, [this]() {
            net_ = benchmarks::create_aspen_benchmark_6bus();
            relays_ = benchmarks::create_aspen_benchmark_relays();
            layout::SchematicAutoLayout::compute_layout(net_, false);
            rebuild_target_And_relay_combos();
            run_simulation();
            populate_inspector_table();
            view_->fit_schematic();
        });

        QAction* act_ieee14 = file_menu->addAction("Load IEEE 14-Bus 138/69/13.8 kV System (Topological Auto-Layout)");
        connect(act_ieee14, &QAction::triggered, this, [this]() {
            net_ = benchmarks::create_ieee14_protection_benchmark();
            relays_ = benchmarks::create_aspen_benchmark_relays();
            layout::SchematicAutoLayout::compute_layout(net_, true);
            rebuild_target_And_relay_combos();
            run_simulation();
            populate_inspector_table();
            view_->fit_schematic();
            statusBar()->showMessage("[OK] Loaded IEEE 14-Bus Transmission System with Automatic Topological CAD Layout.", 5000);
        });

        file_menu->addSeparator();

        QAction* act_open_json = file_menu->addAction("Open Vale Model (.json)...");
        act_open_json->setShortcut(QKeySequence("Ctrl+O"));
        connect(act_open_json, &QAction::triggered, this, [this]() {
            const QString path = QFileDialog::getOpenFileName(this, "Open Vale JSON Model", "", "Vale JSON (*.json)");
            if (!path.isEmpty()) {
                try {
                    auto bundle = io::JsonModelIO::load_file(path.toStdString());
                    net_ = std::move(bundle.network);
                    relays_ = std::move(bundle.relay_groups);
                    layout::SchematicAutoLayout::compute_layout(net_, false);
                    rebuild_target_And_relay_combos();
                    run_simulation();
                    populate_inspector_table();
                    view_->fit_schematic();
                    statusBar()->showMessage("[OK] Loaded JSON model: " + path, 5000);
                } catch (const std::exception& ex) {
                    QMessageBox::critical(this, "Model Load Error", ex.what());
                }
            }
        });

        QAction* act_open_dxt = file_menu->addAction("Open ASPEN OneLiner (.dxt)...");
        connect(act_open_dxt, &QAction::triggered, this, [this]() {
            const QString path = QFileDialog::getOpenFileName(this, "Open ASPEN OneLiner .DXT", "", "ASPEN DXT (*.dxt);;All Files (*.*)");
            if (!path.isEmpty()) {
                std::ifstream ifs(path.toStdString());
                if (ifs) {
                    std::ostringstream ss;
                    ss << ifs.rdbuf();
                    auto bundle = io::AspenDxtIO::from_dxt_string(ss.str());
                    if (!bundle.network.buses().empty()) {
                        net_ = std::move(bundle.network);
                        relays_ = std::move(bundle.relay_groups);
                        layout::SchematicAutoLayout::compute_layout(net_, true);
                        rebuild_target_And_relay_combos();
                        run_simulation();
                        populate_inspector_table();
                        view_->fit_schematic();
                        statusBar()->showMessage("[OK] Imported ASPEN .DXT with Topological Auto-Layout: " + path, 5000);
                    }
                }
            }
        });

        QAction* act_open_raw = file_menu->addAction("Open PSS/E Power Flow & Sequence (.raw / .seq)...");
        connect(act_open_raw, &QAction::triggered, this, [this]() {
            const QString raw_path = QFileDialog::getOpenFileName(this, "Open PSS/E .RAW File", "", "PSS/E RAW (*.raw);;All Files (*.*)");
            if (!raw_path.isEmpty()) {
                std::ifstream ifs_raw(raw_path.toStdString());
                if (ifs_raw) {
                    std::ostringstream ss_raw;
                    ss_raw << ifs_raw.rdbuf();
                    std::string seq_str;
                    const QString seq_path = QFileDialog::getOpenFileName(this, "Optional: Open Matching PSS/E .SEQ File (Cancel for default sequence data)", "", "PSS/E SEQ (*.seq);;All Files (*.*)");
                    if (!seq_path.isEmpty()) {
                        std::ifstream ifs_seq(seq_path.toStdString());
                        if (ifs_seq) {
                            std::ostringstream ss_seq;
                            ss_seq << ifs_seq.rdbuf();
                            seq_str = ss_seq.str();
                        }
                    }
                    auto imported = io::PsseRawSeqIO::from_raw_and_seq_strings(ss_raw.str(), seq_str);
                    if (!imported.buses().empty()) {
                        net_ = std::move(imported);
                        layout::SchematicAutoLayout::compute_layout(net_, true);
                        rebuild_target_And_relay_combos();
                        run_simulation();
                        populate_inspector_table();
                        view_->fit_schematic();
                        statusBar()->showMessage("[OK] Imported PSS/E model with Topological Auto-Layout: " + raw_path, 5000);
                    }
                }
            }
        });

        file_menu->addSeparator();

        QAction* act_save_json = file_menu->addAction("Save Vale Model (.json)...");
        act_save_json->setShortcut(QKeySequence("Ctrl+S"));
        connect(act_save_json, &QAction::triggered, this, [this]() {
            const QString path = QFileDialog::getSaveFileName(this, "Save Vale JSON Model", "vale_model.json", "Vale JSON (*.json)");
            if (!path.isEmpty()) {
                if (io::JsonModelIO::save_file(path.toStdString(), net_, relays_)) {
                    statusBar()->showMessage("[OK] Saved model (with schematic coordinates): " + path, 5000);
                }
            }
        });

        QAction* act_export_dxt = file_menu->addAction("Export ASPEN OneLiner (.dxt)...");
        act_export_dxt->setShortcut(QKeySequence("Ctrl+E"));
        connect(act_export_dxt, &QAction::triggered, this, [this]() {
            const QString path = QFileDialog::getSaveFileName(this, "Export ASPEN OneLiner .DXT", "network.dxt", "ASPEN DXT (*.dxt)");
            if (!path.isEmpty()) {
                std::ofstream ofs(path.toStdString(), std::ios::binary);
                if (ofs) {
                    ofs << io::AspenDxtIO::to_dxt_string(net_, relays_);
                    statusBar()->showMessage("[OK] Exported ASPEN .DXT: " + path, 5000);
                }
            }
        });

        QAction* act_export_comtrade = file_menu->addAction("Export IEEE C37.118 COMTRADE (.cfg/.dat)...");
        act_export_comtrade->setShortcut(QKeySequence("Ctrl+W"));
        connect(act_export_comtrade, &QAction::triggered, this, [this]() {
            const QString base = QFileDialog::getSaveFileName(this, "Export COMTRADE Base Path", "fault_record", "COMTRADE (*.cfg)");
            if (!base.isEmpty() && last_fault_.success) {
                QString clean = base;
                if (clean.endsWith(".cfg", Qt::CaseInsensitive)) clean.chop(4);
                if (io::ComtradeWriter::write_comtrade_files(clean.toStdString(), net_, last_fault_, 1)) {
                    statusBar()->showMessage("[OK] Exported IEEE C37.118 COMTRADE (.cfg & .dat): " + clean, 5000);
                }
            }
        });

        file_menu->addSeparator();
        QAction* act_exit = file_menu->addAction("E&xit");
        connect(act_exit, &QAction::triggered, this, &QWidget::close);

        // 2. Edit / Network Schematic Menu
        QMenu* edit_menu = menuBar()->addMenu("&Edit / Network");

        QAction* act_add_bus = edit_menu->addAction("Add New Busbar to Schematic...");
        act_add_bus->setShortcut(QKeySequence("Ctrl+B"));
        connect(act_add_bus, &QAction::triggered, this, [this]() { prompt_add_bus(std::nullopt); });

        QAction* act_add_line = edit_menu->addAction("Add Transmission Line Between Buses...");
        act_add_line->setShortcut(QKeySequence("Ctrl+N"));
        connect(act_add_line, &QAction::triggered, this, [this]() { prompt_add_line(); });

        QAction* act_add_xfmr = edit_menu->addAction("Add 2-Winding Transformer Between Buses...");
        act_add_xfmr->setShortcut(QKeySequence("Ctrl+T"));
        connect(act_add_xfmr, &QAction::triggered, this, [this]() { prompt_add_transformer(); });

        edit_menu->addSeparator();

        QAction* act_autolayout = edit_menu->addAction("Run Topological Auto-Layout on Network");
        act_autolayout->setShortcut(QKeySequence("Ctrl+L"));
        connect(act_autolayout, &QAction::triggered, this, [this]() {
            layout::SchematicAutoLayout::compute_layout(net_, true);
            draw_oneline_scene();
            view_->fit_schematic();
            statusBar()->showMessage("[OK] Executed Topological & Barycenter Auto-Layout across all buses.", 4000);
        });

        // 3. Simulation Menu
        QMenu* sim_menu = menuBar()->addMenu("&Simulation");
        QAction* act_pf = sim_menu->addAction("Solve Steady-State Power Flow (Newton-Raphson)");
        act_pf->setShortcut(QKeySequence("F5"));
        connect(act_pf, &QAction::triggered, this, [this]() {
            mode_combo_->setCurrentIndex(2);
            run_simulation();
        });

        QAction* act_sc = sim_menu->addAction("Run Short-Circuit & Relay Study");
        act_sc->setShortcut(QKeySequence("F6"));
        connect(act_sc, &QAction::triggered, this, [this]() {
            mode_combo_->setCurrentIndex(0);
            run_simulation();
        });

        QAction* act_se = sim_menu->addAction("Animate Stepped-Event Protection Sequence");
        act_se->setShortcut(QKeySequence("F7"));
        connect(act_se, &QAction::triggered, this, [this]() { start_stepped_event_animation(); });

        QAction* act_gpu = sim_menu->addAction("Execute GPU 100,000-Fault Batch Sweep...");
        act_gpu->setShortcut(QKeySequence("F8"));
        connect(act_gpu, &QAction::triggered, this, [this]() { run_gpu_100k_benchmark_dialog(); });

        // 4. Top Control Toolbar
        QToolBar* tb = addToolBar("Simulation & CAD Controls");
        tb->setObjectName("MainSimulationToolbar");
        tb->setMovable(false);

        auto add_tb_label = [&](const QString& text) {
            QLabel* lbl = new QLabel(text, tb);
            lbl->setStyleSheet("QLabel { color: #cccccc; font-family: 'Segoe UI'; font-size: 8.5pt; font-weight: bold; padding-left: 3px; }");
            tb->addWidget(lbl);
        };

        add_tb_label("Mode:");
        mode_combo_ = new QComboBox(tb);
        mode_combo_->setCursor(Qt::PointingHandCursor);
        mode_combo_->addItem("Short-Circuit & Relay Study");
        mode_combo_->addItem("Stepped-Event Protection");
        mode_combo_->addItem("Steady-State Power Flow");
        connect(mode_combo_, &QComboBox::currentIndexChanged, this, [this](int) { run_simulation(); });
        tb->addWidget(mode_combo_);

        add_tb_label("Fault Target:");
        target_combo_ = new QComboBox(tb);
        target_combo_->setCursor(Qt::PointingHandCursor);
        target_combo_->setMinimumWidth(210);
        connect(target_combo_, &QComboBox::currentIndexChanged, this, [this](int) {
            const int code = target_combo_->currentData().toInt();
            if (code > 1000) selected_line_id_ = code - 1000;
            else if (code > 0) selected_bus_id_ = code;
            load_equipment_into_inspector();
            run_simulation();
            populate_inspector_table();
        });
        tb->addWidget(target_combo_);

        add_tb_label("Line %:");
        pct_slider_ = new QSlider(Qt::Horizontal, tb);
        pct_slider_->setCursor(Qt::PointingHandCursor);
        pct_slider_->setRange(1, 99);
        pct_slider_->setValue(85);
        pct_slider_->setFixedWidth(95);
        tb->addWidget(pct_slider_);

        pct_spin_ = new QDoubleSpinBox(tb);
        pct_spin_->setButtonSymbols(QAbstractSpinBox::NoButtons);
        pct_spin_->setRange(0.5, 99.5);
        pct_spin_->setDecimals(1);
        pct_spin_->setSuffix(" %");
        pct_spin_->setValue(85.0);
        pct_spin_->setFixedWidth(62);
        tb->addWidget(pct_spin_);

        connect(pct_slider_, &QSlider::valueChanged, this, [this](int val) {
            if (std::abs(pct_spin_->value() - val) >= 0.5) {
                pct_spin_->blockSignals(true);
                pct_spin_->setValue(static_cast<double>(val));
                pct_spin_->blockSignals(false);
            }
            run_simulation();
        });
        connect(pct_spin_, &QDoubleSpinBox::valueChanged, this, [this](double val) {
            pct_slider_->blockSignals(true);
            pct_slider_->setValue(static_cast<int>(std::round(val)));
            pct_slider_->blockSignals(false);
            run_simulation();
        });

        add_tb_label("Type:");
        fault_type_combo_ = new QComboBox(tb);
        fault_type_combo_->setCursor(Qt::PointingHandCursor);
        fault_type_combo_->addItem("1LG (A-G)", static_cast<int>(shortcircuit::FaultType::LG_A));
        fault_type_combo_->addItem("3LG (ABC)", static_cast<int>(shortcircuit::FaultType::LLLG));
        fault_type_combo_->addItem("2L (B-C)", static_cast<int>(shortcircuit::FaultType::LL_BC));
        fault_type_combo_->addItem("2LG (BC-G)", static_cast<int>(shortcircuit::FaultType::LLG_BC));
        fault_type_combo_->addItem("1LG (B-G)", static_cast<int>(shortcircuit::FaultType::LG_B));
        fault_type_combo_->addItem("1LG (C-G)", static_cast<int>(shortcircuit::FaultType::LG_C));
        connect(fault_type_combo_, &QComboBox::currentIndexChanged, this, [this](int) { run_simulation(); });
        tb->addWidget(fault_type_combo_);

        add_tb_label("Rf:");
        rf_spin_ = new QDoubleSpinBox(tb);
        rf_spin_->setButtonSymbols(QAbstractSpinBox::NoButtons);
        rf_spin_->setRange(0.0, 100.0);
        rf_spin_->setDecimals(2);
        rf_spin_->setValue(0.0);
        rf_spin_->setFixedWidth(52);
        connect(rf_spin_, &QDoubleSpinBox::valueChanged, this, [this](double) { run_simulation(); });
        tb->addWidget(rf_spin_);

        add_tb_label("Pre:");
        prefault_combo_ = new QComboBox(tb);
        prefault_combo_->setCursor(Qt::PointingHandCursor);
        prefault_combo_->addItem("Flat (1.0∠0°)");
        prefault_combo_->addItem("NR Power Flow");
        connect(prefault_combo_, &QComboBox::currentIndexChanged, this, [this](int) { run_simulation(); });
        tb->addWidget(prefault_combo_);

        tb->addSeparator();

        // CAD Schematic Editor Quick Buttons
        QPushButton* btn_add_bus = new QPushButton("+ Bus", tb);
        btn_add_bus->setCursor(Qt::PointingHandCursor);
        btn_add_bus->setToolTip("Add a new busbar to the network schematic (Ctrl+B)");
        connect(btn_add_bus, &QPushButton::clicked, this, [this]() { prompt_add_bus(std::nullopt); });
        tb->addWidget(btn_add_bus);

        QPushButton* btn_add_line = new QPushButton("+ Line", tb);
        btn_add_line->setCursor(Qt::PointingHandCursor);
        btn_add_line->setToolTip("Add a new transmission line between two buses (Ctrl+N)");
        connect(btn_add_line, &QPushButton::clicked, this, [this]() { prompt_add_line(); });
        tb->addWidget(btn_add_line);

        QPushButton* btn_layout = new QPushButton("Auto-Layout", tb);
        btn_layout->setCursor(Qt::PointingHandCursor);
        btn_layout->setToolTip("Run topological & barycenter auto-layout (Ctrl+L)");
        connect(btn_layout, &QPushButton::clicked, this, [this]() {
            layout::SchematicAutoLayout::compute_layout(net_, true);
            draw_oneline_scene();
            view_->fit_schematic();
        });
        tb->addWidget(btn_layout);

        tb->addSeparator();

        QPushButton* btn_step_anim = new QPushButton("[STEP] Animate (F7)", tb);
        btn_step_anim->setProperty("accent", "primary");
        btn_step_anim->setCursor(Qt::PointingHandCursor);
        connect(btn_step_anim, &QPushButton::clicked, this, [this]() { start_stepped_event_animation(); });
        tb->addWidget(btn_step_anim);

        QPushButton* btn_gpu_sweep = new QPushButton("[GPU] 100k Sweep", tb);
        btn_gpu_sweep->setCursor(Qt::PointingHandCursor);
        connect(btn_gpu_sweep, &QPushButton::clicked, this, [this]() { run_gpu_100k_benchmark_dialog(); });
        tb->addWidget(btn_gpu_sweep);
    }

    void build_central_and_docks() {
        QWidget* central_container = new QWidget(this);
        QVBoxLayout* central_layout = new QVBoxLayout(central_container);
        central_layout->setContentsMargins(0, 0, 0, 0);
        central_layout->setSpacing(0);

        banner_ = new StudyAdvisoryBanner(central_container);
        banner_->on_inspect_clicked = [this]() {
            inspector_dock_->setVisible(true);
            inspector_dock_->raise();
        };
        central_layout->addWidget(banner_);

        scene_ = new QGraphicsScene(this);
        view_ = new OneLineGraphicsView(scene_, central_container);

        view_->on_bus_clicked = [this](int bus_id) {
            selected_bus_id_ = bus_id;
            load_equipment_into_inspector();
            const int idx = target_combo_->findData(bus_id);
            if (idx >= 0 && target_combo_->currentIndex() != idx) {
                target_combo_->setCurrentIndex(idx);
            } else {
                populate_inspector_table();
            }
        };

        view_->on_line_clicked = [this](int line_id, double pct) {
            selected_line_id_ = line_id;
            load_equipment_into_inspector();
            const int idx = target_combo_->findData(1000 + line_id);
            if (idx >= 0) {
                target_combo_->blockSignals(true);
                target_combo_->setCurrentIndex(idx);
                target_combo_->blockSignals(false);
            }
            pct_spin_->setValue(pct);
            if (mode_combo_->currentIndex() == 2) mode_combo_->setCurrentIndex(0);
            run_simulation();
            populate_inspector_table();
        };

        view_->on_spacebar_step = [this]() {
            const int code = target_combo_->currentData().toInt();
            if (code > 1000) {
                double next_pct = std::round(pct_spin_->value() / 10.0) * 10.0 + 10.0;
                if (next_pct > 90.0) next_pct = 10.0;
                pct_spin_->setValue(next_pct);
                statusBar()->showMessage(QString("[STEP] Spacebar stepped sliding fault to %1% along Line %2").arg(next_pct, 0, 'f', 0).arg(code - 1000), 3000);
            }
        };

        view_->on_bus_context_menu = [this](int bus_id, const QPoint& global_pos) {
            show_bus_context_menu(bus_id, global_pos);
        };
        view_->on_line_context_menu = [this](int line_id, double pct, const QPoint& global_pos) {
            show_line_context_menu(line_id, pct, global_pos);
        };
        view_->on_canvas_context_menu = [this](const QPointF& scene_pt, const QPoint& global_pos) {
            show_canvas_context_menu(scene_pt, global_pos);
        };

        central_layout->addWidget(view_, 1);
        setCentralWidget(central_container);

        // 1. Left Dock: Equipment & Relay Inspector
        inspector_dock_ = new QDockWidget("Equipment & Relay Inspector", this);
        inspector_dock_->setAllowedAreas(Qt::LeftDockWidgetArea | Qt::RightDockWidgetArea);
        inspector_dock_->setMinimumWidth(310);

        QWidget* insp_widget = new QWidget(inspector_dock_);
        QVBoxLayout* insp_lay = new QVBoxLayout(insp_widget);
        insp_lay->setContentsMargins(6, 6, 6, 6);
        insp_lay->setSpacing(6);

        auto make_spin_row = [](QWidget* parent, QVBoxLayout* lay, const QString& label_txt,
                                double min_v, double max_v, int dec, double val, const QString& suffix) -> QDoubleSpinBox* {
            QHBoxLayout* row = new QHBoxLayout();
            QLabel* l = new QLabel(label_txt, parent);
            l->setMinimumWidth(165);
            l->setStyleSheet("QLabel { color: #cccccc; border: none; font-size: 8.5pt; }");
            QDoubleSpinBox* sb = new QDoubleSpinBox(parent);
            sb->setButtonSymbols(QAbstractSpinBox::NoButtons);
            sb->setRange(min_v, max_v);
            sb->setDecimals(dec);
            sb->setValue(val);
            sb->setSuffix(suffix);
            row->addWidget(l);
            row->addWidget(sb, 1);
            lay->addLayout(row);
            return sb;
        };

        // Box A: Selected Bus & Line Parameter Editor
        QFrame* eq_box = new QFrame(insp_widget);
        eq_box->setStyleSheet("QFrame { background-color: #252526; border: 1px solid #3f3f46; }");
        QVBoxLayout* eq_lay = new QVBoxLayout(eq_box);
        eq_lay->setContentsMargins(8, 8, 8, 8);
        eq_lay->setSpacing(4);

        QLabel* eq_hdr = new QLabel("SELECTED BUS & LINE PARAMETERS", eq_box);
        eq_hdr->setFont(QFont("Segoe UI", 8, QFont::Bold));
        eq_hdr->setStyleSheet("QLabel { color: #38bdf8; border: none; }");
        eq_lay->addWidget(eq_hdr);

        QHBoxLayout* bname_row = new QHBoxLayout();
        QLabel* bname_lbl = new QLabel("Selected Bus Name:", eq_box);
        bname_lbl->setMinimumWidth(165);
        bname_lbl->setStyleSheet("QLabel { color: #cccccc; border: none; font-size: 8.5pt; }");
        eq_bus_name_edit_ = new QLineEdit(eq_box);
        bname_row->addWidget(bname_lbl);
        bname_row->addWidget(eq_bus_name_edit_, 1);
        eq_lay->addLayout(bname_row);

        eq_bus_kv_spin_  = make_spin_row(eq_box, eq_lay, "Selected Bus Base kV:", 1.0, 765.0, 1, 138.0, " kV");
        eq_line_r1_spin_ = make_spin_row(eq_box, eq_lay, "Selected Line R1 (pu):", 0.0, 2.0, 4, 0.012, " pu");
        eq_line_x1_spin_ = make_spin_row(eq_box, eq_lay, "Selected Line X1 (pu):", 0.0005, 5.0, 4, 0.080, " pu");
        eq_line_x0_spin_ = make_spin_row(eq_box, eq_lay, "Selected Line X0 (pu):", 0.0005, 10.0, 4, 0.240, " pu");

        QPushButton* apply_eq_btn = new QPushButton("Apply Bus / Line Edits & Re-Solve", eq_box);
        apply_eq_btn->setCursor(Qt::PointingHandCursor);
        connect(apply_eq_btn, &QPushButton::clicked, this, [this]() { apply_inspector_equipment_edits(); });
        eq_lay->addWidget(apply_eq_btn);

        insp_lay->addWidget(eq_box);

        // Box B: Live Relay Group Parameter Editor
        QFrame* relay_box = new QFrame(insp_widget);
        relay_box->setStyleSheet("QFrame { background-color: #252526; border: 1px solid #3f3f46; }");
        QVBoxLayout* rb_lay = new QVBoxLayout(relay_box);
        rb_lay->setContentsMargins(8, 8, 8, 8);
        rb_lay->setSpacing(4);

        QLabel* rb_hdr = new QLabel("ACTIVE RELAY GROUP SETTINGS", relay_box);
        rb_hdr->setFont(QFont("Segoe UI", 8, QFont::Bold));
        rb_hdr->setStyleSheet("QLabel { color: #007acc; border: none; }");
        rb_lay->addWidget(rb_hdr);

        relay_select_combo_ = new QComboBox(relay_box);
        relay_select_combo_->setCursor(Qt::PointingHandCursor);
        rb_lay->addWidget(relay_select_combo_);

        rg_oc_pickup_spin_ = make_spin_row(relay_box, rb_lay, "67G/51P Pickup (A sec):", 0.5, 50.0, 2, 4.0, " A");
        rg_oc_td_spin_     = make_spin_row(relay_box, rb_lay, "67G/51P Time Dial (TD):", 0.1, 15.0, 2, 1.5, "");
        rg_z1_reach_spin_  = make_spin_row(relay_box, rb_lay, "21G Zone 1 Reach (Ohm):", 0.5, 100.0, 2, 12.32, " Ohm");
        rg_z2_reach_spin_  = make_spin_row(relay_box, rb_lay, "21G Zone 2 Reach (Ohm):", 0.5, 150.0, 2, 18.49, " Ohm");

        QHBoxLayout* sel_row = new QHBoxLayout();
        QLabel* sel_lbl = new QLabel("SELogic Trip Equation:", relay_box);
        sel_lbl->setMinimumWidth(165);
        sel_lbl->setStyleSheet("QLabel { color: #cccccc; border: none; font-size: 8.5pt; }");
        rg_selogic_edit_ = new QLineEdit("Z1P OR Z1G OR Z2G OR 67G1", relay_box);
        sel_row->addWidget(sel_lbl);
        sel_row->addWidget(rg_selogic_edit_, 1);
        rb_lay->addLayout(sel_row);

        QPushButton* apply_rg_btn = new QPushButton("Apply Relay Settings & Re-Solve", relay_box);
        apply_rg_btn->setProperty("accent", "primary");
        apply_rg_btn->setCursor(Qt::PointingHandCursor);
        connect(apply_rg_btn, &QPushButton::clicked, this, [this]() { apply_inspector_relay_edits(); });
        rb_lay->addWidget(apply_rg_btn);

        connect(relay_select_combo_, &QComboBox::currentIndexChanged, this, [this](int idx) {
            load_relay_into_inspector(idx);
        });

        insp_lay->addWidget(relay_box);

        inspector_table_ = create_styled_table({"Property Parameter", "Engineering Value"});
        insp_lay->addWidget(inspector_table_, 1);

        inspector_dock_->setWidget(insp_widget);
        addDockWidget(Qt::LeftDockWidgetArea, inspector_dock_);

        // 2. Right Dock: R-X Distance Mho Plane & TCC Log-Log Coordination Chart
        relay_plots_dock_ = new QDockWidget("Relay Characteristics: R-X Mho & TCC", this);
        relay_plots_dock_->setAllowedAreas(Qt::RightDockWidgetArea | Qt::LeftDockWidgetArea);
        relay_plots_dock_->setMinimumWidth(340);

        QSplitter* right_split = new QSplitter(Qt::Vertical, relay_plots_dock_);
        rx_widget_ = new RxMhoWidget(right_split);
        tcc_widget_ = new TccCoordinationWidget(right_split);
        right_split->addWidget(rx_widget_);
        right_split->addWidget(tcc_widget_);
        relay_plots_dock_->setWidget(right_split);
        addDockWidget(Qt::RightDockWidgetArea, relay_plots_dock_);

        // 3. Bottom Dock: Tabbed Engineering Study Tables
        study_tables_dock_ = new QDockWidget("Engineering Study Tables & Stepped-Event Timeline", this);
        study_tables_dock_->setAllowedAreas(Qt::BottomDockWidgetArea | Qt::TopDockWidgetArea);
        study_tables_dock_->setMinimumHeight(210);

        QTabWidget* tabs = new QTabWidget(study_tables_dock_);

        QWidget* step_page = new QWidget(tabs);
        QVBoxLayout* step_layout = new QVBoxLayout(step_page);
        step_layout->setContentsMargins(6, 6, 6, 6);
        step_layout->setSpacing(4);

        arc_flash_banner_ = new QLabel(step_page);
        arc_flash_banner_->setStyleSheet("QLabel { background-color: #252526; color: #38bdf8; border: 1px solid #3f3f46; font-family: Consolas; font-size: 8.5pt; font-weight: bold; padding: 5px 8px; }");
        step_layout->addWidget(arc_flash_banner_);

        stepped_table_ = create_styled_table({"Relay Group & Step", "Time (s)", "Cycles", "Element", "Fault |I| (A)", "Protection Event Description"});
        step_layout->addWidget(stepped_table_);
        tabs->addTab(step_page, "Stepped-Event Sequence & Arc-Flash");

        bus_table_ = create_styled_table({"Bus ID & Name", "Base kV", "Va (kV_LN ∠ deg)", "Vb (kV_LN ∠ deg)", "Vc (kV_LN ∠ deg)", "V1 (pu)", "V2 (pu)", "V0 (pu)", "PF P_gen / P_load (MW)"});
        tabs->addTab(bus_table_, "Bus Voltages & Sequence Phasors");

        branch_table_ = create_styled_table({"Branch Name", "Type", "From -> To", "From Ia (A ∠ deg)", "From 3I0 (A)", "To Ia (A ∠ deg)", "To 3I0 (A)", "Apparent Z1 From (Ohm pri)"});
        tabs->addTab(branch_table_, "Branch Fault Contributions & Apparent Z1");

        breaker_table_ = create_styled_table({"Breaker Name", "Bus", "kV", "Rating (kA)", "Sym Fault (kA)", "X/R Ratio", "Interrupting Duty (kA)", "Momentary Asym (kA)", "Duty %", "Status"});
        tabs->addTab(breaker_table_, "IEEE C37.010 Breaker Duty");

        study_tables_dock_->setWidget(tabs);
        addDockWidget(Qt::BottomDockWidgetArea, study_tables_dock_);

        // Build View Menu with Panels Submenu & Reset Dock Layout Guarantee
        QMenu* view_menu = menuBar()->addMenu("&View");

        QAction* act_insp = inspector_dock_->toggleViewAction();
        act_insp->setText("Equipment & Relay Inspector");
        act_insp->setShortcut(QKeySequence("F4"));
        view_menu->addAction(act_insp);

        QAction* act_plots = relay_plots_dock_->toggleViewAction();
        act_plots->setText("Relay Characteristics (R-X & TCC)");
        act_plots->setShortcut(QKeySequence("Ctrl+Alt+R"));
        view_menu->addAction(act_plots);

        QAction* act_tables = study_tables_dock_->toggleViewAction();
        act_tables->setText("Engineering Study Tables");
        act_tables->setShortcut(QKeySequence("Ctrl+Alt+T"));
        view_menu->addAction(act_tables);

        view_menu->addSeparator();
        QMenu* panels_sub = view_menu->addMenu("&Panels");
        panels_sub->addAction(act_insp);
        panels_sub->addAction(act_plots);
        panels_sub->addAction(act_tables);
        panels_sub->addSeparator();

        QAction* act_reset_layout = panels_sub->addAction("Reset Dock Layout to Default");
        act_reset_layout->setShortcut(QKeySequence("Ctrl+Shift+R"));
        connect(act_reset_layout, &QAction::triggered, this, [this]() { reset_dock_layout(); });
        view_menu->addAction(act_reset_layout);

        view_menu->addSeparator();
        QAction* act_zoom_in = view_menu->addAction("Zoom In Schematic");
        act_zoom_in->setShortcut(QKeySequence::ZoomIn);
        connect(act_zoom_in, &QAction::triggered, this, [this]() { view_->scale(1.2, 1.2); });

        QAction* act_zoom_out = view_menu->addAction("Zoom Out Schematic");
        act_zoom_out->setShortcut(QKeySequence::ZoomOut);
        connect(act_zoom_out, &QAction::triggered, this, [this]() { view_->scale(1.0 / 1.2, 1.0 / 1.2); });

        QAction* act_zoom_fit = view_menu->addAction("Fit Schematic to Window");
        act_zoom_fit->setShortcut(QKeySequence("Ctrl+0"));
        connect(act_zoom_fit, &QAction::triggered, this, [this]() { view_->fit_schematic(); });

        reset_dock_layout();
    }

    QTableWidget* create_styled_table(const QStringList& headers) {
        QTableWidget* tbl = new QTableWidget(0, headers.size(), this);
        tbl->setHorizontalHeaderLabels(headers);
        tbl->horizontalHeader()->setStretchLastSection(true);
        tbl->horizontalHeader()->setSectionResizeMode(QHeaderView::Interactive);
        tbl->horizontalHeader()->setMinimumSectionSize(80);
        tbl->verticalHeader()->setVisible(false);
        tbl->verticalHeader()->setDefaultSectionSize(22);
        tbl->setAlternatingRowColors(true);
        tbl->setEditTriggers(QAbstractItemView::NoEditTriggers);
        tbl->setSelectionBehavior(QAbstractItemView::SelectRows);
        tbl->setFont(QFont("Consolas", 8.5));
        tbl->setColumnWidth(0, 180);
        return tbl;
    }

    void load_equipment_into_inspector() {
        if (!eq_bus_name_edit_) return;
        if (net_.bus_index(selected_bus_id_)) {
            const auto& b = net_.bus_by_id(selected_bus_id_);
            eq_bus_name_edit_->setText(QString::fromStdString(b.name));
            eq_bus_kv_spin_->setValue(b.base_kv);
        }
        for (const auto& l : net_.lines()) {
            if (l.id == selected_line_id_) {
                eq_line_r1_spin_->setValue(l.r1_pu);
                eq_line_x1_spin_->setValue(l.x1_pu);
                eq_line_x0_spin_->setValue(l.x0_pu);
                break;
            }
        }
    }

    void apply_inspector_equipment_edits() {
        if (net_.bus_index(selected_bus_id_)) {
            auto& b = net_.bus_by_id(selected_bus_id_);
            b.name = eq_bus_name_edit_->text().trimmed().toStdString();
            b.base_kv = eq_bus_kv_spin_->value();
        }
        for (auto& l : net_.lines_mut()) {
            if (l.id == selected_line_id_) {
                l.r1_pu = eq_line_r1_spin_->value();
                l.r2_pu = l.r1_pu;
                l.x1_pu = eq_line_x1_spin_->value();
                l.x2_pu = l.x1_pu;
                l.x0_pu = eq_line_x0_spin_->value();
                break;
            }
        }
        rebuild_target_And_relay_combos();
        run_simulation();
        populate_inspector_table();
        statusBar()->showMessage("[OK] Updated Bus/Line parameters and re-solved study.", 4000);
    }

    void load_relay_into_inspector(int idx) {
        if (idx < 0 || idx >= static_cast<int>(relays_.size())) return;
        const auto& rg = relays_[idx];
        if (!rg.oc_elements.empty()) {
            rg_oc_pickup_spin_->setValue(rg.oc_elements[0].pickup_sec_amps);
            rg_oc_td_spin_->setValue(rg.oc_elements[0].time_dial);
        }
        if (rg.distance_zones.size() >= 2) {
            rg_z1_reach_spin_->setValue(rg.distance_zones[0].reach_ohms);
            rg_z2_reach_spin_->setValue(rg.distance_zones[1].reach_ohms);
        }
        rg_selogic_edit_->setText(
            rg.pilot_scheme.custom_trip_equation.empty()
                ? QString("Z1P OR Z1G OR (Z2G AND RX_PERM)")
                : QString::fromStdString(rg.pilot_scheme.custom_trip_equation));
    }

    void apply_inspector_relay_edits() {
        const int idx = relay_select_combo_->currentIndex();
        if (idx < 0 || idx >= static_cast<int>(relays_.size())) return;
        auto& rg = relays_[idx];
        if (!rg.oc_elements.empty()) {
            rg.oc_elements[0].pickup_sec_amps = rg_oc_pickup_spin_->value();
            rg.oc_elements[0].time_dial = rg_oc_td_spin_->value();
        }
        if (rg.distance_zones.size() >= 2) {
            rg.distance_zones[0].reach_ohms = rg_z1_reach_spin_->value();
            rg.distance_zones[1].reach_ohms = rg_z2_reach_spin_->value();
        }
        rg.pilot_scheme.custom_trip_equation = rg_selogic_edit_->text().toStdString();
        run_simulation();
        populate_inspector_table();
    }

    // ========================================================================
    // Interactive CAD Dialogs & Context Menus (Add/Edit/Delete Equipment)
    // ========================================================================
    void prompt_add_bus(std::optional<QPointF> scene_pos) {
        QDialog dlg(this);
        dlg.setWindowTitle("Add New Busbar to Network");
        QFormLayout* form = new QFormLayout(&dlg);

        const int next_id = static_cast<int>(net_.buses().size() + 1);
        QLineEdit* name_ed = new QLineEdit(QString("BUS%1_138").arg(next_id), &dlg);
        QDoubleSpinBox* kv_sb = new QDoubleSpinBox(&dlg);
        kv_sb->setButtonSymbols(QAbstractSpinBox::NoButtons);
        kv_sb->setRange(1.0, 765.0);
        kv_sb->setDecimals(1);
        kv_sb->setValue(138.0);

        QComboBox* type_cb = new QComboBox(&dlg);
        type_cb->addItem("PQ Load / Substation Bus", static_cast<int>(BusType::PQ));
        type_cb->addItem("PV Regulated Generator Bus", static_cast<int>(BusType::PV));
        type_cb->addItem("Slack Reference Bus", static_cast<int>(BusType::Slack));

        form->addRow("Bus Name:", name_ed);
        form->addRow("Base Voltage (kV):", kv_sb);
        form->addRow("Bus Type:", type_cb);

        QDialogButtonBox* btns = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg);
        connect(btns, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
        connect(btns, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
        form->addRow(btns);

        if (dlg.exec() == QDialog::Accepted) {
            Bus b{};
            b.id = 0;
            b.name = name_ed->text().trimmed().toStdString();
            b.base_kv = kv_sb->value();
            b.type = static_cast<BusType>(type_cb->currentData().toInt());
            if (scene_pos) {
                b.pos_x = layout::SchematicAutoLayout::snap_to_grid(scene_pos->x());
                b.pos_y = layout::SchematicAutoLayout::snap_to_grid(scene_pos->y());
                b.has_position = true;
            } else {
                double max_x = 160.0;
                for (const auto& eb : net_.buses()) max_x = std::max(max_x, eb.pos_x);
                b.pos_x = layout::SchematicAutoLayout::snap_to_grid(max_x + 280.0);
                b.pos_y = 260.0;
                b.has_position = true;
            }
            const int new_id = net_.add_bus(b);
            selected_bus_id_ = new_id;
            rebuild_target_And_relay_combos();
            run_simulation();
            populate_inspector_table();
            statusBar()->showMessage(QString("[OK] Added Bus %1 (%2) at (%3, %4)").arg(new_id).arg(QString::fromStdString(b.name)).arg(b.pos_x).arg(b.pos_y), 4000);
        }
    }

    void prompt_add_line() {
        if (net_.buses().size() < 2) return;
        QDialog dlg(this);
        dlg.setWindowTitle("Add Transmission Line Between Buses");
        QFormLayout* form = new QFormLayout(&dlg);

        QComboBox* from_cb = new QComboBox(&dlg);
        QComboBox* to_cb = new QComboBox(&dlg);
        for (const auto& b : net_.buses()) {
            const QString label = QString("Bus %1: %2 (%3 kV)").arg(b.id).arg(QString::fromStdString(b.name)).arg(b.base_kv, 0, 'f', 1);
            from_cb->addItem(label, b.id);
            to_cb->addItem(label, b.id);
        }
        if (to_cb->count() > 1) to_cb->setCurrentIndex(1);

        QLineEdit* name_ed = new QLineEdit(QString("LINE_%1").arg(net_.lines().size() + 1), &dlg);
        auto make_sb = [&](double val, double max_v) {
            QDoubleSpinBox* sb = new QDoubleSpinBox(&dlg);
            sb->setButtonSymbols(QAbstractSpinBox::NoButtons);
            sb->setRange(0.0001, max_v);
            sb->setDecimals(4);
            sb->setValue(val);
            return sb;
        };
        QDoubleSpinBox* r1_sb = make_sb(0.0100, 2.0);
        QDoubleSpinBox* x1_sb = make_sb(0.0750, 5.0);
        QDoubleSpinBox* x0_sb = make_sb(0.2250, 10.0);
        QDoubleSpinBox* mi_sb = make_sb(20.0, 500.0);

        form->addRow("From Bus:", from_cb);
        form->addRow("To Bus:", to_cb);
        form->addRow("Line Name:", name_ed);
        form->addRow("R1 Positive Seq (pu):", r1_sb);
        form->addRow("X1 Positive Seq (pu):", x1_sb);
        form->addRow("X0 Zero Seq (pu):", x0_sb);
        form->addRow("Length (miles):", mi_sb);

        QDialogButtonBox* btns = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg);
        connect(btns, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
        connect(btns, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
        form->addRow(btns);

        if (dlg.exec() == QDialog::Accepted) {
            const int bf = from_cb->currentData().toInt();
            const int bt = to_cb->currentData().toInt();
            if (bf == bt) return;

            TransmissionLine l{};
            l.id = 0;
            l.name = name_ed->text().trimmed().toStdString();
            l.bus_from = bf;
            l.bus_to = bt;
            l.r1_pu = r1_sb->value(); l.x1_pu = x1_sb->value(); l.b1_pu = 0.015;
            l.r2_pu = l.r1_pu;        l.x2_pu = l.x1_pu;        l.b2_pu = 0.015;
            l.r0_pu = 3.0 * l.r1_pu;  l.x0_pu = x0_sb->value(); l.b0_pu = 0.010;
            l.length_miles = mi_sb->value();
            const int lid = net_.add_line(l);
            selected_line_id_ = lid;
            rebuild_target_And_relay_combos();
            run_simulation();
            populate_inspector_table();
            statusBar()->showMessage(QString("[OK] Added Transmission Line %1 (%2 -> %3)").arg(lid).arg(bf).arg(bt), 4000);
        }
    }

    void prompt_add_transformer() {
        if (net_.buses().size() < 2) return;
        QDialog dlg(this);
        dlg.setWindowTitle("Add 2-Winding Transformer Between Buses");
        QFormLayout* form = new QFormLayout(&dlg);

        QComboBox* pri_cb = new QComboBox(&dlg);
        QComboBox* sec_cb = new QComboBox(&dlg);
        for (const auto& b : net_.buses()) {
            const QString label = QString("Bus %1: %2 (%3 kV)").arg(b.id).arg(QString::fromStdString(b.name)).arg(b.base_kv, 0, 'f', 1);
            pri_cb->addItem(label, b.id);
            sec_cb->addItem(label, b.id);
        }
        if (sec_cb->count() > 1) sec_cb->setCurrentIndex(1);

        QLineEdit* name_ed = new QLineEdit(QString("XFMR_%1").arg(net_.transformers_2w().size() + 1), &dlg);
        QDoubleSpinBox* x1_sb = new QDoubleSpinBox(&dlg);
        x1_sb->setButtonSymbols(QAbstractSpinBox::NoButtons);
        x1_sb->setRange(0.005, 1.0);
        x1_sb->setDecimals(4);
        x1_sb->setValue(0.065);

        form->addRow("Primary Bus:", pri_cb);
        form->addRow("Secondary Bus:", sec_cb);
        form->addRow("Transformer Name:", name_ed);
        form->addRow("Leakage Reactance X1 (pu):", x1_sb);

        QDialogButtonBox* btns = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg);
        connect(btns, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
        connect(btns, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
        form->addRow(btns);

        if (dlg.exec() == QDialog::Accepted) {
            const int bp = pri_cb->currentData().toInt();
            const int bs = sec_cb->currentData().toInt();
            if (bp == bs) return;
            Transformer2W x{};
            x.name = name_ed->text().trimmed().toStdString();
            x.bus_primary = bp;
            x.bus_secondary = bs;
            x.r1_pu = 0.002; x.x1_pu = x1_sb->value();
            x.r0_pu = 0.002; x.x0_pu = x1_sb->value();
            x.conn_primary = WindingConnection::WyeGrounded;
            x.conn_secondary = WindingConnection::WyeGrounded;
            x.has_buried_tertiary_delta = true;
            net_.add_transformer_2w(x);
            run_simulation();
            populate_inspector_table();
        }
    }

    void show_bus_context_menu(int bus_id, const QPoint& global_pos) {
        selected_bus_id_ = bus_id;
        load_equipment_into_inspector();

        QMenu menu(this);
        const auto& b = net_.bus_by_id(bus_id);
        QAction* hdr = menu.addAction(QString("Bus %1: %2 (%3 kV)").arg(b.id).arg(QString::fromStdString(b.name)).arg(b.base_kv, 0, 'f', 1));
        hdr->setEnabled(false);
        menu.addSeparator();

        auto add_fault_act = [&](const QString& label, shortcircuit::FaultType ft) {
            QAction* act = menu.addAction(label);
            connect(act, &QAction::triggered, this, [this, bus_id, ft]() {
                const int t_idx = target_combo_->findData(bus_id);
                if (t_idx >= 0) target_combo_->setCurrentIndex(t_idx);
                const int f_idx = fault_type_combo_->findData(static_cast<int>(ft));
                if (f_idx >= 0) fault_type_combo_->setCurrentIndex(f_idx);
                if (mode_combo_->currentIndex() == 2) mode_combo_->setCurrentIndex(0);
                run_simulation();
            });
        };
        add_fault_act("Apply 3LG Three-Phase Fault at Bus", shortcircuit::FaultType::LLLG);
        add_fault_act("Apply 1LG Phase A-Ground Fault at Bus", shortcircuit::FaultType::LG_A);
        add_fault_act("Apply 2LG Phase BC-Ground Fault at Bus", shortcircuit::FaultType::LLG_BC);

        menu.addSeparator();
        QAction* act_gen = menu.addAction("Attach Synchronous Generator (100 MW) to Bus");
        connect(act_gen, &QAction::triggered, this, [this, bus_id]() {
            Generator g{};
            g.name = "GEN_B" + std::to_string(bus_id);
            g.bus_id = bus_id;
            g.p_mw = 100.0; g.q_mvar = 25.0; g.v_set_pu = 1.02;
            g.xd_sub_pu = 0.12; g.x2_pu = 0.12; g.x0_pu = 0.05; g.grounded = true;
            net_.add_generator(g);
            if (net_.bus_by_id(bus_id).type == BusType::PQ) net_.bus_by_id(bus_id).type = BusType::PV;
            run_simulation();
            populate_inspector_table();
        });

        QAction* act_ibr = menu.addAction("Attach IEEE 2800 Solar/BESS IBR (75 MVA) to Bus");
        connect(act_ibr, &QAction::triggered, this, [this, bus_id]() {
            InverterBasedResource ibr{};
            ibr.name = "IBR_B" + std::to_string(bus_id);
            ibr.bus_id = bus_id;
            ibr.p_mw = 60.0; ibr.q_mvar = 10.0; ibr.mva_rating = 75.0;
            ibr.i_max_pu = 1.20; ibr.k_v1 = 2.0; ibr.k_v2 = 2.0;
            net_.add_ibr(ibr);
            run_simulation();
            populate_inspector_table();
        });

        QAction* act_ld = menu.addAction("Attach Feeder Load (50 MW + j15 MVAr) to Bus");
        connect(act_ld, &QAction::triggered, this, [this, bus_id]() {
            Load ld{};
            ld.name = "LOAD_B" + std::to_string(bus_id);
            ld.bus_id = bus_id;
            ld.p_mw = 50.0; ld.q_mvar = 15.0;
            net_.add_load(ld);
            run_simulation();
            populate_inspector_table();
        });

        if (net_.buses().size() > 1) {
            menu.addSeparator();
            QAction* act_del = menu.addAction("Delete Bus & Connected Branches");
            connect(act_del, &QAction::triggered, this, [this, bus_id]() {
                if (net_.remove_bus(bus_id)) {
                    rebuild_target_And_relay_combos();
                    run_simulation();
                    populate_inspector_table();
                }
            });
        }
        menu.exec(global_pos);
    }

    void show_line_context_menu(int line_id, double pct, const QPoint& global_pos) {
        selected_line_id_ = line_id;
        load_equipment_into_inspector();

        QMenu menu(this);
        QAction* hdr = menu.addAction(QString("Line %1 @ %2% Span").arg(line_id).arg(pct, 0, 'f', 1));
        hdr->setEnabled(false);
        menu.addSeparator();

        auto trigger_line_fault = [this, line_id](double p, shortcircuit::FaultType ft) {
            const int idx = target_combo_->findData(1000 + line_id);
            if (idx >= 0) {
                target_combo_->blockSignals(true);
                target_combo_->setCurrentIndex(idx);
                target_combo_->blockSignals(false);
            }
            const int f_idx = fault_type_combo_->findData(static_cast<int>(ft));
            if (f_idx >= 0) fault_type_combo_->setCurrentIndex(f_idx);
            pct_spin_->setValue(p);
            if (mode_combo_->currentIndex() == 2) mode_combo_->setCurrentIndex(0);
            run_simulation();
        };

        QAction* act_sl_1lg = menu.addAction(QString("Apply 1LG Sliding Fault Here (%1%)").arg(pct, 0, 'f', 1));
        connect(act_sl_1lg, &QAction::triggered, this, [=]() { trigger_line_fault(pct, shortcircuit::FaultType::LG_A); });

        QAction* act_sl_3lg = menu.addAction(QString("Apply 3LG Sliding Fault Here (%1%)").arg(pct, 0, 'f', 1));
        connect(act_sl_3lg, &QAction::triggered, this, [=]() { trigger_line_fault(pct, shortcircuit::FaultType::LLLG); });

        QAction* act_close = menu.addAction("Apply Close-In Fault (5% from From-Bus)");
        connect(act_close, &QAction::triggered, this, [=]() { trigger_line_fault(5.0, shortcircuit::FaultType::LG_A); });

        QAction* act_far = menu.addAction("Apply Remote Line-End Fault (95% from From-Bus)");
        connect(act_far, &QAction::triggered, this, [=]() { trigger_line_fault(95.0, shortcircuit::FaultType::LG_A); });

        menu.addSeparator();
        QAction* act_outage = menu.addAction("Toggle Line In-Service / Outage (N-1 Contingency)");
        connect(act_outage, &QAction::triggered, this, [this, line_id]() {
            for (auto& l : net_.lines_mut()) {
                if (l.id == line_id) {
                    l.in_service = !l.in_service;
                    break;
                }
            }
            run_simulation();
            populate_inspector_table();
        });

        QAction* act_del = menu.addAction("Delete Transmission Line");
        connect(act_del, &QAction::triggered, this, [this, line_id]() {
            if (net_.remove_line(line_id)) {
                rebuild_target_And_relay_combos();
                run_simulation();
                populate_inspector_table();
            }
        });
        menu.exec(global_pos);
    }

    void show_canvas_context_menu(const QPointF& scene_pt, const QPoint& global_pos) {
        QMenu menu(this);
        QAction* act_bus = menu.addAction("Add New Busbar Here...");
        connect(act_bus, &QAction::triggered, this, [this, scene_pt]() { prompt_add_bus(scene_pt); });

        QAction* act_line = menu.addAction("Add Transmission Line Between Buses...");
        connect(act_line, &QAction::triggered, this, [this]() { prompt_add_line(); });

        QAction* act_xfmr = menu.addAction("Add 2-Winding Transformer Between Buses...");
        connect(act_xfmr, &QAction::triggered, this, [this]() { prompt_add_transformer(); });

        menu.addSeparator();
        QAction* act_layout = menu.addAction("Run Topological Auto-Layout (Ctrl+L)");
        connect(act_layout, &QAction::triggered, this, [this]() {
            layout::SchematicAutoLayout::compute_layout(net_, true);
            draw_oneline_scene();
            view_->fit_schematic();
        });

        QAction* act_fit = menu.addAction("Fit Schematic to Window (Ctrl+0)");
        connect(act_fit, &QAction::triggered, this, [this]() { view_->fit_schematic(); });

        menu.exec(global_pos);
    }

    void populate_inspector_table() {
        if (!inspector_table_) return;
        std::vector<std::pair<QString, QString>> rows;

        rows.push_back({"Network Topology", QString("%1 Buses, %2 Lines, %3 Xfmrs")
            .arg(net_.buses().size()).arg(net_.lines().size()).arg(net_.transformers_2w().size())});
        rows.push_back({"System Base MVA", fmt_num(net_.base_mva(), 1) + " MVA (" + fmt_num(net_.frequency_hz(), 0) + " Hz)"});
        rows.push_back({"Compute Device", QString::fromStdString(gpu_backend_.device_info().device_name)});
        rows.push_back({"Active Fault Z1_th", QString("%1 + j%2 pu").arg(last_fault_.z1_thevenin_pu.real(), 0, 'f', 4).arg(last_fault_.z1_thevenin_pu.imag(), 0, 'f', 4)});
        rows.push_back({"Active Fault Z0_th", QString("%1 + j%2 pu").arg(last_fault_.z0_thevenin_pu.real(), 0, 'f', 4).arg(last_fault_.z0_thevenin_pu.imag(), 0, 'f', 4)});
        rows.push_back({"Driving-Point X/R", fmt_num(last_fault_.xr_ratio, 2)});
        rows.push_back({"Fault Phase |Ia|", fmt_num(std::abs(last_fault_.i_fault_abc_amps.a), 1) + " A"});
        rows.push_back({"Fault Residual 3I0", fmt_num(std::abs(last_fault_.i_fault_abc_amps.residual_3i0()), 1) + " A"});
        rows.push_back({"Stepped-Event Clear", fmt_num(last_stepped_event_.total_clearing_time_sec, 3) + " s (" + fmt_num(last_stepped_event_.total_clearing_cycles, 1) + " cyc)"});
        rows.push_back({"Arc-Flash Energy", fmt_num(last_arc_flash_.incident_energy_cal_cm2, 2) + " cal/cm^2 (PPE Cat " + QString::number(last_arc_flash_.ppe_category) + ")"});

        inspector_table_->setRowCount(static_cast<int>(rows.size()));
        for (int r = 0; r < static_cast<int>(rows.size()); ++r) {
            inspector_table_->setItem(r, 0, new QTableWidgetItem(rows[r].first));
            inspector_table_->setItem(r, 1, new QTableWidgetItem(rows[r].second));
        }
        inspector_table_->setColumnWidth(0, 175);
    }

    void setup_stepped_event_timer() {
        anim_timer_ = new QTimer(this);
        connect(anim_timer_, &QTimer::timeout, this, [this]() {
            if (anim_step_ >= static_cast<int>(last_stepped_event_.timeline.size())) {
                anim_timer_->stop();
                return;
            }
            const auto& ev = last_stepped_event_.timeline[anim_step_];
            if (ev.event_type == protection::SteppedEventType::BreakerOpened) {
                breaker_open_map_[ev.relay_group_id] = true;
                draw_oneline_scene();
            }
            stepped_table_->selectRow(anim_step_);
            ++anim_step_;
        });
    }

    void start_stepped_event_animation() {
        breaker_open_map_.clear();
        anim_step_ = 0;
        draw_oneline_scene();
        anim_timer_->start(450);
    }

    void run_simulation() {
        if (anim_timer_) anim_timer_->stop();
        breaker_open_map_.clear();

        layout::SchematicAutoLayout::compute_layout(net_, false);

        powerflow::PowerFlowOptions pf_opts{};
        pf_opts.method = powerflow::PowerFlowMethod::NewtonRaphson;
        last_pf_ = powerflow::PowerFlowSolver::solve(net_, pf_opts);

        const int target_code = target_combo_ ? target_combo_->currentData().toInt() : 1;
        const auto ftype = static_cast<shortcircuit::FaultType>(
            fault_type_combo_ ? fault_type_combo_->currentData().toInt() : static_cast<int>(shortcircuit::FaultType::LG_A));
        const double pct = pct_spin_ ? pct_spin_->value() : 50.0;
        const double rf_ohms = rf_spin_ ? rf_spin_->value() : 0.0;

        shortcircuit::FaultSpec spec{};
        if (target_code > 1000) {
            const int line_id = target_code - 1000;
            spec = shortcircuit::FaultSpec::sliding_fault(line_id, pct, ftype);
            if (pct_slider_) pct_slider_->setEnabled(true);
            if (pct_spin_) pct_spin_->setEnabled(true);
        } else {
            const int bus_id = net_.bus_index(target_code) ? target_code : net_.buses().front().id;
            spec = shortcircuit::FaultSpec::bus_fault(bus_id, ftype);
            if (pct_slider_) pct_slider_->setEnabled(false);
            if (pct_spin_) pct_spin_->setEnabled(false);
        }

        if (rf_ohms > 1e-6) {
            spec.use_physical_ohms = true;
            spec.r_fault_ohms = rf_ohms;
            spec.x_fault_ohms = 0.0;
        }

        shortcircuit::ShortCircuitOptions sc_opts{};
        sc_opts.pre_fault = (prefault_combo_ && prefault_combo_->currentIndex() == 1)
            ? shortcircuit::PreFaultCondition::PowerFlow
            : shortcircuit::PreFaultCondition::FlatStart;

        last_fault_ = shortcircuit::ShortCircuitSolver::simulate_fault(net_, spec, sc_opts);
        last_stepped_event_ = protection::ProtectionEngine::run_stepped_event(net_, relays_, spec, sc_opts);

        if (mode_combo_ && mode_combo_->currentIndex() == 1) {
            for (const auto& ev : last_stepped_event_.timeline) {
                if (ev.event_type == protection::SteppedEventType::BreakerOpened) {
                    breaker_open_map_[ev.relay_group_id] = true;
                }
            }
        }

        int af_bus = net_.buses().front().id;
        if (target_code <= 1000 && net_.bus_index(target_code)) {
            af_bus = target_code;
        } else if (target_code > 1000) {
            for (const auto& l : net_.lines()) {
                if (l.id == target_code - 1000) { af_bus = l.bus_to; break; }
            }
        }
        const double clear_sec = std::max(0.05, last_stepped_event_.total_clearing_time_sec);
        last_arc_flash_ = shortcircuit::BreakerDutyAnalyzer::evaluate_arc_flash_ieee1584(
            net_, af_bus, clear_sec, 36.0, 152.0, sc_opts);

        if (banner_ && target_combo_) {
            const bool high_energy = (last_arc_flash_.incident_energy_cal_cm2 > 4.0);
            banner_->update_banner(
                high_energy ? "[WARNING]" : "[NOTICE]",
                QString("Active Study: %1 | Clearing Time = %2 s (%3 cyc) | Bus %4 Arc-Flash = %5 cal/cm^2 (PPE Cat %6) | Drag any busbar to edit layout")
                    .arg(target_combo_->currentText())
                    .arg(last_stepped_event_.total_clearing_time_sec, 0, 'f', 3)
                    .arg(last_stepped_event_.total_clearing_cycles, 0, 'f', 1)
                    .arg(af_bus)
                    .arg(last_arc_flash_.incident_energy_cal_cm2, 0, 'f', 2)
                    .arg(last_arc_flash_.ppe_category),
                high_energy);
        }

        if (!suppress_scene_rebuild_) {
            draw_oneline_scene();
        }
        update_rx_and_tcc_plots();
        populate_tables(sc_opts);

        statusBar()->showMessage(
            QString("[READY] Solved <1 ms (%1 Buses, %2 Lines) | Fault |Ia| = %3 A | 3I0 = %4 A | X/R = %5 | Compute: %6")
                .arg(net_.buses().size())
                .arg(net_.lines().size())
                .arg(std::abs(last_fault_.i_fault_abc_amps.a), 0, 'f', 1)
                .arg(std::abs(last_fault_.i_fault_abc_amps.residual_3i0()), 0, 'f', 1)
                .arg(last_fault_.xr_ratio, 0, 'f', 2)
                .arg(QString::fromStdString(gpu_backend_.device_info().device_name)));
    }

    void update_rx_and_tcc_plots() {
        if (!rx_widget_ || !tcc_widget_) return;

        const int target_code = target_combo_->currentData().toInt();
        const int active_line_id = (target_code > 1000) ? (target_code - 1000) : selected_line_id_;

        double line_kv = 138.0;
        Complex z_line_pu{0.012, 0.080};
        for (const auto& l : net_.lines()) {
            if (l.id == active_line_id) {
                z_line_pu = l.z1_pu();
                if (net_.bus_index(l.bus_from)) {
                    line_kv = net_.bus_by_id(l.bus_from).base_kv;
                }
                break;
            }
        }
        const double z_base = units::base_impedance_ohms(net_.base_mva(), line_kv);
        const Complex z_line_ohms = z_line_pu * z_base;

        Complex z_app_from{999.0, 999.0};
        Complex z_app_to{999.0, 999.0};
        QString lbl_from = QString("From L%1").arg(active_line_id);
        QString lbl_to = QString("To L%1").arg(active_line_id);

        for (const auto& br : last_fault_.branch_contributions) {
            if (!br.is_transformer && br.branch_id == active_line_id) {
                z_app_from = br.z1_apparent_from_pu * z_base;
                for (const auto& bs : last_fault_.bus_states) {
                    if (bs.bus_id == br.bus_to && std::abs(br.i_to_012_pu.v1) > 1e-6) {
                        z_app_to = (bs.v_012_pu.v1 / br.i_to_012_pu.v1) * z_base;
                    }
                }
                break;
            }
        }

        double z1_r = 0.80 * std::abs(z_line_ohms);
        double z2_r = 1.25 * std::abs(z_line_ohms);
        double z3_r = 2.20 * std::abs(z_line_ohms);
        if (!relays_.empty() && relays_[0].distance_zones.size() >= 2) {
            z1_r = relays_[0].distance_zones[0].reach_ohms;
            z2_r = relays_[0].distance_zones[1].reach_ohms;
            z3_r = z2_r * 1.6;
        }

        rx_widget_->update_loci(
            z_line_ohms,
            z1_r, z2_r, z3_r, angle_deg(z_line_ohms),
            z_app_from, z_app_to,
            lbl_from, lbl_to,
            mode_combo_->currentIndex() != 2);

        if (relays_.size() >= 2 && !relays_[0].oc_elements.empty() && !relays_[1].oc_elements.empty()) {
            tcc_widget_->update_settings(
                relays_[0].oc_elements[0],
                relays_[1].oc_elements[0],
                mode_combo_->currentIndex() == 2 ? 0.0 : last_fault_.max_phase_fault_amps);
        }
    }

    // ========================================================================
    // Dynamic Topological CAD One-Line Renderer (Works for ANY NetworkModel)
    // ========================================================================
    void draw_oneline_scene() {
        if (!scene_) return;
        scene_->clear();
        if (net_.buses().empty()) return;

        const bool is_pf = (mode_combo_ && mode_combo_->currentIndex() == 2);
        const int target_code = target_combo_ ? target_combo_->currentData().toInt() : 1;

        // Compute dynamic canvas bounds from bus positions
        double min_x = 1e9, max_x = -1e9, min_y = 1e9, max_y = -1e9;
        for (const auto& b : net_.buses()) {
            min_x = std::min(min_x, b.pos_x);
            max_x = std::max(max_x, b.pos_x);
            min_y = std::min(min_y, b.pos_y);
            max_y = std::max(max_y, b.pos_y);
        }
        const double pad = 260.0;
        const double gx0 = std::floor((min_x - pad) / 200.0) * 200.0;
        const double gx1 = std::ceil((max_x + pad) / 200.0) * 200.0;
        const double gy0 = std::floor((min_y - pad) / 200.0) * 200.0;
        const double gy1 = std::ceil((max_y + pad) / 200.0) * 200.0;
        scene_->setSceneRect(gx0, gy0, gx1 - gx0, gy1 - gy0);

        // 1. CAD Background Grid (40 px minor, 200 px major)
        for (double x = gx0; x <= gx1; x += 40.0) {
            const bool major = (std::abs(std::fmod(x, 200.0)) < 1.0);
            QGraphicsLineItem* gl = scene_->addLine(x, gy0, x, gy1,
                QPen(major ? QColor(0x25, 0x25, 0x29) : QColor(0x1c, 0x1c, 0x20), 1.0));
            gl->setZValue(-20);
        }
        for (double y = gy0; y <= gy1; y += 40.0) {
            const bool major = (std::abs(std::fmod(y, 200.0)) < 1.0);
            QGraphicsLineItem* gl = scene_->addLine(gx0, y, gx1, y,
                QPen(major ? QColor(0x25, 0x25, 0x29) : QColor(0x1c, 0x1c, 0x20), 1.0));
            gl->setZValue(-20);
        }

        // 2. Dynamic Substation Bounding Boxes (Grouped by substation_id > 0)
        for (const auto& sub : net_.substations()) {
            double sx0 = 1e9, sx1 = -1e9, sy0 = 1e9, sy1 = -1e9;
            int count = 0;
            for (const auto& b : net_.buses()) {
                if (b.substation_id == sub.id) {
                    sx0 = std::min(sx0, b.pos_x - 115.0);
                    sx1 = std::max(sx1, b.pos_x + 115.0);
                    sy0 = std::min(sy0, b.pos_y - 105.0);
                    sy1 = std::max(sy1, b.pos_y + 150.0);
                    ++count;
                }
            }
            if (count > 0) {
                QGraphicsRectItem* frame = scene_->addRect(sx0, sy0, sx1 - sx0, sy1 - sy0,
                    QPen(QColor(0x3f, 0x3f, 0x46), 1.2, Qt::DashLine),
                    QBrush(QColor(0x1a, 0x1b, 0x1e, 125)));
                frame->setZValue(-10);

                QGraphicsRectItem* hdr = scene_->addRect(sx0, sy0, sx1 - sx0, 20,
                    QPen(QColor(0x3f, 0x3f, 0x46), 1.0),
                    QBrush(QColor(0x25, 0x25, 0x26)));
                hdr->setZValue(-9);

                QGraphicsTextItem* txt = scene_->addText(
                    QString("SUBSTATION %1: %2").arg(sub.id).arg(QString::fromStdString(sub.name)),
                    QFont("Segoe UI", 7.5, QFont::Bold));
                txt->setDefaultTextColor(QColor(0x94, 0xa3, 0xb8));
                txt->setPos(sx0 + 6, sy0 - 1);
                txt->setZValue(-8);
            }
        }

        // 3. Group parallel lines between identical bus pairs so multi-circuit corridors offset cleanly
        std::map<std::pair<int, int>, std::vector<const TransmissionLine*>> pair_groups;
        for (const auto& l : net_.lines()) {
            const int u = std::min(l.bus_from, l.bus_to);
            const int v = std::max(l.bus_from, l.bus_to);
            pair_groups[{u, v}].push_back(&l);
        }

        struct LineEndpointGeom {
            QPointF p_from;
            QPointF p_to;
            QPointF p_mid;
        };
        std::unordered_map<int, LineEndpointGeom> line_geom;

        for (const auto& kv : pair_groups) {
            const auto& group = kv.second;
            const int m = static_cast<int>(group.size());
            for (int idx = 0; idx < m; ++idx) {
                const TransmissionLine* l = group[idx];
                if (!net_.bus_index(l->bus_from) || !net_.bus_index(l->bus_to)) continue;
                const auto& bf = net_.bus_by_id(l->bus_from);
                const auto& bt = net_.bus_by_id(l->bus_to);

                const double offset_scalar = (static_cast<double>(idx) - 0.5 * static_cast<double>(m - 1)) * 48.0;
                const double dx = bt.pos_x - bf.pos_x;
                const double dy = bt.pos_y - bf.pos_y;
                const double len = std::hypot(dx, dy);

                QPointF p1(bf.pos_x, bf.pos_y);
                QPointF p2(bt.pos_x, bt.pos_y);
                if (len > 1.0) {
                    // If mostly horizontal, attach along vertical busbar spine (-32..+32); otherwise normal offset
                    if (std::abs(dx) >= std::abs(dy) * 0.6) {
                        p1.ry() += std::clamp(offset_scalar, -42.0, 42.0);
                        p2.ry() += std::clamp(offset_scalar, -42.0, 42.0);
                    } else {
                        const double nx = -dy / len;
                        const double ny = dx / len;
                        p1 += QPointF(nx * offset_scalar, ny * offset_scalar);
                        p2 += QPointF(nx * offset_scalar, ny * offset_scalar);
                    }
                }
                const QPointF pmid = 0.5 * (p1 + p2);
                line_geom[l->id] = {p1, p2, pmid};

                const QColor col = l->in_service ? kv_class_color(bf.base_kv) : QColor(0x52, 0x52, 0x5b);
                const bool is_active = (target_code == 1000 + l->id);
                if (is_active && !is_pf) {
                    scene_->addLine(QLineF(p1, p2), QPen(QColor(0x00, 0x7a, 0xcc, 95), 9.0));
                }

                QGraphicsLineItem* ln = scene_->addLine(QLineF(p1, p2),
                    QPen(col, 2.8, l->in_service ? Qt::SolidLine : Qt::DashLine));
                ln->setCursor(Qt::PointingHandCursor);
                ln->setData(0, 2);
                ln->setData(1, l->id);
                ln->setData(2, p1.x());
                ln->setData(3, p1.y());
                ln->setData(4, p2.x());
                ln->setData(5, p2.y());
                ln->setZValue(1);

                // Line Callout Badge at Midpoint
                const QString badge_str = QString("L%1: %2 (%3 mi)%4")
                    .arg(l->id)
                    .arg(QString::fromStdString(l->name))
                    .arg(l->length_miles, 0, 'f', 0)
                    .arg(l->in_service ? "" : " [OUT]");
                const double bw = std::max(128.0, static_cast<double>(badge_str.size()) * 6.2 + 12.0);
                const double by_off = (offset_scalar < 0.0) ? -22.0 : 6.0;
                QGraphicsRectItem* lbl_bg = scene_->addRect(pmid.x() - 0.5 * bw, pmid.y() + by_off, bw, 17,
                    QPen(l->id == selected_line_id_ ? QColor(0x00, 0x7a, 0xcc) : QColor(0x3f, 0x3f, 0x46), 1.0),
                    QBrush(QColor(0x25, 0x25, 0x26, 235)));
                lbl_bg->setZValue(2);

                QGraphicsTextItem* t = scene_->addText(badge_str, QFont("Consolas", 7.5, QFont::Bold));
                t->setDefaultTextColor(l->in_service ? QColor(0xcb, 0xd5, 0xe1) : QColor(0xf8, 0x71, 0x71));
                t->setPos(pmid.x() - 0.5 * bw + 4, pmid.y() + by_off - 2);
                t->setZValue(3);

                // Terminal Current Callout Pills (when line is sufficiently long)
                if (!is_pf && len >= 210.0 && l->in_service) {
                    for (const auto& br : last_fault_.branch_contributions) {
                        if (!br.is_transformer && br.branch_id == l->id) {
                            const QPointF pf_pill = p1 + 0.23 * (p2 - p1);
                            const QPointF pt_pill = p1 + 0.77 * (p2 - p1);

                            auto draw_pill = [&](const QPointF& c, const QColor& bcol, const QString& txt_s) {
                                QGraphicsRectItem* bg = scene_->addRect(c.x() - 54, c.y() - 9, 108, 17,
                                    QPen(bcol, 1.0), QBrush(QColor(0x18, 0x18, 0x1b, 235)));
                                bg->setZValue(4);
                                QGraphicsTextItem* ti = scene_->addText(txt_s, QFont("Consolas", 7));
                                ti->setDefaultTextColor(QColor(0xe2, 0xe8, 0xf0));
                                ti->setPos(c.x() - 51, c.y() - 11);
                                ti->setZValue(5);
                            };
                            draw_pill(pf_pill, QColor(0x38, 0xbd, 0xf8),
                                      QString("Ia-> %1A ∠%2°")
                                          .arg(std::abs(br.i_from_abc_amps.a), 0, 'f', 0)
                                          .arg(angle_deg(br.i_from_abc_amps.a), 0, 'f', 0));
                            draw_pill(pt_pill, QColor(0xa8, 0x55, 0xf7),
                                      QString("<-Ia %1A ∠%2°")
                                          .arg(std::abs(br.i_to_abc_amps.a), 0, 'f', 0)
                                          .arg(angle_deg(br.i_to_abc_amps.a), 0, 'f', 0));
                            break;
                        }
                    }
                }
            }
        }

        // 4. Dynamic Mutual Coupling Indicators between Coupled Lines
        for (const auto& m : net_.mutuals()) {
            if (line_geom.count(m.line1_id) && line_geom.count(m.line2_id)) {
                const QPointF m1 = line_geom[m.line1_id].p_mid;
                const QPointF m2 = line_geom[m.line2_id].p_mid;
                const QPointF mc = 0.5 * (m1 + m2);
                scene_->addLine(QLineF(m1, m2), QPen(QColor(0xf4, 0x3f, 0x5e), 1.5, Qt::DashLine));
                QGraphicsRectItem* mc_rect = scene_->addRect(mc.x() - 78, mc.y() - 10, 156, 20,
                    QPen(QColor(0xf4, 0x3f, 0x5e), 1.1), QBrush(QColor(0x25, 0x25, 0x26, 245)));
                mc_rect->setZValue(3);
                QGraphicsTextItem* mc_txt = scene_->addText(
                    QString("Z0M = %1+j%2 pu").arg(m.rm0_pu, 0, 'f', 3).arg(m.xm0_pu, 0, 'f', 3),
                    QFont("Consolas", 7.5, QFont::Bold));
                mc_txt->setDefaultTextColor(QColor(0xfb, 0x71, 0x85));
                mc_txt->setPos(mc.x() - 73, mc.y() - 11);
                mc_txt->setZValue(4);
            }
        }

        // 5. Dynamic Relay Group Breakers at Protected Line Terminals
        for (const auto& rg : relays_) {
            if (!line_geom.count(rg.branch_id)) continue;
            const auto& lg = line_geom[rg.branch_id];
            const QPointF b_pt = rg.at_from_terminal
                ? (lg.p_from + 0.09 * (lg.p_to - lg.p_from))
                : (lg.p_to + 0.09 * (lg.p_from - lg.p_to));
            const bool is_open = breaker_open_map_[rg.id];
            const QColor col = is_open ? QColor(0xf4, 0x43, 0x36) : QColor(0x10, 0xb9, 0x81);
            QGraphicsRectItem* r = scene_->addRect(b_pt.x() - 8, b_pt.y() - 8, 16, 16,
                QPen(Qt::white, 1.2), QBrush(col));
            r->setZValue(6);

            const QString state_txt = is_open ? QString("RG%1 [OPEN]").arg(rg.id) : QString("RG%1").arg(rg.id);
            QGraphicsTextItem* t = scene_->addText(state_txt, QFont("Consolas", 7.5, QFont::Bold));
            t->setDefaultTextColor(is_open ? QColor(0xfc, 0xa5, 0xa5) : QColor(0xa7, 0xf3, 0xd0));
            t->setPos(b_pt.x() - 14, b_pt.y() - 26);
            t->setZValue(6);
        }

        // 6. Dynamic 2-Winding Transformers
        for (const auto& x : net_.transformers_2w()) {
            if (!net_.bus_index(x.bus_primary) || !net_.bus_index(x.bus_secondary)) continue;
            const auto& bp = net_.bus_by_id(x.bus_primary);
            const auto& bs = net_.bus_by_id(x.bus_secondary);
            const QPointF p1(bp.pos_x, bp.pos_y);
            const QPointF p2(bs.pos_x, bs.pos_y);
            const QPointF pm = 0.5 * (p1 + p2);
            const double len = std::hypot(p2.x() - p1.x(), p2.y() - p1.y());
            if (len > 1.0) {
                const QPointF u = (p2 - p1) / len;
                scene_->addLine(QLineF(p1, pm - u * 18.0), QPen(QColor(0x94, 0xa3, 0xb8), 2.4));
                scene_->addLine(QLineF(pm + u * 18.0, p2), QPen(QColor(0x94, 0xa3, 0xb8), 2.4));
                const QPointF c1 = pm - u * 8.0;
                const QPointF c2 = pm + u * 8.0;
                scene_->addEllipse(c1.x() - 13, c1.y() - 13, 26, 26,
                    QPen(kv_class_color(bp.base_kv), 2.2), QBrush(QColor(0x1e, 0x1e, 0x1e)));
                scene_->addEllipse(c2.x() - 13, c2.y() - 13, 26, 26,
                    QPen(kv_class_color(bs.base_kv), 2.2), QBrush(Qt::NoBrush));

                QGraphicsTextItem* t1 = scene_->addText(QString::fromStdString(x.name), QFont("Segoe UI", 7.5, QFont::Bold));
                t1->setDefaultTextColor(QColor(0xe2, 0xe8, 0xf0));
                t1->setPos(pm.x() - 32, pm.y() - 34);
            }
        }

        // 7. Dynamic Synchronous Generators, IEEE 2800 IBRs & Feeder Loads Attached to Bus Top/Side Taps
        for (const auto& g : net_.generators()) {
            if (!net_.bus_index(g.bus_id)) continue;
            const auto& b = net_.bus_by_id(g.bus_id);
            const double gx = b.pos_x;
            const double gy = b.pos_y - 90.0;
            scene_->addLine(gx, b.pos_y - 50.0, gx, gy + 18.0, QPen(QColor(0x10, 0xb9, 0x81), 2.4));
            scene_->addEllipse(gx - 18, gy - 18, 36, 36, QPen(QColor(0x10, 0xb9, 0x81), 2.2), QBrush(QColor(0x25, 0x25, 0x26)));
            QGraphicsTextItem* st = scene_->addText(QString("G%1").arg(g.id), QFont("Consolas", 8.5, QFont::Bold));
            st->setDefaultTextColor(QColor(0x10, 0xb9, 0x81));
            st->setPos(gx - 11, gy - 10);

            QGraphicsTextItem* dt = scene_->addText(QString("%1 MW").arg(g.p_mw, 0, 'f', 0), QFont("Consolas", 7.5));
            dt->setDefaultTextColor(QColor(0x94, 0xa3, 0xb8));
            dt->setPos(gx + 20, gy - 8);
        }

        for (const auto& ibr : net_.ibrs()) {
            if (!net_.bus_index(ibr.bus_id)) continue;
            const auto& b = net_.bus_by_id(ibr.bus_id);
            const double ix = b.pos_x;
            const double iy = b.pos_y - 90.0;
            scene_->addLine(ix, b.pos_y - 50.0, ix, iy + 18.0, QPen(QColor(0xa8, 0x55, 0xf7), 2.4));
            scene_->addRect(ix - 18, iy - 18, 36, 36, QPen(QColor(0xa8, 0x55, 0xf7), 2.2), QBrush(QColor(0x25, 0x25, 0x26)));
            QGraphicsTextItem* st = scene_->addText("IBR", QFont("Consolas", 8, QFont::Bold));
            st->setDefaultTextColor(QColor(0xd8, 0xb4, 0xfe));
            st->setPos(ix - 13, iy - 10);

            QGraphicsTextItem* dt = scene_->addText(QString("%1 MVA").arg(ibr.mva_rating, 0, 'f', 0), QFont("Consolas", 7.5));
            dt->setDefaultTextColor(QColor(0x94, 0xa3, 0xb8));
            dt->setPos(ix + 21, iy - 8);
        }

        // 8. Interactive Draggable Busbars (DraggableBusNode)
        for (const auto& b : net_.buses()) {
            QString r1, r2, r3;
            if (is_pf) {
                r1 = QString("V  : %1 pu (%2 kV)").arg(b.v_mag_pu, 0, 'f', 4).arg(b.v_mag_pu * b.base_kv, 0, 'f', 1);
                r2 = QString("Ang: %1 deg").arg(b.v_ang_deg, 0, 'f', 2);
                for (const auto& pfb : last_pf_.bus_results) {
                    if (pfb.bus_id == b.id) {
                        r3 = QString("P=%1 MW | Q=%2 MVAr").arg(pfb.p_gen_mw - pfb.p_load_mw, 0, 'f', 1).arg(pfb.q_gen_mvar - pfb.q_load_mvar, 0, 'f', 1);
                        break;
                    }
                }
            } else {
                for (const auto& bs : last_fault_.bus_states) {
                    if (bs.bus_id == b.id) {
                        r1 = QString("Va: %1 kV ∠%2°").arg(std::abs(bs.v_abc_kv_ln.a), 0, 'f', 1).arg(angle_deg(bs.v_abc_kv_ln.a), 0, 'f', 0);
                        r2 = QString("Vb: %1 kV | Vc: %2 kV").arg(std::abs(bs.v_abc_kv_ln.b), 0, 'f', 1).arg(std::abs(bs.v_abc_kv_ln.c), 0, 'f', 1);
                        r3 = QString("V1: %1 pu | 3V0: %2 pu").arg(std::abs(bs.v_012_pu.v1), 0, 'f', 3).arg(3.0 * std::abs(bs.v_012_pu.v0), 0, 'f', 3);
                        break;
                    }
                }
            }

            DraggableBusNode* node = new DraggableBusNode(
                b.id,
                QString::fromStdString(b.name),
                b.base_kv,
                b.pos_x,
                b.pos_y,
                kv_class_color(b.base_kv),
                r1, r2, r3,
                target_code == b.id && !is_pf,
                selected_bus_id_ == b.id);

            node->on_bus_moved = [this](int moved_bus_id, double nx, double ny) {
                if (!net_.bus_index(moved_bus_id)) return;
                auto& mb = net_.bus_by_id(moved_bus_id);
                if (std::abs(mb.pos_x - nx) < 1e-3 && std::abs(mb.pos_y - ny) < 1e-3) return;
                mb.pos_x = nx;
                mb.pos_y = ny;
                mb.has_position = true;
                QTimer::singleShot(0, this, [this]() { draw_oneline_scene(); });
            };
            scene_->addItem(node);
        }

        // 9. Active Fault Reticle & Vector Lightning Marker
        if (!is_pf) {
            QPointF f_pt(net_.buses().front().pos_x, net_.buses().front().pos_y);
            const double pct = (pct_spin_ ? pct_spin_->value() : 50.0) / 100.0;
            if (target_code > 1000 && line_geom.count(target_code - 1000)) {
                const auto& lg = line_geom[target_code - 1000];
                f_pt = lg.p_from + pct * (lg.p_to - lg.p_from);
            } else if (net_.bus_index(target_code)) {
                const auto& b = net_.bus_by_id(target_code);
                f_pt = QPointF(b.pos_x, b.pos_y);
            }

            QGraphicsEllipseItem* ring = scene_->addEllipse(
                f_pt.x() - 13, f_pt.y() - 13, 26, 26,
                QPen(QColor(0xf4, 0x43, 0x36), 2.0),
                QBrush(QColor(0xf4, 0x43, 0x36, 55)));
            ring->setZValue(10);

            QPolygonF bolt;
            bolt << QPointF(0, -18) << QPointF(-8, -2) << QPointF(-1, -2)
                 << QPointF(-6, 15) << QPointF(9, -4) << QPointF(2, -4);
            bolt.translate(f_pt);
            QGraphicsPolygonItem* bolt_item = scene_->addPolygon(
                bolt, QPen(Qt::white, 1.2), QBrush(QColor(0xf4, 0x43, 0x36)));
            bolt_item->setZValue(11);

            const QRectF tag_rect(f_pt.x() - 78, f_pt.y() - 42, 156, 20);
            QGraphicsRectItem* f_tag = scene_->addRect(
                tag_rect, QPen(QColor(0xf4, 0x43, 0x36), 1.3), QBrush(QColor(0x25, 0x25, 0x26, 245)));
            f_tag->setZValue(12);

            QGraphicsTextItem* f_txt = scene_->addText(
                QString("[FAULT] |I| = %1 A").arg(last_fault_.max_phase_fault_amps, 0, 'f', 0),
                QFont("Consolas", 8, QFont::Bold));
            f_txt->setDefaultTextColor(QColor(0xfc, 0xa5, 0xa5));
            f_txt->setPos(tag_rect.left() + 5, tag_rect.top() - 1);
            f_txt->setZValue(13);
        }
    }

    void populate_tables(const shortcircuit::ShortCircuitOptions& sc_opts) {
        if (!arc_flash_banner_) return;
        arc_flash_banner_->setText(
            QString("[IEEE 1584-2018 ARC-FLASH] Bus %1 | Bolted: %2 kA | Arcing: %3 kA | Clearing: %4 s (%5 cyc) | Incident Energy: %6 cal/cm^2 | AFB: %7 in | PPE Category: %8")
                .arg(last_arc_flash_.bus_id)
                .arg(last_arc_flash_.bolted_fault_ka, 0, 'f', 2)
                .arg(last_arc_flash_.estimated_arcing_current_ka, 0, 'f', 2)
                .arg(last_stepped_event_.total_clearing_time_sec, 0, 'f', 3)
                .arg(last_stepped_event_.total_clearing_cycles, 0, 'f', 1)
                .arg(last_arc_flash_.incident_energy_cal_cm2, 0, 'f', 2)
                .arg(last_arc_flash_.arc_flash_boundary_inches, 0, 'f', 1)
                .arg(last_arc_flash_.ppe_category));

        stepped_table_->setRowCount(static_cast<int>(last_stepped_event_.timeline.size()));
        for (int r = 0; r < static_cast<int>(last_stepped_event_.timeline.size()); ++r) {
            const auto& ev = last_stepped_event_.timeline[r];
            stepped_table_->setItem(r, 0, new QTableWidgetItem(
                QString("Step %1: %2").arg(ev.step_index).arg(QString::fromStdString(ev.relay_group_name))));
            stepped_table_->setItem(r, 1, new QTableWidgetItem(fmt_num(ev.time_sec, 3)));
            stepped_table_->setItem(r, 2, new QTableWidgetItem(fmt_num(ev.time_cycles, 1)));
            stepped_table_->setItem(r, 3, new QTableWidgetItem(QString::fromStdString(ev.element_id)));
            stepped_table_->setItem(r, 4, new QTableWidgetItem(fmt_num(ev.fault_current_amps, 1)));
            stepped_table_->setItem(r, 5, new QTableWidgetItem(QString::fromStdString(ev.description)));
        }
        stepped_table_->setColumnWidth(0, 185);

        bus_table_->setRowCount(static_cast<int>(last_fault_.bus_states.size()));
        for (int r = 0; r < static_cast<int>(last_fault_.bus_states.size()); ++r) {
            const auto& bs = last_fault_.bus_states[r];
            bus_table_->setItem(r, 0, new QTableWidgetItem(QString("Bus %1: %2").arg(bs.bus_id).arg(QString::fromStdString(bs.bus_name))));
            bus_table_->setItem(r, 1, new QTableWidgetItem(fmt_num(bs.base_kv, 1)));
            bus_table_->setItem(r, 2, new QTableWidgetItem(fmt_phasor(bs.v_abc_kv_ln.a, 2, 1)));
            bus_table_->setItem(r, 3, new QTableWidgetItem(fmt_phasor(bs.v_abc_kv_ln.b, 2, 1)));
            bus_table_->setItem(r, 4, new QTableWidgetItem(fmt_phasor(bs.v_abc_kv_ln.c, 2, 1)));
            bus_table_->setItem(r, 5, new QTableWidgetItem(fmt_phasor(bs.v_012_pu.v1, 4, 1)));
            bus_table_->setItem(r, 6, new QTableWidgetItem(fmt_num(std::abs(bs.v_012_pu.v2), 4)));
            bus_table_->setItem(r, 7, new QTableWidgetItem(fmt_num(std::abs(bs.v_012_pu.v0), 4)));

            QString pf_str = "-";
            for (const auto& pfb : last_pf_.bus_results) {
                if (pfb.bus_id == bs.bus_id) {
                    pf_str = QString("P_gen=%1 / P_ld=%2").arg(pfb.p_gen_mw, 0, 'f', 1).arg(pfb.p_load_mw, 0, 'f', 1);
                    break;
                }
            }
            bus_table_->setItem(r, 8, new QTableWidgetItem(pf_str));
        }
        bus_table_->setColumnWidth(0, 185);
        bus_table_->setColumnWidth(2, 145);
        bus_table_->setColumnWidth(3, 145);
        bus_table_->setColumnWidth(4, 145);
        bus_table_->setColumnWidth(5, 145);

        branch_table_->setRowCount(static_cast<int>(last_fault_.branch_contributions.size()));
        for (int r = 0; r < static_cast<int>(last_fault_.branch_contributions.size()); ++r) {
            const auto& br = last_fault_.branch_contributions[r];
            const double z_base = units::base_impedance_ohms(net_.base_mva(), 138.0);
            const Complex z_app_ohm = br.z1_apparent_from_pu * z_base;

            branch_table_->setItem(r, 0, new QTableWidgetItem(QString::fromStdString(br.name)));
            branch_table_->setItem(r, 1, new QTableWidgetItem(br.is_transformer ? "Transformer" : "Line"));
            branch_table_->setItem(r, 2, new QTableWidgetItem(QString("%1 -> %2").arg(br.bus_from).arg(br.bus_to)));
            branch_table_->setItem(r, 3, new QTableWidgetItem(fmt_phasor(br.i_from_abc_amps.a, 1, 1)));
            branch_table_->setItem(r, 4, new QTableWidgetItem(fmt_num(std::abs(br.i_from_abc_amps.residual_3i0()), 1)));
            branch_table_->setItem(r, 5, new QTableWidgetItem(fmt_phasor(br.i_to_abc_amps.a, 1, 1)));
            branch_table_->setItem(r, 6, new QTableWidgetItem(fmt_num(std::abs(br.i_to_abc_amps.residual_3i0()), 1)));
            branch_table_->setItem(r, 7, new QTableWidgetItem(
                std::abs(z_app_ohm) < 500.0
                    ? QString("%1 + j%2 Ohm (|Z|=%3)").arg(z_app_ohm.real(), 0, 'f', 2).arg(z_app_ohm.imag(), 0, 'f', 2).arg(std::abs(z_app_ohm), 0, 'f', 2)
                    : "INF"));
        }
        branch_table_->setColumnWidth(0, 185);
        branch_table_->setColumnWidth(3, 150);
        branch_table_->setColumnWidth(5, 150);

        std::vector<shortcircuit::BreakerRatingSpec> specs;
        for (const auto& b : net_.buses()) {
            const double rated_ka = (b.base_kv >= 200.0) ? 50.0 : 40.0;
            specs.push_back({b.id, "BRK_B" + std::to_string(b.id) + "_" + b.name, b.id, b.base_kv, rated_ka, 2.0});
        }
        const auto duties = shortcircuit::BreakerDutyAnalyzer::evaluate_breaker_duty(net_, specs, sc_opts);
        breaker_table_->setRowCount(static_cast<int>(duties.size()));
        for (int r = 0; r < static_cast<int>(duties.size()); ++r) {
            const auto& d = duties[r];
            breaker_table_->setItem(r, 0, new QTableWidgetItem(QString::fromStdString(d.breaker_name)));
            breaker_table_->setItem(r, 1, new QTableWidgetItem(QString::number(d.bus_id)));
            breaker_table_->setItem(r, 2, new QTableWidgetItem(fmt_num(specs[r].rated_kv, 1)));
            breaker_table_->setItem(r, 3, new QTableWidgetItem(fmt_num(d.rated_interrupting_ka, 1)));
            breaker_table_->setItem(r, 4, new QTableWidgetItem(fmt_num(d.max_sym_ka, 2)));
            breaker_table_->setItem(r, 5, new QTableWidgetItem(fmt_num(d.xr_ratio, 2)));
            breaker_table_->setItem(r, 6, new QTableWidgetItem(fmt_num(d.interrupting_duty_ka, 2)));
            breaker_table_->setItem(r, 7, new QTableWidgetItem(fmt_num(d.momentary_asym_ka, 2)));
            breaker_table_->setItem(r, 8, new QTableWidgetItem(fmt_num(d.duty_pct, 1) + " %"));
            breaker_table_->setItem(r, 9, new QTableWidgetItem(d.exceeded ? "[OVERDUTIED]" : "[OK] PASS"));
        }
        breaker_table_->setColumnWidth(0, 185);
    }

    void run_gpu_100k_benchmark_dialog() {
        const std::size_t n_tasks = 100000;
        std::vector<compute::BatchedFaultTask> tasks(n_tasks);
        for (std::size_t k = 0; k < n_tasks; ++k) {
            compute::BatchedFaultTask t{};
            t.fault_bus_idx = static_cast<int>(k % net_.buses().size());
            t.fault_type_code = static_cast<int>(k % 10);
            t.v_pre_pu = {1.0, 0.0};
            t.z0_th_pu = {0.005, 0.045};
            t.z1_th_pu = {0.003, 0.028};
            t.z2_th_pu = {0.003, 0.028};
            t.z_fault_pu = {0.001 * static_cast<double>(k % 5), 0.0};
            tasks[k] = t;
        }

        const auto t0 = std::chrono::steady_clock::now();
        const auto res = gpu_backend_.execute_batched_faults(tasks, true);
        const auto t1 = std::chrono::steady_clock::now();
        const double ms = std::chrono::duration<double, std::milli>(t1 - t0).count();
        const double m_per_sec = (static_cast<double>(n_tasks) / (ms / 1000.0)) / 1e6;

        QMessageBox::information(
            this,
            "GPU 100,000-Fault Batch Sweep Report",
            QString("Hardware Backend: %1\n"
                    "Double-Precision (FP64) Support: %2\n\n"
                    "Total Fault Scenarios Solved: 100,000\n"
                    "Execution Time: %3 ms\n"
                    "Throughput: %4 Million faults/sec\n"
                    "Sample Task[0] |Ia|: %5 pu")
                .arg(QString::fromStdString(gpu_backend_.device_info().device_name))
                .arg(gpu_backend_.device_info().supports_fp64 ? "YES (cl_khr_fp64)" : "CPU Fallback")
                .arg(ms, 0, 'f', 2)
                .arg(m_per_sec, 0, 'f', 2)
                .arg(std::abs(res[0].i_fault_abc_pu.a), 0, 'f', 4));
    }
};

} // namespace vale::studio

int main(int argc, char** argv) {
    bool smoke_test = false;
    for (int i = 1; i < argc; ++i) {
        if (std::string(argv[i]) == "--smoke-test" || std::string(argv[i]) == "--no-open") {
            smoke_test = true;
        }
    }

    QApplication app(argc, argv);
    vale::studio::apply_engineering_theme(app);

    vale::studio::ValeStudioMainWindow win;
    win.show();

    if (smoke_test) {
        const bool audit_ok = win.run_design_guideline_self_audit(std::cout);
        if (!audit_ok) return 1;
        QTimer::singleShot(250, &app, &QApplication::quit);
    }

    return app.exec();
}
