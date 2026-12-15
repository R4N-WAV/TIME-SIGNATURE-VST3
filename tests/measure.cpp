#include "../src/Engine.h"
#include <cstdio>
#include <cstdlib>
#include <cassert>
#include <iostream>
#include <chrono>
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
    if (argc == 1)
        return 0;
    FILE *in = fopen(argv[1], "rb");
    assert(in);
    std::vector<Frame> loop;
    Frame v;
    while (fread(&v, sizeof v, 1, in))
        loop.push_back(v);
    fclose(in);
    assert(loop.size() > 96000);
    for (int preset = 0; preset < 4; ++preset) {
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
        printf("%d/%d peak %.5f RMS %.5f max step %.5f max step at marker %.5f median %.2fus p99 %.2fus "
               "max %.2fus\n",
               p.out.n, p.out.d, peak, sqrt(energy / (2000 * 1024)), step, edge, times[1000],
               times[1980], times.back());
    }
}
