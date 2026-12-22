// DeepImage Viewer — mark removal panel: find a star mark, paint areas, fill them
// Copyright (c) DMIND <dmind114@gmail.com>. MIT License.
#include "app.h"
#include "i18n.h"
#include <thread>

namespace dv {

// what a worker hands back
struct App::HealResult {
    uint64_t gen = 0;
    bool filled = false;       // false: star search
    StarMark star;
    std::vector<HealJob> jobs;
};

void App::beginHeal() {
    if (mode != Mode::Image || !doc.loaded() || doc.img.frames.empty() || bgBusy || ownsPixels()) return;
    if (!editMode) toggleEdit(1);
    if (!editMode) return;
    if (panel == EditPanel::Adjust) { adj = Adjust{}; fxActive = false; }
    bakeOrientationIntoImage();
    const UINT w = doc.W(), h = doc.H();
    auto px = std::make_shared<std::vector<uint8_t>>((size_t)w * h * 4);
    if (px->size() > UINT_MAX || FAILED(doc.img.frames[0]->CopyPixels(nullptr, w * 4, (UINT)px->size(), px->data()))) {
        toast(T("heal.failed"), true);
        return;
    }
    heal.init((int)w, (int)h, px);
    ++healGen;
    healCancel = std::make_shared<std::atomic<bool>>(false);
    healTool = 1;
    healBusy = 0;
    healThen = 0;
    panel = EditPanel::Heal;
    doc.upload(G.dc.Get()); // an animation stops at the frame that is being edited
    healFind();
}

void App::healFind() {
    if (healBusy || !heal.px) return;
    healBusy = 1;
    auto px = heal.px; // not changed while healBusy
    auto cancel = healCancel;
    const int w = heal.W, h = heal.H;
    const uint64_t gen = healGen;
    HWND hw = hwnd;
    std::thread([=] {
        auto* r = new HealResult;
        r->gen = gen;
        r->star = findStar(px->data(), w, h, cancel.get());
        if (!PostMessageW(hw, WM_APP_HEAL, 0, (LPARAM)r)) delete r;
    }).detach();
    ensureTimer();
    requestPaint();
}

// then: 0 stay in the panel, 1 apply afterwards, 2 apply and leave editing
void App::healRun(int then) {
    if (healBusy || !heal.px) return;
    if (!heal.hasMask()) { toast(T("heal.nothing"), true); return; }
    healBusy = 2;
    healThen = then;
    drag = DragKind::None;
    auto cancel = healCancel;
    const uint64_t gen = healGen;
    HWND hw = hwnd;
    std::thread([gen, cancel, hw, jobs = heal.jobs()]() mutable {
        for (auto& j : jobs) healFill(j, cancel.get());
        auto* r = new HealResult;
        r->gen = gen;
        r->filled = true;
        r->jobs = std::move(jobs);
        if (!PostMessageW(hw, WM_APP_HEAL, 0, (LPARAM)r)) delete r;
    }).detach();
    ensureTimer();
    requestPaint();
}

void App::onHealResult(HealResult* raw) {
    std::unique_ptr<HealResult> r(raw);
    if (r->gen != healGen || panel != EditPanel::Heal) return;
    healBusy = 0;
    const int then = healThen;
    healThen = 0;
    if (r->filled) healShow(heal.commit(r->jobs));
    if (then == 2) toggleEdit(0); // applies, or fills first what is still painted
    else if (then == 1) applyHeal();
    else if (r->filled) {
    } else if (r->star.found) {
        healShow(heal.addStar(r->star));
        toast(T("heal.found"));
    } else toast(T("heal.notfound"));
    requestPaint();
}

void App::healShow(const HealRect& r) {
    if (r.empty()) return;
    heal.compose(r);
    doc.updatePixels(heal.out.data(), r.x0, r.y0, r.x1, r.y1);
    requestPaint();
}

void App::healUndo() {
    if (!healBusy) healShow(heal.undoLast());
}

void App::closeHeal(bool restore) {
    if (healCancel) healCancel->store(true);
    ++healGen;
    healBusy = 0;
    healThen = 0;
    if (restore && doc.loaded()) doc.upload(G.dc.Get());
    heal = HealEdit{};
    if (panel == EditPanel::Heal) panel = EditPanel::None;
    if (drag == DragKind::HealBrush) drag = DragKind::None;
    requestPaint();
}

void App::applyHeal() {
    if (healBusy) { healThen = std::max(healThen, 1); return; } // follows when the worker is done
    if (heal.px && heal.hasMask()) { healRun(1); return; }
    if (!heal.px || !heal.changed) { closeHeal(true); return; }
    ComPtr<IWICBitmap> out;
    if (FAILED(G.wic->CreateBitmapFromMemory((UINT)heal.W, (UINT)heal.H, GUID_WICPixelFormat32bppPBGRA, (UINT)heal.W * 4, (UINT)heal.px->size(), heal.px->data(), &out))) {
        toast(T("heal.failed"), true);
        return;
    }
    closeHeal(false);
    pushEdit();
    doc.replace(out);
    afterPixelEdit();
    editDirty = true;
    toast(T("heal.applied"));
}

// ------------------------------------------------------------------ drawing
void App::drawHealOverlay() {
    if (panel != EditPanel::Heal || !healTool || !mouseInViewport || U.overWidget(U.mx, U.my)) return;
    const float r = bgBrush / 2;
    G.circle(U.mx, U.my, r + 1, rgba(0, .55f), false, 1.5f);
    G.circle(U.mx, U.my, r, healTool == 1 ? rgba(0xFF453A) : rgba(0xFFFFFF), false, 1.75f);
    G.line(U.mx - 4, U.my, U.mx + 4, U.my, rgba(0xFFFFFF, .9f), 1.25f);
    if (healTool == 1) G.line(U.mx, U.my - 4, U.mx, U.my + 4, rgba(0xFFFFFF, .9f), 1.25f);
}

void App::drawHealPanel() {
    const D2D1_RECT_F r = rcSide;
    G.fill(r, P.bg);
    G.line(r.left + .5f, r.top, r.left + .5f, r.bottom, P.line);
    U.add(hid("heal.panel"), r);
    const float x = r.left + 18, w = rw(r) - 36;
    G.text(T("heal.title"), RW(x, r.top + 8, 200, 36), 13.5f, P.text, 600);
    U.toolButton(hid("heal.undo"), RW(r.right - 50, r.top + 8, 34, 34), "undo-2", "bg.undo", [this] { healUndo(); }, false, heal.canUndo() && !healBusy);
    if (healBusy) {
        const float t = (GetTickCount() % 900) / 900.f;
        G.circle(x + G.textWidth(T("heal.title"), 13.5f, 600) + 12, r.top + 26, 3.5f, withA(P.accent, .35f + .65f * std::fabs(std::sin(t * 3.14159f))));
    }
    float y = r.top + 52;
    U.textButton(hid("heal.find"), RW(x, y, w, 34), T(healBusy == 1 ? "heal.finding" : "heal.find"), [this] { healFind(); });
    y += 48;
    struct ToolDef { const char* icon; const char* key; };
    const ToolDef tools[] = {{"hand", "bg.tool.pan"}, {"pen-line", "heal.tool.add"}, {"eraser", "heal.tool.sub"}};
    const float cw = w / 3;
    for (int i = 0; i < 3; ++i) {
        const D2D1_RECT_F c = RW(x + i * cw + 1, y, cw - 2, 54);
        const uint64_t id = hid("heal.tool", i);
        auto& g = U.add(id, c);
        g.click = [this, i] { healTool = i; requestPaint(); };
        g.tipText = std::wstring(T(tools[i].key)) + L" (" + std::to_wstring(i + 1) + L")";
        const bool on = healTool == i;
        if (on) G.fill(c, withA(P.accent, P.dark ? .22f : .14f), 9);
        else if (U.isHot(id)) G.fill(c, P.hover, 9);
        const D2D1_COLOR_F fg = on ? P.accent : P.text2;
        G.icon(tools[i].icon, (c.left + c.right) / 2, c.top + 19, 18, fg);
        G.text(T(tools[i].key), R(c.left, c.top + 32, c.right, c.bottom - 2), 11, fg, 600, AC);
    }
    y += 60;
    static const char* hints[] = {"bg.hint.pan", "heal.hint.add", "heal.hint.sub"};
    G.text(T(hints[healTool]), RW(x, y, w, 34), 11.5f, P.text3, 500, AL, true, false);
    y += 38;
    if (healTool) {
        G.text(T("bg.brush"), RW(x, y, w, 20), 12.5f, P.text2, 500);
        G.text(fmtf(L"%.0f", bgBrush), RW(x, y, w, 20), 12, P.text3, 600, AR);
        U.slider(hid("heal.brushsz"), RW(x + 2, y + 24, w - 4, 20), bgBrush, 4, 300, [this](float v) { bgBrush = std::round(v); requestPaint(); });
        y += 56;
    }
    U.textButton(hid("heal.run"), RW(x, y, w, 36), T(healBusy == 2 ? "heal.running" : "heal.run"), [this] { healRun(0); });
    y += 52;
    G.line(r.left, y, r.right, y, P.line);
    y += 12;
    const float by = r.bottom - 52;
    // what this does not do
    if (by - 20 - y > 60) G.text(T("heal.note"), RW(x, y, w, by - 20 - y), 11.5f, P.text3, 500, AL, true, false);
    const float bw = (w - 8) / 2;
    G.line(r.left, by - 14, r.right, by - 14, P.line);
    U.textButton(hid("heal.cancel"), RW(x, by, bw, 34), T("cancel"), [this] { closeHeal(true); });
    U.textButton(hid("heal.apply"), RW(x + bw + 8, by, bw, 34), T("apply"), [this] { applyHeal(); }, true);
}

} // namespace dv
