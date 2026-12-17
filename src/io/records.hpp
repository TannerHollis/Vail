#pragma once

#include <vail/core/types.hpp>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <stdexcept>
#include <string>
#include <vector>

/// Lines of text with fields in them, for the formats that consist of such lines.
namespace vail::io {

/// One line of a file.
struct Record {
    int line{0};
    std::vector<std::string> fields;

    [[nodiscard]] std::string text(std::size_t at, const std::string& otherwise = {}) const {
        return at < fields.size() && !fields[at].empty() ? fields[at] : otherwise;
    }
    [[nodiscard]] Real number(std::size_t at, Real otherwise = 0.0) const {
        const std::string given = text(at);
        if (given.empty()) return otherwise;
        std::size_t used = 0;
        Real value = 0.0;
        try {
            value = std::stod(given, &used);
        } catch (const std::exception&) {
            used = 0;
        }
        if (used != given.size() || !std::isfinite(value)) {
            throw std::runtime_error("Line " + std::to_string(line) + ": \"" + given + "\" is not a number.");
        }
        return value;
    }
    [[nodiscard]] int whole(std::size_t at, int otherwise = 0) const {
        const Real value = number(at, otherwise);
        if (std::abs(value) > 2e9) throw std::runtime_error("Line " + std::to_string(line) + ": \"" + text(at) + "\" is too large.");
        return static_cast<int>(std::lround(value));
    }
};

/// Commas or blanks separate fields, quotes hold a name together, and a slash starts a comment.
inline std::vector<std::string> split(const std::string& line) {
    std::vector<std::string> out;
    std::string now;
    bool quoted = false, had_quotes = false;
    bool after_comma = true; // so that two commas in a row leave an empty field between them
    const auto finish = [&](bool at_comma) {
        while (!now.empty() && std::isspace(static_cast<unsigned char>(now.back()))) now.pop_back();
        now.erase(0, std::min(now.size(), now.find_first_not_of(" \t")));
        if (!now.empty() || had_quotes || (at_comma && after_comma)) {
            out.push_back(now);
            after_comma = false;
        }
        if (at_comma) after_comma = true;
        now.clear();
        had_quotes = false;
    };
    for (const char c : line) {
        if (c == '\'' || c == '"') {
            quoted = !quoted;
            had_quotes = true;
        } else if (quoted) {
            now += c;
        } else if (c == '/') {
            break;
        } else if (c == ',') {
            finish(true);
        } else if (std::isspace(static_cast<unsigned char>(c))) {
            finish(false);
        } else {
            now += c;
        }
    }
    finish(false);
    return out;
}

/// A name in quotes, which can then hold commas and blanks. Quotes in the name itself are left out.
inline std::string quoted(std::string name) {
    std::erase_if(name, [](char c) { return c == '\'' || c == '"' || c == '\n' || c == '\r'; });
    return "'" + name + "'";
}

} // namespace vail::io
