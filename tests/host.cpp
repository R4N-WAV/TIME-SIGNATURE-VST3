#include "pluginterfaces/vst/ivstaudioprocessor.h"
#include "pluginterfaces/vst/ivsteditcontroller.h"
#include "pluginterfaces/vst/ivstprocesscontext.h"
#include "pluginterfaces/gui/iplugview.h"
#include "public.sdk/source/common/memorystream.h"
#include "public.sdk/source/vst/hosting/parameterchanges.h"
#include <windows.h>
#include <cmath>
#include <cstdio>
#include <vector>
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
int main() {
    setbuf(stdout, nullptr);
    CoInitialize(nullptr);
    auto h = LoadLibraryW(L"Ringo.vst3");
    CHECK(h);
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
    CHECK(std::string_view(info.category) == kVstAudioEffectClass);
    CHECK(std::string_view(ascii.subCategories) == "Fx|Tools" && std::string_view(wide.subCategories) == "Fx|Tools");
    metadata->release();
    printf("%s loaded\n", info.name);
    IComponent *c = nullptr;
    IAudioProcessor *a = nullptr;
    IEditController *controller = nullptr;
    CHECK(!f->createInstance(info.cid, IComponent::iid, (void **)&c));
    CHECK(!c->initialize(nullptr));
    CHECK(!c->queryInterface(IAudioProcessor::iid, (void **)&a));
    CHECK(!c->queryInterface(IEditController::iid, (void **)&controller));
    CHECK(controller->getParameterCount() == 25);
    MemoryStream state;
    CHECK(!c->getState(&state));
    controller->setParamNormalized(2, 6. / 31);
    state.seek(0, IBStream::kIBSeekSet, nullptr);
    CHECK(!c->setState(&state));
    CHECK(std::abs(controller->getParamNormalized(2) - 3. / 31) < 1e-10);
    puts("State restored");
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
        ctx.state = ProcessContext::kPlaying | ProcessContext::kProjectTimeMusicValid |
                    ProcessContext::kTempoValid;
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
        auto signal = [](int i) {
            return i < 0 ? 0.f : float(.55 * sin(.033 * i) * exp(-.00025 * (i % 12000)));
        };
        for (int block = 0; block < 700; block++) {
            if (block == 80) {
                controller->setParamNormalized(2, 6. / 31);
                controller->setParamNormalized(3, 7. / 31);
            }
            d.numSamples = block % 3 == 0 ? 64 : block % 3 == 1 ? 513 : 1024;
            ctx.projectTimeMusic = (t % 24000) / 24000.;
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
    ParameterChanges changes(2);
    int32 index;
    auto *lane = changes.addParameterData(5, index);
    CHECK(lane && !lane->addPoint(0, .3, index) && !lane->addPoint(7, .6, index));
    ProcessData flush;
    flush.inputParameterChanges = &changes;
    CHECK(!a->process(flush));
    CHECK(controller->getParamNormalized(5) == .6);
    puts("Parameter flush passed");
    auto *view = controller->createView(ViewType::kEditor);
    CHECK(view);
    ViewRect size;
    CHECK(!view->getSize(&size));
    HWND w = CreateWindowW(L"STATIC", L"Test", WS_POPUP | WS_VISIBLE, 0, 0, size.right, size.bottom,
                           nullptr, nullptr, GetModuleHandle(nullptr), nullptr);
    CHECK(w);
    CHECK(!view->attached(w, kPlatformTypeHWND));
    HWND child = GetWindow(w, GW_CHILD);
    CHECK(child);
    auto click = [&](int x, int y) {
        SendMessageW(child, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(x, y));
        SendMessageW(child, WM_LBUTTONUP, 0, MAKELPARAM(x, y));
    };
    for (int i = 0; i < 64; ++i) {
        click(164, 20);
        for (int j = 0; j < 25; ++j) {
            auto v = controller->getParamNormalized(j);
            CHECK(v >= 0 && v <= 1);
        }
    }
    puts("64 preset changes passed");
    click(164, 20);
    click(164, 20);
    click(164, 20);
    CHECK(std::abs(controller->getParamNormalized(2) - 6. / 31) < 1e-8);
    // Exercise the actual VST3 DSP with a one-bar percussion signal at 120 BPM.
    CHECK(!c->setActive(true));
    CHECK(!a->setProcessing(true));
    {
        float l[480], r[480];
        float *samples[] = {l, r};
        AudioBusBuffers bus{};
        bus.numChannels = 2;
        bus.channelBuffers32 = samples;
        ProcessContext ctx{};
        ctx.state = ProcessContext::kPlaying | ProcessContext::kTempoValid |
                    ProcessContext::kProjectTimeMusicValid;
        ctx.tempo = 120;
        ctx.sampleRate = 48000;
        ProcessData d;
        d.processContext = &ctx;
        d.numInputs = d.numOutputs = 1;
        d.inputs = d.outputs = &bus;
        d.numSamples = 480;
        for (int block = 0; block < 378; block++) {
            ctx.projectTimeMusic = block / 50.;
            for (int j = 0; j < 480; j++) {
                int n = block * 480 + j;
                double t = (n % 12000) / 48000.;
                int k = n / 12000 % 8;
                double hit = k % 4 == 0 || k == 5
                                 ? .87 * sin(330 * t + 8 * (1 - exp(-110 * t))) * exp(-16 * t)
                             : k % 2 == 0 ? .51 * (sin(t * 1240) + .32 * cos(t * 8382)) * exp(-31 * t)
                                          : .22 * cos(t * 15830) * exp(-66 * t);
                l[j] = r[j] = float(hit);
            }
            CHECK(!a->process(d));
        }
    }
    CHECK(!a->setProcessing(false));
    CHECK(!c->setActive(false));
    for (int i = 0; i < 12; i++) {
        MSG msg;
        for (int count = 0; count < 32 && PeekMessage(&msg, nullptr, 0, 0, PM_REMOVE); ++count) {
            TranslateMessage(&msg);
            DispatchMessage(&msg);
        }
        Sleep(30);
    }
    auto capture = [&](const char *path) {
        RedrawWindow(child, nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW);
        auto dc = GetDC(child);
        BITMAPINFO bi{};
        bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        bi.bmiHeader.biWidth = 960;
        bi.bmiHeader.biHeight = -624;
        bi.bmiHeader.biPlanes = 1;
        bi.bmiHeader.biBitCount = 32;
        void *bits = nullptr;
        auto bm = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
        auto mem = CreateCompatibleDC(dc);
        auto old = SelectObject(mem, bm);
        BitBlt(mem, 0, 0, 960, 624, dc, 0, 0, SRCCOPY);
        GdiFlush();
        auto out = fopen(path, "wb");
        fwrite(bits, 4, 960 * 624, out);
        fclose(out);
        SelectObject(mem, old);
        DeleteObject(bm);
        DeleteDC(mem);
        ReleaseDC(child, dc);
    };
    capture("editor.bgra");
    click(900, 20);
    CHECK(controller->getParamNormalized(21) > .9);
    click(900, 20);
    CHECK(controller->getParamNormalized(21) < .1);
    click(456, 367);
    CHECK(controller->getParamNormalized(4) > .9);
    click(390, 272);
    CHECK(controller->getParamNormalized(16) > .9);
    click(565, 272);
    CHECK(controller->getParamNormalized(17) > .9);
    click(760, 272);
    CHECK(controller->getParamNormalized(18) < .1);
    auto drag = [&](int x, int y, int end) {
        SendMessageW(child, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(x, y));
        SendMessageW(child, WM_MOUSEMOVE, MK_LBUTTON, MAKELPARAM(x, end));
        SendMessageW(child, WM_LBUTTONUP, 0, MAKELPARAM(x, end));
    };
    for (int i = 0; i < 4; i++)
        drag(220 + 172 * i, 496, i == 3 ? 555 : 440);
    CHECK(controller->getParamNormalized(5) > .8 && controller->getParamNormalized(6) > .3 &&
          controller->getParamNormalized(7) > .3 && controller->getParamNormalized(8) < .7);
    click(820, 390);
    click(820, 390);
    CHECK(controller->getParamNormalized(10) > .9);
    click(88, 276);
    CHECK(controller->getParamNormalized(19) > .9);
    capture("character.bgra");
    for (int i = 0; i < 4; i++) {
        auto value = controller->getParamNormalized(11 + i);
        drag(220 + 172 * i, 496, 464);
        CHECK(controller->getParamNormalized(11 + i) > value);
    }
    CHECK(!view->removed());
    view->release();
    DestroyWindow(w);
    puts("Editor and control changes passed");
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
