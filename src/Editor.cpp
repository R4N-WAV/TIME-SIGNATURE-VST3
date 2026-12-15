// Ringo 1.0.0-beta.3 Win32 editor: rendered face (Cycles, rig L1), live 4 UI KIT top bar and
// Browser sheet, in-plugin meter picker and the kit control contract. Geometry: src/Layout.h,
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
#include <windows.h>
#include <windowsx.h>
#include <gdiplus.h>
#include <shlwapi.h>
#include <shlobj.h>
#include <shellapi.h>
#include <commdlg.h>
#include <algorithm>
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
static RectF rf(Box b) { return RectF(float(b.x), float(b.y), float(b.w), float(b.h)); }
static bool intersects(Box a, Box b) {
    return a.x < b.x + b.w && b.x < a.x + a.w && a.y < b.y + b.h && b.y < a.y + a.h;
}
static Box unite(Box a, Box b) {
    if (a.w <= 0)
        return b;
    int x = std::min(a.x, b.x), y = std::min(a.y, b.y);
    return {x, y, std::max(a.x + a.w, b.x + b.w) - x, std::max(a.y + a.h, b.y + b.h) - y};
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
// 75° parallelogram used by every bar key and sheet item (top edge shifted left).
static void cutPath(Gdiplus::GraphicsPath &p, RectF r, float inset = .5f) {
    float c = bar::kCutOffset * r.Height / bar::kControlHeight;
    PointF pts[] = {{r.X + inset, r.Y + inset}, {r.X + r.Width - c - inset, r.Y + inset},
                    {r.X + r.Width - inset, r.Y + r.Height - inset}, {r.X + c + inset, r.Y + r.Height - inset}};
    p.AddPolygon(pts, 4);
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
    int R = 1; // render scale of the back buffer: 1 or 2
    std::vector<uint32_t> buffer, barGlass[2];
    Box dirty{};
    Values shown{};
    unsigned shownCursor = 0;
    uint32_t shownLive = 0;
    // interaction state
    int drag = -1, dragTarget = -1, wheel = -1, hover = -1, hoverBar = -1, pressBar = -1, focus = -1;
    double lastX = 0, lastY = 0, held = 0, travel = 0;
    bool moved = false;
    ULONGLONG wheelUntil = 0, hoverSince = 0, flashUntil = 0, messageUntil = 0;
    double wheelAccum = 0;
    wstring message;
    // entry fields and overlays
    enum class Overlay { None, Browser, Input, Output, Entry, Name } overlay = Overlay::None;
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
    Values openedWith{};
    wstring folder, settingsDir;
    float meters[2]{};

    // ------------------------------------------------------------ parameters
    Values values() const { return proc.snapshot(); }
    Session &session() { return proc.session; }
    Slot &slot() { return proc.session.slot[proc.session.active]; }
    const Slot &slot() const { return proc.session.slot[proc.session.active]; }
    int bank() const { return proc.session.bank; }
    int knobParam(int i) const { return (bank() ? Colour : Swing) + i; }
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
        invalidate(kGlass);
    }

    // ------------------------------------------------------------ painting
    void invalidate(Box b) {
        dirty = unite(dirty, b);
        if (hwnd) {
            RECT r{LONG(std::floor(b.x * scale)) - 1, LONG(std::floor(b.y * scale)) - 1,
                   LONG(std::ceil((b.x + b.w) * scale)) + 1, LONG(std::ceil((b.y + b.h) * scale)) + 1};
            InvalidateRect(hwnd, &r, FALSE);
        }
    }
    void invalidateAll() { invalidate({0, 0, kWidth, kHeight}); }
    void copyFrom(const Image &img, Box b) {
        int W = kWidth * R;
        for (int y = b.y * R; y < (b.y + b.h) * R; ++y)
            if (y >= 0 && y < kHeight * R)
                memcpy(&buffer[size_t(y) * W + size_t(std::max(0, b.x * R))],
                       &img.px[size_t(y) * img.w + size_t(std::max(0, b.x * R))],
                       size_t(std::min(b.w * R, W - b.x * R)) * 4);
    }
    Box clipBox(Box a, Box b) {
        int x0 = std::max(a.x, b.x), y0 = std::max(a.y, b.y);
        int x1 = std::min(a.x + a.w, b.x + b.w), y1 = std::min(a.y + a.h, b.y + b.h);
        return {x0, y0, std::max(0, x1 - x0), std::max(0, y1 - y0)};
    }
    void backing(const Values &v, Box clip) {
        int s = R - 1;
        copyFrom(*lib->face[s][0], clip);
        struct S {
            Box box;
            bool on;
            int source;
        } states[] = {
            {kStateClickIn, v[ClickIn] >= .5, 1}, {kStateClickOut, v[ClickOut] >= .5, 1},
            {kStateRegenerate, GetTickCount64() < flashUntil, 1}, {kStateLock, v[Lock] >= .5, 1},
            {kStateEvolve, v[Evolve] >= .5, 1}, {kStateSync, v[Sync] >= .5, 1}, {kStateFit, v[Fit] >= .5, 1},
            {kStateBankRhythm, bank() == 0, 1}, {kStateBankCharacter, bank() == 1, 1},
            {kStateCharacter, v[Character] >= .5, 1}, {kStateLegends, bank() == 1, 2}};
        for (auto &st : states)
            if (st.on) {
                Box b = clipBox(st.box, clip);
                if (b.w && b.h)
                    copyFrom(*lib->face[s][st.source], b);
            }
    }
    int frameOf(int i, const Values &v) const {
        int id = knobParam(i);
        if (id == Chop)
            return 40 * chopIndex(float(v[Chop]));
        return clamp(int(std::lround(v[id] * 120)), 0, 120);
    }
    // In-context dial frame over the backing, feathered only across stationary plate pixels.
    void dial(int i, const Values &v, Box clip) {
        const Image &atlas = *lib->dial[R - 1][i];
        int T = kDialTile * R, f = frameOf(i, v);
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
    struct TFont {
        Gdiplus::Font f;
        float ascent; // cell ascent as a fraction of the em
    };
    TFont font(Gdiplus::FontFamily *f, float px, int style = Gdiplus::FontStyleRegular) {
        float em = float(f->GetEmHeight(style));
        return TFont{Gdiplus::Font(f, px, style, Gdiplus::UnitPixel), em > 0 ? f->GetCellAscent(style) / em : .9f};
    }
    // Letter-spaced text (GDI+ has no tracking). align: 0 left, 1 centre, 2 right.
    float textWidth(Gdiplus::Graphics &g, const wstring &s, TFont &tf, float track) {
        Gdiplus::Font &f = tf.f;
        Gdiplus::StringFormat sf(Gdiplus::StringFormat::GenericTypographic());
        sf.SetFormatFlags(sf.GetFormatFlags() | Gdiplus::StringFormatFlagsMeasureTrailingSpaces);
        float w = 0;
        for (size_t i = 0; i < s.size(); ++i) {
            RectF box;
            g.MeasureString(&s[i], 1, &f, PointF(0, 0), &sf, &box);
            w += box.Width + (i + 1 < s.size() ? track * f.GetSize() : 0);
        }
        return w;
    }
    void text(Gdiplus::Graphics &g, const wstring &s, TFont &tf, float x, float y, float h, Color c,
              float track = 0, int align = 0, float maxw = 1e9f) {
        Gdiplus::Font &f = tf.f;
        Gdiplus::StringFormat sf(Gdiplus::StringFormat::GenericTypographic());
        sf.SetFormatFlags(sf.GetFormatFlags() | Gdiplus::StringFormatFlagsMeasureTrailingSpaces);
        wstring t = s;
        float w = textWidth(g, t, tf, track);
        while (w > maxw && t.size() > 1) {
            t.pop_back();
            w = textWidth(g, t + L"…", tf, track);
            if (w <= maxw)
                t += L"…";
        }
        float px = align == 1 ? x - w / 2 : align == 2 ? x - w : x;
        float asc = f.GetSize() * tf.ascent;
        float cap = f.GetSize() * .70f;
        float py = y + (h - cap) / 2 - (asc - cap);
        Gdiplus::SolidBrush b(c);
        for (size_t i = 0; i < t.size(); ++i) {
            RectF box;
            g.MeasureString(&t[i], 1, &f, PointF(0, 0), &sf, &box);
            g.DrawString(&t[i], 1, &f, PointF(px, py), &sf, &b);
            px += box.Width + track * f.GetSize();
        }
    }
    void fill(Gdiplus::Graphics &g, Box b, Color c) {
        Gdiplus::SolidBrush br(c);
        g.FillRectangle(&br, rf(b));
    }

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
        if (sync) {
            auto f = font(lib->narrow, 9.5f);
            text(g, fallback ? L"NO HOST" : L"SYNC", f, float(x + 140), 346, 10, Color(200, 37, 34, 27), .08f, 2);
        }
    }
    void displayArea(Gdiplus::Graphics &g, const Values &v) {
        Live &live = proc.live;
        auto mono = font(lib->mono, 12.f), small = font(lib->mono, 10.5f), tiny = font(lib->narrow, 10.f);
        Color hot = argb(kScreen), dim = argb(kScreen, .38f), faint = argb(kScreen, .18f);
        // View selector
        const wchar_t *views[] = {L"SLICE", L"SCOPE", L"COMPARE"};
        text(g, L"VIEW", tiny, 146, 110, 14, dim, .1f);
        float x = 180;
        int view = session().view;
        for (int i = 0; i < 3; ++i) {
            float w = textWidth(g, views[i], mono, .05f);
            if (i == view)
                fill(g, {int(x) - 4, 109, int(w) + 8, 17}, argb(kScreen, .16f));
            text(g, views[i], mono, x, 110, 15, i == view ? hot : dim, .05f);
            x += w + 18;
        }
        if (focus == tView)
            focusRing(g, targetBox(tView), argb(kScreen, .7f));
        // Mix
        text(g, L"MIX " + std::to_wstring(int(std::lround(v[Mix] * 100))) + L"%", mono, 650, 110, 15, hot, .05f);
        for (int i = 0; i < 32; i++)
            fill(g, {716 + i * 3, 113, 2, 9}, i < v[Mix] * 32 ? hot : faint);
        if (focus == tMix)
            focusRing(g, targetBox(tMix), argb(kScreen, .7f));
        // Trace: aligned input (Compare), output, real joins (Slice).
        unsigned head = proc.cursor.load();
        int stride = view == 1 ? 1 : 3;
        float peak[2] = {};
        Gdiplus::SolidBrush outB(hot), outB2(Color(255, 198, 119, 41)), inB(Color(150, 214, 203, 170)),
            markB(Color(255, 181, 116, 48));
        for (int i = 0; i < 664; i++) {
            float lo[2] = {}, hi[2] = {};
            bool cut = false;
            for (int n = 0; n < stride; n++) {
                auto &pt = proc.scope[(head + (i - 664) * stride + n) & 2047];
                float s[] = {pt.in.load(), pt.out.load()};
                cut |= pt.cut.load();
                for (int j = 0; j < 2; j++) {
                    float c = clamp(s[j], -1.f, 1.f);
                    if (i >= 664 - 64 / stride)
                        peak[j] = std::max(peak[j], std::abs(c));
                    lo[j] = std::min(lo[j], c), hi[j] = std::max(hi[j], c);
                }
            }
            float px = 148.f + i;
            if (view == 0 && cut)
                for (int y = 134; y < 200; y += 6)
                    g.FillRectangle(&markB, px, float(y), 1.f, 3.f);
            if (view == 2) {
                // input as a hollow envelope (top and bottom points), output solid
                g.FillRectangle(&inB, px, 166 - hi[0] * 31, 1.f, 1.2f);
                g.FillRectangle(&inB, px, 166 - lo[0] * 31, 1.f, 1.2f);
            }
            float top = 166 - hi[1] * 31, bottom = 166 - lo[1] * 31;
            g.FillRectangle(i % 4 == 0 ? &outB2 : &outB, px, top, 1.f, std::max(1.f, bottom - top + 1));
        }
        // Cycle ruler: output pulses, group starts and live progress.
        int n = live.outN, cells = std::max(1, live.cells.load());
        uint32_t groups = live.groups;
        float x0 = 148, x1 = 812;
        fill(g, {148, 205, 664, 1}, faint);
        for (int p = 0; p < n; ++p) {
            float px = x0 + (x1 - x0) * p / n;
            bool head2 = groups >> p & 1;
            fill(g, {int(px), head2 ? 200 : 203, head2 ? 2 : 1, head2 ? 7 : 4}, p == live.pulse ? hot : dim);
        }
        float pr = x0 + (x1 - x0) * live.progress;
        fill(g, {int(pr), 199, 2, 9}, Color(255, 255, 214, 150));
        (void)cells;
        // Status row: effective clock, grouping, duration; flags on the right.
        Meter in{live.inN, live.inD}, out{live.outN, live.outD};
        double Ib = in.beats(), Ob = out.beats();
        bool fit = v[Fit] >= .5;
        double bpm = live.bpm, seconds = (fit ? Ib : Ob) * 60 / bpm;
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
        if (show < 0 && hover >= tKnob0 && GetTickCount64() - hoverSince >= 400)
            show = knobParam(hover - tKnob0);
        if (show < 0 && focus >= tKnob0 && focus <= tKnob3)
            show = knobParam(focus - tKnob0);
        if (overlay == Overlay::Entry) {
            line = name(entryParam) + L"  [" + field.text + L"_]   RETURN ACCEPTS · ESC CANCELS";
            right.clear();
        } else if (GetTickCount64() < messageUntil)
            line = message;
        else if (show >= 0)
            line = name(show) + L"  " + valueText(show, v[show]) + L"   · DOUBLE-CLICK HERE TO TYPE";
        text(g, line, small, 146, 212, 16, hot, .02f, 0, 420);
        text(g, right, small, 814, 212, 16, dim, .02f, 2, 250);
        // Meters
        for (int j = 0; j < 2; j++) {
            int mx = j ? 876 : 84;
            meters[j] = std::max(meters[j] * .85f, peak[j]);
            for (int k = 0; k < 15; k++) {
                bool on = meters[j] > std::pow(10.f, (k - 14) * .15f);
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
        Gdiplus::Pen pen(c, 1.f);
        g.DrawRectangle(&pen, RectF(b.x - 2.5f, b.y - 2.5f, b.w + 4.f, b.h + 4.f));
    }
    // ------------------------------------------------------------ top bar (live, kit v1.4.0)
    void buildGlass(int s) {
        {
            auto &img = *lib->face[s][0];
            int W = img.w, H = kBarH * (s + 1);
            std::vector<float> c[3];
            for (int k = 0; k < 3; ++k) {
                c[k].resize(size_t(W) * H);
                for (int i = 0; i < W * H; ++i) {
                    float v = float((img.px[size_t(i)] >> (16 - 8 * k)) & 255) / 255.f;
                    c[k][size_t(i)] = v <= .04045f ? v / 12.92f : std::pow((v + .055f) / 1.055f, 2.4f);
                }
            }
            // Gaussian blur of the face behind (σ = 8 logical px) by three box passes per axis.
            int radius = int(std::lround(8 * (s + 1) * .87));
            for (int k = 0; k < 3; ++k)
                for (int pass = 0; pass < 3; ++pass) {
                    for (int axis = 0; axis < 2; ++axis) {
                        std::vector<float> t(c[k]);
                        int len = axis ? H : W, lines = axis ? W : H;
                        for (int l = 0; l < lines; ++l) {
                            auto at = [&](int i) -> float & {
                                i = clamp(i, 0, len - 1);
                                return axis ? t[size_t(i) * W + l] : t[size_t(l) * W + i];
                            };
                            double sum = 0;
                            for (int i = -radius; i <= radius; ++i)
                                sum += at(i);
                            for (int i = 0; i < len; ++i) {
                                (axis ? c[k][size_t(i) * W + l] : c[k][size_t(l) * W + i]) = float(sum / (2 * radius + 1));
                                sum += at(i + radius + 1) - at(i - radius);
                            }
                        }
                    }
                }
            auto &out = barGlass[s];
            out.resize(size_t(W) * H);
            auto over = [](float base, float colour, float a) { return base + (colour - base) * a; };
            auto lin = [](float v) { return v <= .04045f ? v / 12.92f : std::pow((v + .055f) / 1.055f, 2.4f); };
            float tint[3] = {lin(238 / 255.f), lin(236 / 255.f), lin(232 / 255.f)};
            for (int y = 0; y < H; ++y)
                for (int x = 0; x < W; ++x) {
                    // 160° sheen from the upper left, fading out at 40 % of its length.
                    float u = float(x) / W, w = float(y) / H;
                    float along = (u * W * .342f + w * H * .94f) / (W * .342f + H * .94f);
                    float sheen = .35f * std::max(0.f, 1 - along / .4f);
                    float shade = .10f * (1 - w);
                    uint32_t p = 0xFF000000u;
                    for (int k = 0; k < 3; ++k) {
                        float v = c[k][size_t(y) * W + x];
                        v = over(v, tint[k], .40f);
                        v = over(v, 1.f, sheen);
                        v = over(v, 1.f, shade);
                        float sr = v <= .0031308f ? v * 12.92f : 1.055f * std::pow(v, 1 / 2.4f) - .055f;
                        p |= uint32_t(clamp(int(sr * 255 + .5f), 0, 255)) << (16 - 8 * k);
                    }
                    out[size_t(y) * W + x] = p;
                }
        }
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
            PointF a[] = {{2, 2}, {10, 2}, {12, 4}, {12, 12}, {2, 12}, {2, 2}};
            g.DrawLines(&pen, a, 6);
            PointF b[] = {{4.5f, 2}, {4.5f, 5.5f}, {9.5f, 5.5f}, {9.5f, 2}};
            g.DrawLines(&pen, b, 4);
            PointF c[] = {{4, 12}, {4, 8.5f}, {10, 8.5f}, {10, 12}};
            g.DrawLines(&pen, c, 4);
        } else if (!strcmp(id, "revert")) {
            // arc from (3.5,4.5) around centre (7,7.4) r 4.5, then the hook
            g.DrawArc(&pen, 2.5f, 2.9f, 9.f, 9.f, 215.f, 290.f);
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
    bool barOn(const char *id, const Values &v) {
        if (!strcmp(id, "a"))
            return session().active == 0;
        if (!strcmp(id, "b"))
            return session().active == 1;
        if (!strcmp(id, "bypass"))
            return v[Bypass] >= .5;
        return false;
    }
    bool barDisabled(const char *id) { return !strcmp(id, "paste") && !session().hasCopy; }
    wstring presetName(const Values &v) { return wstring(slot().name) + (v != slot().saved ? L" *" : L""); }
    void drawBar(Gdiplus::Graphics &g, const Values &v) {
        // glass background (already blurred, tinted and sheened), straight into the buffer
        auto &glassPx = barGlass[R - 1];
        int W = kWidth * R;
        for (int y = 0; y < kBarH * R; ++y)
            memcpy(&buffer[size_t(y) * W], &glassPx[size_t(y) * W], size_t(W) * 4);
        Color ink = argb(kInk), plate = argb(kPlateBase);
        Gdiplus::SolidBrush rule(argb(kInk, bar::kRuleOpacity));
        g.FillRectangle(&rule, RectF(bar::kRuleInsetX, kBarH - 1.f, kWidth - 2 * bar::kRuleInsetX, 1.f));
        auto ui = font(lib->narrow, bar::kFontUiSize), nameF = font(lib->narrow, bar::kFontNameSize),
             presetF = font(lib->mono, bar::kFontPresetSize), arrowF = font(lib->mono, bar::kFontPresetArrowSize);
        Color shadow = Color(89, 255, 255, 255);
        for (auto &it : barItems) {
            RectF r(float(it.x), float(it.y), float(it.w), float(it.h));
            if (!strcmp(it.id, "mark")) {
                auto &m = *lib->mark;
                Gdiplus::Bitmap bm(m.w, m.h, m.w * 4, PixelFormat32bppARGB, (BYTE *)m.px.data());
                g.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
                float h = bar::kMarkHeight, w = h * m.w / m.h;
                g.DrawImage(&bm, RectF(r.X, r.Y, w, h));
                continue;
            }
            if (!strcmp(it.id, "name")) {
                text(g, L"RINGO", nameF, r.X, r.Y + 1, 14, shadow, bar::kFontNameTrackingEm);
                text(g, L"RINGO", nameF, r.X, r.Y, 14, ink, bar::kFontNameTrackingEm);
                continue;
            }
            if (!strcmp(it.id, "separator")) {
                Gdiplus::SolidBrush b(argb(kInk, bar::kSeparatorOpacity));
                PointF p[] = {{r.X, r.Y}, {r.X + bar::kSeparatorStroke, r.Y},
                              {r.X + bar::kCutOffset + bar::kSeparatorStroke, r.Y + r.Height}, {r.X + bar::kCutOffset, r.Y + r.Height}};
                g.FillPolygon(&b, p, 4);
                continue;
            }
            if (!strcmp(it.id, "spacer"))
                continue;
            int index = int(std::find_if(std::begin(barKeys), std::end(barKeys), [&](const char *k) { return !strcmp(k, it.id); }) - std::begin(barKeys));
            bool on = barOn(it.id, v), disabled = barDisabled(it.id);
            float alpha = disabled ? bar::kDisabledOpacity : 1.f;
            Gdiplus::GraphicsPath path;
            cutPath(path, r);
            if (!strcmp(it.id, "preset")) {
                Gdiplus::SolidBrush f(Color(115, 255, 255, 255));
                g.FillPath(&f, &path);
            }
            if (on) {
                Gdiplus::SolidBrush f(ink);
                g.FillPath(&f, &path);
            } else if (!disabled && (pressBar == index || hoverBar == index)) {
                Gdiplus::SolidBrush f(argb(kInk, pressBar == index ? bar::kPressedFillOpacity : bar::kHoverFillOpacity));
                g.FillPath(&f, &path);
            }
            Gdiplus::Pen pen(argb(kInk, alpha), bar::kStroke);
            g.DrawPath(&pen, &path);
            if (focus == -2 - index) {
                Gdiplus::GraphicsPath f;
                float o = bar::kFocusOffset;
                cutPath(f, RectF(r.X - o, r.Y - o, r.Width + 2 * o, r.Height + 2 * o));
                Gdiplus::Pen fp(argb(kInk, bar::kFocusOpacity), bar::kStroke);
                g.DrawPath(&fp, &f);
            }
            Color label = on ? plate : argb(kInk, alpha);
            float cx = r.X + r.Width / 2, cy = r.Y + r.Height / 2;
            if (!strcmp(it.id, "preset")) {
                wstring n = slot().name;
                bool edited = v != slot().saved;
                float room = r.Width - 2 * bar::kPresetPadX - 18 - (edited ? 16 : 0);
                text(g, n, presetF, r.X + bar::kPresetPadX, r.Y, r.Height, label, 0, 0, room);
                if (edited) {
                    float w = std::min(room, textWidth(g, n, presetF, 0));
                    text(g, L" *", presetF, r.X + bar::kPresetPadX + w, r.Y, r.Height, label);
                }
                text(g, L"▼", arrowF, r.X + r.Width - 9 - 6, r.Y, r.Height, argb(kInk, bar::kFontPresetArrowOpacity));
            } else if (!strcmp(it.id, "bypass")) {
                float lw = bar::kLedWidth, lh = bar::kLedHeight, c = lh * bar::kCutOffset / bar::kControlHeight;
                float tw = textWidth(g, L"BYPASS", ui, bar::kFontUiTrackingEm);
                float x0 = cx - (lw + 6 + tw) / 2;
                PointF led[] = {{x0, cy - lh / 2}, {x0 + lw - c, cy - lh / 2}, {x0 + lw, cy + lh / 2}, {x0 + c, cy + lh / 2}};
                if (on) {
                    for (int k = 3; k >= 1; --k) {
                        Gdiplus::SolidBrush glow(argb(kAmber, .12f));
                        PointF gl[4];
                        for (int q = 0; q < 4; ++q)
                            gl[q] = PointF(led[q].X + (q == 0 || q == 3 ? -k : k), led[q].Y + (q < 2 ? -k : k));
                        g.FillPolygon(&glow, gl, 4);
                    }
                }
                Gdiplus::SolidBrush lb(on ? argb(kAmber) : Color(64, 0, 0, 0));
                g.FillPolygon(&lb, led, 4);
                text(g, L"BYPASS", ui, x0 + lw + 6, r.Y, r.Height, label, bar::kFontUiTrackingEm);
            } else if (!strcmp(it.id, "a") || !strcmp(it.id, "b") || !strcmp(it.id, "copy") || !strcmp(it.id, "paste")) {
                wstring s = upper(wstring(it.id, it.id + strlen(it.id)));
                if (!on && !disabled)
                    text(g, s, ui, cx, r.Y + 1, r.Height, shadow, bar::kFontUiTrackingEm, 1);
                text(g, s, ui, cx, r.Y, r.Height, label, bar::kFontUiTrackingEm, 1);
            } else
                icon(g, it.id, cx, cy, label);
        }
    }
    // ------------------------------------------------------------ meter picker
    Box pickerBox() const {
        Box src = overlay == Overlay::Input ? kInput : kOutput;
        int w = 470, h = 284;
        int x = clamp(src.x + src.w / 2 - w / 2, 10, kWidth - 10 - w);
        return {x, 50, w, h};
    }
    static constexpr const wchar_t *commons[] = {L"2/4", L"3/4", L"4/4", L"5/4", L"6/8", L"7/8", L"9/8", L"12/8", L"8/12", L"11/8"};
    Box chipBox(int i) const {
        Box p = pickerBox();
        return {p.x + 16 + (i % 5) * 88, p.y + 36 + (i / 5) * 30, 82, 24};
    }
    Box pickerPart(int which) const { // 0 field, 1 N−, 2 N+, 3 D−, 4 D+, 5 apply, 6 cancel, 7 close, 8 sync
        Box p = pickerBox();
        int y = p.y + 106;
        switch (which) {
        case 0: return {p.x + 16, y, 84, 26};
        case 1: return {p.x + 108, y, 26, 26};
        case 2: return {p.x + 138, y, 26, 26};
        case 3: return {p.x + 172, y, 26, 26};
        case 4: return {p.x + 202, y, 26, 26};
        case 5: return {p.x + p.w - 168, p.y + p.h - 38, 74, 26};
        case 6: return {p.x + p.w - 88, p.y + p.h - 38, 74, 26};
        case 7: return {p.x + p.w - 34, p.y + 8, 22, 22};
        case 8: return {p.x + 16, p.y + 146, 120, 26};
        }
        return {};
    }
    Box cellBox(int i, int n) const {
        Box p = pickerBox();
        int perRow = n > 16 ? 16 : n, w = std::min(26, (p.w - 32) / perRow);
        return {p.x + 16 + (i % 16) * w, p.y + 170 + (i / 16) * 30, w - 2, 24};
    }
    Box partBox(int i) const {
        Box p = pickerBox();
        return {p.x + 16 + i * 74, p.y + 232, 70, 22};
    }
    Meter effective(bool output) const {
        auto v = proc.snapshot();
        if (output)
            return {plain(v, OutN), plain(v, OutD)};
        int h = proc.hostMeter.load();
        if (h && v[Sync] >= .5)
            return {h >> 8, h & 255};
        return {plain(v, InN), plain(v, InD)};
    }
    void openPicker(bool output) {
        endGestures();
        overlay = output ? Overlay::Output : Overlay::Input;
        Meter m = effective(output);
        draftN = m.n, draftD = m.d;
        draftMask = groupMask(values());
        draftCustom = draftInvalid = false;
        field.text = std::to_wstring(m.n) + L"/" + std::to_wstring(m.d);
        field.all = true;
        invalidateAll();
    }
    void closeOverlay() {
        overlay = Overlay::None;
        field = Field{};
        renaming = false;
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
    void drawPicker(Gdiplus::Graphics &g) {
        bool output = overlay == Overlay::Output;
        Box p = pickerBox();
        sheet(g, p);
        Color ink = argb(kInk);
        auto ui = font(lib->narrow, 11.5f), mono = font(lib->mono, 13.f), note = font(lib->narrow, 10.f);
        text(g, output ? L"OUTPUT SIGNATURE" : L"INPUT SIGNATURE", ui, float(p.x + 16), float(p.y + 10), 18, ink, .1f);
        stampKey(g, pickerPart(7), L"✕", false, false);
        Meter cur = effective(output);
        for (int i = 0; i < 10; ++i) {
            int n = 0, d = 0;
            parseMeter(commons[i], n, d);
            stampKey(g, chipBox(i), commons[i], n == cur.n && d == cur.d, false, true);
        }
        Box f = pickerPart(0);
        Gdiplus::GraphicsPath fp;
        cutPath(fp, rf(f));
        Gdiplus::SolidBrush ff(Color(140, 255, 255, 255));
        g.FillPath(&ff, &fp);
        Gdiplus::Pen pen(argb(kInk, .8f), 1);
        g.DrawPath(&pen, &fp);
        text(g, field.text + ((GetTickCount64() / 500) % 2 ? L"_" : L" "), mono, float(f.x + 12), float(f.y), float(f.h),
             draftInvalid ? Color(255, 170, 40, 20) : ink);
        const wchar_t *steps[] = {L"N−", L"N+", L"D−", L"D+"};
        for (int i = 0; i < 4; ++i)
            stampKey(g, pickerPart(1 + i), steps[i], false, false);
        int n = draftN, d = draftD;
        bool valid = parseMeter(field.text, n, d);
        Meter other = effective(!output);
        double I = output ? other.beats() : 4. * n / d, O = output ? 4. * n / d : other.beats();
        bool fit = values()[Fit] >= .5;
        double bpm = proc.live.bpm;
        wstring proj = valid ? fmt(L"%.3f s", (fit ? I : O) * 60 / bpm) + (fit ? L" · BAR" : L" · TEMPO") +
                                   fmt(L" · %.0f BPM", bpm)
                             : wstring(L"TYPE N/D, 1…32 EACH");
        text(g, proj, note, float(p.x + 240), float(f.y), float(f.h), ink, .06f);
        if (!output) {
            bool sync = values()[Sync] >= .5;
            stampKey(g, pickerPart(8), L"HOST SYNC", sync, false);
            int h = proc.hostMeter.load();
            wstring hs = h ? L"HOST REPORTS " + std::to_wstring(h >> 8) + L"/" + std::to_wstring(h & 255)
                           : L"HOST METER UNAVAILABLE · MANUAL VALUE IN USE";
            text(g, hs, note, float(p.x + 146), float(p.y + 146), 26, ink, .06f);
            text(g, L"A COMMON CHOICE OR APPLY SETS A MANUAL INPUT AND TURNS SYNC OFF", note, float(p.x + 16),
                 float(p.y + 186), 18, argb(kInk, .6f), .06f);
        } else {
            int N = valid ? n : cur.n;
            uint32_t eff = effectiveGroups(draftN == N ? draftMask : 0, N);
            text(g, L"GROUPING  " + partitionText(eff, N) + ((draftN == N ? draftMask : 0) ? L"" : L"  (AUTO)") +
                        (draftCustom ? L"  · STAGED, RETURN APPLIES" : L""),
                 ui, float(p.x + 16), float(p.y + 146), 20, ink, .1f);
            for (int i = 0; i < N; ++i) {
                Box c = cellBox(i, N);
                bool head = eff >> i & 1;
                stampKey(g, c, std::to_wstring(i + 1), head, i == 0, true);
            }
            auto parts = partitions(N);
            for (size_t i = 0; i < parts.size(); ++i) {
                wstring s = parts[i] ? partitionText(parts[i], N) : L"AUTO";
                bool on = (parts[i] == 0 && !groupMask(values())) ||
                          (parts[i] && effectiveGroups(groupMask(values()), N) == parts[i] && groupMask(values()));
                stampKey(g, partBox(int(i)), s, on, N != cur.n, true);
            }
        }
        stampKey(g, pickerPart(5), L"APPLY", false, !valid);
        stampKey(g, pickerPart(6), L"CANCEL", false, false);
    }
    // Surfaces shared by the picker and the Browser sheet (kit preset menu, dark-ink mode).
    void sheet(Gdiplus::Graphics &g, Box p) {
        for (int k = 6; k >= 1; --k) {
            Gdiplus::SolidBrush s(Color(BYTE(10 + 3 * (6 - k)), 0, 0, 0));
            g.FillRectangle(&s, RectF(p.x + 2.f + k * .5f, p.y + 3.f + k * .5f, float(p.w), float(p.h)));
        }
        fill(g, p, argb(menu::darkInk::kFillArgb));
        // Sheen from the upper left fading out at 40 % of the diagonal, clear beyond (no tiling).
        Gdiplus::LinearGradientBrush sheen(PointF(float(p.x) - 1, float(p.y) - 1), PointF(float(p.x + p.w) + 1, float(p.y + p.h) + 1),
                                           Color(89, 255, 255, 255), Color(0, 255, 255, 255));
        Color stops[] = {Color(89, 255, 255, 255), Color(0, 255, 255, 255), Color(0, 255, 255, 255)};
        float at[] = {0.f, .4f, 1.f};
        sheen.SetInterpolationColors(stops, at, 3);
        g.FillRectangle(&sheen, rf(p));
        Gdiplus::Pen edge(argb(kInk, menu::darkInk::kEdgeOpacity), 1);
        g.DrawRectangle(&edge, RectF(p.x + .5f, p.y + .5f, p.w - 1.f, p.h - 1.f));
    }
    void stampKey(Gdiplus::Graphics &g, Box b, const wstring &s, bool on, bool disabled, bool mono = false) {
        Gdiplus::GraphicsPath path;
        cutPath(path, rf(b));
        float a = disabled ? bar::kDisabledOpacity : 1;
        if (on) {
            Gdiplus::SolidBrush f(argb(kInk));
            g.FillPath(&f, &path);
        }
        Gdiplus::Pen pen(argb(kInk, a), 1);
        g.DrawPath(&pen, &path);
        auto f = mono ? font(lib->mono, 12.f) : font(lib->narrow, 11.5f);
        text(g, mono ? s : upper(s), f, b.x + b.w / 2.f, float(b.y), float(b.h),
             on ? argb(menu::darkInk::kStampText) : argb(kInk, a), mono ? 0 : .1f, 1, b.w - 8.f);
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
    Box rowBox(int slotIndex) const {
        Box s = browserBox();
        int left = s.x + int(menu::kLayoutPadX) + categoryWidth() + 11;
        int width = s.x + s.w - int(menu::kLayoutPadX) - left;
        int col = slotIndex / rowsVisible, row = slotIndex % rowsVisible, cw = width / columns();
        return {left + col * cw, s.y + int(menu::kLayoutHeaderHeight + menu::kLayoutSectionHeadHeight) + row * int(menu::kLayoutRowHeight),
                cw - 6, int(menu::kLayoutRowHeight) - 2};
    }
    Box searchBox() const {
        Box s = browserBox();
        return {s.x + int(menu::kLayoutPadX), s.y + 8, clamp(int(s.w * menu::kLayoutSearchWidthFraction), 130, 260), 22};
    }
    Box tabBox(int i) const {
        Box q = searchBox();
        static const int w[] = {44, 72, 52, 34};
        int x = q.x + q.w + 14;
        for (int k = 0; k < i; ++k)
            x += w[k] + 6;
        return {x, q.y, w[i], 22};
    }
    Box closeBox() const {
        Box s = browserBox();
        return {s.x + s.w - 10 - 30, s.y + 8, 30, 22};
    }
    Box categoryBox(int i) const { // −1 = ALL, 0…5 factory, 6 USER
        Box s = browserBox();
        return {s.x + int(menu::kLayoutPadX), s.y + int(menu::kLayoutHeaderHeight + menu::kLayoutSectionHeadHeight) + (i + 1) * 24,
                categoryWidth() - 6, 22};
    }
    Box actionBox(int i) const {
        Box s = browserBox();
        static const int w[] = {80, 70, 66, 104};
        int x = s.x + s.w - int(menu::kLayoutPadX);
        for (int k = 3; k >= i; --k)
            x -= w[k] + (k < 3 ? 6 : 0);
        return {x, s.y + s.h - int(menu::kLayoutFooterHeight) + 6, w[i], 22};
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
        scroll = clamp(scroll, 0, std::max(0, int(visible.size()) - rowsVisible * columns()));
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
        endGestures();
        overlay = Overlay::Browser;
        openedWith = values();
        search = Field{};
        scanPresets();
        selected = currentEntry();
        int k = int(std::find(visible.begin(), visible.end(), selected) - visible.begin());
        if (k < int(visible.size()))
            scroll = std::max(0, k - rowsVisible + 1);
        invalidateAll();
    }
    void load(int index, bool close) {
        if (index < 0 || index >= int(entries.size()))
            return;
        auto &e = entries[size_t(index)];
        Values v;
        if (e.factory >= 0)
            v = recipe(e.factory);
        else if (!readFile(e.path, v)) {
            say(L"COULD NOT READ " + upper(e.name));
            return;
        }
        Slot &s = slot();
        s.preset = e.factory;
        wcsncpy(s.name, e.name.c_str(), 63);
        s.name[63] = 0;
        s.saved = v;
        selected = index;
        apply(v);
        if (close)
            closeOverlay();
        invalidateAll();
    }
    bool readFile(const wstring &path, Values &v) {
        auto f = _wfopen(path.c_str(), L"rb");
        if (!f)
            return false;
        unsigned char data[256];
        size_t n = fread(data, 1, sizeof data, f);
        fclose(f);
        return decodePreset(data, n, v);
    }
    bool writeFile(const wstring &name, const Values &v) {
        if (folder.empty() || name.empty() || name.find_first_of(L"\\/:*?\"<>|") != wstring::npos)
            return false;
        SHCreateDirectoryExW(nullptr, folder.c_str(), nullptr);
        wstring path = folder + L"\\" + name + L".ringo", tmp = path + L".tmp";
        auto f = _wfopen(tmp.c_str(), L"wb");
        if (!f)
            return false;
        bool ok = fwrite(&kPresetMagic, 4, 1, f) == 1 && fwrite(&kPresetVersion, 4, 1, f) == 1 && fwrite(v.data(), sizeof v, 1, f) == 1;
        ok = fclose(f) == 0 && ok;
        ok = ok && MoveFileExW(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
        if (!ok)
            DeleteFileW(tmp.c_str());
        return ok;
    }
    void drawBrowser(Gdiplus::Graphics &g, const Values &v) {
        Box s = browserBox();
        sheet(g, s);
        Color ink = argb(kInk);
        auto ui = font(lib->narrow, 11.5f), mono = font(lib->mono, 13.f), head = font(lib->narrow, 10.f),
             small = font(lib->narrow, 9.5f);
        Box q = searchBox();
        Gdiplus::GraphicsPath sp;
        cutPath(sp, rf(q));
        Gdiplus::SolidBrush sf(argb(menu::darkInk::kSearchFillArgb));
        g.FillPath(&sf, &sp);
        Gdiplus::Pen pen(ink, 1);
        g.DrawPath(&pen, &sp);
        text(g, search.text.empty() ? L"Search" : search.text + L"_", mono, float(q.x + 12), float(q.y), float(q.h),
             search.text.empty() ? argb(kInk, .45f) : ink);
        const wchar_t *tabs[] = {L"ALL", L"FACTORY", L"USER", L"★"};
        for (int i = 0; i < 4; ++i)
            stampKey(g, tabBox(i), tabs[i], tab == i, false);
        stampKey(g, closeBox(), L"✕", false, false);
        // category column
        Box c0 = categoryBox(-1);
        text(g, L"CATEGORY", head, float(c0.x + 2), float(c0.y - 24), 22, argb(kInk, menu::kLayoutSectionHeadOpacity), .1f);
        for (int i = -1; i < 7; ++i)
            stampKey(g, categoryBox(i), i < 0 ? L"All" : i < 6 ? categories[i] : L"User", category == i && search.text.empty(), !search.text.empty());
        Gdiplus::SolidBrush div(argb(kInk, menu::kLayoutDividerOpacity));
        g.FillRectangle(&div, RectF(float(c0.x + categoryWidth()), float(s.y + menu::kLayoutHeaderHeight), 1.f,
                                    float(s.h - menu::kLayoutHeaderHeight - menu::kLayoutFooterHeight)));
        Box r0 = rowBox(0);
        wstring section = !search.text.empty() ? std::to_wstring(visible.size()) + L" MATCHES"
                          : category < 0 ? wstring(L"ALL PRESETS")
                          : category < 6 ? upper(categories[category]) : wstring(L"USER");
        text(g, section, head, float(r0.x + 2), float(r0.y - 22), 22, argb(kInk, menu::kLayoutSectionHeadOpacity), .1f);
        int per = rowsVisible * columns();
        int current = currentEntry();
        bool edited = v != slot().saved;
        for (int k = 0; k < per && scroll + k < int(visible.size()); ++k) {
            int index = visible[size_t(scroll + k)];
            auto &e = entries[size_t(index)];
            Box b = rowBox(k);
            Gdiplus::GraphicsPath rp;
            cutPath(rp, rf(b));
            bool loaded = index == current;
            if (loaded) {
                Gdiplus::SolidBrush f(ink);
                g.FillPath(&f, &rp);
            } else if (index == selected || hoverRow == k) {
                Gdiplus::SolidBrush f(argb(kInk, bar::kHoverFillOpacity));
                g.FillPath(&f, &rp);
            }
            Color tc = loaded ? argb(menu::darkInk::kStampText) : ink;
            float x = float(b.x + 12);
            if (isFavourite(e)) {
                Gdiplus::SolidBrush fav(argb(kAmber));
                float y = b.y + b.h / 2.f - 4.5f, cc = 9 * bar::kCutOffset / bar::kControlHeight;
                PointF pts[] = {{x, y}, {x + 9 - cc, y}, {x + 9, y + 9}, {x + cc, y + 9}};
                g.FillPolygon(&fav, pts, 4);
            }
            x += 14;
            float room = b.w - 40.f - (search.text.empty() ? 0 : 70);
            text(g, e.name + (loaded && edited ? L" *" : L""), mono, x, float(b.y), float(b.h), tc, 0, 0, room);
            if (!search.text.empty())
                text(g, upper(e.category < 6 ? categories[e.category] : L"User"), small, float(b.x + b.w - 8),
                     float(b.y), float(b.h), argb(loaded ? menu::darkInk::kStampText : kInk, .6f), .06f, 2);
        }
        if (int(visible.size()) > per) {
            float frac = float(per) / visible.size(), pos = float(scroll) / visible.size();
            float top = float(r0.y), hgt = float(rowsVisible * 24);
            Gdiplus::SolidBrush sb(argb(kInk, menu::kLayoutScrollBarOpacity));
            g.FillRectangle(&sb, RectF(float(s.x + s.w - 4), top + pos * hgt, 2.f, frac * hgt));
        }
        bool fac = slot().preset >= 0;
        const wchar_t *acts[] = {L"Save as…", L"Rename", L"Delete", L"Show folder"};
        for (int i = 0; i < 4; ++i)
            stampKey(g, actionBox(i), acts[i], false, fac && (i == 1 || i == 2));
        if (overlay == Overlay::Name) {
            Box f = {s.x + 10, s.y + s.h - 30, 300, 22};
            text(g, (renaming ? L"RENAME TO  " : L"SAVE AS  ") + field.text + L"_", ui, float(f.x), float(f.y), 22, ink, .06f);
        }
    }
    int hoverRow = -1;
    // ------------------------------------------------------------ paint
    void compose(Box clip) {
        auto v = values();
        backing(v, clip);
        for (int i = 0; i < 4; ++i)
            if (intersects(clip, {kKnobX[i] - kDialTile / 2, kKnobY - kDialTile / 2, kDialTile, kDialTile}))
                dial(i, v, clip);
        Gdiplus::Bitmap target(kWidth * R, kHeight * R, kWidth * R * 4, PixelFormat32bppRGB, (BYTE *)buffer.data());
        Gdiplus::Graphics g(&target);
        g.SetPageUnit(Gdiplus::UnitPixel);
        g.ScaleTransform(float(R), float(R));
        g.SetClip(rf(clip));
        g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHalf);
        g.SetTextRenderingHint(Gdiplus::TextRenderingHintAntiAliasGridFit);
        if (intersects(clip, {0, 0, kWidth, kBarH}))
            drawBar(g, v);
        if (intersects(clip, {44, 78, 872, 234}))
            displayArea(g, v);
        auto p = decode(v, proc.hostMeter.load(), false);
        if (intersects(clip, kInput) || intersects(clip, kOutput)) {
            lcd(g, kInput.x, p.in, v[Sync] >= .5, v[Sync] >= .5 && !proc.hostMeter.load());
            lcd(g, kOutput.x, p.out, false, false);
        }
        if (focus >= tClickIn) {
            bool dark = focus <= tClickOut || focus == tRhythm || focus == tCharBank;
            focusRing(g, targetBox(focus), dark ? Color(178, 230, 222, 205) : argb(kInk, .7f));
        }
        if (overlay == Overlay::Browser || overlay == Overlay::Name)
            drawBrowser(g, v);
        if (overlay == Overlay::Input || overlay == Overlay::Output)
            drawPicker(g);
    }
    void paint() {
        PAINTSTRUCT ps{};
        auto dc = BeginPaint(hwnd, &ps);
        present(dc, ps.rcPaint);
        EndPaint(hwnd, &ps);
    }
    void present(HDC dc, RECT area) {
        Box clip{int(std::floor(area.left / scale)) - 1, int(std::floor(area.top / scale)) - 1,
                 int(std::ceil((area.right - area.left) / scale)) + 3,
                 int(std::ceil((area.bottom - area.top) / scale)) + 3};
        clip = clipBox(clip, {0, 0, kWidth, kHeight});
        // Overlays draw over everything, so repaint them whole when anything under them changes.
        if (overlay != Overlay::None && overlay != Overlay::Entry)
            clip = {0, 0, kWidth, kHeight};
        if (lib->ok && clip.w > 0 && clip.h > 0) {
            compose(clip);
            BITMAPINFO bi{};
            bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
            bi.bmiHeader.biWidth = kWidth * R;
            bi.bmiHeader.biHeight = -kHeight * R;
            bi.bmiHeader.biPlanes = 1;
            bi.bmiHeader.biBitCount = 32;
            int dx = int(std::floor(clip.x * scale)), dy = int(std::floor(clip.y * scale));
            int dw = int(std::ceil((clip.x + clip.w) * scale)) - dx, dh = int(std::ceil((clip.y + clip.h) * scale)) - dy;
            SetStretchBltMode(dc, std::abs(scale - R) < 1e-6 ? COLORONCOLOR : HALFTONE);
            SetBrushOrgEx(dc, 0, 0, nullptr);
            StretchDIBits(dc, dx, dy, dw, dh, int(dx * R / scale), int(dy * R / scale), int(dw * R / scale),
                          int(dh * R / scale), buffer.data(), &bi, DIB_RGB_COLORS, SRCCOPY);
        }
        dirty = {};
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
        if (barTarget(x, y) == 11)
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
        case tView: session().view = (session().view + 1) % 3; invalidate(kGlass); break;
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
        case 2: overlay == Overlay::Browser ? closeOverlay() : openBrowser(); break;
        case 3: openBrowser(); startName(false); break;
        case 4: apply(slot().saved); break;
        case 5:
        case 6:
            if (s.active != i - 5) {
                s.slot[s.active].values = v;
                s.active = i - 5;
                apply(s.slot[s.active].values);
            }
            break;
        case 7: s.clip = v; s.hasCopy = true; say(L"COPIED SLOT " + wstring(s.active ? L"B" : L"A")); break;
        case 8:
            if (s.hasCopy)
                apply(s.clip);
            break;
        case 9: settingsMenu(); break;
        case 10: overflowMenu(); break;
        case 11: edit(Bypass, v[Bypass] >= .5 ? 0 : 1); break;
        }
        invalidateAll();
    }
    int popup(HMENU m, Box anchor) {
        POINT pt{LONG((anchor.x) * scale), LONG((anchor.y + anchor.h) * scale)};
        ClientToScreen(hwnd, &pt);
        int id = TrackPopupMenu(m, TPM_RETURNCMD | TPM_NONOTIFY, pt.x, pt.y, 0, hwnd, nullptr);
        DestroyMenu(m);
        return id;
    }
    void settingsMenu() {
        auto v = values();
        auto m = CreatePopupMenu();
        AppendMenuW(m, MF_STRING | (v[PrintClicks] >= .5 ? MF_CHECKED : 0), 1, L"Print metronome clicks in offline renders");
        AppendMenuW(m, MF_STRING, 2, L"Show preset folder");
        int t = popup(m, barBox("settings"));
        if (t == 1)
            edit(PrintClicks, v[PrintClicks] >= .5 ? 0 : 1);
        if (t == 2)
            showFolder();
    }
    void overflowMenu() {
        auto m = CreatePopupMenu();
        AppendMenuW(m, MF_STRING, 1, L"Import .ringo file…");
        AppendMenuW(m, MF_STRING, 2, L"Reset to Init");
        AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(m, MF_STRING | MF_GRAYED, 3, L"Ringo " RINGO_VERSION_W L" · 4 Audio");
        int t = popup(m, barBox("menu"));
        if (t == 1)
            importFile();
        if (t == 2) {
            scanPresets();
            load(0, false);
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
        if (!readFile(path, v)) {
            say(L"NOT A RINGO PRESET");
            return;
        }
        wstring n = PathFindFileNameW(path);
        if (n.size() > 6)
            n.resize(n.size() - 6);
        Slot &s = slot();
        s.preset = -1;
        wcsncpy(s.name, n.c_str(), 63);
        s.name[63] = 0;
        s.saved = v;
        apply(v);
    }
    void showFolder() {
        SHCreateDirectoryExW(nullptr, folder.c_str(), nullptr);
        ShellExecuteW(nullptr, L"open", folder.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    }
    void startName(bool rename) {
        overlay = Overlay::Name;
        renaming = rename;
        field.text = slot().preset >= 0 && !rename ? wstring(slot().name) + L" copy" : wstring(slot().name);
        field.all = true;
        invalidateAll();
    }
    void finishName() {
        auto v = values();
        wstring n = field.text;
        while (!n.empty() && iswspace(n.back()))
            n.pop_back();
        if (renaming) {
            int cur = currentEntry();
            if (cur >= 0 && entries[size_t(cur)].factory < 0 && !n.empty() && n.find_first_of(L"\\/:*?\"<>|") == wstring::npos) {
                wstring to = folder + L"\\" + n + L".ringo";
                if (MoveFileExW(entries[size_t(cur)].path.c_str(), to.c_str(), 0)) {
                    wcsncpy(slot().name, n.c_str(), 63);
                    slot().name[63] = 0;
                } else
                    say(L"RENAME FAILED · NAME IN USE?");
            }
        } else if (writeFile(n, v)) {
            Slot &s = slot();
            s.preset = -1;
            wcsncpy(s.name, n.c_str(), 63);
            s.name[63] = 0;
            s.saved = v;
        } else
            say(L"COULD NOT SAVE · CHECK THE NAME");
        overlay = Overlay::Browser;
        renaming = false;
        scanPresets();
        invalidateAll();
    }
    void deleteCurrent() {
        int cur = currentEntry();
        if (cur < 0 || entries[size_t(cur)].factory >= 0)
            return;
        wstring msg = L"Delete the user preset \"" + entries[size_t(cur)].name + L"\"?";
        if (MessageBoxW(hwnd, msg.c_str(), L"Ringo", MB_OKCANCEL | MB_ICONQUESTION) != IDOK)
            return;
        DeleteFileW(entries[size_t(cur)].path.c_str());
        slot().preset = -1;
        scanPresets();
        invalidateAll();
    }
    void browserClick(int x, int y) {
        Box s = browserBox();
        if (!s.contains(x, y)) {
            closeOverlay();
            return;
        }
        if (overlay == Overlay::Name)
            return;
        if (closeBox().contains(x, y))
            return closeOverlay();
        for (int i = 0; i < 4; ++i)
            if (tabBox(i).contains(x, y)) {
                tab = i, scroll = 0;
                filter();
                return invalidateAll();
            }
        for (int i = -1; i < 7; ++i)
            if (categoryBox(i).contains(x, y)) {
                category = i, scroll = 0, search.text.clear();
                filter();
                return invalidateAll();
            }
        bool fac = slot().preset >= 0;
        for (int i = 0; i < 4; ++i)
            if (actionBox(i).contains(x, y)) {
                if (i == 0)
                    startName(false);
                if (i == 1 && !fac)
                    startName(true);
                if (i == 2 && !fac)
                    deleteCurrent();
                if (i == 3)
                    showFolder();
                return;
            }
        for (int k = 0; k < rowsVisible * columns() && scroll + k < int(visible.size()); ++k) {
            Box b = rowBox(k);
            if (b.contains(x, y)) {
                int index = visible[size_t(scroll + k)];
                if (x < b.x + 24) { // favourite toggle
                    auto &e = entries[size_t(index)];
                    wstring key = (e.factory >= 0 ? L"F:" : L"U:") + e.name;
                    auto it = std::find(favourites.begin(), favourites.end(), key);
                    if (it == favourites.end())
                        favourites.push_back(key);
                    else
                        favourites.erase(it);
                    saveFavourites();
                    filter();
                    return invalidateAll();
                }
                return load(index, true);
            }
        }
    }
    void pickerClick(int x, int y, bool shift) {
        bool output = overlay == Overlay::Output;
        Box p = pickerBox();
        if (!p.contains(x, y) || pickerPart(7).contains(x, y) || pickerPart(6).contains(x, y))
            return closeOverlay(); // cancel: nothing written
        for (int i = 0; i < 10; ++i)
            if (chipBox(i).contains(x, y)) {
                int n, d;
                parseMeter(commons[i], n, d);
                Meter old = effective(output);
                transaction(meterChanges(n, d, output, output && n == old.n));
                return closeOverlay();
            }
        if (pickerPart(5).contains(x, y))
            return commitDraft();
        int n = draftN, d = draftD;
        parseMeter(field.text, n, d);
        for (int i = 0; i < 4; ++i)
            if (pickerPart(1 + i).contains(x, y)) {
                if (i < 2)
                    n = clamp(n + (i ? 1 : -1), 1, 32);
                else
                    d = clamp(d + (i == 3 ? 1 : -1), 1, 32);
                field.text = std::to_wstring(n) + L"/" + std::to_wstring(d);
                field.all = false;
                if (n != draftN)
                    draftMask = 0, draftCustom = false;
                draftN = n, draftD = d, draftInvalid = false;
                return invalidateAll();
            }
        if (!output && pickerPart(8).contains(x, y)) {
            auto v = values();
            edit(Sync, v[Sync] >= .5 ? 0 : 1);
            return;
        }
        if (output) {
            int N = n;
            for (int i = 1; i < N; ++i)
                if (cellBox(i, N).contains(x, y)) {
                    uint32_t eff = effectiveGroups(draftN == N ? draftMask : 0, N);
                    draftMask = (eff ^ (1u << i)) | 1u;
                    draftN = N, draftCustom = true;
                    return invalidateAll();
                }
            auto parts = partitions(N);
            for (size_t i = 0; i < parts.size(); ++i)
                if (partBox(int(i)).contains(x, y) && N == effective(true).n) {
                    // Partition presets commit at once and keep the picker open for listening.
                    draftMask = parts[i], draftCustom = false;
                    uint32_t m = parts[i];
                    transaction({{GroupsLo, (m & 65535) / 65535.}, {GroupsHi, (m >> 16) / 65535.}});
                    return;
                }
        }
        (void)shift;
    }
    void startEntry(int id) {
        endGestures();
        overlay = Overlay::Entry;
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
        invalidate(kGlass);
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
        invalidate(kGlass);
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
            invalidateKnob(dragTarget);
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
                    invalidateKnob(dragTarget);
                    if (std::abs(held) <= 6)
                        return;
                    d = held - (held > 0 ? 6 : -6);
                    held = 0;
                    v = c;
                }
            }
        }
        write(drag, v + d * factor / 250);
        invalidateKnob(dragTarget);
    }
    void invalidateKnob(int t) {
        if (t >= tKnob0)
            invalidate({kKnobX[t - tKnob0] - kDialTile / 2, kKnobY - kDialTile / 2, kDialTile, kDialTile});
        invalidate(kGlass);
        invalidate(kConsole);
    }
    void wheelEdit(int id, int t, double notches, bool shift) {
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
        invalidateKnob(t);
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
        case WM_PRINTCLIENT: { // full-size rendering into any DC (captures, hosts that print windows)
            RECT all{0, 0, LONG(std::lround(kWidth * scale)), LONG(std::lround(kHeight * scale))};
            present((HDC)a, all);
            return 0;
        }
        case WM_GETDLGCODE:
            return DLGC_WANTALLKEYS | DLGC_WANTCHARS | DLGC_WANTARROWS | DLGC_WANTTAB;
        case WM_TIMER:
            tick();
            return 0;
        case WM_LBUTTONDOWN:
        case WM_LBUTTONDBLCLK: {
            SetFocus(hwnd);
            bool dbl = m == WM_LBUTTONDBLCLK;
            if (overlay == Overlay::Entry) {
                finishEntry(true); // click outside accepts
                return 0;
            }
            if (overlay == Overlay::Browser || overlay == Overlay::Name) {
                if (iy < kBarH && barTarget(ix, iy) == 2)
                    return closeOverlay(), 0;
                browserClick(ix, iy);
                return 0;
            }
            if (overlay == Overlay::Input || overlay == Overlay::Output) {
                pickerClick(ix, iy, shift);
                return 0;
            }
            if (iy < kBarH) {
                int i = barTarget(ix, iy);
                if (i >= 0 && !barDisabled(barKeys[i])) {
                    pressBar = i;
                    focus = -2 - i;
                    invalidate({0, 0, kWidth, kBarH});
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
                        return invalidate(kGlass), 0;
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
            int hr = -1;
            if (overlay == Overlay::Browser)
                for (int k = 0; k < rowsVisible * columns(); ++k)
                    if (rowBox(k).contains(ix, iy))
                        hr = k;
            if (hb != hoverBar) {
                hoverBar = hb;
                invalidate({0, 0, kWidth, kBarH});
            }
            if (hf != hover) {
                hover = hf;
                hoverSince = GetTickCount64();
                invalidate(kGlass);
            }
            if (hr != hoverRow) {
                hoverRow = hr;
                invalidateAll();
            }
            return 0;
        }
        case WM_MOUSELEAVE:
            hover = hoverBar = hoverRow = -1;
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
                invalidate({0, 0, kWidth, kBarH});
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
            pressBar = -1;
            return 0;
        case WM_RBUTTONDOWN:
            return 0;
        case WM_RBUTTONUP: { // the host's parameter menu; never changes the parameter
            endGestures();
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
                scroll = clamp(scroll - int(notches * 3), 0, std::max(0, int(visible.size()) - rowsVisible * columns()));
                invalidateAll();
                return 0;
            }
            if (overlay != Overlay::None)
                return 0;
            int t = faceTarget(px, py);
            int id = t >= tKnob0 ? knobParam(t - tKnob0) : t == tMix ? Mix : -1;
            if (id >= 0)
                wheelEdit(id, t, notches, shift);
            return 0;
        }
        case WM_CHAR: {
            wchar_t c = wchar_t(a);
            if (c < 32)
                return 0;
            if (overlay == Overlay::Entry || overlay == Overlay::Input || overlay == Overlay::Output || overlay == Overlay::Name) {
                field.put(c);
                if (overlay == Overlay::Input || overlay == Overlay::Output)
                    draftInvalid = false;
                invalidateAll();
            } else if (overlay == Overlay::Browser) {
                search.put(c);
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
    void key(WPARAM k, bool shift, bool ctrl) {
        if (overlay == Overlay::Entry) {
            if (k == VK_RETURN)
                finishEntry(true);
            else if (k == VK_ESCAPE)
                finishEntry(false);
            else if (ctrl && k == 'V')
                paste(field);
            else
                field.key(k);
            invalidate(kGlass);
            return;
        }
        if (overlay == Overlay::Name) {
            if (k == VK_RETURN)
                finishName();
            else if (k == VK_ESCAPE)
                overlay = Overlay::Browser, renaming = false;
            else if (ctrl && k == 'V')
                paste(field);
            else
                field.key(k);
            invalidateAll();
            return;
        }
        if (overlay == Overlay::Input || overlay == Overlay::Output) {
            if (k == VK_RETURN)
                return commitDraft();
            if (k == VK_ESCAPE)
                return closeOverlay();
            if (ctrl && k == 'V')
                paste(field);
            else if (k == VK_UP || k == VK_DOWN) {
                int n = draftN, d = draftD;
                parseMeter(field.text, n, d);
                if (shift)
                    d = clamp(d + (k == VK_UP ? 1 : -1), 1, 32);
                else
                    n = clamp(n + (k == VK_UP ? 1 : -1), 1, 32);
                if (n != draftN)
                    draftMask = 0, draftCustom = false;
                draftN = n, draftD = d;
                field.text = std::to_wstring(n) + L"/" + std::to_wstring(d);
                field.all = false;
            } else
                field.key(k);
            draftInvalid = false;
            invalidateAll();
            return;
        }
        if (overlay == Overlay::Browser) {
            if (k == VK_ESCAPE || k == VK_RETURN)
                return closeOverlay();
            if (k == VK_UP || k == VK_DOWN || k == VK_LEFT || k == VK_RIGHT) {
                if (visible.empty())
                    return;
                int at = int(std::find(visible.begin(), visible.end(), selected) - visible.begin());
                int step = (k == VK_LEFT || k == VK_RIGHT) ? rowsVisible : 1;
                at = at >= int(visible.size()) ? 0 : clamp(at + ((k == VK_DOWN || k == VK_RIGHT) ? step : -step), 0, int(visible.size()) - 1);
                if (at < scroll)
                    scroll = at;
                if (at >= scroll + rowsVisible * columns())
                    scroll = at - rowsVisible * columns() + 1;
                load(visible[size_t(at)], false); // audition without closing
                return;
            }
            if (ctrl && k == 'V') {
                paste(search);
                filter();
            } else if (k == VK_BACK) {
                search.key(k);
                filter();
            }
            invalidateAll();
            return;
        }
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
    void tick() {
        auto now = GetTickCount64();
        if (wheel >= 0 && now >= wheelUntil) {
            int id = wheel;
            wheel = -1;
            proc.endEdit(ParamID(id)); // one gesture per wheel burst
            invalidate(kGlass);
        }
        if (flashUntil && now >= flashUntil) {
            flashUntil = 0;
            invalidate(kStateRegenerate);
        }
        if (messageUntil && now >= messageUntil) {
            messageUntil = 0;
            invalidate(kGlass);
        }
        auto v = values();
        if (v != shown) {
            shown = v;
            invalidate({0, 0, kWidth, kHeight});
        }
        unsigned c = proc.cursor.load();
        uint32_t lv = uint32_t(proc.live.outN * 977 + proc.live.inN * 31 + proc.live.inD + proc.live.dense * 7 + proc.hostMeter.load());
        if (c != shownCursor || lv != shownLive) {
            shownCursor = c, shownLive = lv;
            invalidate({44, 78, 872, 234});
            invalidate(kInput);
        }
        if (hover >= tKnob0 && now - hoverSince >= 400 && now - hoverSince < 480)
            invalidate(kGlass);
        if (overlay == Overlay::Input || overlay == Overlay::Output)
            invalidate(pickerPart(0));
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
        scale = f;
        R = scale > 1.01 ? 2 : 1;
        buffer.assign(size_t(kWidth * R) * kHeight * R, 0xFF000000u);
        if (hwnd) {
            if (!lib->ensure(R - 1))
                R = 1; // fall back to the 1x set rather than draw nothing
            if (barGlass[R - 1].empty())
                buildGlass(R - 1);
            buffer.assign(size_t(kWidth * R) * kHeight * R, 0xFF000000u);
        }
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
        if (hwnd && r)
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
        if (!lib->ensure(R - 1))
            return kResultFalse;
        if (barGlass[R - 1].empty())
            buildGlass(R - 1);
        buffer.assign(size_t(kWidth * R) * kHeight * R, 0xFF000000u);
        WNDCLASSW wc{};
        wc.style = CS_DBLCLKS;
        wc.hInstance = ghInst;
        wc.lpfnWndProc = wnd;
        wc.lpszClassName = L"FourAudioRingo3";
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
        overlay = Overlay::None;
        if (hwnd) {
            KillTimer(hwnd, 1);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
            DestroyWindow(hwnd);
            hwnd = nullptr;
        }
        UnregisterClassW(L"FourAudioRingo3", ghInst);
        return CPluginView::removed();
    }
};
IPlugView *Plugin::createView(FIDString t) {
    return t && !strcmp(t, ViewType::kEditor) ? new Editor(*this) : nullptr;
}
} // namespace ringo
