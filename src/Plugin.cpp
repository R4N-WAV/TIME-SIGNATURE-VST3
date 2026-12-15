#include "Plugin.h"
#include "public.sdk/source/main/pluginfactory.h"
#include <xmmintrin.h>
namespace ringo {
tresult Plugin::initialize(FUnknown *ctx) {
    auto r = SingleComponentEffect::initialize(ctx);
    if (r != kResultOk)
        return r;
    addAudioInput(STR16("In"), SpeakerArr::kStereo);
    addAudioOutput(STR16("Out"), SpeakerArr::kStereo);
    processContextRequirements.needCycleMusic().needTempo()
        .needProjectTimeMusic()
        .needTimeSignature()
        .needTransportState();
    for (int i = 0; i < Count; ++i) {
        auto s = specs[i];
        int flags = ParameterInfo::kCanAutomate;
        if (i == Bypass)
            flags |= ParameterInfo::kIsBypass;
        parameters.addParameter(new RangeParameter(s.label, i, s.steps ? nullptr : STR16("%"), s.low,
                                                   s.high, s.initial, s.steps, flags));
        param[i] = normal(i, s.initial);
    }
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
tresult Plugin::getState(IBStream *s) {
    if (!s)
        return kInvalidArgument;
    auto v = snapshot();
    uint32 id = 0x524e4701;
    int32 n = 0;
    if (s->write(&id, 4, &n) != kResultOk || n != 4)
        return kResultFalse;
    return s->write(v.data(), sizeof(v), &n) == kResultOk && n == sizeof(v) ? kResultOk : kResultFalse;
}
tresult Plugin::setState(IBStream *s) {
    if (!s)
        return kInvalidArgument;
    Values v;
    uint32 id = 0;
    int32 n = 0;
    if (s->read(&id, 4, &n) != kResultOk || n != 4 || id != 0x524e4701)
        return kResultFalse;
    if (s->read(v.data(), sizeof(v), &n) != kResultOk || n != sizeof(v))
        return kResultFalse;
    for (auto x : v)
        if (!(x >= 0 && x <= 1))
            return kResultFalse;
    for (int i = 0; i < Count; i++)
        param[i] = v[i];
    return kResultOk;
}
tresult Plugin::process(ProcessData &d) {
    auto *c = d.processContext;
    double rate = processSetup.sampleRate;
    double bpm = c && (c->state & ProcessContext::kTempoValid) && std::isfinite(c->tempo)
                     ? clamp(c->tempo, 10., 999.)
                     : 120.;
    double step = bpm / (60 * rate);
    bool play = !c || (c->state & ProcessContext::kPlaying);
    if (d.numSamples > 0) {
        if (play && c && (c->state & ProcessContext::kProjectTimeMusicValid) &&
            std::abs(c->projectTimeMusic) < 1e10) {
            // Unwrap host loops to let the output cycle cross a DAW barline.
            // Seeking elsewhere invalidates the sample history.
            double target = c->projectTimeMusic + loopOffset;
            double length = (c->state & ProcessContext::kCycleValid) ? c->cycleEndMusic - c->cycleStartMusic : 0;
            if (running && (c->state & ProcessContext::kCycleValid) &&
                (c->state & ProcessContext::kCycleActive) && length > 0 &&
                std::abs(ppq - target - length) < step * 4) {
                loopOffset += length;
                target += length;
            }
            if (!running || std::abs(ppq - target) > step * 4) {
                dsp.reset();
                loopOffset = 0;
                target = c->projectTimeMusic;
            }
            ppq = target;
        }
        running = play;
    }
    int host = 0;
    if (c && (c->state & ProcessContext::kTimeSigValid) && c->timeSigNumerator > 0 &&
        c->timeSigNumerator <= 32 && c->timeSigDenominator > 0 && c->timeSigDenominator <= 32)
        host = c->timeSigNumerator * 256 + c->timeSigDenominator;
    hostMeter.store(host, std::memory_order_relaxed);
    Values v = snapshot();
    struct Lane {
        IParamValueQueue *q;
        int index;
        ParamID id;
    };
    Lane lanes[Count];
    int count = 0;
    if (auto *list = d.inputParameterChanges) {
        for (int i = 0; i < std::min<int>(Count, list->getParameterCount()); ++i) {
            auto *q = list->getParameterData(i);
            if (q && q->getParameterId() < Count)
                lanes[count++] = {q, 0, q->getParameterId()};
        }
    }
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
    auto saved = _mm_getcsr();
    _mm_setcsr(saved | 0x8040);
    Grid grid;
    Settings p;
    int next = 0;
    for (int i = 0; i < (valid ? d.numSamples : 1); ++i) {
        if (i == next) {
            next = d.numSamples;
            for (int j = 0; j < count; ++j) {
                auto &l = lanes[j];
                while (l.index < l.q->getPointCount()) {
                    int32 offset;
                    double val;
                    if (l.q->getPoint(l.index, offset, val) != kResultOk)
                        break;
                    if (valid && offset > i) {
                        next = std::min(next, int(offset));
                        break;
                    }
                    if (std::isfinite(val))
                        param[l.id] = v[l.id] = clamp(val, 0., 1.);
                    ++l.index;
                }
            }
            p = decode(v, host, d.processMode == kOffline);
            grid.update(p);
            if (!play)
                p.inputClick = p.outputClick = false;
        }
        if (!valid)
            break;
        auto **in = d.inputs[0].channelBuffers32;
        auto **out = d.outputs[0].channelBuffers32;
        Frame x{in[0][i], in[channels - 1][i]};
        if (!std::isfinite(x.l) || !std::isfinite(x.r))
            x = {};
        auto y = dsp.process(x, p, grid, ppq, bpm);
        ppq += step;
        out[0][i] = y.l;
        out[channels - 1][i] = y.r;
        float inPeak = std::abs(x.l) >= std::abs(x.r) ? x.l : x.r;
        if (std::abs(inPeak) > std::abs(maxIn))
            maxIn = inPeak;
        float outPeak = std::abs(y.l) >= std::abs(y.r) ? y.l : y.r;
        if (std::abs(outPeak) > std::abs(maxOut))
            maxOut = outPeak;
        mark |= dsp.cut;
        if (++scopeCounter >= int(rate / 1800)) {
            auto k = cursor.load(std::memory_order_relaxed);
            auto &point = scope[k % 2048];
            point.in.store(maxIn, std::memory_order_relaxed);
            point.out.store(maxOut, std::memory_order_relaxed);
            point.cut.store(mark, std::memory_order_relaxed);
            cursor.store(k + 1, std::memory_order_release);
            scopeCounter = 0;
            maxIn = maxOut = 0;
            mark = false;
        }
    }
    cycle.store(dsp.cycle, std::memory_order_relaxed);
    _mm_setcsr(saved);
    return kResultOk;
}
FUnknown *create(void *) { return static_cast<IComponent *>(new Plugin); }
} // namespace ringo
bool InitModule() { return true; }
bool DeinitModule() { return true; }
BEGIN_FACTORY("4 Audio", "", "", Steinberg::PFactoryInfo::kUnicode)
    static const TUID cid = INLINE_UID(0x34417564, 0x52696E67, 0xB12A41F3, 0xAB5D1901);
    static PClassInfo2 effect(cid, PClassInfo::kManyInstances, kVstAudioEffectClass, "Ringo", 0,
                             "Fx|Tools", "4 Audio", "1.0.0-beta.2", kVstVersionString);
    gPluginFactory->registerClass(&effect, ringo::create);
END_FACTORY
