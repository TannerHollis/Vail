#include "theme.hpp"

#include <QApplication>
#include <QFile>
#include <QGuiApplication>
#include <QPainter>
#include <QPalette>
#include <QPixmap>
#include <QStyleFactory>
#include <QStyleHints>
#include <QSvgRenderer>

#include <iterator>

// Resources in a static library are dropped by the linker unless something asks for them.
static void load_resources() { Q_INIT_RESOURCE(vail); }

namespace vail::app {

namespace {

std::vector<QColor> dark_voltages() {
    return {QColor("#e06c75"), QColor("#e5a15b"), QColor("#61afef"), QColor("#98c379"), QColor("#c678dd"), QColor("#a9b4c4")};
}

std::vector<QColor> light_voltages() {
    return {QColor("#b01e2d"), QColor("#b35c00"), QColor("#1f4e9e"), QColor("#1b7a43"), QColor("#6a3d9a"), QColor("#374151")};
}

ScriptColors script_colors(const Theme& t) {
    const QColor background = t.dark ? t.window.darker(112) : t.surface;
    if (t.dark) {
        return {background, t.window.lighter(116), QColor("#7d8590"), QColor("#4b5666"), QColor("#569cd6"), QColor("#dcdcaa"), QColor("#ce9178"),
                QColor("#b5cea8"), QColor("#6a9955"), QColor("#4ec9b0"), QColor("#f14c4c"), QColor("#cca700")};
    }
    return {background, QColor("#f1f4f9"), QColor("#6e7681"), QColor("#c8d6ea"), QColor("#0000ff"), QColor("#795e26"), QColor("#a31515"),
            QColor("#098658"), QColor("#008000"), QColor("#267f99"), QColor("#c72e2e"), QColor("#946b00")};
}

PlotColors plot_colors(const Theme& t) {
    PlotColors c = PlotColors::print();
    c.background = t.diagram.canvas;
    c.text = t.text;
    c.muted = t.muted;
    c.fault = t.diagram.fault;
    if (t.dark) {
        c.grid = t.diagram.grid;
        c.grid_minor = QColor::fromRgbF(0.6f * t.diagram.canvas.redF() + 0.4f * t.diagram.grid.redF(),
                                        0.6f * t.diagram.canvas.greenF() + 0.4f * t.diagram.grid.greenF(),
                                        0.6f * t.diagram.canvas.blueF() + 0.4f * t.diagram.grid.blueF());
        c.axis = t.diagram.grid.lighter(150);
        c.series = {QColor("#338ced"), QColor("#e76624"), QColor("#00a888"), QColor("#d28e05"),
                    QColor("#e24d8b"), QColor("#0aac23"), QColor("#9887ef"), QColor("#eb6263")};
    }
    return c;
}

DiagramColors dark_diagram(const char* canvas, const char* grid, const char* text, const char* accent) {
    return {QColor(canvas), QColor(grid), QColor(text), QColor("#56c8b0"), QColor("#ff5f57"), QColor("#6b7280"), QColor(accent), dark_voltages(),
            QColor("#3fb950"), QColor("#f85149"), QColor("#d9a520")};
}

QString style_sheet(const Theme& t) {
    QString css = R"(
QMainWindow, QDialog { background: @window; }
QMenuBar { background: @surface; border: none; padding: 1px 4px; }
QMenuBar::item { padding: 5px 10px; border-radius: 4px; background: transparent; }
QMenuBar::item:selected { background: @hover; }
QMenu { background: @surface; border: 1px solid @border; padding: 5px; }
QMenu::item { padding: 6px 28px 6px 10px; border-radius: 4px; }
QMenu::item:selected { background: @selection; }
QMenu::item:disabled { color: @muted; }
QMenu::separator { height: 1px; background: @border; margin: 5px 6px; }
QMenu::icon { padding-left: 6px; }

QToolBar { background: @surface; border: none; border-bottom: 1px solid @border; padding: 4px 6px; spacing: 2px; }
QToolBar::separator { background: @border; width: 1px; margin: 5px 6px; }
QToolBar QToolButton { border: 1px solid transparent; border-radius: 5px; padding: 5px; }
QToolBar QToolButton:hover { background: @hover; }
QToolBar QToolButton:pressed { background: @window; }
QToolBar QToolButton:checked { background: @selection; border-color: @accent; }
QToolBar QLabel { color: @muted; padding: 0 2px 0 4px; }

QDockWidget { color: @muted; font-weight: 600; }
QDockWidget::title { background: @surface; padding: 7px 10px; border-bottom: 1px solid @border; }
QMainWindow::separator { background: @border; width: 1px; height: 1px; }
QMainWindow::separator:hover { background: @accent; }
QTabWidget::pane { border: none; border-top: 1px solid @border; }
QTabBar { background: transparent; qproperty-drawBase: 0; }
QTabBar::tab { padding: 7px 14px; color: @muted; background: transparent; border-bottom: 2px solid transparent; }
QTabBar::tab:hover { color: @text; }
QTabBar::tab:selected { color: @text; border-bottom-color: @accent; }
QTabBar::close-button { image: url(:/icons/close.svg); margin: 2px; }
QTabBar::close-button:hover { background: @hover; border-radius: 3px; }
QPlainTextEdit#code { background: @field; border: none; selection-background-color: @selection; selection-color: @text; }
QFrame#rule { background: @border; border: none; }

QStatusBar { background: @surface; border-top: 1px solid @border; color: @muted; }
QStatusBar::item { border: none; }
QStatusBar QLabel { color: @muted; padding: 0 8px; }

QLineEdit, QAbstractSpinBox { background: @field; border: 1px solid @border; border-radius: 4px; padding: 4px 6px; selection-background-color: @accent; }
QLineEdit:focus, QAbstractSpinBox:focus { border-color: @accent; }
QLineEdit:disabled, QAbstractSpinBox:disabled { color: @muted; background: @window; }

QComboBox { background: @field; border: 1px solid @border; border-radius: 4px; padding: 4px 6px; }
QComboBox:focus, QComboBox:on { border-color: @accent; }
QComboBox:disabled { color: @muted; background: @window; }
QComboBox::drop-down { border: none; width: 20px; }
QComboBox::down-arrow { image: url(:/icons/chevron.svg); width: 12px; height: 12px; }
QComboBox QAbstractItemView { background: @surface; border: 1px solid @border; padding: 4px; }

QCheckBox::indicator, QAbstractItemView::indicator { width: 14px; height: 14px; border: 1px solid @muted; border-radius: 3px; background: @field; }
QCheckBox::indicator:checked, QAbstractItemView::indicator:checked { background: @accent; border-color: @accent; image: url(:/icons/@tick.svg); }
QCheckBox::indicator:disabled { border-color: @border; }

QPushButton { background: @raised; border: 1px solid @border; border-radius: 4px; padding: 5px 14px; }
QPushButton:hover { background: @hover; }
QPushButton:default { border-color: @accent; }
QPushButton:pressed { background: @window; }
QPushButton:disabled { color: @muted; }
QToolButton[segment="true"] { background: @raised; border: 1px solid @border; border-radius: 4px; padding: 5px 4px; }
QToolButton[segment="true"]:hover { background: @hover; }
QToolButton[segment="true"]:checked { background: @selection; border-color: @accent; }
QToolButton[tool="true"] { background: transparent; border: 1px solid transparent; border-radius: 5px; padding: 4px; }
QToolButton[tool="true"]:hover { background: @hover; }
QToolButton[tool="true"]:checked { background: @selection; border-color: @accent; }
QToolButton[tool="true"]::menu-indicator { image: none; }
QFrame#bar { background: @surface; border: none; border-bottom: 1px solid @border; }
QFrame#bar QTabBar::tab { padding: 10px 10px; }
QTabWidget#sheet { background: @surface; border-top: 1px solid @border; }
QTabWidget#sheet > QStackedWidget, QTabWidget#sheet > QStackedWidget > QWidget { background: @window; }
QTabWidget#sheet QTabBar::tab { padding: 10px 14px; }
QToolBar#contingency { padding: 0; spacing: 0; border: none; }
QFrame#banner { background: @selection; border: none; border-bottom: 1px solid @accent; }
QFrame#banner QLabel { color: @text; }
QPlainTextEdit#notes { background: @field; border: 1px solid @border; border-radius: 4px; padding: 2px; }
QPlainTextEdit#notes:focus { border-color: @accent; }
QFrame#foot { background: @surface; border: none; border-top: 1px solid @border; }
QLabel[role="problem"] { color: @problem; }
QSplitter#panes::handle { background: @border; }
QSplitter#panes::handle:hover { background: @accent; }
QTableWidget#roomy::item, QTableWidget#pairs::item { padding: 0 8px; }
QTreeWidget#roomy::item { padding: 4px 10px 4px 2px; }
QLabel#strip { background: @surface; border-top: 1px solid @border; color: @muted; padding: 8px 12px; }

QAbstractItemView { background: @window; alternate-background-color: @surface; border: none; selection-background-color: @selection; selection-color: @text; outline: none; }
QTreeView::item, QListView::item { padding: 4px 2px; }
QTreeView::item:hover, QListView::item:hover { background: @hover; }
QTreeView::item:selected, QListView::item:selected { background: @selection; }
QHeaderView::section { background: @surface; color: @muted; border: none; border-bottom: 1px solid @border; padding: 6px 8px; font-weight: 600; }
QTableView { gridline-color: @border; }
QTableCornerButton::section { background: @surface; border: none; }
QScrollArea, QScrollArea > QWidget > QWidget { background: @window; border: none; }
QLabel[role="heading"] { color: @muted; font-weight: 600; }
QLabel[role="title"] { font-weight: 600; }
QLabel[role="section"] { color: @muted; font-weight: 600; border-top: 1px solid @border; margin-top: 8px; padding-top: 10px; }
QLabel[role="big"] { font-size: 20px; font-weight: 600; }
QLabel[role="muted"] { color: @muted; }

QScrollBar:vertical { background: @window; width: 13px; margin: 0; }
QScrollBar:horizontal { background: @window; height: 13px; margin: 0; }
QScrollBar::handle { background: @thumb; border-radius: 4px; margin: 3px; }
QScrollBar::handle:vertical { min-height: 28px; }
QScrollBar::handle:horizontal { min-width: 28px; }
QScrollBar::handle:hover { background: @muted; }
QScrollBar::add-line, QScrollBar::sub-line { width: 0; height: 0; }
QScrollBar::add-page, QScrollBar::sub-page { background: transparent; }
QAbstractScrollArea::corner { background: @window; }
QToolTip { background: @raised; color: @text; border: 1px solid @border; padding: 4px; }
)";
    css.replace("@tick", t.accent.lightnessF() > 0.6 ? "tick_dark" : "tick_light");
    const QColor thumb = t.dark ? t.border.lighter(125) : t.border.darker(112);
    const std::pair<const char*, QColor> values[] = {
        {"@window", t.window}, {"@surface", t.surface}, {"@raised", t.raised}, {"@border", t.border}, {"@text", t.text},
        {"@muted", t.muted}, {"@accent", t.accent}, {"@selection", t.selection}, {"@hover", t.hover()}, {"@thumb", thumb},
        {"@problem", t.diagram.fault}, {"@field", t.dark ? t.window.darker(112) : t.surface},
    };
    for (const auto& [key, color] : values) css.replace(key, color.name());
    return css;
}

} // namespace

