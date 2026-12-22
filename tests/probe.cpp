// Deterministic reproduction probes for the Ringo engine (Data Pack §1.1, §6.1, §10.1).
// The same file compiles against beta.1/beta.2 and beta.3 because the Settings/Grid/Engine
// surface is unchanged. Results are printed as stable "key value" lines for diffing.
//
//   g++ -std=c++20 -O3 -Isrc tests/probe.cpp -o build/probe && build/probe [outdir]
//
// Fixture: tests/engine.cpp's loop(i, 48000) including its inverted right channel, ppq 0,
// 120 BPM, input 4/4, no clicks, seed 1, Mix 100%. 12 s after latency compensation.
#include "../src/Engine.h"
#include <cmath>
#include <complex>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>
using namespace ringo;

static Frame loop(int i, int fs) {
    int k = i / (fs / 4) % 8;
    double t = (i % (fs / 4)) / double(fs);
    double z = (randomize(i % (2 * fs)) / 2147483648. - 1);
    float v = float(.15 * z * exp(-50 * t) +
                    (k % 4 == 0 || k == 5 ? .71 * sin(340 * t + 9 * (1 - exp(-80 * t))) * exp(-13 * t)
                     : k % 4 == 2         ? .44 * (z + sin(1070 * t)) * exp(-26 * t)
                                          : .06 * z * exp(-70 * t)));
    return {v, -v};
}

struct Render {
    std::vector<float> l, r;
    int cuts = 0, cutsLate = 0;
};
static const int FS = 48000;
static Engine engine;
static bool prepared = false;
static const char *outdir = nullptr;
static int revision = 1; // RINGO_REVISION=0 reproduces the beta.3 numbers

template <class Source> static Render render(Settings p, Source src, double seconds = 12, double bpm = 120) {
    if (!prepared) {
        engine.prepare(FS);
        prepared = true;
    }
    p.revision = revision;
    engine.reset();
    Grid g;
    g.update(p);
    int L = engine.latency();
    int n = int(seconds * FS);
    Render out;
    out.l.reserve(n);
    double spq = FS * 60. / bpm;
    for (int i = 0; i < n + L; ++i) {
        Frame y = engine.process(src(i), p, g, i / spq, bpm);
        if (engine.cut) {
            ++out.cuts;
            if (i - L >= 4 * FS)
                ++out.cutsLate;
        }
        if (i >= L) {
            out.l.push_back(y.l);
            out.r.push_back(y.r);
        }
    }
    return out;
}
static Render render(Settings p) { return render(p, [](int i) { return loop(i, FS); }); }

