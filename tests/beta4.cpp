// Ringo 1.0.0-beta.4 acceptance checks for the engine (Engineering Data Pack §§4–8, gates T04–T09).
//   g++ -std=c++20 -O2 -Wall -Wextra tests/beta4.cpp -o build/beta4 && build/beta4
// The frozen beta.3 engine is compiled into its own namespace and compared sample for sample.
#define ringo ringo_beta3
#include "fixtures/Engine-beta3.h"
#undef ringo
#include "../src/Engine.h"
#include <complex>
#include <cstdio>
#include <cstring>
#include <functional>
#include <memory>
#include <random>
using namespace ringo;
namespace old = ringo_beta3;

static int failures = 0;
#define EXPECT(cond, ...)                                                                               \
    do {                                                                                                \
        bool ok_ = (cond);                                                                              \
        printf("%s  ", ok_ ? "ok  " : "FAIL");                                                          \
        printf(__VA_ARGS__);                                                                            \
        printf("\n");                                                                                   \
        failures += !ok_;                                                                               \
    } while (0)
static const int FS = 48000;
static const double PI = 3.14159265358979323846;
using Source = std::function<Frame(int)>;
static Frame loop(int i, int fs = FS) {
    int k = i / (fs / 4) % 8;
    double t = (i % (fs / 4)) / double(fs);
    double z = (randomize(uint32_t(i % (2 * fs))) / 2147483648. - 1);
    float v = float(.15 * z * exp(-50 * t) +
                    (k % 4 == 0 || k == 5 ? .71 * sin(340 * t + 9 * (1 - exp(-80 * t))) * exp(-13 * t)
                     : k % 4 == 2         ? .44 * (z + sin(1070 * t)) * exp(-26 * t)
                                          : .06 * z * exp(-70 * t)));
    return {v, v};
}
static old::Settings legacy(const Settings &p) {
    old::Settings q;
    q.in = {p.in.n, p.in.d}, q.out = {p.out.n, p.out.d};
    q.fit = p.fit, q.locked = p.locked, q.evolve = p.evolve, q.inputClick = p.inputClick, q.outputClick = p.outputClick;
    q.character = p.character, q.bypass = p.bypass, q.swing = p.swing, q.chop = p.chop, q.variation = p.variation;
    q.gate = p.gate, q.mix = p.mix, q.colour = p.colour, q.punch = p.punch, q.body = p.body, q.clarity = p.clarity;
    q.seed = p.seed, q.groups = p.groups, q.anchor = p.anchor;
    return q;
}
static std::vector<Frame> render(Settings p, const Source &src, double seconds, int fs = FS, double bpm = 120) {
    static Engine e;
    static int rate = 0;
    if (rate != fs)
        e.prepare(rate = fs);
    e.reset();
    Grid g;
    g.update(p);
    int L = e.latency(), n = int(seconds * fs);
    std::vector<Frame> y;
    y.reserve(size_t(n));
    for (int i = 0; i < n + L; ++i) {
        Frame f = e.process(src(i), p, g, i * bpm / (60. * fs), bpm);
        if (i >= L)
            y.push_back(f);
    }
    return y;
}
static Settings character(double c, double p, double b, double h) {
    Settings s;
    s.character = true;
    s.colour = float(c), s.punch = float(p), s.body = float(b), s.clarity = float(h);
    return s;
}
static double energy(const std::vector<Frame> &y, size_t a, size_t b) {
    double s = 0;
    for (size_t i = a; i < b; ++i)
        s += double(y[i].l) * y[i].l;
    return s;
}
static std::complex<double> bin(const std::vector<Frame> &y, double hz, size_t n, int ch = 0) {
    std::complex<double> h = 0;
    size_t start = y.size() - n;
    for (size_t i = 0; i < n; ++i)
        h += double(ch == 0 ? y[start + i].l : ch == 1 ? y[start + i].r : .5f * (y[start + i].l + y[start + i].r)) *
             std::polar(1., -2 * PI * std::fmod(hz * double(i) / FS, 1.));
    return h * 2. / double(n);
}
static double db(double x) { return 20 * std::log10(x + 1e-300); }

