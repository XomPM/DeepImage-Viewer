// DeepImage Viewer — mark removal: star search and patch-based fill
// Copyright (c) DMIND <dmind114@gmail.com>. MIT License.
#include "heal.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <map>

namespace dv {

void HealRect::add(const HealRect& o) {
    if (o.empty()) return;
    if (empty()) { *this = o; return; }
    x0 = std::min(x0, o.x0); y0 = std::min(y0, o.y0);
    x1 = std::max(x1, o.x1); y1 = std::max(y1, o.y1);
}

namespace {

bool stopped(const std::atomic<bool>* c) { return c && c->load(std::memory_order_relaxed); }

// ------------------------------------------------------------------ star search
// The mark is the superellipse |u|^p + |v|^p < 1; p measured on a real mark (an astroid would be 2/3).
constexpr float kStar = .69f;

// Distance to the outline in units of the tip distance, positive inside (first-order, exact enough near the outline).
float starDist(float u, float v) {
    u = std::max(std::fabs(u), .015f);
    v = std::max(std::fabs(v), .015f);
    const float f = std::pow(std::pow(u, kStar) + std::pow(v, kStar), 1 / kStar);
    return (1 - f) / (std::pow(f, 1 - kStar) * std::hypot(std::pow(u, kStar - 1), std::pow(v, kStar - 1)));
}

// Point k of n on the outline of one quadrant (u, v > 0) and its outward normal; the thin tips are left out.
struct StarPoint { float u, v, nx, ny; };
StarPoint starPoint(int k, int n) {
    const float a = 1.5707963f * (.14f + .72f * (k + .5f) / n);
    StarPoint q;
    q.u = std::pow(std::cos(a), 2 / kStar);
    q.v = std::pow(std::sin(a), 2 / kStar);
    q.nx = std::pow(q.u, kStar - 1);
    q.ny = std::pow(q.v, kStar - 1);
    const float l = std::hypot(q.nx, q.ny);
    q.nx /= l;
    q.ny /= l;
    return q;
}

struct Gray { int w = 0, h = 0; std::vector<float> p; };

// area average, any factor >= 1
Gray shrink(const Gray& s, float f) {
    Gray d;
    d.w = std::max(1, (int)(s.w / f));
    d.h = std::max(1, (int)(s.h / f));
    d.p.resize((size_t)d.w * d.h);
    auto spans = [f](int n, int limit) {
        std::vector<std::vector<std::pair<int, float>>> v(n);
        for (int i = 0; i < n; ++i) {
            const float a = i * f, b = std::min((float)limit, (i + 1) * f);
            float sum = 0;
            for (int k = (int)a; k < limit && k < b; ++k) {
                const float c = std::min(b, k + 1.f) - std::max(a, (float)k);
                if (c > 0) { v[i].push_back({k, c}); sum += c; }
            }
            for (auto& q : v[i]) q.second /= sum;
        }
        return v;
    };
    const auto xs = spans(d.w, s.w), ys = spans(d.h, s.h);
    std::vector<float> row(d.w);
    for (int y = 0; y < d.h; ++y) {
        float* o = &d.p[(size_t)y * d.w];
        std::fill(o, o + d.w, 0.f);
        for (auto [sy, wy] : ys[y]) {
            const float* i = &s.p[(size_t)sy * s.w];
            for (int x = 0; x < d.w; ++x) {
                float a = 0;
                for (auto [sx, wx] : xs[x]) a += i[sx] * wx;
                o[x] += a * wy;
            }
        }
    }
    return d;
}

struct StarTemplate {
    int half = 0, n = 0;
    std::vector<float> t;      // zero mean, unit energy
    float gain = 0;            // correlation -> brightness step between star and surroundings
    explicit StarTemplate(float r, float reach) {
        half = (int)std::ceil(r * reach);
        n = 2 * half + 1;
        t.resize((size_t)n * n);
        const int S = 4;
        double sum = 0;
        for (int y = 0; y < n; ++y)
            for (int x = 0; x < n; ++x) {
                int in = 0;
                for (int j = 0; j < S; ++j)
                    for (int i = 0; i < S; ++i)
                        in += starDist((x - half - .5f + (i + .5f) / S) / r, (y - half - .5f + (j + .5f) / S) / r) > 0;
                sum += t[(size_t)y * n + x] = in / (float)(S * S);
            }
        const float mean = (float)(sum / t.size());
        double e = 0;
        for (float& v : t) { v -= mean; e += (double)v * v; }
        gain = (float)(1 / std::sqrt(e));
        for (float& v : t) v *= gain;
    }
};

// Correlation of the picture with the star, after removing a flat slope from the window.
// step receives the brightness difference star - surroundings.
float correlate(const Gray& g, const StarTemplate& T, int cx, int cy, float& step) {
    const int n = T.n, h = T.half;
    float dot = 0, s = 0, ss = 0, su = 0, sv = 0;
    for (int y = 0; y < n; ++y) {
        const float* p = &g.p[(size_t)(cy - h + y) * g.w + cx - h];
        const float* t = &T.t[(size_t)y * n];
        float rs = 0;
        for (int x = 0; x < n; ++x) {
            const float v = p[x];
            dot += v * t[x];
            rs += v;
            ss += v * v;
            su += v * (float)(x - h);
        }
        s += rs;
        sv += rs * (float)(y - h);
    }
    const float N = (float)(n * n), uu = N * (float)(h * (h + 1)) / 3.f;
    const float var = ss - s * s / N - (su * su + sv * sv) / uu;
    step = dot * T.gain;
    return var > 1e-3f ? dot / std::sqrt(var) : 0;
}

// How consistently the outline is a bright-to-dark edge facing outwards (-1..1). One of the four sides may fail:
// a mark often lies across something as bright as itself. best3 = mean without the weakest side, second = next weakest.
// d: how far to each side of the outline to look, in pixels.
void outline(const Gray& g, float cx, float cy, float r, float d, float& best3, float& second) {
    auto at = [&](float x, float y) {
        x = std::clamp(x - .5f, 0.f, g.w - 1.001f); y = std::clamp(y - .5f, 0.f, g.h - 1.001f);
        const int ix = (int)x, iy = (int)y;
        const float a = x - ix, b = y - iy;
        const float* p = &g.p[(size_t)iy * g.w + ix];
        const int dx = ix + 1 < g.w, dy = iy + 1 < g.h ? g.w : 0;
        return (p[0] * (1 - a) + p[dx] * a) * (1 - b) + (p[dy] * (1 - a) + p[dy + dx] * a) * b;
    };
    float sum[4] = {};
    constexpr int K = 14;
    static const std::vector<StarPoint> pts = [] { std::vector<StarPoint> v; for (int k = 0; k < K; ++k) v.push_back(starPoint(k, K)); return v; }();
    for (int q = 0; q < 4; ++q) {
        const float qx = q & 1 ? 1.f : -1.f, qy = q & 2 ? 1.f : -1.f;
        for (int k = 0; k < K; ++k) {
            const float nx = pts[k].nx, ny = pts[k].ny;
            const float x = cx + qx * r * pts[k].u, y = cy + qy * r * pts[k].v;
            const float in = at(x - qx * nx * d, y - qy * ny * d), out = at(x + qx * nx * d, y + qy * ny * d);
            const float side = std::fabs(at(x - qx * ny * d, y + qy * nx * d) - at(x + qx * ny * d, y - qy * nx * d));
            const float diff = in - out;
            sum[q] += diff / (std::fabs(diff) + side + 3.f);
        }
        sum[q] /= K;
    }
    std::sort(sum, sum + 4);
    best3 = (sum[1] + sum[2] + sum[3]) / 3;
    second = sum[1];
}

} // namespace

StarMark findStar(const uint8_t* px, int W, int H, const std::atomic<bool>* cancel) {
    StarMark best;
    const int side = std::min(W, H);
    if (side < 24) return best;
    // marks sit in a corner of the picture, nearly always the bottom right one (generous: screenshots add a margin)
    auto inUsualCorner = [&](float x, float y) { return x > W / 2.f && y > H / 2.f && W - x < side * .45f && H - y < side * .45f; };
    Gray full;
    full.w = W; full.h = H;
    full.p.resize((size_t)W * H);
    for (size_t i = 0; i < full.p.size(); ++i) {
        const uint8_t* p = px + i * 4;
        full.p[i] = .114f * p[0] + .587f * p[1] + .299f * p[2];
    }
    // the search template is always kR pixels; the picture shrinks instead
    const float kR = 8, reach = 1.2f;
    const StarTemplate T(kR, reach);
    const float rMin = std::max(kR, side * .012f), rMax = side * .215f;
    struct Cand { float cx, cy, r, s; };
    std::vector<Cand> cands;
    Gray level;
    for (float r = rMin; r <= rMax; r *= 1.16f) {
        if (stopped(cancel)) return best;
        const float f = std::max(1.f, r / kR);
        const Gray* g = &full;
        if (f > 1.001f) { level = shrink(full, f); g = &level; }
        std::vector<Cand> here;
        for (int y = T.half; y + T.half < g->h; ++y) {
            if (stopped(cancel)) return best;
            for (int x = T.half; x + T.half < g->w; ++x) {
                float step;
                const float c = correlate(*g, T, x, y, step);
                if (c < .42f || step < 5) continue;
                here.push_back({(x + .5f) * f, (y + .5f) * f, r, c});
            }
        }
        std::sort(here.begin(), here.end(), [](const Cand& a, const Cand& b) { return a.s > b.s; });
        // strongest few places of this size, the usual corner on its own so a busy picture cannot crowd it out
        for (const bool wantUsual : {true, false}) {
            std::vector<Cand> keep;
            for (auto& c : here) {
                if (inUsualCorner(c.cx, c.cy) != wantUsual) continue;
                bool dup = false;
                for (auto& k : keep) dup |= std::hypot(k.cx - c.cx, k.cy - c.cy) < r * .6f;
                if (!dup) keep.push_back(c);
                if (keep.size() >= 8) break;
            }
            cands.insert(cands.end(), keep.begin(), keep.end());
        }
    }
    std::map<int, StarTemplate> sizes;
    for (auto c : cands) {
        if (stopped(cancel)) return best;
        const int m = (int)(c.r * 1.7f) + 4;
        const int X0 = std::max(0, (int)c.cx - m), Y0 = std::max(0, (int)c.cy - m), X1 = std::min(W, (int)c.cx + m), Y1 = std::min(H, (int)c.cy + m);
        Gray raw;
        raw.w = X1 - X0; raw.h = Y1 - Y0;
        raw.p.resize((size_t)raw.w * raw.h);
        for (int y = 0; y < raw.h; ++y) std::memcpy(&raw.p[(size_t)y * raw.w], &full.p[(size_t)(Y0 + y) * W + X0], raw.w * sizeof(float));
        // position and size by correlation, at up to 12 px tip distance
        const float g = std::max(1.f, c.r / 12);
        const Gray crop = shrink(raw, g);
        const float bx = (c.cx - X0) / g, by = (c.cy - Y0) / g, br = c.r / g;
        float top = -1, tx = 0, ty = 0, tr = 0, tstep = 0;
        for (float q = .84f; q < 1.2f; q *= 1.045f) {
            const int key = (int)std::lround(br * q * 64);
            auto it = sizes.find(key);
            if (it == sizes.end()) it = sizes.emplace(key, StarTemplate(br * q, reach)).first;
            const StarTemplate& R = it->second;
            const int s = (int)std::ceil(br * .3f);
            for (int y = (int)by - s; y <= (int)by + s; ++y)
                for (int x = (int)bx - s; x <= (int)bx + s; ++x) {
                    if (x < R.half || y < R.half || x + R.half >= crop.w || y + R.half >= crop.h) continue;
                    float step;
                    const float v = correlate(crop, R, x, y, step);
                    if (v > top) { top = v; tx = x + .5f; ty = y + .5f; tr = br * q; tstep = step; }
                }
        }
        if (top < .5f || tstep < 6) continue;
        float best3, second;
        // then the outline, the sharper guide, at up to 24 px
        const float f = std::max(1.f, c.r / 24);
        const Gray fine = shrink(raw, f);
        tx *= g / f; ty *= g / f; tr *= g / f;
        outline(fine, tx, ty, tr, std::max(1.f, tr * .1f), best3, second);
        const float ox = tx, oy = ty, o = tr;
        for (float q : {.94f, .97f, 1.f, 1.03f, 1.06f})
            for (int j = -4; j <= 4; ++j)
                for (int i = -4; i <= 4; ++i) {
                    const float x = ox + i * o * .025f, y = oy + j * o * .025f;
                    float a, b;
                    outline(fine, x, y, o * q, std::max(1.f, o * q * .1f), a, b);
                    if (a + .5f * b > best3 + .5f * second) { best3 = a; second = b; tx = x; ty = y; tr = o * q; }
                }
        const float cx = X0 + tx * f, cy = Y0 + ty * f;
        const bool usual = inUsualCorner(cx, cy);
        const bool corner = usual || (std::min(cx, W - cx) < side * .3f && std::min(cy, H - cy) < side * .3f);
        const float score = .5f * top + .5f * best3;
        if (best3 < .58f || second < .35f || score < (usual ? .6f : corner ? .72f : .78f) + (tr * f < 12 ? .06f : 0.f)) continue;
        const float rank = score + (usual ? .15f : corner ? .05f : 0.f);
        if (rank <= best.score) continue;
        best = {true, cx, cy, tr * f, rank};
        // exact fit: looking just across the outline
        const float e = std::max(1.f, best.r / 48);
        const Gray sharp = shrink(raw, e);
        float sx = (cx - X0) / e, sy = (cy - Y0) / e, sr = best.r / e, fit = -9;
        for (const float grid : {.03f, .012f}) {
            const float x0 = sx, y0 = sy, r0 = sr;
            for (int k = -3; k <= 5; ++k)
                for (int j = -3; j <= 3; ++j)
                    for (int i = -3; i <= 3; ++i) {
                        const float x = x0 + i * grid * r0, y = y0 + j * grid * r0, rr = r0 * (1 + k * grid);
                        float a, b;
                        outline(sharp, x, y, rr, 1.25f, a, b);
                        if (a + .3f * b > fit) { fit = a + .3f * b; sx = x; sy = y; sr = rr; }
                    }
        }
        best.cx = X0 + sx * e;
        best.cy = Y0 + sy * e;
        best.r = sr * e;
    }
    return best;
}

// ------------------------------------------------------------------ fill
namespace {

constexpr int kP = 3; // patch radius: 7 x 7

struct Rng {
    uint32_t s = 0x9E3779B9u;
    uint32_t next() { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return s; }
    int below(int n) { return (int)(((uint64_t)next() * (uint32_t)n) >> 32); }
};

struct Level {
    int w = 0, h = 0;
    std::vector<uint8_t> px;   // BGRA
    std::vector<uint8_t> hole; // 0 known, 255 fill, 128 unusable
};

Level half(const Level& s) {
    Level d;
    d.w = (s.w + 1) / 2;
    d.h = (s.h + 1) / 2;
    d.px.resize((size_t)d.w * d.h * 4);
    d.hole.resize((size_t)d.w * d.h);
    for (int y = 0; y < d.h; ++y)
        for (int x = 0; x < d.w; ++x) {
            int sum[4] = {}, n = 0, any[4] = {}, m = 0;
            uint8_t hole = 0;
            for (int j = 0; j < 2; ++j)
                for (int i = 0; i < 2; ++i) {
                    const int sx = x * 2 + i, sy = y * 2 + j;
                    if (sx >= s.w || sy >= s.h) continue;
                    const size_t k = (size_t)sy * s.w + sx;
                    const uint8_t q = s.hole[k];
                    hole = std::max(hole, q);
                    for (int c = 0; c < 4; ++c) any[c] += s.px[k * 4 + c];
                    ++m;
                    if (!q) { for (int c = 0; c < 4; ++c) sum[c] += s.px[k * 4 + c]; ++n; }
                }
            const size_t o = (size_t)y * d.w + x;
            d.hole[o] = hole;
            for (int c = 0; c < 4; ++c) d.px[o * 4 + c] = (uint8_t)(n ? (sum[c] + n / 2) / n : (any[c] + m / 2) / m);
        }
    return d;
}

// smooth start value for the coarsest level: known colours spread inwards
void spread(Level& L) {
    std::vector<uint8_t> todo = L.hole;
    for (;;) {
        std::vector<std::pair<int, uint32_t>> ring;
        for (int y = 0; y < L.h; ++y)
            for (int x = 0; x < L.w; ++x) {
                const int i = y * L.w + x;
                if (!todo[i]) continue;
                int s[4] = {}, n = 0;
                for (int j = -1; j <= 1; ++j)
                    for (int k = -1; k <= 1; ++k) {
                        const int xx = x + k, yy = y + j;
                        if (xx < 0 || yy < 0 || xx >= L.w || yy >= L.h || todo[yy * L.w + xx]) continue;
                        for (int c = 0; c < 4; ++c) s[c] += L.px[(size_t)(yy * L.w + xx) * 4 + c];
                        ++n;
                    }
                if (!n) continue;
                uint32_t v = 0;
                for (int c = 0; c < 4; ++c) v |= (uint32_t)((s[c] + n / 2) / n) << (8 * c);
                ring.push_back({i, v});
            }
        if (ring.empty()) return;
        for (auto [i, v] : ring) {
            for (int c = 0; c < 4; ++c) L.px[(size_t)i * 4 + c] = (uint8_t)(v >> (8 * c));
            todo[i] = 0;
        }
    }
}

struct Match { int x = -1, y = -1; int d = 0; };

class Completer {
public:
    Completer(Level& l, Rng& r, const std::atomic<bool>* c) : L(l), rng(r), cancel(c) {
        const int w = L.w, h = L.h;
        source.assign((size_t)w * h, 0);
        // a patch can be copied when all of it is known
        std::vector<int> sum((size_t)(w + 1) * (h + 1), 0);
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x)
                sum[(size_t)(y + 1) * (w + 1) + x + 1] = sum[(size_t)y * (w + 1) + x + 1] + sum[(size_t)(y + 1) * (w + 1) + x] - sum[(size_t)y * (w + 1) + x] + (L.hole[(size_t)y * w + x] != 0);
        for (int y = kP; y < h - kP; ++y)
            for (int x = kP; x < w - kP; ++x) {
                auto S = [&](int xx, int yy) { return sum[(size_t)yy * (w + 1) + xx]; };
                if (S(x + kP + 1, y + kP + 1) - S(x - kP, y + kP + 1) - S(x + kP + 1, y - kP) + S(x - kP, y - kP) == 0) {
                    source[(size_t)y * w + x] = 1;
                    sources.push_back({x, y});
                }
            }
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x) {
                bool near = false;
                for (int j = std::max(0, y - kP); j <= std::min(h - 1, y + kP) && !near; ++j)
                    for (int i = std::max(0, x - kP); i <= std::min(w - 1, x + kP); ++i)
                        if (L.hole[(size_t)j * w + i] == 255) { near = true; break; }
                if (near) targets.push_back({x, y});
            }
        nnf.resize((size_t)w * h);
        // distance to the known area (city block): patches near the edge are trusted more
        depth.assign((size_t)w * h, 0);
        for (int pass = 0; pass < 2; ++pass)
            for (int k = 0; k < w * h; ++k) {
                const int i = pass ? w * h - 1 - k : k, x = i % w, y = i / w;
                if (!L.hole[i]) continue;
                int d = pass ? depth[i] : 1 << 20;
                if (!pass) { if (x) d = std::min(d, depth[i - 1] + 1); if (y) d = std::min(d, depth[i - w] + 1); }
                else { if (x + 1 < w) d = std::min(d, depth[i + 1] + 1); if (y + 1 < h) d = std::min(d, depth[i + w] + 1); }
                depth[i] = d;
            }
    }
    bool usable() const { return !sources.empty() && !targets.empty(); }

