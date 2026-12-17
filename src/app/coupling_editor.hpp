#pragma once

#include "document.hpp"

#include <QWidget>

#include <array>
#include <functional>
#include <map>
#include <vector>

class QComboBox;
class QLabel;
class QPushButton;
class QTableWidget;
class QTableWidgetItem;

namespace vail::app {

/// A coupling that was drawn on the diagram, with its place on both lines in percent. Its impedance is still to be entered.
struct DrawnCoupling {
    int line{0};
    int other{0};
    std::array<Real, 2> mine{0.0, 100.0};
    std::array<Real, 2> facing{0.0, 100.0}; // on the other line
    bool opposite{false};                   // the lines count from opposite sides
};

/// Whole percent, and all the way to the end of the line when close to it.
[[nodiscard]] Real tidy_percent(Real percent);

/// The sections where a line runs next to others, as a table: one row for each, and an empty one at the end for the next.
/// Works on a copy until store().
class CouplingEditor : public QWidget {
    Q_OBJECT

public:
    enum Column { Line, Runs, From, To, OtherFrom, OtherTo, R, X, Columns };

    /// `miles` is the length of the line as it is in the dialog now.
    CouplingEditor(const NetworkModel& net, int line, std::function<Real()> miles, QWidget* parent = nullptr);

    /// Start with a section that was drawn on the diagram.
    void add(const DrawnCoupling& drawn);
    /// Couple with the line that is next to this one along what is still free. In a row that is there already, change the line.
    void choose_line(int row, int other);
    /// Whether the other line counts from the opposite side. This is the same in all rows of that line.
    void choose_direction(int row, bool opposite);
    /// The rows of the selected cells.
    void remove_rows();
    /// Fill cells from the current one on with rows of text, as a spreadsheet copies them.
    void paste(const QString& text);

    /// What is wrong, or nothing. Looks only at what the user changed, and goes to the row.
    [[nodiscard]] QString problem(const NetworkModel& net);
    void store(NetworkModel& net) const;

protected:
    void showEvent(QShowEvent* event) override;
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    [[nodiscard]] const TransmissionLine& line(int id) const;
    [[nodiscard]] int other_of(const MutualCouplingPair& m) const { return m.line1_id == line_ ? m.line2_id : m.line1_id; }
    /// The number behind a cell with a percentage.
    [[nodiscard]] Real& percent(MutualCouplingPair& m, int column) const;
    /// Per unit that are one in the units on screen.
    [[nodiscard]] Real factor(MutualCouplingPair& m) const;
    [[nodiscard]] bool guess_direction(int other) const;
    /// Text that was typed or pasted. False if the cell can't hold it.
    bool set_cell(int row, int column, const QString& text);
    void copy() const;
    void refresh();
    void update_note();

    const NetworkModel& net_;
    int line_;
    bool changed_{false};
    std::function<Real()> miles_;
    std::vector<MutualCouplingPair> couplings_; // of this line, one for each row
    std::map<int, bool> opposite_;              // by the other line

    QTableWidget* table_;
    QComboBox* units_;
    QPushButton* remove_;
    QLabel* note_;
};

} // namespace vail::app
