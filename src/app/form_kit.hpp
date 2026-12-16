#pragma once

#include "theme.hpp"

#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPainter>

namespace vale::app {

/// The same width in every form, so that the fields stay where they are when the form changes.
[[nodiscard]] inline QLabel* form_label(const QString& text, int width = 104) {
    auto* l = new QLabel(text);
    l->setFixedWidth(width);
    l->setWordWrap(true);
    return l;
}

/// A heading with a line above it. The first one in a form has no line.
inline void form_section(QFormLayout* form, const QString& title) {
    auto* l = new QLabel(title);
    l->setProperty("role", form->rowCount() > 0 ? "section" : "heading");
    l->setIndent(0);
    form->addRow(l);
}

/// A field with its unit inside, so that all fields are equally wide.
class UnitEdit : public QLineEdit {
public:
    explicit UnitEdit(const QString& unit = {}, QWidget* parent = nullptr) : QLineEdit(parent), unit_(unit) {
        if (!unit.isEmpty()) setTextMargins(0, 0, fontMetrics().horizontalAdvance(unit) + 6, 0);
    }

protected:
    void paintEvent(QPaintEvent* event) override {
        QLineEdit::paintEvent(event);
        if (unit_.isEmpty()) return;
        QPainter p(this);
        p.setPen(ThemeManager::instance().current().muted);
        p.drawText(rect().adjusted(0, 0, -8, 0), Qt::AlignRight | Qt::AlignVCenter, unit_);
    }

private:
    QString unit_;
};

} // namespace vale::app