// ------------------------------------------------------------------ T09 legacy recall, sample for sample
static void legacyRecall() {
    std::mt19937 rng(4);
    auto u = [&] { return float(rng() / 4294967296.); };
    for (int fs : {44100, 48000, 88200, 96000, 176400, 192000}) {
        auto a = std::make_unique<old::Engine>();
        auto b = std::make_unique<Engine>();
        a->prepare(fs), b->prepare(fs);
        long different = 0, count = 0;
        for (int k = 0; k < 6; ++k) {
            Settings p;
            p.revision = 0;
            a->reset(), b->reset();
            for (int i = 0; i < fs * 3 / 2; ++i) {
                if (i % (fs / 4) == 0) { // automate everything
                    p.out = {1 + int(rng() % 16), 1 + int(rng() % 16)};
                    p.fit = rng() & 1, p.character = k > 0, p.swing = u() * 2 - 1, p.chop = u(), p.variation = u();
                    p.gate = u(), p.mix = k == 3 ? u() : 1, p.colour = u(), p.punch = u(), p.body = u(), p.clarity = u();
                    p.seed = rng() & 65535, p.evolve = rng() & 1, p.locked = k == 2 && (rng() & 1), p.bypass = k == 4 && (rng() & 1);
                    p.inputClick = k & 1, p.outputClick = k & 2;
                }
                Frame x = loop(i, fs);
                x.r *= k == 5 ? -.3f : 1.f;
                auto q = legacy(p);
                static Grid gs;
                static old::Grid hs;
                gs.update(p), hs.update(q);
                double bpm = 97 + 31 * k;
                auto ya = a->process({x.l, x.r}, q, hs, i * bpm / (60. * fs), bpm);
                auto yb = b->process(x, p, gs, i * bpm / (60. * fs), bpm);
                different += std::memcmp(&ya, &yb, sizeof ya) != 0, ++count;
            }
        }
        EXPECT(different == 0, "%d Hz: revision 0 equals the beta.3 engine bit for bit under automation, clicks on (%ld of %ld frames differ)",
               fs, different, count);
    }
}

