#pragma once

#include <vail/project/compare.hpp>

#include <map>
#include <string>

/// What comparing and merging both need to know about the records of a model.
namespace vail::project {

/// Within a relay group, rather than in a list of its own.
[[nodiscard]] bool is_part(RecordKind kind);

/// With `rounded`, numbers that only differ by the last digits are the same: both went through a change of base.
[[nodiscard]] bool same(const io::json::Value& a, const io::json::Value& b, bool rounded);

/// {kind: {number: what tells the record apart in any version of the model}}, without the parts of relay groups
using Keys = std::map<RecordKind, std::map<int, std::string>>;
[[nodiscard]] Keys keys_of(Study& study);

} // namespace vail::project
