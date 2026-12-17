#pragma once

#include <vail/core/types.hpp>

#include <QColor>
#include <QIcon>
#include <QObject>
#include <QString>

#include <vector>

namespace vail::app {

/// Colors used on the one-line diagram.
struct DiagramColors {
    QColor canvas;
    QColor grid;
    QColor text;
    QColor result;         // solved values
    QColor fault;
    QColor out_of_service;
    QColor accent;         // selection and drawing aids
    std::vector<QColor> voltage; // highest level first; see voltage_color()
    QColor added;                // against another version of the study
    QColor deleted;
    QColor changed;

    [[nodiscard]] QColor voltage_color(Real kv) const;

    /// For paper: dark lines on white.
    [[nodiscard]] static DiagramColors print();
};

/// Colors of the relay charts.
struct PlotColors {
    QColor background;
    QColor grid;
    QColor grid_minor;
    QColor axis;
    QColor text;
    QColor muted;
    QColor fault;
    std::vector<QColor> series; // neighbors can be told apart with any kind of color vision

    /// For paper and picture files.
    [[nodiscard]] static PlotColors print();
};

/// Colors of the script editor.
struct ScriptColors {
    QColor background;
    QColor current_line;
    QColor line_number;
    QColor bracket; // behind a matching pair
    QColor keyword;
    QColor builtin;
    QColor string;
    QColor number;
    QColor comment;
    QColor definition;
    QColor error;
    QColor warning;
};

struct Theme {
    QString id;
    QString name;
    bool dark{true};
    QColor window;
    QColor surface;
    QColor raised;
    QColor border;
    QColor text;
    QColor muted;
    QColor accent;
    QColor selection;
    DiagramColors diagram;
    ScriptColors script{};
    PlotColors plot{};
    QColor close; // under the mouse on the button that closes a window

    /// Behind a control under the mouse.
    [[nodiscard]] QColor hover() const { return dark ? raised.lighter(125) : raised.darker(106); }
};

/// The active theme. Widgets that draw for themselves listen to changed().
class ThemeManager : public QObject {
    Q_OBJECT

public:
    static ThemeManager& instance();

    [[nodiscard]] const std::vector<Theme>& themes() const { return themes_; }
    [[nodiscard]] const Theme& current() const { return themes_[current_]; }

    /// Restyle the whole application. An unknown id selects the default.
    void apply(const QString& id);

signals:
    void changed();

private:
    ThemeManager();
    std::vector<Theme> themes_;
    std::size_t current_{0};
};

/// An icon from the resources, tinted for the active theme.
[[nodiscard]] QIcon themed_icon(const QString& name);
[[nodiscard]] QIcon themed_icon(const QString& name, const QColor& color);

} // namespace vail::app
