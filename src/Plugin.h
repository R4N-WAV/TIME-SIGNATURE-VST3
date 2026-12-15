#pragma once
#include "public.sdk/source/vst/vstsinglecomponenteffect.h"
#include "pluginterfaces/vst/ivstparameterchanges.h"
#include "pluginterfaces/vst/ivstprocesscontext.h"
#include "pluginterfaces/base/ibstream.h"
#include "Engine.h"
#include <atomic>
#include <cstring>
namespace ringo {
using namespace Steinberg;
using namespace Steinberg::Vst;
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
};
constexpr Spec specs[] = {{STR16("Input numerator"), 1, 32, 4, 31},
                          {STR16("Input denominator"), 1, 32, 4, 31},
                          {STR16("Output numerator"), 1, 32, 4, 31},
                          {STR16("Output denominator"), 1, 32, 4, 31},
                          {STR16("Fit bar"), 0, 1, 0, 1},
                          {STR16("Swing"), -100, 100, 0, 0},
                          {STR16("Chop"), 0, 100, 0, 0},
                          {STR16("Variation"), 0, 100, 0, 0},
                          {STR16("Gate"), 0, 100, 100, 0},
                          {STR16("Mix"), 0, 100, 100, 0},
                          {STR16("Character"), 0, 1, 0, 1},
                          {STR16("Colour"), 0, 100, 25, 0},
                          {STR16("Punch"), 0, 100, 30, 0},
                          {STR16("Thickness"), 0, 100, 23, 0},
                          {STR16("Clarity"), 0, 100, 12, 0},
                          {STR16("Pattern seed"), 0, 65535, 1, 65535},
                          {STR16("Lock"), 0, 1, 0, 1},
                          {STR16("Evolve"), 0, 1, 0, 1},
                          {STR16("Sync"), 0, 1, 1, 1},
                          {STR16("Input click"), 0, 1, 0, 1},
                          {STR16("Output click"), 0, 1, 0, 1},
                          {STR16("Bypass"), 0, 1, 0, 1},
                          {STR16("Group mask 1"), 0, 65535, 0, 65535},
                          {STR16("Group mask 2"), 0, 65535, 0, 65535},
                          {STR16("Render clicks"), 0, 1, 0, 1}};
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
inline Settings decode(const Values &v, int host, bool offline) {
    Settings p;
    p.in = {plain(v, InN), plain(v, InD)};
    p.out = {plain(v, OutN), plain(v, OutD)};
    if (host && v[Sync] >= .5)
        p.in = {host >> 8, host & 255};
    p.fit = v[Fit] >= .5;
    p.swing = v[Swing] * 2 - 1;
    p.chop = v[Chop];
    p.variation = v[Variation];
    p.gate = v[Gate];
    p.mix = v[Mix];
    p.character = v[Character] >= .5;
    p.colour = v[Colour];
    p.punch = v[Punch];
    p.body = v[Thickness];
    p.clarity = v[Clarity];
    p.seed = plain(v, Seed);
    p.locked = v[Lock] >= .5;
    p.evolve = v[Evolve] >= .5;
    p.groups = plain(v, GroupsLo) | (uint32_t(plain(v, GroupsHi)) << 16);
    bool listen = !offline || v[PrintClicks] >= .5;
    p.inputClick = listen && v[ClickIn] >= .5;
    p.outputClick = listen && v[ClickOut] >= .5;
    p.bypass = v[Bypass] >= .5;
    return p;
}
class Plugin final : public SingleComponentEffect {
    Engine dsp;
    double ppq = 0, loopOffset = 0;
    bool running = false;
    std::atomic<double> param[Count]{};
    int scopeCounter = 0;
    float maxIn = 0, maxOut = 0;
    bool mark = false;

  public:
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
};
} // namespace ringo
