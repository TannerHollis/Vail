#pragma once

#include "theme.hpp"

#include <vail/core/equipment_ref.hpp>
#include <vail/core/network.hpp>

#include <QWidget>

#include <optional>
#include <vector>

namespace vail::app {

/// A piece of equipment between its buses, as on the diagram, in the colors of their voltages.
class EquipmentSketch : public QWidget {
public:
    struct End {
        QString bus;
        Real kv{0.0};
        QString note;             // such as how the winding is connected
        bool breaker_open{false}; // drawn for lines and transformers
        std::optional<WindingConnection> winding; // of a transformer
    };
    struct Contents {
        Kind kind{Kind::Bus};
        QString name;
        QString note;
        std::vector<End> ends; // one bus, two, or three for a three-winding transformer
        bool in_service{true};
        bool reactor{false}; // a shunt that takes Mvar
    };

    explicit EquipmentSketch(QWidget* parent = nullptr);

    void set_contents(Contents contents);
    [[nodiscard]] const Contents& contents() const { return contents_; }

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    Contents contents_;
};

} // namespace vail::app
