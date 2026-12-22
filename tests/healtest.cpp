// Mark removal on its own, without Windows:
//   g++ -std=c++20 -O2 -Iapp tests/healtest.cpp app/heal.cpp -o healtest
//   healtest in.rgba W H out.rgba      (raw premultiplied BGRA)
// Prints the star found (if any) and writes the filled picture.
#include "heal.h"
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>

int main(int argc, char** argv) {
    if (argc < 5) { std::puts("healtest in.rgba W H out.rgba"); return 2; }
    const int W = std::atoi(argv[2]), H = std::atoi(argv[3]);
    std::ifstream f(argv[1], std::ios::binary);
    auto px = std::make_shared<std::vector<uint8_t>>(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
    if (px->size() != (size_t)W * H * 4) { std::puts("size mismatch"); return 2; }
    using clk = std::chrono::steady_clock;
    auto ms = [](clk::time_point a) { return (int)std::chrono::duration_cast<std::chrono::milliseconds>(clk::now() - a).count(); };
    auto t0 = clk::now();
    const dv::StarMark s = dv::findStar(px->data(), W, H);
    std::printf("found %d centre %.1f %.1f tip %.1f score %.3f find_ms %d", s.found, s.cx, s.cy, s.r, s.score, ms(t0));
    if (s.found) {
        dv::HealEdit e;
        e.init(W, H, px);
        e.addStar(s);
        t0 = clk::now();
        auto jobs = e.jobs();
        for (auto& j : jobs) dv::healFill(j);
        e.commit(jobs);
        std::printf(" fill_ms %d", ms(t0));
    }
    std::puts("");
    std::ofstream(argv[4], std::ios::binary).write((const char*)px->data(), (std::streamsize)px->size());
    return s.found ? 0 : 1;
}
