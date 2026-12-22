// Ringo 1.0.0-beta.3 acceptance checks for the engine (Data Pack §§4–6, §10.1).
//   g++ -std=c++20 -O2 -Wall -Wextra tests/beta3.cpp -o build/beta3 && build/beta3
#include "../src/Engine.h"
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <map>
#include <memory>
#include <set>
#include <vector>
using namespace ringo;

static int failures = 0;
#define EXPECT(cond, ...)                                                                               \
    do {                                                                                                \
        bool ok_ = (cond);                                                                              \
        printf("%s  ", ok_ ? "ok  " : "FAIL");                                                          \
        printf(__VA_ARGS__);                                                                            \
        printf("\n");                                                                                   \
        if (!ok_)                                                                                       \
            ++failures;                                                                                 \
    } while (0)

using Source = std::function<Frame(int)>;
struct Capture {
    std::vector<Frame> y;
    std::vector<int> cuts;
    std::vector<int> sources, slots;
    std::vector<uint32_t> seeds;
    uint64_t logical = 0, physical = 0;
    bool dense = false;
};
static Capture run(Settings p, int fs, double seconds, Source src, double bpm = 120,
                   std::function<void(int, Settings &)> automate = nullptr) {
    p.revision = 0; // beta.3 vectors run on the frozen sound revision (tests/beta4.cpp has the new ones)
    static std::map<int, std::unique_ptr<Engine>> engines;
    auto &e = engines[fs];
    if (!e) {
        e = std::make_unique<Engine>();
        e->prepare(fs);
    }
    e->reset();
    Grid g;
    g.update(p);
    int L = e->latency();
    Capture c;
    int n = int(seconds * fs);
    double spq = fs * 60. / bpm;
    for (int i = 0; i < n + L; ++i) {
        if (automate) {
            automate(i, p);
            g.update(p);
        }
        Frame y = e->process(src(i), p, g, i / spq, bpm);
        if (e->cut) {
            c.cuts.push_back(i - L);
            c.sources.push_back(e->source);
            c.slots.push_back(e->current);
            c.seeds.push_back(e->activeSeed);
        }
        c.dense |= e->dense;
        if (i >= L)
            c.y.push_back(y);
    }
    c.logical = e->logical;
    c.physical = e->physical;
    return c;
}
static double rms(const std::vector<Frame> &y, size_t a, size_t b, bool right = false) {
    double s = 0;
    for (size_t i = a; i < b; ++i)
        s += right ? double(y[i].r) * y[i].r : double(y[i].l) * y[i].l;
    return std::sqrt(s / double(b - a));
}
static double db(double x) { return 20 * std::log10(x + 1e-300); }

