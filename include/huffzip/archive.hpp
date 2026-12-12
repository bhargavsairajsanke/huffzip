#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "huffzip/codec.hpp"

// Folder archives (format version 3). All paths are UTF-8 on Linux and macOS.
namespace hz {

struct ArchiveStats : Stats {
    uint64_t files = 0;
    uint64_t dirs = 0;
    std::vector<std::string> skipped;  // symlinks and special files left out
};

struct Entry {
    std::string path;  // relative to the folder, '/' separated
    bool isDir = false;
    uint64_t size = 0;
};

// True if the file starts with a folder-archive header.
bool isArchive(const std::string& path);

ArchiveStats compressFolder(const std::string& dirPath, const std::string& outPath);

// outDir must not exist yet. Nothing is left behind if extraction fails.
ArchiveStats extractArchive(const std::string& inPath, const std::string& outDir);

std::vector<Entry> listArchive(const std::string& inPath);

}  // namespace hz
