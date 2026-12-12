#include "huffzip/lz77.hpp"

#include <algorithm>
#include <stdexcept>

namespace hz {
namespace {

constexpr int kHashBits = 15;
constexpr int kMaxChain = 128;  // search effort: higher = smaller output, slower

// Hash of the 4 bytes starting at p.
uint32_t hash4(const uint8_t* p) {
    const uint32_t v = p[0] | (p[1] << 8) | (p[2] << 16) | (static_cast<uint32_t>(p[3]) << 24);
    return (v * 2654435761u) >> (32 - kHashBits);
}

}  // namespace

Bytes lz77Compress(const Bytes& in) {
    Bytes out;
    const size_t n = in.size();
    // head[h] = latest position with hash h; prev[i] = earlier position with the same hash.
    std::vector<int64_t> head(size_t{1} << kHashBits, -1), prev(n, -1);

    auto remember = [&](size_t i) {
        if (i + kMinMatch > n) return;
        const uint32_t h = hash4(&in[i]);
        prev[i] = head[h];
        head[h] = static_cast<int64_t>(i);
    };

    size_t flagPos = 0;
    int bit = 8;  // 8 = current group is full, start a new one
    for (size_t i = 0; i < n;) {
        size_t bestLen = 0, bestDist = 0;
        if (i + kMinMatch <= n) {
            const size_t limit = std::min(kMaxMatch, n - i);
            int64_t c = head[hash4(&in[i])];
            for (int tries = 0; c >= 0 && tries < kMaxChain; ++tries, c = prev[c]) {
                const size_t dist = i - static_cast<size_t>(c);
                if (dist > kWindow) break;
                size_t len = 0;
                while (len < limit && in[c + len] == in[i + len]) ++len;
                if (len > bestLen) {
                    bestLen = len;
                    bestDist = dist;
                    if (len == limit) break;
                }
            }
        }

        if (bit == 8) {
            flagPos = out.size();
            out.push_back(0);
            bit = 0;
        }

        size_t step = 1;
        if (bestLen >= kMinMatch) {
            out[flagPos] |= static_cast<uint8_t>(1u << bit);
            const size_t d = bestDist - 1;
            out.push_back(static_cast<uint8_t>(d & 0xFF));
            out.push_back(static_cast<uint8_t>(d >> 8));
            out.push_back(static_cast<uint8_t>(bestLen - kMinMatch));
            step = bestLen;
        } else {
            out.push_back(in[i]);
        }
        ++bit;
        for (size_t k = 0; k < step; ++k) remember(i + k);
        i += step;
    }
    return out;
}

Bytes lz77Decompress(const Bytes& t, size_t rawSize) {
    Bytes out;
    out.reserve(rawSize);
    size_t p = 0;
    auto next = [&]() -> uint8_t {
        if (p >= t.size()) throw std::runtime_error("corrupt LZ77 data (truncated)");
        return t[p++];
    };

    while (out.size() < rawSize) {
        const uint8_t flags = next();
        for (int bit = 0; bit < 8 && out.size() < rawSize; ++bit) {
            if (!(flags & (1u << bit))) {
                out.push_back(next());
                continue;
            }
            size_t dist = next();
            dist |= static_cast<size_t>(next()) << 8;
            ++dist;
            const size_t len = next() + kMinMatch;
            if (dist > out.size() || len > rawSize - out.size())
                throw std::runtime_error("corrupt LZ77 data (bad match)");
            // Byte by byte on purpose: a match may overlap the bytes it is producing.
            for (size_t k = 0; k < len; ++k) out.push_back(out[out.size() - dist]);
        }
    }
    if (p != t.size()) throw std::runtime_error("corrupt LZ77 data (extra bytes)");
    return out;
}

}  // namespace hz
