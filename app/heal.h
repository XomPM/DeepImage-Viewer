// DeepImage Viewer — mark removal: finds a star mark, fills painted areas from their surroundings
// Copyright (c) DMIND <dmind114@gmail.com>. MIT License.
//
// Plain C++ (no Windows API) so the pixel pipeline can be tested on its own (tests/healtest.cpp).
//   findStar : four-point star, brighter than its surroundings, at any size and place
//   uncover  : such a mark is an even, see-through layer of white; the layer is taken off where that explains the
//              picture, so only a thin band along the outline has to be made up
//   healFill : multi-scale patch-based completion; new pixels are copies of nearby picture content
// Only visible marks are handled. Watermarks hidden in the pixel values (SynthID and the like) are not touched.
#pragma once
#include <atomic>
#include <cstdint>
#include <memory>
#include <vector>

namespace dv {

struct HealRect {
    int x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    bool empty() const { return x1 <= x0 || y1 <= y0; }
    int w() const { return x1 - x0; }
    int h() const { return y1 - y0; }
    void add(const HealRect& o);
};

struct StarMark {
    bool found = false;
    float cx = 0, cy = 0, r = 0; // centre and tip distance in picture pixels
    float score = 0;
};

// px: premultiplied BGRA, W*H*4
StarMark findStar(const uint8_t* px, int W, int H, const std::atomic<bool>* cancel = nullptr);

// One connected painted area cut out of the picture with enough surroundings to copy from.
struct HealJob {
    HealRect roi;
    std::vector<uint8_t> px;   // roi pixels, premultiplied BGRA; the hole is filled in place
    std::vector<uint8_t> hole; // 255 = fill, 128 = belongs to another area (never copied from), 64 = already restored
};
void healFill(HealJob& job, const std::atomic<bool>* cancel = nullptr);

class HealEdit {
public:
    int W = 0, H = 0;
    std::shared_ptr<std::vector<uint8_t>> px; // working picture, premultiplied BGRA
    std::vector<uint8_t> mask;                // painted area, 0 or 255
    std::vector<uint8_t> out;                 // preview: the picture with the painted area tinted
    bool changed = false;                     // something has been filled

    void init(int w, int h, std::shared_ptr<std::vector<uint8_t>> pixels);
    bool hasMask() const;
    void compose(const HealRect& r);
    void composeAll() { compose({0, 0, W, H}); }
    void beginStroke() { mask0_ = mask; }
    void endStroke(const HealRect& r);
    HealRect stroke(float ax, float ay, float bx, float by, float radius, bool add);
    HealRect addStar(const StarMark& s); // paints the mark; it is uncovered rather than filled while the area is left as is

    std::vector<HealJob> jobs() const;                // the painted areas, ready for healFill
    HealRect commit(const std::vector<HealJob>& done); // takes the filled areas over and clears the mask
    HealRect undoLast();                               // returns what changed
    bool canUndo() const { return !undo_.empty(); }

private:
    struct Undo {
        HealRect r;
        std::vector<uint8_t> mask, px; // px is empty for mask-only steps
        bool changed = false;
    };
    void push(const HealRect& r, const std::vector<uint8_t>& oldMask, bool withPixels);
    bool uncover(std::vector<uint8_t>& roiPx, std::vector<uint8_t>& hole, const HealRect& roi) const;
    StarMark star_;
    std::vector<Undo> undo_;
    std::vector<uint8_t> mask0_;
};

} // namespace dv