    void start(const std::vector<Match>* coarse, int cw, int ch) {
        for (auto [x, y] : targets) {
            Match& m = nnf[(size_t)y * L.w + x];
            m.x = -1;
            if (coarse) {
                const Match& c = (*coarse)[(size_t)std::min(ch - 1, y / 2) * cw + std::min(cw - 1, x / 2)];
                const int sx = c.x * 2 + (x & 1), sy = c.y * 2 + (y & 1);
                if (c.x >= 0 && ok(sx, sy)) { m.x = sx; m.y = sy; }
            }
            if (m.x < 0) { const auto s = sources[rng.below((int)sources.size())]; m.x = s.first; m.y = s.second; }
        }
    }

    void search(int rounds) {
        const int w = L.w;
        for (auto [x, y] : targets) { Match& m = nnf[(size_t)y * w + x]; m.d = dist(x, y, m.x, m.y, 1 << 30); }
        for (int r = 0; r < rounds; ++r) {
            if (stopped(cancel)) return;
            const bool back = r & 1;
            const int step = back ? 1 : -1;
            for (size_t k = 0; k < targets.size(); ++k) {
                const auto [x, y] = targets[back ? targets.size() - 1 - k : k];
                Match& m = nnf[(size_t)y * w + x];
                auto attempt = [&](int sx, int sy) {
                    if (!ok(sx, sy) || (sx == m.x && sy == m.y)) return;
                    const int d = dist(x, y, sx, sy, m.d);
                    if (d < m.d) m = {sx, sy, d};
                };
                if (x + step >= 0 && x + step < w) { const Match& n = nnf[(size_t)y * w + x + step]; if (n.x >= 0) attempt(n.x - step, n.y); }
                if (y + step >= 0 && y + step < L.h) { const Match& n = nnf[(size_t)(y + step) * w + x]; if (n.x >= 0) attempt(n.x, n.y - step); }
                for (int rad = std::max(w, L.h); rad >= 1; rad /= 2)
                    attempt(m.x + rng.below(2 * rad + 1) - rad, m.y + rng.below(2 * rad + 1) - rad);
            }
        }
    }

