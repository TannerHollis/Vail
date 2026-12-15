#pragma once

#include <vale/core/types.hpp>

#include <QColor>
#include <QIcon>
#include <QObject>
#include <QString>

#include <vector>

namespace vale::app {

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

    [[nodiscard]] QColor voltage_color(Real kv) const;

    /// For paper: dark lines on white.
    [[nodiscard]] static DiagramColors print();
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

} // namespace vale::app
