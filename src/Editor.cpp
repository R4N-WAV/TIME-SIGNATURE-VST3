#include "Presets.h"
#include "public.sdk/source/common/pluginview.h"
#include "TopBarTokens.h"
#include <windows.h>
#include <windowsx.h>
#include <gdiplus.h>
#include <shlwapi.h>
#include <string>
#include <commdlg.h>
extern HINSTANCE ghInst;
namespace ringo {
using std::to_wstring;
using std::wstring;
namespace kit = four::ui::topbar;
static const ViewRect face{0, 0, 960, 624};
constexpr COLORREF ink = RGB(31, 32, 32), plate = RGB(208, 204, 192), paper = RGB(243, 239, 220),
                   amber = RGB(254, 167, 64), red = RGB(232, 84, 38), glass = RGB(36, 31, 24),
                   panel = RGB(52, 52, 51);
constexpr int keys[] = {136, 312, 488, 664};
constexpr int knobs[] = {220, 392, 564, 736};
#include "../assets/studio/BarLayout.h"
constexpr auto titles =
    std::array{L"SWING", L"CHOP", L"VARIATION", L"GATE", L"COLOUR", L"PUNCH", L"THICKNESS", L"CLARITY"};
class Editor final : public CPluginView {
    Plugin &proc;
    HWND hwnd = nullptr;
    HDC dc = nullptr;
    HBITMAP images[16]{};
    HDC source = nullptr;
    ULONGLONG flashUntil = 0;
    int lastMeter = -1;
    unsigned lastCursor = 0;
    bool dirty = true;
    Values lastParams{};
    ULONG_PTR gdip = 0;
    HANDLE fonts[3]{};
    int drag = -1, baseY = 0, view = 0, preset = 0, bank = 0, focus = -1;
    double initial = 0;
    bool colour = false, browser = false, hasCopy = false;
    Values slots[2]{defaults(), defaults()}, clip{}, saved{};
    float meters[2]{};
    void box(int x, int y, int w, int h, COLORREF c) {
        RECT b{x, y, x + w, y + h};
        SetDCBrushColor(dc, c);
        FillRect(dc, &b, (HBRUSH)GetStockObject(DC_BRUSH));
    }
    void disk(int x, int y, int r, COLORREF c) {
        SetDCBrushColor(dc, c);
        Ellipse(dc, x - r, y - r, x + r, y + r);
    }
    void text(int x, int y, int w, int h, const wstring &s, int size, COLORREF c = ink, int style = 0) {
        auto f = CreateFontW(-size, 0, 0, 0,
                             style == 1   ? 500
                             : style == 3 ? 900
                                          : 600,
                             0, 0, 0, DEFAULT_CHARSET, 0, 0, ANTIALIASED_QUALITY, 0,
                             style == 1   ? L"IBM Plex Mono Medium"
                             : style == 2 ? L"Archivo Narrow SemiBold"
                             : style == 3 ? L"Arial Black"
                                          : L"Archivo Expanded SemiBold");
        auto prev = SelectObject(dc, f);
        SetTextColor(dc, c);
        RECT r{x, y, x + w, y + h};
        DrawTextW(dc, s.c_str(), -1, &r,
                  DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
        SelectObject(dc, prev);
        DeleteObject(f);
    }
    // All hardware, legends and button geometry come from the Blender scene.
    // Transfers are direct pixels from the decoded resources on the UI thread.
    void stamp(int which, int x, int y, int w, int h, int sx = 0, int sy = 0) {
        auto old = SelectObject(source, images[which]);
        BitBlt(dc, x, y, w, h, source, sx, sy, SRCCOPY);
        SelectObject(source, old);
    }
    void bar(const Values &v) {
        stamp(8 + bank + (v[Bypass] >= .5 ? 2 : 0) + (hasCopy ? 4 : 0), 0, 0, 960, kit::kBarHeight);
        auto name = wstring(factory[preset].name) + (v != saved ? L" *" : L"");
        auto font = CreateFontW(-13, 0, 0, 0, 500, 0, 0, 0, DEFAULT_CHARSET, 0, 0, ANTIALIASED_QUALITY,
                                0, L"IBM Plex Mono Medium");
        auto old = SelectObject(dc, font);
        SetTextColor(dc, RGB(0, 0, 0));
        RECT r{toolbar[2][0] + int(kit::kPresetPadX), 7, toolbar[2][1] - 32, 33};
        DrawTextW(dc, name.c_str(), -1, &r, DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
        SelectObject(dc, old);
        DeleteObject(font);
    }
    void lamp(int x, int y, bool on) {
        disk(x, y, 3, RGB(30, 26, 23));
        disk(x, y, 2, on ? amber : RGB(66, 61, 53));
        if (on)
            box(x - 1, y - 1, 2, 2, RGB(255, 210, 105));
    }
    void drawScope(const Values &v) {
        const wchar_t *modes[] = {L"SLICE", L"SCOPE", L"COMPARE"};
        wstring mode = modes[view];
        if (drag >= Swing && drag <= Clarity && drag != Mix)
            mode = wstring(titles[drag >= Colour ? 4 + drag - Colour : drag - Swing]) + L" " +
                   to_wstring(plain(v, drag)) + L"%";
        text(152, 108, static_cast<int>(mode.size()) * 12, 24, mode, 18, amber, 1);
        text(552, 108, 120, 24, L"MIX " + to_wstring(plain(v, Mix)) + L"%", 18, amber, 1);
        for (int i = 0; i < 32; i++)
            box(680 + i * 4, 116, 3, 9, i < v[Mix] * 32 ? amber : panel);
        unsigned head = proc.cursor.load();
        float peak[2] = {};
        int stride = view == 1 ? 1 : 3;
        // Each column covers a contiguous time span, so narrow attacks survive decimation.
        for (int i = 0; i < 664; i++) {
            int x = 148 + i;
            float lo[2] = {}, hi[2] = {};
            bool cut = false;
            for (int n = 0; n < stride; n++) {
                auto &point = proc.scope[(head + (i - 664) * stride + n) & 2047];
                float sample[] = {point.in.load(), point.out.load()};
                cut |= point.cut.load();
                for (int j = 0; j < 2; j++) {
                    float s = clamp(sample[j], -1.f, 1.f);
                    if (i >= 664 - 64 / stride)
                        peak[j] = std::max(peak[j], std::abs(s));
                    lo[j] = std::min(lo[j], s);
                    hi[j] = std::max(hi[j], s);
                }
            }
            if (view == 0 && cut)
                for (int y = 138; y < 227; y += 6)
                    box(x, y, 1, 3, RGB(181, 116, 48));
            for (int j = view == 2 ? 0 : 1; j < 2; j++) {
                int top = 184 - int(hi[j] * 43), bottom = 184 - int(lo[j] * 43);
                COLORREF shade =
                    j ? (i % 4 == 0 ? RGB(198, 119, 41) : RGB(247, 156, 55)) : RGB(169, 163, 130);
                box(x, top, 1, bottom - top + 1, shade);
            }
        }
        for (int j = 0; j < 2; j++) {
            int x = j ? 876 : 84;
            meters[j] = std::max(meters[j] * .85f, peak[j]);
            for (int k = 0; k < 15; k++) {
                bool on = meters[j] > std::pow(10.f, (k - 14) * .15f);
                int y = 228 - 8 * k;
                box(x - 8, y, 16, 5,
                    on ? (k > 12  ? red
                          : k > 9 ? amber
                                  : RGB(244, 191, 66))
                       : RGB(65, 61, 57));
                if (on)
                    box(x - 7, y + 1, 14, 2, k > 12 ? RGB(255, 111, 57) : RGB(255, 217, 92));
            }
            lamp(x + 14, 263, v[ClickIn + j] >= .5);
        }
        for (int j = 0; j < 4; j++)
            lamp(keys[j] + 145, 261, j ? v[Seed + j] >= .5 : GetTickCount64() < flashUntil);
    }
    // Dot-matrix characters on the two reflective LCDs.
    void lcd(int x, Meter m) {
        static constexpr unsigned char digits[][7] = {
            {14, 17, 19, 21, 25, 17, 14}, {4, 12, 4, 4, 4, 4, 14},  {14, 17, 1, 2, 4, 8, 31},
            {30, 1, 1, 14, 1, 1, 30},     {2, 6, 10, 18, 31, 2, 2}, {31, 16, 16, 30, 1, 1, 30},
            {6, 8, 16, 30, 17, 17, 14},   {31, 1, 2, 4, 8, 8, 8},   {14, 17, 17, 14, 17, 17, 14},
            {14, 17, 17, 15, 1, 2, 12},   {1, 1, 2, 4, 8, 16, 16}};
        auto s = to_wstring(m.n) + L"/" + to_wstring(m.d);
        int scale = s.size() > 4 ? 3 : 4;
        int dx = x + 65 - int(s.size() * 6 - 1) * scale / 2;
        for (auto ch : s) {
            auto d = digits[ch == '/' ? 10 : ch - '0'];
            for (int j = 0; j < 7; j++)
                for (int i = 0; i < 5; i++)
                    if (d[j] & (16 >> i)) {
                        int u = dx + i * scale, w = 358 + j * 4;
                        box(u, w, scale, 4, RGB(59, 55, 44));
                        box(u, w, scale - 1, 3, RGB(37, 34, 27));
                    }
            dx += scale * 6;
        }
    }
    void drawPanel(const Values &v) {
        auto p = decode(v, proc.hostMeter.load(), false);
        lcd(216, p.in);
        lcd(540, p.out);
        if (p.fit)
            stamp(6, 432, 380, 64, 22, 432, 380);
        lamp(756, 348, !colour);
        lamp(756, 396, colour);
        lamp(904, 384, p.character);
        if (colour)
            stamp(6, 132, 550, 696, 28, 132, 550);
        for (int j = 0; j < 4; j++) {
            int x = knobs[j], y = 496, id = (colour ? Colour : Swing) + j;
            // 121 real orientations, photographed under a fixed key light.
            int index = int(std::round(v[id] * 120));

            auto region = CreateEllipticRgn(x - 46, y - 46, x + 46, y + 46);
            SelectClipRgn(dc, region);
            stamp(7, x - 46, y - 46, 92, 92, 104 * (index % 11) + 6, 104 * (index / 11) + 6);
            SelectClipRgn(dc, nullptr);
            DeleteObject(region);
        }
    }
    void paint() {
        PAINTSTRUCT ps{};
        auto out = BeginPaint(hwnd, &ps);
        dc = CreateCompatibleDC(out);
        auto bmp = CreateCompatibleBitmap(out, 960, 624);
        auto original = SelectObject(dc, bmp);
        SelectObject(dc, GetStockObject(DC_BRUSH));
        SelectObject(dc, GetStockObject(NULL_PEN));
        SetBkMode(dc, TRANSPARENT);
        source = CreateCompatibleDC(out);
        stamp(5, 0, 0, 960, 624);
        auto v = proc.snapshot();
        bar(v);
        drawScope(v);
        drawPanel(v);
        DeleteDC(source);
        source = nullptr;
        lastMeter = proc.hostMeter.load();
        dirty = false;
        lastParams = v;
        lastCursor = proc.cursor.load();
        if (browser) {
            box(160, 44, 640, 568, ink);
            box(164, 48, 632, 560, paper);
            for (int i = 0; i < 64; i++) {
                int x = 172 + 308 * (i / 32), y = 56 + 17 * (i % 32);
                if (i == preset)
                    box(x, y, 308, 17, ink);
                text(x, y, 308, 17, factory[i].name, 13, i == preset ? paper : ink, 1);
            }
        }
        BitBlt(out, 0, 0, 960, 624, dc, 0, 0, SRCCOPY);
        SelectObject(dc, original);
        DeleteObject(bmp);
        DeleteDC(dc);
        EndPaint(hwnd, &ps);
    }
    void edit(int i, double x) {
        x = clamp(x, 0., 1.);
        if (drag != i)
            proc.beginEdit(i);
        proc.setParamNormalized(i, x);
        proc.performEdit(i, x);
        if (drag != i)
            proc.endEdit(i);
    }
    void apply(const Values &v) {
        for (int i = 0; i < Count; i++)
            if (proc.getParamNormalized(i) != v[i])
                edit(i, v[i]);
    }
    void load(int i) {
        preset = (i + 64) % 64;
        saved = recipe(preset);
        apply(saved);
    }
    void file(bool save) {
        wchar_t path[MAX_PATH]{};
        OPENFILENAMEW o{};
        o.lStructSize = sizeof(o);
        o.hwndOwner = hwnd;
        o.lpstrFile = path;
        o.nMaxFile = MAX_PATH;
        o.lpstrFilter = L"Ringo preset\0*.ringo\0\0";
        o.lpstrDefExt = L"ringo";
        o.Flags = OFN_NOCHANGEDIR | (save ? OFN_OVERWRITEPROMPT : OFN_FILEMUSTEXIST);
        if (!(save ? GetSaveFileNameW(&o) : GetOpenFileNameW(&o)))
            return;
        auto f = _wfopen(path, save ? L"wb" : L"rb");
        if (!f)
            return;
        Values v = proc.snapshot();
        if (save) {
            if (fwrite(&v, sizeof v, 1, f) == 1)
                saved = v;
        } else if (fread(&v, sizeof v, 1, f) == 1 &&
                   std::all_of(v.begin(), v.end(), [](double x) { return x >= 0 && x <= 1; })) {
            saved = v;
            apply(v);
        }
        fclose(f);
    }
    int popup(HMENU m) {
        POINT pt;
        GetCursorPos(&pt);
        int id = TrackPopupMenu(m, TPM_RETURNCMD | TPM_NONOTIFY, pt.x, pt.y, 0, hwnd, nullptr);
        DestroyMenu(m);
        return id;
    }
    void signature(bool output) {
        auto v = proc.snapshot();
        int tag = output ? OutN : InN;
        auto root = CreatePopupMenu();
        for (int b = 0; b < 2; b++) {
            auto sub = CreatePopupMenu();
            for (int k = 1; k <= 32; k++)
                AppendMenuW(sub,
                            MF_STRING | (k == plain(v, tag + b) ? MF_CHECKED : 0) |
                                (k == 17 ? MF_MENUBREAK : 0),
                            k + b * 32, to_wstring(k).c_str());
            AppendMenuW(root, MF_POPUP, (UINT_PTR)sub, b ? L"Denominator" : L"Numerator");
        }
        auto mask = decode(v, 0, false).groups;
        int n = plain(v, OutN);
        if (output) {
            AppendMenuW(root, MF_STRING | (!mask ? MF_CHECKED : 0), 65, L"Auto grouping");
            AppendMenuW(root, MF_STRING, 66, L"Groups of three first");
            auto sub = CreatePopupMenu();
            if (!mask)
                mask = autoGroup(n);
            for (int i = 1; i < n; i++)
                AppendMenuW(sub, MF_STRING | (mask & (1u << i) ? MF_CHECKED : 0), 100 + i,
                            (L"Accent " + to_wstring(i + 1)).c_str());
            AppendMenuW(root, MF_POPUP, (UINT_PTR)sub, L"Custom group starts");
        }
        int id = popup(root);
        if (!id)
            return;
        if (id <= 64) {
            int index = tag + (id > 32);
            edit(index, normal(index, (id - 1) % 32 + 1));
            if (!output)
                edit(Sync, 0);
            if (index != OutN)
                return;
            mask = 0;
        } else if (id == 65)
            mask = 0;
        else if (id == 66) {
            mask = 1;
            for (int j = n % 2 ? 3 : 2; j < n; j += 2)
                mask |= 1u << j;
        } else
            mask ^= 1u << (id - 100);
        edit(GroupsLo, (mask & 65535) / 65535.);
        edit(GroupsHi, (mask >> 16) / 65535.);
    }
    int control(int x, int y) {
        if (y >= 104 && y < 136 && x >= 652 && x < 824)
            return Mix;
        if (y >= 436 && y < 580)
            for (int j = 0; j < 4; j++)
                if (x >= knobs[j] - 64 && x < knobs[j] + 64)
                    return (colour ? Colour : Swing) + j;
        return -1;
    }
    void click(int x, int y, bool reset) {
        SetFocus(hwnd);
        auto v = proc.snapshot();
        if (browser) {
            browser = false;
            if (x >= 172 && x < 788 && y >= 56 && y < 600)
                load((x - 172) / 308 * 32 + (y - 56) / 17);
            return;
        }
        if (y < 40) {
            int j = -1;
            for (int k = 0; k < 12; k++)
                if (x >= toolbar[k][0] && x < toolbar[k][1] && y >= 7 && y < 33)
                    j = k;
            switch (j) {
            case 0:
                load(preset - 1);
                break;
            case 1:
                load(preset + 1);
                break;
            case 2:
                browser = true;
                break;
            case 3:
                file(true);
                break;
            case 4:
                apply(saved);
                break;
            case 5:
            case 6:
                slots[bank] = v;
                bank = j - 5;
                apply(slots[bank]);
                break;
            case 7:
                clip = v;
                hasCopy = true;
                break;
            case 8:
                if (hasCopy)
                    apply(clip);
                break;
            case 9:
            case 10: {
                auto m = CreatePopupMenu();
                AppendMenuW(m, MF_STRING, 1, L"Open preset...");
                AppendMenuW(m, MF_STRING | (v[PrintClicks] >= .5 ? MF_CHECKED : 0), 2,
                            L"Include clicks in offline render");
                AppendMenuW(m, MF_STRING, 3, L"Reset to Init");
                AppendMenuW(m, MF_STRING | (v[Character] >= .5 ? MF_CHECKED : 0), 4, L"Character on");
                int t = popup(m);
                if (t == 1)
                    file(false);
                if (t == 2)
                    edit(PrintClicks, 1 - v[PrintClicks]);
                if (t == 3)
                    load(0);
                if (t == 4)
                    edit(Character, 1 - v[Character]);
                break;
            }
            case 11:
                edit(Bypass, 1 - v[Bypass]);
                break;
            }
            return;
        }
        int id = control(x, y);
        if (id >= 0) {
            focus = id;
            if (reset) {
                edit(id, defaults()[id]);
                return;
            }
            drag = id;
            proc.beginEdit(id);
            SetCapture(hwnd);
            baseY = y;
            initial = v[id];
            if (id == Mix)
                edit(id, (x - 680) / 128.);
        } else if (y >= 104 && y < 236 && x >= 134 && x < 826)
            view = (view + 1) % 3;
        else if (y >= 252 && y < 296) {
            if (x >= 60 && x < 108)
                edit(ClickIn, 1 - v[ClickIn]);
            if (x >= 852 && x < 900)
                edit(ClickOut, 1 - v[ClickOut]);
            for (int j = 0; j < 4; j++)
                if (x >= keys[j] - 8 && x < keys[j] + 164) {
                    if (j == 0) {
                        if (v[Lock] < .5) {
                            flashUntil = GetTickCount64() + 140;
                            edit(Seed, normal(Seed, (plain(v, Seed) + 7919) % 65536));
                            if (v[Variation] == 0)
                                edit(Variation, .25);
                        }
                    } else {
                        if (j == 1 && v[Evolve] >= .5 && v[Lock] < .5)
                            edit(Seed,
                                 normal(Seed, (plain(v, Seed) + 761u * proc.cycle.load()) & 65535u));
                        edit(Seed + j, 1 - v[Seed + j]);
                    }
                }
        } else if (y >= 328 && y < 416) {
            if (x >= 216 && x < 388 && y >= 344 && y < 400)
                signature(false);
            if (x >= 400 && x < 528 && y >= 344 && y < 400)
                edit(Fit, 1 - v[Fit]);
            if (x >= 540 && x < 712 && y >= 344 && y < 400)
                signature(true);
            if (x >= 748 && x < 920 && (y < 368 || y >= 376)) {
                if (y < 370)
                    colour = false;
                else if (x < 768 || colour)
                    edit(Character, 1 - v[Character]);
                else
                    colour = true;
            }
        }
    }
    void endDrag() {
        if (drag >= 0) {
            int id = drag;
            drag = -1;
            proc.endEdit(id);
        }
    }
    static LRESULT CALLBACK wnd(HWND w, UINT m, WPARAM a, LPARAM b) {
        auto *self = (Editor *)GetWindowLongPtrW(w, GWLP_USERDATA);
        if (!self)
            return DefWindowProcW(w, m, a, b);
        auto &e = *self;
        if (m == WM_LBUTTONDOWN || m == WM_LBUTTONDBLCLK || m == WM_KEYDOWN || m == WM_CAPTURECHANGED)
            e.dirty = true;
        int x = GET_X_LPARAM(b), y = GET_Y_LPARAM(b);
        switch (m) {
        case WM_PAINT:
            e.paint();
            return 0;
        case WM_TIMER:
            if (e.flashUntil && GetTickCount64() >= e.flashUntil) {
                e.flashUntil = 0;
                e.dirty = true;
            }
            if (e.dirty || e.lastMeter != e.proc.hostMeter.load() ||
                e.lastCursor != e.proc.cursor.load() || e.lastParams != e.proc.snapshot())
                InvalidateRect(w, nullptr, FALSE);
            return 0;
        case WM_LBUTTONDBLCLK:
        case WM_LBUTTONDOWN:
            e.click(x, y, m == WM_LBUTTONDBLCLK);
            return 0;
        case WM_CAPTURECHANGED:
            e.endDrag();
            return 0;
        case WM_LBUTTONUP:
            e.endDrag();
            if (GetCapture() == w)
                ReleaseCapture();
            return 0;
        case WM_MOUSEMOVE:
            if (e.drag >= 0)
                e.edit(e.drag, e.drag == Mix
                                   ? (x - 680) / 128.
                                   : e.initial + (e.baseY - y) / ((a & MK_SHIFT) ? 1500. : 150.));
            return 0;
        case WM_MOUSEWHEEL: {
            POINT p{x, y};
            ScreenToClient(w, &p);
            int id = e.control(p.x, p.y);
            if (id >= 0)
                e.edit(id, e.proc.getParamNormalized(id) + GET_WHEEL_DELTA_WPARAM(a) / 12000.);
            return 0;
        }
        case WM_KEYDOWN:
            if (e.browser) {
                if (a == VK_DOWN || a == VK_UP)
                    e.load(e.preset + (a == VK_DOWN ? 1 : -1));
                if (a == VK_ESCAPE || a == VK_RETURN)
                    e.browser = false;
            } else if (e.focus >= Swing && (a == VK_UP || a == VK_DOWN))
                e.edit(e.focus, e.proc.getParamNormalized(e.focus) + (a == VK_UP ? .01 : -.01));
            return 0;
        case WM_NCDESTROY:
            e.hwnd = nullptr;
            break;
        }
        return DefWindowProcW(w, m, a, b);
    }

  public:
    Editor(Plugin &p) : CPluginView(&face), proc(p) {
        proc.addRef();
        saved = defaults();
        auto current = proc.snapshot();
        for (int n = 0; n < 64; n++)
            if (recipe(n) == current) {
                saved = current;
                preset = n;
                break;
            }
        Gdiplus::GdiplusStartupInput startup;
        Gdiplus::GdiplusStartup(&gdip, &startup, nullptr);
        for (int i = 2; i <= 15; ++i) {
            auto r = FindResourceW(ghInst, MAKEINTRESOURCEW(i), RT_RCDATA);
            if (!r)
                continue;
            auto data = LockResource(LoadResource(ghInst, r));
            DWORD size = SizeofResource(ghInst, r), n = 0;
            if (i < 5) {
                fonts[i - 2] = AddFontMemResourceEx(data, size, nullptr, &n);
                continue;
            }
            auto stream = SHCreateMemStream((const BYTE *)data, size);
            if (!stream)
                continue;
            {
                Gdiplus::Bitmap image(stream);
                if (image.GetLastStatus() == Gdiplus::Ok)
                    image.GetHBITMAP(Gdiplus::Color(255, 0, 0, 0), &images[i]);
            }
            stream->Release();
        }
    }
    ~Editor() override {
        if (hwnd)
            removed();
        for (auto image : images)
            if (image)
                DeleteObject(image);
        if (gdip)
            Gdiplus::GdiplusShutdown(gdip);
        for (auto font : fonts)
            if (font)
                RemoveFontMemResourceEx(font);
        proc.release();
    }
    tresult PLUGIN_API isPlatformTypeSupported(FIDString t) override {
        return t && !strcmp(t, kPlatformTypeHWND) ? kResultTrue : kResultFalse;
    }
    tresult PLUGIN_API attached(void *parent, FIDString t) override {
        for (int i = 5; i <= 15; i++)
            if (!images[i])
                return kResultFalse;
        if (!parent || hwnd || isPlatformTypeSupported(t) != kResultTrue)
            return kResultFalse;
        WNDCLASSW wc{};
        wc.style = CS_DBLCLKS;
        wc.hInstance = ghInst;
        wc.lpfnWndProc = wnd;
        wc.lpszClassName = L"FourAudioRingo1";
        wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
        RegisterClassW(&wc);
        hwnd = CreateWindowW(wc.lpszClassName, L"Ringo", WS_CHILD | WS_VISIBLE, 0, 0, 960, 624,
                             (HWND)parent, nullptr, ghInst, nullptr);
        if (!hwnd)
            return kResultFalse;
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)this);
        SetTimer(hwnd, 1, 33, nullptr);
        return CPluginView::attached(parent, t);
    }
    tresult PLUGIN_API removed() override {
        endDrag();
        if (hwnd) {
            KillTimer(hwnd, 1);
            DestroyWindow(hwnd);
            hwnd = nullptr;
        }
        UnregisterClassW(L"FourAudioRingo1", ghInst);
        return CPluginView::removed();
    }
};
IPlugView *Plugin::createView(FIDString t) {
    return t && !strcmp(t, ViewType::kEditor) ? new Editor(*this) : nullptr;
}
} // namespace ringo