QColor DiagramColors::voltage_color(Real kv) const {
    constexpr Real limits[] = {345.0, 200.0, 100.0, 50.0, 20.0};
    std::size_t i = 0;
    while (i < std::size(limits) && kv < limits[i]) ++i;
    return voltage[i];
}

DiagramColors DiagramColors::print() {
    return {Qt::white, QColor("#c5ccd6"), QColor("#1f2937"), QColor("#0b6b53"), QColor("#c62828"), QColor("#9ca3af"), QColor("#2563eb"),
            light_voltages(), QColor("#1a7f37"), QColor("#cf222e"), QColor("#b07a00")};
}

PlotColors PlotColors::print() {
    return {Qt::white, QColor("#cfd4db"), QColor("#eceef1"), QColor("#9aa2ad"), QColor("#191919"), QColor("#5c636c"), QColor("#c62828"),
            {QColor("#257de0"), QColor("#f47230"), QColor("#00b894"), QColor("#f2a600"), QColor("#ee7fac"), QColor("#008a17"), QColor("#6a4ce2"),
             QColor("#ec4647")}};
}

ThemeManager& ThemeManager::instance() {
    static ThemeManager manager;
    return manager;
}

ThemeManager::ThemeManager() {
    load_resources();
    DiagramColors light = DiagramColors::print();
    light.canvas = QColor("#fafbfc");
    themes_ = {
        {"dark", tr("Dark"), true, QColor("#1e1e1e"), QColor("#252526"), QColor("#2d2d30"), QColor("#3e3e42"), QColor("#e0e0e0"),
         QColor("#9e9e9e"), QColor("#1c97ea"), QColor("#094771"), dark_diagram("#202124", "#3c3f46", "#d7dae0", "#1c97ea")},
        {"slate_blue", tr("Slate Blue"), true, QColor("#1a2230"), QColor("#212c3d"), QColor("#29384e"), QColor("#3b4e6b"), QColor("#e2e8f0"),
         QColor("#94a3b8"), QColor("#5393ff"), QColor("#1a4b8c"), dark_diagram("#1b2433", "#3a4c66", "#dbe4f0", "#5393ff")},
        {"nordic_frost", tr("Nordic Frost"), true, QColor("#242933"), QColor("#2e3440"), QColor("#3b4252"), QColor("#4c566a"), QColor("#eceff4"),
         QColor("#a7b1c2"), QColor("#88c0d0"), QColor("#43607a"), dark_diagram("#232731", "#444d5f", "#e5e9f0", "#88c0d0")},
        {"light", tr("Light"), false, QColor("#f5f6f8"), QColor("#ffffff"), QColor("#eceef1"), QColor("#d1d5db"), QColor("#1f2328"),
         QColor("#57606a"), QColor("#0066cc"), QColor("#cfe4fb"), light},
    };
    for (Theme& t : themes_) {
        t.script = script_colors(t);
        t.plot = plot_colors(t);
        t.close = QColor("#c42b1c"); // as everywhere in Windows
    }
}

