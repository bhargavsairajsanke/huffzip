#pragma once
#include <cstddef>
#include <cstdint>
#include <vector>

// LZ77 (LZSS variant). Output is a byte stream made of groups:
//   1 flag byte, then up to 8 tokens. Flag bit i (lowest first) describes token i:
//     0 = literal: 1 byte
//     1 = match:   2 bytes (distance - 1, little-endian), 1 byte (length - 4)
namespace hz {

using Bytes = std::vector<uint8_t>;

constexpr size_t kWindow   = 1 << 16;          // how far back a match may point
constexpr size_t kMinMatch = 4;                // shorter matches do not pay off
constexpr size_t kMaxMatch = kMinMatch + 255;  // length must fit in one byte

Bytes lz77Compress(const Bytes& in);

// Rebuilds exactly rawSize bytes. Throws on a corrupt token stream.
Bytes lz77Decompress(const Bytes& tokens, size_t rawSize);

}  // namespace hz
