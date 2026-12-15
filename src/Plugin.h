#pragma once
#include "public.sdk/source/vst/vstsinglecomponenteffect.h"
#include "pluginterfaces/vst/ivstparameterchanges.h"
#include "pluginterfaces/vst/ivstprocesscontext.h"
#include "pluginterfaces/base/ibstream.h"
#include "Engine.h"
#include "Version.h"
#include <atomic>
#include <cstring>
#include <string>
namespace ringo {
using namespace Steinberg;
using namespace Steinberg::Vst;
// The 25 parameter IDs are frozen. Never reorder.
enum Id {
    InN,
    InD,
    OutN,
    OutD,
    Fit,
    Swing,
    Chop,
    Variation,
    Gate,
    Mix,
    Character,
    Colour,
    Punch,
    Thickness,
    Clarity,
    Seed,
    Lock,
    Evolve,
    Sync,
    ClickIn,
    ClickOut,
    Bypass,
    GroupsLo,
    GroupsHi,
    PrintClicks,
    Count
};
struct Spec {
    const TChar *label;
    int low, high;
    double initial;
    int steps;
    bool continuous; // interpolated between host points
};
constexpr Spec specs[] = {{STR16("Input numerator"), 1, 32, 4, 31, false},
                          {STR16("Input denominator"), 1, 32, 4, 31, false},
                          {STR16("Output numerator"), 1, 32, 4, 31, false},
                          {STR16("Output denominator"), 1, 32, 4, 31, false},
                          {STR16("Fit bar"), 0, 1, 0, 1, false},
                          {STR16("Swing"), -100, 100, 0, 0, true},
                          {STR16("Chop"), 0, 100, 0, 0, false},
                          {STR16("Variation"), 0, 100, 0, 0, true},
                          {STR16("Gate"), 0, 100, 100, 0, true},
                          {STR16("Mix"), 0, 100, 100, 0, true},
                          {STR16("Character"), 0, 1, 0, 1, false},
                          {STR16("Colour"), 0, 100, 25, 0, true},
                          {STR16("Punch"), 0, 100, 30, 0, true},
                          {STR16("Thickness"), 0, 100, 23, 0, true},
                          {STR16("Clarity"), 0, 100, 12, 0, true},
                          {STR16("Pattern seed"), 0, 65535, 1, 65535, false},
                          {STR16("Lock"), 0, 1, 0, 1, false},
                          {STR16("Evolve"), 0, 1, 0, 1, false},
                          {STR16("Sync"), 0, 1, 1, 1, false},
                          {STR16("Input click"), 0, 1, 0, 1, false},
                          {STR16("Output click"), 0, 1, 0, 1, false},
                          {STR16("Bypass"), 0, 1, 0, 1, false},
                          {STR16("Group mask 1"), 0, 65535, 0, 65535, false},
                          {STR16("Group mask 2"), 0, 65535, 0, 65535, false},
                          {STR16("Render clicks"), 0, 1, 0, 1, false}};
static_assert(std::size(specs) == Count);
using Values = std::array<double, Count>;
inline double normal(int i, double val) {
    return clamp((val - specs[i].low) / (specs[i].high - specs[i].low), 0., 1.);
}
inline int plain(const Values &v, int i) {
    return int(std::round(specs[i].low + v[i] * (specs[i].high - specs[i].low)));
}
inline Values defaults() {
    Values v{};
    for (int i = 0; i < Count; i++)
        v[i] = normal(i, specs[i].initial);
    return v;
}
inline bool validValues(const Values &v) {
    for (double x : v)
        if (!(std::isfinite(x) && x >= 0 && x <= 1))
            return false;
    return true;
}
// Chop: four canonical detents on the original continuous lane. Host 50% decodes as 2×.
inline double chopCanonical(int index) { return clamp(index, 0, 3) / 3.0; }
inline uint32_t groupMask(const Values &v) {
    return uint32_t(plain(v, GroupsLo)) | (uint32_t(plain(v, GroupsHi)) << 16);
}
inline Settings decode(const Values &v, int host, bool offline) {
    Settings p;
    p.in = {plain(v, InN), plain(v, InD)};
    p.out = {plain(v, OutN), plain(v, OutD)};
    if (host && v[Sync] >= .5)
        p.in = {host >> 8, host & 255};
    p.fit = v[Fit] >= .5;
    p.swing = float(v[Swing] * 2 - 1);
    if (std::abs(p.swing) < 1e-6f)
        p.swing = 0;
    p.chop = float(v[Chop]);
    p.variation = float(v[Variation]);
    p.gate = float(v[Gate]);
    p.mix = float(v[Mix]);
    p.character = v[Character] >= .5;
    p.colour = float(v[Colour]);
    p.punch = float(v[Punch]);
    p.body = float(v[Thickness]);
    p.clarity = float(v[Clarity]);
    p.seed = uint32_t(plain(v, Seed));
    p.locked = v[Lock] >= .5;
    p.evolve = v[Evolve] >= .5;
    p.groups = groupMask(v);
    bool listen = !offline || v[PrintClicks] >= .5;
    p.inputClick = listen && v[ClickIn] >= .5;
    p.outputClick = listen && v[ClickOut] >= .5;
    p.bypass = v[Bypass] >= .5;
    return p;
}
// Instance-owned A/B, clipboard and preset identity. Survives editor destruction.
struct Slot {
    Values values = defaults(), saved = defaults();
    int preset = 0;           // factory index, or −1 for a user or imported preset
    wchar_t name[64] = L"Init";
};
struct Session {
    Slot slot[2];
    int active = 0, bank = 0, view = 0;
    Values clip{};
    bool hasCopy = false;
};
// Coherent readback from the audio thread for the editor (relaxed atomics, no locks).
struct Live {
    std::atomic<int> inN{4}, inD{4}, outN{4}, outD{4}, pulse{0}, cell{0}, cells{4}, cuts{1}, planCount{0};
    std::atomic<int> eligible{0};
    std::atomic<uint32_t> groups{5}, seed{1};
    std::atomic<float> progress{0}, bpm{120}, barSeconds{2};
    std::atomic<bool> fit{false}, dense{false}, limited{false}, neutral{true}, oneSource{false};
    std::atomic<bool> hostMeter{false}, playing{false};
};
class Plugin final : public SingleComponentEffect {
    Engine dsp;
    Grid grid;
    double ppq = 0, loopOffset = 0, lastTempo = 120;
    int64 nextSamples = INT64_MIN;
    bool running = false;
    std::atomic<double> param[Count]{};
    Values timeline{}, seen{};
    int scopeCounter = 0;
    float maxIn = 0, maxOut = 0;
    bool mark = false;

