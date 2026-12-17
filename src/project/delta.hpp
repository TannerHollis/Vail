#pragma once

#include <string>
#include <string_view>

/// One text as its differences from another, in a few bytes. Internal to the history.
namespace vail::project {

/// What has to be known besides `from` to make `to`. With an empty `from`, this is `to` itself in a shorter form.
[[nodiscard]] std::string difference(std::string_view from, std::string_view to);
/// Throws std::runtime_error if the bytes are damaged. They can also be damaged without being noticed here.
[[nodiscard]] std::string restore(std::string_view from, std::string_view difference);

[[nodiscard]] std::string to_base64(std::string_view bytes);
/// Throws std::runtime_error if it isn't base64.
[[nodiscard]] std::string from_base64(std::string_view text);

} // namespace vail::project
