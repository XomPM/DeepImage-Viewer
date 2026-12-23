// DeepImage Viewer — frames for AI edits
// Copyright (c) DMIND <dmind114@gmail.com>. MIT License.
#include "aiimage.h"
#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace dv {

AiFrame aiFrame(int W, int H, const SelRect& box, bool whole) {
    SelRect b{0, 0, W, H};
    if (!whole && !box.empty()) {
        // enough surroundings for the new content to fit in
        const int pad = std::max(48, std::max(box.w(), box.h()) / 2);
        b = {box.x0 - pad, box.y0 - pad, box.x1 + pad, box.y1 + pad};
        // small areas: at least 512 pixels, so the frame shows what the picture is about
        const int gx = std::max(0, 512 - b.w()), gy = std::max(0, 512 - b.h());
        b.x0 -= gx / 2; b.x1 += gx - gx / 2;
        b.y0 -= gy / 2; b.y1 += gy - gy / 2;
        // stay inside the picture while the selection is still covered
        b.x0 = std::max(0, b.x0); b.x1 = std::min(W, b.x1);
        b.y0 = std::max(0, b.y0); b.y1 = std::min(H, b.y1);
    }
    static const int ratios[][2] = {{1, 1}, {3, 2}, {2, 3}, {4, 3}, {3, 4}, {5, 4}, {4, 5}, {16, 9}, {9, 16}, {21, 9}};
    AiFrame best;
    double bestArea = 0;
    for (auto& r : ratios) {
        // smallest frame of this shape that holds the box
        const double k = std::max((double)b.w() / r[0], (double)b.h() / r[1]);
        const int w = std::max(1, (int)std::ceil(k * r[0] - 1e-6)), h = std::max(1, (int)std::ceil(k * r[1] - 1e-6));
        const double a = (double)w * h;
        if (best.w && a >= bestArea * .999) continue;
        bestArea = a;
        best.w = w;
        best.h = h;
        best.ratio = std::to_string(r[0]) + ":" + std::to_string(r[1]);
    }
    auto place = [](int lo, int hi, int size, int limit) {
        int p = lo - (size - (hi - lo)) / 2;
        if (size <= limit) p = std::clamp(p, 0, limit - size); // inside the picture where it fits
        else p = (limit - size) / 2;
        return p;
    };
    best.x = place(b.x0, b.x1, best.w, W);
    best.y = place(b.y0, b.y1, best.h, H);
    return best;
}

namespace {
// average of the frame area behind each output pixel (or the nearest pixels when enlarging)
template <class Get>
void resample(const AiFrame& f, int ow, int oh, int channels, Get get, std::vector<float>& out) {
    out.assign((size_t)ow * oh * channels, 0.f);
    std::vector<float> c((size_t)channels);
    for (int y = 0; y < oh; ++y) {
        const double sy0 = (double)y * f.h / oh, sy1 = (double)(y + 1) * f.h / oh;
        const int ya = (int)sy0, yb = std::max(ya + 1, (int)std::ceil(sy1 - 1e-9));
        for (int x = 0; x < ow; ++x) {
            const double sx0 = (double)x * f.w / ow, sx1 = (double)(x + 1) * f.w / ow;
            const int xa = (int)sx0, xb = std::max(xa + 1, (int)std::ceil(sx1 - 1e-9));
            double sum = 0;
            float* o = &out[((size_t)y * ow + x) * channels];
            for (int v = ya; v < yb; ++v) {
                const double wy = std::min(sy1, v + 1.) - std::max(sy0, (double)v);
                for (int u = xa; u < xb; ++u) {
                    const double w = wy * (std::min(sx1, u + 1.) - std::max(sx0, (double)u));
                    if (w <= 0) continue;
                    get(f.x + u, f.y + v, c.data());
                    for (int k = 0; k < channels; ++k) o[k] += (float)(w * c[k]);
                    sum += w;
                }
            }
            if (sum > 0) for (int k = 0; k < channels; ++k) o[k] /= (float)sum;
        }
    }
}
uint8_t to8(float v) { return (uint8_t)std::clamp((int)std::lround(v), 0, 255); }
} // namespace

