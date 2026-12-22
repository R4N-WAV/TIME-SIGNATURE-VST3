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
#include <type_traits>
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
inline Settings decode(const Values &v, int host, bool offline, int revision = 1) {
    Settings p;
    p.revision = revision;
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
    // Sound revision: 0 = beta.3 Character and clicks, 1 = beta.4. Not a parameter, stored beside the values.
    int revision = 1, savedRevision = 1;
};
struct Session {
    Slot slot[2];
    int active = 0, bank = 0, view = 0;
    Values clip{};
    int clipRevision = 1;
    bool hasCopy = false;
};
// Coherent readback from the audio thread for the editor: one block's worth of facts, published together.
struct Live {
    int inN = 4, inD = 4, outN = 4, outD = 4, pulse = 0, cell = 0, cells = 4, cuts = 1;
    uint32_t groups = 5, seed = 1, cycle = 0, faults = 0;
    float progress = 0, bpm = 120, barSeconds = 2;
    uint32_t fit = 0, dense = 0, limited = 0, neutral = 1, hostMeter = 0, playing = 0, revision = 1;
    uint32_t cursor = 0; // trace position belonging to this block
};
// Sequence counter around plain words. The writer never waits; a reader that keeps losing the race keeps its
// previous snapshot instead of mixing two blocks.
template <class T> class Published {
    static_assert(std::is_trivially_copyable_v<T> && sizeof(T) % 4 == 0);
    std::atomic<uint32_t> sequence{0}, words[sizeof(T) / 4]{};

  public:
    void publish(const T &x) {
        uint32_t raw[sizeof(T) / 4];
        std::memcpy(raw, &x, sizeof x);
        uint32_t s = sequence.load(std::memory_order_relaxed);
        sequence.store(s + 1, std::memory_order_relaxed);
        std::atomic_thread_fence(std::memory_order_release);
        for (size_t i = 0; i < std::size(raw); ++i)
            words[i].store(raw[i], std::memory_order_relaxed);
        sequence.store(s + 2, std::memory_order_release);
    }
    bool read(T &out) const {
        for (int attempt = 0; attempt < 16; ++attempt) {
            uint32_t s = sequence.load(std::memory_order_acquire), raw[sizeof(T) / 4];
            if (s & 1)
                continue;
            for (size_t i = 0; i < std::size(raw); ++i)
                raw[i] = words[i].load(std::memory_order_relaxed);
            std::atomic_thread_fence(std::memory_order_acquire);
            if (sequence.load(std::memory_order_relaxed) == s) {
                std::memcpy(&out, raw, sizeof out);
                return true;
            }
        }
        return false;
    }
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
    Published<Live> live;
    std::atomic<int> revision{1}; // sound of the active slot
    std::atomic<int> hostMeter{0};
    struct Trace {
        std::atomic<float> in{0}, out{0};
        std::atomic<bool> cut{false};
    };
    // The editor shows at most 1992 points; twice that keeps the writer out of the part being copied.
    static constexpr unsigned kScope = 4096;
    Trace scope[kScope];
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
    static constexpr char kRevisionTag[4] = {'R', '4', 'R', 'V'};
};
} // namespace ringo
