// Hidden-information scan and removal, without Windows:
//   g++ -std=c++20 -O2 -Iapp tests/metatest.cpp app/metastrip.cpp -o metatest
//   metatest in out      prints the kinds before and after
#include "metastrip.h"
#include <cstdio>
#include <fstream>
#include <iterator>

int main(int argc, char** argv) {
    if (argc < 3) return 2;
    std::ifstream f(argv[1], std::ios::binary);
    const std::vector<uint8_t> in{std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>()};
    std::vector<uint8_t> out;
    const bool ok = dv::metaStrip(in, out);
    std::printf("%u %d %u %zu %zu\n", dv::metaScan(in), ok, dv::metaScan(out), in.size(), out.size());
    std::ofstream(argv[2], std::ios::binary).write((const char*)out.data(), (std::streamsize)out.size());
    return ok ? 0 : 1;
}
