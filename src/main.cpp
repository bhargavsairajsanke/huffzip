#include <cstdio>
#include <exception>
#include <filesystem>
#include <iostream>
#include <string>

#include "huffzip/archive.hpp"
#include "huffzip/codec.hpp"

namespace fs = std::filesystem;

namespace {

void usage() {
    std::cerr << "usage:\n"
                 "  huffzip compress   <file or folder> [output]\n"
                 "  huffzip decompress <input.hz> [output]\n"
                 "  huffzip list       <folder.hz>\n";
}

bool endsWith(const std::string& s, const std::string& suf) {
    return s.size() >= suf.size() && s.compare(s.size() - suf.size(), suf.size(), suf) == 0;
}

// "photos/" -> "/full/path/photos", so that ".hz" is added next to the folder.
std::string folderName(const std::string& in) {
    fs::path p = fs::absolute(fs::u8path(in)).lexically_normal();
    if (!p.has_filename()) p = p.parent_path();
    return p.u8string();
}

unsigned long long ull(uint64_t v) { return static_cast<unsigned long long>(v); }

double percent(const hz::Stats& s) {
    return s.inBytes ? 100.0 * static_cast<double>(s.outBytes) / static_cast<double>(s.inBytes) : 0.0;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 3) { usage(); return 2; }
    const std::string cmd = argv[1];
    const std::string in = argv[2];

    try {
        if (cmd == "compress" && fs::is_directory(fs::u8path(in))) {
            const std::string out = argc >= 4 ? argv[3] : folderName(in) + ".hz";
            const hz::ArchiveStats s = hz::compressFolder(in, out);
            for (const std::string& p : s.skipped)
                std::cerr << "warning: skipped (link or special file): " << p << '\n';
            std::printf("%s -> %s\n  %llu files, %llu folders\n"
                        "  %llu -> %llu bytes (%.1f%% of original) in %.3f s\n",
                        in.c_str(), out.c_str(), ull(s.files), ull(s.dirs),
                        ull(s.inBytes), ull(s.outBytes), percent(s), s.seconds);
        } else if (cmd == "compress") {
            const std::string out = argc >= 4 ? argv[3] : in + ".hz";
            const hz::Stats s = hz::compressFile(in, out);
            std::printf("%s -> %s\n  %llu -> %llu bytes (%.1f%% of original) in %.3f s\n",
                        in.c_str(), out.c_str(), ull(s.inBytes), ull(s.outBytes), percent(s),
                        s.seconds);
        } else if (cmd == "decompress") {
            const std::string out = argc >= 4 ? argv[3]
                                    : endsWith(in, ".hz") ? in.substr(0, in.size() - 3)
                                                          : in + ".out";
            if (hz::isArchive(in)) {
                const hz::ArchiveStats s = hz::extractArchive(in, out);
                std::printf("%s -> %s\n  restored %llu files, %llu bytes in %.3f s\n",
                            in.c_str(), out.c_str(), ull(s.files), ull(s.outBytes), s.seconds);
            } else {
                const hz::Stats s = hz::decompressFile(in, out);
                std::printf("%s -> %s\n  restored %llu bytes in %.3f s\n", in.c_str(), out.c_str(),
                            ull(s.outBytes), s.seconds);
            }
        } else if (cmd == "list") {
            for (const hz::Entry& e : hz::listArchive(in))
                std::printf("%12llu  %s%s\n", ull(e.size), e.path.c_str(), e.isDir ? "/" : "");
        } else {
            usage();
            return 2;
        }
    } catch (const std::exception& e) {
        std::cerr << "error: " << e.what() << '\n';
        return 1;
    }
    return 0;
}
