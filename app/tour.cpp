// DeepImage Viewer — what the viewer can do: shown once after installing and after each update (F1 any time)
// Copyright (c) DMIND <dmind114@gmail.com>. MIT License.
#include "app.h"
#include "i18n.h"
#include "settings.h"
#include <shlobj.h>
#include <shobjidl.h>

namespace dv {
namespace {

struct Str { const wchar_t* ko; const wchar_t* en; const wchar_t* get() const { return lang() == Lang::Ko ? ko : en; } };
struct TourItem { const char* icon; Str name, text; const wchar_t* key; };
struct TourPage { Str title, sub; std::vector<TourItem> items; };

// Page 0 is the list for this version: rewrite it with every release.
const std::vector<TourPage>& pages() {
    static const std::vector<TourPage> p = {
        {{L"새로운 기능", L"What's new"}, {L"이번 버전에 추가된 기능입니다", L"Added in this version"}, {
            {"pen-line", {L"편집 하나로", L"One editor"}, {L"표시와 편집을 합쳤습니다. 모든 도구가 왼쪽 세로 막대에 있고, 모서리 표시가 있는 버튼은 다시 누르면 목록이 나옵니다.", L"Markup and editing are one. All tools sit in the left column; press a button with a corner mark again for its list."}, L"E"},
            {"square-dashed", {L"선택 영역", L"Selections"}, {L"사각형·원, 올가미·브러시, 빠른 선택·마술봉·개체 선택으로 고른 곳만 채우고, 지우고, 옮기고, 보정합니다.", L"Pick an area by shape, lasso, brush, colour or object, then fill, erase, move or adjust just that."}, L"S Q W"},
            {"sparkles", {L"AI로 수정", L"Edit with AI"}, {L"고른 곳을 글로 설명해 바꿉니다. 본인의 구글 AI API 키가 필요하고 요금은 구글이 청구합니다.", L"Describe a change to the selected area. Needs your own Google AI API key; Google charges for it."}, L"G"},
            {"bandage", {L"마크 · 숨은 정보 지우기", L"Remove marks and hidden data"}, {L"별 모양 AI 마크를 찾아 지우고, 저장 창에서 EXIF·AI 프롬프트 같은 정보를 뺍니다.", L"Finds and removes the star-shaped AI mark; the save dialog can leave out EXIF, AI prompts and more."}, L"J"},
            {"folder-open", {L"파일 다루기", L"Handling files"}, {L"썸네일을 웹 페이지·메일·폴더로 끌어다 놓고, Delete로 휴지통에 보내고, F2로 이름을 바꿉니다.", L"Drag thumbnails into web pages, mails or folders; Delete sends to the recycle bin, F2 renames."}, L"F2"}}},
        {{L"보기", L"Viewing"}, {L"이미지와 3D 파일을 한 화면에서 봅니다", L"Pictures and 3D files in one place"}, {
            {"folder-open", {L"끌어다 놓아 열기", L"Drop to open"}, {L"이미지·3D 파일·압축 파일(ZIP, TAR)을 창에 놓으면 열립니다.", L"Drop a picture, a 3D file or an archive (ZIP, TAR) onto the window."}, nullptr},
            {"maximize", {L"이전 · 다음, 화면 맞춤", L"Browse and fit"}, {L"화살표로 넘기고, 휠로 확대합니다. 0은 전체 보기, 1은 실제 크기입니다.", L"Arrows to browse, wheel to zoom. 0 fits the window, 1 is actual size."}, L"← →"},
            {"columns-2", {L"두 파일 비교", L"Compare two files"}, {L"나란히 놓고 함께 확대·이동합니다. 3D 파일도 됩니다.", L"Side by side with zoom and position in step, 3D files too."}, L"V"},
            {"play", {L"슬라이드쇼", L"Slideshow"}, {L"폴더의 이미지를 차례로 보여 줍니다.", L"Plays the pictures in the folder."}, L"F5"},
            {"pipette", {L"색상 추출", L"Pick a colour"}, {L"화면의 색을 찍어 코드로 복사합니다.", L"Click a colour to copy its code."}, L"I"}}},
        {{L"편집", L"Editing"}, {L"원본은 저장하기 전까지 바뀌지 않습니다", L"The original stays as it is until you save"}, {
            {"pen-line", {L"그리고 가리기", L"Draw and hide"}, {L"펜, 형광펜, 화살표, 도형, 모자이크, 마스크를 넣습니다.", L"Pen, highlighter, arrows, shapes, mosaic and masks."}, L"E"},
            {"message-square-plus", {L"노트", L"Notes"}, {L"한 점을 가리키는 설명 상자에 글과 사진을 답니다.", L"Callouts with text and pictures that point at a spot."}, L"N"},
            {"wand-sparkles", {L"AI 배경 제거", L"AI background removal"}, {L"PC 안에서 처리합니다. 처음 한 번만 모델을 내려받습니다.", L"Runs on this PC; the model is downloaded once."}, L"B"},
            {"crop", {L"자르기 · 크기 · 색 보정", L"Crop, resize, adjust"}, {L"C 자르기, R 크기 조절, M 색 보정입니다.", L"C to crop, R to resize, M to adjust colours."}, L"C R M"},
            {"copy", {L"붙여넣기", L"Paste"}, {L"복사한 그림을 지금 그림 위에 얹거나 새 그림으로 엽니다.", L"Put a copied picture onto this one or open it as a new one."}, L"Ctrl+V"}}},
        {{L"3D 도구", L"3D tools"}, {L"STL, 3MF, STEP, OBJ, GLB, FBX 등을 엽니다", L"Opens STL, 3MF, STEP, OBJ, GLB, FBX and more"}, {
            {"orbit", {L"돌려 보기", L"Look around"}, {L"끌면 회전, 오른쪽 버튼으로 끌면 이동, 휠로 확대합니다.", L"Drag to orbit, right-drag to pan, wheel to zoom."}, nullptr},
            {"section", {L"단면 보기", L"Section view"}, {L"모델을 잘라 안쪽을 봅니다.", L"Cut the model open to see inside."}, L"X"},
            {"ruler", {L"거리 측정", L"Measure"}, {L"두 점을 클릭해 길이를 잽니다.", L"Click two points to get the distance."}, L"D"},
            {"message-square-plus", {L"3D 노트", L"3D notes"}, {L"면·모서리·꼭짓점에 설명을 붙입니다. 돌려도 정면을 봅니다.", L"Attach notes to faces, edges and corners; they keep facing you."}, L"N"},
            {"camera", {L"화면 캡처", L"Capture"}, {L"보이는 모습을 그림으로 저장하고 바로 표시합니다.", L"Save the view as a picture, ready to mark up."}, L"C"}}},
    };
    return p;
}

} // namespace

void App::openTour(bool whatsNew) {
    modal = Modal{};
    modal.kind = 5;
    // after an update the news come first; a new user starts with the basics and meets the news at the end
    tourOrder.clear();
    for (int i = 0; i < (int)pages().size(); ++i) tourOrder.push_back(i);
    if (!whatsNew) std::rotate(tourOrder.begin(), tourOrder.begin() + 1, tourOrder.end());
    tourPage = 0;
    requestPaint();
}

void App::tourOnStart() {
    if (S.tourVersion == kVersion) return;
    openTour(S.usedBefore);
    S.tourVersion = kVersion;
    S.save();
}

void App::tourGo(int d) {
    const int n = tourPage + d;
    if (n >= (int)tourOrder.size()) closeModal();
    else if (n >= 0) tourPage = n;
    requestPaint();
}

void App::drawTour(const D2D1_RECT_F& c) {
    const int count = (int)tourOrder.size();
    const TourPage& p = pages()[tourOrder[std::clamp(tourPage, 0, count - 1)]];
    const float x = c.left + 28, w = rw(c) - 56;
    std::wstring head = p.title.get();
    if (tourOrder[tourPage] == 0) head += std::wstring(L" · ") + kVersion;
    G.text(head, RW(x, c.top + 22, w - 40, 32), 20, P.text, 600);
    G.text(p.sub.get(), RW(x, c.top + 54, w, 22), 13, P.text2, 400);
    float y = c.top + 92;
    for (auto& it : p.items) {
        const D2D1_RECT_F tile = RW(x, y + 4, 40, 40);
        G.fill(tile, P.surface2, 11);
        G.icon(it.icon, (tile.left + tile.right) / 2, (tile.top + tile.bottom) / 2, 19, P.text2);
        float kw = 0;
        if (it.key) {
            kw = G.textWidth(it.key, 11.5f, 600) + 16;
            const D2D1_RECT_F k = RW(x + w - kw, y + 12, kw, 24);
            G.fill(k, P.surface2, 7);
            G.stroke(k, P.line2, 7, 1);
            G.text(it.key, k, 11.5f, P.text2, 600, AC);
        }
        const float tw = w - 54 - (kw ? kw + 12 : 0);
        G.text(it.name.get(), RW(x + 54, y, tw, 22), 13.5f, P.text, 600);
        G.text(it.text.get(), RW(x + 54, y + 21, tw, 34), 12, P.text2, 400, AL, true, false);
        y += 64;
    }
    const float by = c.bottom - 54;
    for (int i = 0; i < count; ++i) {
        const float dx = x + 5 + i * 16.f;
        G.circle(dx, by + 17, i == tourPage ? 4.f : 3.f, i == tourPage ? P.accent : P.line2);
        U.add(hid("tour.dot", i), RW(dx - 8, by + 5, 16, 24)).click = [this, i] { tourPage = i; requestPaint(); };
    }
    const bool last = tourPage == count - 1;
    if (tourPage) U.textButton(hid("tour.back"), RW(c.right - 28 - 212, by, 100, 34), Str{L"이전", L"Back"}.get(), [this] { tourGo(-1); });
    U.textButton(hid("tour.next"), RW(c.right - 28 - 104, by, 104, 34), last ? Str{L"시작하기", L"Start"}.get() : Str{L"다음", L"Next"}.get(), [this] { tourGo(1); }, true);
}

// ------------------------------------------------------------------ dragging a file out of the filmstrip
void App::dragOut(int k) {
    if (k < 0 || k >= (int)files.size()) return;
    const FileEntry f = files[k];
    U.cancelPress();
    ReleaseCapture();
    ComPtr<IDataObject> data = fileObject(f.path);
    if (!data) { toast(T("load.failed"), true); return; }
    if ((k == index && editDirty) || markup.dirty(f.path)) toast(T("drag.unsaved"));
    draggingOut = true;
    DWORD eff = 0;
    SHDoDragDrop(hwnd, data.Get(), nullptr, DROPEFFECT_COPY, &eff); // copies only: the file never leaves its folder
    draggingOut = false;
    U.clearHover();
    requestPaint();
}

} // namespace dv
