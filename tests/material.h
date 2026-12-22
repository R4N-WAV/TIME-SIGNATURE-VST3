// Synthetic test material for the studies and the owner's listening renders. No third-party audio.
#pragma once
#include "../src/Engine.h"
#include <cmath>
#include <vector>
struct Material {
    const char *name;
    int kind;
    const char *about;
};
inline const std::vector<Material> &materials() {
    static const std::vector<Material> m = {
        {"dry-kit", 0, "dry kick, snare and hats, 120 BPM"},
        {"room-break", 1, "busy break with ghost notes and a decorrelated room"},
        {"trap-hats", 2, "bright 32nd hats over a long 808"},
        {"ghost-notes", 3, "very quiet ghost hits between backbeats"},
        {"clipped", 4, "drums already clipped at -1 dBFS"},
        {"full-mix", 5, "drums, bass and a stereo pad"}};
    return m;
}
// 48 kHz, 120 BPM, one bar of 4/4 is 96000 samples.
inline std::vector<ringo::Frame> material(int kind, double seconds) {
    using namespace ringo;
    const double pi = 3.14159265358979323846, fs = 48000;
    size_t n = size_t(seconds * fs);
    std::vector<Frame> out(n);
    std::vector<double> roomL(4801), roomR(6007);
    size_t a = 0, b = 0;
    auto noise = [](size_t i, uint32_t s) { return randomize(uint32_t(i) * 2654435761u + s) / 2147483648. - 1; };
    double hp = 0;
    for (size_t i = 0; i < n; ++i) {
        size_t bar = i % 96000, six = bar / 6000;
        double t = double(bar % 6000) / fs, T = double(i) / fs;
        auto since = [&](std::initializer_list<int> at) { // seconds since the most recent listed sixteenth
            double best = 1e9;
            for (int s : at) {
                double d = double((long(bar) - s * 6000 + 96000) % 96000) / fs;
                best = std::min(best, d);
            }
            return best;
        };
        double k = kind == 1 ? since({0, 2, 10}) : kind == 2 ? since({0, 7, 10}) : since({0, 6, 8}), s = since({4, 12});
        double kick = .8 * std::sin(2 * pi * (49 * k + 7 * (1 - std::exp(-38 * k)))) * std::exp(-(kind == 2 ? 3.2 : 9.) * k);
        double z = noise(i, 1), snare = (.34 * z + .3 * std::sin(2 * pi * 186 * s)) * std::exp(-21 * s);
        double white = noise(i, 2);
        hp += .55 * (white - hp);
        double hat = (white - hp) * (six % 2 ? .10 : .16) * std::exp(-75 * t);
        double l = 0, r = 0;
        switch (kind) {
        case 1: {
            double g = since({3, 7, 9, 14, 15});
            double ghost = (.07 * z + .05 * std::sin(2 * pi * 200 * g)) * std::exp(-34 * g);
            double dry = .8 * kick + snare + ghost + hat;
            double &x = roomL[a], &y = roomR[b];
            l = dry + .35 * x, r = dry + .35 * y;
            x = dry * .5 + x * .55, y = dry * .5 + y * .52;
            a = (a + 1) % roomL.size(), b = (b + 1) % roomR.size();
            break;
        }
        case 2: {
            double u = double(bar % 3000) / fs;
            double h = (white - hp) * (bar / 3000 % 4 ? .15 : .24) * std::exp(-120 * u);
            l = .75 * kick + .8 * snare + h * .8, r = .75 * kick + .8 * snare + h * 1.1;
            break;
        }
        case 3: {
            double g = since({1, 2, 3, 5, 7, 9, 10, 11, 13, 15});
            l = r = .7 * kick + .8 * snare + (.016 * z + .02 * std::sin(2 * pi * 205 * g)) * std::exp(-40 * g);
            break;
        }
        case 4:
            l = r = clamp(2.6 * (kick + snare + hat), -.891, .891);
            break;
        case 5: {
            double bass = .22 * std::sin(2 * pi * (bar < 48000 ? 41.2 : 55) * T + .3 * std::sin(2 * pi * (bar < 48000 ? 41.2 : 55) * T));
            double pad = 0, padR = 0;
            for (double f : {220., 277.2, 329.6, 440.})
                pad += .028 * std::sin(2 * pi * f * T) + .012 * std::sin(4 * pi * f * T), padR += .028 * std::sin(2 * pi * f * 1.003 * T + 1);
            double dry = .55 * kick + .7 * snare + .8 * hat + bass;
            l = dry + pad, r = dry + padR;
            break;
        }
        default:
            l = kick + snare + .9 * hat, r = kick + snare + 1.1 * hat;
        }
        out[i] = {float(l * (kind == 4 ? 1 : .8)), float(r * (kind == 4 ? 1 : .8))};
    }
    return out;
}
