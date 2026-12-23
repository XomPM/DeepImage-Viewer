// Selections and AI edit frames, without Windows:
//   g++ -std=c++20 -O1 -g -fsanitize=address,undefined -Iapp tests/selecttest.cpp app/select.cpp app/aiimage.cpp -o selecttest && ./selecttest
#include "aiimage.h"
#include <cmath>
#include <cstdio>
#include <random>
using namespace dv;

static int failed = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAILED line %d: %s\n", __LINE__, #c); ++failed; } } while (0)

static double sum(const Mask& m) { double s = 0; for (auto v : m) s += v; return s / 255; }
static double loopArea(const std::vector<std::vector<SelPt>>& ls) {
    double a = 0;
    for (auto& l : ls) for (size_t i = 0; i < l.size(); ++i) { auto p = l[i], q = l[(i + 1) % l.size()]; a += (double)p.x * q.y - (double)q.x * p.y; }
    return a / 2;
}

int main() {
    const int W = 200, H = 120;
    CHECK(sum(maskRect(W, H, 10, 10, 60, 40)) == 1500);
    CHECK(sum(maskRect(W, H, 60, 40, -10, 10)) == 1800);
    CHECK(std::fabs(sum(maskEllipse(W, H, 20, 20, 120, 80)) - 3.14159 * 50 * 30) < 12);
    CHECK(std::fabs(sum(maskPolygon(W, H, {{10, 10}, {110, 10}, {10, 110}})) - 5000) < 12);
    CHECK(sum(maskPolygon(W, H, {{-50, -50}, {500, -50}, {500, 500}, {-50, 500}})) == W * H);
    Mask b((size_t)W * H, 0);
    paintCapsule(b, W, H, 50, 50, 100, 50, 10);
    CHECK(std::fabs(sum(b) - (1000 + 314.16)) < 8);
    // picture: a red box with a gradient background
    std::vector<uint8_t> px((size_t)W * H * 4, 255);
    for (int y = 0; y < H; ++y) for (int x = 0; x < W; ++x) {
        uint8_t* q = &px[((size_t)y * W + x) * 4];
        const bool in = (x >= 50 && x < 90 && y >= 30 && y < 70) || (x >= 150 && x < 160 && y >= 30 && y < 40);
        q[0] = in ? 20 : (uint8_t)(120 + x / 4); q[1] = in ? 30 : 130; q[2] = in ? 220 : 140;
    }
    PixelView p{px.data(), W, H, (size_t)W * 4};
    CHECK(sum(maskWand(p, 60, 40, 20, true)) == 1600);
    CHECK(sum(maskWand(p, 60, 40, 20, false)) == 1700);
    CHECK(sum(maskWand(p, -1, 40, 20, true)) == 0);
    CHECK(sum(maskWand(p, 0, 0, 255, true)) == W * H);
    QuickSelect q;
    q.begin(W, H);
    q.stroke(p, 65, 45, 70, 50, 6);
    CHECK(sum(q.area()) == 1600);
    // set operations and outlines
    Selection s;
    s.set(W, H, maskRect(W, H, 10, 10, 60, 40));
    CHECK(s.any() && s.box.x0 == 10 && s.box.y1 == 40);
    CHECK(loopArea(s.outline()) == 1500 && s.outline().size() == 1 && s.outline()[0].size() == 4);
    Selection base = s;
    s.apply(base, maskRect(W, H, 20, 20, 30, 30), SelOp::Subtract);
    CHECK(sum(*s.mask) == 1400 && s.outline().size() == 2 && loopArea(s.outline()) == 1400);
    s.apply(base, maskRect(W, H, 60, 40, 70, 50), SelOp::Add); // touches at a corner only
    CHECK(loopArea(s.outline()) == 1600 && s.outline().size() == 2);
    s.apply(base, maskRect(W, H, 0, 0, W, H), SelOp::Subtract);
    CHECK(!s.any());
    s.apply(s, maskRect(W, H, 0, 0, 5, 5), SelOp::Add);
    CHECK(sum(*s.mask) == 25);
    Selection inv = base;
    inv.invert(W, H);
    CHECK(sum(*inv.mask) == W * H - 1500);
    for (int rot : {0, 90, 180, 270}) { Selection o = base; o.orient(rot, true, false); CHECK(sum(*o.mask) == 1500 && o.W == (rot % 180 ? H : W)); }
    { Selection o = base; o.orient(90, false, false); CHECK(o.box.x0 == H - 40 && o.box.y0 == 10); }
    { Selection o = base; o.crop(20, 20, 30, 30); CHECK(sum(*o.mask) == 30 * 20); }
    // ragged areas
    std::mt19937 rng(1);
    for (int n = 0; n < 60; ++n) {
        const int w = 1 + rng() % 60, h = 1 + rng() % 60;
        Mask m((size_t)w * h);
        for (auto& v : m) v = rng() % 3 ? 0 : 255;
        double a = sum(m);
        Selection r;
        r.set(w, h, m);
        CHECK(std::fabs(loopArea(r.outline()) - a) < 1e-6);
        (void)r.outline(20);
        featherMask(m, w, h, (float)(rng() % 40));
    }
    Mask f = maskRect(W, H, 50, 40, 150, 80);
    featherMask(f, W, H, 8);
    CHECK(std::fabs(sum(f) - 4000) < 60 && f[(size_t)60 * W + 100] == 255 && f[(size_t)60 * W + 50] > 90 && f[(size_t)60 * W + 50] < 165);
    // AI frames: hold the selection, right shape; an unchanged answer with a colour cast changes nothing
    for (int n = 0; n < 400; ++n) {
        const int w = 1 + rng() % 5000, h = 1 + rng() % 5000;
        SelRect r{(int)(rng() % w), (int)(rng() % h), 0, 0};
        r.x1 = r.x0 + 1 + rng() % (w - r.x0);
        r.y1 = r.y0 + 1 + rng() % (h - r.y0);
        const bool whole = n % 5 == 0;
        AiFrame a = aiFrame(w, h, r, whole);
        const SelRect need = whole ? SelRect{0, 0, w, h} : r;
        CHECK(a.x <= need.x0 && a.y <= need.y0 && a.x + a.w >= need.x1 && a.y + a.h >= need.y1);
        int rx, ry;
        std::sscanf(a.ratio.c_str(), "%d:%d", &rx, &ry);
        CHECK(std::fabs((double)a.w / rx - (double)a.h / ry) <= 1.01);
    }
    AiFrame fr = aiFrame(W, H, {60, 40, 80, 60}, false);
    auto cut = aiCut(p, fr, fr.w, fr.h);
    auto before = px;
    auto cast = cut;
    for (size_t i = 0; i < cast.size(); i += 4) { cast[i] = (uint8_t)std::min(255, cast[i] + 6); cast[i + 2] = (uint8_t)(cast[i + 2] - 5); }
    Mask m = maskRect(W, H, 60, 40, 80, 60);
    aiMerge(px, W, H, fr, cast, &m);
    CHECK(px == before);
    std::vector<uint8_t> green((size_t)fr.w * fr.h * 4, 255);
    for (size_t i = 0; i < green.size(); i += 4) { green[i] = 0; green[i + 2] = 0; }
    aiMerge(px, W, H, fr, green, &m);
    CHECK(px[((size_t)50 * W + 70) * 4 + 1] == 255 && px[((size_t)50 * W + 55) * 4 + 1] == 30);
    auto cm = aiCutMask(m, W, H, fr, 100, 100 * fr.h / fr.w);
    CHECK(!cm.empty());
    (void)aiCut(p, fr, 33, 21);
    std::puts(failed ? "FAILED" : "all passed");
    return failed != 0;
}
