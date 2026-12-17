#pragma once

#include "theme.hpp"

#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QFrame>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QPainter>
#include <QTableWidget>

namespace vail::app {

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

/// A table to read, with room around its text.
inline QTableWidget* plain_list(const QStringList& headers) {
    auto* t = new QTableWidget(0, static_cast<int>(headers.size()));
    t->setObjectName("roomy");
    t->setHorizontalHeaderLabels(headers);
    t->verticalHeader()->hide();
    t->setShowGrid(false);
    t->setAlternatingRowColors(true);
    t->setEditTriggers(QAbstractItemView::NoEditTriggers);
    t->setSelectionBehavior(QAbstractItemView::SelectRows);
    t->setSelectionMode(QAbstractItemView::SingleSelection);
    t->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    t->horizontalHeader()->setStretchLastSection(true);
    t->horizontalHeader()->setDefaultAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    return t;
}

inline QLabel* muted(const QString& text = {}) {
    auto* l = new QLabel(text);
    l->setProperty("role", "muted");
    l->setWordWrap(true);
    return l;
}

/// A message below a page.
inline QLabel* strip(const QString& text = {}) {
    auto* l = new QLabel(text);
    l->setObjectName("strip");
    l->setWordWrap(true);
    l->setTextFormat(Qt::RichText);
    return l;
}

/// A bar along the top of a part of a panel. They all have the same height, so they read as one.
inline QFrame* bar(QHBoxLayout*& row) {
    auto* frame = new QFrame;
    frame->setObjectName("bar");
    frame->setFixedHeight(40);
    row = new QHBoxLayout(frame);
    row->setContentsMargins(12, 0, 8, 0);
    row->setSpacing(2);
    return frame;
}

inline QLabel* titled(const QString& text) {
    auto* l = new QLabel(text);
    l->setProperty("role", "title");
    return l;
}

/// The end of a dialog: what is wrong, if anything, and the buttons.
inline QFrame* foot(QDialog* dialog, QLabel* problem) {
    auto* frame = new QFrame;
    frame->setObjectName("foot");
    auto* row = new QHBoxLayout(frame);
    row->setContentsMargins(16, 10, 16, 10);
    problem->setWordWrap(true);
    problem->setProperty("role", "problem");
    row->addWidget(problem, 1);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    QObject::connect(buttons, &QDialogButtonBox::accepted, dialog, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, dialog, &QDialog::reject);
    row->addWidget(buttons);
    return frame;
}

} // namespace vail::app
