// DeepImage Viewer — prompt card for AI edits, the user's API key
// Copyright (c) DMIND <dmind114@gmail.com>. MIT License.
#include "app.h"
#include "genai.h"
#include "i18n.h"
#include "settings.h"
#include <shellapi.h>
#include <shlwapi.h>
#include <thread>

namespace dv {

namespace {
WNDPROC g_fieldProc = nullptr;
LRESULT CALLBACK fieldProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_KEYDOWN && (w == VK_RETURN || w == VK_ESCAPE)) {
        PostMessageW(GetParent(h), WM_APP_FIELD, w == VK_RETURN, (LPARAM)h);
        return 0;
    }
    if (m == WM_CHAR && (w == VK_RETURN || w == VK_ESCAPE || w == VK_TAB)) return 0; // no beep
    return CallWindowProcW(g_fieldProc, h, m, w, l);
}

std::string png(const std::vector<uint8_t>& px, UINT w, UINT h) {
    std::string out;
    ComPtr<IWICBitmap> b = makeBitmap(px, w, h);
    ComPtr<IStream> st;
    ComPtr<IWICBitmapEncoder> enc;
    ComPtr<IWICBitmapFrameEncode> fr;
    WICPixelFormatGUID fmt = GUID_WICPixelFormat24bppBGR;
    if (!b || FAILED(CreateStreamOnHGlobal(nullptr, TRUE, &st)) || FAILED(G.wic->CreateEncoder(GUID_ContainerFormatPng, nullptr, &enc)) ||
        FAILED(enc->Initialize(st.Get(), WICBitmapEncoderNoCache)) || FAILED(enc->CreateNewFrame(&fr, nullptr)) || FAILED(fr->Initialize(nullptr)) ||
        FAILED(fr->SetSize(w, h)) || FAILED(fr->SetPixelFormat(&fmt)) || FAILED(fr->WriteSource(b.Get(), nullptr)) || FAILED(fr->Commit()) || FAILED(enc->Commit()))
        return out;
    STATSTG s{};
    if (FAILED(st->Stat(&s, STATFLAG_NONAME))) return out;
    out.resize((size_t)s.cbSize.QuadPart);
    st->Seek({}, STREAM_SEEK_SET, nullptr);
    ULONG got = 0;
    if (FAILED(st->Read(out.data(), (ULONG)out.size(), &got)) || got != out.size()) out.clear();
    return out;
}

// the answer as opaque BGRA of exactly w x h
std::vector<uint8_t> decodeTo(const std::string& data, UINT w, UINT h) {
    std::vector<uint8_t> px;
    ComPtr<IWICImagingFactory> f;
    ComPtr<IStream> st;
    ComPtr<IWICBitmapDecoder> dec;
    ComPtr<IWICBitmapFrameDecode> fr;
    ComPtr<IWICFormatConverter> cv;
    ComPtr<IWICBitmapScaler> sc;
    const uint64_t n = (uint64_t)w * h * 4;
    if (n > UINT_MAX || FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&f)))) return px;
    st.Attach(SHCreateMemStream((const BYTE*)data.data(), (UINT)data.size()));
    if (!st || FAILED(f->CreateDecoderFromStream(st.Get(), nullptr, WICDecodeMetadataCacheOnDemand, &dec)) || FAILED(dec->GetFrame(0, &fr)) ||
        FAILED(f->CreateFormatConverter(&cv)) ||
        FAILED(cv->Initialize(fr.Get(), GUID_WICPixelFormat32bppBGRA, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom)) ||
        FAILED(f->CreateBitmapScaler(&sc)) || FAILED(sc->Initialize(cv.Get(), w, h, WICBitmapInterpolationModeFant)))
        return px;
    px.resize((size_t)n);
    if (FAILED(sc->CopyPixels(nullptr, w * 4, (UINT)n, px.data()))) px.clear();
    return px;
}
} // namespace

