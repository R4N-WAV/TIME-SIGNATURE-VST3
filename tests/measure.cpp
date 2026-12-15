#include "../src/Engine.h"
#include <cstdio>
#include <cstdlib>
#include <cassert>
#include <iostream>
#include <chrono>
#include <algorithm>
#include <vector>
using namespace ringo;
int main(int argc, char **argv) {
    Engine e;
    e.prepare(48000);
    Grid g;
    Settings p;
    p.out = {7, 8};
    g.update(p);
    const int L = e.latency();
    double delta = 0;
    for (int pass = 0; pass < 4; pass++) {
        e.reset();
        double difference = 0;
        for (int i = 0; i < 96000 + L; i++) {
            auto x = [](int t) { return t < 0 ? 0.f : .08f * (1 + t / 12000); };
            float out = e.process({x(i), x(i)}, p, g, i / 24000., 120).l;
            difference += std::abs(out - x(i - L));
        }
        if (pass)
            assert(difference == delta);
        delta = difference;
    }
    assert(delta > 1000);
    std::cout << "First bar absolute difference sum after reset: " << delta << " (4 identical runs)\n";
    for (bool fit : {false, true}) {
        e.reset();
        p.fit = fit;
        p.outputClick = true;
        p.out = {8, 12};
        g.update(p);
        int ticks = 0;
        for (int i = 0; i < 48000 * 24 + L; ++i) {
            e.process({}, p, g, i / 24000., 120);
            if (e.tick) {
                assert(i == L + ticks * (fit ? 12000 : 8000));
                ++ticks;
            }
        }
        std::cout << "8/12 " << (fit ? "Bar" : "Tempo") << " ticks: " << ticks << "\n";
        assert(ticks == (fit ? 96 : 144));
    }
    std::vector<Frame> loop;
    if (argc > 1) {
        FILE *in = fopen(argv[1], "rb");
        assert(in);
        Frame v;
        while (fread(&v, sizeof v, 1, in))
            loop.push_back(v);
        fclose(in);
    } else {
        // No external loop: the synthetic drum loop of tests/engine.cpp, stereo-decorrelated.
        for (int i = 0; i < 4 * 48000; ++i) {
            int k = i / 12000 % 8;
            double t = (i % 12000) / 48000.;
            double z = randomize(i % 96000) / 2147483648. - 1;
            float v = float(.15 * z * exp(-50 * t) +
                            (k % 4 == 0 || k == 5 ? .71 * sin(340 * t + 9 * (1 - exp(-80 * t))) * exp(-13 * t)
                             : k % 4 == 2         ? .44 * (z + sin(1070 * t)) * exp(-26 * t)
                                                  : .06 * z * exp(-70 * t)));
            loop.push_back({v, .8f * v});
        }
    }
    assert(loop.size() > 96000);
    for (int preset = 0; preset < 5; ++preset) {
        p = {};
        if (preset)
            p.out = {7, 8};
        if (preset == 2) {
            p.out = {11, 8};
            p.chop = .5;
            p.swing = .23;
            p.variation = .33;
            p.gate = .9;
            p.character = true;
        }
        if (preset == 4) { // worst normal case: dense meter, Character at maximum, all rhythm stages
            p.out = {13, 8};
            p.chop = 1;
            p.swing = .4;
            p.variation = .7;
            p.gate = .5;
            p.character = true;
            p.colour = p.punch = p.body = p.clarity = 1;
        }
        if (preset == 3) {
            p.out = {8, 12};
            p.fit = true;
            p.swing = -.1;
            p.chop = .36;
        }
        g.update(p);
        e.reset();
        Frame last{};
        float peak = 0, step = 0, edge = 0;
        double energy = 0;
        std::vector<double> times;
        for (int block = 0; block < 2000; ++block) {
            auto start = std::chrono::steady_clock::now();
            for (int j = 0; j < 512; j++) {
                int i = block * 512 + j;
                auto x = loop[i % loop.size()];
                auto y = e.process(x, p, g, i / 30000., 96);
                assert(std::isfinite(y.l) && std::isfinite(y.r));
                auto change = (y - last).peak();
                last = y;
                peak = std::max(peak, y.peak());
                step = std::max(step, change);
                if (e.cut)
                    edge = std::max(edge, change);
                energy += y.l * y.l + y.r * y.r;
            }
            times.push_back(
                std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - start)
                    .count());
        }
        std::sort(times.begin(), times.end());
        printf("%d/%d%s peak %.5f RMS %.5f max step %.5f max step at marker %.5f median %.2fus p95 %.2fus "
               "p99 %.2fus p99.9 %.2fus max %.2fus (budget 10667us)\n",
               p.out.n, p.out.d, p.character ? " char" : "", peak, sqrt(energy / (2000 * 1024)), step, edge,
               times[1000], times[1900], times[1980], times[1998], times.back());
    }
}
