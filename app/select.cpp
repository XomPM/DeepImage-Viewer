// DeepImage Viewer — pixel selections
// Copyright (c) DMIND <dmind114@gmail.com>. MIT License.
#include "select.h"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <unordered_map>

namespace dv {

namespace {
int clampi(int v, int a, int b) { return v < a ? a : v > b ? b : v; }
size_t count(int W, int H) { return (size_t)std::max(0, W) * (size_t)std::max(0, H); }
} // namespace

Mask maskRect(int W, int H, float ax, float ay, float bx, float by) {
    Mask m(count(W, H), 0);
    const int x0 = clampi((int)std::lround(std::min(ax, bx)), 0, W), x1 = clampi((int)std::lround(std::max(ax, bx)), 0, W);
    const int y0 = clampi((int)std::lround(std::min(ay, by)), 0, H), y1 = clampi((int)std::lround(std::max(ay, by)), 0, H);
    for (int y = y0; y < y1; ++y) std::memset(m.data() + (size_t)y * W + x0, 255, (size_t)(x1 - x0));
    return m;
}

Mask maskEllipse(int W, int H, float ax, float ay, float bx, float by) {
    Mask m(count(W, H), 0);
    const float cx = (ax + bx) / 2, cy = (ay + by) / 2, rx = std::fabs(bx - ax) / 2, ry = std::fabs(by - ay) / 2;
    if (rx < .5f || ry < .5f) return m;
    const int y0 = clampi((int)std::floor(cy - ry), 0, H), y1 = clampi((int)std::ceil(cy + ry), 0, H);
    for (int y = y0; y < y1; ++y) {
        // four scan lines per row, exact coverage along each of them
        float cov[4][2];
        float lo = (float)W, hi = 0;
        for (int s = 0; s < 4; ++s) {
            const float t = (y + (s + .5f) / 4 - cy) / ry, k = 1 - t * t;
            const float half = k > 0 ? rx * std::sqrt(k) : -1;
            cov[s][0] = cx - half;
            cov[s][1] = cx + half;
            if (half > 0) { lo = std::min(lo, cov[s][0]); hi = std::max(hi, cov[s][1]); }
        }
        const int x0 = clampi((int)std::floor(lo), 0, W), x1 = clampi((int)std::ceil(hi), 0, W);
        for (int x = x0; x < x1; ++x) {
            float a = 0;
            for (auto& c : cov) a += std::max(0.f, std::min(c[1], x + 1.f) - std::max(c[0], (float)x));
            m[(size_t)y * W + x] = (uint8_t)std::lround(std::min(1.f, a / 4) * 255);
        }
    }
    return m;
}

Mask maskPolygon(int W, int H, const std::vector<SelPt>& pts) {
    Mask m(count(W, H), 0);
    if (pts.size() < 3) return m;
    float top = pts[0].y, bottom = pts[0].y;
    for (auto& p : pts) { top = std::min(top, p.y); bottom = std::max(bottom, p.y); }
    const int y0 = clampi((int)std::floor(top), 0, H), y1 = clampi((int)std::ceil(bottom), 0, H);
    struct Cross { float x; int dir; };
    std::vector<Cross> xs;
    std::vector<float> row((size_t)W + 1);
    for (int y = y0; y < y1; ++y) {
        std::fill(row.begin(), row.end(), 0.f);
        for (int s = 0; s < 4; ++s) {
            const float sy = y + (s + .5f) / 4;
            xs.clear();
            for (size_t i = 0; i < pts.size(); ++i) {
                const SelPt a = pts[i], b = pts[(i + 1) % pts.size()];
                if ((a.y <= sy) == (b.y <= sy)) continue;
                xs.push_back({a.x + (sy - a.y) / (b.y - a.y) * (b.x - a.x), a.y < b.y ? 1 : -1});
            }
            std::sort(xs.begin(), xs.end(), [](const Cross& a, const Cross& b) { return a.x < b.x; });
            int wind = 0; // a loop crossing itself stays filled
            for (size_t i = 0; i + 1 < xs.size(); ++i) {
                wind += xs[i].dir;
                if (!wind) continue;
                const float l = std::clamp(xs[i].x, 0.f, (float)W), r = std::clamp(xs[i + 1].x, 0.f, (float)W);
                if (r <= l) continue;
                const int a = (int)l, b = std::min(W - 1, (int)r);
                if (a >= W) continue;
                if (a == b) row[a] += r - l;
                else {
                    row[a] += a + 1 - l;
                    for (int x = a + 1; x < b; ++x) row[x] += 1;
                    row[b] += r - b;
                }
            }
        }
        for (int x = 0; x < W; ++x) if (row[x] > 0) m[(size_t)y * W + x] = (uint8_t)std::lround(std::min(1.f, row[x] / 4) * 255);
    }
    return m;
}

void paintCapsule(Mask& m, int W, int H, float ax, float ay, float bx, float by, float r) {
    r = std::max(r, .5f);
    const int x0 = clampi((int)std::floor(std::min(ax, bx) - r - 1), 0, W), x1 = clampi((int)std::ceil(std::max(ax, bx) + r + 1), 0, W);
    const int y0 = clampi((int)std::floor(std::min(ay, by) - r - 1), 0, H), y1 = clampi((int)std::ceil(std::max(ay, by) + r + 1), 0, H);
    const float dx = bx - ax, dy = by - ay, l2 = dx * dx + dy * dy;
    for (int y = y0; y < y1; ++y)
        for (int x = x0; x < x1; ++x) {
            const float px = x + .5f - ax, py = y + .5f - ay;
            const float t = l2 > 0 ? std::clamp((px * dx + py * dy) / l2, 0.f, 1.f) : 0.f;
            const float d = std::hypot(px - t * dx, py - t * dy);
            const int v = (int)std::lround(std::clamp(r + .5f - d, 0.f, 1.f) * 255);
            uint8_t& o = m[(size_t)y * W + x];
            if (v > o) o = (uint8_t)v;
        }
}

Mask maskWand(const PixelView& p, int x, int y, int tol, bool contiguous) {
    const int W = p.W, H = p.H;
    Mask m(count(W, H), 0);
    if (x < 0 || y < 0 || x >= W || y >= H) return m;
    uint8_t c[4];
    std::memcpy(c, p.at(x, y), 4);
    auto like = [&](int px, int py) {
        const uint8_t* q = p.at(px, py);
        for (int i = 0; i < 4; ++i) if (std::abs(q[i] - c[i]) > tol) return false;
        return true;
    };
    if (!contiguous) {
        for (int py = 0; py < H; ++py)
            for (int px = 0; px < W; ++px) if (like(px, py)) m[(size_t)py * W + px] = 255;
        return m;
    }
    // span filling: whole runs at a time
    std::vector<std::pair<int, int>> todo{{x, y}};
    while (!todo.empty()) {
        auto [sx, sy] = todo.back();
        todo.pop_back();
        uint8_t* row = m.data() + (size_t)sy * W;
        if (row[sx]) continue;
        int l = sx, r = sx;
        while (l > 0 && !row[l - 1] && like(l - 1, sy)) --l;
        while (r + 1 < W && !row[r + 1] && like(r + 1, sy)) ++r;
        std::memset(row + l, 255, (size_t)(r - l + 1));
        for (int ny : {sy - 1, sy + 1}) {
            if (ny < 0 || ny >= H) continue;
            const uint8_t* nr = m.data() + (size_t)ny * W;
            bool open = false;
            for (int k = l; k <= r; ++k) {
                const bool ok = !nr[k] && like(k, ny);
                if (ok && !open) todo.push_back({k, ny});
                open = ok;
            }
        }
    }
    return m;
}

void featherMask(Mask& m, int W, int H, float radius) {
    if (radius < .5f || W < 1 || H < 1) return;
    const int r = std::max(1, (int)std::lround(radius / 1.7f)); // three box passes look like one gaussian
    const int n = 2 * r + 1;
    Mask line((size_t)std::max(W, H));
    for (int pass = 0; pass < 3; ++pass) {
        for (int y = 0; y < H; ++y) {
            uint8_t* row = m.data() + (size_t)y * W;
            std::memcpy(line.data(), row, (size_t)W);
            int sum = 0;
            for (int k = -r; k <= r; ++k) sum += line[clampi(k, 0, W - 1)];
            for (int x = 0; x < W; ++x) {
                row[x] = (uint8_t)((sum + n / 2) / n);
                sum += line[clampi(x + r + 1, 0, W - 1)] - line[clampi(x - r, 0, W - 1)];
            }
        }
        // columns, all of them at once so memory is read in order
        std::vector<int> sums((size_t)W, 0);
        const Mask src = m;
        for (int k = -r; k <= r; ++k) {
            const uint8_t* s = src.data() + (size_t)clampi(k, 0, H - 1) * W;
            for (int x = 0; x < W; ++x) sums[x] += s[x];
        }
        for (int y = 0; y < H; ++y) {
            uint8_t* d = m.data() + (size_t)y * W;
            const uint8_t* a = src.data() + (size_t)clampi(y + r + 1, 0, H - 1) * W;
            const uint8_t* b = src.data() + (size_t)clampi(y - r, 0, H - 1) * W;
            for (int x = 0; x < W; ++x) {
                d[x] = (uint8_t)((sums[x] + n / 2) / n);
                sums[x] += a[x] - b[x];
            }
        }
    }
}

// ------------------------------------------------------------------ quick selection
namespace {
constexpr int kBins = 16;
int binOf(const uint8_t* q) { return (q[2] >> 4) * kBins * kBins + (q[1] >> 4) * kBins + (q[0] >> 4); }
} // namespace

void QuickSelect::begin(int W, int H) {
    W_ = W;
    H_ = H;
    area_.assign(count(W, H), 0);
    hist_.assign(kBins * kBins * kBins, 0.f);
}

void QuickSelect::stroke(const PixelView& p, float ax, float ay, float bx, float by, float r) {
    if (p.W != W_ || p.H != H_ || area_.empty()) return;
    r = std::max(r, 1.f);
    const float dx = bx - ax, dy = by - ay, l2 = dx * dx + dy * dy, reach = r * 5 + 8;
    auto dist = [&](int x, int y) {
        const float px = x + .5f - ax, py = y + .5f - ay;
        const float t = l2 > 0 ? std::clamp((px * dx + py * dy) / l2, 0.f, 1.f) : 0.f;
        return std::hypot(px - t * dx, py - t * dy);
    };
    const int x0 = clampi((int)std::floor(std::min(ax, bx) - r), 0, W_), x1 = clampi((int)std::ceil(std::max(ax, bx) + r), 0, W_);
    const int y0 = clampi((int)std::floor(std::min(ay, by) - r), 0, H_), y1 = clampi((int)std::ceil(std::max(ay, by) + r), 0, H_);
    std::vector<uint32_t> todo;
    // what is under the brush belongs to the area and tells which colours to follow
    for (float& h : hist_) h *= .9f;
    for (int y = y0; y < y1; ++y)
        for (int x = x0; x < x1; ++x) {
            if (dist(x, y) > r) continue;
            hist_[binOf(p.at(x, y))] += 1;
            area_[(size_t)y * W_ + x] = 255;
            todo.push_back((uint32_t)((size_t)y * W_ + x));
        }
    float total = 0;
    for (float h : hist_) total += h;
    if (total <= 0) return;
    std::vector<uint8_t> known(hist_.size(), 0);
    for (int i = 0; i < (int)hist_.size(); ++i) {
        if (hist_[i] < total * .004f) continue;
        const int b[3] = {i / (kBins * kBins), i / kBins % kBins, i % kBins};
        for (int d = 0; d < 27; ++d) {
            const int q[3] = {b[0] + d / 9 - 1, b[1] + d / 3 % 3 - 1, b[2] + d % 3 - 1};
            if (q[0] < 0 || q[1] < 0 || q[2] < 0 || q[0] >= kBins || q[1] >= kBins || q[2] >= kBins) continue;
            known[(q[0] * kBins + q[1]) * kBins + q[2]] = 1;
        }
    }
    // spread to neighbours of a known colour, but not across an edge and not far from the brush
    while (!todo.empty()) {
        const uint32_t i = todo.back();
        todo.pop_back();
        const int x = (int)(i % (uint32_t)W_), y = (int)(i / (uint32_t)W_);
        const uint8_t* c = p.at(x, y);
        static const int nx[4] = {1, -1, 0, 0}, ny[4] = {0, 0, 1, -1};
        for (int k = 0; k < 4; ++k) {
            const int u = x + nx[k], v = y + ny[k];
            if (u < 0 || v < 0 || u >= W_ || v >= H_) continue;
            uint8_t& a = area_[(size_t)v * W_ + u];
            if (a) continue;
            const uint8_t* q = p.at(u, v);
            const int step = std::max({std::abs(q[0] - c[0]), std::abs(q[1] - c[1]), std::abs(q[2] - c[2]), std::abs(q[3] - c[3])});
            if (step > 22 || !known[binOf(q)] || dist(u, v) > reach) continue;
            a = 255;
            todo.push_back((uint32_t)((size_t)v * W_ + u));
        }
    }
}

// ------------------------------------------------------------------ Selection
void Selection::clear() {
    mask.reset();
    box = {};
    ++ver;
}

void Selection::set(int w, int h, Mask m) {
    ++ver;
    W = w;
    H = h;
    box = {};
    if (m.size() != count(w, h)) { mask.reset(); return; }
    int x0 = w, x1 = 0, y0 = h, y1 = 0;
    for (int y = 0; y < h; ++y) {
        const uint8_t* r = m.data() + (size_t)y * w;
        int l = 0;
        while (l < w && !r[l]) ++l;
        if (l == w) continue;
        int e = w;
        while (!r[e - 1]) --e;
        x0 = std::min(x0, l);
        x1 = std::max(x1, e);
        y0 = std::min(y0, y);
        y1 = y + 1;
    }
    if (x1 <= x0) { mask.reset(); return; }
    box = {x0, y0, x1, y1};
    mask = std::make_shared<const Mask>(std::move(m));
}

void Selection::apply(const Selection& base, const Mask& a, SelOp op) {
    const int w = base.W, h = base.H; // base may be *this
    const uint32_t v = ver;
    Mask m;
    if (op == SelOp::Replace || !base.any() || base.mask->size() != a.size()) {
        if (op != SelOp::Subtract) m = a;
        else if (base.any()) m = *base.mask;
    } else {
        m = *base.mask;
        if (op == SelOp::Add) for (size_t i = 0; i < m.size(); ++i) m[i] = std::max(m[i], a[i]);
        else for (size_t i = 0; i < m.size(); ++i) m[i] = std::min(m[i], (uint8_t)(255 - a[i]));
    }
    set(w, h, std::move(m));
    ver = v + 1;
}

void Selection::invert(int w, int h) {
    Mask m(count(w, h), 255);
    if (any() && mask->size() == m.size()) for (size_t i = 0; i < m.size(); ++i) m[i] = (uint8_t)(255 - (*mask)[i]);
    set(w, h, std::move(m));
}

double Selection::coverage() const {
    if (!any()) return 0;
    uint64_t s = 0;
    for (uint8_t v : *mask) s += v;
    return (double)s / 255 / (double)mask->size();
}

void Selection::orient(int rot, bool mx, bool my) {
    if (!any()) return;
    const bool turn = rot == 90 || rot == 270;
    const int nw = turn ? H : W, nh = turn ? W : H;
    Mask m(mask->size());
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x) {
            const int a = mx ? W - 1 - x : x, b = my ? H - 1 - y : y;
            int u = a, v = b;
            if (rot == 90) { u = H - 1 - b; v = a; }
            else if (rot == 180) { u = W - 1 - a; v = H - 1 - b; }
            else if (rot == 270) { u = b; v = W - 1 - a; }
            m[(size_t)v * nw + u] = (*mask)[(size_t)y * W + x];
        }
    set(nw, nh, std::move(m));
}

