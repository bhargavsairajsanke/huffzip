#include "huffzip/codec.hpp"

#include <chrono>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <vector>

#include "blocks.hpp"
#include "huffzip/archive.hpp"
#include "huffzip/bit_io.hpp"
#include "huffzip/huffman.hpp"
#include "huffzip/lz77.hpp"

namespace fs = std::filesystem;

namespace hz {
namespace {

constexpr uint8_t kStored = 0;        // block kept as it is
constexpr uint8_t kPacked = 1;        // block is LZ77 + Huffman

double secondsSince(std::chrono::steady_clock::time_point t0) {
    return std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
}

}  // namespace

namespace detail {

void writeU64(std::ostream& o, uint64_t v) {           // little-endian, portable
    for (int i = 0; i < 8; ++i) o.put(static_cast<char>((v >> (8 * i)) & 0xFF));
}

uint64_t readU64(std::istream& in) {
    uint64_t v = 0;
    for (int i = 0; i < 8; ++i) {
        int c = in.get();
        if (c == EOF) throw std::runtime_error("truncated header");
        v |= static_cast<uint64_t>(c) << (8 * i);
    }
    return v;
}

void writeU32(std::ostream& o, uint32_t v) {
    for (int i = 0; i < 4; ++i) o.put(static_cast<char>((v >> (8 * i)) & 0xFF));
}

uint32_t readU32(std::istream& in) {
    uint32_t v = 0;
    for (int i = 0; i < 4; ++i) {
        const int c = in.get();
        if (c == EOF) throw std::runtime_error("truncated block header");
        v |= static_cast<uint32_t>(c) << (8 * i);
    }
    return v;
}

void readExact(std::istream& in, void* dst, size_t n) {
    in.read(static_cast<char*>(dst), static_cast<std::streamsize>(n));
    if (static_cast<size_t>(in.gcount()) != n) throw std::runtime_error("truncated file");
}

void writeBytes(std::ostream& o, const void* p, size_t n) {
    o.write(static_cast<const char*>(p), static_cast<std::streamsize>(n));
}

}  // namespace detail

namespace {

// Decode `count` symbols with canonical Huffman codes.
Bytes huffmanDecode(std::istream& in, const DecodeTable& dec, uint64_t count) {
    BitReader br(in);
    Bytes out;
    for (uint64_t i = 0; i < count; ++i) {
        uint64_t code = 0;
        int len = 0;
        for (;;) {
            code = (code << 1) | static_cast<uint64_t>(br.readBit());
            if (++len > dec.maxLen) throw std::runtime_error("corrupt data (no matching code)");
            // Unsigned wrap-around makes "code < firstCode" fail this test too.
            if (code - dec.firstCode[len] < dec.count[len]) {
                out.push_back(dec.symbols[dec.firstIndex[len] + (code - dec.firstCode[len])]);
                break;
            }
        }
    }
    return out;
}

}  // namespace

namespace detail {

// One block: LZ77 first, then Huffman on the LZ77 token bytes.
void writeBlock(std::ostream& out, const Bytes& raw) {
    const Bytes tokens = lz77Compress(raw);

    FreqTable freq{};
    for (uint8_t b : tokens) ++freq[b];
    const LengthTable lens = buildCodeLengths(freq);
    const EncodeTable enc = makeEncodeTable(lens);

    std::ostringstream bits;
    BitWriter bw(bits);
    for (uint8_t b : tokens) bw.write(enc.code[b], enc.len[b]);
    bw.finish();
    const std::string payload = bits.str();

    // If compression does not help (random or already-zipped data), store the block.
    const bool packed = payload.size() + lens.size() + 8 < raw.size();
    out.put(static_cast<char>(packed ? kPacked : kStored));
    writeU32(out, static_cast<uint32_t>(raw.size()));
    if (!packed) {
        writeBytes(out, raw.data(), raw.size());
        return;
    }
    writeU32(out, static_cast<uint32_t>(tokens.size()));
    writeU32(out, static_cast<uint32_t>(payload.size()));
    writeBytes(out, lens.data(), lens.size());
    writeBytes(out, payload.data(), payload.size());
}

// Reverse order: undo Huffman first, then undo LZ77.
Bytes readBlock(std::istream& in) {
    const int type = in.get();
    if (type != kStored && type != kPacked) throw std::runtime_error("corrupt or truncated block");
    const size_t rawSize = readU32(in);
    if (rawSize == 0 || rawSize > kBlock) throw std::runtime_error("corrupt block size");
    if (type == kStored) {
        Bytes raw(rawSize);
        readExact(in, raw.data(), raw.size());
        return raw;
    }
    const size_t tokenSize = readU32(in);
    const size_t payloadSize = readU32(in);
    if (tokenSize > rawSize + rawSize / 8 + 1 || payloadSize >= rawSize)
        throw std::runtime_error("corrupt block size");
    LengthTable lens{};
    readExact(in, lens.data(), lens.size());
    std::string payload(payloadSize, '\0');
    readExact(in, &payload[0], payload.size());

    std::istringstream bits(payload);
    const Bytes tokens = huffmanDecode(bits, makeDecodeTable(lens), tokenSize);
    return lz77Decompress(tokens, rawSize);
}

// Move past one block without decoding it; returns its raw size.
size_t skipBlock(std::istream& in) {
    const int type = in.get();
    if (type != kStored && type != kPacked) throw std::runtime_error("corrupt or truncated block");
    const size_t rawSize = readU32(in);
    if (rawSize == 0 || rawSize > kBlock) throw std::runtime_error("corrupt block size");
    size_t skip = rawSize;
    if (type == kPacked) {
        readU32(in);  // token size
        const size_t payloadSize = readU32(in);
        if (payloadSize >= rawSize) throw std::runtime_error("corrupt block size");
        skip = payloadSize + kAlphabet;  // code lengths + Huffman bits
    }
    in.ignore(static_cast<std::streamsize>(skip));
    if (static_cast<size_t>(in.gcount()) != skip) throw std::runtime_error("truncated file");
    return rawSize;
}

}  // namespace detail

using namespace detail;

Stats compressFile(const std::string& inPath, const std::string& outPath) {
    const auto t0 = std::chrono::steady_clock::now();

    std::ifstream in(inPath, std::ios::binary);
    if (!in) throw std::runtime_error("cannot open input: " + inPath);
    std::error_code ec;
    if (fs::equivalent(inPath, outPath, ec))
        throw std::runtime_error("input and output must be different files");
    std::ofstream out(outPath, std::ios::binary | std::ios::trunc);
    if (!out) throw std::runtime_error("cannot create output: " + outPath);

    // Header: magic | version | original size (filled in at the end) | blocks
    out.write(kMagic, 4);
    out.put(static_cast<char>(kVersion));
    writeU64(out, 0);

    uint64_t total = 0;
    Bytes raw;
    while (in) {
        raw.resize(kBlock);
        in.read(reinterpret_cast<char*>(raw.data()), static_cast<std::streamsize>(raw.size()));
        raw.resize(static_cast<size_t>(in.gcount()));
        if (raw.empty()) break;
        writeBlock(out, raw);
        total += raw.size();
    }
    if (in.bad()) throw std::runtime_error("read failed: " + inPath);
    out.seekp(5);
    writeU64(out, total);
    out.close();
    if (!out) throw std::runtime_error("write failed (disk full?)");

    Stats st;
    st.inBytes = total;
    st.outBytes = fs::file_size(outPath);
    st.seconds = secondsSince(t0);
    return st;
}

Stats decompressFile(const std::string& inPath, const std::string& outPath) {
    const auto t0 = std::chrono::steady_clock::now();

    std::ifstream in(inPath, std::ios::binary);
    if (!in) throw std::runtime_error("cannot open input: " + inPath);

    char magic[4];
    in.read(magic, 4);
    if (!in || std::memcmp(magic, kMagic, 4) != 0)
        throw std::runtime_error("not a HZIP file (bad magic number)");
    const int version = in.get();
    if (version == kArchiveVersion)
        throw std::runtime_error("this is a folder archive; use extractArchive");
    if (version != 1 && version != kVersion)
        throw std::runtime_error("unsupported format version");

    const uint64_t total = readU64(in);
    std::error_code ec;
    if (fs::equivalent(inPath, outPath, ec))
        throw std::runtime_error("input and output must be different files");
    std::ofstream out(outPath, std::ios::binary | std::ios::trunc);
    if (!out) throw std::runtime_error("cannot create output: " + outPath);

    if (version == 1) {  // old Huffman-only files still open
        LengthTable lens{};
        readExact(in, lens.data(), lens.size());
        const DecodeTable dec = makeDecodeTable(lens);
        BitReader br(in);
        for (uint64_t i = 0; i < total; ++i) {
            uint64_t code = 0;
            int len = 0;
            for (;;) {
                code = (code << 1) | static_cast<uint64_t>(br.readBit());
                if (++len > dec.maxLen) throw std::runtime_error("corrupt data (no matching code)");
                if (code - dec.firstCode[len] < dec.count[len]) {
                    out.put(static_cast<char>(
                        dec.symbols[dec.firstIndex[len] + (code - dec.firstCode[len])]));
                    break;
                }
            }
        }
    } else {
        for (uint64_t done = 0; done < total;) {
            const Bytes raw = readBlock(in);
            if (raw.size() > total - done) throw std::runtime_error("corrupt block size");
            writeBytes(out, raw.data(), raw.size());
            done += raw.size();
        }
    }
    out.close();
    if (!out) throw std::runtime_error("write failed (disk full?)");

    Stats st;
    st.inBytes = fs::file_size(inPath);
    st.outBytes = total;
    st.seconds = secondsSince(t0);
    return st;
}

}  // namespace hz
