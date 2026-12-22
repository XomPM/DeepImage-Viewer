// DeepImage Viewer — hidden information in picture files: what is there, and a copy without it
// Copyright (c) DMIND <dmind114@gmail.com>. MIT License.
//
// Plain C++ (no Windows API), tested by tests/metatest.cpp. Works on the file's own structure (JPEG segments,
// PNG and WebP chunks); the compressed picture data is copied as it is. This is about information stored next to
// the picture: a watermark inside the pixel values (SynthID and the like) is not found and not removed.
#pragma once
#include <cstdint>
#include <vector>

namespace dv {

enum MetaKind : unsigned {
    kMetaExif = 1,     // camera, time, place
    kMetaXmp = 2,      // XMP packets
    kMetaPrompt = 4,   // text fields: generation prompt, workflow, comments
    kMetaC2pa = 8,     // Content Credentials
    kMetaIptc = 16,    // IPTC / Photoshop blocks
    kMetaOther = 32,   // anything else that is not needed to show the picture
};

// Kinds present in the file (0 = none found). JPEG, PNG and WebP are read exactly, other formats by signature.
unsigned metaScan(const std::vector<uint8_t>& file);

// Removes everything that is not needed to show the picture; colour profiles stay.
// Returns false, leaving out empty, when the file is not a JPEG, PNG or WebP that can be followed to its end.
bool metaStrip(const std::vector<uint8_t>& file, std::vector<uint8_t>& out);

} // namespace dv
