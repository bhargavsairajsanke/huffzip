#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <random>
#include <string>
#include <vector>

#include "huffzip/codec.hpp"
#include "huffzip/huffman.hpp"
#include "huffzip/lz77.hpp"

namespace fs = std::filesystem;
using Bytes = std::vector<uint8_t>;

#define CHECK(cond)                                                                   \
    do {                                                                              \
        if (!(cond)) {                                                                \
            std::fprintf(stderr, "CHECK failed: %s (%s:%d)\n", #cond, __FILE__, __LINE__); \
            std::exit(1);                                                             \
        }                                                                             \
    } while (0)

static void writeAll(const fs::path& p, const Bytes& d) {
    std::ofstream o(p, std::ios::binary);
    o.write(reinterpret_cast<const char*>(d.data()), static_cast<std::streamsize>(d.size()));
}

static Bytes readAll(const fs::path& p) {
    std::ifstream i(p, std::ios::binary);
    return Bytes((std::istreambuf_iterator<char>(i)), std::istreambuf_iterator<char>());
}

static void roundTrip(const std::string& name, const Bytes& data) {
    const fs::path dir = fs::temp_directory_path();
    const fs::path a = dir / ("hz_" + name + ".bin");
    const fs::path z = dir / ("hz_" + name + ".hz");
    const fs::path b = dir / ("hz_" + name + ".out");
    writeAll(a, data);
    hz::Stats c = hz::compressFile(a.string(), z.string());
    hz::decompressFile(z.string(), b.string());
    CHECK(readAll(b) == data);
    std::printf("  ok  %-14s %9zu -> %9llu bytes\n", name.c_str(), data.size(),
                static_cast<unsigned long long>(c.outBytes));
    fs::remove(a); fs::remove(z); fs::remove(b);
}

static void checkPrefixFree(const hz::FreqTable& f) {
    auto lens = hz::buildCodeLengths(f);
    auto enc = hz::makeEncodeTable(lens);
    long double kraft = 0;
    int used = 0;
    for (int s = 0; s < 256; ++s) {
        if (!lens[s]) continue;
        ++used;
        kraft += std::ldexp(1.0L, -lens[s]);
        for (int t = 0; t < 256; ++t) {
            if (s == t || !lens[t] || lens[s] > lens[t]) continue;
            // the code of s must not be a prefix of the code of t
            CHECK((enc.code[t] >> (lens[t] - lens[s])) != enc.code[s]);
        }
    }
    if (used >= 2) CHECK(kraft == 1.0L);   // a complete prefix code
}

int main() {
    std::mt19937 rng(12345);

    roundTrip("empty", {});
    roundTrip("one_byte", {'a'});
    roundTrip("two_bytes", {'a', 'b'});
    roundTrip("same_byte", Bytes(100000, 'x'));

    Bytes text;
    const std::string s = "the quick brown fox jumps over the lazy dog. ";
    for (int i = 0; i < 20000; ++i) text.insert(text.end(), s.begin(), s.end());
    roundTrip("text", text);

    Bytes rnd(1 << 20);
    for (auto& b : rnd) b = static_cast<uint8_t>(rng());
    roundTrip("random_1MiB", rnd);

    Bytes all;
    for (int r = 0; r < 50; ++r)
        for (int v = 0; v < 256; ++v) all.push_back(static_cast<uint8_t>(v));
    roundTrip("all_256", all);

    // Fibonacci-like frequencies force a very deep (skewed) tree.
    Bytes fib;
    uint64_t a = 1, b = 1;
    for (int sym = 0; sym < 28; ++sym) {
        fib.insert(fib.end(), a, static_cast<uint8_t>(sym));
        uint64_t c = a + b; a = b; b = c;
    }
    roundTrip("fibonacci", fib);

    // Larger than one block, with repeats: checks the block loop.
    Bytes big;
    while (big.size() < (3u << 20) + 123) big.insert(big.end(), text.begin(), text.begin() + 5000);
    roundTrip("multi_block", big);

    // LZ77 alone, including overlapping matches.
    for (const Bytes& d : {Bytes{}, Bytes(1000, 'a'), text, rnd, fib})
        CHECK(hz::lz77Decompress(hz::lz77Compress(d), d.size()) == d);

    // Structural properties of the code itself.
    hz::FreqTable f{};
    for (int i = 0; i < 256; ++i) f[i] = rng() % 1000 + 1;
    checkPrefixFree(f);
    hz::FreqTable g{};
    g[3] = 5; g[9] = 7; g[200] = 1;
    checkPrefixFree(g);

    std::puts("all tests passed");
    return 0;
}