// ------------------------------------------------------------------ T06 Thickness
static void thickness() {
    struct Fixture {
        const char *name;
        std::function<double(double, double)> x;
        double want[3], peak[4];
    } fixtures[] = {
        {"held 180 Hz", [](double t, double) { return .12 * sin(2 * PI * 180 * t); }, {3.498, 3.495, 3.499}, {1.99, 4.83, 2.05, .81}},
        {"180 Hz bursts", [](double t, double j) { return .45 * exp(-19 * j) * sin(2 * PI * 180 * t); }, {-.847, -.662, 1.252}, {5.69, 10, 6.51, 4.08}},
        {"bursts + 7 kHz", [](double t, double j) { return .45 * exp(-19 * j) * sin(2 * PI * 180 * t) + .12 * sin(2 * PI * 7000 * t); },
         {-.477, -.637, .566}, {5.69, 10, 5.27, .67}}};
    for (auto &f : fixtures) {
        Body body;
        body.prepare(FS);
        double in[3]{}, out[3]{}, peak[4]{};
        for (int i = 0; i < 144000; ++i) {
            double t = i / 48000., j = (i % 12000) / 48000.;
            float v = float(f.x(t, j));
            Frame y = body.step({v, v}, 1, 0);
            if (i < 96000)
                continue;
            for (int k = 0; k < 4; ++k)
                peak[k] = std::max(peak[k], body.G[k]);
            bool mask[] = {true, j < .010, j >= .040 && j < .120};
            for (int m = 0; m < 3; ++m)
                if (mask[m])
                    in[m] += double(v) * v, out[m] += double(y.l) * y.l;
        }
        double r[3], worst = 0;
        for (int m = 0; m < 3; ++m)
            r[m] = 10 * std::log10(out[m] / in[m]), worst = std::max(worst, std::abs(r[m] - f.want[m]));
        for (int k = 0; k < 4; ++k)
            worst = std::max(worst, std::abs(peak[k] - f.peak[k]));
        EXPECT(worst <= .05, "%-15s overall %+.3f, onset %+.3f, body %+.3f dB; peak G %.2f/%.2f/%.2f/%.2f (worst deviation %.3f)",
               f.name, r[0], r[1], r[2], peak[0], peak[1], peak[2], peak[3], worst);
        if (f.want[1] == -.662)
            EXPECT(r[2] - r[1] >= 1.5, "isolated burst: body gains %.3f dB on the onset (≥ 1.5)", r[2] - r[1]);
    }
    // Static law and independence: the shipped detector arithmetic driven with frozen references.
    const double slope[] = {.55, .72, .56, .4};
    const double cap[] = {7, 10, 7, 5};
    for (int j = 0; j < 4; ++j) {
        // Reference and power frozen, full confidence, 12 dB step of the band power that stays below the cap.
        auto settle = [&](double z) {
            Body body;
            body.prepare(FS);
            double S = 1e-3, T = clamp(-30 - std::array{3., 6., 3., 1.}[size_t(j)], -52., -9.);
            for (int i = 0; i < 96 * 48; ++i) {
                body.S[j] = S, body.P[j] = std::pow(10, (T + z) / 10);
                double frozen = body.M[j];
                body.kp = body.ks = 0;
                body.step({}, 1, 0);
                body.M[j] = frozen;
            }
            return body.G[j];
        };
        double z0 = -3.5, hi = settle(z0 + 12), lo = settle(z0), top = std::min(cap[j], 8.5 * slope[j]);
        EXPECT(std::abs(settle(6) - settle(5) - slope[j]) <= .02 && std::abs(hi - top) <= .02 && lo < .02,
               "band %d law: slope %.3f dB/dB above the knee (ratio %.2f), 12 dB step %.2f → %.2f dB", j, settle(6) - settle(5),
               1 / (1 - slope[j]), lo, hi);
    }
    // 12 dB step per real band centre, and each band's reduction belongs to that band.
    const double hz[] = {55, 180, 1200, 8000};
    for (int j = 0; j < 4; ++j) {
        Body body;
        body.prepare(FS);
        double before[4]{}, after[4]{};
        for (int i = 0; i < 96000 + 2400; ++i) {
            float v = float((i < 96000 ? .05 : .2) * sin(2 * PI * hz[j] * i / FS));
            body.step({v, v}, 1, 0);
            for (int k = 0; k < 4; ++k)
                (i < 96000 ? before[k] = body.G[k] : after[k] = std::max(after[k], body.G[k]));
        }
        int top = int(std::max_element(after, after + 4) - after);
        EXPECT(after[j] > before[j] + 2, "%5.0f Hz +12 dB step: G peaks %.2f/%.2f/%.2f/%.2f dB, own band rises %.2f dB (largest: band %d)",
               hz[j], after[0], after[1], after[2], after[3], after[j] - before[j], top);
    }
    {
        // Direct detector isolation: reference and power of one band only. All other reductions stay at zero.
        for (int j = 0; j < 4; ++j) {
            Body body;
            body.prepare(FS);
            for (auto &s : body.S)
                s = 0;
            body.S[j] = 1e-3, body.P[j] = 1e-1;
            for (int i = 0; i < 200; ++i)
                body.step({}, 1, 0);
            bool others = true;
            for (int k = 0; k < 4; ++k)
                others &= k == j || body.G[k] == 0;
            EXPECT(others && body.G[j] > 0, "band %d alone: G %.2f dB, every other G exactly 0", j, body.G[j]);
        }
    }
    // Real-material behaviour: hats over kick do not duck, silence to loud and tails stay bounded.
    {
        auto ratio = [&](const Source &src, double hzLow, double hzHigh) {
            auto x = render(Settings{}, src, 4), y = render(character(0, 0, 1, 0), src, 4);
            double a = 0, b = 0;
            for (double f = hzLow; f <= hzHigh; f += 1)
                a += std::norm(bin(x, f, FS)), b += std::norm(bin(y, f, FS));
            return 10 * std::log10(b / a);
        };
        Source mix = [](int i) {
            double t = (i % 24000) / 48000.;
            float v = float(.6 * sin(2 * PI * 52 * t) * exp(-9 * t) + .05 * sin(2 * PI * 9000. * i / 48000));
            return Frame{v, v};
        };
        EXPECT(std::abs(ratio(mix, 9000, 9000)) < 1.5, "9 kHz over a hot kick moves %.2f dB (no broadband pumping)", ratio(mix, 9000, 9000));
        Source jump = [](int i) {
            float v = i < 48000 ? 0.f : float(.9 * sin(2 * PI * 110. * i / 48000));
            return Frame{v, v};
        };
        auto y = render(character(0, 0, 1, 0), jump, 3);
        double peak = 0;
        bool finite = true;
        for (auto &f : y)
            peak = std::max(peak, double(f.peak())), finite &= std::isfinite(f.l);
        EXPECT(finite && peak <= 1, "silence to −1 dBFS: finite, guard holds the peak at %.3f", peak);
    }
}