// ------------------------------------------------------------------ a real edit control (Korean IME) inside our own UI
void TextField::open(HWND parent, const std::wstring& text, bool password, int limit) {
    close();
    SetWindowLongPtrW(parent, GWL_STYLE, GetWindowLongPtrW(parent, GWL_STYLE) | WS_CLIPCHILDREN); // the swap chain must not paint over it
    font = CreateFontW(-(int)std::lround(14 * G.scale), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                       CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Malgun Gothic");
    hwnd = CreateWindowExW(0, L"EDIT", text.c_str(), WS_CHILD | ES_AUTOHSCROLL | (password ? ES_PASSWORD : 0), 0, 0, 10, 10, parent, nullptr, GetModuleHandleW(nullptr), nullptr);
    SendMessageW(hwnd, WM_SETFONT, (WPARAM)font, TRUE);
    SendMessageW(hwnd, EM_SETLIMITTEXT, limit, 0);
    SendMessageW(hwnd, EM_SETSEL, text.size(), text.size());
    g_fieldProc = (WNDPROC)SetWindowLongPtrW(hwnd, GWLP_WNDPROC, (LONG_PTR)fieldProc);
    brush = CreateSolidBrush(A.renameBack());
    rect = {};
}

void TextField::place(const D2D1_RECT_F& r) {
    if (!hwnd || (!memcmp(&r, &rect, sizeof r) && IsWindowVisible(hwnd))) return;
    const bool first = !IsWindowVisible(hwnd);
    rect = r;
    const float s = G.scale;
    SetWindowPos(hwnd, HWND_TOP, (int)std::lround(r.left * s), (int)std::lround(r.top * s), (int)std::lround(rw(r) * s), (int)std::lround(rh(r) * s), SWP_SHOWWINDOW | SWP_NOACTIVATE);
    if (!first) return;
    const int n = GetWindowTextLengthW(hwnd); // it was tiny until now: scroll back to the start of the text
    SendMessageW(hwnd, EM_SETSEL, 0, 0);
    SendMessageW(hwnd, EM_SCROLLCARET, 0, 0);
    SendMessageW(hwnd, EM_SETSEL, n, n);
    SetFocus(hwnd);
}

void TextField::hide() {
    if (!hwnd || !IsWindowVisible(hwnd)) return;
    if (GetFocus() == hwnd) SetFocus(GetParent(hwnd));
    ShowWindow(hwnd, SW_HIDE);
}

void TextField::close() {
    if (!hwnd) return;
    HWND h = hwnd;
    hwnd = nullptr;
    if (GetFocus() == h) SetFocus(GetParent(h));
    DestroyWindow(h);
    DeleteObject(font);
    DeleteObject(brush);
    font = nullptr;
    brush = nullptr;
}

std::wstring TextField::text() const {
    if (!hwnd) return {};
    std::wstring t(GetWindowTextLengthW(hwnd), 0);
    GetWindowTextW(hwnd, t.data(), (int)t.size() + 1);
    const size_t a = t.find_first_not_of(L" \t\r\n"), b = t.find_last_not_of(L" \t\r\n");
    return a == std::wstring::npos ? L"" : t.substr(a, b - a + 1);
}

// ------------------------------------------------------------------ the card
void App::openAi() {
    if (mode != Mode::Image || !doc.loaded() || pixelsBusy()) return;
    if (!editMode) toggleEdit(1);
    if (!editMode) return;
    if (panel != EditPanel::None) { panel = EditPanel::None; adj = Adjust{}; fxActive = false; }
    railMenu = -1;
    if (noting) setTool(Tool::Hand);
    if (aiOpen) { closeAi(); return; }
    aiOpen = true;
    aiResult.Reset();
    aiField.open(hwnd, aiPrompt, false, 2000);
    if (!ai::hasKey()) openAiKey();
    requestPaint();
}

// nothing has been changed since the last answer
bool App::aiFresh() { return aiResult && !doc.img.frames.empty() && doc.img.frames[0] == aiResult && !markup.canUndo(); }

void App::closeAi() {
    if (!aiOpen) return;
    aiPrompt = aiField.text();
    aiField.close();
    aiOpen = false;
    aiResult.Reset();
    if (jobBusy == 2) cancelJob();
    requestPaint();
}

void App::openAiKey() {
    if (modal.kind) return;
    modal = Modal{};
    modal.kind = 7;
    modal.title = T("ai.key.title");
    keyField.open(hwnd, L"", true, 300);
    requestPaint();
}

void App::saveAiKey() {
    if (modal.kind != 7) return;
    std::wstring k = keyField.text();
    const bool plain = !k.empty() && std::all_of(k.begin(), k.end(), [](wchar_t c) { return c > 32 && c < 127; }); // it becomes a request header
    if (!plain) { toast(T("ai.key.bad"), true); return; }
    const bool ok = ai::saveKey(k);
    SecureZeroMemory(k.data(), k.size() * sizeof(wchar_t));
    closeModal();
    toast(T(ok ? "ai.key.saved" : "save.failed"), !ok);
}

// a mail to the developer about an answer that should not have been made (Store policy 11.16)
void App::reportAi() {
    std::wstring url = L"mailto:dmind114@gmail.com?subject=";
    auto add = [&url](const wchar_t* text) {
        for (unsigned char c : toUtf8(text)) {
            wchar_t b[4];
            swprintf(b, 4, L"%%%02X", c);
            url += b;
        }
    };
    add(T("ai.report.subject"));
    url += L"&body=";
    add(T("ai.report.body"));
    if ((INT_PTR)ShellExecuteW(hwnd, L"open", url.c_str(), nullptr, nullptr, SW_SHOWNORMAL) <= 32) toast(T("ai.report.fail"), true);
}

void App::runAi(bool again) {
    if (!aiOpen || pixelsBusy() || panel != EditPanel::None || modal.kind || !doc.loaded()) return;
    SetFocus(hwnd); // finishes a Korean syllable that is still being typed
    aiPrompt = aiField.text();
    if (aiPrompt.empty()) { toast(T("ai.empty"), true); SetFocus(aiField.hwnd); return; }
    if (!ai::hasKey()) { openAiKey(); return; }
    if (again && aiFresh()) undoStep(); // another try starts from the same picture
    aiResult.Reset();
    bakeOrientationIntoImage(); // the service sees the picture the right way up
    auto px = std::make_shared<std::vector<uint8_t>>();
    UINT w = 0, h = 0;
    if (!readPixels(doc.img.frames[0].Get(), *px, w, h)) { toast(T("sel.failed"), true); return; }
    const bool part = sel.any();
    const AiFrame f = aiFrame((int)w, (int)h, sel.box, !part);
    // soft enough that no seam shows
    auto mask = part ? std::make_shared<Mask>(softMask(std::clamp(std::max(f.w, f.h) / 400.f, 1.5f, 8.f))) : nullptr;
    const int edge = std::max(f.w, f.h);
    ai::Request q;
    q.prompt = toUtf8(aiPrompt);
    q.pro = S.aiPro;
    q.ratio = f.ratio;
    q.size = edge <= 1300 ? "1K" : edge <= 2600 || !S.aiPro ? "2K" : "4K";
    const float k = std::min(1.f, 2048.f / edge);
    const int ow = std::max(1, (int)std::lround(f.w * k)), oh = std::max(1, (int)std::lround(f.h * k));
    q.image = png(aiCut({px->data(), (int)w, (int)h, (size_t)w * 4}, f, ow, oh), (UINT)ow, (UINT)oh);
    if (part) q.mask = png(aiCutMask(*sel.mask, (int)w, (int)h, f, ow, oh), (UINT)ow, (UINT)oh);
    if (q.image.empty() || (part && q.mask.empty())) { toast(T("sel.failed"), true); return; }
    jobBusy = 2;
    jobStart = GetTickCount();
    const uint64_t gen = ++jobGen;
    HWND hw = hwnd;
    std::thread([=] {
        CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        ai::Reply a = ai::edit(q);
        std::vector<uint8_t> got;
        if (!a.image.empty()) {
            got = decodeTo(a.image, (UINT)f.w, (UINT)f.h);
            if (got.empty()) a.err = "ai.err.noimage";
            else aiMerge(*px, (int)w, (int)h, f, got, mask.get());
        }
        App::postEditJob(hw, gen, got.empty() ? std::vector<uint8_t>{} : std::move(*px), w, h, a.err, a.detail, a.badKey);
        CoUninitialize();
    }).detach();
    ensureTimer();
    requestPaint();
}

void App::drawAiCard() {
    U.editRect = {};
    if (!aiOpen) return;
    if (!editMode || panel != EditPanel::None) { aiField.hide(); return; }
    const float lo = std::max(rcRail.right + 10, rcViewport.left + 10), hi = rcViewport.right - 14;
    const float w = std::clamp(hi - lo, 300.f, 640.f), h = 142;
    const D2D1_RECT_F r = RW((lo + hi - w) / 2, rcViewport.bottom - 14 - h, w, h);
    G.shadow(r, 16, 1.4f);
    G.fill(r, P.surface, 16);
    G.stroke(r, P.line, 16, 1);
    U.add(hid("ai.card"), r);
    const float x = r.left + 18, iw = w - 36;
    G.icon("sparkles", x + 8, r.top + 27, 17, P.text2);
    const std::vector<std::wstring> q = {T("ai.fast"), T("ai.pro")};
    const float sw = U.segmentedWidth(q);
    G.textEllipsis(T(sel.any() ? "ai.title.sel" : "ai.title.all"), RW(x + 24, r.top + 10, iw - 24 - sw - 114, 34), 13.5f, P.text, 600);
    U.segmented(hid("ai.model"), RW(r.right - 18 - 102 - sw - 6, r.top + 11, sw, 32), q, S.aiPro, [this](int i) { S.aiPro = i == 1; S.save(); requestPaint(); });
    U.toolButton(hid("ai.report"), RW(r.right - 18 - 100, r.top + 11, 32, 32), "flag", "ai.report.tip", [this] { reportAi(); }, false, true, nullptr, 16);
    U.toolButton(hid("ai.key"), RW(r.right - 18 - 66, r.top + 11, 32, 32), "key-round", "ai.key.tip", [this] { openAiKey(); }, false, !jobBusy, nullptr, 16);
    U.toolButton(hid("ai.x"), RW(r.right - 18 - 30, r.top + 11, 32, 32), "x", nullptr, [this] { closeAi(); }, false, true, nullptr, 16);
    const bool busy = jobBusy == 2, retry = !busy && aiFresh();
    const float bw = std::max({G.textWidth(T("ai.go"), 13, 600), G.textWidth(T("cancel"), 13, 600)}) + 40;
    const float rwid = retry ? G.textWidth(T("ai.again"), 13, 600) + 32 : 0;
    const D2D1_RECT_F f = RW(x, r.top + 54, iw - bw - 8 - (retry ? rwid + 8 : 0), 42);
    G.fill(f, P.surface2, 10);
    G.stroke(f, busy ? P.line2 : P.accent, 10, busy ? 1.f : 1.5f);
    if (modal.kind) aiField.hide();
    else {
        U.editRect = R(f.left + 12, f.top + 11, f.right - 12, f.bottom - 9);
        aiField.place(U.editRect);
    }
    if (retry) U.textButton(hid("ai.again"), RW(f.right + 8, f.top + 3, rwid, 36), T("ai.again"), [this] { runAi(true); });
    U.textButton(hid("ai.go"), RW(r.right - 18 - bw, f.top + 3, bw, 36), busy ? T("cancel") : T("ai.go"), [this] {
        if (jobBusy == 2) { cancelJob(); requestPaint(); }
        else runAi(false);
    }, !busy);
    const D2D1_RECT_F n = RW(x, r.top + 102, iw, 30);
    if (busy) {
        const float t = (GetTickCount() % 900) / 900.f;
        G.circle(x + 5, (n.top + n.bottom) / 2, 3.5f, withA(P.accent, .35f + .65f * std::fabs(std::sin(t * 3.14159f))));
        G.text(fmtf(T("ai.busy"), (GetTickCount() - jobStart) / 1000), R(n.left + 18, n.top, n.right, n.bottom), 12, P.text2, 500);
    } else G.text(T(sel.any() ? "ai.note" : "ai.note.all"), n, 11.5f, P.text3, 500, AL, true);
}

void App::drawAiKey(const D2D1_RECT_F& c) {
    const float x = c.left + 22, w = rw(c) - 44;
    G.text(T("ai.key.msg"), RW(x, c.top + 54, w, 96), 12.5f, P.text2, 400, AL, true, false);
    const D2D1_RECT_F f = RW(x, c.top + 156, w, 42);
    G.fill(f, P.surface2, 9);
    G.stroke(f, P.accent, 9, 2);
    keyField.place(R(f.left + 12, f.top + 11, f.right - 12, f.bottom - 9));
    U.textButton(hid("key.get"), RW(x, c.top + 208, G.textWidth(T("ai.key.get"), 13, 600) + 48, 34), T("ai.key.get"), [this] {
        ShellExecuteW(hwnd, L"open", L"https://aistudio.google.com/apikey", nullptr, nullptr, SW_SHOWNORMAL);
    }, false, "external-link");
    float bx = c.right - 22;
    auto button = [&](const char* id, const char* key, Action a, bool primary, bool danger) {
        const float bw = G.textWidth(T(key), 13, 600) + 34;
        bx -= bw;
        U.textButton(hid(id), RW(bx, c.bottom - 56, bw, 36), T(key), std::move(a), primary, nullptr, danger);
        bx -= 8;
    };
    button("key.save", "ai.key.save", [this] { saveAiKey(); }, true, false);
    button("key.cancel", "cancel", [this] { closeModal(); requestPaint(); }, false, false);
    if (ai::hasKey()) button("key.del", "ai.key.del", [this] {
        const bool ok = ai::saveKey(L"");
        closeModal();
        toast(T(ok ? "ai.key.deleted" : "save.failed"), !ok);
    }, false, true);
}

} // namespace dv
