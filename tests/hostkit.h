// Shared pieces of the Windows test host: one plug-in instance, a recording component handler, audio, real window
// pixels and the beta.4 checks. Included by tests/host.cpp only.
#pragma once
#include "pluginterfaces/vst/ivstmessage.h"
#include <algorithm>
#include <functional>
#include <map>
#include <memory>
#include <random>
#include <set>

using Factory = IPluginFactory *;
struct Module {
    HMODULE h = nullptr;
    Factory factory = nullptr;
    std::wstring path;
    bool load(const std::wstring &p) {
        path = p;
        h = LoadLibraryW(p.c_str());
        if (!h)
            return false;
        auto init = (bool (*)())GetProcAddress(h, "InitDll");
        auto get = (IPluginFactory * (*)()) GetProcAddress(h, "GetPluginFactory");
        return init && init() && get && (factory = get());
    }
};
// Counts what the plug-in tells the host. A gesture is begin, any number of performs, end.
struct Handler final : IComponentHandler, IComponentHandler2 {
    std::map<ParamID, int> open;
    std::map<ParamID, int> gestures;
    int performs = 0, stray = 0, groups = 0, dirty = 0;
    tresult PLUGIN_API beginEdit(ParamID id) override { return ++open[id] > 1 ? ++stray : 0, kResultOk; }
    tresult PLUGIN_API performEdit(ParamID id, ParamValue) override {
        ++performs;
        if (open[id] != 1)
            ++stray;
        return kResultOk;
    }
    tresult PLUGIN_API endEdit(ParamID id) override {
        if (--open[id] < 0)
            ++stray;
        ++gestures[id];
        return kResultOk;
    }
    tresult PLUGIN_API restartComponent(int32) override { return kResultOk; }
    tresult PLUGIN_API setDirty(TBool) override { return ++dirty, kResultOk; }
    tresult PLUGIN_API requestOpenEditor(FIDString) override { return kResultFalse; }
    tresult PLUGIN_API startGroupEdit() override { return ++groups, kResultOk; }
    tresult PLUGIN_API finishGroupEdit() override { return --groups, kResultOk; }
    tresult PLUGIN_API queryInterface(const TUID iid, void **o) override {
        if (FUnknownPrivate::iidEqual(iid, IComponentHandler::iid) || FUnknownPrivate::iidEqual(iid, FUnknown::iid))
            return *o = static_cast<IComponentHandler *>(this), kResultOk;
        if (FUnknownPrivate::iidEqual(iid, IComponentHandler2::iid))
            return *o = static_cast<IComponentHandler2 *>(this), kResultOk;
        return *o = nullptr, kNoInterface;
    }
    uint32 PLUGIN_API addRef() override { return 1; }
    uint32 PLUGIN_API release() override { return 1; }
    bool balanced() const {
        bool ok = stray == 0 && groups == 0;
        for (auto &[id, n] : open)
            ok &= n == 0;
        return ok;
    }
};
struct Instance {
    IComponent *c = nullptr;
    IAudioProcessor *a = nullptr;
    IEditController *k = nullptr;
    Handler handler;
    long at = 0; // samples processed
    double tempo = 139;
    bool play = true;
    std::mt19937 rng{7};
    bool make(Factory f, double rate = 48000, int block = 1024) {
        PClassInfo info{};
        if (f->getClassInfo(0, &info) || f->createInstance(info.cid, IComponent::iid, (void **)&c) || c->initialize(nullptr) ||
            c->queryInterface(IAudioProcessor::iid, (void **)&a) || c->queryInterface(IEditController::iid, (void **)&k))
            return false;
        k->setComponentHandler(&handler);
        ProcessSetup setup{kRealtime, kSample32, block, rate};
        SpeakerArrangement arr = SpeakerArr::kStereo;
        return !a->setBusArrangements(&arr, 1, &arr, 1) && !a->setupProcessing(setup) && !c->setActive(true) && !a->setProcessing(true);
    }
    void close() {
        a->setProcessing(false), c->setActive(false);
        k->setComponentHandler(nullptr);
        k->release(), a->release(), c->terminate(), c->release();
    }
    double get(int i) { return k->getParamNormalized(ParamID(i)); }
    void set(int i, double v) { k->setParamNormalized(ParamID(i), v); }
    static float drum(long n) {
        double t = (n % 12000) / 48000.;
        int k = int(n / 12000 % 8);
        return float(k % 4 == 0 || k == 5 ? .87 * sin(330 * t + 8 * (1 - exp(-110 * t))) * exp(-16 * t)
                     : k % 2 == 0         ? .51 * (sin(t * 1240) + .32 * cos(t * 8382)) * exp(-31 * t)
                                          : .22 * cos(t * 15830) * exp(-66 * t));
    }
    // Processes n frames; out receives the interleaved result when given. seconds: measured time of the callback.
    double block(int n, std::vector<float> *out = nullptr, ParameterChanges *changes = nullptr) {
        static thread_local float l[8192], r[8192];
        float *p[] = {l, r};
        for (int i = 0; i < n; ++i)
            l[i] = drum(at + i), r[i] = .8f * drum(at + i + 40);
        AudioBusBuffers bus{};
        bus.numChannels = 2, bus.channelBuffers32 = p;
        ProcessContext ctx{};
        ctx.state = (play ? ProcessContext::kPlaying : 0) | ProcessContext::kTempoValid | ProcessContext::kProjectTimeMusicValid |
                    ProcessContext::kTimeSigValid;
        ctx.tempo = tempo, ctx.sampleRate = 48000, ctx.timeSigNumerator = 4, ctx.timeSigDenominator = 4;
        ctx.projectTimeSamples = at, ctx.projectTimeMusic = double(at) * tempo / (60 * 48000.);
        ProcessData d;
        d.processContext = &ctx, d.numInputs = d.numOutputs = 1, d.inputs = d.outputs = &bus, d.numSamples = n;
        d.inputParameterChanges = changes;
        LARGE_INTEGER t0, t1, f;
        QueryPerformanceCounter(&t0);
        a->process(d);
        QueryPerformanceCounter(&t1), QueryPerformanceFrequency(&f);
        at += n;
        if (out)
            for (int i = 0; i < n; ++i)
                out->push_back(l[i]), out->push_back(r[i]);
        return double(t1.QuadPart - t0.QuadPart) / double(f.QuadPart);
    }
    std::vector<char> state() {
        MemoryStream s;
        c->getState(&s);
        return {s.getData(), s.getData() + s.getSize()};
    }
    tresult load(const std::vector<char> &b) {
        MemoryStream s;
        int32 n;
        s.write((void *)b.data(), int32(b.size()), &n);
        s.seek(0, IBStream::kIBSeekSet, nullptr);
        return c->setState(&s);
    }
};
struct Window {
    HWND parent = nullptr, child = nullptr;
    IPlugView *view = nullptr;
    IPlugViewContentScaleSupport *scaling = nullptr;
    double s = 1;
    bool open(Instance &i, double scale = 1) {
        s = scale;
        view = i.k->createView(ViewType::kEditor);
        parent = CreateWindowExW(WS_EX_TOOLWINDOW, L"STATIC", L"Test", WS_POPUP | WS_VISIBLE, 0, 0, int(std::lround(960 * s)),
                                 int(std::lround(624 * s)), nullptr, nullptr, GetModuleHandle(nullptr), nullptr);
        if (!view || !parent || view->queryInterface(IPlugViewContentScaleSupport::iid, (void **)&scaling))
            return false;
        scaling->setContentScaleFactor(float(s));
        if (view->attached(parent, kPlatformTypeHWND))
            return false;
        child = GetWindow(parent, GW_CHILD);
        pump();
        return child != nullptr;
    }
    void close() {
        scaling->release();
        view->removed(), view->release();
        DestroyWindow(parent);
    }
    LPARAM xy(double x, double y) const { return MAKELPARAM(int(x * s + s / 2), int(y * s + s / 2)); }
    void send(UINT m, WPARAM w, LPARAM l) { SendMessageW(child, m, w, l); }
    void click(double x, double y) { send(WM_LBUTTONDOWN, MK_LBUTTON, xy(x, y)), send(WM_LBUTTONUP, 0, xy(x, y)); }
    void twice(double x, double y) { click(x, y), send(WM_LBUTTONDBLCLK, MK_LBUTTON, xy(x, y)), send(WM_LBUTTONUP, 0, xy(x, y)); }
    void hover(double x, double y) { send(WM_MOUSEMOVE, 0, xy(x, y)); }
    void key(WPARAM k) {
        send(WM_KEYDOWN, k, 0);
        if (k == VK_SPACE)
            send(WM_CHAR, L' ', 0);
        send(WM_KEYUP, k, 0);
    }
    void type(const wchar_t *t) {
        for (; *t; ++t)
            send(WM_CHAR, *t, 0);
    }
    void tick() { send(WM_TIMER, 1, 0); }
    void update() { UpdateWindow(child); }
    // Pixels as the window shows them, not a print: the visible part of the client area.
    std::vector<uint32_t> pixels(RECT &seen) {
        HDC dc = GetDC(child);
        RECT cr;
        GetClientRect(child, &cr);
        GetClipBox(dc, &seen);
        IntersectRect(&seen, &seen, &cr);
        int w = seen.right - seen.left, h = seen.bottom - seen.top;
        std::vector<uint32_t> out;
        if (w > 0 && h > 0) {
            BITMAPINFO bi{};
            bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
            bi.bmiHeader.biWidth = w, bi.bmiHeader.biHeight = -h, bi.bmiHeader.biPlanes = 1, bi.bmiHeader.biBitCount = 32;
            void *bits = nullptr;
            auto bm = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
            auto mem = CreateCompatibleDC(dc);
            auto old = SelectObject(mem, bm);
            BitBlt(mem, 0, 0, w, h, dc, seen.left, seen.top, SRCCOPY);
            GdiFlush();
            out.assign((uint32_t *)bits, (uint32_t *)bits + size_t(w) * h);
            for (auto &p : out)
                p &= 0xFFFFFF;
            SelectObject(mem, old), DeleteObject(bm), DeleteDC(mem);
        }
        ReleaseDC(child, dc);
        return out;
    }
    void save(const char *path, const std::vector<uint32_t> &px, RECT r) {
        int w = r.right - r.left, h = r.bottom - r.top;
        if (auto out = fopen(path, "wb")) {
            BITMAPFILEHEADER fh{};
            BITMAPINFOHEADER ih{};
            ih.biSize = sizeof ih, ih.biWidth = w, ih.biHeight = -h, ih.biPlanes = 1, ih.biBitCount = 32;
            fh.bfType = 0x4D42, fh.bfOffBits = sizeof fh + sizeof ih, fh.bfSize = DWORD(fh.bfOffBits + px.size() * 4);
            fwrite(&fh, sizeof fh, 1, out), fwrite(&ih, sizeof ih, 1, out), fwrite(px.data(), 4, px.size(), out);
            fclose(out);
        }
    }
};
static size_t differ(const std::vector<uint32_t> &a, const std::vector<uint32_t> &b) {
    size_t n = a.size() != b.size() ? std::max(a.size(), b.size()) : 0;
    for (size_t i = 0; i < std::min(a.size(), b.size()); ++i)
        n += a[i] != b[i];
    return n;
}
constexpr UINT kProbeRebuild = WM_APP + 4, kProbeTime = WM_APP + 5; // src/Editor.cpp