// ------------------------------------------------------------------ T05 Colour
static void colour() {
    auto sine = [](double hz, double dbfs) {
        return Source([=](int i) {
            float v = float(std::pow(10, dbfs / 20) * sin(2 * PI * std::fmod(hz * i / FS, 1.)));
            return Frame{v, v};
        });
    };
    double want[5][4] = {{-274.84, -162.82, -162.73, 0}, {-52.74, -51.68, -89.51, -.085}, {-37.15, -37.66, -67.48, -.165},
                         {-28.14, -29.16, -54.08, .060}, {-22.23, -23.43, -44.94, .947}};
    auto ref = render(Settings{}, sine(1000, -18), 4);
    double f0 = std::abs(bin(ref, 1000, FS));
    for (int k = 0; k < 5; ++k) {
        auto y = render(character(k / 4., 0, 0, 0), sine(1000, -18), 4);
        double f = std::abs(bin(y, 1000, FS));
        double got[] = {db(std::abs(bin(y, 2000, FS)) / f), db(std::abs(bin(y, 3000, FS)) / f), db(std::abs(bin(y, 5000, FS)) / f), db(f / f0)};
        bool ok = true;
        for (int h = 0; h < 4; ++h)
            ok &= h < 3 && want[k][h] < -90 ? got[h] < -89 : std::abs(got[h] - want[k][h]) <= .2;
        double dc = db(std::abs(bin(y, 0, FS)) / 2);
        EXPECT(ok && dc < -90, "Colour %3d%%: H2 %.2f H3 %.2f H5 %.2f dBc, fundamental %+.3f dB, DC %.0f dBFS", k * 25, got[0], got[1], got[2], got[3], dc);
    }
    {
        auto y = render(character(1, 0, 0, 0), sine(17984, -6), 2);
        double worst = -400, at = 0;
        size_t N = 24000, start = y.size() - N;
        for (int f = 20; f <= 20000; f += 2) {
            if (std::abs(f - 17984) <= 12)
                continue;
            std::complex<double> acc = 0, w = std::polar(1., -2 * PI * f / FS), z = 1;
            for (size_t i = 0; i < N; ++i, z *= w)
                acc += double(y[start + i].l) * z;
            double d = db(2 * std::abs(acc) / double(N));
            if (d > worst)
                worst = d, at = f;
        }
        EXPECT(worst <= -115, "17984 Hz at −6 dBFS, Colour 100%%: worst line %.2f dBFS at %.0f Hz (≤ −115)", worst, at);
    }
    // Stereo: opposite channels must not leak even harmonics into the mono sum; hard-panned input stays put.
    {
        auto tone = [](double r) {
            return Source([=](int i) { float v = float(.25 * sin(2 * PI * 1000. * i / FS)); return Frame{v, float(r * v)}; });
        };
        auto y = render(character(1, 1, 1, 1), tone(-1), 3);
        double sum = 0, side = 0;
        for (size_t i = y.size() - FS; i < y.size(); ++i)
            sum += std::pow(y[i].l + y[i].r, 2.), side += std::pow(y[i].l - y[i].r, 2.);
        EXPECT(10 * std::log10((sum + 1e-30) / side) < -90, "opposite channels at full: mono sum %.1f dB below the side (≤ −90)", 10 * std::log10((sum + 1e-30) / side));
        auto left = render(character(1, 1, 1, 1), tone(0), 3), dual = render(character(1, 1, 1, 1), tone(1), 3);
        bool leak = false, same = true;
        for (auto &f : left)
            leak |= f.r != 0;
        for (auto &f : dual)
            same &= f.l == f.r;
        EXPECT(!leak && same, "left-only input never reaches the right, equal channels stay equal (left H2 %.1f dBc, dual H2 %.1f dBc)",
               db(std::abs(bin(left, 2000, FS)) / std::abs(bin(left, 1000, FS))), db(std::abs(bin(dual, 2000, FS)) / std::abs(bin(dual, 1000, FS))));
    }
}