int main() {
    const int FS = 48000;
    // ---- §4.3 boundary table
    {
        Settings p;
        p.out = {7, 8};
        p.swing = .8f;
        Grid g;
        g.update(p);
        double want[] = {0, 1.344, 2, 3.344, 4, 5.344, 6, 7};
        double worst = 0;
        for (int cycle = 0; cycle < 3; ++cycle)
            for (int j = 0; j <= 7; ++j)
                worst = std::max(worst, std::abs(g.boundary(Time(cycle * 7 + j), p.swing) / g.beat -
                                                 (cycle * 7 + want[j])));
        EXPECT(worst < 1e-6, "7/8 Auto swing +80%% boundaries [0,1.344,2,3.344,4,5.344,6,7] every cycle (err %.2g)",
               worst);
        p.groups = 41; // 3+2+2
        g.update(p);
        double want2[] = {0, 1.344, 2, 3, 4.344, 5, 6.344, 7};
        worst = 0;
        for (int j = 0; j <= 7; ++j)
            worst = std::max(worst, std::abs(g.boundary(j, p.swing) / g.beat - want2[j]));
        EXPECT(worst < 1e-6, "7/8 3+2+2 swing pairs relative to each group start");
        p.swing = -1;
        p.groups = 0;
        p.chop = 1;
        g.update(p);
        double smallest = 1e9;
        for (int j = 0; j < g.cells; ++j)
            smallest = std::min(smallest, (g.boundary(j + 1, p.swing) - g.boundary(j, p.swing)) / g.step);
        EXPECT(smallest >= .57 - 1e-9, "smallest swung interval %.3f of a nominal step", smallest);
        EXPECT(effectiveGroups(0, 7) == 21 && effectiveGroups(41, 7) == 41 && effectiveGroups(37, 7) == 37 &&
                   effectiveGroups(0x80000000u, 32) == 0x80000001u && effectiveGroups(1u << 16, 17) == 0x10001u &&
                   effectiveGroups(1u << 15, 8) == 1u,
               "group masks: Auto 7/8 = 21, explicit 41/37, bits 15/16/31 validated");
        Settings q;
        q.out = {3, 4};
        q.groups = 7;
        g.update(q);
        EXPECT(std::abs(g.boundary(1, 0) * 24000 - 24000) < 1e-6 && std::abs(g.boundary(2, 0) * 24000 - 48000) < 1e-6,
               "3/4 1+1+1 onsets [0,24000,48000]");
    }
    // ---- §4.2 analytical clock: 44.1 kHz, 127 BPM, 7/8 bar markers
    {
        Settings p;
        p.out = {7, 8};
        int fs = 44100;
        auto c = run(p, fs, 200 * 72921.25984252 / fs, [](int i) {
            float v = float(.3 * std::sin(i * .07));
            return Frame{v, v};
        }, 127);
        int expect[] = {0, 72921, 145843, 218764, 291685, 364606, 437528};
        bool first7 = c.cuts.size() > 49;
        for (int k = 0; first7 && k < 7; ++k)
            first7 = c.cuts[size_t(7 * k)] == expect[k];
        double worst = 0;
        for (size_t k = 0; k < c.cuts.size(); ++k)
            worst = std::max(worst, std::abs(c.cuts[k] - k * 72921.25984252 / 7));
        EXPECT(first7, "44.1 kHz 127 BPM 7/8 bar markers [0,72921,145843,218764,291685,364606,437528]");
        EXPECT(worst <= .5 + 1e-6 && c.cuts.size() >= 1399,
               "%zu pulse markers over 200 bars stay within half a sample of the analytical clock (max %.3f)",
               c.cuts.size(), worst);
    }
    // ---- Fit periods: 4/4 → 7/8 Tempo 1.750 s, Bar 2.000 s
    for (bool fit : {false, true}) {
        Settings p;
        p.out = {7, 8};
        p.fit = fit;
        auto c = run(p, FS, 8, [](int) { return Frame{}; });
        double period = (c.cuts[7] - c.cuts[0]) / double(FS);
        EXPECT(std::abs(period - (fit ? 2.0 : 1.75)) < 1e-4, "4/4 → 7/8 %s period %.3f s", fit ? "Bar" : "Tempo",
               period);
    }
    // ---- §5.2 groups: equal-height pulse train, 7/8 Auto vs 3+2+2 vs 2+3+2
    {
        auto train = [](int i) {
            int k = i % 12000;
            float v = k < 480 ? float(.5 * std::sin(k * .2) * std::exp(-k / 120.)) : 0.f;
            return Frame{v, v};
        };
        for (bool fit : {false, true}) {
            Settings p;
            p.out = {7, 8};
            p.fit = fit;
            Capture c[3];
            uint32_t masks[] = {0, 41, 37};
            for (int k = 0; k < 3; ++k) {
                p.groups = masks[k];
                c[k] = run(p, FS, 12, train);
            }
            bool differ = false;
            for (size_t i = 4 * FS; i < c[0].y.size(); ++i)
                differ |= c[0].y[i].l != c[1].y[i].l;
            EXPECT(differ, "7/8 %s Auto vs 3+2+2 steady renders differ", fit ? "Bar" : "Tempo");
            // Attack windows of pulse heads vs weak pulses (final 8 s, 10 ms windows).
            Grid g;
            p.groups = 0;
            g.update(p);
            double strong = 0, weak = 0;
            int ns = 0, nw = 0;
            double pulse = g.beat * FS / 2;
            for (int k = 0; (k + 1) * pulse < 12 * FS; ++k) {
                size_t a = size_t(k * pulse + .5);
                if (a < size_t(4 * FS))
                    continue;
                double r = rms(c[0].y, a, a + 480);
                if (r < 1e-4)
                    continue;
                (g.groupStart(k % 7) ? strong : weak) += r * r;
                (g.groupStart(k % 7) ? ns : nw) += 1;
            }
            double contrast = 10 * std::log10((strong / ns) / (weak / nw));
            EXPECT(contrast >= 3, "%s strong vs weak attack contrast %.2f dB (≥ 3)", fit ? "Bar" : "Tempo", contrast);
        }
    }
    // ---- §5.3 Regenerate, Lock, Evolve
    {
        Settings p;
        auto r1 = regenerate(p);
        Settings p2 = p;
        p2.seed = r1.seed, p2.variation = r1.variation;
        auto r2 = regenerate(p2);
        Grid g;
        g.update(p);
        Plan a, b, id;
        makePlan(g, r1.seed, r1.variation, a);
        makePlan(g, r2.seed, r2.variation, b);
        makePlan(g, 1, 0, id);
        EXPECT(r1.changed && r2.changed && !samePlan(a, b, 4) && !samePlan(a, id, 4) && !samePlan(b, id, 4),
               "Regenerate from Init twice: seeds %u then %u, V %.0f%%, three distinct plans", r1.seed, r2.seed,
               r1.variation * 100);
        makePlan(g, 7920, .25f, a);
        makePlan(g, 15839, .25f, b);
        EXPECT(!samePlan(a, b, 4) && a.count == 1 && b.count == 1,
               "seeds 7920 and 15839 at 25%% replace different weak slots");
        Plan one;
        Settings mono;
        mono.in = {1, 4};
        mono.out = {1, 4};
        g.update(mono);
        makePlan(g, 9, .5f, one);
        EXPECT(one.oneSource, "1/4 → 1/4 reports ONE SOURCE instead of faking entropy");
    }
    {
        auto steps = [](int i) {
            int k = i / 12000 % 8;
            int t = i % 12000;
            float v = float((.2 + .08 * k) * std::sin(t * (.05 + .01 * k)) * std::exp(-t / 2000.));
            return Frame{v, v};
        };
        Settings p;
        p.variation = .5f;
        p.evolve = true;
        auto free = run(p, FS, 20, steps);
        std::set<uint32_t> seeds(free.seeds.begin(), free.seeds.end());
        std::map<int, std::set<int>> bySlot;
        for (size_t k = 0; k < free.slots.size(); ++k)
            bySlot[free.slots[k]].insert(free.sources[k]);
        bool moved = false;
        for (auto &[slot, set] : bySlot)
            moved |= set.size() > 1;
        EXPECT(seeds.size() >= 8 && moved, "Evolve at V 50%% changes the sounding plan (%zu seeds over 10 cycles)",
               seeds.size());
        p.locked = true;
        auto held = run(p, FS, 20, steps, 120, [](int i, Settings &s) { s.locked = i >= 48000 * 2; });
        std::map<int, std::set<int>> locked;
        int cycles = 0;
        for (size_t k = 0; k < held.slots.size(); ++k)
            if (held.cuts[k] >= 48000 * 4) {
                locked[held.slots[k]].insert(held.sources[k]);
                cycles += held.slots[k] == 0;
            }
        bool stable = true;
        for (auto &[slot, set] : locked)
            stable &= set.size() == 1;
        EXPECT(stable && cycles >= 8, "Lock holds every slot's source across %d cycles", cycles);
        Settings z;
        z.evolve = true;
        auto a = run(z, FS, 4, steps), b = run(Settings{}, FS, 4, steps);
        bool same = true;
        for (size_t i = 0; i < a.y.size(); ++i)
            same &= a.y[i].l == b.y[i].l;
        EXPECT(same, "Evolve at Variation 0 is deterministic (editor discloses RAISE VARIATION)");
    }
    // ---- §3 identity and phase
    {
        std::vector<std::pair<const char *, Source>> signals = {
            {"impulse", [](int i) { return i % 9600 == 0 ? Frame{1, 1} : Frame{}; }},
            {"0.99 transient",
             [](int i) {
                 float v = (i % 24000) < 50 ? .99f * float(std::exp(-(i % 24000) / 10.)) : 0.f;
                 return Frame{v, -v * .5f};
             }},
            {"silence", [](int) { return Frame{}; }},
            {"30 Hz", [](int i) { float v = .9f * float(std::sin(2 * M_PI * 30 * i / 48000)); return Frame{v, v}; }},
            {"1 kHz", [](int i) { float v = .97f * float(std::sin(2 * M_PI * 1000 * i / 48000)); return Frame{v, -v}; }},
            {"15 kHz", [](int i) { float v = .5f * float(std::sin(2 * M_PI * 15000 * i / 48000)); return Frame{v, .3f * v}; }},
        };
        Settings active;
        active.out = {7, 8};
        active.character = true;
        active.chop = .5f;
        active.variation = .3f;
        auto cases = std::vector<std::pair<const char *, Settings>>{};
        cases.push_back({"neutral Init", Settings{}});
        Settings byp = active;
        byp.bypass = true;
        cases.push_back({"bypass", byp});
        Settings mix0 = active;
        mix0.mix = 0;
        cases.push_back({"Mix 0", mix0});
        Settings zero;
        zero.character = true;
        zero.colour = zero.punch = zero.body = zero.clarity = 0;
        cases.push_back({"Character knobs zero", zero});
        for (auto &[name, p] : cases) {
            bool exact = true;
            for (auto &[sname, src] : signals) {
                auto c = run(p, FS, 1.5, src);
                for (size_t i = 0; i < c.y.size(); ++i) {
                    Frame x = src(int(i));
                    exact &= c.y[i].l == x.l && c.y[i].r == x.r;
                }
            }
            EXPECT(exact, "%s: float sample equality after latency on all six signals", name);
        }
        auto loopish = [](int i) {
            float v = float(.6 * std::sin(i * .013) * std::exp(-(i % 6000) / 1500.));
            return Frame{v, -v};
        };
        Settings hot = active;
        hot.colour = 1, hot.punch = 1, hot.body = 1, hot.clarity = 1, hot.swing = .4f, hot.gate = .6f;
        auto c = run(hot, FS, 3, loopish);
        bool anti = true, bounded = true;
        for (auto &y : c.y)
            anti &= y.l == -y.r, bounded &= std::isfinite(y.l) && y.peak() <= 1;
        EXPECT(anti && bounded, "anti-phase stays anti-phase and bounded with every stage at maximum");
        auto monoSrc = [&](int i) { Frame f = loopish(i); return Frame{f.l, f.l}; };
        auto m = run(hot, FS, 3, monoSrc);
        bool mono = true;
        for (auto &y : m.y)
            mono &= y.l == y.r;
        auto leftSrc = [&](int i) { return Frame{loopish(i).l, 0}; };
        auto s = run(hot, FS, 3, leftSrc);
        bool leak = false;
        for (auto &y : s.y)
            leak |= y.r != 0;
        EXPECT(mono && !leak, "L=R stays mono, a left-only input never leaks to the right");
    }
    // ---- §6.2 Character vectors (other knobs zero, Colour zero, neutral timing)
    {
        auto measure = [&](int knob, double hz) {
            Settings p;
            p.character = true;
            p.colour = p.punch = p.body = p.clarity = 0;
            (knob == 0 ? p.body : p.clarity) = 1;
            auto sine = [hz](int i) {
                float v = float(std::pow(10, -18 / 20.) * std::sin(2 * M_PI * hz * i / 48000));
                return Frame{v, v};
            };
            auto on = run(p, FS, 1.5, sine);
            size_t a = on.y.size() - 24000;
            double ref = std::pow(10, -18 / 20.) / std::sqrt(2.);
            return db(rms(on.y, a, on.y.size()) / ref);
        };
        double thick[] = {2.20, 3.40, .27, .06}, clar[] = {.001, .004, .294, 2.807}, hz[] = {30, 90, 1000, 8000};
        for (int k = 0; k < 4; ++k) {
            double t = measure(0, hz[k]), c = measure(1, hz[k]);
            EXPECT(std::abs(t - thick[k]) <= .25, "Thickness 100%% at %g Hz %+.3f dB (model %+.2f)", hz[k], t,
                   thick[k]);
            EXPECT(std::abs(c - clar[k]) <= .25, "Clarity 100%% at %g Hz %+.3f dB (model %+.3f)", hz[k], c, clar[k]);
        }
        Settings p;
        p.character = true;
        p.colour = p.body = p.clarity = 0;
        p.punch = 1;
        int start = 48000;
        auto kick = [start](int i) {
            double t = (i - start) / 48000.;
            float v = t < 0 ? 0.f : float(.25 * std::cos(2 * M_PI * 160 * t) * std::exp(-15 * t));
            return Frame{v, v};
        };
        auto on = run(p, FS, 1.5, kick);
        auto e = [&](double t0, double t1) {
            size_t a = size_t(start + t0 * 48000), b = size_t(start + t1 * 48000);
            double s0 = 0, s1 = 0;
            for (size_t i = a; i < b; ++i)
                s0 += double(on.y[i].l) * on.y[i].l, s1 += double(kick(int(i)).l) * kick(int(i)).l;
            return 10 * std::log10(s0 / s1);
        };
        double early = e(0, .010), late = e(.050, .100);
        EXPECT(std::abs(early - 5.33) <= .25 && std::abs(late + .49) <= .25,
               "Punch 100%% on a 160 Hz decay: %+.2f dB over 0–10 ms, %+.2f dB over 50–100 ms (model +5.33/−0.49)",
               early, late);
    }
    // ---- §4.3 dense grid
    {
        Settings p;
        p.in = {1, 32};
        p.out = {32, 32};
        p.fit = true;
        p.chop = 1;
        auto c = run(p, FS, 12, [](int i) {
            float v = float(.4 * std::sin(i * .031));
            return Frame{v, v};
        });
        bool finite = true;
        double energy = 0;
        for (auto &y : c.y)
            finite &= std::isfinite(y.l), energy += y.l * y.l;
        EXPECT(c.dense && finite && energy > 0 && c.physical > 0 && c.physical <= 12100 && c.cuts.size() > 0,
               "1/32 → 32/32 Bar 8×: %llu logical cells, %llu physical switches, %zu markers, DENSE",
               (unsigned long long)c.logical, (unsigned long long)c.physical, c.cuts.size());
        EXPECT(c.logical >= 49150 && c.logical <= 49160, "logical cell count %llu (expected 49152)",
               (unsigned long long)c.logical);
    }
    // ---- §5.1 gate duty on a carrier
    {
        Settings p;
        p.gate = .5f;
        auto c = run(p, FS, 6, [](int i) {
            float v = float(.5 * std::sin(i * .05));
            return Frame{v, v};
        });
        // Envelope by 1 ms RMS windows over final 4 s.
        int open = 0, total = 0;
        for (size_t a = 2 * FS; a + 48 <= c.y.size(); a += 48, ++total)
            open += rms(c.y, a, a + 48) > .5 * .5 / std::sqrt(2.);
        double duty = double(open) / total;
        EXPECT(std::abs(duty - .52) < .03, "Gate 50%% open duty %.3f (target .52)", duty);
    }
    printf(failures ? "\n%d FAILED\n" : "\nPASS\n", failures);
    return failures ? 1 : 0;
}