static bool equal(const std::vector<float> &a, const std::vector<float> &b, size_t from = 0) {
    for (size_t i = from; i < a.size(); ++i)
        if (a[i] != b[i])
            return false;
    return true;
}
static long lastUnequal(const std::vector<float> &a, const std::vector<float> &b) {
    for (long i = long(a.size()) - 1; i >= 0; --i)
        if (a[i] != b[i])
            return i;
    return -1;
}
// Δ = 20 log10 || x/||x|| − y/||y|| ||. Positive scale nulls, polarity does not.
static double separation(const std::vector<float> &a, const std::vector<float> &b, size_t from) {
    double na = 0, nb = 0;
    for (size_t i = from; i < a.size(); ++i)
        na += double(a[i]) * a[i], nb += double(b[i]) * b[i];
    na = std::sqrt(na), nb = std::sqrt(nb);
    if (na == 0 || nb == 0)
        return NAN;
    double e = 0;
    for (size_t i = from; i < a.size(); ++i) {
        double d = a[i] / na - b[i] / nb;
        e += d * d;
    }
    return 10 * std::log10(e + 1e-300);
}
static double rmsDB(const std::vector<float> &a, size_t from) {
    double s = 0;
    for (size_t i = from; i < a.size(); ++i)
        s += double(a[i]) * a[i];
    return 10 * std::log10(s / double(a.size() - from) + 1e-300);
}
static void save(const std::string &name, const Render &r) {
    if (!outdir)
        return;
    auto f = fopen((std::string(outdir) + "/" + name + ".f32").c_str(), "wb");
    if (!f)
        return;
    for (size_t i = 0; i < r.l.size(); ++i) {
        fwrite(&r.l[i], 4, 1, f);
        fwrite(&r.r[i], 4, 1, f);
    }
    fclose(f);
}
static void pair(const char *name, const Render &a, const Render &b) {
    const size_t late = 4 * FS;
    printf("%-36s full %-5s late %-5s lastDiff %7ld cuts %d/%d late %d/%d  delta %+.3f dB  rms %+.3f dB\n",
           name, equal(a.l, b.l) ? "EXACT" : "diff", equal(a.l, b.l, late) ? "EXACT" : "diff",
           lastUnequal(a.l, b.l), a.cuts, b.cuts, a.cutsLate, b.cutsLate, separation(a.l, b.l, late),
           rmsDB(b.l, late) - rmsDB(a.l, late));
}
// Harmonic level of bin k·f relative to the fundamental over the last second (exact bins).
static double harmonic(const std::vector<float> &x, double f, int k) {
    size_t n = FS, start = x.size() - n;
    std::complex<double> h1 = 0, hk = 0;
    for (size_t i = 0; i < n; ++i) {
        double t = double(start + i) / FS;
        h1 += double(x[start + i]) * std::polar(1., -2 * M_PI * f * t);
        hk += double(x[start + i]) * std::polar(1., -2 * M_PI * f * k * t);
    }
    return 20 * std::log10(std::abs(hk) / std::abs(h1) + 1e-300);
}
static double fundamentalDB(const std::vector<float> &x, double f) {
    size_t n = FS, start = x.size() - n;
    std::complex<double> h = 0;
    for (size_t i = 0; i < n; ++i)
        h += double(x[start + i]) * std::polar(1., -2 * M_PI * f * double(start + i) / FS);
    return 20 * std::log10(2 * std::abs(h) / n);
}