// ------------------------------------------------------------------ T01: what the window really shows
// Works on any Ringo build: older ones simply ignore the rebuild message.
static int paintTest(Factory f, bool current, double onlyScale = 0) {
    int failures = 0;
    for (double s : {1., 1.25, 1.5, 1.75, 2.}) {
        if (onlyScale && s != onlyScale)
            continue;
        Instance in;
        Window w;
        CHECK(in.make(f));
        in.set(OutN, 4. / 31), in.set(Swing, .54), in.set(Chop, .3); // Five Alive's 5/4 at 139 BPM
        for (int i = 0; i < 400; ++i)
            in.block(512);
        CHECK(w.open(in, s));
        w.click(175, 20), w.click(175, 20); // Five Alive
        in.set(Chop, .55), in.set(OutN, 4. / 31), in.set(OutD, 3. / 31);
        for (int i = 0; i < 100; ++i)
            in.block(512);
        for (int i = 0; i < 30; ++i)
            w.tick();
        KillTimer(w.child, 1); // freeze: from here only this test asks for paints
        pump();
        RECT client, seen;
        GetClientRect(w.child, &client);
        std::mt19937 rng(11);
        size_t wrongPaints = 0, worst = 0, paints = 0, covered = 0;
        // Small screens show the large editors in parts.
        int sw = GetSystemMetrics(SM_CXSCREEN), sh = GetSystemMetrics(SM_CYSCREEN);
        std::vector<POINT> places = {{0, 0}};
        if (client.right > sw)
            places.push_back({sw - client.right, 0});
        if (client.bottom > sh)
            for (size_t i = 0, n = places.size(); i < n; ++i)
                places.push_back({places[i].x, sh - client.bottom});
        for (size_t q = 0; q < places.size(); ++q) {
            SetWindowPos(w.parent, HWND_TOPMOST, places[q].x, places[q].y, 0, 0, SWP_NOSIZE | SWP_NOACTIVATE);
            RedrawWindow(w.child, nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW);
            auto truth = w.pixels(seen);
            covered = std::max(covered, truth.size());
            auto attempt = [&](std::vector<RECT> rects) {
                HDC dc = GetDC(w.child);
                auto br = CreateSolidBrush(RGB(255, 0, 255));
                for (auto &r : rects) // spoil the pixels first, so a paint that does nothing also fails
                    FillRect(dc, &r, br);
                DeleteObject(br);
                ReleaseDC(w.child, dc);
                for (auto &r : rects)
                    InvalidateRect(w.child, &r, FALSE);
                w.update();
                RECT now;
                auto px = w.pixels(now);
                size_t d = differ(px, truth);
                ++paints;
                if (d) {
                    if (!wrongPaints) {
                        char name[64];
                        snprintf(name, sizeof name, "paint-wrong-%d.bmp", int(s * 100));
                        w.save(name, px, now);
                        printf("   first wrong paint: %zu pixels after invalidating", d);
                        for (auto &r : rects)
                            printf(" (%ld,%ld)-(%ld,%ld)", r.left, r.top, r.right, r.bottom);
                        puts("");
                    }
                    ++wrongPaints;
                    RedrawWindow(w.child, nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW);
                }
                worst = std::max(worst, d);
            };
            auto logical = [&](int l, int t, int r, int b) {
                return RECT{LONG(std::floor(l * s)) - 1, LONG(std::floor(t * s)) - 1, LONG(std::ceil(r * s)) + 1, LONG(std::ceil(b * s)) + 1};
            };
            attempt({logical(44, 78, 916, 312), logical(208, 344, 396, 400)}); // the beta.3 timer's pair
            attempt({logical(132, 104, 828, 236)});                            // the beta.3 hover rectangle
            int rounds = 1000 / int(places.size());
            for (int i = 0; i < rounds; ++i) {
                std::vector<RECT> r;
                for (int k = 1 + int(rng() % 3); k > 0; --k) {
                    LONG x = LONG(rng() % unsigned(client.right)), y = LONG(rng() % unsigned(client.bottom));
                    r.push_back({x, y, std::min(client.right, x + 1 + LONG(rng() % 500)), std::min(client.bottom, y + 1 + LONG(rng() % 300))});
                }
                attempt(r);
                if (!current && wrongPaints > 20)
                    break;
            }
        }
        printf("%3.0f%%: %zu clipped paints, %zu wrong, worst %zu pixels, %zu pixels compared each time\n", s * 100, paints, wrongPaints, worst, covered);
        failures += wrongPaints != 0;
        if (current) {
            // A frame refreshed piece by piece equals one rebuilt from nothing, whatever changed on the way.
            SetWindowPos(w.parent, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOSIZE | SWP_NOACTIVATE);
            size_t bad = 0, blank = 0;
            for (int i = 0; i < 120; ++i) {
                switch (rng() % 8) {
                case 0: w.hover(rng() % 960, rng() % 40); break;
                case 1: w.click(rng() % 2 ? 796 : 797, rng() % 2 ? 347 : 395); break; // banks
                case 2: w.click(120 + rng() % 60, 20); break;                          // previous, next
                case 3: w.click(841 - 40 * (rng() % 2), 20); break;                    // overflow, settings
                case 4: w.key(VK_ESCAPE); break;
                case 5: in.block(512); break;
                default: {
                    const int ids[] = {Swing, Chop, Variation, Gate, Mix, Character, Colour, Lock, Evolve, ClickIn, ClickOut, Bypass, Fit};
                    in.set(ids[rng() % std::size(ids)], (rng() % 11) / 10.);
                }
                }
                w.tick(), w.update();
                RECT r1, r2;
                auto a = w.pixels(r1);
                w.send(kProbeRebuild, 0, 0), w.update();
                auto b = w.pixels(r2);
                size_t d = differ(a, b);
                if (d && !bad)
                    printf("   incremental frame %d differs from a rebuilt one in %zu pixels\n", i, d);
                bad += d != 0;
                blank += std::count(a.begin(), a.end(), a[0]) == long(a.size());
            }
            printf("      120 changed frames: %zu differ from a full rebuild, %zu blank\n", bad, blank);
            failures += bad || blank;
            // While audio runs, everything that does not move stays put in every frame.
            w.key(VK_ESCAPE);
            if (in.get(Bypass) > .5)
                in.set(Bypass, 0);
            w.click(900, 612); // no target: only drops nothing
            w.tick(), w.update();
            RECT r;
            auto still = [&](const std::vector<uint32_t> &p, RECT q) {
                std::vector<uint32_t> o;
                int width = q.right - q.left;
                for (auto &b : {RECT{0, 40, 960, 78}, RECT{44, 400, 700, 428}, RECT{0, 586, 960, 624}, RECT{0, 78, 40, 586}})
                    for (LONG y = LONG(b.top * s) + 1; y < std::min(q.bottom, LONG(b.bottom * s) - 1); ++y)
                        for (LONG x = LONG(b.left * s); x < std::min(q.right, LONG(b.right * s)); ++x)
                            o.push_back(p[size_t(y) * width + x]);
                return o;
            };
            auto first = still(w.pixels(r), r);
            size_t moved = 0;
            for (int i = 0; i < 150; ++i) {
                in.block(1600);
                w.tick(), w.update();
                moved += differ(still(w.pixels(r), r), first) != 0;
            }
            printf("      150 frames while playing: %zu with a displaced panel\n", moved);
            failures += moved != 0;
        }
        char name[64];
        snprintf(name, sizeof name, "%s-screen-%d.bmp", current ? "beta4" : "beta3", int(s * 100));
        auto px = w.pixels(seen);
        w.save(name, px, seen);
        w.close();
        in.close();
    }
    puts(failures ? "PAINT FAILED" : "PAINT PASS");
    return failures ? 1 : 0;
}

