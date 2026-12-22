// DeepImage Viewer — managing the file on screen: rename (F2), recycle bin (Delete), right-click menu
// Copyright (c) DMIND <dmind114@gmail.com>. MIT License.
#include "app.h"
#include "archive.h"
#include "i18n.h"
#include <shellapi.h>
#include <shlobj.h>
#include <shobjidl.h>

namespace dv {
namespace {

bool exists(const std::wstring& p) { return GetFileAttributesW(p.c_str()) != INVALID_FILE_ATTRIBUTES; }

std::wstring sidecar(const std::wstring& p) { return p + L".dvnotes"; }

WNDPROC g_editProc = nullptr;
LRESULT CALLBACK renameProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    // the parent destroys this control, so the keys are only passed on
    if (m == WM_KEYDOWN && (w == VK_RETURN || w == VK_ESCAPE)) {
        PostMessageW(GetParent(h), WM_APP_RENAME, w == VK_RETURN, 0);
        return 0;
    }
    if (m == WM_CHAR && (w == VK_RETURN || w == VK_ESCAPE || w == VK_TAB)) return 0; // no beep
    return CallWindowProcW(g_editProc, h, m, w, l);
}

} // namespace

// the file on screen can be renamed or deleted: a real file, shown on its own, with nothing half done on it
bool App::canManageFile(bool tell) {
    if (cur.path.empty() || loading || compare || editMode || panel != EditPanel::None || noting || measuring || modal.kind) return false;
    if (!container.empty()) {
        if (tell) toast(T("file.inarchive"), true);
        return false;
    }
    return true;
}

// ------------------------------------------------------------------ recycle bin
void App::askDelete() {
    if (!canManageFile(true)) return;
    if (slideshow) toggleSlideshow(0);
    const std::wstring path = cur.path;
    confirm(T("file.delete.title"), fmtf(T("file.delete.msg"), cur.name.c_str()),
            {{T("cancel"), nullptr}, {T("file.delete.do"), [this, path] { deleteFile(path); }, false, true}});
}

void App::deleteFile(const std::wstring& path) {
    if (path != cur.path) return;
    closeNoteEditor(); // writes the open note first
    std::wstring from = path + L'\0';
    if (exists(sidecar(path))) from += sidecar(path) + L'\0'; // its notes go along and come back with it
    SHFILEOPSTRUCTW op{};
    op.hwnd = hwnd;
    op.wFunc = FO_DELETE;
    op.pFrom = from.c_str();
    // Windows itself asks when the file is on a drive without a recycle bin
    op.fFlags = FOF_ALLOWUNDO | FOF_NOCONFIRMATION | FOF_WANTNUKEWARNING | FOF_SILENT | FOF_NOERRORUI;
    SHFileOperationW(&op);
    if (exists(path)) { if (!op.fAnyOperationsAborted) toast(T("file.delete.fail"), true); return; }
    notesKey.clear(); // nothing may write the notes back
    notes.clear();
    markup.dropDoc(path);
    cache.erase(path);
    int at = index;
    for (size_t k = 0; k < files.size(); ++k) if (files[k].path == path) { at = (int)k; files.erase(files.begin() + k); break; }
    if (files.empty()) showNothing();
    else show(std::min(at, (int)files.size() - 1), true);
    toast(T("file.deleted"));
}

// back to the start screen
void App::showNothing() {
    ++seq; // whatever is still loading is no use any more
    mode = Mode::Empty;
    cur = FileEntry{};
    index = -1;
    loading = false;
    errorKey.clear();
    editDirty = false;
    editUndo.clear();
    editRedo.clear();
    editMode = false;
    resetSelection();
    doc.clear();
    mv.clear();
    updateTitle();
    ensureTimer();
    requestPaint();
}

