#pragma once

#include <cstddef>

#include <compare>

namespace vail {

/// Kinds of equipment. The numbers are stored in study files: add new kinds at the end.
enum class Kind { Bus, Line, Transformer2W, Transformer3W, Generator, Inverter, Load, Shunt, GroundingBank };

/// Names one piece of equipment in a network.
struct Ref {
    Kind kind{Kind::Bus};
    int id{0};
    auto operator<=>(const Ref&) const = default;
};

/// Where on a line or transformer something is: at the bus of one of its ends, or between ground and the neutral of one of
/// its windings. A grounding bank only has its first neutral. The numbers are stored in study files: add new ones at the end.
enum class End { First, Second, Third, FirstNeutral, SecondNeutral, ThirdNeutral };

[[nodiscard]] constexpr bool is_neutral(End end) noexcept { return end >= End::FirstNeutral; }
/// The number of the end or winding, from 0.
[[nodiscard]] constexpr std::size_t index_of(End end) noexcept { return static_cast<std::size_t>(end) % 3; }

} // namespace vail
