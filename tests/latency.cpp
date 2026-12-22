// One engine variant of tests/latency.py: renders the Data Pack §3 cases and a wider set and prints one line per case
// and the compared samples to a raw float file.
#include "Engine.h" // the variant directory comes first on the include path
#include "material.h"
#include <cstdio>
#include <cstdlib>
#include <string>
#ifndef RINGO_STARVED
static long starved = 0;
#endif
using namespace ringo;
static const int FS = 48000;
static Frame loop(int i, int fs) { // tests/probe.cpp
    int k = i / (fs / 4) % 8;
    double t = (i % (fs / 4)) / double(fs);
    double z = (randomize(i % (2 * fs)) / 2147483648. - 1);
    float v = float(.15 * z * exp(-50 * t) +
                    (k % 4 == 0 || k == 5 ? .71 * sin(340 * t + 9 * (1 - exp(-80 * t))) * exp(-13 * t)
                     : k % 4 == 2         ? .44 * (z + sin(1070 * t)) * exp(-26 * t)
                                          : .06 * z * exp(-70 * t)));
    return {v, -v};
}
int main(int argc, char **argv) {
    FILE *out = std::fopen(argv[1], "wb");
    static Engine e;
    e.prepare(FS);
    int cases = 0;
    auto run = [&](const char *set, Settings p, double bpm, auto src) {
        e.reset();
        Grid g;
        g.update(p);
        long s0 = starved;
        int L = e.latency();
        std::vector<float> y;
        for (int i = 0; i < 8 * FS + L; ++i) {
            Frame f = e.process(src(i), p, g, i * bpm / (60. * FS), bpm);
            if (i >= L + 4 * FS)
                y.push_back(f.l);
        }
        std::fwrite(y.data(), 4, y.size(), out);
        std::printf("%s %d/%d swing %.1f fit %d chop %.2f %.0f BPM | %ld\n", set, p.out.n, p.out.d, p.swing, p.fit, p.chop, bpm, starved - s0);
        ++cases;
    };
    auto fade = [](int i) { return loop(i, FS) * float(.4 + .6 * i / (8. * FS)); };
    auto plain = [](int i) { return loop(i, FS); };
    for (int s = 0; s < 3; ++s)
        for (Meter m : {Meter{7, 8}, Meter{8, 12}, Meter{13, 16}})
            for (float sw : {0.f, .8f})
                for (bool fit : {false, true}) {
                    Settings p;
                    p.out = m, p.swing = sw, p.fit = fit, p.variation = .35f, p.chop = s ? .88f : .52f;
                    if (s == 0)
                        run("A", p, 120, plain);
                    else
                        run(s == 1 ? "B" : "C", p, s == 1 ? 173 : 245, fade);
                }
    if (argc > 2)
        for (int kind : {1, 2, 5}) {
            auto x = material(kind, 9);
            for (double bpm : {92., 139., 174., 300.})
                for (Meter m : {Meter{5, 4}, Meter{7, 8}, Meter{13, 16}})
                    for (float c : {.35f, .7f}) {
                        Settings p;
                        p.out = m, p.chop = c, p.variation = .2f, p.swing = .3f;
                        run(materials()[size_t(kind)].name, p, bpm, [&](int i) { return x[size_t(i)]; });
                    }
        }
    // Random settings on the same loop: the search for a counterexample. LCG so every variant sees the same list.
    uint32_t z = 12345;
    auto pick = [&](int n) { return int((z = z * 1664525u + 1013904223u) >> 8) % n; };
    if (argc > 2)
        for (int k = 0; k < 600; ++k) {
            const int den[] = {4, 4, 8, 8, 16, 12};
            Settings p;
            p.out = {2 + pick(14), den[pick(6)]}, p.in = {2 + pick(7), den[pick(4)]};
            p.swing = float(pick(17) - 8) / 10, p.fit = pick(3) == 0, p.variation = float(pick(5)) / 5;
            p.chop = float(pick(5)) / 4, p.anchor = pick(4) ? 0 : pick(16) / 16.;
            run("random", p, 60 + pick(241), plain);
        }
    std::fclose(out);
}
