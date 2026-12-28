// DeepImage Viewer — main application state (nomacs DkNoMacs/DkCentralWidget equivalent)
// Copyright (c) DMIND <dmind114@gmail.com>. MIT License.
#pragma once
#include "common.h"
#include "aiimage.h"
#include "bgedit.h"
#include "heal.h"
#include "update.h"
#include "edit.h"
#include "gfx.h"
#include "image.h"
#include "imageview.h"
#include "info.h"
#include "model3d.h"
#include "select.h"
#include "thumbs.h"
#include "ui.h"
#include <mutex>

namespace dv {

enum : UINT { WM_APP_IMAGE = WM_APP + 1, WM_APP_MODEL, WM_APP_THUMB, WM_APP_PRELOAD, WM_APP_IMAGE_R, WM_APP_MODEL_R, WM_APP_BG, WM_APP_BG_PROGRESS, WM_APP_BG_STAGE, WM_APP_UPD, WM_APP_HEAL, WM_APP_RENAME, WM_APP_EDIT, WM_APP_FIELD };

struct FileEntry {
    std::wstring path, name, ext;
    Kind kind = Kind::None;
    uint64_t size = 0;
    FILETIME mtime{};
};

enum class Mode { Empty, Image, Model };
enum class EditPanel { None, Crop, Adjust, Bg, Heal };
enum class DragKind { None, Pan, Draw, Orbit, PanModel, Crop, MoveShape, ResizeShape, BgBrush, BgArea, HealBrush, Select };

struct Toast { std::wstring text; bool error; DWORD t0; };

struct ModalButton { std::wstring label; Action action; bool primary = false; bool danger = false; };
struct Modal {
    int kind = 0;                 // 0 none, 1 settings, 2 about, 3 resize, 4 confirm, 5 feature guide, 6 rename, 7 Google AI key
    std::wstring title, message;
    std::vector<ModalButton> buttons;
};

// a real edit control (for the Korean IME) placed inside our own drawing (aipanel.cpp)
struct TextField {
    HWND hwnd = nullptr;
    HFONT font = nullptr;
    HBRUSH brush = nullptr;
    D2D1_RECT_F rect{};
    void open(HWND parent, const std::wstring& text, bool password, int limit);
    void place(const D2D1_RECT_F& r); // shows it there; Enter and Esc arrive as WM_APP_FIELD
    void hide();
    void close();
    std::wstring text() const;
};

bool readPixels(IWICBitmap* b, std::vector<uint8_t>& px, UINT& w, UINT& h);
ComPtr<IWICBitmap> makeBitmap(const std::vector<uint8_t>& px, UINT w, UINT h); // premultiplied BGRA

class App {
public:
    bool create(HINSTANCE inst, const std::wstring& file);
    LRESULT proc(HWND h, UINT m, WPARAM w, LPARAM l);
    HWND hwnd = nullptr;

    // ---------------------------------------------------------------- state
    std::vector<FileEntry> files;
    std::wstring container; // archive being browsed like a folder ("" = ordinary folder)
    int index = -1;
    FileEntry cur;
    Mode mode = Mode::Empty;
    uint64_t seq = 0;
    bool loading = false;
    DWORD loadStart = 0;
    std::string errorKey;
    std::wstring loadingLabel;

    ImageDoc doc;
    ImageView view;
    Markup markup;
    bool editMode = false; // markup, selections and pixel edits are one mode
    EditPanel panel = EditPanel::None;
    Adjust adj;
    Effects fx;
    bool fxActive = false;
    std::vector<EditSnapshot> editUndo, editRedo;
    uint32_t editRedoRev = 0; // markup.rev after the last undo: a new mark ends the redo list
    bool editDirty = false;
    D2D1_RECT_F crop{};
    int cropAspect = 0, cropHandle = -1;
    ExifInfo exif;
    Histogram hist;