    // every hole pixel becomes the weighted mean of what the overlapping patches say; sharp: only the closest ones count
    void vote(bool sharp) {
        const int w = L.w, h = L.h;
        std::vector<int> ds;
        ds.reserve(targets.size());
        for (auto [x, y] : targets) ds.push_back(nnf[(size_t)y * w + x].d);
        std::nth_element(ds.begin(), ds.begin() + ds.size() * 3 / 4, ds.end());
        const float sigma = std::max(60.f, (float)ds[ds.size() * 3 / 4]) * (sharp ? .15f : .5f);
        std::vector<uint8_t> next = L.px;
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x) {
                if (L.hole[(size_t)y * w + x] != 255) continue;
                float acc[4] = {}, tot = 0;
                float low = 1e30f;
                for (int j = -kP; j <= kP; ++j)
                    for (int i = -kP; i <= kP; ++i) {
                        const int tx = x + i, ty = y + j;
                        if (tx < 0 || ty < 0 || tx >= w || ty >= h) continue;
                        const Match& m = nnf[(size_t)ty * w + tx];
                        if (m.x >= 0) low = std::min(low, (float)m.d);
                    }
                for (int j = -kP; j <= kP; ++j)
                    for (int i = -kP; i <= kP; ++i) {
                        const int tx = x + i, ty = y + j;
                        if (tx < 0 || ty < 0 || tx >= w || ty >= h) continue;
                        const Match& m = nnf[(size_t)ty * w + tx];
                        if (m.x < 0) continue;
                        float wt = std::exp(-(m.d - low) / sigma) * std::pow(1.25f, -(float)std::min(40, depth[(size_t)ty * w + tx]));
                        if (sharp) wt /= 1.f + (float)(i * i + j * j);
                        const uint8_t* s = &L.px[((size_t)(m.y - j) * w + m.x - i) * 4];
                        for (int c = 0; c < 4; ++c) acc[c] += wt * s[c];
                        tot += wt;
                    }
                if (tot <= 0) continue;
                uint8_t* o = &next[((size_t)y * w + x) * 4];
                for (int c = 0; c < 4; ++c) o[c] = (uint8_t)std::clamp(acc[c] / tot + .5f, 0.f, 255.f);
            }
        L.px.swap(next);
    }
    std::vector<Match> nnf;

