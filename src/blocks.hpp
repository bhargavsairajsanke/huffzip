#pragma once
// Internal to the library: file-format pieces shared by codec.cpp and archive.cpp.
#include <cstddef>
#include <cstdint>
#include <istream>
#include <ostream>

#include "huffzip/lz77.hpp"

namespace hz {
namespace detail {

constexpr char kMagic[4] = {'H', 'Z', 'I', 'P'};
constexpr uint8_t kVersion = 2;         // single file (1 = old Huffman only)
constexpr uint8_t kArchiveVersion = 3;  // folder
constexpr size_t kBlock = 1 << 20;      // 1 MiB blocks keep memory use constant

void writeU32(std::ostream& o, uint32_t v);
void writeU64(std::ostream& o, uint64_t v);
uint32_t readU32(std::istream& in);
uint64_t readU64(std::istream& in);
void readExact(std::istream& in, void* dst, size_t n);
void writeBytes(std::ostream& o, const void* p, size_t n);

void writeBlock(std::ostream& out, const Bytes& raw);
Bytes readBlock(std::istream& in);
size_t skipBlock(std::istream& in);

}  // namespace detail
}  // namespace hz