    // compare mode: left pane = doc/view/index, right pane = docR/viewR/indexR (zoom & pan stay in sync)
    bool compare = false;
    int indexR = -1;
    ImageDoc docR;
    ImageView viewR;
    uint64_t seqR = 0;
    bool loadingR = false;
    std::string errorR;
    D2D1_RECT_F rcPaneL{}, rcPaneR{};
    static constexpr uint32_t kCmpLeft = 0x5AB4FF, kCmpRight = 0xFF453A;
    void toggleCompare(int on = -1);
    void showRight(int k);
    void setRight(const std::shared_ptr<DecodedImage>& img, const std::wstring& path);
    void goCompare(int d);
    int nextImage(int from, int dir) const;
    template <class F> void eachView(F f) { f(view, compare ? rcPaneL : rcViewport); if (compare && docR.loaded()) f(viewR, rcPaneR); }
    void zoomViews(float factor, float x, float y, bool animate);
    void setFitMode(int m);
    void drawComparePane(ImageDoc& d, ImageView& v, const D2D1_RECT_F& pane, uint32_t color, int idx, bool loadingPane, const std::string& err);
    std::vector<std::pair<int, D2D1_RECT_F>> stripHits;
    float stripFrom = 0;
    DWORD stripT0 = 0;

    ModelView mv;
    ModelView mvR;               // right pane when comparing two 3D files
    bool compareModels = false;  // compare mode is showing 3D files
    void allModels(const std::function<void(ModelView&)>& f); // mv, plus mvR while comparing
    void showRightModel(int k);
    void onModelLoadedR(uint64_t s, DvModel* m, const std::string& err);
    // section view (shared by both panes)
    bool section = false, secFlip = false;
    int secAxis = 2;
    float secPos = .5f;
    void toggleSection(int on = -1);
    void applySection();
    void drawSectionBar();
    // distance measurement
    bool measuring = false;
    struct Measurement { ModelView::Hit a, b; bool right = false; int color = 0; };
    int measColor = 0; // next colour in the measurement palette
    std::vector<Measurement> measures;
    ModelView::Hit measA, hover3d;
    bool measARight = false, hoverRight = false;
    void toggleMeasure(int on = -1);
    bool measCapture = false;   // drawMeasure draws only the finished lines (capture overlay)
    int measCaptureSide = 0;

    // 3D notes: arrows from a picked face / edge / vertex to a callout with text and a picture.
    // The anchor lives in the file's coordinates; the callout keeps a screen offset, so it stays readable while orbiting.
    struct Note3D {
        V3 model;
        int snap = 0;
        float dx = 80, dy = -70;      // callout centre relative to the anchor (DIPs)
        std::wstring text;
        int color = 0;
        float font = 13;              // text size (DIPs)
        float scale = 1;              // callout size: text width and picture size
        ComPtr<IWICBitmap> img;       // optional picture (long side <= 480 px)
        std::string png;              // the picture encoded, for the notes file
        ComPtr<ID2D1Bitmap1> bmp;     // GPU copy (lazy)
        bool hidden = false;          // behind the model from this camera
        uint32_t id = 0;
    };
    std::vector<Note3D> notes;
    bool noting = false;              // note mode: clicking the model adds a note
    int noteEdit = -1;                // note in the editor card
    uint32_t noteNextId = 1;
    float noteDefFont = 13, noteDefScale = 1; // new notes start like the last one edited
    float noteResizeD0 = 1, noteResizeS0 = 1;
    HWND noteEditHwnd = nullptr;
    HFONT noteFont = nullptr;
    HBRUSH noteEditBrush = nullptr;
    WNDPROC noteEditProc0 = nullptr;
    D2D1_RECT_F noteCardRect{}, noteEditRect{};
    float noteDragX = 0, noteDragY = 0, noteDragDX = 0, noteDragDY = 0;
    bool noteDragMoved = false;
    uint32_t notePoint = 0; // the note whose point is being dragged
    void dragNotePoint(uint32_t id, const D2D1_RECT_F& pane, float x, float y, bool first);
    DWORD noteVisTick = 0;
    std::wstring notesFile;           // where this model's notes are kept
    bool notesLoadedFor(const std::wstring& path) const { return notesKey == path; }
    std::wstring notesKey;
    void toggleNotes(int on = -1);
    void loadNotes();
    void saveNotes();
    void addNoteAt(float x, float y);
    void openNoteEditor(int i);
    void closeNoteEditor();
    void deleteNote(int i);
    void noteImageFromFile(int i);
    bool noteImageFromClipboard(int i);
    void setNoteImage(int i, ComPtr<IWICBitmap> img);
    void layoutNoteEditor();
    void drawNotes(bool capture, D2D1_RECT_F pane);
    void drawNoteCard();
    void updateNoteVisibility(bool force);
    LRESULT noteEditMsg(HWND h, UINT m, WPARAM w, LPARAM l);