// Reopen: the first frame of every new window is the same frame, whatever scale it opened at.
static int reopenTest(Factory f) {
    Instance in;
    CHECK(in.make(f));
    for (int i = 0; i < 100; ++i)
        in.block(512);
    std::vector<uint32_t> first;
    size_t bad = 0;
    for (int i = 0; i < 50; ++i) {
        Window v;
        CHECK(v.open(in, 1 + (i % 5) * .25));
        KillTimer(v.child, 1);
        v.scaling->setContentScaleFactor(1);
        v.send(WM_MOUSELEAVE, 0, 0); // the runner's own pointer may rest on a control of the larger window
        for (int j = 0; j < 60; ++j)
            v.tick();
        v.update();
        RECT q;
        auto p = v.pixels(q);
        if (first.empty())
            first = p;
        if (size_t d = differ(p, first)) {
            int x0 = 1 << 20, y0 = x0, x1 = -1, y1 = -1, width = q.right - q.left;
            for (int k = 0; k < int(std::min(p.size(), first.size())); ++k)
                if (p[size_t(k)] != first[size_t(k)])
                    x0 = std::min(x0, k % width), x1 = std::max(x1, k % width), y0 = std::min(y0, k / width), y1 = std::max(y1, k / width);
            if (bad++ < 6) {
                printf("   editor %d (opened at %d %%): %zu pixels in (%d,%d)-(%d,%d), rows", i, 100 + i % 5 * 25, d, x0, y0, x1, y1);
                for (int y = y0, shown = 0; y <= y1 && shown < 12; ++y) {
                    int n = 0;
                    for (int x = 0; x < width; ++x)
                        n += p[size_t(y) * width + x] != first[size_t(y) * width + x];
                    if (n)
                        printf(" %d:%d", y, n), ++shown;
                }
                v.send(kProbeRebuild, 0, 0), v.update();
                auto again = v.pixels(q);
                printf("; rebuilt from nothing: %zu from the first, %zu from this one; e.g.", differ(again, first), differ(again, p));
                for (size_t k = 0, shown = 0; k < p.size() && shown < 5; ++k)
                    if (p[k] != first[k] && ++shown)
                        printf(" %06x/%06x", p[k], first[k]);
                puts("");
            }
        }
        v.close();
    }
    printf("50 reopened editors: %zu show a different frame\n", bad);
    in.close();
    puts(bad || first.empty() ? "REOPEN FAILED" : "REOPEN PASS");
    return bad || first.empty() ? 1 : 0;
}

