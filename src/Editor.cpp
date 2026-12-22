// Ringo Win32 editor: rendered face (Cycles, rig L1), live 4 UI KIT top bar, one in-client overlay for
// every menu, picker and dialog, and the kit control contract. Geometry: src/Layout.h,
// generated with assets/studio/face.json by tools/manifest.py. Bar: assets/studio/BarLayout.h,
// generated from the kit's own layoutBar(). Nothing here runs on the audio thread.
#include "Presets.h"
#include "Layout.h"
#include "public.sdk/source/common/pluginview.h"
#include "pluginterfaces/gui/iplugviewcontentscalesupport.h"
#include "pluginterfaces/vst/ivstcontextmenu.h"
#include "pluginterfaces/vst/ivstplugview.h"
#include "pluginterfaces/vst/ivsteditcontroller.h"
#include "TopBarTokens.h"
#include "PresetMenuTokens.h"
#include "BarLayout.h"
#include "Surface.h"
#include <windows.h>
#include <windowsx.h>
#include <gdiplus.h>
#include <shlwapi.h>
#include <shlobj.h>
#include <shellapi.h>
#include <commdlg.h>
#include <algorithm>
#include <array>
#include <cstdio>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>
extern HINSTANCE ghInst;
namespace ringo {
using std::wstring;
using namespace layout;
namespace bar = four::ui::topbar;
namespace menu = four::ui::presetmenu;
constexpr int kBarH = int(four::ui::topbar::kBarHeight);
using Gdiplus::Color;
using Gdiplus::RectF;
using Gdiplus::PointF;

// ---------------------------------------------------------------- resources
enum Res {
    kFontNarrow = 2, kFontMono = 3, kFontExpanded = 4,
    kFaceBase1 = 10, kFaceLit1, kFaceChar1, kFaceBase2, kFaceLit2, kFaceChar2,
    kDial1 = 20, kDial2 = 24, kMark = 30
};
struct Image {
    int w = 0, h = 0;
    std::vector<uint32_t> px; // BGRA, opaque except the mark
};
static std::shared_ptr<Image> decode(int id) {
    auto r = FindResourceW(ghInst, MAKEINTRESOURCEW(id), RT_RCDATA);
    if (!r)
        return nullptr;
    auto data = LockResource(LoadResource(ghInst, r));
    DWORD size = SizeofResource(ghInst, r);
    auto stream = SHCreateMemStream((const BYTE *)data, size);
    if (!stream)
        return nullptr;
    std::shared_ptr<Image> out;
    {
        Gdiplus::Bitmap bmp(stream);
        if (bmp.GetLastStatus() == Gdiplus::Ok) {
            out = std::make_shared<Image>();
            out->w = int(bmp.GetWidth()), out->h = int(bmp.GetHeight());
            out->px.resize(size_t(out->w) * out->h);
            Gdiplus::BitmapData bd{};
            Gdiplus::Rect all(0, 0, out->w, out->h);
            bd.Width = out->w, bd.Height = out->h, bd.Stride = out->w * 4;
            bd.PixelFormat = PixelFormat32bppARGB, bd.Scan0 = out->px.data();
            if (bmp.LockBits(&all, Gdiplus::ImageLockModeRead | Gdiplus::ImageLockModeUserInputBuf,
                             PixelFormat32bppARGB, &bd) == Gdiplus::Ok)
                bmp.UnlockBits(&bd);
            else
                out.reset();
        }
    }
    stream->Release();
    return out;
}
// Immutable images are shared between editor instances and released with the last one.
struct Library {
    std::shared_ptr<Image> face[2][3], dial[2][4], mark;
    HANDLE fonts[3]{};
    ULONG_PTR gdip = 0;
    Gdiplus::PrivateFontCollection *collections[3]{};
    Gdiplus::FontFamily *narrow = nullptr, *mono = nullptr, *expanded = nullptr;
    Outlines narrowText, monoText;
    bool ok = false;
    Library() {
        // GDI+ stays started for the module's lifetime: the C++ wrapper caches StringFormat objects in
        // statics that would dangle after a shutdown and restart when the editor is reopened.
        static ULONG_PTR token = [] {
            ULONG_PTR t = 0;
            Gdiplus::GdiplusStartupInput startup;
            Gdiplus::GdiplusStartup(&t, &startup, nullptr);
            return t;
        }();
        gdip = token;
        // One private collection per embedded font: each holds exactly one family, so nothing depends on
        // how GDI+ reports family names.
        Gdiplus::FontFamily **slots[] = {&narrow, &mono, &expanded};
        for (int i = 0; i < 3; ++i) {
            auto r = FindResourceW(ghInst, MAKEINTRESOURCEW(kFontNarrow + i), RT_RCDATA);
            if (!r)
                continue;
            auto data = LockResource(LoadResource(ghInst, r));
            DWORD size = SizeofResource(ghInst, r), n = 0;
            fonts[i] = AddFontMemResourceEx(data, size, nullptr, &n);
            collections[i] = new Gdiplus::PrivateFontCollection;
            if (collections[i]->AddMemoryFont(data, INT(size)) != Gdiplus::Ok)
                continue;
            int found = 0;
            Gdiplus::FontFamily fam[1];
            if (collections[i]->GetFamilyCount() >= 1 && collections[i]->GetFamilies(1, fam, &found) == Gdiplus::Ok && found == 1)
                *slots[i] = fam[0].Clone();
        }
        mark = decode(kMark);
        auto shapes = [](Outlines &o, Gdiplus::FontFamily *f, int id) {
            auto r = FindResourceW(ghInst, MAKEINTRESOURCEW(id), RT_RCDATA);
            o.use(f, r ? LockResource(LoadResource(ghInst, r)) : nullptr, r ? SizeofResource(ghInst, r) : 0);
        };
        shapes(narrowText, narrow, kFontNarrow), shapes(monoText, mono, kFontNarrow + 1);
        ok = mark && narrow && mono;
    }
    // Decode one render scale's face states and dial atlases on first use; the other scale stays packed.
    bool ensure(int s) {
        if (ready[s])
            return true;
        bool good = true;
        for (int k = 0; k < 3; ++k) {
            face[s][k] = decode((s ? kFaceBase2 : kFaceBase1) + k);
            good = good && face[s][k] && face[s][k]->w == kWidth * (s + 1);
        }
        for (int k = 0; k < 4; ++k) {
            dial[s][k] = decode((s ? kDial2 : kDial1) + k);
            good = good && dial[s][k] && dial[s][k]->w == 11 * kDialTile * (s + 1);
        }
        return ready[s] = good;
    }
    bool ready[2]{};
    ~Library() {
        narrowText.clear(), monoText.clear();
        delete narrow;
        delete mono;
        delete expanded;
        for (auto *c : collections)
            delete c;
        for (auto f : fonts)
            if (f)
                RemoveFontMemResourceEx(f);
        for (auto &s : face)
            for (auto &f : s)
                f.reset();
        for (auto &s : dial)
            for (auto &f : s)
                f.reset();
        mark.reset();
    }
    static std::shared_ptr<Library> get() {
        static std::weak_ptr<Library> shared;
        auto p = shared.lock();
        if (!p)
            shared = p = std::make_shared<Library>();
        return p;
    }
};

// ---------------------------------------------------------------- helpers
constexpr uint32_t kInk = 0xFF000000, kPlateBase = 0xFFC7C1B5, kAmber = 0xFFFFB347, kScreen = 0xFFFFA940;
static Color argb(uint32_t c, float alpha = 1) {
    return Color(BYTE(((c >> 24) & 255) * alpha), BYTE(c >> 16), BYTE(c >> 8), BYTE(c));
}
static bool intersects(Box a, Box b) {
    return a.x < b.x + b.w && b.x < a.x + a.w && a.y < b.y + b.h && b.y < a.y + a.h;
}
static wstring upper(wstring s) {
    for (auto &c : s)
        c = wchar_t(towupper(c));
    return s;
}
static wstring fmt(const wchar_t *f, double x) {
    wchar_t b[64];
    swprintf(b, 64, f, x);
    return b;
}
static wstring minus(wstring s) { // true minus sign in displayed values
    for (auto &c : s)
        if (c == L'-')
            c = L'−';
    return s;
}
struct Field { // minimal single-line text entry
    wstring text;
    bool all = false;
    void key(WPARAM k) {
        if (k == VK_BACK) {
            if (all)
                text.clear();
            else if (!text.empty())
                text.pop_back();
            all = false;
        }
    }
    void put(wchar_t c) {
        if (all)
            text.clear(), all = false;
        if (c >= 32 && text.size() < 48)
            text += c;
    }
};

// Typed entry (kit controls spec §4): optional sign, true minus, decimal, unit, k multiplier.
static bool parseNumber(wstring s, double &out) {
    for (auto &c : s)
        if (c == L'−')
            c = L'-';
    while (!s.empty() && iswspace(s.back()))
        s.pop_back();
    size_t i = 0;
    while (i < s.size() && iswspace(s[i]))
        ++i;
    s = s.substr(i);
    if (s.empty())
        return false;
    wchar_t *end = nullptr;
    double v = wcstod(s.c_str(), &end);
    if (end == s.c_str() || !std::isfinite(v))
        return false;
    wstring rest = end;
    while (!rest.empty() && iswspace(rest[0]))
        rest.erase(0, 1);
    for (auto &c : rest)
        c = wchar_t(towlower(c));
    if (!rest.empty() && rest[0] == L'k')
        v *= 1000, rest.erase(0, 1);
    while (!rest.empty() && iswspace(rest[0]))
        rest.erase(0, 1);
    if (!(rest.empty() || rest == L"%" || rest == L"x" || rest == L"×"))
        return false;
    out = v;
    return std::isfinite(v);
}
static bool parseMeter(const wstring &s, int &n, int &d) {
    size_t slash = s.find(L'/');
    if (slash == wstring::npos)
        return false;
    wchar_t *e1 = nullptr, *e2 = nullptr;
    wstring a = s.substr(0, slash), b = s.substr(slash + 1);
    long x = wcstol(a.c_str(), &e1, 10), y = wcstol(b.c_str(), &e2, 10);
    auto blank = [](const wchar_t *p) {
        while (*p && iswspace(*p))
            ++p;
        return !*p;
    };
    if (e1 == a.c_str() || e2 == b.c_str() || !blank(e1) || !blank(e2) || x < 1 || x > 32 || y < 1 || y > 32)
        return false;
    n = int(x), d = int(y);
    return true;
}
// Ordered partitions of N into twos and threes (the musical groupings), Auto first.
static std::vector<uint32_t> partitions(int n) {
    std::vector<uint32_t> out;
    uint32_t automatic = autoGroup(n);
    out.push_back(0);
    std::vector<uint32_t> all;
    std::vector<int> parts;
    std::function<void(int)> walk = [&](int left) {
        if (all.size() > 64)
            return;
        if (left == 0) {
            uint32_t m = 0;
            int at = 0;
            for (int p : parts)
                m |= 1u << at, at += p;
            all.push_back(m);
            return;
        }
        for (int p : {2, 3})
            if (p <= left) {
                parts.push_back(p);
                walk(left - p);
                parts.pop_back();
            }
    };
    if (n >= 4)
        walk(n);
    auto count3 = [&](uint32_t m) {
        int c = 0, last = 0;
        for (int i = 1; i <= n; ++i)
            if (i == n || (m >> i & 1))
                c += (i - last) == 3, last = i;
        return c;
    };
    int want = count3(automatic);
    std::stable_sort(all.begin(), all.end(),
                     [&](uint32_t a, uint32_t b) { return std::abs(count3(a) - want) < std::abs(count3(b) - want); });
    for (uint32_t m : all)
        if (m != automatic && out.size() < 6)
            out.push_back(m);
    return out;
}
static wstring partitionText(uint32_t mask, int n) {
    wstring s;
    int last = 0;
    for (int i = 1; i <= n; ++i)
        if (i == n || (mask >> i & 1)) {
            if (!s.empty())
                s += L"+";
            s += std::to_wstring(i - last);
            last = i;
        }
    return s;
}

// ---------------------------------------------------------------- editor
// Messages of the test host (tests/host.cpp). A DAW never sends them.
constexpr UINT kProbeRebuild = WM_APP + 4, kProbeTime = WM_APP + 5;
static const ViewRect faceRect{0, 0, kWidth, kHeight};
constexpr const wchar_t *titles[2][4] = {{L"SWING", L"CHOP", L"VARIATION", L"GATE"},
                                         {L"COLOUR", L"PUNCH", L"THICKNESS", L"CLARITY"}};
enum Target { // focus and hit targets on the face, in visual order
    tView, tMix, tClickIn, tRegenerate, tLock, tEvolve, tSync, tClickOut, tInput, tClock, tOutput, tRhythm, tCharBank,
    tCharIn, tKnob0, tKnob1, tKnob2, tKnob3, tFaceCount
};
static Box targetBox(int t) {
    switch (t) {
    case tView: return {136, 106, 300, 22};
    case tMix: return {640, 106, 184, 24};
    case tClickIn: return kInClick;
    case tRegenerate: return kRegenerate;
    case tLock: return kLock;
    case tEvolve: return kEvolve;
    case tSync: return kSync;
    case tClickOut: return kOutClick;
    case tInput: return kInput;
    case tClock: return kClock;
    case tOutput: return kOutput;
    case tRhythm: return kRhythm;
    case tCharBank: return kCharacterBank;
    case tCharIn: return kCharacterIn;
    default: {
        int i = t - tKnob0;
        return {kKnobX[i] - 56, kKnobY - 56, 112, 112};
    }
    }
}
static const char *barKeys[] = {"prev", "next", "preset", "save", "revert", "a", "b", "copy", "paste", "settings", "menu", "bypass"};
static Box barBox(const char *id) {
    for (auto &it : barItems)
        if (!strcmp(it.id, id))
            return {it.x, it.y, it.w, it.h};
    return {};
}

class Editor final : public CPluginView, public IPlugViewContentScaleSupport, public IParameterFinder {
    Plugin &proc;
    std::shared_ptr<Library> lib;
    HWND hwnd = nullptr;
    double scale = 1;
    int R = 1;        // artwork scale of the face buffer: 1 or 2
    int cw = 0, ch = 0; // device pixels of the client area
    // Drawing happens in four stages: artwork (face + dials, R scale) -> layer (device pixels, with the bar) ->
    // frame (layer + live content) -> window. Each stage is refreshed only where its inputs changed, and the window
    // always receives the frame at identical coordinates.
    std::vector<uint32_t> buffer, layer, glass;
    Surface frame;
    Resampler resampler;
    bool faceReady = false, barReady = false, stale = true;
    struct FaceKey {
        bool state[11]{};
        int dials[4]{};
        bool operator==(const FaceKey &) const = default;
    } faceKey;
    struct BarKey {
        int hover = -1, press = -1, focus = -1, active = 0;
        bool bypass = false, copied = false, edited = false;
        wstring name;
        bool operator==(const BarKey &) const = default;
    } barKey;
    // Everything a frame shows, captured once per compose. Audio-thread data never changes halfway through a frame.
    static constexpr int kTraceWidth = 664;
    struct Point {
        float lo[2], hi[2];
        bool cut;
        bool operator==(const Point &) const = default;
    };
    struct View {
        Values v{};
        Live live;
        int host = 0, revision = 1;
        float meters[2]{};
        ULONGLONG now = 0;
        std::array<Point, kTraceWidth> trace{};
    } view;
    Live lastLive; // newest coherent block
    Values shown{};
    int shownRevision = 1;
    bool blink = false;
    std::vector<uint32_t> paintTimes; // microseconds per composed frame, for the test host
    // interaction state
    int drag = -1, dragTarget = -1, wheel = -1, hover = -1, hoverBar = -1, pressBar = -1, focus = -1;
    bool keyboard = false; // the focus ring shows only while the keyboard is in use
    double lastX = 0, lastY = 0, held = 0, travel = 0;
    bool moved = false;
    ULONGLONG wheelUntil = 0, hoverSince = 0, flashUntil = 0, messageUntil = 0;
    double wheelAccum = 0;
    wstring message;
    // One overlay state owns the hit test, the keyboard and the drawing of everything the editor opens.
    enum class Overlay { None, Browser, Input, Output, Entry, Name, Delete, Settings, More } overlay = Overlay::None;
    struct Item {
        enum Kind { Row, Key, Mono, Field, Cell, Close, Star, Preset } kind;
        Box box;
        int id;
        wstring label;
        bool on = false, disabled = false;
    };
    enum ItemId { // plain keys first, indexed families after
        iField, iNDown, iNUp, iDDown, iDUp, iApply, iCancel, iClose, iSync,
        iTab = 10, iCategory = 20, iAction = 40, iRow = 60, iChip = 100, iCell = 200, iPart = 300, iPreset = 1000
    };
    int hoverItem = -1, focusItem = -1;
    bool hoverShown = false;
    unsigned shownCursor = 0;
    bool swallowDouble = false; // the click before was spent on an overlay
    bool eatChar = false;       // Space already pressed a key
    Field field, search;
    int entryParam = -1;
    bool renaming = false;
    // meter picker draft
    int draftN = 4, draftD = 4;
    uint32_t draftMask = 0;
    bool draftCustom = false, draftInvalid = false;
    // browser
    struct Entry {
        wstring name, path;
        int factory = -1, category = 0;
    };
    std::vector<Entry> entries;
    std::vector<int> visible;
    std::vector<wstring> favourites;
    int tab = 0, category = -1, selected = -1, scroll = 0, rowsVisible = 13;
    wstring folder, settingsDir;
    float meters[2]{};