    // 3D capture: what the viewer shows, saved next to the model and opened in a new window to mark up
    bool capMenu = false;
    D2D1_RECT_F capBtnRect{};
    ComPtr<IWICBitmap> renderCapture();
    void capture3d(int action); // 0 save + (open), 1 copy, 2 save as
    void drawCaptureMenu();

    // clipboard picture: into the current picture (a movable, resizable markup layer) or as a new picture
    void pasteImage();
    void pasteIntoCurrent(ComPtr<IWICBitmap> img);
    void pasteAsNew(ComPtr<IWICBitmap> img);
    // updates (GitHub installs; Store packages update through the Store)
    struct UpdResult { bool ok = false; upd::Info info; std::wstring path; std::string err; };
    int updState = 0;      // 0 idle, 1 checking, 2 up to date, 3 available, 4 downloading, 5 check failed
    upd::Info updInfo;
    bool updBanner = false, updManual = false;
    float updProgress = 0;
    std::shared_ptr<std::atomic<bool>> updCancel;
    void scheduleUpdateCheck();
    void checkForUpdate(bool manual);
    void onUpdateMsg(WPARAM kind, LPARAM l);
    void startUpdate();
    void drawUpdateBar();

    // AI background removal: the AI mask opens the editor panel (EditPanel::Bg) for refinement
    bool bgBusy = false, bgDownloading = false;
    bool bgCutout = false; // current picture had its background removed: show the checkerboard
    float bgProgress = 0;
    int bgKind = 0;        // what the running job is for (see BgJob)
    uint64_t bgSeq = 0;
    std::shared_ptr<std::atomic<bool>> bgCancel;
    struct BgJob;          // worker result (bgpanel.cpp)
    void removeBackground();
    void startBgJob(int kind, bool download, WICRect roi = {});
    void onBgJob(BgJob* job);
    BgEdit bge;
    int bgTool = 0;        // 0 pan, 1 keep brush, 2 erase brush, 3 pick objects, 4 area
    float bgBrush = 48;    // brush diameter in screen DIPs
    uint64_t bgSession = 0;
    bool bgStageBusy = false, bgStageDirty = false;
    BgParams bgStageReq;   // parameters of the last stage started
    BgEdit::Rect bgStrokeRect;
    D2D1_POINT_2F bgLast{}, bgAreaA{}, bgAreaB{};
    void startBgStage();
    void onBgStage(uint64_t gen, BgStage* st);
    void bgParamsChanged();
    void bgShow(const BgEdit::Rect& r);
    void bgShowAll() { bgShow({0, 0, bge.W(), bge.H()}); }
    void applyBg();
    void closeBg(bool restore);
    void bgUndo();
    void bgPickObject(float x, float y);
    void drawBgPanel();
    void drawBgOverlay();
    bool bgCheckerboard() const { return bgCutout || (panel == EditPanel::Bg && bge.p.bgMode == 0 && !bge.showMask); }
    void drawBgBusy();
    bool ownsPixels() const { return panel == EditPanel::Bg || panel == EditPanel::Heal; } // the panel shows its own preview