// ------------------------------------------------------------------ T03: every owned surface, by pointer and keyboard
static std::wstring presetFolder() {
    wchar_t *docs = nullptr;
    std::wstring out;
    if (SHGetKnownFolderPath(FOLDERID_Documents, 0, nullptr, &docs) == S_OK)
        out = std::wstring(docs) + L"\\4 Audio\\Ringo\\Presets";
    CoTaskMemFree(docs);
    return out;
}
static std::vector<unsigned char> readAll(const std::wstring &p) {
    std::vector<unsigned char> d(4096);
    auto f = _wfopen(p.c_str(), L"rb");
    if (!f)
        return {};
    d.resize(fread(d.data(), 1, d.size(), f));
    fclose(f);
    return d;
}
static void writeAll(const std::wstring &p, const void *d, size_t n) {
    if (auto f = _wfopen(p.c_str(), L"wb"))
        fwrite(d, 1, n, f), fclose(f);
}
static int menuTest(Factory f) {
    auto dir = presetFolder();
    CHECK(!dir.empty());
    SHCreateDirectoryExW(nullptr, dir.c_str(), nullptr);
    const std::wstring saved = dir + L"\\zz ringo test save.ringo", old1 = dir + L"\\zz ringo test v1.ringo",
                       old0 = dir + L"\\zz ringo test raw.ringo", big = dir + L"\\zz ringo test big.ringo",
                       bad2 = dir + L"\\zz ringo test bad.ringo";
    for (double s : {1., 1.25, 1.5, 1.75, 2.}) {
        Instance in;
        Window w;
        CHECK(in.make(f));
        for (int i = 0; i < 100; ++i)
            in.block(512);
        CHECK(w.open(in, s));
        auto tail = [&] {
            auto b = in.state();
            return std::string(b.end() - 4, b.end());
        };
        auto shot = [&](const char *what) {
            w.tick(), w.update();
            RECT r;
            char name[64];
            snprintf(name, sizeof name, "menu-%s-%d.bmp", what, int(s * 100));
            RedrawWindow(w.child, nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW);
            bmp(name, w.child, int(std::lround(960 * s)), int(std::lround(624 * s)));
            (void)r;
        };
        // Settings (right edge 819, rows from y = 45, 30 px each)
        auto settings = [&] { w.click(801, 20); };
        settings();
        w.hover(760, 60);
        shot("settings");
        w.click(760, 60);
        CHECK(in.get(PrintClicks) == 1);
        settings(), w.key(VK_DOWN), w.key(VK_RETURN);
        CHECK(in.get(PrintClicks) == 0);
        settings(), w.key(VK_END), w.key(VK_HOME), w.key(VK_SPACE);
        CHECK(in.get(PrintClicks) == 1);
        settings(), w.key(VK_DOWN), w.key(VK_ESCAPE);
        CHECK(in.get(PrintClicks) == 1);
        in.set(PrintClicks, 0);
        // An outside click is spent on closing, and so is the double-click that follows it.
        double seed = in.get(Seed), lock = in.get(Lock);
        settings(), w.twice(390, 274);
        CHECK(in.get(Lock) == lock && in.get(Seed) == seed);
        w.click(390, 274);
        CHECK(in.get(Lock) != lock);
        w.click(390, 274);
        // Wheel and right-click do nothing underneath an open surface.
        double gate = in.get(Gate);
        settings();
        POINT pt{int(736 * s), int(516 * s)};
        ClientToScreen(w.child, &pt);
        w.send(WM_MOUSEWHEEL, MAKEWPARAM(0, WHEEL_DELTA), MAKELPARAM(pt.x, pt.y));
        w.send(WM_RBUTTONUP, 0, w.xy(736, 516));
        CHECK(in.get(Gate) == gate);
        w.key(VK_ESCAPE);
        // Overflow: Reset to Init
        in.set(OutN, 6. / 31), in.set(Swing, .9);
        w.click(843, 20);
        w.hover(800, 90);
        shot("more");
        w.key(VK_TAB), w.key(VK_TAB), w.key(VK_RETURN);
        CHECK(std::abs(in.get(OutN) - 3. / 31) < 1e-9 && in.get(Swing) == .5);
        // Output signature: typed 8/12, invalid entry refused, 7/8 partitions, custom cells, cancel
        const double ox = 391, iy = 54; // picker origin for OUTPUT; INPUT opens at 67
        w.click(626, 372), w.type(L"8/12"), w.key(VK_RETURN);
        CHECK(std::abs(in.get(OutN) - 7. / 31) < 1e-9 && std::abs(in.get(OutD) - 11. / 31) < 1e-9);
        w.click(626, 372), w.type(L"8/99"), w.key(VK_RETURN);
        CHECK(std::abs(in.get(OutD) - 11. / 31) < 1e-9);
        shot("output-invalid");
        w.key(VK_ESCAPE);
        w.click(626, 372), w.click(ox + 57, iy + 78); // chip 7/8
        CHECK(std::abs(in.get(OutN) - 6. / 31) < 1e-9 && std::abs(in.get(OutD) - 7. / 31) < 1e-9);
        w.click(626, 372), w.click(ox + 16 + 74 + 35, iy + 243); // second partition, picker stays open
        int mask = int(std::lround(in.get(GroupsLo) * 65535));
        CHECK(mask != 0 && (mask & 1));
        shot("output");
        w.click(ox + 16 + 3 * 26 + 12, iy + 183); // toggle cell 4: staged only
        CHECK(int(std::lround(in.get(GroupsLo) * 65535)) == mask);
        w.key(VK_ESCAPE);
        CHECK(int(std::lround(in.get(GroupsLo) * 65535)) == mask);
        w.click(626, 372), w.click(ox + 16 + 3 * 26 + 12, iy + 183), w.key(VK_RETURN);
        CHECK(int(std::lround(in.get(GroupsLo) * 65535)) == (mask ^ 8));
        w.click(626, 372), w.click(ox + 145, iy + 119), w.click(ox + 470 - 131, iy + 267); // N+ then APPLY
        CHECK(std::abs(in.get(OutN) - 7. / 31) < 1e-9);
        // Everything in the picker is reachable with Tab and answers Return.
        w.click(626, 372), w.key(VK_TAB), w.key(VK_SPACE); // field -> N−
        w.key(VK_RETURN);                                  // N− again: 6/8 staged, nothing written
        w.key(VK_ESCAPE);
        CHECK(std::abs(in.get(OutN) - 7. / 31) < 1e-9);
        // Input signature
        w.click(300, 372);
        shot("input");
        w.click(67 + 16 + 60, iy + 159); // HOST SYNC
        CHECK(in.get(Sync) == 0);
        w.click(67 + 16 + 60, iy + 159);
        CHECK(in.get(Sync) == 1);
        w.type(L"3/4"), w.key(VK_RETURN);
        CHECK(in.get(Sync) == 0 && std::abs(in.get(InN) - 2. / 31) < 1e-9);
        // Browser: search, open by click, favourite, categories, Save As, Rename, Delete
        w.click(300, 20), w.type(L"seven st");
        shot("browser-search");
        w.click(300, 116);
        CHECK(std::abs(in.get(OutN) - 6. / 31) < 1e-9 && std::abs(in.get(OutD) - 7. / 31) < 1e-9);
        w.click(300, 20);
        shot("browser");
        w.click(100, 163), w.key(VK_DOWN), w.key(VK_UP), w.key(VK_ESCAPE);
        w.click(300, 20), w.click(199, 116), w.click(199, 116), w.key(VK_ESCAPE); // favourite on, off
        in.set(Gate, .75);
        DeleteFileW(saved.c_str());
        w.click(300, 20), w.click(640, 433), w.type(L"zz ringo test save");
        shot("save");
        w.key(VK_RETURN);
        auto file = readAll(saved);
        CHECK(file.size() == 209 && file[4] == 2 && file[208] == 1);
        w.click(797, 433); // DELETE asks first; Return alone is not a yes
        shot("delete");
        w.key(VK_RETURN);
        CHECK(!readAll(saved).empty());
        w.click(616, 288); // CANCEL
        CHECK(!readAll(saved).empty());
        w.click(797, 433), w.click(524, 288);
        CHECK(readAll(saved).empty());
        w.key(VK_ESCAPE);
        CHECK(in.handler.balanced());
        // One bypass gesture per click
        int before = in.handler.gestures[Bypass];
        w.click(900, 20);
        CHECK(in.handler.gestures[Bypass] == before + 1 && in.get(Bypass) == 1);
        w.click(900, 20);
        // Earlier preset files keep the beta.3 sound; upgrading is a choice and never touches the other slot.
        {
            uint32_t head[] = {0x504e4752, 1};
            double v[25];
            for (int i = 0; i < 25; ++i)
                v[i] = in.get(i);
            v[Character] = 1, v[Gate] = .5;
            std::vector<unsigned char> b(208);
            memcpy(b.data(), head, 8), memcpy(b.data() + 8, v, 200);
            writeAll(old1, b.data(), b.size());
            v[Gate] = .25;
            writeAll(old0, v, 200);
            b.resize(209), b[4] = 2, b[208] = 9;
            writeAll(bad2, b.data(), 209);
            b.resize(400), b[4] = 1;
            writeAll(big, b.data(), 400);
        }
        CHECK(tail() == std::string("\1\1\1\1", 4));
        auto pick = [&](const wchar_t *name) { w.click(300, 20), w.type(name), w.click(300, 116); };
        pick(L"test v1");
        CHECK(in.get(Gate) == .5 && tail() == std::string("\0\0\1\1", 4));
        w.tick(), w.update();
        settings();
        shot("settings-recalled");
        int dirty = in.handler.dirty;
        w.click(760, 150); // Sound: beta.4
        CHECK(tail() == std::string("\1\0\1\1", 4) && in.handler.dirty > dirty && in.get(Gate) == .5);
        w.click(505, 20); // Revert
        CHECK(tail() == std::string("\0\0\1\1", 4));
        w.click(639, 20), w.click(592, 20), w.click(698, 20); // copy A, go to B, paste
        CHECK(tail() == std::string("\0\0\0\1", 4));
        w.click(505, 20); // Revert B
        CHECK(tail() == std::string("\0\0\1\1", 4));
        w.click(559, 20); // back to A
        pick(L"test raw");
        CHECK(in.get(Gate) == .25 && tail() == std::string("\0\0\1\1", 4));
        pick(L"test big");
        CHECK(in.get(Gate) == .25);
        w.key(VK_ESCAPE), pick(L"test bad");
        CHECK(in.get(Gate) == .25);
        w.key(VK_ESCAPE), pick(L"warehouse"); // a factory preset always starts with the new sound
        CHECK(tail() == std::string("\1\1\1\1", 4));
        CHECK(in.handler.balanced());
        for (auto &p : {old1, old0, bad2, big})
            DeleteFileW(p.c_str());
        printf("%3.0f%%: menus, pickers, browser and dialogs by mouse and keyboard\n", s * 100);
        w.close(), in.close();
    }
    puts("MENUS PASS");
    return 0;
}

