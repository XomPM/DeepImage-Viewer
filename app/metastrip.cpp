// DeepImage Viewer — hidden information in picture files
// Copyright (c) DMIND <dmind114@gmail.com>. MIT License.
#include "metastrip.h"
#include <algorithm>
#include <cstring>
#include <string>

namespace dv {
namespace {

using Bytes = std::vector<uint8_t>;

bool starts(const uint8_t* p, size_t n, const char* s, size_t len) { return n >= len && !std::memcmp(p, s, len); }
bool contains(const uint8_t* p, size_t n, const char* s) {
    const size_t l = std::strlen(s);
    return std::search(p, p + n, s, s + l) != p + n;
}
void append(Bytes& out, const uint8_t* p, size_t n) { out.insert(out.end(), p, p + n); }

// Walks the file; found collects the kinds, out (optional) receives the picture without them.
bool jpeg(const Bytes& f, unsigned& found, Bytes* out) {
    const size_t n = f.size();
    if (n < 4 || f[0] != 0xFF || f[1] != 0xD8) return false;
    if (out) append(*out, f.data(), 2);
    size_t i = 2;
    while (i + 1 < n) {
        if (f[i] != 0xFF) return false;
        while (i + 1 < n && f[i + 1] == 0xFF) ++i; // fill bytes
        if (i + 1 >= n) return false;
        const uint8_t m = f[i + 1];
        if (m == 0xD9) {
            if (out) append(*out, &f[i], 2);
            if (i + 2 < n) found |= kMetaOther; // further pictures or data behind the end
            return true;
        }
        if (i + 4 > n) return false;
        const size_t len = (size_t)f[i + 2] << 8 | f[i + 3];
        if (len < 2 || i + 2 + len > n) return false;
        const uint8_t* d = &f[i] + 4;
        const size_t dn = len - 2;
        bool keep = true;
        if (m == 0xFE) { keep = false; found |= kMetaPrompt; }
        else if (m >= 0xE0 && m <= 0xEF) {
            keep = (m == 0xE0 && starts(d, dn, "JFIF\0", 5)) || (m == 0xE2 && starts(d, dn, "ICC_PROFILE\0", 12)) || (m == 0xEE && starts(d, dn, "Adobe", 5));
            if (keep) {}
            else if (m == 0xE1 && starts(d, dn, "Exif\0", 5)) found |= kMetaExif;
            else if (m == 0xE1 && starts(d, dn, "http://ns.adobe.com/", 20)) found |= kMetaXmp;
            else if (m == 0xEB && contains(d, dn, "jumb")) found |= kMetaC2pa;
            else if (m == 0xED) found |= kMetaIptc;
            else found |= kMetaOther;
        }
        if (keep && out) append(*out, &f[i], 2 + len);
        i += 2 + len;
        if (m == 0xDA) { // compressed data up to the next real marker
            const size_t a = i;
            while (i + 1 < n && !(f[i] == 0xFF && f[i + 1] != 0 && f[i + 1] != 0xFF && !(f[i + 1] >= 0xD0 && f[i + 1] <= 0xD7))) ++i;
            if (i + 1 >= n) return false;
            if (out) append(*out, &f[a], i - a);
        }
    }
    return false;
}

bool png(const Bytes& f, unsigned& found, Bytes* out) {
    static const uint8_t sig[8] = {0x89, 'P', 'N', 'G', 13, 10, 26, 10};
    static const char* const keep[] = {"IHDR", "PLTE", "IDAT", "IEND", "tRNS", "gAMA", "cHRM", "sRGB", "iCCP", "sBIT", "bKGD",
                                       "pHYs", "hIST", "acTL", "fcTL", "fdAT", "cICP", "mDCV", "cLLI"};
    const size_t n = f.size();
    if (n < 8 || std::memcmp(f.data(), sig, 8)) return false;
    if (out) append(*out, f.data(), 8);
    for (size_t i = 8; i + 12 <= n;) {
        const size_t len = (size_t)f[i] << 24 | (size_t)f[i + 1] << 16 | (size_t)f[i + 2] << 8 | f[i + 3];
        if (len > n - i - 12) return false;
        const std::string t((const char*)&f[i + 4], 4);
        const uint8_t* d = f.data() + i + 8;
        if (std::any_of(std::begin(keep), std::end(keep), [&](const char* k) { return t == k; })) {
            if (out) append(*out, &f[i], len + 12);
        } else if (t == "eXIf") found |= kMetaExif;
        else if (t == "caBX") found |= kMetaC2pa;
        else if (t == "tEXt" || t == "zTXt" || t == "iTXt")
            found |= starts(d, len, "XML:com.adobe.xmp", 17) ? kMetaXmp : starts(d, len, "Raw profile type", 16) ? kMetaExif : kMetaPrompt;
        else found |= kMetaOther;
        i += len + 12;
        if (t == "IEND") {
            if (i < n) found |= kMetaOther;
            return true;
        }
    }
    return false;
}

bool webp(const Bytes& f, unsigned& found, Bytes* out) {
    static const char* const keep[] = {"VP8 ", "VP8L", "VP8X", "ANIM", "ANMF", "ALPH", "ICCP"};
    if (f.size() < 20 || std::memcmp(f.data(), "RIFF", 4) || std::memcmp(&f[8], "WEBP", 4)) return false;
    auto le = [](const uint8_t* p) { return (size_t)p[0] | (size_t)p[1] << 8 | (size_t)p[2] << 16 | (size_t)p[3] << 24; };
    const size_t end = le(&f[4]) + 8;
    if (end > f.size() + 1) return false; // some writers leave the last padding byte out
    const size_t n = std::min(end, f.size());
    if (f.size() > end) found |= kMetaOther;
    if (out) append(*out, f.data(), 12);
    bool picture = false;
    for (size_t i = 12; i + 8 <= n;) {
        const size_t len = le(&f[i + 4]);
        if (len > n - i - 8) return false;
        const std::string t((const char*)&f[i], 4);
        if (std::any_of(std::begin(keep), std::end(keep), [&](const char* k) { return t == k; })) {
            picture |= t[0] == 'V' || t == "ANMF";
            if (out) {
                const size_t at = out->size();
                append(*out, &f[i], len + 8);
                if (len & 1) out->push_back(0);
                if (t == "VP8X" && len) (*out)[at + 8] &= (uint8_t)~0x0C; // no EXIF, no XMP
            }
        } else if (t == "EXIF") found |= kMetaExif;
        else if (t == "XMP ") found |= kMetaXmp;
        else if (t == "C2PA") found |= kMetaC2pa;
        else found |= kMetaOther;
        i += 8 + len + (len & 1);
    }
    if (out && picture) {
        const size_t size = out->size() - 8;
        for (int k = 0; k < 4; ++k) (*out)[4 + k] = (uint8_t)(size >> (8 * k));
    }
    return picture;
}

} // namespace

unsigned metaScan(const Bytes& f) {
    unsigned k = 0;
    if (jpeg(f, k, nullptr)) return k;
    k = 0;
    if (png(f, k, nullptr)) return k;
    k = 0;
    if (webp(f, k, nullptr)) return k;
    k = 0;
    const uint8_t* p = f.data();
    const size_t n = f.size();
    if (contains(p, n, "<x:xmpmeta") || contains(p, n, "W5M0MpCehiHzreSzNTczkc9d")) k |= kMetaXmp;
    if (contains(p, n, "Exif") || contains(p, n, "EXIF")) k |= kMetaExif;
    if (contains(p, n, "c2pa")) k |= kMetaC2pa;
    return k;
}

bool metaStrip(const Bytes& f, Bytes& out) {
    unsigned k = 0;
    for (auto* fn : {jpeg, png, webp}) {
        out.clear();
        out.reserve(f.size());
        if (fn(f, k, &out)) return true;
    }
    out.clear();
    return false;
}

} // namespace dv
