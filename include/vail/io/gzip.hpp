#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>

/// Compression in the gzip format (RFC 1951 and 1952), which nearly every other program can read too.
namespace vail::io {

/// One compressed part. Parts can follow each other in a file, and then their texts belong together. The comment and the name are in front
/// of the data, uncompressed. Neither may contain a zero byte.
[[nodiscard]] std::string gzip(std::string_view text, std::string_view comment = {}, std::string_view name = {});

[[nodiscard]] bool is_gzip(std::string_view bytes);
/// The comment of the first part. The start of a file is enough. Nothing if there is none, or if it isn't complete.
[[nodiscard]] std::optional<std::string> gzip_comment(std::string_view bytes);

struct Unpacked {
    std::string text;      // up to the first damage, so the end can be wrong
    std::size_t intact{0}; // bytes of the text whose checksums are right
    bool whole{false};     // nothing is damaged or missing
};
/// Never throws because of what is in the bytes.
[[nodiscard]] Unpacked gunzip(std::string_view bytes);

/// The text of a file, compressed or not. If only a later part is damaged, the text ends there. Throws std::runtime_error if the first part is.
[[nodiscard]] std::string readable_text(std::string bytes);

} // namespace vail::io