// ------------------------------------------------------------------ T02: the bar in every state
// tools/barcheck.py compares these captures with the kit's own reference page.
static int barTest(Factory f) {
    for (double s : {1., 1.25, 1.5, 1.75, 2.}) {
        Instance in;
        Window w;
        CHECK(in.make(f) && w.open(in, s));
        w.click(300, 20), w.type(L"seven st"), w.click(300, 116); // Seven Steps
        auto shot = [&](const char *what) {
            char name[64];
            snprintf(name, sizeof name, "bar-%s-%d.bmp", what, int(s * 100));
            w.tick(), w.update();
            bmp(name, w.child, int(std::lround(960 * s)), int(std::lround(40 * s)));
        };
        w.hover(500, 610);
        shot("a");
        w.hover(463, 20), shot("hover-save"), w.hover(500, 610);
        w.click(900, 20), shot("bypass"), w.click(900, 20);
        in.set(Gate, .5), shot("edited");
        w.click(505, 20), shot("a-again");
        w.click(592, 20), w.click(300, 20), w.type(L"seven st"), w.click(300, 116), shot("b");
        w.click(559, 20);
        w.hover(639, 20), w.send(WM_LBUTTONDOWN, MK_LBUTTON, w.xy(639, 20)), shot("pressed-copy");
        w.send(WM_LBUTTONUP, 0, w.xy(639, 20)), w.hover(500, 610), shot("copied");
        CHECK(in.handler.balanced());
        w.close(), in.close();
    }
    puts("BAR CAPTURED");
    return 0;
}

