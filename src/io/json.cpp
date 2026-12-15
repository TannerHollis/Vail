#include <vale/io/json.hpp>

#include <charconv>
#include <cmath>
#include <cstdint>
#include <stdexcept>

namespace vale::io::json {

namespace {

constexpr int kMaxDepth = 64;

class Parser {
public:
    explicit Parser(const std::string& text) : s_(text) {
        if (s_.compare(0, 3, "\xEF\xBB\xBF") == 0) pos_ = 3;
    }

    Value document() {
        Value v = value(0);
        skip_space();
        if (pos_ != s_.size()) fail("unexpected text after the end of the document");
        return v;
    }

private:
    const std::string& s_;
    std::size_t pos_{0};

    [[noreturn]] void fail(const std::string& what) const {
        std::size_t line = 1;
        for (std::size_t i = 0; i < pos_ && i < s_.size(); ++i) line += (s_[i] == '\n');
        throw std::runtime_error("Line " + std::to_string(line) + ": " + what);
    }

    void skip_space() {
        while (pos_ < s_.size() &&
               (s_[pos_] == ' ' || s_[pos_] == '\n' || s_[pos_] == '\r' || s_[pos_] == '\t')) {
            ++pos_;
        }
    }

    char peek() {
        skip_space();
        if (pos_ >= s_.size()) fail("the file ends unexpectedly");
        return s_[pos_];
    }

    void expect(char c) {
        if (peek() != c) fail(std::string("expected '") + c + "'");
        ++pos_;
    }

    bool take(char c) {
        if (peek() != c) return false;
        ++pos_;
        return true;
    }

    void literal(const std::string& word) {
        if (s_.compare(pos_, word.size(), word) != 0) fail("unrecognized value");
        pos_ += word.size();
    }

    Value value(int depth) {
        if (depth > kMaxDepth) fail("nested too deeply");
        switch (peek()) {
            case '{': return object(depth);
            case '[': return array(depth);
            case '"': return Value{string()};
            case 't': literal("true"); return Value{true};
            case 'f': literal("false"); return Value{false};
            case 'n': literal("null"); return Value{nullptr};
            default: return number();
        }
    }

    Value object(int depth) {
        expect('{');
        Object obj;
        if (take('}')) return Value{std::move(obj)};
        do {
            std::string key = string();
            expect(':');
            obj.emplace_back(std::move(key), value(depth + 1));
        } while (take(','));
        expect('}');
        return Value{std::move(obj)};
    }

    Value array(int depth) {
        expect('[');
        Array arr;
        if (take(']')) return Value{std::move(arr)};
        do {
            arr.push_back(value(depth + 1));
        } while (take(','));
        expect(']');
        return Value{std::move(arr)};
    }

    Value number() {
        double d = 0.0;
        const auto [ptr, ec] = std::from_chars(s_.data() + pos_, s_.data() + s_.size(), d);
        if (ec != std::errc{} || !std::isfinite(d)) fail("invalid number");
        pos_ = static_cast<std::size_t>(ptr - s_.data());
        return Value{d};
    }

    std::uint32_t hex4() {
        if (pos_ + 4 > s_.size()) fail("invalid \\u escape");
        std::uint32_t cp = 0;
        const char* end = s_.data() + pos_ + 4;
        const auto [ptr, ec] = std::from_chars(s_.data() + pos_, end, cp, 16);
        if (ec != std::errc{} || ptr != end) fail("invalid \\u escape");
        pos_ += 4;
        return cp;
    }

    static void append_utf8(std::string& out, std::uint32_t cp) {
        const auto tail = [&out](std::uint32_t bits) { out += static_cast<char>(0x80 | (bits & 0x3F)); };
        if (cp < 0x80) {
            out += static_cast<char>(cp);
        } else if (cp < 0x800) {
            out += static_cast<char>(0xC0 | (cp >> 6));
            tail(cp);
        } else if (cp < 0x10000) {
            out += static_cast<char>(0xE0 | (cp >> 12));
            tail(cp >> 6);
            tail(cp);
        } else {
            out += static_cast<char>(0xF0 | (cp >> 18));
            tail(cp >> 12);
            tail(cp >> 6);
            tail(cp);
        }
    }

    std::uint32_t code_point() {
        const std::uint32_t cp = hex4();
        if (cp < 0xD800 || cp > 0xDFFF) return cp;
        // Characters beyond the basic plane are written as a surrogate pair.
        if (cp >= 0xDC00 || s_.compare(pos_, 2, "\\u") != 0) fail("invalid \\u escape");
        pos_ += 2;
        const std::uint32_t low = hex4();
        if (low < 0xDC00 || low > 0xDFFF) fail("invalid \\u escape");
        return 0x10000 + ((cp - 0xD800) << 10) + (low - 0xDC00);
    }

    std::string string() {
        expect('"');
        std::string out;
        while (true) {
            if (pos_ >= s_.size()) fail("unterminated text");
            const char c = s_[pos_++];
            if (c == '"') return out;
            if (c != '\\') {
                out += c;
                continue;
            }
            if (pos_ >= s_.size()) fail("unterminated text");
            switch (const char e = s_[pos_++]) {
                case '"': case '\\': case '/': out += e; break;
                case 'b': out += '\b'; break;
                case 'f': out += '\f'; break;
                case 'n': out += '\n'; break;
                case 'r': out += '\r'; break;
                case 't': out += '\t'; break;
                case 'u': append_utf8(out, code_point()); break;
                default: fail("invalid escape in text");
            }
        }
    }
};

void write_string(std::string& out, const std::string& s) {
    static constexpr char kHex[] = "0123456789abcdef";
    out += '"';
    for (const char c : s) {
        const auto u = static_cast<unsigned char>(c);
        if (c == '"' || c == '\\') {
            out += '\\';
            out += c;
        } else if (u < 0x20) {
            out += "\\u00";
            out += kHex[u >> 4];
            out += kHex[u & 0xF];
        } else {
            out += c;
        }
    }
    out += '"';
}

} // namespace

const Value* find(const Object& obj, const std::string& key) noexcept {
    for (const auto& [k, v] : obj) {
        if (k == key) return &v;
    }
    return nullptr;
}

Value parse(const std::string& text) { return Parser(text).document(); }

void write(std::string& out, const Value& value) {
    if (std::holds_alternative<std::nullptr_t>(value.data)) {
        out += "null";
    } else if (const auto* b = std::get_if<bool>(&value.data)) {
        out += *b ? "true" : "false";
    } else if (const auto* d = std::get_if<double>(&value.data)) {
        if (!std::isfinite(*d)) throw std::runtime_error("A value in the study is not a finite number.");
        char buf[40];
        const auto res = std::to_chars(buf, buf + sizeof buf, *d);
        out.append(buf, res.ptr);
    } else if (const auto* s = std::get_if<std::string>(&value.data)) {
        write_string(out, *s);
    } else if (const auto* arr = value.array()) {
        out += '[';
        for (std::size_t i = 0; i < arr->size(); ++i) {
            if (i) out += ", ";
            write(out, (*arr)[i]);
        }
        out += ']';
    } else if (const auto* obj = value.object()) {
        out += '{';
        for (std::size_t i = 0; i < obj->size(); ++i) {
            if (i) out += ", ";
            write_string(out, (*obj)[i].first);
            out += ": ";
            write(out, (*obj)[i].second);
        }
        out += '}';
    }
}

} // namespace vale::io::json