// ------------------------------------------------------------------ rename
void App::askRename() {
    if (!canManageFile(true)) return;
    if (slideshow) toggleSlideshow(0);
    guardUnsaved([this] {
        closeNoteEditor();
        modal = Modal{};
        modal.kind = 6;
        modal.title = T("file.rename.title");
        renamePath = cur.path;
        renameRect = {};
        const size_t dot = cur.name.rfind(L'.');
        const std::wstring stem = cur.name.substr(0, dot);
        SetWindowLongPtrW(hwnd, GWL_STYLE, GetWindowLongPtrW(hwnd, GWL_STYLE) | WS_CLIPCHILDREN); // the swap chain must not paint over it
        renameFont = CreateFontW(-(int)std::lround(15 * G.scale), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                 CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Malgun Gothic");
        renameBrush = CreateSolidBrush(renameBack());
        renameHwnd = CreateWindowExW(0, L"EDIT", stem.c_str(), WS_CHILD | ES_AUTOHSCROLL, 0, 0, 10, 10, hwnd, (HMENU)(INT_PTR)1002, GetModuleHandleW(nullptr), nullptr);
        SendMessageW(renameHwnd, WM_SETFONT, (WPARAM)renameFont, TRUE);
        SendMessageW(renameHwnd, EM_SETLIMITTEXT, 240, 0);
        SendMessageW(renameHwnd, EM_SETSEL, 0, -1);
        g_editProc = (WNDPROC)SetWindowLongPtrW(renameHwnd, GWLP_WNDPROC, (LONG_PTR)renameProc);
        requestPaint(); // drawRename() places it
    });
}

COLORREF App::renameBack() const { return RGB((int)(P.surface2.r * 255 + .5f), (int)(P.surface2.g * 255 + .5f), (int)(P.surface2.b * 255 + .5f)); }

void App::closeRename() {
    if (!renameHwnd) return;
    HWND e = renameHwnd;
    renameHwnd = nullptr;
    SetFocus(hwnd);
    DestroyWindow(e);
    DeleteObject(renameFont);
    DeleteObject(renameBrush);
    renameFont = nullptr;
    renameBrush = nullptr;
}

void App::drawRename(const D2D1_RECT_F& c) {
    const float x = c.left + 22, w = rw(c) - 44;
    const size_t dot = fileName(renamePath).rfind(L'.');
    const std::wstring ext = dot == std::wstring::npos ? L"" : fileName(renamePath).substr(dot);
    const float ew = G.textWidth(ext, 14, 600) + 14;
    const D2D1_RECT_F f = RW(x, c.top + 62, w - ew, 42);
    G.fill(f, P.surface2, 9);
    G.stroke(f, P.accent, 9, 2);
    G.text(ext, R(f.right + 8, f.top, c.right - 14, f.bottom), 14, P.text2, 600);
    const float s = G.scale;
    const D2D1_RECT_F e = R(f.left + 12, f.top + 11, f.right - 12, f.bottom - 9);
    if (renameHwnd && memcmp(&e, &renameRect, sizeof e)) {
        renameRect = e;
        SetWindowPos(renameHwnd, HWND_TOP, (int)std::lround(e.left * s), (int)std::lround(e.top * s), (int)std::lround(rw(e) * s), (int)std::lround(rh(e) * s), SWP_SHOWWINDOW);
        SetFocus(renameHwnd);
    }
    const float b1 = G.textWidth(T("cancel"), 13, 600) + 34, b2 = G.textWidth(T("file.rename.do"), 13, 600) + 34;
    U.textButton(hid("rename.cancel"), RW(c.right - 22 - b2 - 8 - b1, c.bottom - 56, b1, 36), T("cancel"), [this] { closeModal(); requestPaint(); });
    U.textButton(hid("rename.do"), RW(c.right - 22 - b2, c.bottom - 56, b2, 36), T("file.rename.do"), [this] { applyRename(); }, true);
}

void App::applyRename() {
    if (modal.kind != 6 || !renameHwnd) return;
    SetFocus(hwnd); // finishes a Korean syllable that is still being typed
    std::wstring stem(GetWindowTextLengthW(renameHwnd), 0);
    GetWindowTextW(renameHwnd, stem.data(), (int)stem.size() + 1);
    while (!stem.empty() && stem.back() == L' ') stem.pop_back();
    while (!stem.empty() && stem.front() == L' ') stem.erase(stem.begin());
    auto refuse = [this](const char* why) { toast(T(why), true); SetFocus(renameHwnd); };
    if (stem.empty() || stem.find_first_of(L"\\/:*?\"<>|") != std::wstring::npos) { refuse("file.rename.bad"); return; }
    const std::wstring from = renamePath, old = fileName(from);
    const size_t dot = old.rfind(L'.');
    const std::wstring to = dirName(from) + L"\\" + stem + (dot == std::wstring::npos ? L"" : old.substr(dot));
    if (to == from) { closeModal(); requestPaint(); return; }
    const bool caseOnly = !_wcsicmp(to.c_str(), from.c_str());
    const bool notesToo = exists(sidecar(from));
    if (!caseOnly && (exists(to) || (notesToo && exists(sidecar(to))))) { refuse("file.rename.exists"); return; }
    if (!MoveFileExW(from.c_str(), to.c_str(), 0)) { refuse("file.rename.fail"); return; } // never replaces a file
    if (notesToo && !MoveFileExW(sidecar(from).c_str(), sidecar(to).c_str(), 0)) toast(T("note.savefail"), true);
    if (auto it = markup.docs.find(from); it != markup.docs.end()) { // saved marks stay on the picture
        auto d = std::move(it->second);
        markup.docs.erase(it);
        markup.docs[to] = std::move(d);
    }
    cache.erase(from);
    closeModal();
    openPath(to);
    toast(T("file.renamed"));
}

// ------------------------------------------------------------------ right-click menu
void App::fileMenu(float x, float y) {
    if (cur.path.empty()) return;
    const bool manage = canManageFile(false);
    HMENU m = CreatePopupMenu();
    AppendMenuW(m, MF_STRING, 1, T("file.copy"));
    AppendMenuW(m, MF_STRING, 2, T("file.openwith"));
    AppendMenuW(m, MF_STRING, 3, T("info.showFolder"));
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(m, manage ? MF_STRING : MF_STRING | MF_GRAYED, 4, (std::wstring(T("file.rename")) + L"\tF2").c_str());
    AppendMenuW(m, manage ? MF_STRING : MF_STRING | MF_GRAYED, 5, (std::wstring(T("file.delete")) + L"\tDelete").c_str());
    POINT pt{(LONG)std::lround(x * G.scale), (LONG)std::lround(y * G.scale)};
    ClientToScreen(hwnd, &pt);
    const std::wstring path = cur.path;
    const UINT cmd = TrackPopupMenu(m, TPM_RETURNCMD | TPM_RIGHTBUTTON, pt.x, pt.y, 0, hwnd, nullptr);
    DestroyMenu(m);
    if (!cmd || path != cur.path) return;
    if (cmd == 1) copyFile();
    else if (cmd == 2) {
        if (!arc::materialize(path)) { toast(T("load.failed"), true); return; }
        OPENASINFO oi{path.c_str(), nullptr, OAIF_EXEC};
        SHOpenWithDialog(hwnd, &oi);
    } else if (cmd == 3) showInFolder();
    else if (cmd == 4) askRename();
    else if (cmd == 5) askDelete();
}

void App::showInFolder() {
    if (cur.path.empty()) return;
    PIDLIST_ABSOLUTE pidl = ILCreateFromPathW((container.empty() ? cur.path : container).c_str());
    if (pidl) { SHOpenFolderAndSelectItems(pidl, 0, nullptr, 0); ILFree(pidl); }
}

// the file itself on the clipboard, for pasting in Explorer or a mail
void App::copyFile() {
    ComPtr<IDataObject> data = fileObject(cur.path);
    if (!data || FAILED(OleSetClipboard(data.Get()))) { toast(T("load.failed"), true); return; }
    OleFlushClipboard(); // stays available after the viewer is closed
    toast(T("file.copied"));
}

// what Explorer hands over for this file (drag and drop, clipboard)
ComPtr<IDataObject> App::fileObject(const std::wstring& path) {
    ComPtr<IShellItem> item;
    ComPtr<IDataObject> data;
    if (!arc::materialize(path) || FAILED(SHCreateItemFromParsingName(path.c_str(), nullptr, IID_PPV_ARGS(&item))) ||
        FAILED(item->BindToHandler(nullptr, BHID_DataObject, IID_PPV_ARGS(&data))))
        return nullptr;
    return data;
}

} // namespace dv
