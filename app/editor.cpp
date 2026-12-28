// DeepImage Viewer — the editor: one tool column, tool options, history, selections and what can be done with them
// Copyright (c) DMIND <dmind114@gmail.com>. MIT License.
#include "app.h"
#include "i18n.h"
#include "settings.h"
#include <commdlg.h>
#include <thread>

namespace dv {

namespace {
float cxOf(const D2D1_RECT_F& r) { return (r.left + r.right) / 2; }
float cyOf(const D2D1_RECT_F& r) { return (r.top + r.bottom) / 2; }

struct Locked { // read access to a picture's pixels
    ComPtr<IWICBitmapLock> lk;
    PixelView v;
    explicit Locked(IWICBitmap* b) {
        UINT w = 0, h = 0, stride = 0, size = 0;
        BYTE* p = nullptr;
        if (!b || FAILED(b->GetSize(&w, &h))) return;
        WICRect rc{0, 0, (INT)w, (INT)h};
        if (FAILED(b->Lock(&rc, WICBitmapLockRead, &lk)) || FAILED(lk->GetStride(&stride)) || FAILED(lk->GetDataPointer(&size, &p)) || !p) return;
        v = {p, (int)w, (int)h, stride};
    }
};

// colour chosen in the Windows dialog
bool chooseColor(HWND owner, uint32_t& rgb) {
    static COLORREF custom[16] = {};
    CHOOSECOLORW cc{sizeof cc};
    cc.hwndOwner = owner;
    cc.rgbResult = RGB((rgb >> 16) & 255, (rgb >> 8) & 255, rgb & 255);
    cc.lpCustColors = custom;
    cc.Flags = CC_FULLOPEN | CC_RGBINIT;
    if (!ChooseColorW(&cc)) return false;
    rgb = (uint32_t)(GetRValue(cc.rgbResult) << 16 | GetGValue(cc.rgbResult) << 8 | GetBValue(cc.rgbResult));
    return true;
}
} // namespace

bool readPixels(IWICBitmap* b, std::vector<uint8_t>& px, UINT& w, UINT& h) {
    if (!b || FAILED(b->GetSize(&w, &h))) return false;
    const uint64_t n = (uint64_t)w * h * 4;
    if (!n || n > UINT_MAX) return false;
    px.resize((size_t)n);
    return SUCCEEDED(b->CopyPixels(nullptr, w * 4, (UINT)n, px.data()));
}

ComPtr<IWICBitmap> makeBitmap(const std::vector<uint8_t>& px, UINT w, UINT h) {
    ComPtr<IWICBitmap> b;
    if (px.size() != (size_t)w * h * 4 || px.size() > UINT_MAX) return nullptr;
    G.wic->CreateBitmapFromMemory(w, h, GUID_WICPixelFormat32bppPBGRA, w * 4, (UINT)px.size(), const_cast<BYTE*>(px.data()), &b);
    return b;
}

// ------------------------------------------------------------------ mode and tools
void App::toggleEdit(int on) {
    const bool v = on < 0 ? !editMode : on != 0;
    if (v && editMode) return;
    if (v && (mode != Mode::Image || !doc.loaded())) return;
    if (v) {
        if (compare) toggleCompare(0);
        if (slideshow) toggleSlideshow(0);
        picking = false;
        if (doc.frameCount() > 1) doc.frame = 0; // the frame that is edited
        markup.tool = Tool::Hand; // nothing is drawn by accident
    } else {
        if (panel == EditPanel::Adjust) { adj = Adjust{}; fxActive = false; }
        if (panel == EditPanel::Bg) applyBg(); // "Done" keeps the refined cut-out
        if (panel == EditPanel::Heal) {
            if (healBusy) { healThen = 2; return; }         // leaves when the worker is done
            if (heal.hasMask()) { healRun(2); return; }
            applyHeal();
        }
        panel = EditPanel::None;
        markup.deselect();
        if (noting) { noting = false; closeNoteEditor(); }
        resetSelection();
    }
    editMode = v;
    railMenu = -1;
    ensureTimer();
    requestPaint();
}

// selections, the prompt card and running jobs belong to one picture
void App::resetSelection() {
    sel.clear();
    selGeo.Reset();
    if (drag == DragKind::Select) drag = DragKind::None;
    railMenu = -1;
    closeAi();
    cancelJob();
}

void App::cancelJob() {
    ++jobGen; // the worker's answer is ignored
    jobBusy = 0;
}

void App::setTool(Tool t) {
    if (ownsPixels() || jobBusy) return;
    if (panel == EditPanel::Adjust) { adj = Adjust{}; fxActive = false; }
    panel = EditPanel::None;
    railMenu = -1;
    if (t != Tool::Hand) markup.deselect();
    // notes are one of the tools in the image viewer
    if (t == Tool::Note && !noting) {
        noting = true;
        hover3d.ok = false;
        if (!S.notesShow) { S.notesShow = true; S.save(); }
        toast(T("note.hint.img"));
    } else if (t != Tool::Note && noting && mode == Mode::Image) { noting = false; closeNoteEditor(); }
    markup.tool = t;
    for (int g = 0; g < kGroups; ++g) for (Tool k : groupTools(g)) if (k == t) groupTool[g] = t;
    requestPaint();
}

static constexpr int kTurn = 4; // the group without tools: rotate and flip

const std::vector<Tool>& App::groupTools(int g) {
    static const std::vector<Tool> t[kGroups] = {
        {Tool::SelRect, Tool::SelEllipse, Tool::Lasso}, {Tool::ObjectSel, Tool::QuickSel, Tool::Wand},
        {Tool::Line, Tool::Arrow, Tool::Rect, Tool::Ellipse}, {Tool::Mosaic, Tool::Mask}, {}};
    return t[g];
}

// a shortcut shared by a group: the tool used last, then the next one
void App::cycleGroup(int g) {
    const auto& t = groupTools(g);
    size_t i = 0;
    while (i < t.size() && t[i] != groupTool[g]) ++i;
    setTool(markup.tool == groupTool[g] && marking() ? t[(i + 1) % t.size()] : groupTool[g]);
}

static const char* toolIcon(Tool t) {
    switch (t) {
    case Tool::Hand: return "hand";
    case Tool::SelRect: return "square-dashed";
    case Tool::SelEllipse: return "circle-dashed";
    case Tool::Lasso: return "lasso";
    case Tool::SelBrush: return "brush";
    case Tool::ObjectSel: return "square-dashed-mouse-pointer";
    case Tool::QuickSel: return "quick-select";
    case Tool::Wand: return "wand";
    case Tool::Pen: return "pen-line";
    case Tool::Hl: return "highlighter";
    case Tool::Line: return "minus";
    case Tool::Arrow: return "move-up-right";
    case Tool::Rect: return "square";
    case Tool::Ellipse: return "circle";
    case Tool::Mosaic: return "mosaic";
    case Tool::Mask: return "mask";
    case Tool::Note: return "message-square-plus";
    case Tool::Eraser: return "eraser";
    default: return "square";
    }
}
static const char* toolTip(Tool t) {
    switch (t) {
    case Tool::Hand: return "tool.hand";
    case Tool::SelRect: return "sel.rect";
    case Tool::SelEllipse: return "sel.ellipse";
    case Tool::Lasso: return "sel.lasso";
    case Tool::SelBrush: return "sel.brush";
    case Tool::ObjectSel: return "sel.object";
    case Tool::QuickSel: return "sel.quick";
    case Tool::Wand: return "sel.wand";
    case Tool::Pen: return "tool.pen";
    case Tool::Hl: return "tool.hl";
    case Tool::Line: return "tool.line";
    case Tool::Arrow: return "tool.arrow";
    case Tool::Rect: return "tool.rect";
    case Tool::Ellipse: return "tool.ellipse";
    case Tool::Mosaic: return "tool.mosaic";
    case Tool::Mask: return "tool.mask";
    case Tool::Note: return "tool.note";
    case Tool::Eraser: return "tool.eraser";
    default: return "tool.rect";
    }
}

void App::rotateEdit(int deg) {
    if (panel != EditPanel::None || pixelsBusy()) return;
    view.rotate(deg);
    bakeOrientationIntoImage();
}

void App::flipEdit(bool horizontal) {
    if (panel != EditPanel::None || pixelsBusy()) return;
    view.flip(horizontal);
    bakeOrientationIntoImage();
}

// ------------------------------------------------------------------ tool column
void App::drawRail() {
    struct Cell { int group; const char* icon; const char* tip; Action act; bool on; };
    const bool m = marking();
    auto tool = [&](Tool t) { return Cell{-1, toolIcon(t), toolTip(t), [this, t] { setTool(t); }, m && markup.tool == t}; };
    auto group = [&](int g) {
        const Tool t = groupTool[g];
        const bool on = m && markup.tool == t;
        return Cell{g, toolIcon(t), toolTip(t), [this, g, t, on] {
            const bool open = railMenu != g; // one click picks the tool used last and lists its siblings
            if (!on) setTool(t);
            railMenu = open ? g : -1;
            requestPaint();
        }, on};
    };
    const Cell sep{-2, nullptr, nullptr, nullptr, false};
    std::vector<Cell> cells = {
        tool(Tool::Hand), group(0), tool(Tool::SelBrush), group(1), {-1, "crop", "edit.crop", [this] { beginCrop(); }, panel == EditPanel::Crop}, sep,
        tool(Tool::Pen), tool(Tool::Hl), group(2), group(3), tool(Tool::Note), tool(Tool::Eraser), sep,
        {-1, "sparkles", "ai.tip", [this] { openAi(); }, aiOpen},
        {-1, "wand-sparkles", "edit.bg", [this] { removeBackground(); }, bgBusy || panel == EditPanel::Bg},
        {-1, "bandage", "edit.heal", [this] { beginHeal(); }, panel == EditPanel::Heal},
        {-1, "sliders-horizontal", "edit.adjust", [this] {
             if (panel == EditPanel::Adjust) { panel = EditPanel::None; adj = Adjust{}; fxActive = false; requestPaint(); }
             else beginAdjust();
         }, panel == EditPanel::Adjust},
        {-1, "scaling", "edit.resize", [this] { openResize(); }, false},
        {kTurn, "rotate-cw", "edit.turn", [this] { railMenu = railMenu == kTurn ? -1 : kTurn; requestPaint(); }, railMenu == kTurn},
    };
    int n = 0, seps = 0;
    for (auto& c : cells) c.group == -2 ? ++seps : ++n;
    // as tall as the window allows; two columns when the buttons would get too small
    const float room = rh(rcViewport) - 24;
    int cols = 1;
    float ch = std::min(40.f, (room - 10 - seps * 9) / n);
    if (ch < 29) { cols = 2; ch = std::min(38.f, (room - 10 - seps * 9) / ((n + 1) / 2 + seps)); }
    ch = std::max(24.f, ch);
    const float cw = cols == 1 ? 38 : 36;
    float h = 10;
    {
        int col = 0;
        for (auto& c : cells) {
            if (c.group == -2) { if (col) { h += ch; col = 0; } h += 9; }
            else if (++col == cols) { h += ch; col = 0; }
        }
        if (col) h += ch;
    }
    const D2D1_RECT_F r = RW(rcViewport.left + 14, cyOf(rcViewport) - h / 2, 10 + cw * cols, h);
    rcRail = r;
    U.glassPanel(r, 14);
    U.add(hid("rail"), r);
    railCells.clear();
    const bool enabled = !pixelsBusy();
    float y = r.top + 5;
    int col = 0, i = 0;
    D2D1_RECT_F menuAt{};
    for (auto& c : cells) {
        ++i;
        if (c.group == -2) {
            if (col) { y += ch; col = 0; }
            G.fill(RW(r.left + 12, y + 4, rw(r) - 24, 1), P.line2);
            y += 9;
            continue;
        }
        const D2D1_RECT_F b = RW(r.left + 5 + col * cw, y + 1, cw, ch - 2);
        const bool turnOnly = c.group == kTurn && panel != EditPanel::None;
        U.toolButton(hid("rail", i), b, c.icon, railMenu >= 0 && b.bottom > rcRailMenu.top && b.top < rcRailMenu.bottom ? nullptr : c.tip, c.act, c.on, enabled && !turnOnly, nullptr, ch < 34 ? 16.f : 18.f);
        if (c.group >= 0) {
            // corner mark: there is more behind this button
            const float x = b.right - 5, yy = b.bottom - 5;
            for (int k = 0; k < 4; ++k) G.fill(RW(x - k, yy - 3 + k, k + 1.f, 1), c.on ? P.accent : P.text3);
            railCells.push_back({c.group, b});
            if (railMenu == c.group) menuAt = b;
        }
        if (++col == cols) { col = 0; y += ch; }
    }
    railMenuAt = railMenu >= 0 && enabled ? menuAt : D2D1_RECT_F{};
}

void App::drawRailMenu() {
    const D2D1_RECT_F cell = railMenuAt;
    rcRailMenu = {};
    if (rw(cell) <= 0) return;
    struct Row { const char* icon; const char* key; Action act; bool on; };
    std::vector<Row> rows;
    if (railMenu == kTurn) {
        rows = {{"rotate-ccw", "rotate.left", [this] { rotateEdit(-90); }, false}, {"rotate-cw", "rotate.right", [this] { rotateEdit(90); }, false},
                {"flip-h", "flip.h", [this] { flipEdit(true); }, false}, {"flip-v", "flip.v", [this] { flipEdit(false); }, false}};
    } else for (Tool t : groupTools(railMenu)) rows.push_back({toolIcon(t), toolTip(t), [this, t] { setTool(t); }, markup.tool == t});
    float w = 0;
    std::vector<std::pair<std::wstring, std::wstring>> names; // name, shortcut
    for (auto& r : rows) {
        std::wstring label, kbd;
        splitTip(T(r.key), label, kbd);
        w = std::max(w, G.textWidth(label, 13, 500) + (kbd.empty() ? 0 : G.textWidth(kbd, 12, 600) + 26));
        names.push_back({label, kbd});
    }
    w += 62;
    const float h = rows.size() * 36.f + 10;
    const D2D1_RECT_F r = RW(rcRail.right + 8, std::clamp(cell.top - 5, rcViewport.top + 6, std::max(rcViewport.top + 6, rcViewport.bottom - h - 6)), w, h);
    rcRailMenu = r;
    G.shadow(r, 12, 1.2f);
    G.fill(r, P.surface, 12);
    G.stroke(r, P.line, 12, 1);
    U.add(hid("rail.menu"), r);
    float y = r.top + 5;
    int n = 0;
    for (auto& row : rows) {
        const D2D1_RECT_F b = RW(r.left + 5, y, w - 10, 36);
        const uint64_t id = hid("rail.row", railMenu * 16 + n++);
        U.add(id, b).click = [this, a = row.act] { railMenu = -1; a(); requestPaint(); };
        if (row.on) G.fill(b, withA(P.accent, P.dark ? .22f : .14f), 8);
        else if (U.isHot(id)) G.fill(b, P.hover, 8);
        const D2D1_COLOR_F c = row.on ? P.accent : P.text;
        G.icon(row.icon, b.left + 20, cyOf(b), 18, row.on ? P.accent : P.text2);
        G.text(names[n - 1].first, R(b.left + 42, b.top, b.right, b.bottom), 13, c, 500);
        if (!names[n - 1].second.empty()) G.text(names[n - 1].second, R(b.left, b.top, b.right - 12, b.bottom), 12, P.text3, 600, AR);
        y += 36;
    }
}

// ------------------------------------------------------------------ options of the tool in use
void App::drawEditBar(float cx, float top) {
    std::vector<TbItem> it;
    const Tool t = markup.tool;
    if (marking() && isSelTool(t)) {
        auto op = [&](SelOp o, const char* icon, const char* tip) {
            it.push_back({TbItem::Btn, icon, tip, [this, o] { selOp = o; requestPaint(); }, selOp == o});
        };
        op(SelOp::Replace, "square-dashed", "sel.new");
        op(SelOp::Add, "sel-add", "sel.add");
        op(SelOp::Subtract, "sel-sub", "sel.sub");
        it.push_back({TbItem::Sep});
        if (t == Tool::Wand) {
            it.push_back(sliderItem("sel.tol", (float)selTol, 0, 128, [this](float v) { selTol = (int)std::lround(v); requestPaint(); }));
            it.push_back({TbItem::Btn, "spline", "sel.contig", [this] { selContig = !selContig; requestPaint(); }, selContig});
        }
        if (t == Tool::SelBrush || t == Tool::QuickSel)
            it.push_back(sliderItem("bg.brush", selBrush, 4, 200, [this](float v) { selBrush = std::round(v); requestPaint(); }));
        it.push_back(sliderItem("sel.feather", selFeather, 0, 60, [this](float v) { selFeather = std::round(v); requestPaint(); }));
        it.push_back({TbItem::Sep});
    } else if (marking()) {
        // the hand tool edits the selected shape, so it shows that shape's controls
        const Tool st = markup.styleTool();
        const bool none = st == Tool::Hand || st == Tool::Note || st == Tool::Image;
        const bool hasColor = !none && st != Tool::Eraser && st != Tool::Mosaic, hasWidth = !none && st != Tool::Mask;
        if (hasColor) { it.push_back({TbItem::Swatches}); if (hasWidth) it.push_back({TbItem::Sep}); }
        if (hasWidth) it.push_back({TbItem::Width});
        if (t == Tool::Rect || t == Tool::Ellipse)
            it.push_back({TbItem::Btn, "paint-bucket", "tool.fill", [this] { markup.ts().fill = !markup.ts().fill; requestPaint(); }, markup.ts().fill});
        if (t == Tool::Hand && markup.selection())
            it.push_back({TbItem::Btn, "trash", "tool.delete", [this] { markup.deleteSelection(); requestPaint(); }});
        if (!it.empty()) it.push_back({TbItem::Sep});
        if (markup.count())
            it.push_back({TbItem::Btn, "trash", "clear", [this] {
                              confirm(T("clear"), T("confirm.clear"), {{T("cancel"), nullptr}, {T("clear"), [this] { markup.clear(); toast(T("cleared")); }, false, true}});
                          }});
    }
    const bool free = !pixelsBusy();
    it.push_back({TbItem::Btn, "undo-2", "undo", [this] { undoStep(); }, false, free && canUndo()});
    it.push_back({TbItem::Btn, "redo-2", "redo", [this] { redoStep(); }, false, free && canRedo()});
    it.push_back({TbItem::Sep});
    it.push_back({TbItem::Btn, "copy", "copy", [this] { sel.any() ? selCopy() : copyImage(); }, false, free});
    it.push_back({TbItem::Btn, "download", "save", [this] { saveAs(); }, false, free});
    it.push_back({TbItem::Primary, "check", nullptr, [this] { toggleEdit(0); }, false, true, T("done")});
    // keep clear of the tool column when that reaches up here
    const float lo = rcRail.top < top + 54 ? rcRail.right + 10 : rcViewport.left + 14;
    float w = toolbarWidth(it);
    if (w > rcViewport.right - 10 - lo) {
        for (auto& i : it) i.compact = true;
        w = toolbarWidth(it);
    }
    toolbar(hid("tb.edit"), it, std::max(cx, lo + w / 2), top);
}

App::TbItem App::sliderItem(const char* key, float v, float mn, float mx, std::function<void(float)> set) {
    TbItem i;
    i.type = TbItem::Slider;
    i.tip = key;
    i.val = v;
    i.mn = mn;
    i.mx = mx;
    i.set = std::move(set);
    return i;
}

// ------------------------------------------------------------------ history: marks and pixels in one order
EditSnapshot App::snapshot() {
    EditSnapshot s;
    s.image = doc.img.frames.empty() ? nullptr : doc.img.frames[0];
    if (auto d = markup.doc()) s.marks = *d;
    s.sel = sel;
    s.cutout = bgCutout;
    s.container = doc.img.container;
    return s;
}

void App::restore(EditSnapshot& s) {
    const bool same = s.image && [&] { UINT w, h; s.image->GetSize(&w, &h); return w == doc.W() && h == doc.H(); }();
    doc.replace(s.image);
    if (auto d = markup.doc()) {
        *d = std::move(s.marks);
        d->dirty = !d->shapes.empty();
    }
    markup.deselect();
    sel = s.sel;
    ++sel.ver;
    bgCutout = s.cutout;
    doc.img.container = s.container;
    afterPixelEdit(same);
}

void App::pushEdit() {
    EditSnapshot s = snapshot();
    s.marks.redo.clear();
    editUndo.push_back(std::move(s));
    if (editUndo.size() > 10) editUndo.erase(editUndo.begin());
    editRedo.clear();
    // steps on marks made before this one are undone after it
    if (auto d = markup.doc()) { d->undo.clear(); d->redo.clear(); }
}

bool App::canRedo() { return markup.canRedo() || (!editRedo.empty() && editRedoRev == markup.rev); }

void App::undoStep() {
    if (pixelsBusy() || drag != DragKind::None) return;
    if (panel != EditPanel::None) { panel = EditPanel::None; adj = Adjust{}; fxActive = false; requestPaint(); return; }
    if (markup.canUndo()) { markup.undo(); requestPaint(); return; }
    if (editUndo.empty() || !editUndo.back().image) return;
    editRedo.push_back(snapshot());
    EditSnapshot s = std::move(editUndo.back());
    editUndo.pop_back();
    restore(s);
    editRedoRev = markup.rev;
    editDirty = !editUndo.empty();
}

void App::redoStep() {
    if (pixelsBusy() || panel != EditPanel::None || drag != DragKind::None || !canRedo()) return;
    if (markup.canRedo()) { markup.redo(); requestPaint(); return; }
    EditSnapshot now = snapshot();
    now.marks.redo.clear();
    editUndo.push_back(std::move(now));
    EditSnapshot s = std::move(editRedo.back());
    editRedo.pop_back();
    restore(s);
    editRedoRev = markup.rev;
    editDirty = true;
}

// new pixels of the same size: zoom, position and rotation of the view stay
void App::commitPixels(ComPtr<IWICBitmap> out) {
    if (!out) { toast(T("sel.failed"), true); return; }
    pushEdit();
    doc.replace(out);
    afterPixelEdit(true);
    editDirty = true;
}

// ------------------------------------------------------------------ making a selection
// Ctrl (or Alt) takes away and Shift adds, whatever is chosen above
SelOp App::selKeyOp() const {
    return GetKeyState(VK_CONTROL) < 0 || GetKeyState(VK_MENU) < 0 ? SelOp::Subtract : GetKeyState(VK_SHIFT) < 0 ? SelOp::Add : selOp;
}

void App::selDown(float x, float y) {
    if (doc.img.frames.empty()) return;
    const auto p = view.toImage(x, y);
    selBase = sel;
    if (selBase.W != (int)doc.W() || selBase.H != (int)doc.H()) { selBase.clear(); selBase.W = (int)doc.W(); selBase.H = (int)doc.H(); }
    selDragOp = selKeyOp();
    selA = selB = p;
    lasso.assign(1, {p.x, p.y});
    if (markup.tool == Tool::Wand) {
        Locked l(doc.img.frames[0].Get());
        if (l.v.px && p.x >= 0 && p.y >= 0 && p.x < l.v.W && p.y < l.v.H)
            sel.apply(selBase, maskWand(l.v, (int)p.x, (int)p.y, selTol, selContig), selDragOp);
        requestPaint();
        return;
    }
    drag = DragKind::Select;
    if (markup.tool == Tool::SelBrush || markup.tool == Tool::QuickSel) {
        // these two build up an area: the first stroke starts it, more strokes extend it
        if (selDragOp == SelOp::Replace) selDragOp = SelOp::Add;
        brushMask.assign((size_t)doc.W() * doc.H(), 0);
        quick.begin((int)doc.W(), (int)doc.H());
        selMove(x, y);
    }
    requestPaint();
}

void App::selMove(float x, float y) {
    const auto p = view.toImage(x, y);
    const float r = selBrush / 2 / view.s;
    if (markup.tool == Tool::SelBrush) {
        paintCapsule(brushMask, (int)doc.W(), (int)doc.H(), selB.x, selB.y, p.x, p.y, r);
        sel.apply(selBase, brushMask, selDragOp);
    } else if (markup.tool == Tool::QuickSel) {
        Locked l(doc.img.frames[0].Get());
        if (l.v.px) quick.stroke(l.v, selB.x, selB.y, p.x, p.y, r);
        sel.apply(selBase, quick.area(), selDragOp);
    } else if (markup.tool == Tool::Lasso) {
        if (std::hypot(p.x - lasso.back().x, p.y - lasso.back().y) * view.s >= 1.5f) lasso.push_back({p.x, p.y});
    }
    selB = p;
    requestPaint();
}

void App::selUp(float x, float y) {
    drag = DragKind::None;
    const Tool t = markup.tool;
    if (t == Tool::SelBrush || t == Tool::QuickSel) { brushMask = Mask{}; requestPaint(); return; }
    selMove(x, y);
    const int W = (int)doc.W(), H = (int)doc.H();
    if (std::hypot(x - downX, y - downY) < 4 && t != Tool::Lasso) { // a click: nothing selected
        if (selDragOp == SelOp::Replace) { sel.clear(); requestPaint(); }
        return;
    }
    if (t == Tool::SelRect) sel.apply(selBase, maskRect(W, H, selA.x, selA.y, selB.x, selB.y), selDragOp);
    else if (t == Tool::SelEllipse) sel.apply(selBase, maskEllipse(W, H, selA.x, selA.y, selB.x, selB.y), selDragOp);
    else if (t == Tool::Lasso) sel.apply(selBase, maskPolygon(W, H, lasso), selDragOp);
    else if (t == Tool::ObjectSel) {
        const int x0 = std::max(0, (int)std::floor(std::min(selA.x, selB.x))), y0 = std::max(0, (int)std::floor(std::min(selA.y, selB.y)));
        const int x1 = std::min(W, (int)std::ceil(std::max(selA.x, selB.x))), y1 = std::min(H, (int)std::ceil(std::max(selA.y, selB.y)));
        if (x1 - x0 < 8 || y1 - y0 < 8) toast(T("bg.area.small"), true);
        else selectObject(WICRect{x0, y0, x1 - x0, y1 - y0});
    }
    requestPaint();
}

// the AI model of the background removal finds the object inside the box
void App::onObjectMask(const Mask& m) {
    if (!editMode || m.size() != (size_t)doc.W() * doc.H()) return;
    if (selBase.W != (int)doc.W() || selBase.H != (int)doc.H()) { selBase.clear(); selBase.W = (int)doc.W(); selBase.H = (int)doc.H(); }
    sel.apply(selBase, m, selDragOp);
    if (!sel.any()) toast(T("sel.noobject"));
    requestPaint();
}

void App::selAll() {
    sel.clear();
    sel.invert((int)doc.W(), (int)doc.H());
    requestPaint();
}

void App::selInvert() {
    sel.invert((int)doc.W(), (int)doc.H());
    requestPaint();
}

void App::selNone() {
    sel.clear();
    closeAi();
    requestPaint();
}

// the selection with the soft edge set in the options
Mask App::softMask(float atLeast) const {
    Mask m = *sel.mask;
    featherMask(m, sel.W, sel.H, std::max(selFeather, atLeast));
    return m;
}

// ------------------------------------------------------------------ drawing the selection
static ComPtr<ID2D1PathGeometry> loopsPath(const std::vector<std::vector<SelPt>>& loops) {
    ComPtr<ID2D1PathGeometry> g;
    ComPtr<ID2D1GeometrySink> k;
    if (FAILED(G.d2f->CreatePathGeometry(&g)) || FAILED(g->Open(&k))) return nullptr;
    k->SetFillMode(D2D1_FILL_MODE_WINDING);
    for (auto& l : loops) {
        k->BeginFigure({l[0].x, l[0].y}, D2D1_FIGURE_BEGIN_FILLED);
        for (size_t i = 1; i < l.size(); ++i) k->AddLine({l[i].x, l[i].y});
        k->EndFigure(D2D1_FIGURE_END_CLOSED);
    }
    k->Close();
    return g;
}

ID2D1Geometry* App::selPath() {
    if (!selGeo || selGeoVer != sel.ver) { selGeo = loopsPath(sel.outline(40000)); selGeoVer = sel.ver; }
    return selGeo.Get();
}

void App::drawSelection() {
    if (!editMode) return;
    auto dc = G.dc.Get();
    const float px = 1.f / view.s;
    const Tool t = markup.tool;
    // marching ants: black dashes walking over a white line
    const float dashes[] = {4, 4};
    ComPtr<ID2D1StrokeStyle> dash;
    G.d2f->CreateStrokeStyle(D2D1::StrokeStyleProperties(D2D1_CAP_STYLE_FLAT, D2D1_CAP_STYLE_FLAT, D2D1_CAP_STYLE_FLAT, D2D1_LINE_JOIN_MITER, 10, D2D1_DASH_STYLE_CUSTOM,
                                                     (float)(GetTickCount() / 90 % 8)), dashes, 2, &dash);
    auto ants = [&](ID2D1Geometry* g) {
        if (!g) return;
        dc->DrawGeometry(g, G.brush(rgba(0xFFFFFF)), px * 1.25f);
        dc->DrawGeometry(g, G.brush(rgba(0x000000)), px * 1.25f, dash.Get());
    };
    bool moving = false;
    dc->SetTransform(view.matrix());
    if (sel.any() && !(drag == DragKind::Select && selDragOp == SelOp::Replace)) {
        ants(selPath());
        moving = true;
    }
    if (drag == DragKind::Select) {
        const D2D1_RECT_F r = R(std::min(selA.x, selB.x), std::min(selA.y, selB.y), std::max(selA.x, selB.x), std::max(selA.y, selB.y));
        if (t == Tool::SelRect || t == Tool::ObjectSel) { ComPtr<ID2D1RectangleGeometry> g; G.d2f->CreateRectangleGeometry(r, &g); ants(g.Get()); }
        else if (t == Tool::SelEllipse) {
            ComPtr<ID2D1EllipseGeometry> g;
            G.d2f->CreateEllipseGeometry(D2D1::Ellipse({(r.left + r.right) / 2, (r.top + r.bottom) / 2}, rw(r) / 2, rh(r) / 2), &g);
            ants(g.Get());
        } else if (t == Tool::Lasso && lasso.size() > 1) ants(loopsPath({lasso}).Get());
        moving = true;
    }
    dc->SetTransform(D2D1::Matrix3x2F::Identity());
    if (moving && GetForegroundWindow() == hwnd) SetTimer(hwnd, 9, 90, nullptr);
    if (marking() && !jobBusy && (t == Tool::SelBrush || t == Tool::QuickSel) && mouseInViewport && !U.overWidget(U.mx, U.my)) {
        G.circle(U.mx, U.my, selBrush / 2 + 1, rgba(0, .55f), false, 1.5f);
        const bool less = (drag == DragKind::Select ? selDragOp : selKeyOp()) == SelOp::Subtract;
        G.circle(U.mx, U.my, selBrush / 2, less ? rgba(0xFF453A) : rgba(0xFFFFFF), false, 1.5f);
        if (less) G.line(U.mx - 4, U.my, U.mx + 4, U.my, rgba(0xFFFFFF, .9f), 1.25f);
    }
}

// what can be done with the selection, right below it
void App::drawSelBar() {
    if (jobBusy == 1) { // says why the tools are resting
        const std::wstring s = T("sel.filling");
        const float w = G.textWidth(s, 12.5f, 600) + 44;
        const D2D1_RECT_F r = RW(cxOf(rcViewport) - w / 2, rcViewport.bottom - 54, w, 36);
        U.glassPanel(r, 12);
        G.circle(r.left + 19, cyOf(r), 4, withA(P.accent, .35f + .65f * std::fabs(std::sin((GetTickCount() % 900) / 900.f * 3.14159f))));
        G.text(s, R(r.left + 32, r.top, r.right, r.bottom), 12.5f, P.text, 600);
        return;
    }
    if (!sel.any() || !marking() || drag == DragKind::Select || aiOpen) return;
    D2D1_RECT_F b = R(1e9f, 1e9f, -1e9f, -1e9f);
    for (int i = 0; i < 4; ++i) {
        const auto p = view.toScreen((float)(i & 1 ? sel.box.x1 : sel.box.x0), (float)(i & 2 ? sel.box.y1 : sel.box.y0));
        b = R(std::min(b.left, p.x), std::min(b.top, p.y), std::max(b.right, p.x), std::max(b.bottom, p.y));
    }
    const bool free = !pixelsBusy();
    std::vector<TbItem> it = {
        {TbItem::Btn, "sparkles", "ai.tip", [this] { openAi(); }, false, free, T("ai.short")},
        {TbItem::Btn, "eraser", "sel.heal", [this] { selFill(0); }, false, free, TL("sel.heal")},
        {TbItem::Sep},
        {TbItem::Btn, "paint-bucket", "sel.color", [this] { selFill(1); }, false, free},
        {TbItem::Btn, "image-off", "sel.erase", [this] { selFill(2); }, false, free},
        {TbItem::Btn, "sliders-horizontal", "sel.adjust", [this] { beginAdjust(); }, false, free},
        {TbItem::Sep},
        {TbItem::Btn, "copy", "sel.copy", [this] { selCopy(); }, false, free},
        {TbItem::Btn, "layers", "sel.layer", [this] { selToLayer(); }, false, free},
        {TbItem::Btn, "crop", "sel.crop", [this] { selCrop(); }, false, free},
        {TbItem::Sep},
        {TbItem::Btn, "sel-invert", "sel.invert", [this] { selInvert(); }, false, free},
        {TbItem::Btn, "x", "sel.none", [this] { selNone(); }, false, free},
    };
    const float w = toolbarWidth(it), lo = rcRail.right + 10, hi = rcViewport.right - 10;
    const float cx = hi - lo > w ? std::clamp(cxOf(b), lo + w / 2, hi - w / 2) : (lo + hi) / 2;
    float top = b.bottom + 12;
    if (top > rcViewport.bottom - 54) top = b.top - 56 > rcViewport.top + 66 ? b.top - 56 : rcViewport.bottom - 54;
    toolbar(hid("tb.sel"), it, cx, std::clamp(top, rcViewport.top + 66, std::max(rcViewport.top + 66, rcViewport.bottom - 54)));
}

// ------------------------------------------------------------------ using a selection
struct App::EditJob {
    uint64_t gen = 0;
    std::vector<uint8_t> px;
    UINT w = 0, h = 0;
    std::string err;
    std::wstring detail;
    bool badKey = false, ai = false;
};

// kind 0: from the surroundings, 1: one colour, 2: transparent
void App::selFill(int kind) {
    if (!sel.any() || pixelsBusy() || !doc.loaded()) return;
    if (kind == 0 && sel.coverage() > .85) { toast(T("sel.toobig"), true); return; }
    uint32_t rgb = selColor;
    if (kind == 1) { if (!chooseColor(hwnd, rgb)) return; selColor = rgb; }
    std::vector<uint8_t> px;
    UINT w = 0, h = 0;
    if (!readPixels(doc.img.frames[0].Get(), px, w, h)) { toast(T("sel.failed"), true); return; }
    const Mask m = softMask();
    if (kind) {
        const int c[4] = {(int)(rgb & 255), (int)((rgb >> 8) & 255), (int)((rgb >> 16) & 255), 255};
        for (size_t i = 0; i < m.size(); ++i) {
            if (!m[i]) continue;
            uint8_t* q = &px[i * 4];
            for (int k = 0; k < 4; ++k) q[k] = (uint8_t)((q[k] * (255 - m[i]) + (kind == 1 ? c[k] : 0) * m[i] + 127) / 255);
        }
        commitPixels(makeBitmap(px, w, h));
        if (kind == 2) { doc.img.container = GUID_ContainerFormatPng; bgCutout = true; toast(T("sel.erased")); } // keep the transparency when saving
        return;
    }
    jobBusy = 1;
    jobStart = GetTickCount();
    const uint64_t gen = ++jobGen;
    HWND hw = hwnd;
    std::thread([gen, hw, w, h, m, px = std::move(px)]() mutable {
        auto* r = new EditJob;
        r->gen = gen;
        r->w = w;
        r->h = h;
        HealEdit e;
        e.init((int)w, (int)h, std::make_shared<std::vector<uint8_t>>(px));
        for (size_t i = 0; i < m.size(); ++i) e.mask[i] = m[i] ? 255 : 0;
        auto jobs = e.jobs();
        for (auto& j : jobs) healFill(j, nullptr);
        e.commit(jobs);
        for (size_t i = 0; i < m.size(); ++i)
            for (int k = 0; k < 4; ++k) px[i * 4 + k] = (uint8_t)((px[i * 4 + k] * (255 - m[i]) + (*e.px)[i * 4 + k] * m[i] + 127) / 255);
        r->px = std::move(px);
        if (!PostMessageW(hw, WM_APP_EDIT, 0, (LPARAM)r)) delete r;
    }).detach();
    ensureTimer();
    requestPaint();
}

void App::postEditJob(HWND hw, uint64_t gen, std::vector<uint8_t> px, UINT w, UINT h, const std::string& err, const std::wstring& detail, bool badKey) {
    auto* r = new EditJob{gen, std::move(px), w, h, err, detail, badKey, true};
    if (!PostMessageW(hw, WM_APP_EDIT, 0, (LPARAM)r)) delete r;
}

void App::onEditJob(EditJob* raw) {
    std::unique_ptr<EditJob> r(raw);
    if (r->gen != jobGen) return;
    jobBusy = 0;
    if (r->px.empty()) {
        std::wstring msg = T(r->err.empty() ? "sel.failed" : r->err.c_str());
        if (!r->detail.empty()) msg += L" · " + r->detail;
        toast(msg, true);
        if (r->badKey) openAiKey();
        requestPaint();
        return;
    }
    if (!doc.loaded() || r->w != doc.W() || r->h != doc.H()) return;
    commitPixels(makeBitmap(r->px, r->w, r->h));
    if (r->ai) aiResult = doc.img.frames[0];
    requestPaint();
}

// the selected pixels alone, transparent around them
ComPtr<IWICBitmap> App::selPicture() {
    std::vector<uint8_t> px;
    UINT w = 0, h = 0;
    if (!sel.any() || !readPixels(doc.img.frames[0].Get(), px, w, h)) return nullptr;
    const Mask m = softMask();
    Selection s;
    s.set(sel.W, sel.H, m);
    if (!s.any()) return nullptr;
    const SelRect b = s.box;
    std::vector<uint8_t> out((size_t)b.w() * b.h() * 4);
    for (int y = 0; y < b.h(); ++y)
        for (int x = 0; x < b.w(); ++x) {
            const size_t i = (size_t)(y + b.y0) * w + x + b.x0;
            for (int k = 0; k < 4; ++k) out[((size_t)y * b.w() + x) * 4 + k] = (uint8_t)((px[i * 4 + k] * m[i] + 127) / 255);
        }
    selPicBox = b;
    return makeBitmap(out, (UINT)b.w(), (UINT)b.h());
}

void App::selCopy() {
    auto b = selPicture();
    if (b && (view.rot || view.fx < 0 || view.fy < 0)) b = bakeOrientation(b.Get(), view.rot, view.fx, view.fy); // as it is on screen
    if (b && copyToClipboard(hwnd, b.Get())) toast(T("sel.copied"));
    else toast(T("save.failed"), true);
}

// a movable, resizable copy on top of the picture
void App::selToLayer() {
    auto b = selPicture();
    if (!b) { toast(T("sel.failed"), true); return; }
    const SelRect r = selPicBox;
    setTool(Tool::Hand);
    markup.addImage(b, {(r.x0 + r.x1) / 2.f, (r.y0 + r.y1) / 2.f}, (float)r.w(), (float)r.h());
    sel.clear();
    toast(T("sel.layered"));
    requestPaint();
}

void App::selCrop() {
    if (!sel.any() || pixelsBusy()) return;
    bakeOrientationIntoImage(); // turns the selection along
    crop = R((float)sel.box.x0, (float)sel.box.y0, (float)sel.box.x1, (float)sel.box.y1);
    applyCrop();
}

} // namespace dv
