// DeepImage Viewer — Gemini API client
// Copyright (c) DMIND <dmind114@gmail.com>. MIT License.
#include "genai.h"
#include "json.h"
#include <winhttp.h>
#include <wincrypt.h>

#ifndef DV_AI_HOST // a test build can point at a local stand-in
#define DV_AI_HOST L"generativelanguage.googleapis.com"
#define DV_AI_PORT INTERNET_DEFAULT_HTTPS_PORT
#define DV_AI_FLAGS WINHTTP_FLAG_SECURE
#endif

namespace dv::ai {

namespace {
constexpr const wchar_t* kValue = L"GoogleAiKey";
// https://ai.google.dev/gemini-api/docs/generate-content/image-generation (checked 2026-12-22)
constexpr const wchar_t* kFast = L"gemini-nano-banana-2.1";
constexpr const wchar_t* kPro = L"gemini-3-pro-image";

std::wstring loadKey() {
    BYTE buf[4096];
    DWORD sz = sizeof buf;
    if (RegGetValueW(HKEY_CURRENT_USER, kRegKey, kValue, RRF_RT_REG_BINARY, nullptr, buf, &sz) != ERROR_SUCCESS || !sz) return {};
    DATA_BLOB in{sz, buf}, out{};
    if (!CryptUnprotectData(&in, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out)) return {};
    std::wstring k((const wchar_t*)out.pbData, out.cbData / sizeof(wchar_t));
    SecureZeroMemory(out.pbData, out.cbData);
    LocalFree(out.pbData);
    return k;
}

struct Handles {
    HINTERNET s = nullptr, c = nullptr, r = nullptr;
    ~Handles() { close(); }
    void close() {
        for (HINTERNET* h : {&r, &c, &s}) { if (*h) WinHttpCloseHandle(*h); *h = nullptr; }
    }
};

std::string jsonBody(const Request& q) {
    std::string text;
    if (q.mask.empty())
        text = "Edit this image as instructed. Keep everything the instruction does not mention exactly as it is, with the same framing. "
               "Return the complete edited image.\n\nInstruction: " + q.prompt;
    else
        text = "The first image is the picture to edit. The second image is a mask of the same size: white marks the only area that may change, "
               "black must stay exactly as it is. Carry out the instruction inside the white area and blend the result with the light, perspective, "
               "texture and colours around it. Return the complete first image with the same framing and size. Do not draw the mask, an outline or a "
               "border.\n\nInstruction: " + q.prompt;
    std::string b = "{\"store\":false,\"contents\":[{\"role\":\"user\",\"parts\":[{\"text\":" + json::quote(text) + "}";
    for (const std::string* p : {&q.image, &q.mask})
        if (!p->empty()) b += ",{\"inlineData\":{\"mimeType\":\"image/png\",\"data\":\"" + json::base64(*p) + "\"}}";
    b += "]}],\"generationConfig\":{\"responseModalities\":[\"TEXT\",\"IMAGE\"],\"imageConfig\":{\"aspectRatio\":" + json::quote(q.ratio) +
         ",\"imageSize\":" + json::quote(q.size) + "}}}";
    return b;
}

// status code, 0 when the service could not be reached
DWORD post(const std::wstring& path, const std::wstring& key, const std::string& body, std::string& answer) {
    const std::wstring ua = std::wstring(L"DeepImageViewer/") + kVersion;
    std::wstring headers = L"Content-Type: application/json\r\nx-goog-api-key: " + key + L"\r\n";
    DWORD code = 0;
    // the system's automatic proxy settings first, then the WinHTTP default configuration
    for (DWORD access : {(DWORD)WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, (DWORD)WINHTTP_ACCESS_TYPE_DEFAULT_PROXY}) {
        Handles h;
        h.s = WinHttpOpen(ua.c_str(), access, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
        if (!h.s) continue;
        WinHttpSetTimeouts(h.s, 10000, 10000, 120000, 300000);
        h.c = WinHttpConnect(h.s, DV_AI_HOST, DV_AI_PORT, 0);
        h.r = h.c ? WinHttpOpenRequest(h.c, L"POST", path.c_str(), nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, DV_AI_FLAGS) : nullptr;
        if (!h.r) continue;
        // the key must not follow a redirect to another place
        DWORD never = WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
        WinHttpSetOption(h.r, WINHTTP_OPTION_REDIRECT_POLICY, &never, sizeof never);
        if (!WinHttpSendRequest(h.r, headers.c_str(), (DWORD)-1L, (LPVOID)body.data(), (DWORD)body.size(), (DWORD)body.size(), 0)) {
            const DWORD e = GetLastError();
            // try the other proxy setting only when nothing can have arrived: a second request would be paid for twice
            if (e == ERROR_WINHTTP_CANNOT_CONNECT || e == ERROR_WINHTTP_NAME_NOT_RESOLVED || e == ERROR_WINHTTP_AUTO_PROXY_SERVICE_ERROR ||
                e == ERROR_WINHTTP_UNABLE_TO_DOWNLOAD_SCRIPT) continue;
            break;
        }
        if (!WinHttpReceiveResponse(h.r, nullptr)) break;
        DWORD sz = sizeof code;
        if (!WinHttpQueryHeaders(h.r, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &code, &sz, WINHTTP_NO_HEADER_INDEX)) code = 0;
        std::vector<char> buf(1 << 16);
        for (;;) {
            DWORD n = 0;
            if (!WinHttpReadData(h.r, buf.data(), (DWORD)buf.size(), &n)) { code = 0; break; }
            if (!n) break;
            answer.append(buf.data(), n);
            if (answer.size() > (200u << 20)) { code = 0; break; }
        }
        break;
    }
    SecureZeroMemory(headers.data(), headers.size() * sizeof(wchar_t));
    return code;
}

std::wstring brief(const std::string& s) {
    std::wstring w = fromUtf8(s);
    for (auto& c : w) if (c == L'\n' || c == L'\r') c = L' ';
    if (w.size() > 160) w = w.substr(0, 160) + L"…";
    return w;
}
} // namespace

bool hasKey() { return !loadKey().empty(); }

bool saveKey(const std::wstring& key) {
    HKEY k;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, kRegKey, 0, nullptr, 0, KEY_WRITE, nullptr, &k, nullptr) != ERROR_SUCCESS) return false;
    bool ok = false;
    if (key.empty()) {
        const LSTATUS e = RegDeleteValueW(k, kValue);
        ok = e == ERROR_SUCCESS || e == ERROR_FILE_NOT_FOUND;
    } else {
        DATA_BLOB in{(DWORD)(key.size() * sizeof(wchar_t)), (BYTE*)key.data()}, out{};
        if (CryptProtectData(&in, L"DeepImage Viewer", nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out)) {
            ok = RegSetValueExW(k, kValue, 0, REG_BINARY, out.pbData, out.cbData) == ERROR_SUCCESS;
            LocalFree(out.pbData);
        }
    }
    RegCloseKey(k);
    return ok;
}