    // ------------------------------------------------------------ the editor (editor.cpp)
    bool marking() const { return editMode && panel == EditPanel::None; } // the tool of the column is in use
    bool pixelsBusy() const { return ownsPixels() || jobBusy || bgBusy; } // the picture must not be changed now
    static constexpr int kGroups = 5; // outlines (rectangle, ellipse, lasso), smart selection, shapes, hiding, turning (no tools)
    Tool groupTool[kGroups] = {Tool::SelRect, Tool::QuickSel, Tool::Arrow, Tool::Mosaic, Tool::Hand}; // last used
    static const std::vector<Tool>& groupTools(int g);
    void cycleGroup(int g);
    int railMenu = -1; // group whose tools are listed next to the column
    D2D1_RECT_F rcRail{}, railMenuAt{}, rcRailMenu{};
    std::vector<std::pair<int, D2D1_RECT_F>> railCells;
    void drawRailMenu();
    void drawEditBar(float cx, float top);
    void rotateEdit(int deg);
    void flipEdit(bool horizontal);
    EditSnapshot snapshot();
    void restore(EditSnapshot& s);
    bool canUndo() { return markup.canUndo() || !editUndo.empty(); }
    bool canRedo();
    void undoStep();
    void redoStep();
    void commitPixels(ComPtr<IWICBitmap> out);

    // selection
    Selection sel, selBase; // selBase: what was selected when the drag began
    SelOp selOp = SelOp::Replace, selDragOp = SelOp::Replace;
    int selTol = 32;
    bool selContig = true;
    float selBrush = 40, selFeather = 0; // brush diameter in screen DIPs, soft edge in picture pixels
    uint32_t selColor = 0xFFFFFF;
    D2D1_POINT_2F selA{}, selB{};
    std::vector<SelPt> lasso;
    Mask brushMask;
    QuickSelect quick;
    SelRect selPicBox;
    ComPtr<ID2D1PathGeometry> selGeo;
    uint32_t selGeoVer = 0;
    ID2D1Geometry* selPath();
    void resetSelection();
    SelOp selKeyOp() const;
    void selDown(float x, float y);
    void selMove(float x, float y);
    void selUp(float x, float y);
    void selectObject(WICRect box); // bgpanel.cpp
    void onObjectMask(const Mask& m);
    void selAll();
    void selInvert();
    void selNone();
    Mask softMask(float atLeast = 0) const;
    void selFill(int kind);
    ComPtr<IWICBitmap> selPicture();
    void selCopy();
    void selToLayer();
    void selCrop();
    void drawSelection();
    void drawSelBar();

    // work on the pixels in a worker thread
    struct EditJob;
    int jobBusy = 0; // 1 filling, 2 waiting for the AI service
    uint64_t jobGen = 0;
    DWORD jobStart = 0;
    void cancelJob();
    void onEditJob(EditJob* job);
    static void postEditJob(HWND hw, uint64_t gen, std::vector<uint8_t> px, UINT w, UINT h, const std::string& err, const std::wstring& detail, bool badKey);

    // edits by prompt through Google's service (aipanel.cpp)
    bool aiOpen = false;
    ComPtr<IWICBitmap> aiResult; // the last answer, while it can be tried again
    std::wstring aiPrompt;
    TextField aiField, keyField;
    bool aiFresh();
    void openAi();
    void closeAi();
    void runAi(bool again);
    void reportAi();
    void openAiKey();
    void saveAiKey();
    void drawAiCard();
    void drawAiKey(const D2D1_RECT_F& card);

    // mark removal (EditPanel::Heal, healpanel.cpp); the brush size is shared with the background panel
    struct HealResult;
    HealEdit heal;
    int healTool = 1;      // 0 pan, 1 paint, 2 unpaint
    int healBusy = 0;      // 1 looking for a mark, 2 filling: the pixels stay as they are meanwhile
    int healThen = 0;
    uint64_t healGen = 0;
    std::shared_ptr<std::atomic<bool>> healCancel;
    D2D1_POINT_2F healLast{};
    HealRect healStrokeRect;
    void beginHeal();
    void healFind();
    void healRun(int then);
    void onHealResult(HealResult* r);
    void healShow(const HealRect& r);
    void healUndo();
    void applyHeal();
    void closeHeal(bool restore);
    void drawHealPanel();
    void drawHealOverlay();

    // feature guide (tour.cpp)
    std::vector<int> tourOrder;
    int tourPage = 0;
    void openTour(bool whatsNew);
    void tourOnStart();
    void tourGo(int d);
    void drawTour(const D2D1_RECT_F& card);

    // a thumbnail dragged into another program
    int stripPress = -1;       // thumbnail under the pressed left button
    bool draggingOut = false;
    void dragOut(int k);
    void pickMeasure(float x, float y, bool commit);
    void drawMeasure();
    std::wstring lengthText(float v) const;
    bool hintGone = false;

