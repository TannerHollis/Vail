#pragma once

#include <vale/core/network.hpp>
#include <vale/protection/relay_models.hpp>

#include <optional>
#include <string>
#include <vector>

/// Changing relays, the same way for the window and for scripts.
namespace vale::edit {

/// A relay at one end of a line or transformer, without a number or name. Its CT ratio and breaker are for the user to
/// enter; the VT ratio starts from the bus. Nothing if the branch is not in the network.
[[nodiscard]] std::optional<protection::RelayGroup> blank_relay(const NetworkModel& net, int branch_id, bool is_transformer, bool at_from);

/// New elements, without a pickup or reach. A zone takes its angle and compensation from the relay's line.
[[nodiscard]] protection::OvercurrentElement blank_overcurrent();
[[nodiscard]] protection::DistanceZone blank_zone(const NetworkModel& net, const protection::RelayGroup& relay);
[[nodiscard]] protection::DifferentialElement blank_differential();

/// Zero-sequence compensation, (Z0 - Z1) / 3 Z1. Nothing without both impedances.
[[nodiscard]] std::optional<Complex> line_k0(const TransmissionLine& line);

/// The wanted name, with a number after it if an element of the relay has it already.
[[nodiscard]] std::string free_element_name(const protection::RelayGroup& relay, const std::string& wanted);

/// Delete a relay. No other relay goes on looking for it.
void remove_relay(std::vector<protection::RelayGroup>& relays, int id);

/// Give a zone's ohms in primary or secondary values. The zone itself stays the same. False without CT and VT ratios.
bool convert_zone_ohms(protection::DistanceZone& zone, const protection::InstrumentTransformers& transformers, bool primary);

/// The first setting that cannot be right, as a sentence, or nothing. Settings not entered yet are not a problem.
[[nodiscard]] std::optional<std::string> relay_problem(
    const NetworkModel& net, const std::vector<protection::RelayGroup>& relays, const protection::RelayGroup& relay);

} // namespace vale::edit
