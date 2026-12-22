// Minimal VST3 host for Ringo on Windows: factory metadata, state, processing, automation and
// editor interaction, plus captures of the running editor. Usage:
//   host.exe [path\to\Ringo.vst3]                the full check (default: Ringo.vst3 beside the executable)
//   host.exe --paint|--reopen|--menus|--bar|--state|--bench [path]  one part of it
//   host.exe --paint-old path [scale]              the pixel test on an earlier build (beta.3 fails it: F01)
//   host.exe --compare beta3.vst3 beta4.vst3       a beta.3 project rendered by both binaries
#include "pluginterfaces/vst/ivstaudioprocessor.h"
#include "pluginterfaces/vst/ivsteditcontroller.h"
#include "pluginterfaces/vst/ivstprocesscontext.h"
#include "pluginterfaces/gui/iplugview.h"
#include "pluginterfaces/gui/iplugviewcontentscalesupport.h"
#include "public.sdk/source/common/memorystream.h"
#include "public.sdk/source/vst/hosting/parameterchanges.h"
#include "Version.h"
#include <windows.h>
#include <psapi.h> // before the Steinberg names: both define IConnectionPoint
#include <shlobj.h>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <vector>
#include <string>
#include <string_view>
using namespace Steinberg;
using namespace Steinberg::Vst;
#define CHECK(x)                                                                                        \
    do {                                                                                                \
        if (!(x)) {                                                                                     \
            printf("FAILED %d %s winerr=%lu\n", __LINE__, #x, GetLastError());                          \
            return 1;                                                                                   \
        }                                                                                               \
    } while (0)
enum { InN, InD, OutN, OutD, Fit, Swing, Chop, Variation, Gate, Mix, Character, Colour, Punch, Thickness, Clarity,
       Seed, Lock, Evolve, Sync, ClickIn, ClickOut, Bypass, GroupsLo, GroupsHi, PrintClicks };

static void bmp(const char *path, HWND w, int width, int height) {
    RedrawWindow(w, nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW);
    auto dc = GetDC(w);
    BITMAPINFO bi{};
    bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth = width;
    bi.bmiHeader.biHeight = -height;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    void *bits = nullptr;
    auto bm = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    auto mem = CreateCompatibleDC(dc);
    auto old = SelectObject(mem, bm);
    SendMessageW(w, WM_PRINTCLIENT, (WPARAM)mem, PRF_CLIENT); // renders off-screen parts too
    GdiFlush();
    if (auto out = fopen(path, "wb")) {
        BITMAPFILEHEADER fh{};
        fh.bfType = 0x4D42;
        fh.bfOffBits = sizeof(fh) + sizeof(BITMAPINFOHEADER);
        fh.bfSize = fh.bfOffBits + width * height * 4;
        fwrite(&fh, sizeof fh, 1, out);
        fwrite(&bi.bmiHeader, sizeof(BITMAPINFOHEADER), 1, out);
        fwrite(bits, 4, size_t(width) * height, out);
        fclose(out);
    }
    SelectObject(mem, old);
    DeleteObject(bm);
    DeleteDC(mem);
    ReleaseDC(w, dc);
}
static HMODULE ringo = nullptr;
static const char *stage = "start";
static LONG WINAPI crashed(EXCEPTION_POINTERS *e) {
    auto at = (uintptr_t)e->ExceptionRecord->ExceptionAddress;
    HMODULE mod = nullptr;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       (LPCWSTR)at, &mod);
    wchar_t name[MAX_PATH] = L"?";
    if (mod)
        GetModuleFileNameW(mod, name, MAX_PATH);
    printf("CRASH during '%s': code 0x%08lx at %ls+0x%llx (Ringo base %p)\n", stage, e->ExceptionRecord->ExceptionCode,
           name, (unsigned long long)(at - (uintptr_t)mod), (void *)ringo);
    fflush(stdout);
    return EXCEPTION_EXECUTE_HANDLER;
}
static void pump() {
    MSG msg;
    for (int count = 0; count < 64 && PeekMessage(&msg, nullptr, 0, 0, PM_REMOVE); ++count) {
        TranslateMessage(&msg);
        DispatchMessage(&msg);
    }
}
#include "hostkit.h"