private:
    bool ok(int x, int y) const { return x >= kP && y >= kP && x < L.w - kP && y < L.h - kP && source[(size_t)y * L.w + x]; }
    int dist(int tx, int ty, int sx, int sy, int limit) const {
        int d = 0;
        const int w = L.w, h = L.h;
        const int i0 = std::max(-kP, -tx), i1 = std::min(kP, w - 1 - tx);
        int rows = 0;
        for (int j = -kP; j <= kP; ++j) {
            const int y = ty + j;
            if (y < 0 || y >= h) continue;
            ++rows;
            const uint8_t* a = &L.px[((size_t)y * w + tx + i0) * 4];
            const uint8_t* b = &L.px[((size_t)(sy + j) * w + sx + i0) * 4];
            for (int k = 0; k < (i1 - i0 + 1) * 4; ++k) { const int e = a[k] - b[k]; d += e * e; }
            if (d >= limit) return d;
        }
        const int n = rows * (i1 - i0 + 1), full = (2 * kP + 1) * (2 * kP + 1);
        return n == full ? d : (int)((int64_t)d * full / n); // patches over the picture edge compare fewer pixels
    }
    Level& L;
    Rng& rng;
    const std::atomic<bool>* cancel;
    std::vector<uint8_t> source;
    std::vector<std::pair<int, int>> sources, targets;
    std::vector<int> depth;
};

} // namespace