void ThemeManager::apply(const QString& id) {
    current_ = 0;
    for (std::size_t i = 0; i < themes_.size(); ++i) {
        if (themes_[i].id == id) current_ = i;
    }
    const Theme& t = current();

    QApplication::setStyle(QStyleFactory::create("Fusion"));
#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
    QGuiApplication::styleHints()->setColorScheme(t.dark ? Qt::ColorScheme::Dark : Qt::ColorScheme::Light); // title bar
#endif
    QPalette p;
    p.setColor(QPalette::Window, t.window);
    p.setColor(QPalette::WindowText, t.text);
    p.setColor(QPalette::Base, t.dark ? t.window.darker(112) : t.surface);
    p.setColor(QPalette::AlternateBase, t.surface);
    p.setColor(QPalette::Text, t.text);
    p.setColor(QPalette::PlaceholderText, t.muted);
    p.setColor(QPalette::Button, t.raised);
    p.setColor(QPalette::ButtonText, t.text);
    p.setColor(QPalette::ToolTipBase, t.raised);
    p.setColor(QPalette::ToolTipText, t.text);
    p.setColor(QPalette::Highlight, t.selection);
    p.setColor(QPalette::HighlightedText, t.text);
#if QT_VERSION >= QT_VERSION_CHECK(6, 6, 0)
    p.setColor(QPalette::Accent, t.accent);
#endif
    p.setColor(QPalette::Link, t.accent);
    for (const auto role : {QPalette::WindowText, QPalette::Text, QPalette::ButtonText}) p.setColor(QPalette::Disabled, role, t.muted);
    QApplication::setPalette(p);
    qApp->setStyleSheet(style_sheet(t));
    emit changed();
}

QIcon themed_icon(const QString& name) { return themed_icon(name, ThemeManager::instance().current().text); }

QIcon themed_icon(const QString& name, const QColor& color) {
    QFile file(QString(":/icons/%1.svg").arg(name));
    if (!file.open(QIODevice::ReadOnly)) return {};
    QByteArray svg = file.readAll();
    svg.replace("currentColor", color.name().toLatin1());
    QSvgRenderer renderer(svg);
    QIcon icon;
    for (const int size : {16, 18, 24, 32, 36, 48, 64}) {
        QPixmap pixmap(size, size);
        pixmap.fill(Qt::transparent);
        QPainter painter(&pixmap);
        painter.setRenderHint(QPainter::Antialiasing);
        renderer.render(&painter);
        painter.end();
        icon.addPixmap(pixmap);

        QPixmap faded(size, size);
        faded.fill(Qt::transparent);
        QPainter fade(&faded);
        fade.setOpacity(0.32);
        fade.drawPixmap(0, 0, pixmap);
        fade.end();
        icon.addPixmap(faded, QIcon::Disabled);
    }
    return icon;
}

} // namespace vail::app
