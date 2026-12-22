// DeepImage Viewer — what is sent for an AI edit and how the answer goes back into the picture
// Copyright (c) DMIND <dmind114@gmail.com>. MIT License.
//
// Plain C++ (no Windows API), tested by tests/selecttest.cpp. The service gets a frame around the selection in one of
// the aspect ratios it can draw. The frame may stick out of the picture: border pixels are repeated there.
#pragma once
#include "select.h"
#include <string>

namespace dv {

struct AiFrame {
    int x = 0, y = 0, w = 0, h = 0; // picture pixels; may reach outside the picture
    std::string ratio;              // "16:9"
};

AiFrame aiFrame(int W, int H, const SelRect& box, bool whole);

// opaque BGRA of the frame scaled to ow x oh (transparent parts on white)
std::vector<uint8_t> aiCut(const PixelView& p, const AiFrame& f, int ow, int oh);
// the selection inside the frame as a black and white picture (BGRA)
std::vector<uint8_t> aiCutMask(const Mask& m, int W, int H, const AiFrame& f, int ow, int oh);

// puts the answer (opaque BGRA, exactly f.w x f.h) into px where the mask is set (null: everywhere).
// Services tend to shift the colours a little: the unselected surroundings show by how much, and that is taken back.
void aiMerge(std::vector<uint8_t>& px, int W, int H, const AiFrame& f, const std::vector<uint8_t>& answer, const Mask* mask);

} // namespace dv
