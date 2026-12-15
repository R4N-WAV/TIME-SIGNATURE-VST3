#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <vector>

namespace ringo {
using std::clamp;
using Time = int64_t;
struct Frame {
    float l = 0, r = 0;
    Frame operator+(Frame b) const { return {l + b.l, r + b.r}; }
    Frame operator-(Frame b) const { return {l - b.l, r - b.r}; }
    Frame operator*(float x) const { return {l * x, r * x}; }
    float peak() const { return std::max(std::abs(l), std::abs(r)); }
};
struct Meter {
    int n = 4, d = 4;
    double beats() const { return n * 4.0 / d; }
};
struct Settings {
    Meter in, out;
    bool fit = false, locked = false, evolve = false, inputClick = false, outputClick = false;
    bool character = false, bypass = false;
    float swing = 0, chop = 0, variation = 0, gate = 1, mix = 1;
    float colour = .25f, punch = .3f, body = .23f, clarity = .12f;
    uint32_t seed = 1, groups = 0; // bit i marks a boundary before subdivision i
};
inline uint32_t autoGroup(int n) {
    uint32_t bits = 1;
    int step = (n % 3 == 0 && n > 3) ? 3 : 2;
    for (int i = step; i <= n - 2; i += step)
        bits |= 1u << i;
    return bits;
}
inline uint32_t randomize(uint32_t x) {
    x ^= x >> 16;
    x *= 0x7feb352d;
    x ^= x >> 15;
    x *= 0x846ca68b;
    return x ^ (x >> 16);
}
struct Grid {
    double beat, bar, step;
    int cuts;
    uint32_t groups;
    void update(const Settings &p) {
        bar = p.fit ? p.in.beats() : p.out.beats();
        beat = bar / p.out.n;
        groups = p.groups ? p.groups : autoGroup(p.out.n);
        cuts = 1 << int(p.chop * 3.999f);
        step = beat / cuts;
    }
    // Offbeats move within pairs. Never swing across a group boundary.
    Time cell(double ppq, float swing) const {
        Time k = Time(std::floor(ppq / step));
        if (!swing)
            return k;
        Time odd = k + ((k & 1) ? 0 : 1);
        int span = cuts * pCount();
        int pos = int((odd % span + span) % span);
        if (pos == 0 || (pos % cuts == 0 && (groups & (1u << (pos / cuts)))))
            return k;
        return ppq / step < odd + .43 * swing ? odd - 1 : odd;
    }
    int pCount() const { return int(bar / beat + .5); }
};
class Engine {
    double fs = 48000;
    int lag = 0, lead = 0, hop = 0;
    std::vector<Frame> audio;
    struct Attack {
        Time time = -1;
        float strength = 0;
    };
    std::vector<Attack> events;
    Time clock = 0, previous = INT64_MIN, lastIn = INT64_MIN, lastOut = INT64_MIN;
    Time delay = 0, oldDelay = 0, age = 0;
    int transition = 0, width = 1, tickAge = 0;
    float tickHz = 0, tickGain = 0, gateGain = 1, oldGate = 1;
    float dryWet = 0, characterMix = 0, slow = 0, fast = 0;
    float bassK = 0, airK = 0, fastK = 0, slowK = 0, ramp = 0;
    Frame low, mid;
    float prev[3]{}, gain[4]{};
    bool first = true;
    double cellSamples = 0;
    int markerCountdown = -1;
    Frame read(Time i) const {
        if (i < 0 || i > clock || clock - i >= Time(audio.size()))
            return {};
        return audio[size_t(i) % audio.size()];
    }
    void analyse(Frame x) {
        low = low + (x - low) * bassK;
        mid = mid + (x - mid) * airK;
        float levels[] = {low.peak(), (mid - low).peak(), (x - mid).peak()};
        float flux = 0;
        for (int i = 0; i < 3; ++i) {
            flux += std::max(0.f, levels[i] - prev[i]);
            prev[i] += fastK * (levels[i] - prev[i]);
        }
        auto &a = events[(clock / hop) % events.size()];
        if (clock % hop == 0 || flux > a.strength)
            a = {clock, flux};
    }
    Attack nearest(Time center) const {
        Attack best{};
        for (Time t = std::max<Time>(0, center / hop - 5); t <= center / hop + 5; ++t) {
            auto a = events[t % events.size()];
            auto distance = std::abs(a.time - center);
            if (a.time < 0 || a.time > clock || distance > 5 * hop)
                continue;
            a.strength *= 1.f - float(distance) / (8 * hop);
            if (a.strength > best.strength)
                best = a;
        }
        return best;
    }
    void choose(const Settings &p, const Grid &g, Time k, double q, double spq) {
        int count = p.out.n * g.cuts;
        int slot = int((k % count + count) % count);
        int sourceCount = std::max(1, int(std::round(p.in.beats() * p.out.d * .25 * g.cuts)));
        int src = int(double(slot) * sourceCount / count + .5) % sourceCount;
        bool accent = slot % g.cuts == 0 && (g.groups & (1u << (slot / g.cuts)));
        // Prefer available history. Use a stable seed for each position in the pattern.
        cycle = uint32_t((k - slot) / count);
        auto hash =
            randomize(((p.seed + (p.evolve && !p.locked ? cycle * 761u : 0u)) & 65535u) + slot * 193u);
        if ((hash & 65535) < p.variation * 65536 * (accent ? .55 : 1.0))
            src = (hash >> 16) % sourceCount;
        double sourceStep = p.in.beats() / sourceCount;
        double phase = src * sourceStep;
        double at = k * g.step;
        if (p.swing && (k & 1) && !accent)
            at += .43 * p.swing * g.step;
        // Compensate swing relative to the unswung grid, wrapping by whole source bars.
        double target =
            std::floor((at - phase + 0.012 * fs / spq) / p.in.beats()) * p.in.beats() + phase;
        Time wanted = clock - lag + std::llround((target - q) * spq);
        Time boundary = clock - lag + lead;
        if (wanted < 0 || clock - wanted > Time(audio.size()) - lag) {
            // The first bar has no previous cycle. Reuse a complete pair on an
            // accent so the new downbeat can be heard before history fills.
            Time stride = std::max<Time>(1, std::llround(sourceStep * spq));
            Time back =
                std::llround(std::max(0., at - std::floor((at + 1e-6) / sourceStep) * sourceStep) * spq);
            if (slot == 0 && boundary > 0 && boundary < Time(audio.size()) - lag)
                wanted = 0;
            else {
                Time repeat = accent ? 2 : 1;
                back += repeat * stride;
                wanted =
                    (back <= boundary && back < Time(audio.size()) - lag) ? boundary - back : boundary;
            }
        }
        auto event = nearest(wanted);
        if (!p.chop && !p.variation && !p.swing && p.in.n == p.out.n && p.in.d == p.out.d)
            wanted = boundary;
        else if (event.strength > .035f && event.time <= clock - hop && event.time >= lead) {
            // Walk back towards the attack foot. Cutting at a crest loses the initial edge.
            wanted = event.time;
            float threshold = .16f * read(wanted).peak();
            while (wanted > event.time - hop && read(wanted).peak() > threshold)
                --wanted;
        } else if (wanted > 2 * lead && std::abs(clock - delay + lead - wanted) > hop) {
            // Reduce cancellation on sustained notes. Minimise a stereo difference
            // energy across the overlap, with a small bias toward grid accuracy.
            double best = 1e30;
            Time origin = wanted;
            for (int j = -2 * hop; j <= 2 * hop; j += std::max(1, hop / 16)) {
                if (origin + j > clock)
                    break;
                double cost = .0001 * double(j) * j / (hop * hop);
                for (int m = 0; m < lead; m += std::max(1, lead / 24)) {
                    auto d = read(clock - delay + m) - read(origin + j - lead + m);
                    cost += d.l * d.l + d.r * d.r;
                }
                if (cost < best) {
                    best = cost;
                    wanted = origin + j;
                }
            }
        }
        oldDelay = delay;
        oldGate = gateGain;
        delay = std::max<Time>(lead, clock - wanted + lead);
        width = std::min(lead, std::max(2, int(g.step * spq * .4)));
        transition = width;
        age = -lead;
        markerCountdown = lead;
        cellSamples = g.step * spq;
    }
    Frame tone(Frame y, const Settings &p) {
        float level = y.peak();
        fast += fastK * (level - fast);
        slow += slowK * (level - slow);
        float attack = clamp((fast - slow) / (slow + .08f), 0.f, 1.f);
        float controls[] = {p.colour, p.punch, p.body, p.clarity};
        for (int i = 0; i < 4; ++i)
            gain[i] += ramp * (controls[i] - gain[i]);
        bass = bass + (y - bass) * bassK;
        treble = treble + (y - treble) * airK;
        Frame z = (y + bass * (.42f * gain[2]) + (y - treble) * (.32f * gain[3])) *
                  (1 + .45f * attack * gain[1]);
        // Two evaluations per sample with an interpolated midpoint, residual path only.
        auto residue = [&](float v) {
            float d = 1 + gain[0] * 2;
            return gain[0] * .38f * (std::tanh(v * d) / d - v);
        };
        Frame m = (z + prior) * .5f;
        prior = z;
        return z + Frame{residue(m.l) + residue(z.l), residue(m.r) + residue(z.r)} * .5f;
    }
    Frame bass, treble, prior;

