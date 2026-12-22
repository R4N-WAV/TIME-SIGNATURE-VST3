#include "../src/Engine.h"
#include <cassert>
#include <chrono>
#include <iostream>
#include <cstdio>
using namespace ringo;
Frame loop(int i, int fs) {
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
    for (int fs : {44100, 48000, 88200, 96000, 192000}) {
        Engine e;
        e.prepare(fs);
        Grid g;
        Settings p;
        p.revision = 0; // beta.3 vectors run on the frozen sound revision
        g.update(p);
        int L = e.latency();
        for (int i = 0; i < fs; ++i) {
            auto y = e.process(loop(i, fs), p, g, 2. * i / fs, 120);
            assert(y.l == (i < L ? 0 : loop(i - L, fs).l));
        }
        e.reset();
        p.outputClick = p.inputClick = true;
        Engine b;
        b.prepare(fs);
        int hits = 0;
        for (int i = 0; i < 2 * fs + L; ++i) {
            auto y = e.process({}, p, g, 2. * i / fs, 120);
            if (e.tick) {
                assert(i == L + hits * fs / 2);
                ++hits;
            }
            p.inputClick = false;
            assert(y.l == b.process({}, p, g, 2. * i / fs, 120).l);
            p.inputClick = true;
        }
        assert(hits == 4);
        p.inputClick = p.outputClick = false;
        p.out = {7, 8};
        g.update(p);
        e.reset();
        int cuts = 0;
        double diff = 0;
        for (int i = 0; i < 7 * fs + L; ++i) {
            auto y = e.process(loop(i, fs), p, g, 2. * i / fs, 120);
            if (e.cut) {
                assert(std::abs(i - L - cuts * fs / 4) <= 1);
                ++cuts;
            }
            assert(y.l == -y.r);
            if (i > L)
                diff += std::abs(y.l - loop(i - L, fs).l);
        }
        assert(cuts == 28 && diff > fs * .02);
        std::cout << fs << " Hz latency " << L << " null, overlap, stereo and 28 grid events OK\n";
        e.reset();
        p.character = true;
        p.variation = .8;
        p.swing = -.75;
        p.gate = .4;
        p.evolve = true;
        for (int i = 0; i < 3 * fs; ++i) {
            if (i % 512 == 0) {
                p.out = {1 + i / 512 % 32, 1 + i / 1024 % 32};
                p.chop = (i / 512 % 4) * .33f;
                p.fit = !p.fit;
                g.update(p);
            }
            auto y = e.process(loop(i, fs) * 4, p, g, -3 + 1.86 * i / fs, 111.6);
            assert(std::isfinite(y.l) && y.peak() <= 1 && y.l == -y.r);
        }
    }
    Engine e;
    e.prepare(48000);
    Grid g;
    Settings p;
    p.revision = 0;
    p.out = {7, 8};
    p.character = true;
    p.chop = .28;
    p.variation = .25;
    p.swing = .22;
    g.update(p);
    Frame input[48000];
    for (int i = 0; i < 48000; i++)
        input[i] = loop(i, 48000);
    auto start = std::chrono::steady_clock::now();
    double sum = 0;
    for (int i = 0; i < 48000 * 60; ++i)
        sum += e.process(input[i % 48000], p, g, i / 24000., 120).peak();
    std::cout << "60s DSP wall time "
              << std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count()
              << " s, checksum " << sum << std::endl;
    if (argc > 1) {
        FILE *f = fopen(argv[1], "wb");
        assert(f);
        for (int pass = 0; pass < 3; ++pass) {
            e.reset();
            p = {};
            p.revision = 0;
            if (pass)
                p.out = {7, 8};
            if (pass == 2) {
                p.character = true;
                p.variation = .32;
                p.swing = .24;
                p.chop = .3;
                p.gate = .8;
            }
            g.update(p);
            for (int i = 0; i < (pass ? 7 : 4) * 48000 + e.latency(); ++i) {
                auto y = e.process(loop(i, 48000), p, g, i / 24000., 120);
                if (i >= e.latency())
                    fwrite(&y.l, 4, 1, f);
            }
        }
        fclose(f);
    }
}
