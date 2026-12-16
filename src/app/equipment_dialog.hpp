#pragma once

#include "document.hpp"

#include <QDialog>

#include <functional>
#include <utility>
#include <vector>

class QCheckBox;
class QComboBox;
class QFormLayout;
class QLabel;
class QLineEdit;
class QTabWidget;

namespace vale::app {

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

/// Property dialog for one piece of equipment. Fields write into a draft study when the user presses OK.
class EquipmentDialog : public QDialog {
    Q_OBJECT

public:
    EquipmentDialog(Study& draft, Ref& ref, bool is_new, QWidget* parent = nullptr);

    /// Show the dialog. Returns false if the user cancelled or changed nothing.
    /// With `damage`, it opens at the data for the damage curve.
    static bool edit(Study& draft, Ref& ref, bool is_new, QWidget* parent, bool damage = false);

    void accept() override;

private:
    void build_bus(Bus& bus);
    void build_line(TransmissionLine& line);
    void build_transformer2(Transformer2W& x);
    void build_transformer3(Transformer3W& x);
    void build_generator(Generator& g);
    void build_inverter(InverterBasedResource& i);
    void build_load(Load& l);
    void build_shunt(Shunt& s);

    QFormLayout* add_tab(const QString& title);
    NumberField& number(QFormLayout* form, const QString& label, Real& target, const QString& unit = {}, Real factor = 1.0);
    /// R and X side by side. Returns their positions in fields_.
    std::pair<std::size_t, std::size_t> impedance(QFormLayout* form, const QString& label, Real& r, Real& x,
                                                   const QString& unit, Real factor = 1.0);
    QLineEdit* text(QFormLayout* form, const QString& label, std::string& target);
    QCheckBox* check(QFormLayout* form, const QString& label, bool& target);
    void poles(QFormLayout* form, const QString& label, std::array<bool, 3>& closed);
    void connection(QFormLayout* form, const QString& label, WindingConnection& target);
    void fixed(QFormLayout* form, const QString& label, const QString& value);
    QComboBox* bus_choice(QFormLayout* form, const QString& label, int& target, const std::vector<int>& offered);
    [[nodiscard]] QString bus_name(int id) const;
    QLineEdit* make_edit(QFormLayout* form);

    Study& draft_;
    Ref& ref_;
    bool is_new_;
    QTabWidget* tabs_;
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
    std::unique_ptr<NumberField> base_field_;
    std::unique_ptr<NumberField> frequency_field_;
};

} // namespace vale::app
