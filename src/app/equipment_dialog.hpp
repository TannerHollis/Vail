#pragma once

#include "coupling_editor.hpp"
#include "document.hpp"
#include "equipment_sketch.hpp"

#include <QDialog>

#include <functional>
#include <optional>
#include <utility>
#include <vector>

class QCheckBox;
class QComboBox;
class QFormLayout;
class QLabel;
class QLineEdit;
class QTabWidget;

namespace vail::app {

/// A number typed by the user, shown in display units and stored in model units (model = display * factor).
/// A value the user leaves alone is never rewritten, so opening and accepting a dialog cannot change data.
class NumberField {
public:
    NumberField(QLineEdit* edit, QString name, Real& target, Real factor);

    /// Show the same physical value in other units.
    void change_units(Real factor);
    /// Keep the displayed number and reinterpret it, as when a nameplate base changes.
    void change_base(Real factor);

    /// Parse and store. Returns a message for the user if the text is not a number.
    [[nodiscard]] QString store();
    [[nodiscard]] Real value() const; // model units; 0 if unreadable
    [[nodiscard]] QLineEdit* edit() const { return edit_; }
    [[nodiscard]] bool changed() const { return changed_; }

private:
    void show();

    QLineEdit* edit_;
    QString name_;
    Real* target_;
    Real factor_;
    Real model_;       // value as last known, at full precision
    QString shown_;    // text that stands for model_
    bool changed_{false};
};

/// Where a property dialog opens, if not at its first page.
struct DialogStart {
    bool damage{false};                    // at the data for the damage curve
    bool mutual{false};                    // at the mutual coupling
    std::optional<DrawnCoupling> coupling; // there too, with this section
};

/// Property dialog for one piece of equipment. Fields write into a draft study when the user presses OK.
class EquipmentDialog : public QDialog {
    Q_OBJECT

public:
    EquipmentDialog(Study& draft, Ref& ref, bool is_new, QWidget* parent = nullptr);

    /// Show the dialog. Returns false if the user cancelled or changed nothing.
    static bool edit(Study& draft, Ref& ref, bool is_new, QWidget* parent, const DialogStart& start = {});
    /// Open the page for mutual coupling with a section that was drawn on the diagram.
    void add_coupling(const DrawnCoupling& drawn);

    void accept() override;

protected:
    void resizeEvent(QResizeEvent* event) override;

private:
    void build_bus(Bus& bus);
    void build_line(TransmissionLine& line);
    void build_transformer2(Transformer2W& x);
    void build_transformer3(Transformer3W& x);
    void build_generator(Generator& g);
    void build_inverter(InverterBasedResource& i);
    void build_load(Load& l);
    void build_shunt(Shunt& s);
    void build_grounding_bank(GroundingBank& g);

    /// One number in a row of several. Without a target its place stays empty.
    struct Cell {
        QString name; // for messages; added to the label of the row
        Real* target{nullptr};
        QString unit{};
        Real factor{1.0};
    };

    QFormLayout* add_tab(const QString& title);
    /// Names above the columns that numbers() fills.
    void columns(QFormLayout* form, const QStringList& names);
    void numbers(QFormLayout* form, const QString& label, const std::vector<Cell>& cells, const QString& called = {});
    void in_service(bool& target);
    QLabel* note(QFormLayout* form, const QString& text);
    /// Say what is wrong below the form. `field`, if any, is brought into view.
    void show_problem(const QString& text, QWidget* field = nullptr);
    void update_sketch();
    NumberField& number(QFormLayout* form, const QString& label, Real& target, const QString& unit = {}, Real factor = 1.0);
    /// R and X, in the first two columns.
    void impedance(QFormLayout* form, const QString& label, Real& r, Real& x, Real factor = 1.0, const QString& called = {});
    QLineEdit* text(QFormLayout* form, const QString& label, std::string& target);
    QCheckBox* check(QFormLayout* form, const QString& label, bool& target);
    QCheckBox* breaker(QFormLayout* form, const QString& label, std::array<bool, 3>& closed);
    QCheckBox* breaker(QFormLayout* form, const QString& label, bool& closed);
    QComboBox* connection(QFormLayout* form, const QString& label, WindingConnection& target);
    QComboBox* bus_choice(QFormLayout* form, const QString& label, int& target, const std::vector<int>& offered);
    [[nodiscard]] QString bus_name(int id) const;
    [[nodiscard]] EquipmentSketch::End end_at(int bus) const;
    QLineEdit* make_edit(QFormLayout* form, const QString& unit = {});

    Study& draft_;
    Ref& ref_;
    bool is_new_;
    EquipmentSketch* sketch_;
    QTabWidget* tabs_;
    QLabel* problem_;
    QCheckBox* in_service_{nullptr};
    CouplingEditor* coupling_{nullptr};
    std::function<void(EquipmentSketch::Contents&)> describe_; // fills the sketch from the form
    std::vector<std::unique_ptr<NumberField>> fields_;
    std::vector<std::function<void()>> store_;      // copy non-numeric widgets into the draft
    std::vector<std::function<QString()>> checks_;  // run after storing; a message keeps the dialog open
};

/// System-wide settings.
class StudyDialog : public QDialog {
    Q_OBJECT

public:
    StudyDialog(Real base_mva, Real frequency_hz, QWidget* parent = nullptr);
    void accept() override;
    [[nodiscard]] Real base_mva() const { return base_; }
    [[nodiscard]] Real frequency_hz() const { return frequency_; }

private:
    Real base_;
    Real frequency_;
    QLabel* problem_;
    std::unique_ptr<NumberField> base_field_;
    std::unique_ptr<NumberField> frequency_field_;
};

} // namespace vail::app
