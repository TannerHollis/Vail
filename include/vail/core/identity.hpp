#pragma once

#include <string>

namespace vail {

/// What tells one record from all others, for as long as it exists. Unlike a number, it never changes and is never used again, so
/// the same line can be found in two versions of a model. See edit/records.hpp for who gives it out.
struct Identity {
    std::string text; // empty: none yet
    [[nodiscard]] bool empty() const noexcept { return text.empty(); }
    auto operator<=>(const Identity&) const = default;
};

/// One that nothing else has.
[[nodiscard]] Identity new_identity();

/// Whether it was made from the number of the record, as for files that had none. The same number in another file may then be
/// something else.
[[nodiscard]] bool from_number(const Identity& identity) noexcept;

} // namespace vail