// ------------------------------------------------------------------ T09: state
static int stateTest(Factory f) {
    Instance in;
    CHECK(in.make(f));
    in.set(Gate, .4);
    auto full = in.state();
    CHECK(full.size() > 12 && !memcmp(full.data() + full.size() - 12, "R4RV\4\0\0\0\1\1\1\1", 12));
    auto same = [&](const char *codes, double gate) {
        auto b = in.state();
        return !memcmp(b.data() + b.size() - 4, codes, 4) && in.get(Gate) == gate;
    };
    std::vector<char> beta3(full.begin(), full.end() - 12), other = full;
    CHECK(in.load(beta3) == kResultOk && same("\0\0\0\0", .4)); // no tail: a beta.3 project
    CHECK(in.load(full) == kResultOk && same("\1\1\1\1", .4));
    in.set(Gate, .9);
    other[other.size() - 2] = 2;
    CHECK(in.load(other) != kResultOk && same("\1\1\1\1", .9)); // unknown revision
    other = full, other[other.size() - 8] = 5;
    CHECK(in.load(other) != kResultOk && same("\1\1\1\1", .9)); // wrong length
    for (int cut = 1; cut <= 8; ++cut) {
        other.assign(full.begin(), full.end() - cut);
        CHECK(in.load(other) != kResultOk && same("\1\1\1\1", .9)); // truncated tail
    }
    other = beta3, other.insert(other.end(), {'j', 'u', 'n', 'k', 1, 2, 3});
    CHECK(in.load(other) == kResultOk && same("\0\0\0\0", .4)); // trailing bytes of someone else
    other = full, other.push_back(7);
    CHECK(in.load(other) == kResultOk && same("\1\1\1\1", .4)); // more after a valid tail
    // Random damage never crashes and never leaves half a state behind.
    std::mt19937 rng(5);
    for (int i = 0; i < 3000; ++i) {
        CHECK(in.load(full) == kResultOk);
        in.set(Gate, .9);
        auto before = in.state();
        other = full;
        for (int k = 1 + int(rng() % 6); k > 0; --k)
            other[rng() % other.size()] = char(rng());
        if (rng() % 3 == 0)
            other.resize(rng() % other.size());
        if (in.load(other) != kResultOk)
            CHECK(in.state() == before);
        for (int j = 0; j < 25; ++j)
            CHECK(std::isfinite(in.get(j)) && in.get(j) >= 0 && in.get(j) <= 1);
        in.block(16);
    }
    in.close();
    puts("STATE PASS");
    return 0;
}
// A project saved by the real beta.3 binary, opened in this one: same samples, automation and clicks included.
static int compareTest(Factory oldF, Factory newF) {
    int failures = 0;
    for (int fixture = 0; fixture < 6; ++fixture) {
        Instance a, b;
        CHECK(a.make(oldF) && b.make(newF));
        std::mt19937 rng(100 + fixture);
        if (fixture) {
            const int ids[] = {OutN, OutD, Fit, Swing, Chop, Variation, Gate, Colour, Punch, Thickness, Clarity, Seed, Evolve, ClickIn, ClickOut};
            for (int id : ids)
                a.set(id, id == OutN || id == OutD ? double(2 + rng() % 14) / 31 : (rng() % 101) / 100.);
            a.set(Character, 1);
        }
        CHECK(b.load(a.state()) == kResultOk);
        a.a->setProcessing(false), a.a->setProcessing(true), b.a->setProcessing(false), b.a->setProcessing(true);
        std::vector<float> x, y;
        for (int i = 0; i < 700; ++i) {
            int n = 1 + int(rng() % 1024);
            if (fixture >= 3 && i % 23 == 0) {
                int id = fixture == 3 ? Swing : fixture == 4 ? Colour : Character;
                double v = (rng() % 5) / 4.;
                ParameterChanges ca(1), cb(1);
                int32 q;
                ca.addParameterData(ParamID(id), q)->addPoint(n / 2, v, q);
                cb.addParameterData(ParamID(id), q)->addPoint(n / 2, v, q);
                a.block(n, &x, &ca), b.block(n, &y, &cb);
            } else
                a.block(n, &x), b.block(n, &y);
        }
        size_t d = 0;
        double e = 0;
        for (size_t i = 0; i < x.size(); ++i)
            d += x[i] != y[i], e += double(x[i]) * x[i];
        printf("beta.3 project %d: %zu of %zu samples differ (level %.1f dBFS)\n", fixture, d, x.size(), 10 * std::log10(e / double(x.size()) + 1e-30));
        failures += d != 0;
        a.close(), b.close();
    }
    puts(failures ? "COMPARE FAILED" : "COMPARE PASS");
    return failures ? 1 : 0;
}