std::vector<uint8_t> aiCut(const PixelView& p, const AiFrame& f, int ow, int oh) {
    std::vector<float> t;
    resample(f, ow, oh, 3, [&](int x, int y, float* c) {
        const uint8_t* q = p.at(std::clamp(x, 0, p.W - 1), std::clamp(y, 0, p.H - 1));
        for (int k = 0; k < 3; ++k) c[k] = (float)q[k] + (255 - q[3]); // premultiplied over white
    }, t);
    std::vector<uint8_t> out((size_t)ow * oh * 4);
    for (size_t i = 0; i < (size_t)ow * oh; ++i) {
        for (int k = 0; k < 3; ++k) out[i * 4 + k] = to8(t[i * 3 + k]);
        out[i * 4 + 3] = 255;
    }
    return out;
}

std::vector<uint8_t> aiCutMask(const Mask& m, int W, int H, const AiFrame& f, int ow, int oh) {
    std::vector<float> t;
    resample(f, ow, oh, 1, [&](int x, int y, float* c) { c[0] = x < 0 || y < 0 || x >= W || y >= H ? 0.f : (float)m[(size_t)y * W + x]; }, t);
    std::vector<uint8_t> out((size_t)ow * oh * 4, 255);
    for (size_t i = 0; i < t.size(); ++i) for (int k = 0; k < 3; ++k) out[i * 4 + k] = t[i] >= 128 ? 255 : 0;
    return out;
}

void aiMerge(std::vector<uint8_t>& px, int W, int H, const AiFrame& f, const std::vector<uint8_t>& a, const Mask* mask) {
    if (px.size() != (size_t)W * H * 4 || a.size() != (size_t)f.w * f.h * 4 || (mask && mask->size() != (size_t)W * H)) return;
    const int x0 = std::max(0, f.x), x1 = std::min(W, f.x + f.w), y0 = std::max(0, f.y), y1 = std::min(H, f.y + f.h);
    int shift[3] = {0, 0, 0};
    if (mask) {
        std::vector<uint32_t> hist[3];
        for (auto& h : hist) h.assign(511, 0);
        uint32_t n = 0;
        for (int y = y0; y < y1; ++y)
            for (int x = x0; x < x1; ++x) {
                const uint8_t* q = &px[((size_t)y * W + x) * 4];
                if ((*mask)[(size_t)y * W + x] || q[3] != 255) continue;
                const uint8_t* s = &a[((size_t)(y - f.y) * f.w + (x - f.x)) * 4];
                for (int k = 0; k < 3; ++k) ++hist[k][255 + q[k] - s[k]];
                ++n;
            }
        if (n >= 256)
            for (int k = 0; k < 3; ++k) {
                uint32_t c = 0;
                int i = 0;
                while (i < 510 && (c += hist[k][i]) * 2 < n) ++i;
                // a big difference is new content, not a colour cast
                if (std::abs(i - 255) <= 24) shift[k] = i - 255;
            }
    }
    for (int y = y0; y < y1; ++y)
        for (int x = x0; x < x1; ++x) {
            const int m = mask ? (*mask)[(size_t)y * W + x] : 255;
            if (!m) continue;
            uint8_t* q = &px[((size_t)y * W + x) * 4];
            const uint8_t* s = &a[((size_t)(y - f.y) * f.w + (x - f.x)) * 4];
            for (int k = 0; k < 4; ++k) {
                const int v = k < 3 ? std::clamp(s[k] + shift[k], 0, 255) : 255;
                q[k] = (uint8_t)((q[k] * (255 - m) + v * m + 127) / 255);
            }
        }
}

} // namespace dv