int main(int argc, char **argv) {
    setbuf(stdout, nullptr);
    CoInitialize(nullptr);
    std::wstring path = L"Ringo.vst3";
    if (argc > 1) {
        path.assign(argv[1], argv[1] + strlen(argv[1]));
    }
    SetUnhandledExceptionFilter(crashed);
    if (argc > 1 && !strncmp(argv[1], "--", 2)) {
        std::string mode = argv[1];
        auto wide = [&](int i) { return i < argc ? std::wstring(argv[i], argv[i] + strlen(argv[i])) : std::wstring(L"Ringo.vst3"); };
        Module m, other;
        CHECK(m.load(wide(2)));
        ringo = m.h, stage = argv[1];
        if (mode == "--paint" || mode == "--paint-old")
            return paintTest(m.factory, mode == "--paint", argc > 3 ? atof(argv[3]) : 0);
        if (mode == "--reopen")
            return reopenTest(m.factory);
        if (mode == "--bar")
            return barTest(m.factory);
        if (mode == "--menus")
            return menuTest(m.factory);
        if (mode == "--state")
            return stateTest(m.factory);
        if (mode == "--bench" || mode == "--bench-old")
            return benchTest(m, mode == "--bench");
        if (mode == "--compare") {
            CHECK(other.load(wide(3)));
            return compareTest(m.factory, other.factory);
        }
        puts("unknown mode");
        return 2;
    }
    auto h = LoadLibraryW(path.c_str());
    CHECK(h);
    ringo = h;
    wchar_t loaded[MAX_PATH];
    GetModuleFileNameW(h, loaded, MAX_PATH);
    printf("Loaded %ls\n", loaded);
    {
        DWORD ignore = 0, size = GetFileVersionInfoSizeW(loaded, &ignore);
        CHECK(size);
        std::vector<char> info(size);
        CHECK(GetFileVersionInfoW(loaded, 0, size, info.data()));
        wchar_t *company = nullptr, *product = nullptr;
        UINT n = 0;
        CHECK(VerQueryValueW(info.data(), L"\\StringFileInfo\\040904B0\\CompanyName", (void **)&company, &n));
        CHECK(VerQueryValueW(info.data(), L"\\StringFileInfo\\040904B0\\ProductVersion", (void **)&product, &n));
        VS_FIXEDFILEINFO *fixed = nullptr;
        CHECK(VerQueryValueW(info.data(), L"\\", (void **)&fixed, &n));
        printf("PE CompanyName=%ls ProductVersion=%ls numeric=%lu.%lu.%lu.%lu\n", company, product,
               HIWORD(fixed->dwFileVersionMS), LOWORD(fixed->dwFileVersionMS), HIWORD(fixed->dwFileVersionLS),
               LOWORD(fixed->dwFileVersionLS));
        CHECK(std::wstring_view(company) == L"4 Audio" && std::wstring_view(product) == RINGO_VERSION_W);
        CHECK(fixed->dwFileVersionMS == 0x00010000 && fixed->dwFileVersionLS == 0x00000004);
    }
    auto init = (bool (*)())GetProcAddress(h, "InitDll");
    CHECK(init && init());
    auto get = (IPluginFactory * (*)()) GetProcAddress(h, "GetPluginFactory");
    CHECK(get);
    auto f = get();
    CHECK(f && f->countClasses() == 1);
    PClassInfo info{};
    CHECK(!f->getClassInfo(0, &info));
    PFactoryInfo factory{};
    CHECK(f->getFactoryInfo(&factory) == kResultOk);
    CHECK(std::string_view(factory.vendor) == "4 Audio");
    IPluginFactory3 *metadata = nullptr;
    CHECK(f->queryInterface(IPluginFactory3::iid, (void **)&metadata) == kResultOk);
    PClassInfo2 ascii{};
    PClassInfoW wide{};
    CHECK(metadata->getClassInfo2(0, &ascii) == kResultOk);
    CHECK(metadata->getClassInfoUnicode(0, &wide) == kResultOk);
    CHECK(std::string_view(ascii.vendor) == "4 Audio" && std::u16string_view(wide.vendor) == u"4 Audio");
    CHECK(std::string_view(ascii.name) == "Ringo" && std::u16string_view(wide.name) == u"Ringo");
    CHECK(std::string_view(ascii.version) == RINGO_VERSION && std::u16string_view(wide.version) == u"" RINGO_VERSION);
    CHECK(std::string_view(info.category) == kVstAudioEffectClass);
    CHECK(std::string_view(ascii.subCategories) == "Fx|Tools" && std::string_view(wide.subCategories) == "Fx|Tools");
    const TUID cid = INLINE_UID(0x34417564, 0x52696E67, 0xB12A41F3, 0xAB5D1901);
    CHECK(memcmp(info.cid, cid, 16) == 0 && memcmp(ascii.cid, cid, 16) == 0 && memcmp(wide.cid, cid, 16) == 0);
    printf("Factory: %s · %s · %s · %s · class ID unchanged\n", factory.vendor, ascii.name, ascii.version,
           ascii.subCategories);
    metadata->release();
    IComponent *c = nullptr;
    IAudioProcessor *a = nullptr;
    IEditController *controller = nullptr;
    CHECK(!f->createInstance(info.cid, IComponent::iid, (void **)&c));
    CHECK(!c->initialize(nullptr));
    CHECK(!c->queryInterface(IAudioProcessor::iid, (void **)&a));
    CHECK(!c->queryInterface(IEditController::iid, (void **)&controller));
    CHECK(controller->getParameterCount() == 25);
    {
        String128 s;
        CHECK(controller->getParamStringByValue(Chop, .5, s) == kResultOk && s[0] == u'2');
        CHECK(controller->getParamStringByValue(Fit, 1, s) == kResultOk && s[0] == u'B');
    }
    // State: current format round trip, legacy 204-byte blob, truncated and invalid rejected.
    MemoryStream state;
    CHECK(!c->getState(&state));
    controller->setParamNormalized(2, 6. / 31);
    state.seek(0, IBStream::kIBSeekSet, nullptr);
    CHECK(!c->setState(&state));
    CHECK(std::abs(controller->getParamNormalized(2) - 3. / 31) < 1e-10);
    {
        MemoryStream legacy;
        uint32 magic = 0x524e4701;
        double v[25];
        for (int i = 0; i < 25; ++i)
            v[i] = controller->getParamNormalized(ParamID(i));
        v[OutN] = 6. / 31, v[OutD] = 7. / 31;
        int32 n;
        legacy.write(&magic, 4, &n);
        legacy.write(v, sizeof v, &n);
        legacy.seek(0, IBStream::kIBSeekSet, nullptr);
        CHECK(!c->setState(&legacy));
        CHECK(std::abs(controller->getParamNormalized(OutN) - 6. / 31) < 1e-12);
        MemoryStream cut;
        cut.write(&magic, 4, &n);
        cut.write(v, 100, &n);
        cut.seek(0, IBStream::kIBSeekSet, nullptr);
        CHECK(c->setState(&cut) != kResultOk);
        CHECK(std::abs(controller->getParamNormalized(OutN) - 6. / 31) < 1e-12);
        MemoryStream bad;
        v[Mix] = 7;
        bad.write(&magic, 4, &n);
        bad.write(v, sizeof v, &n);
        bad.seek(0, IBStream::kIBSeekSet, nullptr);
        CHECK(c->setState(&bad) != kResultOk);
        state.seek(0, IBStream::kIBSeekSet, nullptr);
        CHECK(!c->setState(&state));
    }
    puts("State restored, legacy imported, truncated and invalid rejected");
    ProcessSetup setup{kRealtime, kSample32, 1024, 48000};
    CHECK(!a->setupProcessing(setup));
    CHECK(a->getLatencySamples() == 1152);
    for (int ch = 1; ch <= 2; ch++) {
        SpeakerArrangement arr = ch == 1 ? SpeakerArr::kMono : SpeakerArr::kStereo;
        CHECK(!a->setBusArrangements(&arr, 1, &arr, 1));
        CHECK(!c->setActive(true));
        CHECK(!a->setProcessing(true));
        float left[1024], right[1024];
        float *ptr[] = {left, right};
        AudioBusBuffers bus{};
        bus.numChannels = ch;
        bus.channelBuffers32 = ptr;
        ProcessContext ctx{};
        ctx.state = ProcessContext::kPlaying | ProcessContext::kProjectTimeMusicValid | ProcessContext::kTempoValid;
        ctx.tempo = 120;
        ctx.state |= ProcessContext::kCycleValid | ProcessContext::kCycleActive;
        ctx.cycleStartMusic = 0;
        ctx.cycleEndMusic = 1;
        ctx.sampleRate = 48000;
        ProcessData d;
        d.processContext = &ctx;
        d.numInputs = d.numOutputs = 1;
        d.inputs = d.outputs = &bus;
        int t = 0;
        double err = 0;
        auto signal = [](int i) { return i < 0 ? 0.f : float(.55 * sin(.033 * i) * exp(-.00025 * (i % 12000))); };
        for (int block = 0; block < 700; block++) {
            if (block == 80) {
                controller->setParamNormalized(2, 6. / 31);
                controller->setParamNormalized(3, 7. / 31);
            }
            d.numSamples = block % 3 == 0 ? 64 : block % 3 == 1 ? 513 : 1024;
            ctx.projectTimeMusic = (t % 24000) / 24000.;
            ctx.projectTimeSamples = t;
            for (int i = 0; i < d.numSamples; ++i) {
                left[i] = signal(t + i);
                right[i] = -left[i];
            }
            CHECK(!a->process(d));
            for (int i = 0; i < d.numSamples; ++i) {
                CHECK(std::isfinite(left[i]) && std::abs(left[i]) <= 1);
                if (ch == 2)
                    CHECK(left[i] == -right[i]);
                double delta = std::abs(left[i] - signal(t + i - 1152));
                if (block < 80)
                    CHECK(delta == 0);
                err += delta;
            }
            t += d.numSamples;
        }
        CHECK(err > 100);
        printf("%dch loop wrap, in-place neutral and 7/8 passed, difference %g\n", ch, err);
        CHECK(!a->setProcessing(false));
        CHECK(!c->setActive(false));
        state.seek(0, IBStream::kIBSeekSet, nullptr);
        CHECK(!c->setState(&state));
    }
    // Sample-accurate automation: a Mix ramp interpolates between points inside one block.
    {
        CHECK(!c->setActive(true));
        CHECK(!a->setProcessing(true));
        float l[512], r[512];
        float *p[] = {l, r};
        AudioBusBuffers bus{};
        bus.numChannels = 2;
        bus.channelBuffers32 = p;
        ProcessData d;
        d.numInputs = d.numOutputs = 1;
        d.inputs = d.outputs = &bus;
        d.numSamples = 512;
        ParameterChanges ch(2);
        int32 idx;
        auto *lane = ch.addParameterData(Swing, idx);
        CHECK(lane && !lane->addPoint(0, .5, idx) && !lane->addPoint(511, 1, idx));
        d.inputParameterChanges = &ch;
        for (int i = 0; i < 512; ++i)
            l[i] = r[i] = 0;
        CHECK(!a->process(d));
        CHECK(controller->getParamNormalized(Swing) == 1);
        CHECK(!a->setProcessing(false));
        CHECK(!c->setActive(false));
        state.seek(0, IBStream::kIBSeekSet, nullptr);
        CHECK(!c->setState(&state));
    }
    ParameterChanges changes(2);
    int32 index;
    auto *lane = changes.addParameterData(5, index);
    CHECK(lane && !lane->addPoint(0, .3, index) && !lane->addPoint(7, .6, index));
    ProcessData flush;
    flush.inputParameterChanges = &changes;
    CHECK(!a->process(flush));
    CHECK(controller->getParamNormalized(5) == .6);
    puts("Automation ramp and parameter flush passed");
    // ---------------------------------------------------------------- editor
    for (int i = 0; i < 100; ++i) { // open and close repeatedly
        auto *v = controller->createView(ViewType::kEditor);
        CHECK(v);
        HWND w = CreateWindowW(L"STATIC", L"Test", WS_POPUP, 0, 0, 960, 624, nullptr, nullptr, GetModuleHandle(nullptr), nullptr);
        CHECK(!v->attached(w, kPlatformTypeHWND));
        pump();
        CHECK(!v->removed());
        v->release();
        DestroyWindow(w);
    }
    puts("Editor opened and closed 100 times");
    auto *view = controller->createView(ViewType::kEditor);
    CHECK(view);
    ViewRect size;
    CHECK(!view->getSize(&size));
    CHECK(size.getWidth() == 960 && size.getHeight() == 624);
    HWND w = CreateWindowW(L"STATIC", L"Test", WS_POPUP | WS_VISIBLE, 0, 0, 1920, 1248, nullptr, nullptr,
                           GetModuleHandle(nullptr), nullptr);
    CHECK(w);
    CHECK(!view->attached(w, kPlatformTypeHWND));
    HWND child = GetWindow(w, GW_CHILD);
    CHECK(child);
    auto P = [&](int i) { return controller->getParamNormalized(ParamID(i)); };
    auto down = [&](int x, int y, WPARAM k = MK_LBUTTON) { SendMessageW(child, WM_LBUTTONDOWN, k, MAKELPARAM(x, y)); };
    auto up = [&](int x, int y) { SendMessageW(child, WM_LBUTTONUP, 0, MAKELPARAM(x, y)); };
    auto click = [&](int x, int y) {
        down(x, y);
        up(x, y);
    };
    auto move = [&](int x, int y, WPARAM k = MK_LBUTTON) { SendMessageW(child, WM_MOUSEMOVE, k, MAKELPARAM(x, y)); };
    auto key = [&](WPARAM k) { SendMessageW(child, WM_KEYDOWN, k, 0); };
    auto chars = [&](const wchar_t *s) {
        for (; *s; ++s)
            SendMessageW(child, WM_CHAR, *s, 0);
    };
    for (int i = 0; i < 64; ++i) {
        click(175, 20); // next preset
        for (int j = 0; j < 25; ++j)
            CHECK(P(j) >= 0 && P(j) <= 1);
    }
    puts("64 preset changes passed");
    click(175, 20);
    click(175, 20);
    click(175, 20);
    CHECK(std::abs(P(OutN) - 6. / 31) < 1e-8); // Three Steps (3/4) after the full lap: index 3 = Seven Steps
    // Back to Init through the previous key (four steps back from Seven Steps).
    for (int i = 0; i < 3; ++i)
        click(136, 20);
    CHECK(std::abs(P(OutN) - 3. / 31) < 1e-8 && P(Character) < .5);
    stage = "char in";
    puts("- char in");
    // One click on CHAR IN from the Rhythm bank switches Character on.
    double before[25];
    for (int j = 0; j < 25; ++j)
        before[j] = P(j);
    click(796, 395); // Character bank: selects knobs only
    for (int j = 0; j < 25; ++j)
        CHECK(P(j) == before[j]);
    click(796, 347); // back to Rhythm
    click(889, 371);
    CHECK(P(Character) > .5);
    click(889, 371);
    CHECK(P(Character) < .5);
    stage = "process then first paint";
    puts("- process then first paint");
    // Pumping the 7/8 audio would need the processor; values are enough for the editor.
    CHECK(!c->setActive(true));
    CHECK(!a->setProcessing(true));
    {
        float l[480], r[480];
        float *samples[] = {l, r};
        AudioBusBuffers bus{};
        bus.numChannels = 2;
        bus.channelBuffers32 = samples;
        ProcessContext ctx{};
        ctx.state = ProcessContext::kPlaying | ProcessContext::kTempoValid | ProcessContext::kProjectTimeMusicValid |
                    ProcessContext::kTimeSigValid;
        ctx.tempo = 120, ctx.sampleRate = 48000, ctx.timeSigNumerator = 4, ctx.timeSigDenominator = 4;
        ProcessData d;
        d.processContext = &ctx;
        d.numInputs = d.numOutputs = 1;
        d.inputs = d.outputs = &bus;
        d.numSamples = 480;
        controller->setParamNormalized(OutN, 6. / 31);
        controller->setParamNormalized(OutD, 7. / 31);
        for (int block = 0; block < 378; block++) {
            ctx.projectTimeMusic = block / 50.;
            ctx.projectTimeSamples = block * 480;
            for (int j = 0; j < 480; j++) {
                int n = block * 480 + j;
                double t = (n % 12000) / 48000.;
                int k = n / 12000 % 8;
                double hit = k % 4 == 0 || k == 5 ? .87 * sin(330 * t + 8 * (1 - exp(-110 * t))) * exp(-16 * t)
                             : k % 2 == 0         ? .51 * (sin(t * 1240) + .32 * cos(t * 8382)) * exp(-31 * t)
                                                  : .22 * cos(t * 15830) * exp(-66 * t);
                l[j] = r[j] = float(hit);
            }
            CHECK(!a->process(d));
        }
    }
    for (int i = 0; i < 12; i++) {
        pump();
        Sleep(30);
    }
    stage = "editor capture";
    puts("- editor capture");
    bmp("editor.bmp", child, 960, 624);
    // Bar
    stage = "bypass";
    puts("- bypass");
    click(900, 20);
    CHECK(P(Bypass) > .9);
    bmp("bypass.bmp", child, 960, 624);
    click(900, 20);
    CHECK(P(Bypass) < .1);
    stage = "rocker";
    puts("- rocker");
    // TEMPO / BAR rocker: right half selects BAR, left half TEMPO.
    click(492, 372);
    CHECK(P(Fit) > .9);
    click(436, 372);
    CHECK(P(Fit) < .1);
    click(492, 372);
    click(390, 274);
    CHECK(P(Lock) > .9);
    click(390, 274);
    click(742, 274);
    CHECK(P(Sync) < .1);
    click(742, 274);
    // Evolve from Variation 0 also raises Variation in the same gesture.
    CHECK(P(Variation) == 0);
    click(565, 274);
    CHECK(P(Evolve) > .9 && std::abs(P(Variation) - .25) < 1e-9);
    // Regenerate changes the seed.
    double seed = P(Seed);
    click(214, 274);
    CHECK(P(Seed) != seed);
    stage = "knobs";
    puts("- knobs");
    // Knobs: 250 px full travel on both axes, Shift fine, double-click reset, wheel.
    double sw = P(Swing);
    down(564, 516);
    move(564 + 25, 516);
    up(589, 516);
    double v0 = P(Variation);
    CHECK(std::abs(v0 - (.25 + .1)) < 1e-6);
    down(564, 516);
    move(564, 516 - 50);
    move(564, 516 - 50, MK_LBUTTON | MK_SHIFT);
    up(564, 466);
    CHECK(std::abs(P(Variation) - (v0 + .2)) < 1e-6);
    SendMessageW(child, WM_LBUTTONDBLCLK, MK_LBUTTON, MAKELPARAM(564, 516));
    up(564, 516);
    CHECK(P(Variation) == 0);
    // Swing detent: 10 px right from centre moves only 4 px worth.
    CHECK(std::abs(sw - .5) < 1e-9);
    down(220, 516);
    move(230, 516);
    up(230, 516);
    CHECK(std::abs(P(Swing) - (.5 + 4. / 250)) < 1e-6);
    // Chop: click steps 1× → 2× with a canonical value.
    double chop = P(Chop);
    click(392, 516);
    CHECK(std::abs(P(Chop) - 1. / 3) < 1e-9 && chop == 0);
    // Right-click never changes the parameter.
    double g = P(Gate);
    SendMessageW(child, WM_RBUTTONDOWN, MK_RBUTTON, MAKELPARAM(736, 516));
    SendMessageW(child, WM_RBUTTONUP, 0, MAKELPARAM(736, 516));
    CHECK(P(Gate) == g);
    // Keyboard on a focused knob: Gate − 10 %.
    click(736, 516);
    key(VK_NEXT);
    CHECK(std::abs(P(Gate) - .9) < 1e-9);
    // Typed entry: Return opens, "60" Return sets 60 %.
    key(VK_RETURN);
    chars(L"60");
    key(VK_RETURN);
    CHECK(std::abs(P(Gate) - .6) < 1e-9);
    stage = "picker";
    puts("- picker");
    // Meter picker: output common choice 7/8 in two clicks; Escape cancels without writes.
    click(626, 372);
    bmp("picker.bmp", child, 960, 624);
    double outn = P(OutN);
    key(VK_ESCAPE);
    CHECK(P(OutN) == outn);
    click(300, 372); // input picker
    bmp("picker-input.bmp", child, 960, 624);
    key(VK_ESCAPE);
    CHECK(P(Sync) > .9);
    click(626, 372);
    chars(L"8/12");
    key(VK_RETURN);
    CHECK(std::abs(P(OutN) - 7. / 31) < 1e-9 && std::abs(P(OutD) - 11. / 31) < 1e-9);
    click(300, 372);
    chars(L"32/32");
    key(VK_RETURN);
    CHECK(std::abs(P(InN) - 1) < 1e-9 && std::abs(P(InD) - 1) < 1e-9 && P(Sync) < .1);
    click(626, 372);
    // first row of common choices: 2/4 3/4 4/4 5/4 6/8; second row: 7/8 …
    RECT rc;
    GetClientRect(child, &rc);
    {
        int px = 626 - 235;
        click(px + 16 + 41, 54 + 36 + 30 + 12);
    }
    CHECK(std::abs(P(OutN) - 6. / 31) < 1e-9 && std::abs(P(OutD) - 7. / 31) < 1e-9);
    stage = "character";
    puts("- character");
    // Character bank with Character on.
    click(796, 395);
    click(889, 371);
    CHECK(P(Character) > .9);
    for (int i = 0; i < 12; i++) {
        pump();
        Sleep(30);
    }
    bmp("character.bmp", child, 960, 624);
    for (int i = 0; i < 4; i++) {
        double value = P(Colour + i);
        down(220 + 172 * i, 516);
        move(220 + 172 * i, 516 - 32);
        up(220 + 172 * i, 516 - 32);
        CHECK(P(Colour + i) > value);
    }
    click(796, 347);
    stage = "browser";
    puts("- browser");
    // Browser sheet
    click(300, 20);
    bmp("browser.bmp", child, 960, 624);
    key(VK_DOWN);
    key(VK_ESCAPE);
    stage = "scaling";
    puts("- scaling");
    // Host scaling
    IPlugViewContentScaleSupport *scaling = nullptr;
    CHECK(view->queryInterface(IPlugViewContentScaleSupport::iid, (void **)&scaling) == kResultOk);
    for (float s : {1.25f, 1.5f, 2.f}) {
        CHECK(scaling->setContentScaleFactor(s) == kResultTrue);
        CHECK(!view->getSize(&size));
        CHECK(size.getWidth() == int(std::lround(960 * s)));
        for (int i = 0; i < 6; i++) {
            pump();
            Sleep(20);
        }
        char name[32];
        snprintf(name, sizeof name, "editor-%d.bmp", int(s * 100));
        bmp(name, child, size.getWidth(), size.getHeight());
    }
    // A scaled click still lands on the bypass key (900, 20 logical).
    click(1800, 40);
    CHECK(P(Bypass) > .9);
    click(1800, 40);
    scaling->setContentScaleFactor(1);
    scaling->release();
    CHECK(!view->removed());
    view->release();
    DestroyWindow(w);
    puts("Editor and control changes passed");
    CHECK(!a->setProcessing(false));
    CHECK(!c->setActive(false));
    controller->release();
    a->release();
    c->terminate();
    c->release();
    f->release();
    auto exitDll = (bool (*)())GetProcAddress(h, "ExitDll");
    CHECK(exitDll && exitDll());
    FreeLibrary(h);
    CoUninitialize();
    puts("PASS");
}