void healFill(HealJob& job, const std::atomic<bool>* cancel) {
    std::vector<Level> pyr(1);
    pyr[0].w = job.roi.w();
    pyr[0].h = job.roi.h();
    pyr[0].px = job.px;
    pyr[0].hole = job.hole;
    for (auto& v : pyr[0].hole) if (v == 64) v = 0;
    auto deepest = [](const Level& l) { // widest run of hole pixels, a cheap measure of its thickness
        int best = 0;
        for (int y = 0; y < l.h; ++y)
            for (int x = 0, n = 0; x < l.w; ++x) best = std::max(best, n = l.hole[(size_t)y * l.w + x] == 255 ? n + 1 : 0);
        return best;
    };
    while (deepest(pyr.back()) > 5 && std::min(pyr.back().w, pyr.back().h) > 28) pyr.push_back(half(pyr.back()));
    Rng rng;
    spread(pyr.back());
    std::vector<Match> coarse;
    int cw = 0, ch = 0;
    for (int l = (int)pyr.size() - 1; l >= 0; --l) {
        Level& L = pyr[l];
        Completer c(L, rng, cancel);
        if (!c.usable()) { // no intact patch to copy: a smooth fill is the best there is
            spread(L);
            coarse.clear();
            continue;
        }
        c.start(coarse.empty() ? nullptr : &coarse, cw, ch);
        if (!coarse.empty()) c.vote(false);
        const int rounds = l == (int)pyr.size() - 1 ? 14 : l ? 6 : 3;
        for (int i = 0; i < rounds; ++i) {
            if (stopped(cancel)) return;
            c.search(i ? 2 : 4);
            c.vote(i == rounds - 1);
        }
        coarse = std::move(c.nnf);
        cw = L.w;
        ch = L.h;
    }
    for (size_t i = 0; i < job.hole.size(); ++i)
        if (job.hole[i] == 255) {
            uint8_t* o = &job.px[i * 4];
            std::memcpy(o, &pyr[0].px[i * 4], 4);
            for (int c = 0; c < 3; ++c) o[c] = std::min(o[c], o[3]); // stays valid premultiplied colour
        }
}