Reply edit(const Request& q) {
    Reply out;
    std::wstring key = loadKey();
    if (key.empty()) { out.err = "ai.err.key"; out.badKey = true; return out; }
    std::string answer;
    const DWORD code = post(std::wstring(L"/v1beta/models/") + (q.pro ? kPro : kFast) + L":generateContent", key, jsonBody(q), answer);
    SecureZeroMemory(key.data(), key.size() * sizeof(wchar_t));
    if (!code) { out.err = "ai.err.net"; return out; }
    json::J root;
    const bool parsed = json::parse(answer, root) && root.t == json::J::Obj;
    if (code != 200) {
        const json::J* e = parsed ? root.get("error") : nullptr;
        const std::string msg = e ? e->str("message") : std::string();
        out.detail = brief(msg);
        const bool key401 = code == 401 || code == 403 || answer.find("API_KEY_INVALID") != std::string::npos;
        out.badKey = key401;
        out.err = key401 ? "ai.err.key" : code == 429 ? "ai.err.quota" : code == 404 ? "ai.err.model" : code >= 500 ? "ai.err.busy" : "ai.err.request";
        return out;
    }
    std::string said, why;
    if (parsed) {
        if (auto* f = root.get("promptFeedback")) why = f->str("blockReason");
        const json::J* cs = root.get("candidates");
        if (cs && cs->t == json::J::Arr)
            for (auto& c : cs->a) {
                if (why.empty()) why = c.str("finishReason");
                const json::J* content = c.get("content");
                const json::J* parts = content ? content->get("parts") : nullptr;
                if (!parts || parts->t != json::J::Arr) continue;
                for (auto& p : parts->a) {
                    if (json::num(p, "thought")) continue; // sketches made on the way
                    if (auto* d = p.get("inlineData")) out.image = json::unbase64(d->str("data"));
                    else said += p.str("text");
                }
            }
    }
    if (out.image.empty()) {
        const bool refused = why.find("SAFETY") != std::string::npos || why.find("PROHIBITED") != std::string::npos || why.find("BLOCK") != std::string::npos ||
                             why.find("RECITATION") != std::string::npos || why == "SPII";
        out.err = refused ? "ai.err.refused" : "ai.err.noimage";
        out.detail = brief(said);
    }
    return out;
}

} // namespace dv::ai
