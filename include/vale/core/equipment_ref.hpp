#pragma once

#include <compare>

namespace vale {

/// Kinds of equipment. The numbers are stored in study files: add new kinds at the end.
enum class Kind { Bus, Line, Transformer2W, Transformer3W, Generator, Inverter, Load, Shunt };

/// Names one piece of equipment in a network.
struct Ref {
    Kind kind{Kind::Bus};
    int id{0};
    auto operator<=>(const Ref&) const = default;
};

} // namespace vale