// ------------------------------------------------------------------ editor state
void HealEdit::init(int w, int h, std::shared_ptr<std::vector<uint8_t>> pixels) {
    *this = HealEdit{};
    W = w;
    H = h;
    px = std::move(pixels);
    mask.assign((size_t)w * h, 0);
    out = *px;
}

bool HealEdit::hasMask() const { return std::any_of(mask.begin(), mask.end(), [](uint8_t v) { return v != 0; }); }

void HealEdit::compose(const HealRect& r) {
    for (int y = std::max(0, r.y0); y < std::min(H, r.y1); ++y)
        for (int x = std::max(0, r.x0); x < std::min(W, r.x1); ++x) {
            const size_t i = (size_t)y * W + x;
            const uint8_t* s = &(*px)[i * 4];
            uint8_t* o = &out[i * 4];
            if (!mask[i]) { std::memcpy(o, s, 4); continue; }
            const int tint[3] = {70, 60, 255}; // BGR
            for (int c = 0; c < 3; ++c) o[c] = (uint8_t)((s[c] + tint[c]) / 2);
            o[3] = (uint8_t)((s[3] + 255) / 2);
        }
}

HealRect HealEdit::stroke(float ax, float ay, float bx, float by, float radius, bool add) {
    radius = std::max(radius, .75f);
    HealRect r{std::max(0, (int)std::floor(std::min(ax, bx) - radius)), std::max(0, (int)std::floor(std::min(ay, by) - radius)),
               std::min(W, (int)std::ceil(std::max(ax, bx) + radius) + 1), std::min(H, (int)std::ceil(std::max(ay, by) + radius) + 1)};
    if (r.empty()) return {};
    star_ = {};
    const float dx = bx - ax, dy = by - ay, len2 = dx * dx + dy * dy;
    for (int y = r.y0; y < r.y1; ++y)
        for (int x = r.x0; x < r.x1; ++x) {
            const float px_ = x + .5f - ax, py_ = y + .5f - ay;
            const float t = len2 > 0 ? std::clamp((px_ * dx + py_ * dy) / len2, 0.f, 1.f) : 0;
            if (std::hypot(px_ - t * dx, py_ - t * dy) <= radius) mask[(size_t)y * W + x] = add ? 255 : 0;
        }
    return r;
}