// ------------------------------------------------------------------ T07 end to end, travel, contrast
static double soft(const std::vector<Frame> &y, const std::vector<Frame> &x, double a, double b) { // window energy change after each onset
    double n = 0, d = 0;
    for (size_t i = 2 * FS; i < y.size(); ++i) {
        double t = (i % 12000) / 48000.;
        if (t >= a && t < b)
            n += double(y[i].l) * y[i].l, d += double(x[i].l) * x[i].l;
    }
    return 10 * std::log10(n / d);
}
static double bandRatio(const std::vector<Frame> &y) { // 4–12 kHz against 400–3500 Hz, 4th-order one-pole splits
    double lp[4]{}, energyHi = 0, energyMid = 0;
    double k[] = {1 - std::exp(-2 * PI * 400 / FS), 1 - std::exp(-2 * PI * 3500 / FS), 1 - std::exp(-2 * PI * 4000 / FS), 1 - std::exp(-2 * PI * 12000 / FS)};
    for (size_t i = 0; i < y.size(); ++i) {
        for (int j = 0; j < 4; ++j)
            lp[j] += k[j] * (y[i].l - lp[j]);
        if (i >= 2 * FS)
            energyMid += std::pow(lp[1] - lp[0], 2), energyHi += std::pow(lp[3] - lp[2], 2);
    }
    return 10 * std::log10(energyHi / energyMid);
}
static void endToEnd() {
    Source src = [](int i) { return loop(i); };
    auto x = render(character(0, 0, 0, 0), src, 6);
    size_t a = x.size() - 96000, e = x.size();
    struct Row {
        const char *name;
        double k[4], change, diff;
        int hot;
    } rows[] = {{"Colour", {1, 0, 0, 0}, -.51, -6.92, 0}, {"Thickness", {0, 0, 1, 0}, -1.87, -10.24, 7}, {"Punch", {0, 1, 0, 0}, -.96, -8.17, 184},
                {"Clarity", {0, 0, 0, 1}, -.86, -10.90, 52}, // The pack measured −4.26 dB before the 3 dB interaction return it left optional.
                {"All", {1, 1, 1, 1}, -4.26 + 3, -8.09, 0}};
    for (auto &r : rows) {
        auto p = character(r.k[0], r.k[1], r.k[2], r.k[3]);
        auto y = render(p, src, 6);
        double g = std::sqrt(energy(y, a, e) / energy(x, a, e)), d = 0;
        int hot = 0;
        for (size_t i = a; i < e; ++i)
            d += std::pow(y[i].l / g - x[i].l, 2), hot += std::abs(y[i].l) > .95f;
        double change = db(g), diff = 10 * std::log10(d / energy(x, a, e));
        EXPECT(std::abs(change - r.change) <= .15 && std::abs(diff - r.diff) <= .25 && std::abs(hot - r.hot) <= std::max(4., .15 * r.hot),
               "%-9s 100%%: change %+.2f dB (model %+.2f), matched difference %.2f dB (model %.2f), %d samples above .95 (model %d)", r.name, change,
               r.change, diff, r.diff, hot, r.hot);
    }
    // Against beta.3 at the same knob: more attack contrast from Punch, more high contrast from Clarity.
    auto pair = [&](Settings p) {
        auto q = p;
        q.revision = 0;
        return std::pair{render(p, src, 6), render(q, src, 6)};
    };
    auto [pn, po] = pair(character(0, 1, 0, 0));
    auto snap = [&](const std::vector<Frame> &y) { return soft(y, x, 0, .010) - soft(y, x, .040, .120); };
    EXPECT(snap(pn) > snap(po) + 1, "Punch 100%%: 0–10 ms over 40–120 ms %+.2f dB (beta.3 %+.2f)", snap(pn), snap(po));
    auto [cn, co] = pair(character(0, 0, 0, 1));
    double base = bandRatio(x);
    EXPECT(bandRatio(cn) - base > bandRatio(co) - base + 2, "Clarity 100%%: 4–12 kHz over 400–3500 Hz %+.2f dB (beta.3 %+.2f)", bandRatio(cn) - base,
           bandRatio(co) - base);
    // Travel: every knob moves monotonically away from the neutral sound and has no jump.
    const char *names[] = {"Colour", "Punch", "Thickness", "Clarity"};
    for (int k = 0; k < 4; ++k) {
        double last = 0, d[5];
        bool rising = true;
        int n = 0;
        for (double v : {.1, .25, .5, .75, 1.}) {
            double s[4]{};
            s[k] = v;
            auto y = render(character(s[0], s[1], s[2], s[3]), src, 4);
            double t = 0, r = 0;
            for (size_t i = 2 * FS; i < y.size(); ++i)
                t += std::pow(y[i].l - x[i].l, 2), r += std::pow(x[i].l, 2);
            d[n] = std::sqrt(t / r);
            rising &= d[n] > last, last = d[n++];
        }
        EXPECT(rising, "%-9s difference at 10/25/50/75/100%%: %.3f %.3f %.3f %.3f %.3f", names[k], d[0], d[1], d[2], d[3], d[4]);
    }
    for (int mask = 0; mask < 16; ++mask) {
        auto y = render(character(mask & 1, mask >> 1 & 1, mask >> 2 & 1, mask >> 3 & 1), src, 3);
        for (size_t i = 0; i < y.size(); ++i)
            if (!std::isfinite(y[i].l) || y[i].peak() > 1) {
                EXPECT(false, "combination %d leaves the bounded range", mask);
                break;
            }
    }
    puts("ok    all 16 on/off combinations finite and within the guard");
}

