#pragma once
#include <cstdint>
#include <string>

namespace hz {

struct Stats {
    uint64_t inBytes = 0;
    uint64_t outBytes = 0;
    double seconds = 0.0;
};

Stats compressFile(const std::string& inPath, const std::string& outPath);
Stats decompressFile(const std::string& inPath, const std::string& outPath);

}  // namespace hz
