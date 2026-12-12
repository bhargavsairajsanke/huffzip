#include <cstdio>
#include <exception>
#include <iostream>
#include <string>

#include "huffzip/codec.hpp"

namespace {

void usage() {
    std::cerr << "usage:\n"
                 "  huffzip compress   <input> [output]\n"
                 "  huffzip decompress <input.hz> [output]\n";
}

bool endsWith(const std::string& s, const std::string& suf) {
    return s.size() >= suf.size() && s.compare(s.size() - suf.size(), suf.size(), suf) == 0;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc < 3) { usage(); return 2; }
    const std::string cmd = argv[1];
    const std::string in = argv[2];

    try {
        if (cmd == "compress") {
            const std::string out = argc >= 4 ? argv[3] : in + ".hz";
            hz::Stats s = hz::compressFile(in, out);
            const double ratio = s.inBytes ? 100.0 * static_cast<double>(s.outBytes) /
                                                 static_cast<double>(s.inBytes) : 0.0;
            std::printf("%s -> %s\n  %llu -> %llu bytes (%.1f%% of original) in %.3f s\n",
                        in.c_str(), out.c_str(),
                        static_cast<unsigned long long>(s.inBytes),
                        static_cast<unsigned long long>(s.outBytes), ratio, s.seconds);
        } else if (cmd == "decompress") {
            std::string out = argc >= 4 ? argv[3]
                              : endsWith(in, ".hz") ? in.substr(0, in.size() - 3) : in + ".out";
            hz::Stats s = hz::decompressFile(in, out);
            std::printf("%s -> %s\n  restored %llu bytes in %.3f s\n", in.c_str(), out.c_str(),
                        static_cast<unsigned long long>(s.outBytes), s.seconds);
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
