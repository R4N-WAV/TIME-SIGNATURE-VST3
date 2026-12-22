// Ablations of the beta.4 Character (Data Pack §§4.2, 5.2, 5.3). Not a gate: it prints the comparisons that the
// tuning decisions in docs/beta4/README.md refer to.
//   g++ -std=c++20 -O3 tests/study.cpp -o build/study && build/study
#define RINGO_STUDY
#include "material.h"
#include <complex>
#include <cstdio>
using namespace ringo;
using std::vector;
static vector<Frame> render(Settings p, const vector<Frame> &x) {
    static Engine e;
    e.prepare(48000);
    Grid g;
    g.update(p);
    vector<Frame> y;
    int L = e.latency();
    for (int i = 0; i < int(x.size()) + L; ++i) {
        Frame f = e.process(i < int(x.size()) ? x[size_t(i)] : Frame{}, p, g, i / 24000., 120);
        if (i >= L)
            y.push_back(f);
    }
    return y;
}
static Settings knobs(double c, double p, double b, double h) {
    Settings s;
    s.character = true, s.colour = float(c), s.punch = float(p), s.body = float(b), s.clarity = float(h);
    return s;
}
static double level(const vector<Frame> &y) {
    double s = 0;
    for (size_t i = 96000; i < y.size(); ++i)
        s += double(y[i].l) * y[i].l + double(y[i].r) * y[i].r;
    return 10 * std::log10(s / 2 / double(y.size() - 96000) + 1e-30);
}
static double guard(const vector<Frame> &y) { // share of frames inside the safety knee, percent
    double n = 0;
    for (size_t i = 96000; i < y.size(); ++i)
        n += y[i].peak() > .95f;
    return 100 * n / double(y.size() - 96000);
}
static double line(const vector<Frame> &y, double hz) {
    std::complex<double> h = 0;
    size_t s = y.size() - 72000; // stay clear of the end of the tone
    for (size_t i = 0; i < 48000; ++i)
        h += double(y[s + i].l) * std::polar(1., -2 * M_PI * std::fmod(hz * double(i) / 48000, 1.));
    return 20 * std::log10(std::abs(h) / 24000 + 1e-30);
}
int main() {
    puts("# Thickness: isolated 180 Hz burst, onset (0-10 ms) and body (40-120 ms) change in dB");
    auto burst = [](const char *name) {
        Body b;
        b.prepare(48000);
        double in[2]{}, out[2]{};
        for (int i = 0; i < 144000; ++i) {
            double j = (i % 12000) / 48000.;
            float v = float(.45 * exp(-19 * j) * sin(2 * M_PI * 180 * i / 48000));
            Frame y = b.step({v, v}, 1, 0);
            int w = j < .010 ? 0 : j >= .040 && j < .120 ? 1 : -1;
            if (i >= 96000 && w >= 0)
                in[w] += v * v, out[w] += y.l * y.l;
        }
        double a = 10 * log10(out[0] / in[0]), c = 10 * log10(out[1] / in[1]);
        printf("%-34s onset %+6.3f  body %+6.3f  body/onset %+6.3f\n", name, a, c, c - a);
    };
    const Tuning stock = tune;
    burst("shipped controller");
    tune.compress = 0;
    burst("fixed lift only");
    tune = stock;
    for (double &x : tune.lift)
        x = 0;
    burst("no fixed lift");
    for (double &x : tune.rec)
        x = 0;
    burst("compression only");
    tune = stock;
    for (double a : {1., 2., 4.})
        for (double r : {20., 22., 40., 65.}) {
            tune.bodyAttack = a, tune.bodyRelease = r;
            char n[64];
            snprintf(n, sizeof n, "body attack %.0f ms, release %.0f ms", a, r);
            burst(n);
        }
    tune = stock;
    for (double r : {1.05, 1.14, 1.35}) {
        tune.rec[1] = r;
        char n[64];
        snprintf(n, sizeof n, "body recovery %.2f", r);
        burst(n);
    }
    tune = stock;

    puts("\n# All four knobs at 100 %: level change against dry in dB / frames in the safety knee in %");
    struct Variant {
        const char *name;
        Tuning t;
    };
    vector<Variant> v = {{"shipped before interaction", stock}};
    v[0].t.interaction = 0;
    for (double c : {0., 3., 4.}) {
        v.push_back({c == 0 ? "no compensation" : c == 3 ? "compensation 3 dB" : "compensation 4 dB", v[0].t});
        v.back().t.comp = c;
    }
    v.push_back({"compensation envelope +32", v[0].t}), v.back().t.compDelay = 32;
    v.push_back({"interaction 1.5 dB", v[0].t}), v.back().t.interaction = 1.5;
    v.push_back({"interaction 3 dB", v[0].t}), v.back().t.interaction = 3;
    printf("%-28s", "");
    for (auto &m : materials())
        printf("%14s", m.name);
    puts("");
    vector<vector<Frame>> src;
    for (auto &m : materials())
        src.push_back(material(m.kind, 6));
    for (auto &k : v) {
        tune = k.t;
        printf("%-28s", k.name);
        for (auto &x : src) {
            auto y = render(knobs(1, 1, 1, 1), x);
            printf("  %+5.2f/%5.2f%%", level(y) - level(x), guard(y));
        }
        puts("");
    }
    tune = stock;
    printf("%-28s", "beta.3 Character");
    for (auto &x : src) {
        auto p = knobs(1, 1, 1, 1);
        p.revision = 0;
        auto y = render(p, x);
        printf("  %+5.2f/%5.2f%%", level(y) - level(x), guard(y));
    }
    printf("\n%-28s", "defaults 25/30/23/12");
    for (auto &x : src) {
        auto y = render(knobs(.25, .30, .23, .12), x);
        printf("  %+5.2f/%5.2f%%", level(y) - level(x), guard(y));
    }
    puts("\n\n# Colour 100 %: two tones at -12 dBFS each, difference and sum products in dBFS");
    auto two = [](double a, double b) {
        vector<Frame> x(144000);
        for (size_t i = 0; i < x.size(); ++i) {
            float s = float(.2512 * (sin(2 * M_PI * std::fmod(a * double(i) / 48000, 1.)) + sin(2 * M_PI * std::fmod(b * double(i) / 48000, 1.))));
            x[i] = {s, s};
        }
        return x;
    };
    auto hard = two(997, 1201), wide = two(60, 7000);
    for (double e : {0., .12, .22}) {
        tune.even = e;
        auto a = render(knobs(1, 0, 0, 0), hard), b = render(knobs(1, 0, 0, 0), wide);
        printf("even %.2f  997+1201: f2-f1 204 Hz %7.2f  2f1-f2 793 Hz %7.2f  2f2-f1 1405 Hz %7.2f  f1+f2 %7.2f | 60+7000: 6940 Hz %7.2f  6880 Hz %7.2f  60 Hz %7.2f\n",
               e, line(a, 204), line(a, 793), line(a, 1405), line(a, 2198), line(b, 6940), line(b, 6880), line(b, 60));
    }
    tune = stock;
    puts("\n# Even term on opposite channels (0.25 peak, 1 kHz, Colour 100 %): mono sum against side");
    for (bool on : {false, true}) {
        tune.correlation = on;
        vector<Frame> x(144000);
        for (size_t i = 0; i < x.size(); ++i) {
            float s = float(.25 * sin(2 * M_PI * 1000. * double(i) / 48000));
            x[i] = {s, -s};
        }
        auto y = render(knobs(1, 0, 0, 0), x);
        double m = 0, d = 0;
        for (size_t i = 96000; i < y.size(); ++i)
            m += pow(y[i].l + y[i].r, 2), d += pow(y[i].l - y[i].r, 2);
        printf("correlation safeguard %-3s  %7.2f dB\n", on ? "on" : "off", 10 * log10(m / d + 1e-30));
    }
    tune = stock;
    puts("\n# Drive: worst line of the 17984 Hz -6 dBFS fixture (6336 Hz)");
    for (double d : {8., 11.}) {
        tune.drive = d;
        vector<Frame> x(144000);
        for (size_t i = 0; i < x.size(); ++i) {
            float s = float(.50118723 * sin(2 * M_PI * std::fmod(17984. * double(i) / 48000, 1.)));
            x[i] = {s, s};
        }
        printf("d = 1 + %2.0fc   %7.2f dBFS\n", d, line(render(knobs(1, 0, 0, 0), x), 6336));
    }
}