// ------------------------------------------------------------------ T10: cost
// Counts calls the plug-in module makes to allocators, locks and files while a callback runs.
static volatile long forbidden = 0;
static volatile DWORD audioThread = 0;
static bool inCallback() {
    if (audioThread && GetCurrentThreadId() == audioThread)
        return InterlockedIncrement(&forbidden), true;
    return false;
}
static void *(*realMalloc)(size_t);
static void *(*realCalloc)(size_t, size_t);
static void *(*realRealloc)(void *, size_t);
static void (*realFree)(void *);
static LPVOID(WINAPI *realHeapAlloc)(HANDLE, DWORD, SIZE_T);
static void(WINAPI *realEnter)(LPCRITICAL_SECTION);
static DWORD(WINAPI *realWait)(HANDLE, DWORD);
static HANDLE(WINAPI *realCreate)(LPCWSTR, DWORD, DWORD, LPSECURITY_ATTRIBUTES, DWORD, DWORD, HANDLE);
static void *hookMalloc(size_t n) { return inCallback(), realMalloc(n); }
static void *hookCalloc(size_t a, size_t b) { return inCallback(), realCalloc(a, b); }
static void *hookRealloc(void *p, size_t n) { return inCallback(), realRealloc(p, n); }
static void hookFree(void *p) { inCallback(), realFree(p); }
static LPVOID WINAPI hookHeapAlloc(HANDLE h, DWORD f, SIZE_T n) { return inCallback(), realHeapAlloc(h, f, n); }
static void WINAPI hookEnter(LPCRITICAL_SECTION c) { inCallback(), realEnter(c); }
static DWORD WINAPI hookWait(HANDLE h, DWORD ms) { return inCallback(), realWait(h, ms); }
static HANDLE WINAPI hookCreate(LPCWSTR a, DWORD b, DWORD c, LPSECURITY_ATTRIBUTES d, DWORD e, DWORD f, HANDLE g) {
    return inCallback(), realCreate(a, b, c, d, e, f, g);
}
static int hookImports(HMODULE m) {
    struct Hook {
        const char *name;
        void *to;
        void **real;
    } hooks[] = {{"malloc", (void *)hookMalloc, (void **)&realMalloc}, {"calloc", (void *)hookCalloc, (void **)&realCalloc},
                 {"realloc", (void *)hookRealloc, (void **)&realRealloc}, {"free", (void *)hookFree, (void **)&realFree},
                 {"HeapAlloc", (void *)hookHeapAlloc, (void **)&realHeapAlloc}, {"EnterCriticalSection", (void *)hookEnter, (void **)&realEnter},
                 {"WaitForSingleObject", (void *)hookWait, (void **)&realWait}, {"CreateFileW", (void *)hookCreate, (void **)&realCreate}};
    auto base = (BYTE *)m;
    auto nt = (IMAGE_NT_HEADERS *)(base + ((IMAGE_DOS_HEADER *)base)->e_lfanew);
    auto &dir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    int count = 0;
    for (auto d = (IMAGE_IMPORT_DESCRIPTOR *)(base + dir.VirtualAddress); d->Name; ++d) {
        auto names = (IMAGE_THUNK_DATA *)(base + (d->OriginalFirstThunk ? d->OriginalFirstThunk : d->FirstThunk));
        auto slots = (IMAGE_THUNK_DATA *)(base + d->FirstThunk);
        for (; names->u1.AddressOfData; ++names, ++slots) {
            if (IMAGE_SNAP_BY_ORDINAL(names->u1.Ordinal))
                continue;
            auto by = (IMAGE_IMPORT_BY_NAME *)(base + names->u1.AddressOfData);
            for (auto &h : hooks)
                if (!strcmp((char *)by->Name, h.name)) {
                    DWORD old;
                    *h.real = (void *)slots->u1.Function;
                    VirtualProtect(&slots->u1.Function, 8, PAGE_READWRITE, &old);
                    slots->u1.Function = (ULONGLONG)h.to;
                    VirtualProtect(&slots->u1.Function, 8, old, &old);
                    ++count;
                }
        }
    }
    return count;
}
static size_t memory() {
    PROCESS_MEMORY_COUNTERS_EX pm{};
    GetProcessMemoryInfo(GetCurrentProcess(), (PROCESS_MEMORY_COUNTERS *)&pm, sizeof pm);
    return pm.PrivateUsage;
}
static int benchTest(Module &m, bool current) {
    int hooked = hookImports(m.h);
    SetPriorityClass(GetCurrentProcess(), HIGH_PRIORITY_CLASS);
    auto stats = [](std::vector<double> &t, int block, const char *name) {
        std::sort(t.begin(), t.end());
        auto at = [&](double q) { return t[size_t(q * double(t.size() - 1))] * 1e6; };
        double budget = block / 48000. * 1e6;
        printf("%-34s %4d frames: median %7.1f  p99 %7.1f  p99.9 %7.1f  max %7.1f us = %5.1f %% of %.0f us at p99.9\n", name, block, at(.5), at(.99),
               at(.999), at(1), 100 * at(.999) / budget, budget);
        return at(.999) / budget;
    };
    auto worst = [](Instance &in) {
        in.set(OutN, 12. / 31), in.set(OutD, 15. / 31), in.set(Chop, 1), in.set(Swing, .9), in.set(Variation, 1), in.set(Character, 1);
        for (int id : {Colour, Punch, Thickness, Clarity, ClickIn, ClickOut, Evolve})
            in.set(id, 1);
        in.tempo = 245;
    };
    size_t m0 = memory();
    double target = 0;
    {
        std::vector<std::unique_ptr<Instance>> many;
        for (int i = 0; i < 8; ++i) {
            many.push_back(std::make_unique<Instance>());
            CHECK(many.back()->make(m.factory));
            worst(*many.back());
            many.back()->block(1024);
        }
        printf("Memory per instance without editor: %.1f MB\n", double(memory() - m0) / 8 / 1048576);
        auto &one = *many[0];
        for (int block : {64, 128, 256, 512}) {
            std::vector<double> t;
            for (int i = 0; i < 24 * 48000 / block; ++i)
                t.push_back(one.block(block));
            target = std::max(target, stats(t, block, "worst case, editor closed"));
        }
        std::vector<double> t;
        for (int i = 0; i < 8 * 48000 / 256; ++i) {
            double sum = 0;
            for (auto &p : many)
                sum += p->block(256);
            t.push_back(sum);
        }
        stats(t, 256, "eight instances in series");
        audioThread = GetCurrentThreadId();
        for (int i = 0; i < 3000; ++i) {
            ParameterChanges c(1); // built by the host, outside the plug-in's imports
            int32 q;
            c.addParameterData(ParamID(i % 21), q)->addPoint(7, (i % 97) / 96., q);
            one.block(1 + i % 512, nullptr, &c);
        }
        audioThread = 0;
        printf("Allocator, lock and file calls inside 3000 callbacks under automation: %ld (%d imports watched)\n", forbidden, hooked);
        CHECK(hooked > 0 && forbidden == 0);
        for (auto &p : many)
            p->close();
    }
    for (double s : {1., 1.5, 2.}) {
        Instance in;
        Window w;
        CHECK(in.make(m.factory));
        worst(in);
        CHECK(w.open(in, s));
        w.send(kProbeTime, 0, 1);
        std::vector<double> t, frame;
        size_t start = memory(), warm = 0;
        for (int i = 0; i < 420; ++i) {
            for (int k = 0; k < 25; ++k)
                t.push_back(in.block(64));
            LARGE_INTEGER a, b, f;
            QueryPerformanceCounter(&a);
            w.tick(), w.update();
            GdiFlush();
            QueryPerformanceCounter(&b), QueryPerformanceFrequency(&f);
            frame.push_back(double(b.QuadPart - a.QuadPart) / double(f.QuadPart));
            if (i == 60)
                warm = memory();
        }
        char name[64];
        snprintf(name, sizeof name, "worst case, editor open %.0f %%", s * 100);
        stats(t, 64, name);
        std::sort(frame.begin(), frame.end());
        double p99 = frame[size_t(.99 * double(frame.size() - 1))] * 1000;
        printf("Editor %3.0f %%: tick + paint median %.2f ms, p99 %.2f ms, max %.2f ms; memory growth over 360 frames %.2f MB\n", s * 100,
               frame[frame.size() / 2] * 1000, p99, frame.back() * 1000, (double(memory()) - double(warm)) / 1048576);
        if (current)
            CHECK(p99 < 33 && double(memory()) - double(warm) < 2 * 1048576);
        (void)start;
        if (current) { // every frame blurs the moving face behind the preset menu again
            w.click(300, 20), frame.clear();
            for (int i = 0; i < 150; ++i) {
                in.block(512);
                LARGE_INTEGER a, b, f;
                QueryPerformanceCounter(&a);
                w.tick(), w.update();
                GdiFlush();
                QueryPerformanceCounter(&b), QueryPerformanceFrequency(&f);
                frame.push_back(double(b.QuadPart - a.QuadPart) / double(f.QuadPart));
            }
            std::sort(frame.begin(), frame.end());
            printf("Preset menu open %3.0f %%: tick + paint median %.2f ms, p99 %.2f ms\n", s * 100, frame[75] * 1000, frame[147] * 1000);
            CHECK(frame[147] * 1000 < 33);
        }
        w.close(), in.close();
    }
    printf("p99.9 of one worst-case instance stays at or below %.1f %% of the buffer time (target 25 %%)\n", target * 100);
    puts("BENCH DONE");
    return 0;
}