  public:
    uint32_t cycle = 0;
    bool cut = false, tick = false;
    int latency() const { return lag; }
    void prepare(double rate) {
        fs = rate;
        lag = int(.024 * fs + .5);
        lead = int(.005 * fs + .5);
        hop = std::max(1, int(fs * .001));
        audio.resize(size_t(fs * 12) + lag);
        events.resize(audio.size() / hop + 2);
        auto coeff = [&](double t) { return float(-std::expm1(-1 / (fs * t))); };
        bassK = coeff(1 / (180 * 6.283185));
        airK = coeff(1 / (4500 * 6.283185));
        fastK = coeff(.001);
        slowK = coeff(.035);
        ramp = coeff(.003);
        reset();
    }
    void reset() {
        clock = age = 0;
        markerCountdown = -1;
        previous = lastIn = lastOut = INT64_MIN;
        delay = oldDelay = lag;
        transition = 0;
        gateGain = oldGate = 1;
        first = true;
        tickAge = lag;
        tickGain = fast = slow = 0;
        bass = treble = prior = low = mid = {};
        for (float &v : prev)
            v = 0;
        for (float &v : gain)
            v = 0;
    }
    Frame process(Frame x, const Settings &p, const Grid &g, double ppq, double bpm) {
        audio[clock % audio.size()] = x;
        analyse(x);
        double spq = fs * 60 / bpm;
        double q = ppq - lag / spq;
        Time k = g.cell(q + lead / spq + 1e-10, p.swing);
        cut = false;
        tick = false;
        if (k != previous && clock >= lag - lead) {
            choose(p, g, k, q, spq);
            previous = k;
        }
        cut = markerCountdown == 0 && clock >= lag;
        if (markerCountdown >= 0)
            --markerCountdown;
        Frame dry = read(clock - lag);
        float env = 1;
        if (p.gate < .99999f && age >= 0)
            env = clamp(float((cellSamples * (.04 + .96 * p.gate) - age) /
                              std::min<double>(lead, .03 * cellSamples)),
                        0.f, 1.f);
        if (age < 0)
            gateGain = 1;
        else
            gateGain += clamp(env - gateGain, -4.f / lead, 4.f / lead);
        Frame wet = read(clock - delay) * gateGain;
        if (transition) {
            float f = 1.f - float(transition--) / width;
            f = f * f * (3 - 2 * f);
            wet = read(clock - oldDelay) * (oldGate * (1 - f)) + wet * f;
        }
        bool neutral = p.in.n == p.out.n && p.in.d == p.out.d && p.swing == 0 && p.variation == 0 &&
                       p.gate == 1 && p.chop == 0;
        float active = p.bypass ? 0.f : p.mix;
        float target = neutral ? 0 : active;
        if (first) {
            dryWet = target;
            characterMix = p.character ? active : 0;
            first = false;
        }
        dryWet += ramp * (target - dryWet);
        characterMix += ramp * ((p.character ? active : 0) - characterMix);
        if (std::abs(target - dryWet) < 1e-5f)
            dryWet = target;
        if (characterMix < 1e-7f)
            characterMix = 0;
        Frame y = dry + (wet - dry) * dryWet;
        Frame channel = neutral ? dry : wet;
        Frame shaped = characterMix > 1.e-7f ? tone(channel, p) : channel;
        y = y + (shaped - channel) * characterMix;
        if (clock >= lag) {
            Time a = Time(std::floor(q * p.in.d * .25 + 1e-10)),
                 b = Time(std::floor(q / g.beat + 1e-10));
            bool i = p.inputClick && a != lastIn, o = p.outputClick && b != lastOut;
            if ((i || o) && !p.bypass && tickAge >= int(fs * .003)) {
                bool strong = (i && a % p.in.n == 0) || (o && b % p.out.n == 0);
                bool group = o && (g.groups & (1u << int((b % p.out.n + p.out.n) % p.out.n)));
                tickHz = strong ? 1760.f : o ? 1320.f : 990.f;
                tickGain = strong ? .18f : group ? .135f : .105f;
                tickAge = 0;
                tick = true;
            }
            lastIn = a;
            lastOut = b;
        }
        if (!(p.inputClick || p.outputClick))
            tickAge = lag;
        if (tickAge < lag) {
            double t = tickAge++ / fs;
            float v = float(tickGain * std::sin(6.283185 * tickHz * t) * std::exp(-350 * t));
            y = y + Frame{v, v};
        }
        if (p.bypass)
            y = dry;
        if (!p.bypass && (dryWet > 0 || characterMix > 0 || tickAge < lag) && y.peak() > .95f) {
            float a = y.peak();
            y = y * ((.95f + .05f * std::tanh((a - .95f) * 20)) / a);
        }
        ++age;
        ++clock;
        return y;
    }
};
} // namespace ringo