    // ------------------------------------------------------------ parameters
    Values values() const { return proc.snapshot(); }
    Session &session() { return proc.session; }
    Slot &slot() { return proc.session.slot[proc.session.active]; }
    const Slot &slot() const { return proc.session.slot[proc.session.active]; }
    int bank() const { return proc.session.bank; }
    int knobParam(int i) const { return (bank() ? Colour : Swing) + i; }
    int revision() const { return proc.revision.load(); }
    bool edited(const Values &v) const { return v != slot().saved || revision() != slot().savedRevision; }
    // The sound of the active slot. It travels with the slot, never with a parameter, so the host is told separately
    // that the project changed.
    void setRevision(int r) {
        if (proc.revision.exchange(r) == r)
            return;
        slot().revision = r;
        if (auto *g = groupHandler()) {
            g->setDirty(true);
            g->release();
        }
        invalidateAll();
    }
    IComponentHandler2 *groupHandler() {
        FUnknownPtr<IComponentHandler2> h(proc.getComponentHandler());
        if (h)
            h->addRef();
        return h;
    }
    void write(int id, double x) {
        x = clamp(x, 0., 1.);
        proc.setParamNormalized(ParamID(id), x);
        proc.performEdit(ParamID(id), x);
    }
    void edit(int id, double x) { // one complete gesture
        proc.beginEdit(ParamID(id));
        write(id, x);
        proc.endEdit(ParamID(id));
        invalidateAll();
    }
    // A complete transaction: every value written inside one host group edit.
    void transaction(const std::vector<std::pair<int, double>> &changes) {
        auto *g = groupHandler();
        if (g)
            g->startGroupEdit();
        for (auto &[id, x] : changes)
            proc.beginEdit(ParamID(id));
        for (auto &[id, x] : changes)
            write(id, x);
        for (auto &[id, x] : changes)
            proc.endEdit(ParamID(id));
        if (g) {
            g->finishGroupEdit();
            g->release();
        }
        invalidateAll();
    }
    void apply(const Values &v) {
        std::vector<std::pair<int, double>> c;
        for (int i = 0; i < Count; i++)
            if (proc.getParamNormalized(ParamID(i)) != v[i])
                c.push_back({i, v[i]});
        if (!c.empty())
            transaction(c);
    }
    void endGestures() {
        if (drag >= 0) {
            int id = drag;
            drag = -1;
            proc.endEdit(ParamID(id));
        }
        if (wheel >= 0) {
            int id = wheel;
            wheel = -1;
            proc.endEdit(ParamID(id));
        }
        dragTarget = -1;
        if (hwnd && GetCapture() == hwnd)
            ReleaseCapture();
    }
    void say(const wstring &s, int ms = 1600) {
        message = s;
        messageUntil = GetTickCount64() + ms;
        invalidateAll();
    }

    // ------------------------------------------------------------ painting
    // There is one window-sized frame, so a change means one new frame. The region Windows asks for only ever
    // decides which of its pixels are copied.
    void invalidateAll() {
        stale = true;
        if (hwnd)
            InvalidateRect(hwnd, nullptr, FALSE);
    }
    static Box clipBox(Box a, Box b) {
        int x0 = std::max(a.x, b.x), y0 = std::max(a.y, b.y);
        int x1 = std::min(a.x + a.w, b.x + b.w), y1 = std::min(a.y + a.h, b.y + b.h);
        return {x0, y0, std::max(0, x1 - x0), std::max(0, y1 - y0)};
    }
    void copyFrom(const Image &img, Box b) {
        b = clipBox(b, {0, 0, kWidth, kHeight});
        int W = kWidth * R;
        for (int y = b.y * R; y < (b.y + b.h) * R; ++y)
            memcpy(&buffer[size_t(y) * W + size_t(b.x * R)], &img.px[size_t(y) * img.w + size_t(b.x * R)], size_t(b.w * R) * 4);
    }
    struct FaceState {
        Box box;
        int source;
    };
    static constexpr FaceState faceStates[11] = {
        {kStateClickIn, 1}, {kStateClickOut, 1}, {kStateRegenerate, 1}, {kStateLock, 1}, {kStateEvolve, 1},
        {kStateSync, 1}, {kStateFit, 1}, {kStateBankRhythm, 1}, {kStateBankCharacter, 1}, {kStateCharacter, 1},
        {kStateLegends, 2}};
    FaceKey faceNow() const {
        auto &v = view.v;
        FaceKey k;
        bool on[] = {v[ClickIn] >= .5, v[ClickOut] >= .5, view.now < flashUntil, v[Lock] >= .5, v[Evolve] >= .5,
                     v[Sync] >= .5, v[Fit] >= .5, bank() == 0, bank() == 1, v[Character] >= .5, bank() == 1};
        std::copy(std::begin(on), std::end(on), k.state);
        for (int i = 0; i < 4; ++i)
            k.dials[i] = frameOf(i, v);
        return k;
    }
    static Box dialBox(int i) { return {kKnobX[i] - kDialTile / 2, kKnobY - kDialTile / 2, kDialTile, kDialTile}; }
    void backing(const FaceKey &k, Box clip) {
        copyFrom(*lib->face[R - 1][0], clip);
        for (int i = 0; i < 11; ++i)
            if (k.state[i])
                copyFrom(*lib->face[R - 1][faceStates[i].source], clipBox(faceStates[i].box, clip));
        for (int i = 0; i < 4; ++i)
            if (intersects(clip, dialBox(i)))
                dial(i, k.dials[i], clip);
    }
    int frameOf(int i, const Values &v) const {
        int id = knobParam(i);
        if (id == Chop)
            return 40 * chopIndex(float(v[Chop]));
        return clamp(int(std::lround(v[id] * 120)), 0, 120);
    }
    // In-context dial frame over the backing, feathered only across stationary plate pixels.
    void dial(int i, int f, Box clip) {
        const Image &atlas = *lib->dial[R - 1][i];
        int T = kDialTile * R;
        int ox = (kKnobX[i] - kDialTile / 2) * R, oy = (kKnobY - kDialTile / 2) * R;
        int sx = (f % 11) * T, sy = (f / 11) * T;
        double c = T / 2.0 - .5;
        int W = kWidth * R;
        for (int y = 0; y < T; ++y) {
            int py = oy + y;
            if (py < clip.y * R || py >= (clip.y + clip.h) * R)
                continue;
            for (int x = 0; x < T; ++x) {
                int px = ox + x;
                if (px < clip.x * R || px >= (clip.x + clip.w) * R)
                    continue;
                double r = std::hypot(x - c, y - c) / R;
                if (r >= kFeatherOut)
                    continue;
                uint32_t a = atlas.px[size_t(sy + y) * atlas.w + sx + x];
                uint32_t &d = buffer[size_t(py) * W + px];
                if (r <= kFeatherIn) {
                    d = a;
                    continue;
                }
                double t = (r - kFeatherIn) / (kFeatherOut - kFeatherIn);
                int w = int(256 * (.5 + .5 * std::cos(3.14159265 * t)));
                auto mix = [&](int sh) {
                    int p = (a >> sh) & 255, q = (d >> sh) & 255;
                    return uint32_t((q + (((p - q) * w) >> 8)) & 255) << sh;
                };
                d = 0xFF000000u | mix(16) | mix(8) | mix(0);
            }
        }
    }
    // Refresh the artwork inside b and carry exactly the affected device pixels into the layer.
    void refreshFace(const FaceKey &k, Box b) {
        backing(k, b);
        int fw = std::min(cw, int(std::lround(kWidth * scale))), fh = std::min(ch, int(std::lround(kHeight * scale)));
        int x0 = clamp(int(std::floor(b.x * scale)) - 2, 0, fw), x1 = clamp(int(std::ceil((b.x + b.w) * scale)) + 2, 0, fw);
        int y0 = clamp(int(std::floor(b.y * scale)) - 2, 0, fh), y1 = clamp(int(std::ceil((b.y + b.h) * scale)) + 2, 0, fh);
        resampler.run(buffer.data(), kWidth * R, layer.data(), cw, x0, y0, x1, y1);
    }
    void renderFace() {
        auto k = faceNow();
        if (faceReady && k == faceKey)
            return;
        if (!faceReady) {
            std::fill(layer.begin(), layer.end(), 0xFF000000u);
            refreshFace(k, {0, 0, kWidth, kHeight});
            buildGlass();
            faceReady = true, barReady = false;
        } else {
            for (int i = 0; i < 11; ++i)
                if (k.state[i] != faceKey.state[i])
                    refreshFace(k, faceStates[i].box);
            for (int i = 0; i < 4; ++i)
                if (k.dials[i] != faceKey.dials[i])
                    refreshFace(k, dialBox(i));
        }
        faceKey = k;
    }
    // Device pixels of a logical coordinate and stroke. Kit strokes are 1/1/2/2 px at 100/125/150/200 %.
    int dp(double x) const { return int(std::lround(x * scale)); }
    int stroke(double w = 1) const { return std::max(1, int(std::lround(w * scale))); }

    struct TFont {
        Outlines *shapes;
        float px;
    };
    TFont font(Outlines &f, float px) { return {&f, px}; }
    float textWidth(const wstring &s, TFont f, float track = 0) {
        float w = 0;
        for (size_t i = 0; i < s.size(); ++i)
            w += f.shapes->glyph(s[i]).advance * f.px / 1000 + (i + 1 < s.size() ? track * f.px : 0);
        return w;
    }
    wstring fitted(const wstring &s, TFont f, float track, float maxw) {
        if (textWidth(s, f, track) <= maxw)
            return s;
        wstring t = s;
        while (t.size() > 1) {
            t.pop_back();
            if (textWidth(t + L"…", f, track) <= maxw)
                break;
        }
        while (!t.empty() && t.back() == L' ')
            t.pop_back();
        return t + L"…";
    }
    // Letter-spaced text in a line of height h. align: 0 left, 1 centre, 2 right. bold thickens the outline: the kit
    // ships one weight per family.
    void text(Gdiplus::Graphics &g, const wstring &s, TFont f, float x, float y, float h, Color c, float track = 0,
              int align = 0, float maxw = 1e9f, bool bold = false, float dy = 0) {
        wstring t = fitted(s, f, track, maxw);
        float w = textWidth(t, f, track), px = align == 1 ? x - w / 2 : align == 2 ? x - w : x;
        float base = float(std::lround((y + (h + .70f * f.px) / 2) * scale) + std::lround(dy * scale));
        Gdiplus::SolidBrush b(c);
        Gdiplus::Pen pen(c, 34.f);
        pen.SetLineJoin(Gdiplus::LineJoinRound);
        auto state = g.Save();
        float k = float(f.px * scale / 1000);
        for (wchar_t ch : t) {
            auto &q = f.shapes->glyph(ch);
            Gdiplus::Matrix m(k, 0, 0, k, float(px * scale), base);
            g.SetTransform(&m);
            g.FillPath(&b, q.path.get());
            if (bold)
                g.DrawPath(&pen, q.path.get());
            px += q.advance * f.px / 1000 + track * f.px;
        }
        g.Restore(state);
    }
    // Rectangles land on whole device pixels and never vanish.
    void fill(Gdiplus::Graphics &g, float x, float y, float w, float h, Color c) {
        Gdiplus::SolidBrush br(c);
        int x0 = dp(x), y0 = dp(y), x1 = std::max(x0 + 1, dp(x + w)), y1 = std::max(y0 + 1, dp(y + h));
        auto state = g.Save();
        g.ResetTransform();
        g.FillRectangle(&br, x0, y0, x1 - x0, y1 - y0);
        g.Restore(state);
    }
    void fill(Gdiplus::Graphics &g, Box b, Color c) { fill(g, float(b.x), float(b.y), float(b.w), float(b.h), c); }