int main(int argc, char **argv) {
    if (argc > 1)
        outdir = argv[1];
    if (auto *r = getenv("RINGO_REVISION"))
        revision = atoi(r);
    Settings init;
    auto meter = [](Settings p, int n, int d, bool fit) {
        p.out = {n, d};
        p.fit = fit;
        return p;
    };
    puts("# Ringo probe · 48 kHz · 120 BPM · input 4/4 · 12 s after latency · late = final 8 s");
    printf("latency %d\n", (engine.prepare(FS), prepared = true, engine.latency()));
    {
        auto a = render(meter(init, 4, 4, false)), b = render(meter(init, 4, 4, true));
        pair("4/4 Tempo vs Bar", a, b);
        save("init", a);
        auto c = render(meter(init, 8, 8, false)), d = render(meter(init, 8, 8, true));
        pair("8/8 Tempo vs Bar", c, d);
    }
    {
        auto a = render(meter(init, 7, 8, false)), b = render(meter(init, 7, 8, true));
        pair("7/8 Tempo vs Bar", a, b);
        save("7-8-tempo", a);
        save("7-8-bar", b);
        auto c = render(meter(init, 8, 12, false)), d = render(meter(init, 8, 12, true));
        pair("8/12 Tempo vs Bar", c, d);
    }
    for (bool fit : {false, true}) {
        auto p = meter(init, 7, 8, fit);
        auto a = render(p);
        p.groups = 41;
        auto b = render(p);
        pair(fit ? "7/8 Bar Auto vs 3+2+2" : "7/8 Tempo Auto vs 3+2+2", a, b);
        save(std::string("7-8-") + (fit ? "bar" : "tempo") + "-322", b);
        p.groups = 37;
        auto c = render(p);
        pair(fit ? "7/8 Bar Auto vs 2+3+2" : "7/8 Tempo Auto vs 2+3+2", a, c);
    }
    {
        auto p = meter(init, 7, 8, false);
        p.swing = .8f;
        auto a = render(p);
        p.groups = 41;
        auto b = render(p);
        pair("7/8 Tempo swing+80 Auto vs 3+2+2", a, b);
    }
    {
        auto p = init;
        p.variation = .25f;
        p.seed = 7920;
        auto a = render(p);
        p.seed = 15839;
        auto b = render(p);
        pair("4/4 V25 seed 7920 vs 15839", a, b);
        save("seed-7920", a);
        save("seed-15839", b);
    }
    {
        auto p = init;
        auto a = render(p);
        p.evolve = true;
        auto b = render(p);
        pair("Init Evolve off vs on (V0)", a, b);
    }
    {
        auto p = init;
        p.chop = .29f;
        auto a = render(p);
        p.chop = .47f;
        auto b = render(p);
        pair("4/4 Chop 29% vs 47%", a, b);
        p.chop = .5f;
        auto c = render(p);
        p.chop = .75f;
        auto d = render(p);
        pair("4/4 Chop 50% vs 75%", c, d);
    }
    {
        auto a = render(init);
        auto p = init;
        p.character = true;
        auto b = render(p);
        pair("Init vs Character 25/30/23/12", a, b);
        save("character-default", b);
    }
    {
        auto p = init;
        p.in = {1, 32};
        p.out = {32, 32};
        p.fit = true;
        p.chop = 1;
        auto a = render(p);
        printf("%-36s cuts %d (12 s)\n", "1/32 -> 32/32 Bar Chop 8x", a.cuts);
    }
    // Character on a −18 dBFS peak 1 kHz sine, same on L/R, neutral timing, other knobs zero.
    auto sine = [](int i) {
        float v = float(std::pow(10., -18 / 20.) * std::sin(2 * M_PI * 1000. * i / FS));
        return Frame{v, v};
    };
    for (float c : {0.f, .25f, .5f, .75f, 1.f}) {
        Settings p = init;
        p.character = true;
        p.colour = c;
        p.punch = p.body = p.clarity = 0;
        auto r = render(p, sine);
        Settings off = init;
        auto ref = render(off, sine);
        printf("colour %3.0f%%  H2 %7.2f dBc  H3 %7.2f dBc  H5 %7.2f dBc  fund change %+.3f dB\n", c * 100,
               harmonic(r.l, 1000, 2), harmonic(r.l, 1000, 3), harmonic(r.l, 1000, 5),
               fundamentalDB(r.l, 1000) - fundamentalDB(ref.l, 1000));
    }
    // Alias check (§6.3): coherent 17984 Hz sine at −6 dBFS peak, Colour 100 %, final 24000 samples,
    // rectangular DFT magnitude 2|X|/N on a 2 Hz grid, 20 Hz…20 kHz excluding ±12 Hz around the carrier
    // and its odd harmonics folded into band.
    {
        auto hot = [](int i) {
            float v = float(std::pow(10., -6 / 20.) * std::sin(2 * M_PI * 17984. * i / FS));
            return Frame{v, v};
        };
        Settings p = init;
        p.character = true;
        p.colour = 1;
        p.punch = p.body = p.clarity = 0;
        auto r = render(p, hot, 2);
        size_t N = 24000, start = r.l.size() - N;
        double worst = -400, worstHz = 0;
        for (double f = 20; f <= 20000; f += 2) {
            if (std::abs(f - 17984) <= 12)
                continue;
            std::complex<double> acc = 0, w = std::polar(1., -2 * M_PI * f / FS), z = 1;
            for (size_t i = 0; i < N; ++i, z *= w)
                acc += double(r.l[start + i]) * z;
            double dbfs = 20 * std::log10(2 * std::abs(acc) / N + 1e-300);
            if (dbfs > worst)
                worst = dbfs, worstHz = f;
        }
        printf("alias 17984 Hz -6 dBFS Colour 100%%: worst in-band line %.2f dBFS at %.0f Hz\n", worst, worstHz);
    }
}