HealRect HealEdit::addStar(const StarMark& s) {
    // a margin around the outline takes the soft edge with it
    const float m = std::max(2.f, s.r * .09f), reach = s.r + m;
    HealRect r{std::max(0, (int)std::floor(s.cx - reach)), std::max(0, (int)std::floor(s.cy - reach)),
               std::min(W, (int)std::ceil(s.cx + reach) + 1), std::min(H, (int)std::ceil(s.cy + reach) + 1)};
    if (r.empty()) return {};
    const std::vector<uint8_t> before = mask;
    for (int y = r.y0; y < r.y1; ++y)
        for (int x = r.x0; x < r.x1; ++x) {
            const float u = std::fabs(x + .5f - s.cx), v = std::fabs(y + .5f - s.cy);
            const bool tips = (u >= s.r * .9f && v < m) || (v >= s.r * .9f && u < m); // the box already ends them
            if (tips || starDist(u / s.r, v / s.r) * s.r > -m) mask[(size_t)y * W + x] = 255;
        }
    push(r, before, false);
    star_ = s;
    return r;
}

bool HealEdit::uncover(std::vector<uint8_t>& p, std::vector<uint8_t>& hole, const HealRect& roi) const {
    const StarMark& s = star_;
    const int w = roi.w(), h = roi.h();
    if (!s.found || s.r < 10) return false;
    const float cx = s.cx - roi.x0, cy = s.cy - roi.y0, gap = std::max(2.f, s.r * .1f);
    // the layer's strength per colour, from pairs of pixels just inside and just outside the outline
    struct Pair { const uint8_t *in, *out; };
    std::vector<Pair> pairs;
    const int K = std::clamp((int)s.r, 16, 80);
    for (int q = 0; q < 4; ++q)
        for (int k = 0; k < K; ++k) {
            const StarPoint t = starPoint(k, K);
            const float nx = t.nx, ny = t.ny, qx = q & 1 ? 1.f : -1.f, qy = q & 2 ? 1.f : -1.f;
            const float x = cx + qx * s.r * t.u, y = cy + qy * s.r * t.v;
            const int xi = (int)std::floor(x - qx * nx * gap), yi = (int)std::floor(y - qy * ny * gap);
            const int xo = (int)std::floor(x + qx * nx * gap * 1.5f), yo = (int)std::floor(y + qy * ny * gap * 1.5f);
            if (std::min({xi, yi, xo, yo}) < 0 || std::max(xi, xo) >= w || std::max(yi, yo) >= h) continue;
            pairs.push_back({&p[((size_t)yi * w + xi) * 4], &p[((size_t)yo * w + xo) * 4]});
            if (pairs.back().in[3] != 255 || pairs.back().out[3] != 255) return false;
        }
    float alpha[3];
    for (int c = 0; c < 3; ++c) {
        std::vector<float> v;
        for (auto& q : pairs) if (q.out[c] < 215) v.push_back((float)(q.in[c] - q.out[c]) / (255 - q.out[c]));
        if (v.size() < 24) return false;
        std::sort(v.begin(), v.end());
        alpha[c] = v[v.size() / 2];
        if (alpha[c] < .08f || alpha[c] > .8f || v[v.size() * 3 / 4] - v[v.size() / 4] > .3f) return false;
    }
    if (std::max({alpha[0], alpha[1], alpha[2]}) - std::min({alpha[0], alpha[1], alpha[2]}) > .25f) return false;
    auto off = [&](const uint8_t* q, int c) { return std::clamp((q[c] - 255 * alpha[c]) / (1 - alpha[c]), 0.f, 255.f); };
    std::vector<float> with, without; // typical step across the outline, before and after
    for (auto& q : pairs) {
        float a = 0, b = 0;
        for (int c = 0; c < 3; ++c) { a += std::fabs((float)q.in[c] - q.out[c]); b += std::fabs(off(q.in, c) - q.out[c]); }
        with.push_back(a);
        without.push_back(b);
    }
    std::nth_element(with.begin(), with.begin() + with.size() / 2, with.end());
    std::nth_element(without.begin(), without.begin() + without.size() / 2, without.end());
    if (without[without.size() / 2] > with[with.size() / 2] * .5f) return false;
    const float in = (1.5f + s.r * .05f) / s.r;
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const size_t i = (size_t)y * w + x;
            if (hole[i] != 255 || starDist((x + .5f - cx) / s.r, (y + .5f - cy) / s.r) < in) continue;
            for (int c = 0; c < 3; ++c) p[i * 4 + c] = (uint8_t)(off(&p[i * 4], c) + .5f);
            hole[i] = 64;
        }
    return true;
}