  public:
    Session session;
    Live live;
    std::atomic<uint32_t> cycle{0};
    std::atomic<int> hostMeter{0};
    struct Trace {
        std::atomic<float> in{0}, out{0};
        std::atomic<bool> cut{false};
    };
    Trace scope[2048];
    std::atomic<unsigned> cursor{0};
    Values snapshot() const {
        Values v;
        for (int i = 0; i < Count; i++)
            v[i] = param[i].load(std::memory_order_relaxed);
        return v;
    }
    tresult PLUGIN_API initialize(FUnknown *ctx) override;
    tresult PLUGIN_API setupProcessing(ProcessSetup &s) override;
    tresult PLUGIN_API setBusArrangements(SpeakerArrangement *in, int32 ni, SpeakerArrangement *out,
                                          int32 no) override;
    uint32 PLUGIN_API getLatencySamples() override { return dsp.latency(); }
    uint32 PLUGIN_API getTailSamples() override {
        return uint32(12 * processSetup.sampleRate) + dsp.latency();
    }
    tresult PLUGIN_API setProcessing(TBool state) override {
        if (state) {
            dsp.reset();
            ppq = loopOffset = 0;
            nextSamples = INT64_MIN;
            running = false;
        }
        return kResultOk;
    }
    tresult PLUGIN_API setState(IBStream *stream) override;
    tresult PLUGIN_API getState(IBStream *stream) override;
    tresult PLUGIN_API setParamNormalized(ParamID i, ParamValue x) override {
        if (i >= Count || !std::isfinite(x))
            return kInvalidArgument;
        param[i] = clamp(x, 0., 1.);
        return EditControllerEx1::setParamNormalized(i, param[i]);
    }
    ParamValue PLUGIN_API getParamNormalized(ParamID i) override {
        return i < Count ? param[i].load() : 0.;
    }
    tresult PLUGIN_API process(ProcessData &data) override;
    IPlugView *PLUGIN_API createView(FIDString type) override;
    // Exposed for tests: the state blob's legacy part and versioned extension.
    static constexpr uint32 kMagic = 0x524e4701, kExtension = 0x524e4733; // "RNG\1", "RNG3"
};
} // namespace ringo
