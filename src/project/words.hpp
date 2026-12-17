#pragma once

#include <vail/project/compare.hpp>

namespace vail::project {

/// A model, and the record of it that a value is in.
struct Shown {
    const Study& study;
    const io::json::Object* record{nullptr};
};

/// A value in words, with its unit. `exact` is for two that would look the same otherwise.
[[nodiscard]] std::string value_text(const Shown& from, RecordKind kind, const std::string& field, const io::json::Value& value, bool exact);
[[nodiscard]] std::string system_value_text(const std::string& field, const io::json::Value& value, bool exact);

/// What a record is called, also without a name of its own. Parts of a relay group go by their name in it, so they get none here.
[[nodiscard]] std::string record_name(const Study& study, RecordKind kind, int number);

} // namespace vail::project