    ThumbService thumbs;
    std::map<std::wstring, ComPtr<ID2D1Bitmap1>> thumbBmp;
    std::map<std::wstring, bool> thumbFailed;
    float stripScroll = 0, stripTarget = 0;
    bool stripUser = false;

    std::vector<Toast> toasts;
    Modal modal;
    std::wstring fieldW, fieldH;
    int focusField = 0;
    bool keepRatio = true;

    bool fullscreen = false;
    WINDOWPLACEMENT savedPlacement{sizeof(WINDOWPLACEMENT)};
    LONG savedStyle = 0;
    bool dropHover = false;
    bool mouseInViewport = false;
    float infoScroll = 0;
    // auto-hiding chrome: side arrows always; toolbar + filmstrip in the immersive "fill" mode
    struct Reveal {
        DWORD shown = 0, until = 0;
        bool on = false;
        void poke(DWORD now, DWORD ms = 3000) { if (!on || now >= until) shown = now; on = true; until = now + ms; }
        void hide(DWORD now) { if (on && until > now) until = now; }
        float alpha(DWORD now) const {
            if (!on) return 0;
            if (now < until) return std::min(1.f, (now - shown) / 140.f);
            return now - until < 260 ? 1.f - (now - until) / 260.f : 0.f;
        }
        bool animating(DWORD now) const { return on && ((now < until && now - shown < 140) || (now >= until && now - until < 260)); }
    } navRv, barRv, stripRv, pillRv;
    bool immersive() const;
    // slideshow (compare mode: both panes step to their next image)
    bool slideshow = false, slidePaused = false;
    void toggleSlideshow(int on = -1);
    void setSlideDelay(int sec);
    void slideStep();
    void armSlideTimer();
    void drawSlidePill();
    // colour picker (eyedropper)
    bool picking = false, pickShown = false, hoverOk = false;
    uint32_t pickRgb = 0, hoverRgb = 0;
    void togglePicker(int on = -1);
    bool sampleAt(float x, float y, uint32_t& rgb);
    void drawPicker();
    void copyText(const std::wstring& t);
    void togglePin();
    void pokeChrome(float x, float y);
    void armChromeTimer();

    // caption buttons (custom title bar)
    int capHover = 0, capPress = 0;

    // input
    DragKind drag = DragKind::None;
    float lastX = 0, lastY = 0, downX = 0, downY = 0;
    bool spaceDown = false;

    // pending async results
    std::mutex pendMx;
    struct PendingImage { uint64_t seq = 0; bool ok = false; std::shared_ptr<DecodedImage> img; std::string err; std::wstring path; } pendImg;
    std::map<std::wstring, std::shared_ptr<DecodedImage>> cache;  // decoded neighbours
    std::vector<std::wstring> cacheOrder;
    bool preloadBusy = false;
    std::map<std::wstring, bool> preloadFailed;

    ComPtr<ID2D1Bitmap1> markBmp;    // app mark for empty state / about

    // ---------------------------------------------------------------- layout (DIPs)
    D2D1_RECT_F rcTitle{}, rcStage{}, rcViewport{}, rcSide{}, rcStrip{};
    void layout();
    float titleH() const { return fullscreen ? 0.f : 44.f; }

    // ---------------------------------------------------------------- frame
    void paint();
    void requestPaint() { InvalidateRect(hwnd, nullptr, FALSE); }
    bool needsAnimation();
    void ensureTimer();
    bool timerOn = false;

