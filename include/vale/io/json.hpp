#pragma once

#include <cstddef>
#include <string>
#include <utility>
#include <variant>
#include <vector>

namespace vale::io::json {

struct Value;
using Array = std::vector<Value>;
using Object = std::vector<std::pair<std::string, Value>>; // keeps file order

struct Value {
    std::variant<std::nullptr_t, bool, double, std::string, Array, Object> data{nullptr};

    [[nodiscard]] const Object* object() const noexcept { return std::get_if<Object>(&data); }
    [[nodiscard]] const Array* array() const noexcept { return std::get_if<Array>(&data); }
};

[[nodiscard]] const Value* find(const Object& obj, const std::string& key) noexcept;

/// Throws std::runtime_error with a line number on malformed input.
[[nodiscard]] Value parse(const std::string& text);

/// Compact single-line form. Numbers are written so that they read back exactly.
/// Throws std::runtime_error on NaN or infinity, which JSON cannot represent.
void write(std::string& out, const Value& value);

} // namespace vale::io::json