void Selection::crop(int x, int y, int w, int h) {
    if (!any()) return;
    Mask m(count(w, h), 0);
    for (int r = 0; r < h; ++r) {
        if (y + r < 0 || y + r >= H) continue;
        for (int c = 0; c < w; ++c) if (x + c >= 0 && x + c < W) m[(size_t)r * w + c] = (*mask)[(size_t)(y + r) * W + x + c];
    }
    set(w, h, std::move(m));
}

std::vector<std::vector<SelPt>> Selection::outline(size_t limit) const {
    std::vector<std::vector<SelPt>> loops;
    if (!any()) return loops;
    for (int step = 1;; step *= 2) {
        const int gw = (box.w() + step - 1) / step, gh = (box.h() + step - 1) / step;
        auto in = [&](int gx, int gy) {
            if (gx < 0 || gy < 0 || gx >= gw || gy >= gh) return false;
            return (*mask)[(size_t)std::min(H - 1, box.y0 + gy * step + step / 2) * W + std::min(W - 1, box.x0 + gx * step + step / 2)] >= 128;
        };
        // directed edges with the inside on the right, kept by their start corner: 1 right, 2 down, 4 left, 8 up
        std::unordered_map<uint64_t, uint8_t> next;
        const uint64_t vw = (uint64_t)gw + 1;
        bool tooMany = false;
        std::vector<uint64_t> starts;
        for (int y = 0; y < gh && !tooMany; ++y)
            for (int x = 0; x < gw; ++x) {
                if (!in(x, y)) continue;
                auto put = [&](int cx, int cy, uint8_t d) { next[(uint64_t)cy * vw + cx] |= d; };
                if (!in(x, y - 1)) { put(x, y, 1); if (!in(x - 1, y)) starts.push_back((uint64_t)y * vw + x); }
                if (!in(x + 1, y)) put(x + 1, y, 2);
                if (!in(x, y + 1)) put(x + 1, y + 1, 4);
                if (!in(x - 1, y)) put(x, y + 1, 8);
                if (next.size() > limit * 4) { tooMany = true; break; }
            }
        if (tooMany) continue;
        size_t corners = 0;
        loops.clear();
        auto walk = [&](uint64_t from) {
            std::vector<SelPt> loop;
            uint64_t v = from;
            int dir = 0;
            for (;;) {
                auto it = next.find(v);
                if (it == next.end() || !it->second) break;
                // where two areas touch at a corner, turn right to stay with this one
                int d = 0;
                if (dir) {
                    const int right = dir == 8 ? 1 : dir * 2;
                    if (it->second & right) d = right;
                }
                if (!d) d = it->second & -it->second;
                if (dir && (it->second & dir) && !(it->second & (dir == 8 ? 1 : dir * 2))) d = dir;
                it->second &= (uint8_t)~d;
                if (d != dir) {
                    loop.push_back({(float)std::min(box.x1, box.x0 + (int)(v % vw) * step), (float)std::min(box.y1, box.y0 + (int)(v / vw) * step)});
                    dir = d;
                }
                v = d == 1 ? v + 1 : d == 2 ? v + vw : d == 4 ? v - 1 : v - vw;
                if (v == from) break;
            }
            corners += loop.size();
            if (loop.size() > 2) loops.push_back(std::move(loop));
        };
        for (uint64_t s : starts) walk(s);
        for (auto& [v, d] : next) while (d) walk(v); // holes without such a corner
        if (corners <= limit || step > 64) return loops;
    }
}

} // namespace dv