    // drawing (draw.cpp)
    void drawBackground();
    void drawTitlebar();
    void drawEmpty();
    void drawImageStage();
    void drawModelStage();
    void drawGizmo();
    D2D1_RECT_F drawPrintButton(const char* key, float right, float bottom);
    void drawUvButton();
    D2D1_RECT_F rcUv{}; // where the UV printing button is (empty while hidden)
    void drawToolbars();
    void drawRail();
    void drawCropOverlay();
    void drawAdjustPanel();
    void drawInfoPanel();
    void drawFilmstrip();
    void drawStatus();
    void drawNav();
    void drawLoading();
    void drawModal();
    void drawToasts();
    void drawDrop();
    struct TbItem {
        enum T { Btn, Sep, Zoom, Swatches, Width, Primary, Slider } type = Btn;
        const char* icon = nullptr;
        const char* tip = nullptr;
        Action action;
        bool on = false, enabled = true;
        const wchar_t* label = nullptr;
        float val = 0, mn = 0, mx = 1;   // Slider; its name is `tip`
        std::function<void(float)> set;
        bool compact = false;            // a slider without its name
    };
    TbItem sliderItem(const char* key, float v, float mn, float mx, std::function<void(float)> set);
    float toolbarWidth(const std::vector<TbItem>& items);
    void toolbar(uint64_t id, const std::vector<TbItem>& items, float cx, float top);

    // ---------------------------------------------------------------- actions (actions.cpp)
    void openDialog();
    void openPath(const std::wstring& p);
    void listFolder(const std::wstring& p);
    bool openArchive(const std::wstring& archive);
    bool openContainer(const std::wstring& c);
    void goFolder(int d);
    std::wstring homeDir() const; // folder that holds the current file (or its archive)
    void show(int i, bool force = false);
    void go(int d);
    void onImageDecoded();
    void onModelLoaded(uint64_t s, DvModel* m, const std::string& err);
    void startPreload();
    void applyTheme();
    void applyLanguage();
    void toast(const std::wstring& t, bool err = false);
    void toggleEdit(int on = -1);
    void toggleFullscreen();
    void toggleInfo();
    void setTool(Tool t);
    void saveAs();
    void copyImage();
    bool untouched(); // what is on screen is exactly the file
    void open3dPrint();
    void saveScreenshot();
    bool notesInOutput = true; // saving over the picture itself keeps notes as notes (no double copy)
    bool startMarkup = false; // opened from a 3D capture: go straight to markup
    void refreshFolder();
    ComPtr<IWICBitmap> composite(bool white, bool withMarkup = true, bool withEffects = true);
    ComPtr<IWICBitmap> compositeRight();
    void pushEdit();
    void bakeOrientationIntoImage();
    void beginCrop();
    void applyCrop();
    void beginAdjust();
    void applyAdjust();
    void openResize();
    void applyResize();
    void afterPixelEdit(bool keepView = false);
    void confirm(const std::wstring& title, const std::wstring& msg, std::vector<ModalButton> buttons);
    void guardUnsaved(Action proceed);
    uint64_t cacheBytes = 0;
    void openSettings() { modal = Modal{}; modal.kind = 1; cacheBytes = thumbCacheBytes(); }
    void openAbout() { modal = Modal{}; modal.kind = 2; }
    void closeModal() { closeRename(); keyField.close(); modal = Modal{}; }
    // fileops.cpp: the file on screen
    HWND renameHwnd = nullptr; // name field (a real edit control, for the Korean IME)
    HFONT renameFont = nullptr;
    HBRUSH renameBrush = nullptr;
    D2D1_RECT_F renameRect{};
    std::wstring renamePath;
    bool menuPress = false; // the right button went down where a click opens the file menu
    bool canManageFile(bool tell);
    void askDelete();
    void deleteFile(const std::wstring& path);
    void showNothing();
    void askRename();
    void applyRename();
    void closeRename();
    void drawRename(const D2D1_RECT_F& c);
    COLORREF renameBack() const;
    void fileMenu(float x, float y);
    void showInFolder();
    void copyFile();
    ComPtr<IDataObject> fileObject(const std::wstring& path);
    void updateTitle();
    std::wstring statusText();
    void requestThumbs();

    // ---------------------------------------------------------------- input (window.cpp)
    void onMouseDown(float x, float y, int button, WPARAM keys);
    void onMouseMove(float x, float y, WPARAM keys);
    void onMouseUp(float x, float y, int button);
    void onWheel(float x, float y, float delta, bool ctrl, bool horizontal);
    void onDoubleClick(float x, float y);
    bool onKey(UINT vk, bool down);
    void onChar(wchar_t c);
    int cropHitTest(float x, float y);
    LRESULT hitTestNC(int x, int y);
};

extern App A;

} // namespace dv
