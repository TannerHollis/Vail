#pragma once

#include <vail/core/network.hpp>
#include <vail/protection/relay_models.hpp>

#include <optional>
#include <string>
#include <vector>

/// Changing relays, the same way for the window and for scripts.
namespace vail::edit {

/// A relay at one end of a line or transformer, without a number or name. Nothing if the branch is not in the network.
[[nodiscard]] std::optional<protection::RelayGroup> blank_relay(const NetworkModel& net, Ref branch, End end);

/// Add a relay group there, named after its bus and without any relay in it yet. Returns its number, or 0 if there is no such end.
int add_relay(const NetworkModel& net, std::vector<protection::RelayGroup>& relays, Ref branch, End end);

/// Whether the breaker at one end of a line or transformer is closed. Nothing where there is none, as in a neutral.
[[nodiscard]] std::optional<bool> breaker_closed(const NetworkModel& net, Ref branch, End end);
/// Open or close it, with all of its poles.
void set_breaker(NetworkModel& net, Ref branch, End end, bool closed);

/// The ratios a new element starts with: no CT ratio yet, and the voltage of the bus the relay is at.
[[nodiscard]] protection::InstrumentTransformers blank_transformers(const NetworkModel& net, const protection::RelayGroup& relay);

/// New elements, without a pickup or reach. A zone takes its angle and compensation from the relay's line.
[[nodiscard]] protection::OvercurrentElement blank_overcurrent(const NetworkModel& net, const protection::RelayGroup& relay);
[[nodiscard]] protection::DistanceZone blank_zone(const NetworkModel& net, const protection::RelayGroup& relay);
[[nodiscard]] protection::DifferentialElement blank_differential(const NetworkModel& net, const protection::RelayGroup& relay);

/// Zero-sequence compensation, (Z0 - Z1) / 3 Z1. Nothing without both impedances.
[[nodiscard]] std::optional<Complex> line_k0(const TransmissionLine& line);

/// The wanted name, with a number after it if an element of the relay has it already.
[[nodiscard]] std::string free_element_name(const protection::RelayGroup& relay, const std::string& wanted);

/// Names of the zones and overcurrent elements that can enable this one: all in the same relay but itself and those that wait for it.
[[nodiscard]] std::vector<std::string> possible_enablers(const protection::RelayGroup& relay, const std::string& element);

/// Give an element another name, also in the trip equation and where it enables others.
void rename_element(protection::RelayGroup& relay, const std::string& from, const std::string& to);
/// Delete an element. What it enabled works without a condition from then on.
void remove_element(protection::RelayGroup& relay, const std::string& name);

/// The relays at a breaker. The first one to be recorded is the one that the elements already there are in.
/// Changing names here does not follow them into coordination pairs: see study::add_device() and the others there.
[[nodiscard]] std::string free_device_name(const protection::RelayGroup& relay); // A, B, ...
/// What cannot be right about the name of a relay, as a sentence, or nothing.
[[nodiscard]] std::optional<std::string> device_name_problem(const std::string& name);
/// Names of the elements in one of them.
[[nodiscard]] std::vector<std::string> elements_in(const protection::RelayGroup& relay, const std::string& device);
/// Delete one of them with its elements.
void remove_device(protection::RelayGroup& relay, const std::string& device);

/// Delete a relay. No other relay goes on looking for it.
void remove_relay(std::vector<protection::RelayGroup>& relays, int id);

/// Give the elements the roles in a pilot scheme that their names say, as in "Z2G" or "67N". Older files have no other sign of them.
void pilot_roles_from_names(protection::RelayGroup& relay);

/// Give every element at a breaker the same CT and VT ratio, or those in the same relay as `like`.
void set_transformers(protection::RelayGroup& relay, const protection::InstrumentTransformers& transformers, const std::string& like = {});

/// Give a zone's ohms in primary or secondary values. The zone itself stays the same. False without CT and VT ratios.
bool convert_zone_ohms(protection::DistanceZone& zone, bool primary);
/// Give every zone in the same relay the load blocking of this one. False if ohms cannot be converted for want of a CT or VT ratio.
[[nodiscard]] bool share_load_blocking(protection::RelayGroup& relay, const std::string& zone_id);

/// The first setting that cannot be right, as a sentence, or nothing. Settings not entered yet are not a problem.
[[nodiscard]] std::optional<std::string> relay_problem(
    const NetworkModel& net, const std::vector<protection::RelayGroup>& relays, const protection::RelayGroup& relay);

} // namespace vail::edit