    // Dot-matrix characters on the reflective LCDs (display content, not panel print).
    void lcd(Gdiplus::Graphics &g, int x, Meter m, bool sync, bool fallback) {
        static constexpr unsigned char digits[][7] = {
            {14, 17, 19, 21, 25, 17, 14}, {4, 12, 4, 4, 4, 4, 14},  {14, 17, 1, 2, 4, 8, 31},
            {30, 1, 1, 14, 1, 1, 30},     {2, 6, 10, 18, 31, 2, 2}, {31, 16, 16, 30, 1, 1, 30},
            {6, 8, 16, 30, 17, 17, 14},   {31, 1, 2, 4, 8, 8, 8},   {14, 17, 17, 14, 17, 17, 14},
            {14, 17, 17, 15, 1, 2, 12},   {1, 1, 2, 4, 8, 16, 16}};
        auto s = std::to_wstring(m.n) + L"/" + std::to_wstring(m.d);
        float sc = s.size() > 4 ? 3.f : 4.f;
        float dx = x + 72 - (s.size() * 6 - 1) * sc / 2;
        Gdiplus::SolidBrush shade(Color(70, 40, 37, 28)), dot(Color(235, 37, 34, 27));
        for (auto ch : s) {
            auto d = digits[ch == '/' ? 10 : ch - '0'];
            for (int j = 0; j < 7; j++)
                for (int i = 0; i < 5; i++)
                    if (d[j] & (16 >> i)) {
                        float u = dx + i * sc, w = 358.f + j * 4;
                        g.FillRectangle(&shade, u + .6f, w + .6f, sc, 3.6f);
                        g.FillRectangle(&dot, u, w, sc - .6f, 3.2f);
                    }
            dx += sc * 6;
        }
        if (sync)
            text(g, fallback ? L"NO HOST" : L"SYNC", font(lib->narrowText, 9.5f), float(x + 140), 346, 10,
                 Color(200, 37, 34, 27), .08f, 2);
    }
    // ---- live trace, written into the frame before any Graphics object exists
    void blend(int x, int y, uint32_t c, double a) {
        if (x < 0 || y < 0 || x >= cw || y >= ch || a <= 0)
            return;
        uint32_t &d = frame.px[size_t(y) * cw + x];
        int w = int(std::min(1., a) * 256 + .5);
        auto mix = [&](int sh) {
            int p = (c >> sh) & 255, q = (d >> sh) & 255;
            return uint32_t(q + (((p - q) * w) >> 8)) << sh;
        };
        d = 0xFF000000u | mix(16) | mix(8) | mix(0);
    }
    void column(int x, double y0, double y1, uint32_t c, double a = 1) { // logical y, coverage at both ends
        y0 *= scale, y1 *= scale;
        for (int y = int(std::floor(y0)); y < y1; ++y)
            blend(x, y, c, a * std::max(0., std::min(y1, y + 1.) - std::max(y0, double(y))));
    }
    void drawTrace() {
        // Aligned input (Compare), output, real joins (Slice).
        int mode = session().view, x0 = dp(148), x1 = dp(148 + kTraceWidth);
        for (int x = x0; x < x1; ++x) {
            int i = clamp(int((x - x0 + .5) / scale), 0, kTraceWidth - 1);
            bool first = x == x0 || int((x - x0 - .5) / scale) != i;
            auto &p = view.trace[size_t(i)];
            if (mode == 0 && p.cut && first)
                for (int y = 134; y < 200; y += 6)
                    for (int k = 0; k < stroke(); ++k)
                        column(x + k, y, y + 3, 0xB57430);
            if (mode == 2) {
                column(x, 166 - p.hi[0] * 31, 167.2 - p.hi[0] * 31, 0xD6CBAA, .59);
                column(x, 166 - p.lo[0] * 31, 167.2 - p.lo[0] * 31, 0xD6CBAA, .59);
            }
            double top = 166 - p.hi[1] * 31, bottom = 166 - p.lo[1] * 31;
            column(x, top, std::max(top + 1, bottom + 1), i % 4 == 0 ? 0xC67729 : (kScreen & 0xFFFFFF));
        }
    }
    void displayArea(Gdiplus::Graphics &g) {
        const Values &v = view.v;
        const Live &live = view.live;
        auto mono = font(lib->monoText, 12.f), small = font(lib->monoText, 10.5f), tiny = font(lib->narrowText, 10.f);
        Color hot = argb(kScreen), dim = argb(kScreen, .38f), faint = argb(kScreen, .18f);
        // View selector
        const wchar_t *views[] = {L"SLICE", L"SCOPE", L"COMPARE"};
        text(g, L"VIEW", tiny, 146, 110, 14, dim, .1f);
        float x = 180;
        for (int i = 0; i < 3; ++i) {
            float w = textWidth(views[i], mono, .05f);
            bool on = i == session().view;
            if (on)
                fill(g, {int(x) - 4, 109, int(w) + 8, 17}, argb(kScreen, .16f));
            text(g, views[i], mono, x, 110, 15, on ? hot : dim, .05f);
            x += w + 18;
        }
        if (focus == tView && keyboard)
            focusRing(g, targetBox(tView), argb(kScreen, .7f));
        // Mix
        text(g, L"MIX " + std::to_wstring(int(std::lround(v[Mix] * 100))) + L"%", mono, 650, 110, 15, hot, .05f);
        for (int i = 0; i < 32; i++)
            fill(g, {716 + i * 3, 113, 2, 9}, i < v[Mix] * 32 ? hot : faint);
        if (focus == tMix && keyboard)
            focusRing(g, targetBox(tMix), argb(kScreen, .7f));
        // Cycle ruler: output pulses, group starts and live progress.
        int n = live.outN;
        uint32_t groups = live.groups;
        float x0 = 148, x1 = 812;
        fill(g, {148, 205, 664, 1}, faint);
        for (int p = 0; p < n; ++p) {
            float px = x0 + (x1 - x0) * p / n;
            bool head = groups >> p & 1;
            fill(g, px, head ? 200.f : 203.f, head ? 2.f : 1.f, head ? 7.f : 4.f, p == live.pulse ? hot : dim);
        }
        fill(g, x0 + (x1 - x0) * live.progress, 199, 2, 9, Color(255, 255, 214, 150));
        // Status row: effective clock, grouping, duration; flags on the right.
        Meter in{live.inN, live.inD}, out{live.outN, live.outD};
        double Ib = in.beats(), Ob = out.beats();
        bool fit = v[Fit] >= .5;
        double seconds = (fit ? Ib : Ob) * 60 / live.bpm;
        wstring line = std::to_wstring(in.n) + L"/" + std::to_wstring(in.d) + L" → " + std::to_wstring(out.n) +
                       L"/" + std::to_wstring(out.d) + L"  ·  " + partitionText(groups, n) +
                       (groupMask(v) ? L"" : L" AUTO") + L"  ·  " + fmt(L"%.3f s", seconds) + L"  ·  " +
                       (fit ? L"BAR: FITS INPUT BAR" : L"TEMPO");
        if (std::abs(Ib - Ob) < 1e-9)
            line = std::to_wstring(in.n) + L"/" + std::to_wstring(in.d) + L" → " + std::to_wstring(out.n) +
                   L"/" + std::to_wstring(out.d) + L"  ·  " + partitionText(groups, n) + L"  ·  " +
                   fmt(L"%.3f s", seconds) + L"  ·  SAME LENGTH · TRY 7/8";
        wstring right;
        auto add = [&](const wchar_t *s) {
            if (right.size() < 40)
                right += (right.empty() ? L"" : L"  ") + wstring(s);
        };
        if (view.revision == 0)
            add(L"BETA.3 SOUND");
        bool charOn = v[Character] >= .5;
        if (bank() == 1)
            add(charOn ? L"CHARACTER · IN" : L"CHARACTER · CHAR OFF");
        else
            add(charOn ? L"RHYTHM · CHAR IN" : L"RHYTHM");
        if (live.dense)
            add(L"DENSE");
        if (live.limited)
            add(L"PRIMING");
        if (v[Evolve] >= .5 && v[Variation] <= 0)
            add(L"RAISE VARIATION");
        if (v[Lock] >= .5)
            add(L"LOCKED");
        if (v[Sync] >= .5 && !live.hostMeter)
            add(L"NO HOST METER");
        // Feedback overrides: active edit, hover after 400 ms, or a message.
        int show = drag >= 0 ? drag : wheel >= 0 ? wheel : -1;
        if (show < 0 && hover >= tKnob0 && view.now - hoverSince >= 400)
            show = knobParam(hover - tKnob0);
        if (show < 0 && focus >= tKnob0 && focus <= tKnob3)
            show = knobParam(focus - tKnob0);
        if (overlay == Overlay::Entry) {
            line = name(entryParam) + L"  [" + field.text + L"_]   RETURN ACCEPTS · ESC CANCELS";
            right.clear();
        } else if (view.now < messageUntil)
            line = message;
        else if (show >= 0)
            line = name(show) + L"  " + valueText(show, v[show]) + L"   · DOUBLE-CLICK HERE TO TYPE";
        float rw = std::min(250.f, textWidth(right, small, .02f));
        text(g, line, small, 146, 212, 16, hot, .02f, 0, 668 - rw - (rw > 0 ? 16 : 0));
        text(g, right, small, 814, 212, 16, dim, .02f, 2, 250);
        // Meters
        for (int j = 0; j < 2; j++) {
            int mx = j ? 876 : 84;
            for (int k = 0; k < 15; k++) {
                bool on = view.meters[j] > std::pow(10.f, (k - 14) * .15f);
                int y = 230 - 8 * k;
                fill(g, {mx - 8, y, 16, 5},
                     on ? (k > 12 ? Color(255, 232, 84, 38) : k > 9 ? Color(255, 254, 167, 64) : Color(255, 244, 191, 66))
                        : Color(255, 52, 49, 46));
                if (on)
                    fill(g, {mx - 7, y + 1, 14, 2}, k > 12 ? Color(255, 255, 111, 57) : Color(255, 255, 217, 92));
            }
        }
    }
    wstring name(int id) const {
        for (int b = 0; b < 2; ++b)
            for (int i = 0; i < 4; ++i)
                if ((b ? Colour : Swing) + i == id)
                    return titles[b][i];
        return id == Mix ? L"MIX" : L"";
    }
    wstring valueText(int id, double v) const {
        if (id == Chop) {
            static const wchar_t *f[] = {L"1×", L"2×", L"4×", L"8×"};
            return f[chopIndex(float(v))];
        }
        if (id == Swing)
            return minus(fmt(L"%+.1f%%", v * 200 - 100));
        return fmt(L"%.1f%%", v * 100);
    }
    void focusRing(Gdiplus::Graphics &g, Box b, Color c) {
        float t = float(stroke() / scale);
        fill(g, b.x - 3.f, b.y - 3.f, b.w + 6.f, t, c), fill(g, b.x - 3.f, b.y + b.h + 3 - t, b.w + 6.f, t, c);
        fill(g, b.x - 3.f, b.y - 3 + t, t, b.h + 6 - 2 * t, c), fill(g, b.x + b.w + 3 - t, b.y - 3 + t, t, b.h + 6 - 2 * t, c);
    }
    // ------------------------------------------------------------ top bar (live, kit v1.4.0)
    int barRows() const { return std::min(ch, dp(kBarH)); }
    // Frosted glass at device resolution: blur σ 8 logical px of the plate behind the bar, then the kit's tint,
    // 160° sheen and shade, composited in sRGB like the browser reference.
    void buildGlass() {
        int W = cw, H = barRows();
        glass.assign(size_t(W) * H, 0xFF000000u);
        if (!W || !H)
            return;
        int radius = std::max(1, int(std::lround(bar::kGlassBlur * scale * 3)));
        std::vector<float> kernel(size_t(radius) + 1);
        float sum = 0;
        for (int i = 0; i <= radius; ++i) {
            double z = i / (bar::kGlassBlur * scale);
            kernel[size_t(i)] = float(std::exp(-.5 * z * z)), sum += kernel[size_t(i)] * (i ? 2 : 1);
        }
        for (auto &k : kernel)
            k /= sum;
        std::vector<float> a(size_t(W) * H * 3), b(a.size());
        for (int i = 0; i < W * H; ++i)
            for (int k = 0; k < 3; ++k)
                a[size_t(i) * 3 + k] = float(layer[size_t(i)] >> (16 - 8 * k) & 255) / 255;
        auto pass = [&](const std::vector<float> &from, std::vector<float> &to, bool vertical) {
            int n = vertical ? H : W, step = (vertical ? W : 1) * 3;
            for (int l = 0; l < (vertical ? W : H); ++l) {
                size_t base = size_t(vertical ? l : l * W) * 3;
                for (int i = 0; i < n; ++i)
                    for (int k = 0; k < 3; ++k) {
                        const float *s = &from[base + k];
                        float v = s[size_t(i) * step] * kernel[0];
                        for (int r = 1; r <= radius; ++r)
                            v += kernel[size_t(r)] * (s[size_t(std::max(0, i - r)) * step] + s[size_t(std::min(n - 1, i + r)) * step]);
                        to[base + size_t(i) * step + k] = v;
                    }
            }
        };
        pass(a, b, false), pass(b, a, true);
        auto part = [](unsigned c, int k) { return float(c >> (16 - 8 * k) & 255) / 255; };
        auto alpha = [](unsigned c) { return float(c >> 24) / 255; };
        namespace ink = bar::darkInk;
        double w = W / scale, h = H / scale, rad = bar::kGlassSheenAngleDeg * 3.14159265358979 / 180;
        double sx = std::sin(rad), sy = -std::cos(rad), length = w * sx + h * sy;
        for (int y = 0; y < H; ++y)
            for (int x = 0; x < W; ++x) {
                double along = ((x + .5) / scale * sx + (y + .5) / scale * sy) / length;
                float sheen = alpha(ink::kGlassSheenArgb) * float(std::max(0., 1 - along / bar::kGlassSheenStop));
                float shade = alpha(ink::kShadeTopArgb) * float(1 - (y + .5) / H);
                uint32_t p = 0xFF000000u;
                for (int k = 0; k < 3; ++k) {
                    float v = a[(size_t(y) * W + x) * 3 + k];
                    v += (part(ink::kGlassFillArgb, k) - v) * alpha(ink::kGlassFillArgb);
                    v += (part(ink::kGlassSheenArgb, k) - v) * sheen;
                    v += (part(ink::kShadeTopArgb, k) - v) * shade;
                    p |= uint32_t(clamp(int(v * 255 + .5f), 0, 255)) << (16 - 8 * k);
                }
                glass[size_t(y) * W + x] = p;
            }
    }
    // The kit's 75° key at whole device pixels, in device coordinates. The stroke's centre line sits half a stroke
    // inside, so horizontal strokes cover exactly 1/1/2/2 rows.
    void deviceKey(Gdiplus::GraphicsPath &p, double x, double y, double w, double h, float inset) {
        float x0 = float(dp(x)), y0 = float(dp(y)), x1 = float(dp(x + w)), y1 = float(dp(y + h));
        float c = float(bar::kCutOffset * h / bar::kControlHeight * scale);
        PointF q[] = {{x0 + inset, y0 + inset}, {x1 - c - inset, y0 + inset}, {x1 - inset, y1 - inset}, {x0 + c + inset, y1 - inset}};
        p.AddPolygon(q, 4);
    }
    void icon(Gdiplus::Graphics &g, const char *id, float cx, float cy, Color ink) {
        Gdiplus::GraphicsState st = g.Save();
        g.TranslateTransform(cx - 7, cy - 7);
        Gdiplus::Pen pen(ink, 1.5f);
        pen.SetLineJoin(Gdiplus::LineJoinMiter);
        if (!strcmp(id, "prev") || !strcmp(id, "next")) {
            pen.SetWidth(1.8f);
            PointF a[] = {{9, 2}, {4, 7}, {9, 12}}, b[] = {{5, 2}, {10, 7}, {5, 12}};
            g.DrawLines(&pen, strcmp(id, "prev") ? b : a, 3);
        } else if (!strcmp(id, "save")) {
            pen.SetWidth(1.3f);
            PointF a[] = {{2, 2}, {10, 2}, {12, 4}, {12, 12}, {2, 12}};
            g.DrawPolygon(&pen, a, 5);
            PointF b[] = {{4.5f, 2}, {4.5f, 5.5f}, {9.5f, 5.5f}, {9.5f, 2}};
            g.DrawLines(&pen, b, 4);
            PointF c[] = {{4, 12}, {4, 8.5f}, {10, 8.5f}, {10, 12}};
            g.DrawLines(&pen, c, 4);
        } else if (!strcmp(id, "revert")) {
            // the kit's "M3.5 4.5 A4.5 4.5 0 1 1 2.6 8.6" in centre form, then the hook
            g.DrawArc(&pen, 6.938f - 4.5f, 7.403f - 4.5f, 9.f, 9.f, 220.18f, 304.3f);
            PointF b[] = {{1.5f, 1.8f}, {1.5f, 5.4f}, {5.1f, 5.4f}};
            g.DrawLines(&pen, b, 3);
        } else if (!strcmp(id, "settings")) {
            pen.SetWidth(1.4f);
            g.DrawEllipse(&pen, 4.8f, 4.8f, 4.4f, 4.4f);
            float seg[][4] = {{7, 1, 7, 3.2f}, {7, 10.8f, 7, 13}, {1, 7, 3.2f, 7}, {10.8f, 7, 13, 7},
                              {2.8f, 2.8f, 4.4f, 4.4f}, {9.6f, 9.6f, 11.2f, 11.2f}, {2.8f, 11.2f, 4.4f, 9.6f},
                              {9.6f, 4.4f, 11.2f, 2.8f}};
            for (auto &s : seg)
                g.DrawLine(&pen, s[0], s[1], s[2], s[3]);
        } else if (!strcmp(id, "menu")) {
            Gdiplus::SolidBrush b(ink);
            for (float x : {3.f, 7.f, 11.f})
                g.FillEllipse(&b, x - 1.3f, 5.7f, 2.6f, 2.6f);
        }
        g.Restore(st);
    }
    bool barOn(const char *id) const {
        return !strcmp(id, "a") ? barKey.active == 0 : !strcmp(id, "b") ? barKey.active == 1 : !strcmp(id, "bypass") && barKey.bypass;
    }
    bool barDisabled(const char *id) { return !strcmp(id, "paste") && !session().hasCopy; }
    // Amber LED glow: the kit's 5 px drop shadow (σ 2.5) of the slanted lamp, written straight into the layer.
    void ledGlow(double x, double y, double w, double h, double cut) {
        double s = bar::kLedGlowBlur / 2 * scale * std::sqrt(2.), x0 = x * scale, y0 = y * scale, wd = (w - cut) * scale, hd = h * scale;
        int reach = int(std::ceil(bar::kLedGlowBlur * 2 * scale));
        for (int py = std::max(0, int(y0) - reach); py < std::min(barRows(), int(y0 + hd) + reach); ++py)
            for (int px = std::max(0, int(x0) - reach); px < std::min(cw, int(x0 + w * scale) + reach); ++px) {
                double v = py + .5 - y0, shift = clamp(v / hd, 0., 1.) * cut * scale, u = px + .5 - x0 - shift;
                double a = .25 * (std::erf(v / s) - std::erf((v - hd) / s)) * (std::erf(u / s) - std::erf((u - wd) / s));
                uint32_t &d = layer[size_t(py) * cw + px];
                uint32_t o = 0xFF000000u;
                for (int sh : {16, 8, 0}) {
                    int p = kAmber >> sh & 255, q = d >> sh & 255;
                    o |= uint32_t(clamp(int(std::lround(q + (p - q) * a)), 0, 255)) << sh;
                }
                d = o;
            }
    }
    void renderBar() {
        BarKey k;
        k.hover = hoverBar, k.press = pressBar, k.focus = keyboard && focus <= -2 ? focus : -1, k.active = session().active;
        k.bypass = view.v[Bypass] >= .5, k.copied = session().hasCopy;
        k.edited = view.v != slot().saved || view.revision != slot().savedRevision;
        k.name = slot().name;
        if (barReady && k == barKey)
            return;
        barKey = k, barReady = true;
        int H = barRows();
        std::copy(glass.begin(), glass.begin() + ptrdiff_t(size_t(cw) * H), layer.begin());
        if (H <= 0)
            return;
        auto ui = font(lib->narrowText, bar::kFontUiSize), nameF = font(lib->narrowText, bar::kFontNameSize),
             presetF = font(lib->monoText, bar::kFontPresetSize);
        // Raw pixels first: the amber glow over the lit BYPASS key.
        Box by = barBox("bypass");
        float lw = bar::kLedWidth, lh = bar::kLedHeight, cut = lh * bar::kCutOffset / bar::kControlHeight;
        float ledX = by.x + by.w / 2.f - (lw + 6 + textWidth(L"BYPASS", ui, bar::kFontUiTrackingEm)) / 2, ledY = by.y + (by.h - lh) / 2;
        float t = float(stroke(bar::kStroke));
        if (k.bypass) {
            Gdiplus::Bitmap target(cw, H, cw * 4, PixelFormat32bppRGB, (BYTE *)layer.data());
            Gdiplus::Graphics g(&target);
            g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias), g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);
            Gdiplus::GraphicsPath path;
            deviceKey(path, by.x, by.y, by.w, by.h, t / 2);
            Gdiplus::SolidBrush f(argb(kInk));
            g.FillPath(&f, &path);
        }
        if (k.bypass)
            ledGlow(ledX, ledY, lw, lh, cut);
        Gdiplus::Bitmap target(cw, H, cw * 4, PixelFormat32bppRGB, (BYTE *)layer.data());
        Gdiplus::Graphics g(&target);
        g.SetPageUnit(Gdiplus::UnitPixel);
        g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);
        g.ScaleTransform(float(scale), float(scale));
        Color ink = argb(kInk), plate = argb(kPlateBase), shadow = Color(BYTE(bar::darkInk::kTextShadowArgb >> 24), 255, 255, 255);
        auto device = [&](auto draw) {
            auto st = g.Save();
            g.ResetTransform();
            draw();
            g.Restore(st);
        };
        device([&] {
            Gdiplus::SolidBrush rule(argb(kInk, bar::kRuleOpacity));
            g.FillRectangle(&rule, dp(bar::kRuleInsetX), H - stroke(bar::kRuleThickness), dp(kWidth - bar::kRuleInsetX) - dp(bar::kRuleInsetX),
                            stroke(bar::kRuleThickness));
        });
        auto label = [&](const wstring &s, TFont f, float x, float y, float h, Color c, float track, int align, float room, bool lit) {
            if (!lit)
                text(g, s, f, x, y, h, shadow, track, align, room, false, bar::darkInk::kTextShadowY);
            text(g, s, f, x, y, h, c, track, align, room);
        };
        for (auto &it : barItems) {
            float x = float(it.x), y = float(it.y), w = float(it.w), h = float(it.h);
            if (!strcmp(it.id, "spacer"))
                continue;
            if (!strcmp(it.id, "mark")) {
                auto &m = *lib->mark;
                Gdiplus::Bitmap bm(m.w, m.h, m.w * 4, PixelFormat32bppARGB, (BYTE *)m.px.data());
                g.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
                g.DrawImage(&bm, RectF(x, y, bar::kMarkHeight * m.w / m.h, bar::kMarkHeight));
                continue;
            }
            if (!strcmp(it.id, "name")) {
                label(L"RINGO", nameF, x, y, h, ink, bar::kFontNameTrackingEm, 0, 1e9f, false);
                continue;
            }
            if (!strcmp(it.id, "separator")) {
                device([&] {
                    Gdiplus::SolidBrush b(argb(kInk, bar::kSeparatorOpacity));
                    float x0 = float(dp(x)), y0 = float(dp(y)), y1 = float(dp(y + h)), sw = float(bar::kSeparatorStroke * scale), c = float(bar::kCutOffset * scale);
                    PointF p[] = {{x0, y0}, {x0 + sw, y0}, {x0 + c + sw, y1}, {x0 + c, y1}};
                    g.FillPolygon(&b, p, 4);
                });
                continue;
            }
            int index = int(std::find_if(std::begin(barKeys), std::end(barKeys), [&](const char *q) { return !strcmp(q, it.id); }) - std::begin(barKeys));
            bool on = barOn(it.id), disabled = !strcmp(it.id, "paste") && !k.copied, isPreset = !strcmp(it.id, "preset");
            bool lamp = !strcmp(it.id, "bypass");
            float alpha = disabled ? bar::kDisabledOpacity : 1.f;
            device([&] {
                Gdiplus::GraphicsPath path;
                deviceKey(path, x, y, w, h, t / 2);
                if (isPreset) {
                    Gdiplus::SolidBrush f(argb(bar::darkInk::kPresetFillArgb));
                    g.FillPath(&f, &path);
                }
                if (on && !lamp) {
                    Gdiplus::SolidBrush f(ink);
                    g.FillPath(&f, &path);
                } else if (!on && !disabled && (k.press == index || k.hover == index)) {
                    Gdiplus::SolidBrush f(argb(kInk, k.press == index ? bar::kPressedFillOpacity : bar::kHoverFillOpacity));
                    g.FillPath(&f, &path);
                }
                Gdiplus::Pen pen(argb(kInk, alpha), t);
                g.DrawPath(&pen, &path);
                if (k.focus == -2 - index) {
                    Gdiplus::GraphicsPath f;
                    float o = bar::kFocusOffset;
                    deviceKey(f, x - o, y - o, w + 2 * o, h + 2 * o, t / 2);
                    Gdiplus::Pen fp(argb(kInk, bar::kFocusOpacity), t);
                    g.DrawPath(&fp, &f);
                }
            });
            Color c = on ? plate : argb(kInk, alpha);
            float cx = x + w / 2, cy = y + h / 2;
            if (isPreset) {
                float room = w - 2 * bar::kPresetPadX - 18 - (k.edited ? textWidth(L" *", presetF) : 0);
                wstring n = fitted(k.name, presetF, 0, room);
                label(n + (k.edited ? L" *" : L""), presetF, x + bar::kPresetPadX, y, h, c, 0, 0, 1e9f, false);
                arrow(g, x + w - 21, cy + .5f, argb(kInk, bar::kFontPresetArrowOpacity));
            } else if (lamp) {
                Gdiplus::SolidBrush lb(on ? argb(bar::kLed) : argb(bar::darkInk::kLedOffArgb));
                PointF led[] = {{ledX, ledY}, {ledX + lw - cut, ledY}, {ledX + lw, ledY + lh}, {ledX + cut, ledY + lh}};
                g.FillPolygon(&lb, led, 4);
                label(L"BYPASS", ui, ledX + lw + 6, y, h, c, bar::kFontUiTrackingEm, 0, 1e9f, on);
            } else if (!strcmp(it.id, "a") || !strcmp(it.id, "b") || !strcmp(it.id, "copy") || !strcmp(it.id, "paste"))
                label(upper(wstring(it.id, it.id + strlen(it.id))), ui, cx, y, h, c, bar::kFontUiTrackingEm, 1, 1e9f, on || disabled);
            else
                icon(g, it.id, cx, cy, c);
        }
    }
    // The shipped fonts have no glyph for these, so they are drawn.
    void arrow(Gdiplus::Graphics &g, float cx, float cy, Color c) {
        Gdiplus::SolidBrush b(c);
        PointF p[] = {{cx - 2.7f, cy - 2.4f}, {cx + 2.7f, cy - 2.4f}, {cx, cy + 2.6f}};
        g.FillPolygon(&b, p, 3);
    }
    void star(Gdiplus::Graphics &g, float cx, float cy, float r, Color c, bool solid) {
        PointF p[10];
        for (int i = 0; i < 10; ++i) {
            float a = -1.5707963f + i * .62831853f, q = i % 2 ? r * .42f : r;
            p[i] = PointF(cx + q * std::cos(a), cy + q * std::sin(a));
        }
        if (solid) {
            Gdiplus::SolidBrush b(c);
            g.FillPolygon(&b, p, 10);
        } else {
            Gdiplus::Pen pen(c, 1.f);
            g.DrawPolygon(&pen, p, 10);
        }
    }
    void cross(Gdiplus::Graphics &g, float cx, float cy, Color c, float r = 4, float width = 1.5f) {
        Gdiplus::Pen pen(c, width);
        g.DrawLine(&pen, cx - r, cy - r, cx + r, cy + r);
        g.DrawLine(&pen, cx + r, cy - r, cx - r, cy + r);
    }
    // ------------------------------------------------------------ Ringo console: every surface the editor opens
    static constexpr uint32_t kConsoleFill = 0xFF2A2826, kConsoleKey = 0xFF383531, kCream = 0xFFE6DECD;
    static constexpr int kPad = 12, kRowH = 30, kGutter = 18, kMargin = 8;
    Color cream(float a = 1) const { return argb(kCream, a); }
    bool menuOpen() const { return overlay != Overlay::None && overlay != Overlay::Entry; }
    bool dialogOpen() const { return overlay == Overlay::Name || overlay == Overlay::Delete; }
    // Below the trigger, above it when there is no room, always inside the window.
    static Box anchored(Box trigger, int w, int h, bool centre) {
        int x = clamp(centre ? trigger.x + trigger.w / 2 - w / 2 : trigger.x + trigger.w - w, kMargin, kWidth - kMargin - w);
        int y = trigger.y + trigger.h + 6;
        if (y + h > kHeight - kMargin && trigger.y - 6 - h >= kMargin)
            y = trigger.y - 6 - h;
        return {x, clamp(y, kMargin, std::max(kMargin, kHeight - kMargin - h)), w, h};
    }
    struct MenuRow {
        int id;
        wstring label;
        bool on, disabled;
    };
    std::vector<MenuRow> menuRows() const {
        if (overlay == Overlay::Settings) {
            std::vector<MenuRow> r = {{0, L"Print metronome clicks in offline renders", view.v[PrintClicks] >= .5, false},
                                      {1, L"Show preset folder", false, false}};
            // Only a slot recalled with the earlier sound has a choice to make.
            if (revision() == 0 || slot().savedRevision == 0) {
                r.push_back({2, L"Sound: beta.3, as saved", revision() == 0, false});
                r.push_back({3, L"Sound: beta.4", revision() == 1, false});
            }
            return r;
        }
        return {{0, L"Import .ringo file…", false, false}, {1, L"Reset to Init", false, false},
                {2, L"Ringo " RINGO_VERSION_W L" · 4 Audio", false, true}};
    }
    Box menuBox() {
        float w = 0;
        auto rows = menuRows();
        for (auto &r : rows)
            w = std::max(w, textWidth(r.label, font(lib->narrowText, 14.f), .02f));
        int width = clamp(int(std::ceil(w)) + 2 * kPad + kGutter + 8, 180, kWidth - 2 * kMargin);
        return anchored(barBox(overlay == Overlay::Settings ? "settings" : "menu"), width, int(rows.size()) * kRowH + kPad, false);
    }
    static constexpr int kPickerW = 470, kPickerH = 284;
    Box pickerBox() const { return anchored(overlay == Overlay::Input ? kInput : kOutput, kPickerW, kPickerH, true); }
    static constexpr const wchar_t *commons[] = {L"2/4", L"3/4", L"4/4", L"5/4", L"6/8", L"7/8", L"9/8", L"12/8", L"8/12", L"11/8"};
    Meter effective(bool output) const {
        auto v = proc.snapshot();
        if (output)
            return {plain(v, OutN), plain(v, OutD)};
        int h = proc.hostMeter.load();
        if (h && v[Sync] >= .5)
            return {h >> 8, h & 255};
        return {plain(v, InN), plain(v, InD)};
    }
    // The meter being typed or stepped. An unfinished entry keeps the last valid one on display.
    bool draft(int &n, int &d) const {
        n = draftN, d = draftD;
        return parseMeter(field.text, n, d);
    }
    Box dialogBox() const {
        Box s = browserBox();
        return {s.x + s.w / 2 - 190, s.y + s.h / 2 - 66, 380, 132};
    }
    // Everything a pointer or the keyboard can reach in the open overlay, in reading order.
    std::vector<Item> items() {
        std::vector<Item> out;
        auto add = [&](Item::Kind kind, Box b, int id, const wstring &s, bool on = false, bool disabled = false) {
            out.push_back({kind, b, id, s, on, disabled});
        };
        if (overlay == Overlay::Settings || overlay == Overlay::More) {
            Box b = menuBox();
            int i = 0;
            for (auto &r : menuRows())
                add(Item::Row, {b.x + 4, b.y + kPad / 2 + kRowH * i++, b.w - 8, kRowH}, iRow + r.id, r.label, r.on, r.disabled);
        } else if (overlay == Overlay::Input || overlay == Overlay::Output) {
            bool output = overlay == Overlay::Output;
            Box p = pickerBox();
            Meter cur = effective(output);
            int n, d;
            bool valid = draft(n, d);
            add(Item::Close, {p.x + p.w - 34, p.y + 8, 22, 22}, iClose, L"");
            for (int i = 0; i < 10; ++i) {
                int a = 0, b = 0;
                parseMeter(commons[i], a, b);
                add(Item::Mono, {p.x + 16 + (i % 5) * 88, p.y + 36 + (i / 5) * 30, 82, 24}, iChip + i, commons[i], a == cur.n && b == cur.d);
            }
            int y = p.y + 106;
            add(Item::Field, {p.x + 16, y, 84, 26}, iField, field.text);
            const wchar_t *steps[] = {L"N−", L"N+", L"D−", L"D+"};
            const int sx[] = {108, 138, 172, 202}, value[] = {n, n, d, d}, end[] = {1, 32, 1, 32};
            for (int i = 0; i < 4; ++i)
                add(Item::Mono, {p.x + sx[i], y, 28, 26}, iNDown + i, steps[i], false, valid && value[i] == end[i]);
            if (!output)
                add(Item::Key, {p.x + 16, p.y + 146, 120, 26}, iSync, L"HOST SYNC", view.v[Sync] >= .5);
            else {
                int N = valid ? n : cur.n;
                uint32_t eff = effectiveGroups(draftN == N ? draftMask : 0, N), stored = groupMask(view.v);
                int w = std::min(26, (p.w - 32) / std::min(N, 16));
                for (int i = 0; i < N; ++i)
                    add(Item::Cell, {p.x + 16 + (i % 16) * w, p.y + 170 + (i / 16) * 30, w - 2, 26}, iCell + i, std::to_wstring(i + 1), eff >> i & 1, i == 0);
                auto parts = partitions(N);
                for (size_t i = 0; i < parts.size(); ++i)
                    add(Item::Mono, {p.x + 16 + int(i) * 74, p.y + 232, 70, 22}, iPart + int(i), parts[i] ? partitionText(parts[i], N) : L"AUTO",
                        parts[i] ? stored && effectiveGroups(stored, N) == parts[i] : !stored, N != cur.n);
            }
            add(Item::Key, {p.x + p.w - 168, p.y + p.h - 28, 74, 22}, iApply, L"APPLY", false, !valid);
            add(Item::Key, {p.x + p.w - 88, p.y + p.h - 28, 74, 22}, iCancel, L"CANCEL");
        } else if (dialogOpen()) {
            Box b = dialogBox();
            if (overlay == Overlay::Name)
                add(Item::Field, {b.x + kPad, b.y + 42, b.w - 2 * kPad, 28}, iField, field.text);
            add(Item::Key, {b.x + b.w - kPad - 176, b.y + b.h - 38, 84, 26}, iApply,
                overlay == Overlay::Delete ? L"DELETE" : renaming ? L"RENAME" : L"SAVE", false, overlay == Overlay::Name && field.text.empty());
            add(Item::Key, {b.x + b.w - kPad - 84, b.y + b.h - 38, 84, 26}, iCancel, L"CANCEL");
        } else if (overlay == Overlay::Browser) {
            add(Item::Field, searchBox(), iField, search.text);
            const wchar_t *tabs[] = {L"ALL", L"FACTORY", L"USER"};
            for (int i = 0; i < 4; ++i)
                add(i < 3 ? Item::Key : Item::Star, tabBox(i), iTab + i, i < 3 ? tabs[i] : L"", tab == i);
            add(Item::Close, closeBox(), iClose, L"");
            for (int i = -1; i < 7; ++i)
                add(Item::Key, categoryBox(i), iCategory + 1 + i, i < 0 ? L"All" : i < 6 ? categories[i] : L"User",
                    category == i && search.text.empty(), !search.text.empty());
            int current = currentEntry();
            for (int k = 0; k < rowsVisible * columns(); ++k)
                if (int at = cellAt(k); at >= 0) {
                    int index = visible[size_t(at)];
                    add(Item::Preset, rowBox(k), iPreset + k, entries[size_t(index)].name, index == current);
                }
            bool fac = slot().preset >= 0;
            for (int i = 0; i < 4; ++i)
                add(Item::Key, actionBox(i), iAction + i, kActions[i], false, (fac || currentEntry() < 0) && (i == 1 || i == 2));
        }
        return out;
    }
    Box overlayBox() {
        switch (overlay) {
        case Overlay::Settings:
        case Overlay::More: return menuBox();
        case Overlay::Input:
        case Overlay::Output: return pickerBox();
        case Overlay::Browser: return browserBox();
        case Overlay::Name:
        case Overlay::Delete: return dialogBox();
        default: return {};
        }
    }
    void open(Overlay o) {
        endGestures();
        overlay = o, draftInvalid = false, hoverItem = focusItem = -1, hover = hoverBar = -1;
        invalidateAll();
    }
    void closeOverlay() {
        open(Overlay::None);
        field = Field{};
        renaming = false;
    }
    // ---- drawing
    void rounded(Gdiplus::GraphicsPath &p, float x, float y, float w, float h, float r) {
        p.AddArc(x, y, 2 * r, 2 * r, 180, 90), p.AddArc(x + w - 2 * r, y, 2 * r, 2 * r, 270, 90);
        p.AddArc(x + w - 2 * r, y + h - 2 * r, 2 * r, 2 * r, 0, 90), p.AddArc(x, y + h - 2 * r, 2 * r, 2 * r, 90, 90);
        p.CloseFigure();
    }
    void outline(Gdiplus::Graphics &g, Box b, float inset, float r, Color c) { // one snapped stroke
        float t = float(stroke()), i = float(dp(inset)) + t / 2, x0 = dp(b.x) + i, y0 = dp(b.y) + i;
        auto st = g.Save();
        g.ResetTransform();
        Gdiplus::GraphicsPath p;
        rounded(p, x0, y0, dp(b.x + b.w) - i - x0, dp(b.y + b.h) - i - y0, float(std::max(.5, r * scale)));
        Gdiplus::Pen pen(c, t);
        g.DrawPath(&pen, &p);
        g.Restore(st);
    }
    void solid(Gdiplus::Graphics &g, Box b, float r, Color c) {
        auto st = g.Save();
        g.ResetTransform();
        Gdiplus::GraphicsPath p;
        rounded(p, float(dp(b.x)), float(dp(b.y)), float(dp(b.x + b.w) - dp(b.x)), float(dp(b.y + b.h) - dp(b.y)), float(r * scale));
        Gdiplus::SolidBrush f(c);
        g.FillPath(&f, &p);
        g.Restore(st);
    }
    // Charcoal console plate with the face's inset rail.
    void panel(Gdiplus::Graphics &g, Box b) {
        for (int k = 5; k >= 1; --k)
            solid(g, {b.x + 2 - k, b.y + 4 - k, b.w + 2 * k, b.h + 2 * k}, 6.f + k, Color(22, 0, 0, 0));
        solid(g, b, 6, argb(kConsoleFill));
        outline(g, b, 0, 6, Color(255, 12, 11, 10));
        outline(g, b, 1, 5, cream(.20f));
    }
    void dot(Gdiplus::Graphics &g, float cx, float cy, float r) {
        Gdiplus::SolidBrush halo(argb(kAmber, .25f)), core(argb(kAmber));
        g.FillEllipse(&halo, cx - r * 1.7f, cy - r * 1.7f, r * 3.4f, r * 3.4f);
        g.FillEllipse(&core, cx - r, cy - r, 2 * r, 2 * r);
    }
    void drawItem(Gdiplus::Graphics &g, const Item &it) {
        Box b = it.box;
        bool hot = hoverItem == it.id && !it.disabled, focused = focusItem == it.id;
        Color ink = it.disabled ? cream(.55f) : cream();
        float cx = b.x + b.w / 2.f, cy = b.y + b.h / 2.f;
        auto ui = font(lib->narrowText, 11.5f), mono = font(lib->monoText, 13.f);
        switch (it.kind) {
        case Item::Row:
            if (hot || focused)
                solid(g, {b.x, b.y + 1, b.w, b.h - 2}, 4, cream(.12f));
            if (it.on)
                dot(g, b.x + 14.f, cy, 3);
            text(g, it.label, font(lib->narrowText, 14.f), float(b.x + kPad - 4 + kGutter), float(b.y), float(b.h), ink, .02f, 0,
                 b.w - kGutter - 2.f * kPad + 8, it.on);
            break;
        case Item::Field: {
            solid(g, b, 4, Color(255, 22, 21, 19));
            bool active = focusItem < 0 || focused;
            outline(g, b, 0, 4, draftInvalid && it.id == iField ? Color(255, 232, 84, 38) : active ? cream(.75f) : cream(.35f));
            wstring s = it.label;
            float room = b.w - 24.f;
            while (s.size() > 1 && textWidth(s, mono) > room) // the end being typed stays in view
                s.erase(0, 1);
            float w = textWidth(s, mono);
            if (field.all)
                fill(g, b.x + 8.f, b.y + 5.f, w + 4, b.h - 10.f, argb(kAmber, .30f));
            text(g, s, mono, b.x + 10.f, float(b.y), float(b.h), draftInvalid ? Color(255, 255, 150, 110) : cream());
            if (active && blink)
                fill(g, b.x + 11.f + w, b.y + 6.f, 1, b.h - 12.f, argb(kAmber));
            return;
        }
        default: {
            solid(g, b, 4, argb(kConsoleKey));
            if (hot || (it.on && it.kind != Item::Cell))
                solid(g, b, 4, cream(.12f));
            outline(g, b, 0, 4, it.on ? argb(kAmber, .85f) : cream(it.disabled ? .16f : .32f));
            if (it.kind == Item::Close)
                cross(g, cx, cy, ink);
            else if (it.kind == Item::Cell) {
                text(g, it.label, font(lib->monoText, 12.f), cx, b.y + 5.f, b.h - 5.f, it.on ? cream() : cream(.72f), 0, 1, b.w - 2.f, it.on);
                if (it.on)
                    dot(g, cx, b.y + 5.f, 1.8f);
            } else {
                bool digits = it.kind == Item::Mono;
                TFont f = digits ? font(lib->monoText, 12.f) : ui;
                wstring s = digits ? it.label : upper(it.label);
                float track = digits ? 0 : .1f, lead = it.on ? 9.f : 0, w = textWidth(s, f, track), room = b.w - 10.f - lead;
                w = std::min(w, room);
                if (it.on)
                    dot(g, cx - (w + lead) / 2 + 2.5f, cy, 2.5f);
                text(g, s, f, cx + lead / 2, float(b.y), float(b.h), ink, track, 1, room, it.on);
            }
        }
        }
        if (focused)
            outline(g, {b.x - 2, b.y - 2, b.w + 4, b.h + 4}, 0, 5, cream(.85f));
    }
    void drawOverlay(Gdiplus::Graphics &g) {
        auto ui = font(lib->narrowText, 11.5f), note = font(lib->narrowText, 11.f), head = font(lib->narrowText, 10.f);
        const Values &v = view.v;
        Box p = overlayBox();
        panel(g, p);
        if (overlay == Overlay::Input || overlay == Overlay::Output) {
            bool output = overlay == Overlay::Output;
            text(g, output ? L"OUTPUT SIGNATURE" : L"INPUT SIGNATURE", ui, float(p.x + 16), float(p.y + 10), 18, cream(), .1f);
            int n, d;
            bool valid = draft(n, d), fit = v[Fit] >= .5;
            Meter cur = effective(output), other = effective(!output);
            double I = output ? other.beats() : 4. * n / d, O = output ? 4. * n / d : other.beats(), bpm = view.live.bpm;
            wstring proj = valid ? fmt(L"%.3f s", (fit ? I : O) * 60 / bpm) + (fit ? L" · BAR" : L" · TEMPO") + fmt(L" · %.0f BPM", bpm)
                                 : wstring(L"TYPE N/D, 1…32 EACH");
            text(g, proj, note, float(p.x + 244), float(p.y + 106), 26, cream(), .06f, 0, p.w - 256.f);
            if (!output) {
                int h = view.host;
                text(g, h ? L"HOST REPORTS " + std::to_wstring(h >> 8) + L"/" + std::to_wstring(h & 255)
                          : wstring(L"HOST METER UNAVAILABLE · MANUAL VALUE IN USE"),
                     note, float(p.x + 146), float(p.y + 146), 26, cream(), .06f, 0, p.w - 158.f);
                text(g, L"A COMMON CHOICE OR APPLY SETS A MANUAL INPUT AND TURNS SYNC OFF", note, float(p.x + 16), float(p.y + 186), 18,
                     cream(.72f), .06f, 0, p.w - 32.f);
            } else {
                int N = valid ? n : cur.n;
                uint32_t mask = draftN == N ? draftMask : 0;
                text(g, L"GROUPING  " + partitionText(effectiveGroups(mask, N), N) + (mask ? L"" : L"  (AUTO)") +
                            (draftCustom ? L"  ·  STAGED, RETURN APPLIES" : L""),
                     ui, float(p.x + 16), float(p.y + 146), 20, cream(), .1f, 0, p.w - 32.f);
            }
        }
        for (auto &it : items())
            drawItem(g, it);
    }
    void openPicker(bool output) {
        open(output ? Overlay::Output : Overlay::Input);
        Meter m = effective(output);
        draftN = m.n, draftD = m.d;
        draftMask = groupMask(values());
        draftCustom = draftInvalid = false;
        field.text = std::to_wstring(m.n) + L"/" + std::to_wstring(m.d);
        field.all = true;
        invalidateAll();
    }
    std::vector<std::pair<int, double>> meterChanges(int n, int d, bool output, bool keepGroups) {
        std::vector<std::pair<int, double>> c;
        int base = output ? OutN : InN;
        c.push_back({base, normal(base, n)});
        c.push_back({base + 1, normal(base + 1, d)});
        if (!output)
            c.push_back({Sync, 0});
        else {
            uint32_t m = keepGroups ? draftMask : 0;
            if (m)
                m = (m & validMask(n)) | 1u;
            c.push_back({GroupsLo, (m & 65535) / 65535.});
            c.push_back({GroupsHi, (m >> 16) / 65535.});
        }
        return c;
    }
    void commitDraft() {
        if (!parseMeter(field.text, draftN, draftD)) {
            draftInvalid = true;
            invalidateAll();
            return;
        }
        bool output = overlay == Overlay::Output;
        Meter old = effective(output);
        // Numerator change resets grouping to Auto unless a custom partition was staged for it.
        bool keep = output && (draftN == old.n || draftCustom);
        transaction(meterChanges(draftN, draftD, output, keep));
        closeOverlay();
    }
    // ------------------------------------------------------------ Browser sheet
    Box browserBox() const {
        int w = std::min<int>(menu::kSheetMaxWidth, kWidth - 2 * int(menu::kSheetInsetX));
        int maxh = std::min<int>(menu::kSheetMaxHeight, kHeight - kBarH - int(menu::kSheetGapBelowBar) - int(menu::kSheetInsetBottom));
        int list = maxh - int(menu::kLayoutHeaderHeight) - int(menu::kLayoutFooterHeight) - int(menu::kLayoutSectionHeadHeight);
        int rows = list / int(menu::kLayoutRowHeight);
        int h = int(menu::kLayoutHeaderHeight + menu::kLayoutFooterHeight + menu::kLayoutSectionHeadHeight) + rows * int(menu::kLayoutRowHeight);
        return {int(menu::kSheetInsetX), kBarH + int(menu::kSheetGapBelowBar), w, h};
    }
    int categoryWidth() const { return clamp(int(browserBox().w * menu::kLayoutCategoryWidthFraction), 104, 170); }
    int columns() const { return browserBox().w >= menu::kLayoutTwoColumnListFromWidth ? 2 : 1; }
    // Two columns read down the first, then the second; both scroll together by whole rows.
    int perColumn() const { return std::max(1, (int(visible.size()) + columns() - 1) / columns()); }
    int maxScroll() const { return std::max(0, perColumn() - rowsVisible); }
    int cellAt(int k) const { // visible cell -> place in the list, or -1
        int row = scroll + k % rowsVisible, at = k / rowsVisible * perColumn() + row;
        return row < perColumn() && at < int(visible.size()) ? at : -1;
    }
    void reveal(int at) {
        if (at >= 0 && at < int(visible.size())) {
            int row = at % perColumn();
            scroll = clamp(row < scroll ? row : row >= scroll + rowsVisible ? row - rowsVisible + 1 : scroll, 0, maxScroll());
        }
    }
    int listTop() const { return browserBox().y + int(menu::kLayoutHeaderHeight + menu::kLayoutSectionHeadHeight); }
    Box rowBox(int k) const {
        Box s = browserBox();
        int left = s.x + categoryWidth(), w = (s.w - categoryWidth()) / columns();
        return {left + k / rowsVisible * w, listTop() + k % rowsVisible * int(menu::kLayoutRowHeight), w, int(menu::kLayoutRowHeight)};
    }
    // Kit keys are as wide as their label plus 12 px on each side.
    int keyWidth(const wchar_t *s) { return int(std::lround(textWidth(s, font(lib->narrowText, bar::kFontUiSize), bar::kFontUiTrackingEm) + bar::kFontUiSize * bar::kFontUiTrackingEm)) + 24; }
    Box searchBox() const {
        Box s = browserBox();
        return {s.x + int(menu::kLayoutPadX), s.y + 6, clamp(int(s.w * menu::kLayoutSearchWidthFraction), int(menu::kLayoutSearchMinWidth), int(menu::kLayoutSearchMaxWidth)), int(bar::kControlHeight)};
    }
    Box tabBox(int i) {
        Box q = searchBox();
        const wchar_t *names[] = {L"ALL", L"FACTORY", L"USER"};
        int x = q.x + q.w + 6;
        for (int k = 0; k < i; ++k)
            x += keyWidth(names[k]) + 6;
        return {x, q.y + 2, i < 3 ? keyWidth(names[i]) : 37, int(menu::kLayoutTabHeight)};
    }
    Box closeBox() const {
        Box s = browserBox();
        return {s.x + s.w - int(menu::kLayoutPadX) - 35, s.y + 8, 35, int(menu::kLayoutTabHeight)};
    }
    Box categoryBox(int i) const { // −1 = ALL, 0…5 factory, 6 USER
        return {browserBox().x, listTop() + (i + 1) * int(menu::kLayoutRowHeight), categoryWidth() - 1, int(menu::kLayoutRowHeight)};
    }
    static constexpr const wchar_t *kActions[] = {L"SAVE AS…", L"RENAME", L"DELETE", L"SHOW FOLDER"};
    Box actionBox(int i) {
        Box s = browserBox();
        int x = s.x + s.w - int(menu::kLayoutPadX);
        for (int k = 3; k >= i; --k)
            x -= keyWidth(kActions[k]) + (k < 3 ? 4 : 0);
        return {x, s.y + s.h - int(menu::kLayoutFooterHeight) + 6, keyWidth(kActions[i]), int(menu::kLayoutActionHeight)};
    }
    bool isFavourite(const Entry &e) const {
        wstring key = e.factory >= 0 ? L"F:" + e.name : L"U:" + e.name;
        return std::find(favourites.begin(), favourites.end(), key) != favourites.end();
    }
    void scanPresets() {
        entries.clear();
        for (int i = 0; i < 64; ++i)
            entries.push_back({factory[i].name, L"", i, categoryOf(i)});
        if (!folder.empty()) {
            WIN32_FIND_DATAW fd;
            auto h = FindFirstFileW((folder + L"\\*.ringo").c_str(), &fd);
            if (h != INVALID_HANDLE_VALUE) {
                std::vector<Entry> user;
                do {
                    wstring n = fd.cFileName;
                    user.push_back({n.substr(0, n.size() - 6), folder + L"\\" + n, -1, 6});
                } while (FindNextFileW(h, &fd));
                FindClose(h);
                std::sort(user.begin(), user.end(), [](const Entry &a, const Entry &b) { return _wcsicmp(a.name.c_str(), b.name.c_str()) < 0; });
                entries.insert(entries.end(), user.begin(), user.end());
            }
        }
        favourites.clear();
        if (auto f = _wfopen((settingsDir + L"\\favourites.txt").c_str(), L"rb")) {
            wchar_t line[256];
            while (fgetws(line, 256, f)) {
                wstring s = line;
                while (!s.empty() && (s.back() == L'\n' || s.back() == L'\r'))
                    s.pop_back();
                if (!s.empty())
                    favourites.push_back(s);
            }
            fclose(f);
        }
        filter();
    }
    void saveFavourites() {
        CreateDirectoryW(settingsDir.c_str(), nullptr);
        auto tmp = settingsDir + L"\\favourites.tmp";
        if (auto f = _wfopen(tmp.c_str(), L"wb")) {
            for (auto &s : favourites)
                fwprintf(f, L"%ls\n", s.c_str());
            fclose(f);
            MoveFileExW(tmp.c_str(), (settingsDir + L"\\favourites.txt").c_str(), MOVEFILE_REPLACE_EXISTING);
        }
    }
    void filter() {
        visible.clear();
        wstring q = upper(search.text);
        for (int i = 0; i < int(entries.size()); ++i) {
            auto &e = entries[size_t(i)];
            if (tab == 1 && e.factory < 0)
                continue;
            if (tab == 2 && e.factory >= 0)
                continue;
            if (tab == 3 && !isFavourite(e))
                continue;
            if (!q.empty()) {
                if (upper(e.name).find(q) == wstring::npos)
                    continue;
            } else if (category >= 0 && e.category != category)
                continue;
            visible.push_back(i);
        }
        scroll = clamp(scroll, 0, maxScroll());
    }
    int currentEntry() const {
        for (int i = 0; i < int(entries.size()); ++i) {
            auto &e = entries[size_t(i)];
            if (slot().preset >= 0 ? e.factory == slot().preset : (e.factory < 0 && e.name == slot().name))
                return i;
        }
        return -1;
    }
    void openBrowser() {
        open(Overlay::Browser);
        search = Field{};
        scanPresets();
        selected = currentEntry();
        reveal(int(std::find(visible.begin(), visible.end(), selected) - visible.begin()));
    }
    // Make a preset the active slot's content, with the sound it was saved with.
    void adopt(const wstring &n, int factoryIndex, const Values &v, int r) {
        Slot &s = slot();
        s.preset = factoryIndex, s.saved = v, s.savedRevision = r;
        wcsncpy(s.name, n.c_str(), 63);
        s.name[63] = 0;
        setRevision(r);
        apply(v);
        invalidateAll();
    }
    void load(int index, bool close) {
        if (index < 0 || index >= int(entries.size()))
            return;
        auto &e = entries[size_t(index)];
        Values v;
        int r = 1;
        if (e.factory >= 0)
            v = recipe(e.factory);
        else if (!readFile(e.path, v, r)) {
            say(L"COULD NOT READ " + upper(e.name));
            return;
        }
        selected = index;
        adopt(e.name, e.factory, v, r);
        if (close)
            closeOverlay();
    }
    bool readFile(const wstring &path, Values &v, int &r) {
        auto f = _wfopen(path.c_str(), L"rb");
        if (!f)
            return false;
        unsigned char data[kPresetSize + 1]; // one more than any valid file: larger files are refused, not cut
        size_t n = fread(data, 1, sizeof data, f);
        fclose(f);
        return decodePreset(data, n, v, r);
    }
    bool writeFile(const wstring &name, const Values &v) {
        if (folder.empty() || name.empty() || name.find_first_of(L"\\/:*?\"<>|") != wstring::npos)
            return false;
        SHCreateDirectoryExW(nullptr, folder.c_str(), nullptr);
        wstring path = folder + L"\\" + name + L".ringo", tmp = path + L".tmp";
        auto f = _wfopen(tmp.c_str(), L"wb");
        if (!f)
            return false;
        auto data = encodePreset(v, revision());
        bool ok = fwrite(data.data(), data.size(), 1, f) == 1;
        ok = fclose(f) == 0 && ok;
        ok = ok && MoveFileExW(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
        if (!ok)
            DeleteFileW(tmp.c_str());
        return ok;
    }
    // ------------------------------------------------------------ preset menu: the kit's Browser sheet, not Ringo's console
    // rules/PRESET_MENU_SPEC.md v1.3.0 and reference/preset_menu/menu.js, dark ink on frosted glass like the bar.
    // The name and delete panels open from it and wear the same surface.
    bool presetMenu() const { return overlay == Overlay::Browser || dialogOpen(); }
    void frosted(Box b) {
        namespace ink = menu::darkInk;
        int x0 = dp(b.x), y0 = dp(b.y), W = std::min(dp(b.x + b.w), cw) - x0, H = std::min(dp(b.y + b.h), ch) - y0;
        auto over = [](uint32_t d, uint32_t c, double a) {
            uint32_t o = 0xFF000000u;
            for (int k : {16, 8, 0}) {
                double q = d >> k & 255;
                o |= uint32_t(clamp(int(q + ((c >> k & 255) - q) * a + .5), 0, 255)) << k;
            }
            return o;
        };
        // soft shadow to the lower right, outside the sheet
        double s = ink::kShadowBlur / 2 * scale * std::sqrt(2.), sx = x0 + ink::kShadowX * scale, sy = y0 + ink::kShadowY * scale;
        int reach = int(std::ceil(ink::kShadowBlur * 1.5 * scale));
        std::vector<double> ax(size_t(cw), 0.);
        for (int x = 0; x < cw; ++x)
            ax[size_t(x)] = .5 * (std::erf((x + .5 - sx) / s) - std::erf((x + .5 - sx - W) / s));
        for (int y = std::max(0, y0 - reach); y < std::min(ch, y0 + H + reach + int(3 * scale)); ++y) {
            double ay = .5 * (std::erf((y + .5 - sy) / s) - std::erf((y + .5 - sy - H) / s)) * (ink::kShadowArgb >> 24) / 255.;
            for (int x = std::max(0, x0 - reach); x < std::min(cw, x0 + W + reach + int(3 * scale)); ++x)
                if (x < x0 || x >= x0 + W || y < y0 || y >= y0 + H)
                    frame.px[size_t(y) * cw + x] = over(frame.px[size_t(y) * cw + x], ink::kShadowArgb & 0xFFFFFF, ay * ax[size_t(x)]);
        }
        // 6 px backdrop blur. Only 5 % of it shows through the fill, so it is computed on a grid of small cells.
        int cell = std::max(1, int(2 * scale)), gw = (W + cell - 1) / cell, gh = (H + cell - 1) / cell;
        std::vector<float> a(size_t(gw) * gh * 3), t(a.size());
        for (int y = 0; y < gh; ++y)
            for (int x = 0; x < gw; ++x) {
                uint32_t p = frame.px[size_t(y0 + std::min(H - 1, y * cell + cell / 2)) * cw + x0 + std::min(W - 1, x * cell + cell / 2)];
                for (int k = 0; k < 3; ++k)
                    a[(size_t(y) * gw + x) * 3 + k] = float(p >> (16 - 8 * k) & 255);
            }
        double sigma = menu::kSurfacesBackdropBlur * scale / cell;
        int r = int(std::ceil(2.5 * sigma));
        std::vector<float> kernel(size_t(r) + 1);
        float sum = 0;
        for (int i = 0; i <= r; ++i)
            kernel[size_t(i)] = float(std::exp(-.5 * i * i / (sigma * sigma))), sum += kernel[size_t(i)] * (i ? 2 : 1);
        for (int pass = 0; pass < 2; ++pass) { // whole rows at a time: the inner loops vectorise
            auto &from = pass ? t : a;
            auto &to = pass ? a : t;
            std::fill(to.begin(), to.end(), 0.f);
            const int n = gw * 3;
            std::vector<float> line(size_t(gw + 2 * r) * 3);
            for (int y = 0; y < gh; ++y) {
                float *out = &to[size_t(y) * n];
                if (!pass)
                    for (int x = -r; x < gw + r; ++x)
                        std::copy_n(&from[(size_t(y) * gw + clamp(x, 0, gw - 1)) * 3], 3, &line[size_t(x + r) * 3]);
                for (int i = -r; i <= r; ++i) {
                    const float k = kernel[size_t(std::abs(i))] / sum, *in = pass ? &from[size_t(clamp(y + i, 0, gh - 1)) * n] : &line[size_t(i + r) * 3];
                    for (int x = 0; x < n; ++x)
                        out[x] += in[x] * k;
                }
            }
        }
        // fill over the blurred face, then the 160° sheen that fades out at 40 %, then the inset 1 px rule
        const float fillAlpha = float(ink::kFillArgb >> 24) / 255, sheenAlpha = float(ink::kSheenArgb >> 24) / 255;
        for (size_t i = 0; i < a.size(); ++i)
            a[i] += (float(ink::kFillArgb >> (16 - 8 * (i % 3)) & 255) - a[i]) * fillAlpha;
        const double rad = 160 * 3.14159265358979 / 180, dx = std::sin(rad), dy = -std::cos(rad), length = (W * dx + H * dy) * .4;
        const int edge = std::max(1, int(scale + .01));
        for (int y = 0; y < H; ++y) {
            uint32_t *to = &frame.px[size_t(y0 + y) * cw + x0];
            const float *row = &a[size_t(y / cell) * gw * 3];
            const float start = float(1 - (.5 * dx + (y + .5) * dy) / length), step = float(dx / length);
            const bool ruled = y < edge || y >= H - edge;
            for (int x = 0; x < W; row += 3)
                for (int k = 0; k < cell && x < W; ++k, ++x) {
                    float sheen = sheenAlpha * std::max(0.f, start - step * float(x)), keep = (1 - sheen);
                    if (ruled || x < edge || x >= W - edge)
                        keep *= 1 - ink::kEdgeOpacity, sheen *= 1 - ink::kEdgeOpacity;
                    float white = 255 * sheen + .5f;
                    to[x] = 0xFF000000u | uint32_t(row[0] * keep + white) << 16 | uint32_t(row[1] * keep + white) << 8 | uint32_t(row[2] * keep + white);
                }
        }
    }
    void kitText(Gdiplus::Graphics &g, const wstring &s, TFont f, float x, float y, float h, float track, int align, float room, float alpha = 1, bool stamped = false) {
        if (!stamped)
            text(g, s, f, x, y, h, Color(BYTE((bar::darkInk::kTextShadowArgb >> 24) * alpha), 255, 255, 255), track, align, room, false, bar::darkInk::kTextShadowY);
        text(g, s, f, x, y, h, stamped ? argb(menu::darkInk::kStampText) : argb(kInk, alpha), track, align, room);
    }
    void kitCut(Gdiplus::Graphics &g, Box b, float grow, const Color *fillColor, const Color *line) {
        auto st = g.Save();
        g.ResetTransform();
        Gdiplus::GraphicsPath p;
        float t = float(stroke(bar::kStroke));
        deviceKey(p, b.x - grow, b.y - grow, b.w + 2 * grow, b.h + 2 * grow, line ? t / 2 : 0);
        if (fillColor) {
            Gdiplus::SolidBrush f(*fillColor);
            g.FillPath(&f, &p);
        }
        if (line) {
            Gdiplus::Pen pen(*line, t);
            g.DrawPath(&pen, &p);
        }
        g.Restore(st);
    }
    void kitItem(Gdiplus::Graphics &g, const Item &it) {
        Box b = it.box;
        bool hot = hoverItem == it.id && !it.disabled, focused = focusItem == it.id;
        const Color ink = argb(kInk), soft = argb(kInk, bar::kHoverFillOpacity), ring = argb(kInk, bar::kFocusOpacity);
        auto ui = font(lib->narrowText, bar::kFontUiSize), mono = font(lib->monoText, bar::kFontPresetSize), small = font(lib->narrowText, 10.f);
        float x = float(b.x), y = float(b.y), w = float(b.w), h = float(b.h), cx = x + w / 2, cy = y + h / 2;
        bool category = overlay == Overlay::Browser && it.id >= iCategory && it.id < iCategory + 8;
        if (it.kind == Item::Preset || category) {
            bool marked = it.kind == Item::Preset && visible[size_t(cellAt(it.id - iPreset))] == selected;
            if (it.on)
                kitCut(g, b, 0, &ink, nullptr);
            else if (hot || marked)
                kitCut(g, b, 0, &soft, nullptr);
            if (category)
                kitText(g, upper(it.label), ui, x + 31, y, h, bar::kFontUiTrackingEm, 0, w - 45, 1, it.on);
            else {
                auto &e = entries[size_t(visible[size_t(cellAt(it.id - iPreset))])];
                if (isFavourite(e)) {
                    Gdiplus::SolidBrush led(argb(kAmber));
                    PointF p[] = {{x + 14, cy - 4.5f}, {x + 20.6f, cy - 4.5f}, {x + 23, cy + 4.5f}, {x + 16.4f, cy + 4.5f}};
                    g.FillPolygon(&led, p, 4);
                }
                float tail = 0;
                if (!search.text.empty()) {
                    wstring c = upper(e.category < 6 ? categories[e.category] : L"User");
                    tail = textWidth(c, small, bar::kFontUiTrackingEm) + 8;
                    kitText(g, c, small, x + w - 14, y, h, bar::kFontUiTrackingEm, 2, 1e9f, .55f, it.on);
                }
                kitText(g, it.label + (it.on && edited(view.v) ? L" *" : L""), mono, x + 31, y, h, 0, 0, w - 45 - tail, 1, it.on);
            }
        } else if (it.kind == Item::Field) {
            bool searching = overlay == Overlay::Browser, empty = it.label.empty() && searching;
            const Color paper = argb(menu::darkInk::kSearchFillArgb);
            kitCut(g, b, 0, &paper, &ink);
            const Field &f = searching ? search : field;
            wstring s = empty ? L"Search" : it.label;
            while (s.size() > 1 && textWidth(s, mono) > w - 30) // the end being typed stays in view
                s.erase(0, 1);
            float tw = textWidth(s, mono);
            if (f.all && !empty)
                fill(g, x + 12, y + 5, tw + 4, h - 10, soft);
            kitText(g, s, mono, x + 14, y, h, 0, 0, 1e9f, empty ? .5f : 1);
            if ((focusItem < 0 || focused) && !empty && blink)
                fill(g, x + 15 + tw, y + 6, 1, h - 12, ink);
        } else {
            float alpha = it.disabled ? bar::kDisabledOpacity : 1;
            const Color line = argb(kInk, alpha);
            kitCut(g, b, 0, it.on ? &ink : hot ? &soft : nullptr, &line);
            Color c = it.on ? argb(menu::darkInk::kStampText) : line;
            if (it.kind == Item::Close)
                cross(g, cx, cy, c, 3.2f, 1.9f);
            else if (it.kind == Item::Star)
                star(g, cx, cy, 5.5f, c, true);
            else
                kitText(g, upper(it.label), ui, cx, y, h, bar::kFontUiTrackingEm, 1, 1e9f, alpha, it.on);
        }
        if (focused)
            kitCut(g, b, bar::kFocusOffset, nullptr, &ring);
    }
    void drawPresetMenu() {
        auto real = overlay;
        int hovered = hoverItem, focusedItem = focusItem;
        if (dialogOpen()) // the sheet stays visible underneath
            overlay = Overlay::Browser, hoverItem = -1, focusItem = 9999;
        Box s = browserBox();
        frosted(s);
        auto head = font(lib->narrowText, menu::kLayoutSectionHeadSize);
        onFrame([&](Gdiplus::Graphics &g) {
            const Color line = argb(kInk, menu::kLayoutDividerOpacity);
            float top = float(s.y) + menu::kLayoutHeaderHeight, listX = float(s.x + categoryWidth());
            fill(g, listX - 1, top, 1, s.h - menu::kLayoutHeaderHeight - menu::kLayoutFooterHeight, line);
            fill(g, float(s.x), s.y + s.h - menu::kLayoutFooterHeight, float(s.w), 1, line);
            wstring section = !search.text.empty() ? std::to_wstring(visible.size()) + (visible.size() == 1 ? L" MATCH" : L" MATCHES")
                              : category < 0 ? wstring(L"ALL") : category < 6 ? upper(categories[category]) : wstring(L"USER");
            for (int i = 0; i < 2; ++i) // section heads sit 3 px above the rows
                kitText(g, i ? section : L"CATEGORY", head, i ? listX + 14 : s.x + 14.f, top + 9, 10, bar::kFontUiTrackingEm, 0, 1e9f, menu::kLayoutSectionHeadOpacity);
            for (auto &it : items())
                kitItem(g, it);
            if (maxScroll() > 0) {
                float hb = menu::kLayoutSectionHeadHeight + rowsVisible * menu::kLayoutRowHeight, hi = menu::kLayoutSectionHeadHeight + perColumn() * menu::kLayoutRowHeight;
                float size = std::max(16.f, (hb - 4) * hb / hi), travel = hb - 4 - size;
                fill(g, s.x + s.w - 4.f, top + 2 + travel * float(scroll) / float(maxScroll()), menu::kLayoutScrollBarWidth, size, argb(kInk, menu::kLayoutScrollBarOpacity));
            }
        });
        overlay = real, hoverItem = hovered, focusItem = focusedItem;
        if (!dialogOpen())
            return;
        Box p = dialogBox();
        frosted(p);
        onFrame([&](Gdiplus::Graphics &g) {
            kitText(g, overlay == Overlay::Delete ? L"DELETE USER PRESET" : renaming ? L"RENAME PRESET" : L"SAVE PRESET AS", head, p.x + 14.f, p.y + 12.f, 20,
                    bar::kFontUiTrackingEm, 0, 1e9f, menu::kLayoutSectionHeadOpacity);
            if (overlay == Overlay::Delete)
                kitText(g, slot().name, font(lib->monoText, bar::kFontPresetSize), p.x + 14.f, p.y + 42.f, 28, 0, 0, p.w - 28.f);
            for (auto &it : items())
                kitItem(g, it);
        });
    }
    // ------------------------------------------------------------ one frame
    void capture() {
        proc.live.read(lastLive); // keeps the previous block when the audio thread is mid-publish
        view.v = values(), view.live = lastLive, view.host = proc.hostMeter.load(), view.revision = revision();
        view.now = GetTickCount64();
        std::copy(std::begin(meters), std::end(meters), view.meters);
        unsigned head = proc.cursor.load(std::memory_order_acquire);
        int stride = session().view == 1 ? 1 : 3;
        for (int i = 0; i < kTraceWidth; ++i) {
            Point p{};
            for (int n = 0; n < stride; ++n) {
                auto &q = proc.scope[(head + unsigned((i - kTraceWidth) * stride + n)) % Plugin::kScope];
                float s[] = {q.in.load(std::memory_order_relaxed), q.out.load(std::memory_order_relaxed)};
                p.cut |= q.cut.load(std::memory_order_relaxed);
                for (int j = 0; j < 2; ++j) {
                    float c = std::isfinite(s[j]) ? clamp(s[j], -1.f, 1.f) : 0;
                    p.lo[j] = std::min(p.lo[j], c), p.hi[j] = std::max(p.hi[j], c);
                }
            }
            view.trace[size_t(i)] = p;
        }
    }
    void compose() {
        renderFace();
        renderBar();
        std::memcpy(frame.px, layer.data(), layer.size() * 4);
        drawTrace();
        onFrame([&](Gdiplus::Graphics &g) { drawFace(g); });
        if (presetMenu())
            drawPresetMenu();
    }
    // GDI+ on the frame. Everything it draws is finished when this returns, so raw pixels may follow.
    template <class Draw> void onFrame(Draw draw) {
        Gdiplus::Bitmap target(cw, ch, cw * 4, PixelFormat32bppRGB, (BYTE *)frame.px);
        Gdiplus::Graphics g(&target);
        g.SetPageUnit(Gdiplus::UnitPixel);
        g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);
        g.ScaleTransform(float(scale), float(scale));
        draw(g);
        g.Flush(Gdiplus::FlushIntentionSync);
    }
    void drawFace(Gdiplus::Graphics &g) {
        displayArea(g);
        auto p = decode(view.v, view.host, false);
        lcd(g, kInput.x, p.in, view.v[Sync] >= .5, view.v[Sync] >= .5 && !view.host);
        lcd(g, kOutput.x, p.out, false, false);
        if (keyboard && focus >= tClickIn && !menuOpen()) {
            bool dark = focus <= tClickOut || focus == tRhythm || focus == tCharBank;
            focusRing(g, targetBox(focus), dark ? Color(178, 230, 222, 205) : argb(kInk, .7f));
        }
        if (menuOpen() && !presetMenu())
            drawOverlay(g);
    }
    // Size every device buffer to the client area. The host's content scale decides the logical scale; a host that
    // simply hands over another size gets the largest face that fits.
    bool fit() {
        RECT r{};
        GetClientRect(hwnd, &r);
        int w = r.right, h = r.bottom;
        if (w <= 0 || h <= 0)
            return false;
        if (w == cw && h == ch && frame.px)
            return true;
        if (std::abs(w - kWidth * scale) > 1.01 || std::abs(h - kHeight * scale) > 1.01)
            scale = clamp(std::min(w / double(kWidth), h / double(kHeight)), .25, 4.);
        cw = w, ch = h;
        int want = scale > 1.01 ? 2 : 1;
        R = lib->ensure(want - 1) ? want : 1;
        if (!lib->ensure(R - 1) || !frame.create(cw, ch)) {
            cw = ch = 0;
            return false;
        }
        buffer.assign(size_t(kWidth * R) * kHeight * R, 0xFF000000u);
        layer.assign(size_t(cw) * ch, 0xFF000000u);
        // Exact 1x and 2x windows map pixel to pixel; everything else shares one fixed transform.
        resampler.build(kWidth * R, kHeight * R, std::min(cw, int(std::lround(kWidth * scale))),
                        std::min(ch, int(std::lround(kHeight * scale))), R / scale);
        faceReady = barReady = false, stale = true;
        return true;
    }
    bool refresh() {
        if (!lib->ok || !fit())
            return false;
        if (stale) {
            LARGE_INTEGER a, b, f;
            QueryPerformanceCounter(&a);
            capture();
            compose();
            stale = false;
            QueryPerformanceCounter(&b), QueryPerformanceFrequency(&f);
            if (paintTimes.size() < 100000)
                paintTimes.push_back(uint32_t((b.QuadPart - a.QuadPart) * 1000000 / f.QuadPart));
        }
        return true;
    }
    void present(HDC dc) {
        if (!refresh())
            return;
        if (!frame.show(dc)) {
            wchar_t s[80];
            swprintf(s, 80, L"Ringo: BitBlt failed, error %lu\n", GetLastError());
            OutputDebugStringW(s);
        }
    }
    void paint() {
        PAINTSTRUCT ps{};
        auto dc = BeginPaint(hwnd, &ps);
        present(dc);
        EndPaint(hwnd, &ps);
    }
    // ------------------------------------------------------------ hit testing
    int faceTarget(int x, int y) const {
        for (int t = 0; t < tFaceCount; ++t) {
            Box b = targetBox(t);
            if (t >= tKnob0) {
                Box k = {kKnobX[t - tKnob0] - 66, 452, 132, 122};
                if (k.contains(x, y))
                    return t;
            } else if (b.contains(x, y))
                return t;
        }
        return -1;
    }
    int barTarget(int x, int y) const {
        for (int i = 0; i < 12; ++i)
            if (barBox(barKeys[i]).contains(x, y))
                return i;
        return -1;
    }
    int paramAt(int x, int y) const {
        int t = faceTarget(x, y);
        if (t >= tKnob0)
            return knobParam(t - tKnob0);
        switch (t) {
        case tMix: return Mix;
        case tClickIn: return ClickIn;
        case tClickOut: return ClickOut;
        case tLock: return Lock;
        case tEvolve: return Evolve;
        case tSync: return Sync;
        case tClock: return Fit;
        case tCharIn: return Character;
        case tInput: return InN;
        case tOutput: return OutN;
        }
        if (y < kBarH && barTarget(x, y) == 11)
            return Bypass;
        return -1;
    }
    // ------------------------------------------------------------ actions
    void regenerateAction() {
        auto v = values();
        if (v[Lock] >= .5) {
            say(L"LOCKED · UNLOCK TO REGENERATE");
            return;
        }
        Settings p = decode(v, proc.hostMeter.load(), false);
        Grid g;
        g.update(p);
        Plan before, after;
        makePlan(g, p.seed, p.variation, before);
        auto r = regenerate(p);
        makePlan(g, r.seed, r.variation, after);
        int changed = 0;
        for (int j = 0; j < std::min(g.cells, kMaxCells); ++j)
            changed += before.src[j] != after.src[j];
        transaction({{Seed, normal(Seed, r.seed)}, {Variation, r.variation}});
        flashUntil = GetTickCount64() + 160;
        if (before.oneSource)
            say(L"ONE SOURCE · NOTHING TO REARRANGE");
        else if (!r.changed)
            say(L"NO OTHER PLAN AT THIS SETTING");
        else
            say(L"NEW PATTERN · " + std::to_wstring(changed) + (changed == 1 ? L" SLOT" : L" SLOTS") +
                (v[Variation] <= 0 ? L" · VARIATION 25%" : L""));
    }
    void toggle(int id) {
        auto v = values();
        if (id == Evolve && v[Evolve] < .5 && v[Variation] <= 0) {
            transaction({{Evolve, 1}, {Variation, .25}});
            say(L"EVOLVE ON · VARIATION RAISED TO 25%");
            return;
        }
        edit(id, v[id] >= .5 ? 0 : 1);
    }
    void activate(int t, bool shift, int x = -1) {
        auto v = values();
        switch (t) {
        case tView: session().view = (session().view + 1) % 3; invalidateAll(); break;
        case tClickIn: toggle(ClickIn); break;
        case tClickOut: toggle(ClickOut); break;
        case tRegenerate: regenerateAction(); break;
        case tLock: toggle(Lock); break;
        case tEvolve: toggle(Evolve); break;
        case tSync: toggle(Sync); break;
        case tInput: openPicker(false); break;
        case tOutput: openPicker(true); break;
        case tClock:
            if (x < 0)
                edit(Fit, v[Fit] >= .5 ? 0 : 1);
            else
                edit(Fit, x >= kClock.x + kClock.w / 2 ? 1 : 0);
            break;
        case tRhythm: session().bank = 0; endGestures(); invalidateAll(); break;
        case tCharBank: session().bank = 1; endGestures(); invalidateAll(); break;
        case tCharIn: toggle(Character); break;
        default:
            if (t >= tKnob0 && knobParam(t - tKnob0) == Chop) {
                int k = chopIndex(float(v[Chop]));
                edit(Chop, chopCanonical(clamp(k + (shift ? -1 : 1), 0, 3)));
            }
        }
    }
    void barAction(int i) {
        auto v = values();
        Session &s = session();
        switch (i) {
        case 0:
        case 1: {
            scanPresets();
            int cur = currentEntry(), n = int(entries.size());
            load(cur < 0 ? 0 : (cur + (i ? 1 : -1) + n) % n, false);
            break;
        }
        case 2: openBrowser(); break;
        case 3: openBrowser(); startName(false); break;
        case 4:
            setRevision(slot().savedRevision);
            apply(slot().saved);
            break;
        case 5:
        case 6:
            if (s.active != i - 5) {
                s.slot[s.active].values = v;
                s.slot[s.active].revision = revision();
                s.active = i - 5;
                int r = s.slot[s.active].revision;
                setRevision(r);
                apply(s.slot[s.active].values);
            }
            break;
        case 7:
            s.clip = v, s.clipRevision = revision(), s.hasCopy = true;
            say(L"COPIED SLOT " + wstring(s.active ? L"B" : L"A"));
            break;
        case 8:
            if (s.hasCopy) {
                setRevision(s.clipRevision);
                apply(s.clip);
            }
            break;
        case 9: open(Overlay::Settings); break;
        case 10: open(Overlay::More); break;
        case 11: edit(Bypass, v[Bypass] >= .5 ? 0 : 1); break;
        }
        invalidateAll();
    }
    void menuAction(int id) {
        bool settings = overlay == Overlay::Settings;
        closeOverlay();
        if (settings) {
            if (id == 0)
                edit(PrintClicks, values()[PrintClicks] >= .5 ? 0 : 1);
            if (id == 1)
                showFolder();
            if (id == 2 || id == 3) {
                setRevision(id - 2);
                say(id == 3 ? L"BETA.4 SOUND · REVERT OR SETTINGS RETURNS TO BETA.3" : L"BETA.3 SOUND, AS SAVED", 3000);
            }
        } else {
            if (id == 0)
                importFile();
            if (id == 1) {
                scanPresets();
                load(0, false);
            }
        }
    }
    void importFile() {
        wchar_t path[MAX_PATH]{};
        OPENFILENAMEW o{};
        o.lStructSize = sizeof(o);
        o.hwndOwner = hwnd;
        o.lpstrFile = path;
        o.nMaxFile = MAX_PATH;
        o.lpstrFilter = L"Ringo preset\0*.ringo\0\0";
        o.Flags = OFN_NOCHANGEDIR | OFN_FILEMUSTEXIST;
        if (!GetOpenFileNameW(&o))
            return;
        Values v;
        int r = 0;
        if (!readFile(path, v, r)) {
            say(L"NOT A RINGO PRESET");
            return;
        }
        wstring n = PathFindFileNameW(path);
        if (n.size() > 6)
            n.resize(n.size() - 6);
        adopt(n, -1, v, r);
    }
    void showFolder() {
        SHCreateDirectoryExW(nullptr, folder.c_str(), nullptr);
        ShellExecuteW(nullptr, L"open", folder.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    }
    void startName(bool rename) {
        open(Overlay::Name);
        renaming = rename;
        field.text = slot().preset >= 0 && !rename ? wstring(slot().name) + L" copy" : wstring(slot().name);
        field.all = true;
    }
    void backToBrowser() {
        renaming = false;
        field = Field{};
        scanPresets();
        open(Overlay::Browser);
    }
    void finishName() {
        auto v = values();
        wstring n = field.text;
        while (!n.empty() && iswspace(n.back()))
            n.pop_back();
        if (n.empty())
            return;
        auto rename = [&](Slot &s) {
            wcsncpy(s.name, n.c_str(), 63);
            s.name[63] = 0;
        };
        if (renaming) {
            int cur = currentEntry();
            if (cur >= 0 && entries[size_t(cur)].factory < 0 && n.find_first_of(L"\\/:*?\"<>|") == wstring::npos) {
                wstring to = folder + L"\\" + n + L".ringo";
                if (MoveFileExW(entries[size_t(cur)].path.c_str(), to.c_str(), 0))
                    rename(slot());
                else
                    say(L"RENAME FAILED · NAME IN USE?");
            } else
                say(L"RENAME FAILED · CHECK THE NAME");
        } else if (writeFile(n, v)) {
            Slot &s = slot();
            s.preset = -1, s.saved = v, s.savedRevision = s.revision = revision();
            rename(s);
        } else
            say(L"COULD NOT SAVE · CHECK THE NAME");
        backToBrowser();
    }
    void deleteCurrent() {
        int cur = currentEntry();
        if (cur >= 0 && entries[size_t(cur)].factory < 0) {
            DeleteFileW(entries[size_t(cur)].path.c_str());
            slot().preset = -1;
        }
        backToBrowser();
    }
    void toggleFavourite(int index) {
        auto &e = entries[size_t(index)];
        wstring key = (e.factory >= 0 ? L"F:" : L"U:") + e.name;
        auto it = std::find(favourites.begin(), favourites.end(), key);
        if (it == favourites.end())
            favourites.push_back(key);
        else
            favourites.erase(it);
        saveFavourites();
        filter();
        invalidateAll();
    }
    void setDraft(int n, int d) {
        field.text = std::to_wstring(n) + L"/" + std::to_wstring(d);
        field.all = false;
        if (n != draftN)
            draftMask = 0, draftCustom = false;
        draftN = n, draftD = d, draftInvalid = false;
        invalidateAll();
    }
    // One item, chosen by pointer or keyboard.
    void act(const Item &it, int x = -1) {
        if (it.disabled)
            return;
        int id = it.id;
        if (overlay == Overlay::Settings || overlay == Overlay::More)
            return menuAction(id - iRow);
        if (dialogOpen()) {
            if (id == iApply)
                overlay == Overlay::Name ? finishName() : deleteCurrent();
            if (id == iCancel)
                backToBrowser();
            return;
        }
        if (overlay == Overlay::Browser) {
            if (id == iClose)
                return closeOverlay();
            if (id >= iPreset) {
                int index = visible[size_t(cellAt(id - iPreset))];
                if (x >= it.box.x + 10 && x < it.box.x + 27) // the favourite mark's place
                    return toggleFavourite(index);
                return load(index, true);
            }
            if (id >= iAction) {
                if (id == iAction + 3)
                    showFolder();
                else if (id == iAction + 2)
                    open(Overlay::Delete);
                else
                    startName(id == iAction + 1);
                return;
            }
            if (id >= iCategory)
                category = id - iCategory - 1, search.text.clear();
            else if (id >= iTab)
                tab = id - iTab;
            else
                return;
            scroll = 0;
            filter();
            return invalidateAll();
        }
        // meter picker
        bool output = overlay == Overlay::Output;
        if (id == iClose || id == iCancel)
            return closeOverlay(); // nothing written
        if (id == iApply)
            return commitDraft();
        if (id >= iChip && id < iChip + 10) {
            int n, d;
            parseMeter(commons[id - iChip], n, d);
            transaction(meterChanges(n, d, output, output && n == effective(output).n));
            return closeOverlay();
        }
        int n, d;
        draft(n, d);
        if (id >= iNDown && id <= iDUp) {
            if (id <= iNUp)
                n = clamp(n + (id == iNUp ? 1 : -1), 1, 32);
            else
                d = clamp(d + (id == iDUp ? 1 : -1), 1, 32);
            setDraft(n, d);
        } else if (id == iSync)
            edit(Sync, values()[Sync] >= .5 ? 0 : 1);
        else if (id >= iPart) {
            // Partition presets commit at once and keep the picker open for listening.
            uint32_t m = partitions(n)[size_t(id - iPart)];
            draftMask = m, draftCustom = false;
            transaction({{GroupsLo, (m & 65535) / 65535.}, {GroupsHi, (m >> 16) / 65535.}});
        } else if (id >= iCell) {
            uint32_t eff = effectiveGroups(draftN == n ? draftMask : 0, n);
            draftMask = (eff ^ (1u << (id - iCell))) | 1u;
            draftN = n, draftCustom = true;
            invalidateAll();
        }
    }
    void overlayClick(int x, int y) {
        if (!overlayBox().contains(x, y)) { // an outside click only ever closes
            swallowDouble = true;
            return dialogOpen() ? backToBrowser() : closeOverlay();
        }
        for (auto &it : items())
            if (it.box.contains(x, y)) {
                focusItem = -1;
                auto before = overlay;
                act(it, x);
                swallowDouble = overlay != before;
                return;
            }
    }
    void startEntry(int id) {
        open(Overlay::Entry);
        entryParam = id;
        auto v = values();
        wstring t = valueText(id, v[id]);
        for (auto &c : t)
            if (c == L'−')
                c = L'-';
        if (!t.empty() && (t.back() == L'%' || t.back() == L'×'))
            t.pop_back();
        field.text = t;
        field.all = true;
        invalidateAll();
    }
    void finishEntry(bool accept) {
        if (accept) {
            double x;
            if (parseNumber(field.text, x)) {
                int id = entryParam;
                double norm;
                if (id == Chop)
                    norm = chopCanonical(x >= 8 ? 3 : x >= 4 ? 2 : x >= 2 ? 1 : 0);
                else
                    norm = normal(id, x);
                edit(id, norm);
            } else
                say(L"NOT A NUMBER · NOTHING CHANGED");
        }
        overlay = Overlay::None;
        entryParam = -1;
        field = Field{};
        invalidateAll();
    }
    // ------------------------------------------------------------ continuous control contract
    void startDrag(int t, int id, double x, double y) {
        endGestures();
        drag = id, dragTarget = t;
        lastX = x, lastY = y, held = 0, travel = 0, moved = false;
        proc.beginEdit(ParamID(id));
        SetCapture(hwnd);
    }
    void dragTo(double x, double y, bool shift) {
        double d = (x - lastX) - (y - lastY);
        lastX = x, lastY = y;
        if (d == 0)
            return;
        travel += std::abs(d);
        if (travel > 2)
            moved = true;
        double v = proc.getParamNormalized(ParamID(drag));
        if (drag == Chop) { // stepped: 24 px per step
            held += d;
            int k = chopIndex(float(v));
            while (held >= 24 && k < 3)
                held -= 24, ++k;
            while (held <= -24 && k > 0)
                held += 24, --k;
            if (k == 0 || k == 3)
                held = clamp(held, -24., 24.);
            if (k != chopIndex(float(v)))
                write(Chop, chopCanonical(k));
            invalidateAll();
            return;
        }
        double factor = shift ? .1 : 1;
        if (drag == Swing && !shift) { // 6 px detent at the centre
            double c = .5;
            if (v == c) {
                held += d;
                if (std::abs(held) <= 6)
                    return;
                d = held - (held > 0 ? 6 : -6);
                held = 0;
            } else {
                double next = v + d * factor / 250;
                if ((v - c) * (next - c) < 0) {
                    double used = (c - v) * 250 / factor;
                    held = d - used;
                    write(Swing, c);
                    invalidateAll();
                    if (std::abs(held) <= 6)
                        return;
                    d = held - (held > 0 ? 6 : -6);
                    held = 0;
                    v = c;
                }
            }
        }
        write(drag, v + d * factor / 250);
        invalidateAll();
    }
    void wheelEdit(int id, double notches, bool shift) {
        if (wheel != id) {
            endGestures();
            wheel = id;
            proc.beginEdit(ParamID(id));
            wheelAccum = 0;
        }
        wheelUntil = GetTickCount64() + 400;
        double v = proc.getParamNormalized(ParamID(id));
        if (id == Chop) {
            wheelAccum += notches;
            int k = chopIndex(float(v));
            while (wheelAccum >= 1)
                wheelAccum -= 1, k = std::min(3, k + 1);
            while (wheelAccum <= -1)
                wheelAccum += 1, k = std::max(0, k - 1);
            write(id, chopCanonical(k));
        } else
            write(id, v + notches * (shift ? .001 : .01));
        invalidateAll();
    }
    void keyStep(int id, double delta) {
        proc.beginEdit(ParamID(id));
        double v = proc.getParamNormalized(ParamID(id));
        if (id == Chop)
            write(id, chopCanonical(clamp(chopIndex(float(v)) + (delta > 0 ? 1 : -1), 0, 3)));
        else
            write(id, v + delta);
        proc.endEdit(ParamID(id));
        invalidateAll();
    }
    int focusParam() const {
        if (focus >= tKnob0 && focus <= tKnob3)
            return knobParam(focus - tKnob0);
        if (focus == tMix)
            return Mix;
        return -1;
    }
    void moveFocus(bool back) {
        // bar first (−2 … −13), then the face in visual order
        int order[12 + tFaceCount], n = 0;
        for (int i = 0; i < 12; ++i)
            order[n++] = -2 - i;
        for (int t = 0; t < tFaceCount; ++t)
            order[n++] = t;
        int at = int(std::find(order, order + n, focus) - order);
        at = at >= n ? (back ? n - 1 : 0) : (at + (back ? n - 1 : 1)) % n;
        focus = order[at];
        invalidateAll();
    }
    // ------------------------------------------------------------ window procedure
    static LRESULT CALLBACK wnd(HWND w, UINT m, WPARAM a, LPARAM b) {
        auto *self = (Editor *)GetWindowLongPtrW(w, GWLP_USERDATA);
        if (!self)
            return DefWindowProcW(w, m, a, b);
        return self->handle(m, a, b);
    }
    LRESULT handle(UINT m, WPARAM a, LPARAM b) {
        double x = GET_X_LPARAM(b) / scale, y = GET_Y_LPARAM(b) / scale;
        int ix = int(x), iy = int(y);
        bool shift = GetKeyState(VK_SHIFT) < 0, ctrl = GetKeyState(VK_CONTROL) < 0;
        switch (m) {
        case WM_PAINT:
            paint();
            return 0;
        case WM_ERASEBKGND:
            return 1;
        case WM_PRINTCLIENT: // the same complete frame into any DC (captures, hosts that print windows)
            present((HDC)a);
            return 0;
        case WM_SIZE:
            invalidateAll();
            return 0;
        case kProbeRebuild: // test host: drop every cache and compose the same captured content again
            if (hwnd && frame.px) {
                faceReady = barReady = false;
                compose();
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return LRESULT(paintTimes.size());
        case kProbeTime: // test host: microseconds of composed frame a, or forget them
            if (b)
                paintTimes.clear();
            return a < paintTimes.size() ? LRESULT(paintTimes[a]) : -1;
        case WM_GETDLGCODE:
            return DLGC_WANTALLKEYS | DLGC_WANTCHARS | DLGC_WANTARROWS | DLGC_WANTTAB;
        case WM_TIMER:
            tick();
            return 0;
        case WM_LBUTTONDOWN:
        case WM_LBUTTONDBLCLK: {
            SetFocus(hwnd);
            bool dbl = m == WM_LBUTTONDBLCLK;
            if (dbl && std::exchange(swallowDouble, false))
                return 0; // second half of a click that closed an overlay
            swallowDouble = false;
            if (std::exchange(keyboard, false))
                invalidateAll();
            if (overlay == Overlay::Entry) {
                finishEntry(true); // click outside accepts
                return 0;
            }
            if (menuOpen()) {
                overlayClick(ix, iy);
                return 0;
            }
            if (iy < kBarH) {
                int i = barTarget(ix, iy);
                if (i >= 0 && !barDisabled(barKeys[i])) {
                    pressBar = i;
                    focus = -2 - i;
                    invalidateAll();
                    SetCapture(hwnd);
                }
                return 0;
            }
            // Double-click the value readout in the glass for typed entry.
            if (dbl && Box{136, 208, 480, 22}.contains(ix, iy)) {
                int id = focusParam();
                if (id < 0 && hover >= tKnob0)
                    id = knobParam(hover - tKnob0);
                if (id >= 0)
                    startEntry(id);
                return 0;
            }
            int t = faceTarget(ix, iy);
            if (t < 0 && kGlass.contains(ix, iy))
                t = tView;
            if (t < 0)
                return 0;
            focus = t;
            if (t == tView) {
                for (int i = 0; i < 3; ++i) {
                    Box tb = {176 + i * 78, 106, 74, 22};
                    if (tb.contains(ix, iy)) {
                        session().view = i;
                        return invalidateAll(), 0;
                    }
                }
                activate(t, shift);
                return 0;
            }
            int id = t >= tKnob0 ? knobParam(t - tKnob0) : t == tMix ? Mix : -1;
            if (id >= 0) {
                if ((dbl || ctrl) && id != Chop) {
                    edit(id, defaults()[id]); // reset gesture
                    return 0;
                }
                startDrag(t, id, x, y);
                return 0;
            }
            activate(t, shift, ix);
            return 0;
        }
        case WM_MOUSEMOVE: {
            if (drag >= 0) {
                dragTo(x, y, shift);
                return 0;
            }
            TRACKMOUSEEVENT tme{sizeof(tme), TME_LEAVE, hwnd, 0};
            TrackMouseEvent(&tme);
            int hb = iy < kBarH && overlay == Overlay::None ? barTarget(ix, iy) : -1;
            int hf = iy >= kBarH && overlay == Overlay::None ? faceTarget(ix, iy) : -1;
            int hi = -1;
            if (menuOpen())
                for (auto &it : items())
                    if (it.box.contains(ix, iy)) {
                        hi = it.id;
                        break;
                    }
            if (hb != hoverBar) {
                hoverBar = hb;
                invalidateAll();
            }
            if (hf != hover) {
                hover = hf;
                hoverSince = GetTickCount64(), hoverShown = false;
                invalidateAll();
            }
            if (hi != hoverItem) {
                hoverItem = hi;
                invalidateAll();
            }
            return 0;
        }
        case WM_MOUSELEAVE:
            hover = hoverBar = hoverItem = -1;
            invalidateAll();
            return 0;
        case WM_LBUTTONUP: {
            if (pressBar >= 0) {
                int i = pressBar;
                pressBar = -1;
                if (GetCapture() == hwnd)
                    ReleaseCapture();
                if (barTarget(ix, iy) == i)
                    barAction(i);
                invalidateAll();
                return 0;
            }
            if (drag >= 0) {
                bool click = !moved;
                int id = drag, t = dragTarget;
                endGestures();
                if (click && id == Chop) // stepped control: click next, Shift+click previous
                    activate(t, shift);
            }
            return 0;
        }
        case WM_CAPTURECHANGED:
        case WM_KILLFOCUS:
        case WM_CANCELMODE:
            endGestures();
            if (pressBar >= 0)
                pressBar = -1, invalidateAll();
            return 0;
        case WM_RBUTTONDOWN:
            return 0;
        case WM_RBUTTONUP: { // the host's parameter menu; never changes the parameter
            endGestures();
            if (menuOpen())
                return 0;
            int id = paramAt(ix, iy);
            FUnknownPtr<IComponentHandler3> h(proc.getComponentHandler());
            if (id >= 0 && h) {
                ParamID pid = ParamID(id);
                if (auto *menuPtr = h->createContextMenu(this, &pid)) {
                    menuPtr->popup(UCoord(GET_X_LPARAM(b)), UCoord(GET_Y_LPARAM(b)));
                    menuPtr->release();
                }
            }
            return 0;
        }
        case WM_MOUSEWHEEL: {
            POINT pt{GET_X_LPARAM(b), GET_Y_LPARAM(b)};
            ScreenToClient(hwnd, &pt);
            int px = int(pt.x / scale), py = int(pt.y / scale);
            double notches = GET_WHEEL_DELTA_WPARAM(a) / double(WHEEL_DELTA);
            if (overlay == Overlay::Browser) {
                scroll = clamp(scroll - int(notches * 3), 0, maxScroll());
                invalidateAll();
                return 0;
            }
            if (overlay != Overlay::None)
                return 0;
            int t = faceTarget(px, py);
            int id = t >= tKnob0 ? knobParam(t - tKnob0) : t == tMix ? Mix : -1;
            if (id >= 0)
                wheelEdit(id, notches, shift);
            return 0;
        }
        case WM_CHAR: {
            wchar_t c = wchar_t(a);
            if (std::exchange(eatChar, false) || c < 32)
                return 0;
            if (overlay == Overlay::Entry || overlay == Overlay::Input || overlay == Overlay::Output || overlay == Overlay::Name) {
                field.put(c);
                focusItem = -1;
                if (overlay == Overlay::Input || overlay == Overlay::Output)
                    draftInvalid = false;
                invalidateAll();
            } else if (overlay == Overlay::Browser) {
                search.put(c);
                focusItem = -1;
                scroll = 0;
                filter();
                invalidateAll();
            }
            return 0;
        }
        case WM_KEYDOWN:
            key(a, shift, ctrl);
            return 0;
        case WM_NCDESTROY:
            hwnd = nullptr;
            break;
        }
        return DefWindowProcW(hwnd, m, a, b);
    }
    void paste(Field &f) {
        if (!OpenClipboard(hwnd))
            return;
        if (auto h = GetClipboardData(CF_UNICODETEXT)) {
            if (auto *p = (const wchar_t *)GlobalLock(h)) {
                for (; *p && f.text.size() < 48; ++p)
                    if (*p >= 32)
                        f.put(*p);
                GlobalUnlock(h);
            }
        }
        CloseClipboard();
    }
    void overlayKey(WPARAM k, bool shift, bool ctrl) {
        auto list = items();
        auto focused = std::find_if(list.begin(), list.end(), [&](const Item &i) { return i.id == focusItem; });
        bool rows = overlay == Overlay::Settings || overlay == Overlay::More;
        // Tab walks every enabled control once; preset rows are reached with the arrows.
        auto walk = [&](bool back) {
            std::vector<int> ids;
            for (auto &i : list)
                if (!i.disabled && i.kind != Item::Preset)
                    ids.push_back(i.id);
            if (ids.empty())
                return;
            int n = int(ids.size()), at = int(std::find(ids.begin(), ids.end(), focusItem) - ids.begin());
            if (at == n)
                at = rows ? (back ? 0 : -1) : int(std::find(ids.begin(), ids.end(), int(iField)) - ids.begin());
            focusItem = ids[size_t((at + (back ? n - 1 : 1) + n) % n)];
            invalidateAll();
        };
        if (k == VK_ESCAPE)
            return dialogOpen() ? backToBrowser() : closeOverlay();
        if (k == VK_TAB)
            return walk(shift);
        bool pressed = k == VK_RETURN || (k == VK_SPACE && focusItem > iField);
        if (pressed && focused != list.end() && focused->kind != Item::Field) {
            eatChar = k == VK_SPACE;
            return act(*focused);
        }
        if (rows) {
            if (k == VK_DOWN || k == VK_UP)
                walk(k == VK_UP);
            if (k == VK_HOME || k == VK_END) {
                focusItem = -1;
                walk(k == VK_END);
            }
            return;
        }
        if (overlay == Overlay::Delete) // Return alone never deletes
            return;
        if (overlay == Overlay::Name) {
            if (k == VK_RETURN)
                return finishName();
            ctrl && k == 'V' ? paste(field) : field.key(k);
            return invalidateAll();
        }
        if (overlay == Overlay::Input || overlay == Overlay::Output) {
            if (k == VK_RETURN)
                return commitDraft();
            if (k == VK_UP || k == VK_DOWN) {
                int n, d, step = k == VK_UP ? 1 : -1;
                draft(n, d);
                return setDraft(shift ? n : clamp(n + step, 1, 32), shift ? clamp(d + step, 1, 32) : d);
            }
            if (ctrl && k == 'V')
                paste(field);
            else if (k == VK_BACK)
                field.key(k);
            else
                return;
            draftInvalid = false, focusItem = -1;
            return invalidateAll();
        }
        // Browser
        if (k == VK_RETURN)
            return closeOverlay();
        int count = int(visible.size());
        int at = int(std::find(visible.begin(), visible.end(), selected) - visible.begin()), to = -1;
        if (k == VK_UP || k == VK_LEFT || k == VK_DOWN || k == VK_RIGHT) {
            int step = k == VK_LEFT || k == VK_RIGHT ? perColumn() : 1;
            to = at >= count ? 0 : at + (k == VK_DOWN || k == VK_RIGHT ? step : -step);
        } else if (k == VK_PRIOR || k == VK_NEXT)
            to = at >= count ? 0 : at + (k == VK_NEXT ? rowsVisible : -rowsVisible);
        else if (k == VK_HOME || k == VK_END)
            to = k == VK_HOME ? 0 : count - 1;
        else {
            if (ctrl && k == 'V')
                paste(search);
            else if (k == VK_BACK)
                search.key(k);
            else
                return;
            scroll = 0, focusItem = -1;
            filter();
            return invalidateAll();
        }
        if (!count)
            return;
        to = clamp(to, 0, count - 1), focusItem = -1;
        reveal(to);
        load(visible[size_t(to)], false); // audition without closing
    }
    void key(WPARAM k, bool shift, bool ctrl) {
        if (!std::exchange(keyboard, true))
            invalidateAll();
        if (overlay == Overlay::Entry) {
            if (k == VK_RETURN)
                finishEntry(true);
            else if (k == VK_ESCAPE)
                finishEntry(false);
            else if (ctrl && k == 'V')
                paste(field);
            else
                field.key(k);
            invalidateAll();
            return;
        }
        if (menuOpen())
            return overlayKey(k, shift, ctrl);
        if (k == VK_TAB)
            return moveFocus(shift);
        int id = focusParam();
        if (id >= 0) {
            double step = shift ? .001 : .01;
            switch (k) {
            case VK_UP:
            case VK_RIGHT: return keyStep(id, step);
            case VK_DOWN:
            case VK_LEFT: return keyStep(id, -step);
            case VK_PRIOR: return keyStep(id, .1);
            case VK_NEXT: return keyStep(id, -.1);
            case VK_HOME:
            case VK_DELETE:
            case VK_BACK: return edit(id, defaults()[id]);
            case VK_RETURN: return startEntry(id);
            }
        }
        if (k == VK_SPACE || k == VK_RETURN) {
            if (focus <= -2)
                barAction(-2 - focus);
            else if (focus >= 0)
                activate(focus, shift);
        }
        if (focus == -2 - 2 && (k == VK_LEFT || k == VK_RIGHT)) // preset window: arrows step presets
            barAction(k == VK_LEFT ? 0 : 1);
    }
    // The only clock in the editor. Time-dependent state moves here, never while painting, and a frame is requested
    // only when something it shows has changed.
    void tick() {
        auto now = GetTickCount64();
        bool dirty = false;
        if (wheel >= 0 && now >= wheelUntil) {
            int id = wheel;
            wheel = -1;
            proc.endEdit(ParamID(id)); // one gesture per wheel burst
            dirty = true;
        }
        if (flashUntil && now >= flashUntil)
            flashUntil = 0, dirty = true;
        if (messageUntil && now >= messageUntil)
            messageUntil = 0, dirty = true;
        if (hover >= tKnob0 && now - hoverSince >= 400 && !hoverShown)
            hoverShown = dirty = true;
        if (menuOpen() && blink != bool(now / 500 % 2))
            blink = !blink, dirty = true;
        auto v = values();
        if (v != shown || revision() != shownRevision)
            shown = v, shownRevision = revision(), dirty = true;
        Live l = lastLive;
        if (proc.live.read(l) && std::memcmp(&l, &lastLive, sizeof l) != 0)
            dirty = true;
        // Peak meters over the newest 64 points, falling 15 % per tick.
        unsigned head = proc.cursor.load(std::memory_order_acquire);
        bool advanced = head != shownCursor;
        shownCursor = head;
        for (int j = 0; j < 2; ++j) {
            float peak = 0;
            for (unsigned i = 1; i <= 64 && advanced; ++i) {
                auto &q = proc.scope[(head - i) % Plugin::kScope];
                float s = std::abs((j ? q.out : q.in).load(std::memory_order_relaxed));
                peak = std::max(peak, std::isfinite(s) ? std::min(s, 1.f) : 0.f);
            }
            float next = std::max(meters[j] * .85f, peak);
            next = next < 1e-3f ? 0 : next;
            dirty |= next != meters[j];
            meters[j] = next;
        }
        if (dirty || advanced)
            invalidateAll();
    }

  public:
    Editor(Plugin &p) : CPluginView(&faceRect), proc(p) {
        proc.addRef();
        lib = Library::get();
        shown = values();
        wchar_t *docs = nullptr, *app = nullptr;
        if (SHGetKnownFolderPath(FOLDERID_Documents, 0, nullptr, &docs) == S_OK)
            folder = wstring(docs) + L"\\4 Audio\\Ringo\\Presets";
        if (SHGetKnownFolderPath(FOLDERID_RoamingAppData, 0, nullptr, &app) == S_OK)
            settingsDir = wstring(app) + L"\\4 Audio\\Ringo";
        CoTaskMemFree(docs);
        CoTaskMemFree(app);
        if (settingsDir.size())
            SHCreateDirectoryExW(nullptr, settingsDir.c_str(), nullptr);
        Box s = browserBox();
        rowsVisible = (s.h - int(menu::kLayoutHeaderHeight + menu::kLayoutFooterHeight + menu::kLayoutSectionHeadHeight)) /
                      int(menu::kLayoutRowHeight);
    }
    ~Editor() override {
        if (hwnd)
            removed();
        lib.reset();
        proc.release();
    }
    // Interfaces beyond IPlugView
    tresult PLUGIN_API queryInterface(const TUID iid, void **obj) override {
        QUERY_INTERFACE(iid, obj, IPlugViewContentScaleSupport::iid, IPlugViewContentScaleSupport)
        QUERY_INTERFACE(iid, obj, IParameterFinder::iid, IParameterFinder)
        return CPluginView::queryInterface(iid, obj);
    }
    uint32 PLUGIN_API addRef() override { return CPluginView::addRef(); }
    uint32 PLUGIN_API release() override { return CPluginView::release(); }
    tresult PLUGIN_API setContentScaleFactor(ScaleFactor f) override {
        if (!(f >= .5f && f <= 4.f))
            return kInvalidArgument;
        if (std::abs(f - scale) < 1e-4)
            return kResultTrue;
        endGestures();
        scale = f, cw = ch = 0;
        ViewRect r{0, 0, int32(std::lround(kWidth * scale)), int32(std::lround(kHeight * scale))};
        setRect(r);
        if (plugFrame)
            plugFrame->resizeView(this, &r);
        if (hwnd) {
            SetWindowPos(hwnd, nullptr, 0, 0, r.right, r.bottom, SWP_NOZORDER | SWP_NOMOVE | SWP_NOACTIVATE);
            invalidateAll();
        }
        return kResultTrue;
    }
    tresult PLUGIN_API findParameter(int32 xPos, int32 yPos, ParamID &result) override {
        int id = paramAt(int(xPos / scale), int(yPos / scale));
        if (id < 0)
            return kResultFalse;
        result = ParamID(id);
        return kResultTrue;
    }
    tresult PLUGIN_API isPlatformTypeSupported(FIDString t) override {
        return t && !strcmp(t, kPlatformTypeHWND) ? kResultTrue : kResultFalse;
    }
    tresult PLUGIN_API onSize(ViewRect *r) override {
        if (hwnd && r && (r->getWidth() != cw || r->getHeight() != ch))
            SetWindowPos(hwnd, nullptr, 0, 0, r->getWidth(), r->getHeight(), SWP_NOZORDER | SWP_NOMOVE | SWP_NOACTIVATE);
        return CPluginView::onSize(r);
    }
    tresult PLUGIN_API canResize() override { return kResultFalse; }
    tresult PLUGIN_API attached(void *parent, FIDString t) override {
        if (!lib || !lib->ok) {
            // Explain a refusal on stderr (no console in a real host, harmless there).
            if (lib) {
                fprintf(stderr, "Ringo editor: resources incomplete: mark %d narrow %d mono %d expanded %d", !!lib->mark,
                        !!lib->narrow, !!lib->mono, !!lib->expanded);
                for (int sc = 0; sc < 2; ++sc) {
                    for (int k = 0; k < 3; ++k)
                        fprintf(stderr, " face%d.%d %d", sc, k, lib->face[sc][k] ? lib->face[sc][k]->w : -1);
                    for (int k = 0; k < 4; ++k)
                        fprintf(stderr, " dial%d.%d %d", sc, k, lib->dial[sc][k] ? lib->dial[sc][k]->w : -1);
                }
                fprintf(stderr, "\n");
            }
            return kResultFalse;
        }
        if (!parent || hwnd || isPlatformTypeSupported(t) != kResultTrue)
            return kResultFalse;
        if (!lib->ensure(scale > 1.01) && !lib->ensure(0))
            return kResultFalse;
        WNDCLASSW wc{};
        wc.style = CS_DBLCLKS;
        wc.hInstance = ghInst;
        wc.lpfnWndProc = wnd;
        wc.lpszClassName = L"FourAudioRingo4";
        wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
        RegisterClassW(&wc);
        hwnd = CreateWindowW(wc.lpszClassName, L"Ringo", WS_CHILD | WS_VISIBLE | WS_TABSTOP, 0, 0,
                             int(std::lround(kWidth * scale)), int(std::lround(kHeight * scale)), (HWND)parent, nullptr,
                             ghInst, nullptr);
        if (!hwnd)
            return kResultFalse;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)this);
        SetTimer(hwnd, 1, 33, nullptr);
        return CPluginView::attached(parent, t);
    }
    tresult PLUGIN_API removed() override {
        endGestures();
        if (overlay == Overlay::Entry)
            finishEntry(false);
        closeOverlay();
        if (hwnd) {
            KillTimer(hwnd, 1);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
            DestroyWindow(hwnd);
            hwnd = nullptr;
        }
        frame.release();
        cw = ch = 0, faceReady = barReady = false, stale = true;
        UnregisterClassW(L"FourAudioRingo4", ghInst);
        return CPluginView::removed();
    }
};
IPlugView *Plugin::createView(FIDString t) {
    return t && !strcmp(t, ViewType::kEditor) ? new Editor(*this) : nullptr;
}
} // namespace ringo
