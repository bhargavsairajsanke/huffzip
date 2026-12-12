#pragma once
#include <array>
#include <cstdint>
#include <vector>

namespace hz {

constexpr int kAlphabet = 256;     // one symbol per possible byte value
constexpr int kMaxCodeLen = 63;    // codes are stored in a uint64_t

using FreqTable   = std::array<uint64_t, kAlphabet>;
using LengthTable = std::array<uint8_t, kAlphabet>;

struct EncodeTable {
    std::array<uint64_t, kAlphabet> code{};   // canonical code bits
    LengthTable len{};                        // code length in bits (0 = unused)
};

struct DecodeTable {
    int maxLen = 0;
    std::array<uint64_t, kMaxCodeLen + 2> count{};       // codes of each length
    std::array<uint64_t, kMaxCodeLen + 2> firstCode{};   // first code of each length
    std::array<uint32_t, kMaxCodeLen + 2> firstIndex{};  // index into `symbols`
    std::vector<uint8_t> symbols;                        // sorted by (length, value)
};

// Step 1: frequencies -> optimal code length per symbol (0 for unused symbols).
LengthTable buildCodeLengths(const FreqTable& freq);

// Step 2: lengths -> canonical codes (encoder side).
EncodeTable makeEncodeTable(const LengthTable& lens);

// Step 2': lengths -> decoding tables (decoder side). Throws on invalid lengths.
DecodeTable makeDecodeTable(const LengthTable& lens);

}  // namespace hz
