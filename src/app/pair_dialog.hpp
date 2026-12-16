#pragma once

#include "document.hpp"

#include <vale/study/pairs.hpp>

#include <QDialog>

#include <map>

class QCheckBox;
class QComboBox;
class QGridLayout;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QScrollArea;

namespace vale::app {

/// A pair of relays and its trip matrix: a checkbox for every check, which is two elements that have to coordinate. The
/// first row and column stand for any element of the relay.
class PairDialog : public QDialog {
    Q_OBJECT

public:
    /// A new pair starts with `draft`'s primary, if it has one, and lets the user choose both relays.
    PairDialog(const Study& study, study::PairSettings& draft, bool is_new, QWidget* parent = nullptr);
    void accept() override;

    void choose(const study::PairKey& key);
    /// Null if either relay has no such element.
    [[nodiscard]] QCheckBox* cell(const std::string& primary, const std::string& backup) const;

private:
    void build_matrix(const std::vector<study::ElementPair>& ticked);
    void follow_relays();
    void tick_line(bool row, const std::string& id);
    [[nodiscard]] study::PairSettings described() const; // the relays and kind now chosen

    const Study& study_;
    study::PairSettings& draft_;
    bool is_new_;
    QComboBox* primary_;
    QComboBox* backup_;
    QComboBox* kind_;
    QLabel* rule_;
    QLineEdit* margin_;
    QScrollArea* area_;
    QPlainTextEdit* notes_;
    QLabel* problem_;
    QCheckBox* sees_; // whether the backup operates at all
    std::map<study::ElementPair, QCheckBox*> cells_;
};

} // namespace vale::app
