// DeepImage Viewer — pixel selections (marquee, lasso, brush, wand, quick selection)
// Copyright (c) DMIND <dmind114@gmail.com>. MIT License.
//
// Plain C++ (no Windows API), tested by tests/selecttest.cpp. A selection is one byte per picture pixel:
// 0 = outside, 255 = inside, values between belong to soft edges.
#pragma once
#include <cstdint>
#include <memory>
#include <vector>

namespace dv {

struct SelRect {
    int x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    bool empty() const { return x1 <= x0 || y1 <= y0; }
    int w() const { return x1 - x0; }
    int h() const { return y1 - y0; }
};
struct SelPt { float x, y; };

// BGRA pixels owned by someone else
struct PixelView {
    const uint8_t* px = nullptr;
    int W = 0, H = 0;
    size_t stride = 0;
    const uint8_t* at(int x, int y) const { return px + (size_t)y * stride + (size_t)x * 4; }
};

enum class SelOp { Replace, Add, Subtract };

using Mask = std::vector<uint8_t>;

// shapes and colour based areas; each returns a W*H mask
Mask maskRect(int W, int H, float ax, float ay, float bx, float by);
Mask maskEllipse(int W, int H, float ax, float ay, float bx, float by);
Mask maskPolygon(int W, int H, const std::vector<SelPt>& pts);
Mask maskWand(const PixelView& p, int x, int y, int tolerance, bool contiguous);
void paintCapsule(Mask& m, int W, int H, float ax, float ay, float bx, float by, float r); // adds a round brush stroke
void featherMask(Mask& m, int W, int H, float radius);

// Quick selection: a brush that spreads into the neighbourhood that looks like what was painted
class QuickSelect {
public:
    void begin(int W, int H);
    void stroke(const PixelView& p, float ax, float ay, float bx, float by, float r);
    const Mask& area() const { return area_; }
private:
    int W_ = 0, H_ = 0;
    Mask area_;
    std::vector<float> hist_;
};

class Selection {
public:
    int W = 0, H = 0;
    std::shared_ptr<const Mask> mask; // never changed in place: copies of a Selection are cheap
    SelRect box;                      // bounds of everything that is not 0
    uint32_t ver = 0;                 // changes with the mask

    bool any() const { return mask && !box.empty(); }
    void clear();
    void set(int w, int h, Mask m);
    void apply(const Selection& base, const Mask& area, SelOp op); // this = base op area
    void invert(int w, int h);        // nothing selected -> everything
    double coverage() const;          // selected share of the picture, 0..1
    // the picture was turned / mirrored: rot 0/90/180/270 clockwise after the mirroring
    void orient(int rot, bool mirrorX, bool mirrorY);
    void crop(int x, int y, int w, int h);

    // closed outlines along the pixel edges (>= 50 % selected). `limit` caps the number of corners:
    // very ragged areas are traced on a coarser grid instead
    std::vector<std::vector<SelPt>> outline(size_t limit = 200000) const;
};

} // namespace dv