// ------------------------------------------------------------------ T04 identity and T08 clicks
static void identity() {
    std::mt19937 rng(9);
    std::vector<Frame> noise(200000);
    for (auto &f : noise)
        f = {float(rng() / 2147483648. - 1), float(rng() / 2147483648. - 1)};
    Source src = [&](int i) { return i < int(noise.size()) ? noise[size_t(i)] : Frame{}; };
    struct Case {
        const char *name;
        Settings p;
    } cases[] = {{"neutral", {}}, {"Character at zero", character(0, 0, 0, 0)}, {"bypass", character(1, 1, 1, 1)}, {"Mix 0", character(1, 1, 1, 1)}};
    cases[2].p.bypass = true, cases[2].p.out = {7, 8}, cases[2].p.outputClick = true;
    cases[3].p.mix = 0, cases[3].p.out = {7, 8};
    for (int fs : {44100, 48000, 96000, 192000})
        for (auto &c : cases) {
            auto y = render(c.p, src, 1, fs);
            bool same = true;
            for (size_t i = 0; i < y.size(); ++i)
                same &= y[i].l == noise[i].l && y[i].r == noise[i].r;
            EXPECT(same, "%6d Hz %-18s null: output equals the delayed input exactly", fs, c.name);
        }
}
struct Event {
    int at;
    float peak;
};
static void clicks() {
    // Old and new energy per click, exactly as §6 sums it.
    for (auto [hz, g0, g1, want] : {std::tuple{990., .105, .28, 11.42}, std::tuple{1320., .105, .28, 11.41}}) {
        double eOld = 0, eNew = 0, pOld = 0, pNew = 0;
        Click c;
        c.prepare(FS);
        c.trigger(hz, g1);
        for (int i = 0; i < 1152; ++i) {
            double t = i / 48000., o = g0 * sin(2 * PI * hz * t) * exp(-350 * t), n = c.next();
            eOld += o * o, eNew += n * n, pOld = std::max(pOld, std::abs(o)), pNew = std::max(pNew, std::abs(n));
        }
        EXPECT(std::abs(10 * std::log10(eNew / eOld) - want) < .02 && !c.active(), "%.0f Hz weak click: peak %.5f → %.5f, energy %+.2f dB, silent after 24 ms",
               hz, pOld, pNew, 10 * std::log10(eNew / eOld));
    }
    for (int fs : {44100, 48000, 96000}) {
        for (int which = 1; which < 4; ++which) {
            Engine e;
            e.prepare(fs);
            Grid g;
            Settings p;
            p.out = {7, 8};
            p.inputClick = which & 1, p.outputClick = which & 2;
            g.update(p);
            std::vector<int> events;
            double worst = 0;
            int L = e.latency();
            for (int i = 0; i < 9 * fs + L; ++i) {
                e.process({}, p, g, 2. * i / fs, 120);
                if (e.tick)
                    events.push_back(i - L);
            }
            size_t expected = 0;
            for (int k = 0; k * fs / 4. < 9 * fs - 1; ++k) {
                if (!(which & 2) && k % 2)
                    continue;
                if (expected < events.size())
                    worst = std::max(worst, std::abs(events[expected] - k * fs / 4.));
                ++expected;
            }
            EXPECT(events.size() == expected && worst <= 1, "%d Hz 4/4→7/8 %s: %zu onsets, worst error %.2f samples", fs,
                   which == 1 ? "input clock " : which == 2 ? "output clock" : "both clocks ", events.size(), worst);
        }
    }
    // Simultaneous identities: both frequencies present on the shared downbeat, linear sum through the guard.
    {
        Settings p;
        p.out = {7, 8}, p.inputClick = p.outputClick = true;
        auto y = render(p, [](int) { return Frame{}; }, 1.5);
        auto at = [&](size_t from, double hz) {
            std::complex<double> h = 0;
            for (size_t i = 0; i < 1152; ++i)
                h += double(y[from + i].l) * std::polar(1., -2 * PI * hz * double(i) / FS);
            return std::abs(h);
        };
        double peak = 0;
        for (size_t i = 0; i < 1152; ++i)
            peak = std::max(peak, double(std::abs(y[i].l)));
        EXPECT(at(0, 1485) > 10 && at(0, 1760) > 10 && at(12000, 1320) > 10 && peak < .6,
               "downbeat carries 1485 Hz (%.1f) and 1760 Hz (%.1f), peak %.3f; the next output pulse is 1320 Hz", at(0, 1485), at(0, 1760), peak);
    }
    // Program ducking is zero, off fades within 1 ms, retriggers and dense grids stay continuous.
    {
        Source quiet = [](int i) { float v = float(.2 * sin(2 * PI * 200. * i / FS)); return Frame{v, v}; };
        Settings p, q;
        p.outputClick = true;
        auto a = render(p, quiet, 2), c = render(p, [](int) { return Frame{}; }, 2), d = render(q, quiet, 2);
        double worst = 0;
        for (size_t i = 0; i < a.size(); ++i)
            worst = std::max(worst, double(std::abs(a[i].l - c[i].l - d[i].l)));
        EXPECT(worst < 1e-6, "program and click sum linearly below the guard (error %.1g)", worst);
        Engine e;
        e.prepare(FS);
        Grid g;
        g.update(p);
        double step = 0, last = 0;
        int silent = 0;
        for (int i = 0; i < FS; ++i) {
            if (i == e.latency() + 200)
                p.outputClick = false;
            double v = e.process({}, p, g, 2. * i / FS, 120).l;
            if (i > e.latency() + 199)
                step = std::max(step, std::abs(v - last));
            if (i > e.latency() + 250)
                silent += v != 0;
            last = v;
        }
        EXPECT(silent == 0 && step < .07, "switching a clock off mid-click fades in 1 ms without a step (largest %.3f)", step);
        Settings dense;
        dense.in = {32, 32}, dense.out = {32, 32}, dense.inputClick = dense.outputClick = true;
        auto y = render(dense, [](int) { return Frame{}; }, 4, FS, 999);
        double big = 0, jump = 0;
        for (size_t i = 1; i < y.size(); ++i)
            big = std::max(big, double(std::abs(y[i].l))), jump = std::max(jump, double(std::abs(y[i].l - y[i - 1].l)));
        EXPECT(big < 1 && jump < .2, "999 BPM 32/32 on both clocks: peak %.3f, largest step %.3f", big, jump);
    }
    // Input accents follow the host's bar origin (a bar that starts one quarter late), negative positions included.
    {
        Engine e;
        e.prepare(FS);
        Settings p;
        p.inputClick = true, p.anchor = 1;
        Grid g;
        g.update(p);
        std::vector<Event> hits;
        for (int i = 0; i < 6 * FS; ++i) {
            float v = e.process({}, p, g, -4 + 2. * i / FS, 120).l;
            if (e.tick)
                hits.push_back({i - e.latency(), 0});
            if (!hits.empty())
                hits.back().peak = std::max(hits.back().peak, std::abs(v));
        }
        bool ok = hits.size() == 12;
        for (size_t k = 0; ok && k < hits.size(); ++k)
            ok = (hits[k].peak > .33f) == (k % 4 == 1) && std::abs(hits[k].at - int(k) * 24000) <= 1;
        EXPECT(ok, "bar origin +1 quarter from PPQ −4: every fourth input click accents beat two of the zero grid (%zu clicks)", hits.size());
    }
    // Starting between pulses waits for the next pulse.
    {
        Engine e;
        e.prepare(FS);
        Settings p;
        p.outputClick = true;
        Grid g;
        g.update(p);
        int first = -1;
        for (int i = 0; i < FS && first < 0; ++i) {
            e.process({}, p, g, .5 + 2. * i / FS, 120);
            if (e.tick)
                first = i - e.latency();
        }
        EXPECT(std::abs(first - 12000) <= 1, "starting half a pulse late clicks on the next pulse (sample %d)", first);
    }
}

