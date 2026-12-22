// DeepImage Viewer — picture edits by prompt through Google's Gemini API, with the user's own API key
// Copyright (c) DMIND <dmind114@gmail.com>. MIT License.
//
// Nothing is sent until the user presses "create". The key is kept in the registry, encrypted for this Windows
// account (DPAPI), and goes to generativelanguage.googleapis.com only, as a request header.
#pragma once
#include "common.h"

namespace dv::ai {

bool hasKey();
bool saveKey(const std::wstring& key); // empty: forget it

struct Request {
    std::string prompt;   // UTF-8, as typed
    std::string image;    // PNG
    std::string mask;     // PNG, white = may change; empty: the whole picture
    std::string ratio;    // "4:3"
    std::string size;     // "1K", "2K", "4K"
    bool pro = false;     // the slower, better model
};
struct Reply {
    std::string image;    // encoded picture; empty when it failed
    std::string err;      // i18n key
    std::wstring detail;  // the service's own words, when they help
    bool badKey = false;
};
Reply edit(const Request& r); // worker thread; takes up to a few minutes

} // namespace dv::ai
