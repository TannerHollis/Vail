#include "delta.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cstdint>
#include <cstring>
#include <stdexcept>
#include <vector>

// The target is written as pieces: some new bytes, and then a stretch that is copied from what is known by then, which is the other
// text followed by the target so far. So one changed number in a large model takes a few dozen bytes, and the repeated words of a whole
// model are stored once.

namespace vail::project {

namespace {

constexpr std::size_t kShortest = 8;    // a copy; less is not worth its two numbers
constexpr std::size_t kMost = 1u << 30; // of a model. Stops damaged bytes from filling the memory
constexpr int kTries = 12;              // earlier places with the same bytes

std::runtime_error damaged() { return std::runtime_error("The stored version is damaged."); }

void put(std::string& out, std::uint64_t n) {
    for (; n >= 128; n >>= 7) out += static_cast<char>((n & 127) | 128);
    out += static_cast<char>(n);
}

std::uint64_t take(std::string_view& in) {
    std::uint64_t n = 0;
    for (int shift = 0; shift < 63 && !in.empty(); shift += 7) {
        const auto byte = static_cast<unsigned char>(in.front());
        in.remove_prefix(1);
        n |= std::uint64_t{byte & 127u} << shift;
        if (byte < 128) return n;
    }
    throw damaged();
}

/// Small numbers of either sign in few bytes.
std::uint64_t unsign(std::int64_t n) { return (static_cast<std::uint64_t>(n) << 1) ^ static_cast<std::uint64_t>(n >> 63); }
std::int64_t resign(std::uint64_t n) { return static_cast<std::int64_t>(n >> 1) ^ -static_cast<std::int64_t>(n & 1); }

} // namespace

std::string difference(std::string_view from, std::string_view to) {
    if (from.size() + to.size() > kMost) throw std::runtime_error("The model is too large for a history.");
    std::string all;
    all.reserve(from.size() + to.size());
    all.append(from).append(to);
    const std::size_t start = from.size(), end = all.size();

    const int bits = std::clamp(static_cast<int>(std::bit_width(end)), 10, 22);
    std::vector<std::uint32_t> newest(std::size_t{1} << bits, 0), earlier(end, 0); // places plus one
    const auto slot = [&](std::size_t at) {
        std::uint64_t word;
        std::memcpy(&word, all.data() + at, sizeof word);
        return static_cast<std::size_t>((word * 0x9E3779B97F4A7C15ull) >> (64 - bits));
    };
    std::size_t seen = 0;
    const auto learn = [&](std::size_t until) {
        for (; seen < until && seen + kShortest <= end; ++seen) {
            auto& head = newest[slot(seen)];
            earlier[seen] = head;
            head = static_cast<std::uint32_t>(seen + 1);
        }
    };
    const auto length = [&](std::size_t a, std::size_t b) {
        std::size_t n = 0;
        while (b + n < end && all[a + n] == all[b + n]) ++n;
        return n;
    };

    std::string out;
    put(out, to.size());
    std::size_t at = start, fresh = start; // from `fresh` on, nothing is written yet
    std::size_t next = 0;                  // where the last copy ended
    while (at < end) {
        learn(at);
        std::size_t best = 0, source = 0;
        const auto try_place = [&](std::size_t place) {
            if (place >= at) return;
            const auto n = length(place, at);
            if (n > best) best = n, source = place;
        };
        try_place(next + (at - fresh)); // after a value of the same length changed, it goes on in step
        if (best < 64 && at + kShortest <= end) {
            std::uint32_t place = newest[slot(at)];
            for (int i = 0; i < kTries && place; ++i, place = earlier[place - 1]) try_place(place - 1);
        }
        if (best < kShortest) {
            ++at;
            continue;
        }
        put(out, at - fresh);
        out.append(all, fresh, at - fresh);
        put(out, best);
        put(out, unsign(static_cast<std::int64_t>(source) - static_cast<std::int64_t>(next)));
        next = source + best;
        at += best;
        fresh = at;
    }
    if (fresh < end) {
        put(out, end - fresh);
        out.append(all, fresh, end - fresh);
    }
    return out;
}

std::string restore(std::string_view from, std::string_view in) {
    const std::uint64_t size = take(in);
    if (size > kMost) throw damaged();
    std::string out; // places below from.size() are in the other text, and the rest in this one
    std::size_t next = 0;
    while (out.size() < size) {
        const std::uint64_t fresh = take(in);
        if (fresh > in.size() || fresh > size - out.size()) throw damaged();
        out.append(in.substr(0, static_cast<std::size_t>(fresh)));
        in.remove_prefix(static_cast<std::size_t>(fresh));
        if (out.size() == size) break;
        std::uint64_t count = take(in);
        const std::int64_t source = static_cast<std::int64_t>(next) + resign(take(in));
        if (count == 0 || count > size - out.size() || source < 0 || static_cast<std::uint64_t>(source) >= from.size() + out.size()) throw damaged();
        std::size_t place = static_cast<std::size_t>(source);
        next = place + static_cast<std::size_t>(count);
        if (place < from.size()) {
            const auto part = from.substr(place, static_cast<std::size_t>(count));
            out.append(part);
            count -= part.size();
            place += part.size();
        }
        if (!count) continue;
        for (place -= from.size(); count; --count) { // it can overlap what it makes
            if (place >= out.size()) throw damaged();
            out += out[place++];
        }
    }
    if (!in.empty()) throw damaged();
    return out;
}

namespace {
constexpr std::string_view kDigits = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
}

std::string to_base64(std::string_view bytes) {
    std::string out;
    out.reserve((bytes.size() + 2) / 3 * 4);
    for (std::size_t i = 0; i < bytes.size(); i += 3) {
        std::uint32_t n = 0;
        for (std::size_t j = 0; j < 3; ++j) n = n << 8 | (i + j < bytes.size() ? static_cast<unsigned char>(bytes[i + j]) : 0u);
        for (std::size_t j = 0; j < 4; ++j) out += i + j <= bytes.size() ? kDigits[(n >> (18 - 6 * j)) & 63] : '=';
    }
    return out;
}

std::string from_base64(std::string_view text) {
    static const auto values = [] {
        std::array<int, 256> v;
        v.fill(-1);
        for (std::size_t i = 0; i < kDigits.size(); ++i) v[static_cast<unsigned char>(kDigits[i])] = static_cast<int>(i);
        return v;
    }();
    if (text.size() % 4) throw damaged();
    while (!text.empty() && text.back() == '=') text.remove_suffix(1);
    std::string out;
    out.reserve(text.size() * 3 / 4);
    std::uint32_t n = 0;
    int bits = 0;
    for (const char c : text) {
        const int v = values[static_cast<unsigned char>(c)];
        if (v < 0) throw damaged();
        n = n << 6 | static_cast<std::uint32_t>(v);
        if ((bits += 6) >= 8) out += static_cast<char>(n >> (bits -= 8));
    }
    return out;
}

} // namespace vail::project