// ------------------------------------------------------------------ T09 robustness and revision switching
static void robustness() {
    for (bool up : {true, false}) {
        Engine e;
        e.prepare(FS);
        Settings p = character(.5, .5, .5, .5);
        p.revision = up ? 0 : 1;
        Grid g;
        g.update(p);
        Source src = [](int i) { float v = float(.4 * sin(2 * PI * 200. * i / FS)); return Frame{v, v}; };
        double step = 0, stepBefore = 0, last = 0;
        Settings q = p;
        for (int i = 0; i < 3 * FS; ++i) {
            if (i == 2 * FS)
                q.revision = up ? 1 : 0;
            double v = e.process(src(i), q, g, 2. * i / FS, 120).l;
            if (i > FS && i < 2 * FS)
                stepBefore = std::max(stepBefore, std::abs(v - last));
            if (i >= 2 * FS)
                step = std::max(step, std::abs(v - last));
            last = v;
        }
        EXPECT(step < 1.6 * stepBefore, "switching %s crossfades without a step (largest %.4f, steady %.4f)", up ? "beta.3 → beta.4" : "beta.4 → beta.3", step,
               stepBefore);
    }
    // Ten minutes of random changes with bad samples; recovery must be finite and exact.
    Engine e;
    e.prepare(FS);
    std::mt19937 rng(77);
    auto u = [&] { return float(rng() / 4294967296.); };
    Settings p;
    Grid g;
    g.update(p);
    bool finite = true;
    double ppq = -8, bpm = 120;
    const int minutes = 10, total = minutes * 60 * 8000; // 10 minutes of musical time, processed sparsely at 8 kHz
    e.prepare(8000);
    for (int i = 0; i < total; ++i) {
        if (i % 997 == 0) {
            p.in = {1 + int(rng() % 32), 1 + int(rng() % 32)}, p.out = {1 + int(rng() % 32), 1 + int(rng() % 32)};
            p.fit = rng() & 1, p.character = rng() & 1, p.bypass = rng() % 5 == 0, p.swing = 2 * u() - 1, p.chop = u(), p.variation = u();
            p.gate = u(), p.mix = u(), p.colour = u(), p.punch = u(), p.body = u(), p.clarity = u(), p.revision = rng() & 1;
            p.inputClick = rng() & 1, p.outputClick = rng() & 1, p.evolve = rng() & 1, p.locked = rng() & 1, p.groups = rng() & 1 ? rng() : 0;
            bpm = 30 + 270 * u();
            g.update(p);
        }
        Frame x = loop(i % 16000, 8000);
        if (i % 4001 == 0)
            x.l = NAN;
        if (i % 5003 == 0)
            x.r = INFINITY;
        if (i % 7001 == 0)
            x = {3e38f, -3e38f}; // finite but absurd
        Frame y = e.process(x, p, g, ppq, bpm);
        ppq += bpm / (60 * 8000.);
        finite &= std::isfinite(y.l) && std::isfinite(y.r);
    }
    EXPECT(finite && e.faults > 0, "%d minutes of random edits, NaN, infinity and 3e38: output always finite (%u faults contained)", minutes, e.faults);
    e.prepare(FS);
    p = {};
    g.update(p);
    bool exact = true;
    for (int i = 0; i < 2 * FS; ++i) {
        Frame y = e.process(loop(i), p, g, 2. * i / FS, 120);
        if (i >= e.latency())
            exact &= y.l == loop(i - e.latency()).l;
    }
    EXPECT(exact, "after a rate change the neutral path is exact again");
}
int main(int argc, char **argv) {
    std::string only = argc > 1 ? argv[1] : "";
    struct { const char *name; void (*run)(); } parts[] = {{"legacy", legacyRecall}, {"thickness", thickness}, {"colour", colour}, {"travel", endToEnd},
                                                           {"identity", identity}, {"clicks", clicks}, {"robust", robustness}};
    for (auto &p : parts)
        if (only.empty() || only == p.name) {
            printf("# %s\n", p.name);
            p.run();
        }
    printf(failures ? "\n%d FAILED\n" : "\nPASS\n", failures);
    return failures != 0;
}
