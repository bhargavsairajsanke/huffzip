// Folder archive, version 3:
//   "HZIP" | 3 | entries | end byte (0)
//   directory entry: 1 | path length (4) | path
//   file entry:      2 | path length (4) | path | size (8) | blocks | CRC-32 (4)
#include "huffzip/archive.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <utility>

#include "blocks.hpp"

namespace fs = std::filesystem;

namespace hz {
namespace {

using namespace detail;

constexpr uint8_t kEnd = 0;
constexpr uint8_t kDir = 1;
constexpr uint8_t kFile = 2;
constexpr uint32_t kMaxPath = 1 << 16;

uint32_t crc32(uint32_t crc, const Bytes& data) {
    static const auto table = [] {
        std::array<uint32_t, 256> t{};
        for (uint32_t i = 0; i < 256; ++i) {
            uint32_t c = i;
            for (int k = 0; k < 8; ++k) c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
            t[i] = c;
        }
        return t;
    }();
    crc = ~crc;
    for (uint8_t b : data) crc = table[(crc ^ b) & 0xFF] ^ (crc >> 8);
    return ~crc;
}

// Archive paths come from an untrusted file: they must stay inside the target folder.
void checkPath(const std::string& p) {
    const auto bad = [&] { throw std::runtime_error("unsafe path in archive: " + p); };
    if (p.empty() || p.find('\0') != std::string::npos) bad();
#ifdef _WIN32
    if (p.find_first_of("\\:") != std::string::npos) bad();
#endif
    // Every component must be a real name. This also rejects "/abs" and "a//b".
    for (size_t start = 0;;) {
        const size_t slash = p.find('/', start);
        const std::string part = p.substr(start, slash - start);
        if (part.empty() || part == "." || part == "..") bad();
        if (slash == std::string::npos) break;
        start = slash + 1;
    }
}

// Removes a temporary file or folder unless the operation succeeded.
struct Cleanup {
    fs::path path;
    bool keep = false;
    ~Cleanup() {
        std::error_code ec;
        if (!keep) fs::remove_all(path, ec);
    }
};

// A name next to `target` that nothing is using yet.
fs::path freeName(const fs::path& target) {
    for (int i = 0;; ++i) {
        fs::path p = target;
        p += ".partial" + std::to_string(i);
        if (!fs::exists(fs::symlink_status(p))) return p;
    }
}

void openArchive(std::ifstream& in, const std::string& path) {
    in.open(fs::u8path(path), std::ios::binary);
    if (!in) throw std::runtime_error("cannot open input: " + path);
    char head[5];
    in.read(head, 5);
    if (!in || std::memcmp(head, kMagic, 4) != 0 || head[4] != kArchiveVersion)
        throw std::runtime_error("not a folder archive: " + path);
}

// Reads the next entry's type, path and (for files) size. False at the end marker.
bool readEntry(std::istream& in, Entry& e) {
    const int type = in.get();
    if (type == kEnd) {
        if (in.get() != EOF) throw std::runtime_error("corrupt archive (data after end)");
        return false;
    }
    if (type != kDir && type != kFile) throw std::runtime_error("corrupt or truncated archive");
    const uint32_t len = readU32(in);
    if (len > kMaxPath) throw std::runtime_error("corrupt path length");
    e.path.assign(len, '\0');
    readExact(in, &e.path[0], len);
    checkPath(e.path);
    e.isDir = type == kDir;
    e.size = e.isDir ? 0 : readU64(in);
    return true;
}

void compressEntry(std::ostream& out, const fs::path& src, ArchiveStats& st) {
    std::ifstream in(src, std::ios::binary);
    if (!in) throw std::runtime_error("cannot open input: " + src.u8string());

    // The size is patched afterwards, so it matches what was actually read.
    const auto sizePos = out.tellp();
    writeU64(out, 0);
    uint64_t total = 0;
    uint32_t crc = 0;
    Bytes raw;
    while (in) {
        raw.resize(kBlock);
        in.read(reinterpret_cast<char*>(raw.data()), static_cast<std::streamsize>(raw.size()));
        raw.resize(static_cast<size_t>(in.gcount()));
        if (raw.empty()) break;
        writeBlock(out, raw);
        crc = crc32(crc, raw);
        total += raw.size();
    }
    if (in.bad()) throw std::runtime_error("read failed: " + src.u8string());
    writeU32(out, crc);
    const auto endPos = out.tellp();
    out.seekp(sizePos);
    writeU64(out, total);
    out.seekp(endPos);
    st.inBytes += total;
}

double secondsSince(std::chrono::steady_clock::time_point t0) {
    return std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
}

}  // namespace

bool isArchive(const std::string& path) {
    std::ifstream in(fs::u8path(path), std::ios::binary);
    char head[5];
    in.read(head, 5);
    return in && std::memcmp(head, kMagic, 4) == 0 && head[4] == kArchiveVersion;
}

ArchiveStats compressFolder(const std::string& dirPath, const std::string& outPath) {
    const auto t0 = std::chrono::steady_clock::now();
    const fs::path root = fs::u8path(dirPath);
    const fs::path outFile = fs::u8path(outPath);
    if (!fs::is_directory(root)) throw std::runtime_error("not a folder: " + dirPath);
    if (fs::is_directory(outFile)) throw std::runtime_error("output is a folder: " + outPath);

    ArchiveStats st;
    // List everything before creating any output, so the archive cannot include itself.
    std::vector<std::pair<std::string, fs::directory_entry>> items;
    for (const auto& item : fs::recursive_directory_iterator(root)) {
        const std::string rel = item.path().lexically_relative(root).generic_u8string();
        std::error_code ec;
        if (fs::equivalent(item.path(), outFile, ec)) continue;  // an older copy of the output
        if (item.is_symlink() || (!item.is_directory() && !item.is_regular_file()))
            st.skipped.push_back(rel);
        else
            items.emplace_back(rel, item);
    }
    std::sort(items.begin(), items.end(),
              [](const auto& a, const auto& b) { return a.first < b.first; });

    // Write to a temporary file: a failure never damages an existing archive.
    Cleanup tmp{freeName(outFile)};
    std::ofstream out(tmp.path, std::ios::binary | std::ios::trunc);
    if (!out) throw std::runtime_error("cannot create output: " + outPath);
    writeBytes(out, kMagic, 4);
    out.put(static_cast<char>(kArchiveVersion));

    for (const auto& [rel, item] : items) {
        checkPath(rel);  // never write an archive that we would refuse to extract
        if (rel.size() > kMaxPath) throw std::runtime_error("path too long: " + rel);
        const bool isDir = item.is_directory();
        out.put(static_cast<char>(isDir ? kDir : kFile));
        writeU32(out, static_cast<uint32_t>(rel.size()));
        writeBytes(out, rel.data(), rel.size());
        if (isDir) {
            ++st.dirs;
        } else {
            compressEntry(out, item.path(), st);
            ++st.files;
        }
    }
    out.put(static_cast<char>(kEnd));
    out.close();
    if (!out) throw std::runtime_error("write failed (disk full?)");

    fs::rename(tmp.path, outFile);
    tmp.keep = true;
    st.outBytes = fs::file_size(outFile);
    st.seconds = secondsSince(t0);
    return st;
}

ArchiveStats extractArchive(const std::string& inPath, const std::string& outDir) {
    const auto t0 = std::chrono::steady_clock::now();
    std::ifstream in;
    openArchive(in, inPath);

    fs::path dest = fs::u8path(outDir);
    if (!dest.has_filename()) dest = dest.parent_path();  // drop a trailing slash
    if (fs::exists(fs::symlink_status(dest)))
        throw std::runtime_error("output already exists: " + outDir);

    // Extract into a temporary folder and rename it when everything has checked out.
    Cleanup tmp{freeName(dest)};
    fs::create_directories(tmp.path);

    ArchiveStats st;
    Entry e;
    while (readEntry(in, e)) {
        const fs::path target = tmp.path / fs::u8path(e.path);
        if (e.isDir) {
            fs::create_directories(target);
            ++st.dirs;
            continue;
        }
        fs::create_directories(target.parent_path());
        if (fs::exists(target)) throw std::runtime_error("duplicate entry: " + e.path);
        std::ofstream out(target, std::ios::binary);
        if (!out) throw std::runtime_error("cannot create file: " + e.path);
        uint32_t crc = 0;
        for (uint64_t done = 0; done < e.size;) {
            const Bytes raw = readBlock(in);
            if (raw.size() > e.size - done) throw std::runtime_error("corrupt block size");
            writeBytes(out, raw.data(), raw.size());
            crc = crc32(crc, raw);
            done += raw.size();
        }
        if (readU32(in) != crc) throw std::runtime_error("checksum mismatch: " + e.path);
        out.close();
        if (!out) throw std::runtime_error("write failed (disk full?)");
        st.outBytes += e.size;
        ++st.files;
    }

    fs::rename(tmp.path, dest);
    tmp.keep = true;
    st.inBytes = fs::file_size(fs::u8path(inPath));
    st.seconds = secondsSince(t0);
    return st;
}

std::vector<Entry> listArchive(const std::string& inPath) {
    std::ifstream in;
    openArchive(in, inPath);
    std::vector<Entry> entries;
    Entry e;
    while (readEntry(in, e)) {
        if (!e.isDir) {
            for (uint64_t done = 0; done < e.size;) {
                const size_t n = skipBlock(in);
                if (n > e.size - done) throw std::runtime_error("corrupt block size");
                done += n;
            }
            readU32(in);  // CRC, verified only on extraction
        }
        entries.push_back(e);
    }
    return entries;
}

}  // namespace hz