void HealEdit::endStroke(const HealRect& r) {
    if (!r.empty() && !mask0_.empty()) push(r, mask0_, false);
    mask0_.clear();
    mask0_.shrink_to_fit();
}

void HealEdit::push(const HealRect& r, const std::vector<uint8_t>& oldMask, bool withPixels) {
    Undo u;
    u.r = r;
    u.changed = changed;
    for (int y = r.y0; y < r.y1; ++y) {
        const size_t a = (size_t)y * W + r.x0;
        u.mask.insert(u.mask.end(), oldMask.begin() + a, oldMask.begin() + a + r.w());
        if (withPixels) u.px.insert(u.px.end(), px->begin() + a * 4, px->begin() + (a + r.w()) * 4);
    }
    undo_.push_back(std::move(u));
    if (undo_.size() > 30) undo_.erase(undo_.begin());
}

std::vector<HealJob> HealEdit::jobs() const {
    std::vector<HealJob> list;
    std::vector<uint8_t> seen((size_t)W * H, 0);
    std::vector<int> stack, area;
    for (int i0 = 0; i0 < W * H; ++i0) {
        if (!mask[i0] || seen[i0]) continue;
        HealRect b{i0 % W, i0 / W, i0 % W + 1, i0 / W + 1};
        area.clear();
        stack.assign(1, i0);
        seen[i0] = 1;
        while (!stack.empty()) {
            const int i = stack.back();
            stack.pop_back();
            area.push_back(i);
            const int x = i % W, y = i / W;
            b.add({x, y, x + 1, y + 1});
            for (int j = std::max(0, y - 1); j <= std::min(H - 1, y + 1); ++j)
                for (int k = std::max(0, x - 1); k <= std::min(W - 1, x + 1); ++k) {
                    const int n = j * W + k;
                    if (mask[n] && !seen[n]) { seen[n] = 1; stack.push_back(n); }
                }
        }
        // surroundings to copy from: generous for small marks, less for huge areas (time grows with the size)
        const int size = std::max(b.w(), b.h());
        const int m = std::max(40, size <= 400 ? size * 5 / 4 : std::max(500, size / 2));
        HealJob job;
        job.roi = {std::max(0, b.x0 - m), std::max(0, b.y0 - m), std::min(W, b.x1 + m), std::min(H, b.y1 + m)};
        const int rw = job.roi.w(), rh = job.roi.h();
        job.px.resize((size_t)rw * rh * 4);
        job.hole.resize((size_t)rw * rh);
        for (int y = 0; y < rh; ++y) {
            const size_t a = (size_t)(job.roi.y0 + y) * W + job.roi.x0;
            std::memcpy(&job.px[(size_t)y * rw * 4], &(*px)[a * 4], (size_t)rw * 4);
            for (int x = 0; x < rw; ++x) job.hole[(size_t)y * rw + x] = mask[a + x] ? 128 : 0;
        }
        for (int i : area) job.hole[(size_t)(i / W - job.roi.y0) * rw + i % W - job.roi.x0] = 255;
        // the hole of an uncovered mark is only the band along its outline (64 = new colour, still a good source)
        if (star_.found && mask[(size_t)std::clamp((int)star_.cy, 0, H - 1) * W + std::clamp((int)star_.cx, 0, W - 1)] &&
            star_.cx >= b.x0 && star_.cx < b.x1 && star_.cy >= b.y0 && star_.cy < b.y1)
            uncover(job.px, job.hole, job.roi);
        list.push_back(std::move(job));
    }
    return list;
}

HealRect HealEdit::commit(const std::vector<HealJob>& done) {
    HealRect r;
    for (auto& j : done) r.add(j.roi);
    if (r.empty()) return r;
    push(r, mask, true);
    for (auto& j : done) {
        const int rw = j.roi.w();
        for (int y = j.roi.y0; y < j.roi.y1; ++y)
            for (int x = j.roi.x0; x < j.roi.x1; ++x) {
                const size_t k = (size_t)(y - j.roi.y0) * rw + x - j.roi.x0, i = (size_t)y * W + x;
                if (j.hole[k] != 255 && j.hole[k] != 64) continue;
                std::memcpy(&(*px)[i * 4], &j.px[k * 4], 4);
                mask[i] = 0;
            }
    }
    changed = true;
    star_ = {};
    return r;
}

HealRect HealEdit::undoLast() {
    if (undo_.empty()) return {};
    Undo u = std::move(undo_.back());
    undo_.pop_back();
    star_ = {};
    const int w = u.r.w();
    for (int y = u.r.y0; y < u.r.y1; ++y) {
        const size_t a = (size_t)y * W + u.r.x0, k = (size_t)(y - u.r.y0) * w;
        std::memcpy(&mask[a], &u.mask[k], w);
        if (!u.px.empty()) std::memcpy(&(*px)[a * 4], &u.px[k * 4], (size_t)w * 4);
    }
    changed = u.changed;
    return u.r;
}

} // namespace dv
