#include "Plugin.h"
#include "public.sdk/source/main/pluginfactory.h"
#include "pluginterfaces/base/ustring.h"
#include <algorithm>
#include <cstdio>
#include <cwchar>
#include <xmmintrin.h>
namespace ringo {
// Host-facing text for the parameters whose plain number would mislead.
class Param final : public RangeParameter {
    int id;

  public:
    Param(int i, int flags)
        : RangeParameter(specs[i].label, i, specs[i].steps ? nullptr : STR16("%"), specs[i].low, specs[i].high,
                         specs[i].initial, specs[i].steps, flags),
          id(i) {}
    void toString(ParamValue v, String128 out) const override {
        const char16_t *word = nullptr;
        static const char16_t *chop[] = {u"1×", u"2×", u"4×", u"8×"};
        if (id == Chop)
            word = chop[chopIndex(float(v))];
        else if (id == Fit)
            word = v >= .5 ? u"Bar" : u"Tempo";
        else if (id == Character || id == Lock || id == Evolve || id == Sync || id == ClickIn || id == ClickOut ||
                 id == Bypass || id == PrintClicks)
            word = v >= .5 ? u"On" : u"Off";
        if (!word)
            return RangeParameter::toString(v, out);
        int k = 0;
        for (; word[k] && k < 127; ++k)
            out[k] = TChar(word[k]);
        out[k] = 0;
    }
    bool fromString(const TChar *s, ParamValue &v) const override {
        if (id == Chop) {
            int x = 0;
            for (const TChar *c = s; *c; ++c)
                if (*c >= '0' && *c <= '9')
                    x = x * 10 + (*c - '0');
            int index = x >= 8 ? 3 : x >= 4 ? 2 : x >= 2 ? 1 : 0;
            v = chopCanonical(index);
            return true;
        }
        return RangeParameter::fromString(s, v);
    }
};

tresult Plugin::initialize(FUnknown *ctx) {
    auto r = SingleComponentEffect::initialize(ctx);
    if (r != kResultOk)
        return r;
    addAudioInput(STR16("In"), SpeakerArr::kStereo);
    addAudioOutput(STR16("Out"), SpeakerArr::kStereo);
    processContextRequirements.needCycleMusic()
        .needTempo()
        .needProjectTimeMusic()
        .needBarPositionMusic()
        .needTimeSignature()
        .needTransportState();
    for (int i = 0; i < Count; ++i) {
        int flags = ParameterInfo::kCanAutomate;
        if (i == Bypass)
            flags |= ParameterInfo::kIsBypass;
        parameters.addParameter(new Param(i, flags));
        param[i] = normal(i, specs[i].initial);
    }
    timeline = seen = snapshot();
    live.publish(Live{});
    return kResultOk;
}
tresult Plugin::setupProcessing(ProcessSetup &s) {
    if (!(s.sampleRate >= 8000 && s.sampleRate <= 384000))
        return kInvalidArgument;
    auto r = SingleComponentEffect::setupProcessing(s);
    if (r == kResultOk)
        dsp.prepare(s.sampleRate);
    return r;
}
tresult Plugin::setBusArrangements(SpeakerArrangement *in, int32 ni, SpeakerArrangement *out, int32 no) {
    if (ni != 1 || no != 1 || !in || !out || *in != *out ||
        (*in != SpeakerArr::kStereo && *in != SpeakerArr::kMono))
        return kResultFalse;
    return SingleComponentEffect::setBusArrangements(in, ni, out, no);
}
// State: legacy magic + 25 doubles (read by every earlier build), then an optional versioned
// extension with the instance session (A/B slots, preset identity, names, view and bank), then the sound
// revisions: "R4RV", uint32 length 4, four bytes A current, A saved, B current, B saved (0 = beta.3, 1 = beta.4).
// Earlier builds stop reading before that tail. A project without it was made with the beta.3 sound.
namespace {
template <class T> bool put(IBStream *s, const T &x) {
    int32 n = 0;
    return s->write((void *)&x, sizeof(T), &n) == kResultOk && n == sizeof(T);
}
template <class T> bool get(IBStream *s, T &x) {
    int32 n = 0;
    return s->read(&x, sizeof(T), &n) == kResultOk && n == sizeof(T);
}
} // namespace
tresult Plugin::getState(IBStream *s) {
    if (!s)
        return kInvalidArgument;
    auto v = snapshot();
    uint32 id = kMagic, ext = kExtension, version = 1;
    if (!put(s, id) || !put(s, v))
        return kResultFalse;
    Session copy = session;
    copy.slot[copy.active].values = v;
    copy.slot[copy.active].revision = revision.load();
    if (!put(s, ext) || !put(s, version) || !put(s, copy.active) || !put(s, copy.bank) || !put(s, copy.view))
        return kResultFalse;
    for (auto &slot : copy.slot) {
        uint16_t name[64]{};
        for (int k = 0; k < 63 && slot.name[k]; ++k)
            name[k] = uint16_t(slot.name[k]);
        if (!put(s, slot.values) || !put(s, slot.saved) || !put(s, slot.preset) || !put(s, name))
            return kResultFalse;
    }
    uint32 length = 4;
    uint8 codes[] = {uint8(copy.slot[0].revision), uint8(copy.slot[0].savedRevision), uint8(copy.slot[1].revision),
                     uint8(copy.slot[1].savedRevision)};
    return put(s, kRevisionTag) && put(s, length) && put(s, codes) ? kResultOk : kResultFalse;
}
tresult Plugin::setState(IBStream *s) {
    if (!s)
        return kInvalidArgument;
    Values v;
    uint32 id = 0;
    if (!get(s, id) || id != kMagic || !get(s, v) || !validValues(v))
        return kResultFalse;
    // Optional extension. A truncated or invalid extension is ignored as a whole.
    Session next = session;
    uint32 ext = 0, version = 0;
    bool extended = false;
    if (get(s, ext) && ext == kExtension && get(s, version) && version == 1) {
        Session t;
        bool ok = get(s, t.active) && get(s, t.bank) && get(s, t.view) && t.active >= 0 && t.active < 2 &&
                  t.bank >= 0 && t.bank < 2 && t.view >= 0 && t.view < 3;
        for (auto &slot : t.slot) {
            uint16_t name[64]{};
            ok = ok && get(s, slot.values) && get(s, slot.saved) && get(s, slot.preset) && get(s, name) &&
                 validValues(slot.values) && validValues(slot.saved) && slot.preset >= -1 && slot.preset < 64;
            for (int k = 0; k < 64; ++k)
                slot.name[k] = wchar_t(name[k]);
            slot.name[63] = 0;
        }
        if (ok) {
            t.hasCopy = session.hasCopy, t.clip = session.clip, t.clipRevision = session.clipRevision;
            for (auto &slot : t.slot)
                slot.revision = slot.savedRevision = 0; // until the tail says otherwise
            char tag[4]{};
            if (get(s, tag) && std::memcmp(tag, kRevisionTag, 4) == 0) {
                uint32 length = 0;
                uint8 codes[4]{};
                if (!get(s, length) || length != 4 || !get(s, codes) || *std::max_element(codes, codes + 4) > 1)
                    return kResultFalse; // damaged: nothing has been changed yet
                t.slot[0].revision = codes[0], t.slot[0].savedRevision = codes[1];
                t.slot[1].revision = codes[2], t.slot[1].savedRevision = codes[3];
            }
            next = t, extended = true;
        }
    }
    if (!extended) {
        // Legacy project: keep identity unknown rather than guessing it.
        next.slot[next.active].values = v;
        next.slot[next.active].saved = v;
        next.slot[next.active].preset = -1;
        next.slot[next.active].revision = next.slot[next.active].savedRevision = 0;
        wcscpy(next.slot[next.active].name, L"Project");
    }
    next.slot[next.active].values = v;
    session = next;
    revision = next.slot[next.active].revision;
    for (int i = 0; i < Count; i++)
        param[i] = v[i];
    return kResultOk;
}
tresult Plugin::process(ProcessData &d) {
    auto *c = d.processContext;
    double rate = processSetup.sampleRate;
    double bpm = c && (c->state & ProcessContext::kTempoValid) && std::isfinite(c->tempo) && c->tempo > 0
                     ? clamp(c->tempo, 10., 999.)
                     : lastTempo;
    lastTempo = bpm;
    double step = bpm / (60 * rate);
    bool play = !c || (c->state & ProcessContext::kPlaying);
    if (d.numSamples > 0) {
        if (play && c && (c->state & ProcessContext::kProjectTimeMusicValid) && std::isfinite(c->projectTimeMusic) &&
            std::abs(c->projectTimeMusic) < 1e10) {
            // Unwrap verified host loops so the output cycle crosses DAW barlines.
            double target = c->projectTimeMusic + loopOffset;
            double length = (c->state & ProcessContext::kCycleValid) ? c->cycleEndMusic - c->cycleStartMusic : 0;
            if (running && (c->state & ProcessContext::kCycleValid) && (c->state & ProcessContext::kCycleActive) &&
                length > 0 && std::abs(ppq - target - length) < step * 4) {
                loopOffset += length;
                target += length;
            }
            // A contiguous sample counter means a tempo ramp, not a seek: re-anchor only.
            bool contiguous = running && nextSamples != INT64_MIN && c->projectTimeSamples == nextSamples;
            if (!running || (std::abs(ppq - target) > step * 4 && !contiguous)) {
                dsp.reset();
                loopOffset = 0;
                target = c->projectTimeMusic;
            }
            ppq = target;
            nextSamples = c->projectTimeSamples + d.numSamples;
        }
        running = play;
    }
    int host = 0;
    if (c && (c->state & ProcessContext::kTimeSigValid) && c->timeSigNumerator > 0 && c->timeSigNumerator <= 32 &&
        c->timeSigDenominator > 0 && c->timeSigDenominator <= 32)
        host = c->timeSigNumerator * 256 + c->timeSigDenominator;
    hostMeter.store(host, std::memory_order_relaxed);
    // Editor or setState writes since the last block, unless the host queue speaks for that ID.
    struct Lane {
        IParamValueQueue *q;
        int id, k, count;
        int32 fromOffset, toOffset;
        double from, to;
        bool open;
    };
    Lane lanes[Count];
    bool queued[Count]{};
    int count = 0;
    if (auto *list = d.inputParameterChanges) {
        for (int i = 0; i < std::min<int>(64, list->getParameterCount()); ++i) {
            auto *q = list->getParameterData(i);
            if (!q || q->getParameterId() >= Count || queued[q->getParameterId()] || count >= Count)
                continue;
            int id = int(q->getParameterId());
            queued[id] = true;
            lanes[count++] = {q, id, 0, q->getPointCount(), -1, -1, timeline[id], timeline[id], false};
        }
    }
    Values ui = snapshot();
    for (int i = 0; i < Count; ++i)
        if (!queued[i] && ui[i] != seen[i])
            timeline[i] = ui[i];
    bool valid = d.numInputs && d.numOutputs && d.inputs && d.outputs && d.numSamples > 0;
    int channels = valid ? d.inputs[0].numChannels : 0;
    if (valid && (channels < 1 || channels > 2 || channels != d.outputs[0].numChannels ||
                  d.symbolicSampleSize != kSample32 || !dsp.latency()))
        return kResultFalse;
    if (valid) {
        if (!d.inputs[0].channelBuffers32 || !d.outputs[0].channelBuffers32)
            return kResultFalse;
        for (int ch = 0; ch < channels; ch++)
            if (!d.inputs[0].channelBuffers32[ch] || !d.outputs[0].channelBuffers32[ch])
                return kResultFalse;
        d.outputs[0].silenceFlags = 0;
    }
    // Advance lane j to sample i: discrete points apply at their offset, continuous lanes
    // interpolate from the preceding point (implicitly the previous block's value at −1).
    auto advance = [&](Lane &l, int i, bool flush) {
        bool changed = false;
        for (;;) {
            if (!l.open) {
                if (l.k >= l.count)
                    break;
                int32 off;
                double val;
                if (l.q->getPoint(l.k, off, val) != kResultOk || !std::isfinite(val)) {
                    ++l.k;
                    continue;
                }
                l.toOffset = std::max(off, l.fromOffset), l.to = clamp(val, 0., 1.), l.open = true;
            }
            if (flush || l.toOffset <= i) {
                l.from = l.to, l.fromOffset = l.toOffset, l.open = false;
                ++l.k;
                continue;
            }
            break;
        }
        double value = l.from;
        if (l.open && specs[l.id].continuous && l.toOffset > l.fromOffset)
            value = l.from + (l.to - l.from) * double(i - l.fromOffset) / double(l.toOffset - l.fromOffset);
        if (value != timeline[l.id]) {
            timeline[l.id] = value;
            changed = true;
        }
        return changed;
    };
    auto saved = _mm_getcsr();
    _mm_setcsr(saved | 0x8040);
    bool offline = d.processMode == kOffline;
    int sound = revision.load(std::memory_order_relaxed);
    Settings p;
    auto refresh = [&] {
        p = decode(timeline, host, offline, sound);
        if (host && timeline[Sync] >= .5 && c && (c->state & ProcessContext::kBarPositionValid) &&
            std::isfinite(c->barPositionMusic)) {
            double I = p.in.beats();
            double a = c->barPositionMusic + loopOffset;
            p.anchor = a - std::floor(a / I) * I;
        }
        grid.update(p);
        if (!play)
            p.inputClick = p.outputClick = false;
    };
    if (!valid) {
        for (int j = 0; j < count; ++j)
            advance(lanes[j], 0, true);
        refresh();
    } else {
        refresh();
        auto **in = d.inputs[0].channelBuffers32;
        auto **out = d.outputs[0].channelBuffers32;
        int scopeStride = std::max(1, int(rate / 1800));
        for (int i = 0; i < d.numSamples; ++i) {
            bool changed = false;
            for (int j = 0; j < count; ++j)
                changed |= advance(lanes[j], i, false);
            if (changed)
                refresh();
            Frame x{in[0][i], in[channels - 1][i]};
            if (!std::isfinite(x.l) || !std::isfinite(x.r))
                x = {};
            auto y = dsp.process(x, p, grid, ppq, bpm);
            ppq += step;
            out[0][i] = y.l;
            out[channels - 1][i] = y.r;
            Frame dry = dsp.lastDry;
            float inPeak = std::abs(dry.l) >= std::abs(dry.r) ? dry.l : dry.r;
            if (std::abs(inPeak) > std::abs(maxIn))
                maxIn = inPeak;
            float outPeak = std::abs(y.l) >= std::abs(y.r) ? y.l : y.r;
            if (std::abs(outPeak) > std::abs(maxOut))
                maxOut = outPeak;
            mark |= dsp.cut;
            if (++scopeCounter >= scopeStride) {
                auto k = cursor.load(std::memory_order_relaxed);
                auto &point = scope[k % kScope];
                point.in.store(maxIn, std::memory_order_relaxed);
                point.out.store(maxOut, std::memory_order_relaxed);
                point.cut.store(mark, std::memory_order_relaxed);
                cursor.store(k + 1, std::memory_order_release);
                scopeCounter = 0;
                maxIn = maxOut = 0;
                mark = false;
            }
        }
        for (int j = 0; j < count; ++j)
            advance(lanes[j], d.numSamples, true);
    }
    for (int j = 0; j < count; ++j)
        param[lanes[j].id].store(timeline[lanes[j].id], std::memory_order_relaxed);
    seen = snapshot();
    Live now;
    now.inN = p.in.n, now.inD = p.in.d, now.outN = p.out.n, now.outD = p.out.d;
    now.fit = p.fit, now.neutral = grid.neutral;
    now.cells = grid.cells, now.cuts = grid.cuts, now.groups = grid.groups;
    now.bpm = float(bpm), now.barSeconds = float(grid.bar * 60 / bpm);
    now.progress = float(dsp.cyclePosition);
    now.pulse = clamp(int(dsp.cyclePosition * grid.n), 0, grid.n - 1);
    now.cell = dsp.current, now.seed = dsp.activeSeed, now.cycle = dsp.cycle, now.faults = dsp.faults;
    now.dense = dsp.dense, now.limited = dsp.limited;
    now.hostMeter = uint32_t(host), now.playing = play, now.revision = uint32_t(sound);
    now.cursor = cursor.load(std::memory_order_relaxed);
    live.publish(now);
    _mm_setcsr(saved);
    return kResultOk;
}
FUnknown *create(void *) { return static_cast<IComponent *>(new Plugin); }
} // namespace ringo
bool InitModule() { return true; }
bool DeinitModule() { return true; }
BEGIN_FACTORY("4 Audio", "", "", Steinberg::PFactoryInfo::kUnicode)
static const TUID cid = INLINE_UID(0x34417564, 0x52696E67, 0xB12A41F3, 0xAB5D1901);
static PClassInfo2 effect(cid, PClassInfo::kManyInstances, kVstAudioEffectClass, "Ringo", 0, "Fx|Tools", "4 Audio",
                          RINGO_VERSION, kVstVersionString);
gPluginFactory->registerClass(&effect, ringo::create);
END_FACTORY
