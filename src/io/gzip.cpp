#include <vail/io/gzip.hpp>

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <functional>
#include <queue>
#include <stdexcept>
#include <utility>
#include <vector>

namespace vail::io {

namespace {

using Byte = unsigned char;

constexpr int kLiterals = 286, kDistances = 30, kEnd = 256;
constexpr int kMostBits = 15;
constexpr std::size_t kWindow = 32768, kShortest = 4, kLongest = 258;

// What the codes for lengths and distances start at, and how many bits follow them.
constexpr std::array<std::uint16_t, 29> kLengthBase{3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
constexpr std::array<std::uint8_t, 29> kLengthExtra{0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
constexpr std::array<std::uint16_t, 30> kDistanceBase{1,   2,   3,   4,   5,   7,    9,    13,   17,   25,   33,   49,   65,    97,    129,
                                                      193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
constexpr std::array<std::uint8_t, 30> kDistanceExtra{0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13};
constexpr std::array<std::uint8_t, 19> kOrder{16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15}; // of the code lengths

std::uint32_t crc32(std::string_view bytes) {
    static const auto table = [] {
        std::array<std::uint32_t, 256> t{};
        for (std::uint32_t i = 0; i < 256; ++i) {
            std::uint32_t c = i;
            for (int k = 0; k < 8; ++k) c = c & 1 ? 0xEDB88320u ^ (c >> 1) : c >> 1;
            t[i] = c;
        }
        return t;
    }();
    std::uint32_t c = ~0u;
    for (const char b : bytes) c = table[(c ^ static_cast<Byte>(b)) & 255] ^ (c >> 8);
    return ~c;
}

std::uint32_t reversed(std::uint32_t code, int bits) {
    std::uint32_t out = 0;
    for (int i = 0; i < bits; ++i) out |= ((code >> i) & 1) << (bits - 1 - i);
    return out;
}

// --- Writing ---------------------------------------------------------------------------------------------------------------

class BitWriter {
public:
    explicit BitWriter(std::string& out) : out_(out) {}
    void put(std::uint32_t value, int bits) {
        held_ |= std::uint64_t{value} << count_;
        count_ += bits;
        while (count_ >= 8) {
            out_ += static_cast<char>(held_ & 255);
            held_ >>= 8;
            count_ -= 8;
        }
    }
    void finish() {
        if (count_) put(0, 8 - count_);
    }

private:
    std::string& out_;
    std::uint64_t held_{0};
    int count_{0};
};

struct Codes {
    std::vector<std::uint8_t> bits;
    std::vector<std::uint32_t> code; // as it is written, with its first bit lowest
};

/// Huffman codes for how often each symbol occurs, none longer than `most` bits.
Codes codes_for(std::vector<std::uint32_t> often, int most) {
    // Some readers refuse a set of codes with fewer than two.
    for (std::size_t i = 0; i < often.size() && std::count_if(often.begin(), often.end(), [](auto n) { return n > 0; }) < 2; ++i) often[i] = std::max(often[i], 1u);
    const std::size_t n = often.size();
    Codes out{std::vector<std::uint8_t>(n), std::vector<std::uint32_t>(n)};
    for (;;) {
        std::vector<int> parent(n, -1);
        using Node = std::pair<std::uint64_t, int>;
        std::priority_queue<Node, std::vector<Node>, std::greater<>> open;
        for (std::size_t i = 0; i < n; ++i) if (often[i]) open.push({often[i], static_cast<int>(i)});
        while (open.size() > 1) {
            const Node a = open.top();
            open.pop();
            const Node b = open.top();
            open.pop();
            const int made = static_cast<int>(parent.size());
            parent.push_back(-1);
            parent[static_cast<std::size_t>(a.second)] = parent[static_cast<std::size_t>(b.second)] = made;
            open.push({a.first + b.first, made});
        }
        int longest = 0;
        for (std::size_t i = 0; i < n; ++i) {
            int depth = 0;
            for (int at = often[i] ? parent[i] : -1; at >= 0; at = parent[static_cast<std::size_t>(at)]) ++depth;
            out.bits[i] = static_cast<std::uint8_t>(std::min(depth, 255));
            longest = std::max(longest, depth);
        }
        if (longest <= most) break;
        for (auto& f : often) if (f) f = f / 2 + 1; // more even, so the tree gets flatter
    }
    std::uint32_t code = 0;
    for (int bits = 1; bits <= most; ++bits) {
        for (std::size_t i = 0; i < n; ++i) if (out.bits[i] == bits) out.code[i] = reversed(code++, bits);
        code <<= 1;
    }
    return out;
}

/// A literal has distance 0.
struct Token {
    std::uint16_t value; // the byte, or the length
    std::uint16_t distance;
};

int length_code(int length) {
    static const auto table = [] {
        std::array<std::uint8_t, kLongest + 1> t{};
        for (std::size_t c = 0; c < kLengthBase.size(); ++c) for (std::size_t l = kLengthBase[c]; l <= kLongest; ++l) t[l] = static_cast<std::uint8_t>(c);
        return t;
    }();
    return table[static_cast<std::size_t>(length)];
}

int distance_code(int distance) { return static_cast<int>(std::upper_bound(kDistanceBase.begin(), kDistanceBase.end(), distance) - kDistanceBase.begin()) - 1; }

void write_block(BitWriter& out, const std::vector<Token>& tokens, bool last) {
    std::vector<std::uint32_t> literals(kLiterals), distances(kDistances);
    literals[kEnd] = 1;
    for (const Token& t : tokens) {
        if (t.distance) {
            ++literals[static_cast<std::size_t>(257 + length_code(t.value))];
            ++distances[static_cast<std::size_t>(distance_code(t.distance))];
        } else {
            ++literals[t.value];
        }
    }
    const Codes lit = codes_for(std::move(literals), kMostBits), dist = codes_for(std::move(distances), kMostBits);

    // The lengths of both sets, with repeats shortened.
    std::vector<std::uint8_t> all = lit.bits;
    all.insert(all.end(), dist.bits.begin(), dist.bits.end());
    struct Run { int symbol, extra, bits; };
    std::vector<Run> runs;
    for (std::size_t i = 0; i < all.size();) {
        std::size_t same = 1;
        while (i + same < all.size() && all[i + same] == all[i]) ++same;
        std::size_t left = same;
        if (all[i] == 0) {
            while (left >= 3) {
                const std::size_t take = std::min<std::size_t>(left, 138);
                runs.push_back(take > 10 ? Run{18, static_cast<int>(take - 11), 7} : Run{17, static_cast<int>(take - 3), 3});
                left -= take;
            }
        } else {
            runs.push_back({all[i], 0, 0});
            for (--left; left >= 3;) {
                const std::size_t take = std::min<std::size_t>(left, 6);
                runs.push_back({16, static_cast<int>(take - 3), 2});
                left -= take;
            }
        }
        for (; left > 0; --left) runs.push_back({all[i], 0, 0});
        i += same;
    }
    std::vector<std::uint32_t> often(kOrder.size());
    for (const Run& r : runs) ++often[static_cast<std::size_t>(r.symbol)];
    const Codes lengths = codes_for(std::move(often), 7);

    out.put(last, 1);
    out.put(2, 2);
    out.put(kLiterals - 257, 5);
    out.put(kDistances - 1, 5);
    out.put(static_cast<std::uint32_t>(kOrder.size() - 4), 4);
    for (const auto symbol : kOrder) out.put(lengths.bits[symbol], 3);
    for (const Run& r : runs) {
        out.put(lengths.code[static_cast<std::size_t>(r.symbol)], lengths.bits[static_cast<std::size_t>(r.symbol)]);
        out.put(static_cast<std::uint32_t>(r.extra), r.bits);
    }
    for (const Token& t : tokens) {
        if (!t.distance) {
            out.put(lit.code[t.value], lit.bits[t.value]);
            continue;
        }
        const auto l = static_cast<std::size_t>(length_code(t.value)), d = static_cast<std::size_t>(distance_code(t.distance));
        out.put(lit.code[257 + l], lit.bits[257 + l]);
        out.put(static_cast<std::uint32_t>(t.value - kLengthBase[l]), kLengthExtra[l]);
        out.put(dist.code[d], dist.bits[d]);
        out.put(static_cast<std::uint32_t>(t.distance - kDistanceBase[d]), kDistanceExtra[d]);
    }
    out.put(lit.code[kEnd], lit.bits[kEnd]);
}

void deflate(std::string_view text, std::string& to) {
    constexpr int kHashBits = 15, kTries = 48;
    constexpr std::size_t kBlock = 1 << 16, kGood = 64; // tokens in a block; a match that is long enough to take at once
    constexpr std::size_t kNone = ~std::size_t{0};
    const auto* data = reinterpret_cast<const Byte*>(text.data());
    const std::size_t size = text.size();
    std::vector<std::size_t> newest(std::size_t{1} << kHashBits, kNone), before(kWindow, kNone); // places that start alike
    const auto hash = [data](std::size_t at) {
        std::uint32_t v;
        std::memcpy(&v, data + at, 4);
        return static_cast<std::size_t>((v * 2654435761u) >> (32 - kHashBits));
    };
    const auto remember = [&](std::size_t at) {
        if (at + kShortest > size) return;
        auto& slot = newest[hash(at)];
        before[at % kWindow] = slot;
        slot = at;
    };
    const auto find = [&](std::size_t at, std::size_t beat) -> std::pair<std::size_t, std::size_t> { // length, distance
        std::size_t best = beat, distance = 0;
        const std::size_t most = std::min(kLongest, size - at);
        if (most < kShortest || beat >= most) return {0, 0};
        int tries = kTries;
        for (std::size_t other = newest[hash(at)]; other != kNone && at - other <= kWindow && tries-- > 0;) {
            if (data[other + best] == data[at + best]) {
                std::size_t n = 0;
                while (n < most && data[other + n] == data[at + n]) ++n;
                if (n > best) {
                    best = n;
                    distance = at - other;
                    if (n == most) break;
                }
            }
            const std::size_t next = before[other % kWindow];
            if (next == kNone || next >= other) break; // that place was used again
            other = next;
        }
        return distance ? std::pair{best, distance} : std::pair<std::size_t, std::size_t>{0, 0};
    };

    BitWriter out(to);
    std::vector<Token> tokens;
    tokens.reserve(kBlock + 2);
    const auto add = [&](Token t) {
        tokens.push_back(t);
        if (tokens.size() < kBlock) return;
        write_block(out, tokens, false);
        tokens.clear();
    };
    std::size_t at = 0;
    auto found = std::pair<std::size_t, std::size_t>{0, 0};
    bool looked = false; // at this place already
    while (at < size) {
        if (!looked) found = find(at, kShortest - 1);
        looked = false;
        remember(at);
        if (!found.first) {
            add({data[at++], 0});
            continue;
        }
        // One byte later there can be a longer one.
        if (found.first < kGood && at + 1 < size) {
            if (const auto later = find(at + 1, found.first); later.first) {
                add({data[at++], 0});
                found = later;
                looked = true;
                continue;
            }
        }
        add({static_cast<std::uint16_t>(found.first), static_cast<std::uint16_t>(found.second)});
        for (std::size_t i = 1; i < found.first; ++i) remember(at + i);
        at += found.first;
    }
    write_block(out, tokens, true);
    out.finish();
}

// --- Reading ---------------------------------------------------------------------------------------------------------------

class BitReader {
public:
    explicit BitReader(std::string_view bytes) : next_(reinterpret_cast<const Byte*>(bytes.data())), end_(next_ + bytes.size()) {}

    /// The next bits without taking them. Behind the end they are zero.
    std::uint32_t look(int bits) {
        while (count_ <= 56 && next_ != end_) {
            held_ |= std::uint64_t{*next_++} << count_;
            count_ += 8;
        }
        return static_cast<std::uint32_t>(held_ & ((std::uint64_t{1} << bits) - 1));
    }
    /// False if there are fewer.
    bool skip(int bits) {
        if (bits > count_) return false;
        held_ >>= bits;
        count_ -= bits;
        return true;
    }
    bool take(int bits, std::uint32_t& value) {
        value = look(bits);
        return skip(bits);
    }
    void to_byte() { (void)skip(count_ % 8); }
    [[nodiscard]] const Byte* place() const { return next_ - count_ / 8; }

private:
    const Byte* next_;
    const Byte* end_;
    std::uint64_t held_{0};
    int count_{0};
};

class Decoder {
public:
    /// False if no set of codes has these lengths.
    bool set(const std::uint8_t* bits, std::size_t n) {
        count_.fill(0);
        for (std::size_t i = 0; i < n; ++i) ++count_[bits[i]];
        count_[0] = 0;
        int left = 1;
        for (int b = 1; b <= kMostBits; ++b) {
            left = left * 2 - count_[static_cast<std::size_t>(b)];
            if (left < 0) return false;
        }
        std::array<std::uint32_t, kMostBits + 2> start{}, code{};
        for (std::size_t b = 1; b <= kMostBits; ++b) {
            start[b + 1] = start[b] + static_cast<std::uint32_t>(count_[b]);
            code[b + 1] = (code[b] + static_cast<std::uint32_t>(count_[b])) << 1;
        }
        symbols_.assign(n, 0);
        quick_.fill(0);
        for (std::size_t i = 0; i < n; ++i) {
            const int b = bits[i];
            if (!b) continue;
            const auto at = static_cast<std::size_t>(b);
            symbols_[start[at]++] = static_cast<std::uint16_t>(i);
            const std::uint32_t mine = code[at]++;
            if (b > kQuick) continue;
            for (std::uint32_t k = reversed(mine, b); k < quick_.size(); k += 1u << b) quick_[k] = static_cast<std::uint16_t>(i << 4 | static_cast<std::size_t>(b));
        }
        return true;
    }
    /// -1 if there is no such code.
    int read(BitReader& in) const {
        const std::uint32_t ahead = in.look(kMostBits);
        if (const auto q = quick_[ahead & (quick_.size() - 1)]) return in.skip(q & 15) ? q >> 4 : -1;
        int code = 0, first = 0, index = 0;
        for (int b = 1; b <= kMostBits; ++b) {
            code |= static_cast<int>((ahead >> (b - 1)) & 1);
            const int n = count_[static_cast<std::size_t>(b)];
            if (code - first < n) return in.skip(b) ? symbols_[static_cast<std::size_t>(index + code - first)] : -1;
            index += n;
            first = (first + n) << 1;
            code <<= 1;
        }
        return -1;
    }

private:
    static constexpr int kQuick = 10;
    std::array<int, kMostBits + 1> count_{};
    std::vector<std::uint16_t> symbols_;
    std::array<std::uint16_t, 1 << kQuick> quick_{}; // symbol and length of the short codes
};

bool read_codes(BitReader& in, Decoder& literals, Decoder& distances) {
    std::uint32_t nl = 0, nd = 0, nc = 0;
    if (!in.take(5, nl) || !in.take(5, nd) || !in.take(4, nc) || nl > 29 || nd > 29) return false;
    nl += 257;
    nd += 1;
    std::array<std::uint8_t, 19> order{};
    for (std::size_t i = 0; i < nc + 4; ++i) {
        std::uint32_t b = 0;
        if (!in.take(3, b)) return false;
        order[kOrder[i]] = static_cast<std::uint8_t>(b);
    }
    Decoder lengths;
    if (!lengths.set(order.data(), order.size())) return false;
    std::array<std::uint8_t, 320> bits{};
    for (std::size_t i = 0; i < nl + nd;) {
        const int symbol = lengths.read(in);
        if (symbol < 0) return false;
        if (symbol < 16) {
            bits[i++] = static_cast<std::uint8_t>(symbol);
            continue;
        }
        std::uint32_t more = 0;
        if (symbol == 16 && i == 0) return false;
        const std::uint8_t value = symbol == 16 ? bits[i - 1] : std::uint8_t{0};
        if (!in.take(symbol == 16 ? 2 : symbol == 17 ? 3 : 7, more)) return false;
        const std::size_t n = more + (symbol == 18 ? 11u : 3u);
        if (i + n > nl + nd) return false;
        std::fill_n(bits.begin() + static_cast<std::ptrdiff_t>(i), n, value);
        i += n;
    }
    return bits[kEnd] && literals.set(bits.data(), nl) && distances.set(bits.data() + nl, nd);
}

/// Adds to `out` up to where the data is wrong. Returns whether it got to the end.
bool inflate(BitReader& in, const Byte* end, std::string& out) {
    const std::size_t start = out.size();
    static const auto fixed = [] {
        std::array<std::uint8_t, 288> l{};
        for (std::size_t i = 0; i < l.size(); ++i) l[i] = i < 144 ? 8 : i < 256 ? 9 : i < 280 ? 7 : 8;
        std::array<std::uint8_t, 30> d{};
        d.fill(5);
        std::pair<Decoder, Decoder> both;
        (void)both.first.set(l.data(), l.size());
        (void)both.second.set(d.data(), d.size());
        return both;
    }();
    for (;;) {
        std::uint32_t last = 0, type = 0;
        if (!in.take(1, last) || !in.take(2, type) || type == 3) return false;
        if (type == 0) {
            std::uint32_t n = 0, check = 0;
            in.to_byte();
            if (!in.take(16, n) || !in.take(16, check) || (n ^ check) != 0xFFFF) return false;
            const Byte* from = in.place();
            const std::size_t there = std::min<std::size_t>(n, static_cast<std::size_t>(end - from));
            out.append(reinterpret_cast<const char*>(from), there);
            if (there < n) return false;
            in = BitReader({reinterpret_cast<const char*>(from + n), static_cast<std::size_t>(end - from - static_cast<std::ptrdiff_t>(n))});
        } else {
            Decoder own_literals, own_distances;
            if (type == 2 && !read_codes(in, own_literals, own_distances)) return false;
            const Decoder& literals = type == 2 ? own_literals : fixed.first;
            const Decoder& distances = type == 2 ? own_distances : fixed.second;
            for (;;) {
                const int symbol = literals.read(in);
                if (symbol < 0) return false;
                if (symbol < kEnd) {
                    out += static_cast<char>(symbol);
                    continue;
                }
                if (symbol == kEnd) break;
                const auto l = static_cast<std::size_t>(symbol - 257);
                std::uint32_t more = 0, farther = 0;
                if (l >= kLengthBase.size() || !in.take(kLengthExtra[l], more)) return false;
                const int d = distances.read(in);
                if (d < 0 || !in.take(kDistanceExtra[static_cast<std::size_t>(d)], farther)) return false;
                const std::size_t length = kLengthBase[l] + more, distance = kDistanceBase[static_cast<std::size_t>(d)] + farther;
                if (distance > out.size() - start) return false;
                const std::size_t from = out.size() - distance;
                if (distance >= length) {
                    out.resize(out.size() + length);
                    std::memcpy(out.data() + out.size() - length, out.data() + from, length);
                } else { // it repeats itself
                    for (std::size_t i = 0; i < length; ++i) out += out[from + i];
                }
            }
        }
        if (last) {
            in.to_byte();
            return true;
        }
    }
}

// --- The format around it ----------------------------------------------------------------------------------------------------

struct Header {
    std::size_t size{0};
    std::optional<std::string> comment;
};

std::optional<Header> header_of(std::string_view b, bool only_comment = false) {
    if (!is_gzip(b) || b.size() < 10) return std::nullopt;
    const auto flags = static_cast<Byte>(b[3]);
    if (flags & 0xE0) return std::nullopt;
    std::size_t at = 10;
    if (flags & 4) {
        if (b.size() < at + 2) return std::nullopt;
        at += 2 + static_cast<Byte>(b[at]) + (std::size_t{static_cast<Byte>(b[at + 1])} << 8);
    }
    Header out;
    for (const int flag : {8, 16}) {
        if (!(flags & flag)) continue;
        const auto end = at < b.size() ? b.find('\0', at) : std::string_view::npos;
        if (end == std::string_view::npos) return std::nullopt;
        if (flag == 16) out.comment = std::string(b.substr(at, end - at));
        at = end + 1;
    }
    if (only_comment) return out;
    if (flags & 2) at += 2;
    if (at > b.size()) return std::nullopt;
    out.size = at;
    return out;
}

void put_number(std::string& out, std::uint32_t n) {
    for (int i = 0; i < 4; ++i) out += static_cast<char>((n >> (8 * i)) & 255);
}

std::uint32_t number_at(const Byte* p) { return p[0] | std::uint32_t{p[1]} << 8 | std::uint32_t{p[2]} << 16 | std::uint32_t{p[3]} << 24; }

} // namespace

std::string gzip(std::string_view text, std::string_view comment, std::string_view name) {
    std::string out{'\x1F', '\x8B', '\x08', static_cast<char>((name.empty() ? 0 : 8) | (comment.empty() ? 0 : 16)), 0, 0, 0, 0, 0, '\xFF'};
    for (const auto words : {name, comment}) if (!words.empty()) out.append(words).push_back('\0');
    deflate(text, out);
    put_number(out, crc32(text));
    put_number(out, static_cast<std::uint32_t>(text.size()));
    return out;
}

bool is_gzip(std::string_view b) { return b.starts_with("\x1F\x8B\x08"); }

std::optional<std::string> gzip_comment(std::string_view bytes) {
    const auto header = header_of(bytes, true);
    return header ? header->comment : std::nullopt;
}

Unpacked gunzip(std::string_view bytes) {
    Unpacked out;
    const Byte* end = reinterpret_cast<const Byte*>(bytes.data()) + bytes.size();
    while (!bytes.empty()) {
        const auto header = header_of(bytes);
        if (!header) return out;
        const std::size_t from = out.text.size();
        BitReader in(bytes.substr(header->size));
        if (!inflate(in, end, out.text)) return out;
        const Byte* p = in.place();
        if (end - p < 8) return out;
        const std::string_view part = std::string_view(out.text).substr(from);
        if (number_at(p) != crc32(part) || number_at(p + 4) != static_cast<std::uint32_t>(part.size())) return out;
        out.intact = out.text.size();
        out.whole = true;
        p += 8;
        bytes = {reinterpret_cast<const char*>(p), static_cast<std::size_t>(end - p)};
        if (!bytes.empty()) out.whole = false; // until the next part is right too
    }
    return out;
}

std::string readable_text(std::string bytes) {
    if (!is_gzip(bytes)) return bytes;
    Unpacked unpacked = gunzip(bytes);
    if (!unpacked.intact) throw std::runtime_error("The file is damaged, so the study in it can't be read. Look for an earlier copy of it.");
    if (!unpacked.whole) {
        // Text that is wrong can look complete. Without the end of its list, whoever reads the part sees that something is missing.
        if (const auto end = unpacked.text.rfind("\n  ]"); end != std::string::npos && end >= unpacked.intact) unpacked.text.resize(end);
    }
    return std::move(unpacked.text);
}

} // namespace vail::io
