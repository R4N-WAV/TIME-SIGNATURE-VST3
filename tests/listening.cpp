// T12: blind listening pack for the owner (Data Pack §8). beta.3 sound, beta.4 sound and ablations on six
// synthetic loops, identical seeds, 4 s lead-in, 8 bars, clicks off.
//   g++ -std=c++20 -O3 tests/listening.cpp -o build/listening && build/listening build/listening-pack
//   as-rendered/  untouched float renders with their real names
//   blind/        the same excerpts matched to one loudness within .2 LU, one fixed gain each, random labels
//   key.csv       which label is which: open it only after choosing
// Nothing here decides anything. The owner's ears do.
#define RINGO_STUDY
#include "material.h"
#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <string>
using namespace ringo;
using std::string;
using std::vector;
static const int FS = 48000, LEAD = 4 * FS, LENGTH = 16 * FS; // 8 bars of 4/4 at 120 BPM

static vector<Frame> render(Settings p, const vector<Frame> &x) {
    static Engine e;
    e.prepare(FS);
    Grid g;
    g.update(p);
    vector<Frame> y;
    int L = e.latency();
    for (int i = 0; i < LEAD + LENGTH + L; ++i) {
        Frame f = e.process(x[size_t(i)], p, g, i / 24000., 120);
        if (i >= LEAD + L)
            y.push_back(f);
    }
    return y;
}
// ITU-R BS.1770-4 integrated loudness at 48 kHz: K weighting, 400 ms blocks, 75 % overlap, both gates.
static double loudness(const vector<Frame> &x) {
    struct Biquad {
        double b0, b1, b2, a1, a2, s1 = 0, s2 = 0;
        double run(double v) {
            double y = b0 * v + s1;
            s1 = b1 * v - a1 * y + s2, s2 = b2 * v - a2 * y;
            return y;
        }
    };
    const Biquad shelf{1.53512485958697, -2.69169618940638, 1.19839281085285, -1.69065929318241, .73248077421585},
        high{1, -2, 1, -1.99004745483398, .99007225036621};
    Biquad f[2][2] = {{shelf, high}, {shelf, high}};
    vector<double> power;
    double sum = 0;
    for (size_t i = 0; i < x.size(); ++i) {
        double l = f[0][1].run(f[0][0].run(x[i].l)), r = f[1][1].run(f[1][0].run(x[i].r));
        sum += l * l + r * r;
        if ((i + 1) % 4800 == 0)
            power.push_back(sum / 4800), sum = 0;
    }
    vector<double> block;
    for (size_t i = 3; i < power.size(); ++i)
        block.push_back((power[i] + power[i - 1] + power[i - 2] + power[i - 3]) / 4);
    auto gated = [&](double threshold) {
        double s = 0;
        int n = 0;
        for (double b : block)
            if (-.691 + 10 * std::log10(b + 1e-30) > threshold)
                s += b, ++n;
        return n ? -.691 + 10 * std::log10(s / n) : -70.;
    };
    return gated(gated(-70) - 10);
}
static float top(const vector<Frame> &x) {
    float p = 0;
    for (auto &f : x)
        p = std::max(p, f.peak());
    return p;
}
static void wav(const string &path, const vector<Frame> &c, float gain = 1) {
    FILE *f = fopen(path.c_str(), "wb");
    if (!f)
        return;
    uint32_t bytes = uint32_t(c.size() * 8);
    auto u32 = [&](uint32_t x) { fwrite(&x, 4, 1, f); };
    auto u16 = [&](uint16_t x) { fwrite(&x, 2, 1, f); };
    fwrite("RIFF", 1, 4, f), u32(36 + bytes), fwrite("WAVEfmt ", 1, 8, f), u32(16), u16(3), u16(2), u32(FS), u32(FS * 8), u16(8), u16(32);
    fwrite("data", 1, 4, f), u32(bytes);
    for (auto &v : c) {
        Frame q = v * gain;
        fwrite(&q, 8, 1, f);
    }
    fclose(f);
}
int main(int argc, char **argv) {
    const string dir = argc > 1 ? argv[1] : "build/listening-pack";
    uint32_t seed = argc > 2 ? uint32_t(atoi(argv[2])) : 20261222u;
    std::filesystem::create_directories(dir + "/as-rendered"), std::filesystem::create_directories(dir + "/blind");
    FILE *key = fopen((dir + "/key.csv").c_str(), "w"), *sheet = fopen((dir + "/README.md").c_str(), "w");
    if (!key || !sheet)
        return 1;
    fprintf(key, "file,loop,controls,version,rendered LUFS,gain dB,matched LUFS,rendered peak\n");
    fprintf(sheet, "# Ringo 1.0.0-beta.4 listening pack\n\nSynthetic loops, 120 BPM, output 4/4, CHAR IN on, clicks off. Each group in blind/ holds "
                   "the same excerpt from several versions at one loudness (within 0.2 LU). Choose first, then open key.csv.\n\n"
                   "1. Can you hear a difference? One pair, 12 ABX trials, decided in advance: 10 or more correct happens by guessing "
                   "in 79 of 4096 runs. Do not add up several comparisons as one result.\n"
                   "2. Which one do you prefer, and why: drum weight without tubbiness, snap without clicks, hat clarity without fizz, "
                   "Colour density without flattened kicks.\n"
                   "3. Repeat in mono, on headphones and on small speakers. \"No preference\" is an answer.\n\n"
                   "as-rendered/ has the untouched levels: judge the level of all four controls at 100 %% there.\n\n| Group | Loop | Controls |\n|---|---|---|\n");
    struct Knobs {
        const char *name;
        float c, p, b, h;
    } sets[] = {{"default", .25f, .3f, .23f, .12f}, {"half", .5f, .5f, .5f, .5f}, {"full", 1, 1, 1, 1},
                {"thickness", 0, 0, 1, 0}, {"punch", 0, 1, 0, 0}, {"clarity", 0, 0, 0, 1}, {"colour", 1, 0, 0, 0}};
    const char *versions[] = {"beta3", "beta4", "beta4-no-interaction-return", "beta4-thickness-lift-only"};
    const Tuning shipped = tune;
    double worst = 0;
    int group = 0;
    for (auto &m : materials()) {
        auto source = material(m.kind, double(LEAD + LENGTH + 4800) / FS);
        for (auto &k : sets) {
            ++group;
            struct Take {
                int version;
                vector<Frame> audio;
                double lufs, gain;
            };
            vector<Take> takes;
            for (int v = 0; v < 4; ++v) {
                // The interaction return is a level change with all four up: unadjusted copy only; the lift ablation only with Thickness up.
                if ((v == 2 && k.name != string("full")) || (v == 3 && !(k.b >= .5f)))
                    continue;
                tune = shipped;
                if (v == 2)
                    tune.interaction = 0;
                if (v == 3)
                    tune.compress = 0;
                Settings s;
                s.character = true, s.colour = k.c, s.punch = k.p, s.body = k.b, s.clarity = k.h, s.revision = v > 0;
                auto y = render(s, source);
                double l = loudness(y);
                if (v == 2) {
                    wav(dir + "/as-rendered/" + m.name + "-" + k.name + "-" + versions[v] + ".wav", y);
                    continue;
                }
                takes.push_back({v, std::move(y), l, 0});
            }
            tune = shipped;
            // Everything moves down to the quietest take; if that still peaks high, all of them move together.
            double target = 0, head = 0;
            for (auto &t : takes)
                target = std::min(target, t.lufs);
            for (auto &t : takes)
                t.gain = target - t.lufs, head = std::max(head, 20 * std::log10(top(t.audio)) + t.gain);
            for (auto &t : takes)
                t.gain -= std::max(0., head + 1);
            for (size_t i = takes.size(); i > 1; --i) // deterministic shuffle
                std::swap(takes[i - 1], takes[randomize(seed = seed * 1664525u + 1013904223u) % i]);
            fprintf(sheet, "| %02d | %s | %s |\n", group, m.about, k.name);
            for (size_t i = 0; i < takes.size(); ++i) {
                auto &t = takes[i];
                char file[64];
                snprintf(file, sizeof file, "%02d-%c.wav", group, char('A' + i));
                float g = float(std::pow(10, t.gain / 20));
                auto matched = t.audio;
                for (auto &f : matched)
                    f = f * g;
                double l = loudness(matched), base = target - std::max(0., head + 1);
                worst = std::max(worst, std::abs(l - base));
                wav(dir + "/blind/" + file, matched);
                wav(dir + "/as-rendered/" + m.name + "-" + k.name + "-" + versions[t.version] + ".wav", t.audio);
                fprintf(key, "%s,%s,%s,%s,%.2f,%.2f,%.2f,%.4f\n", file, m.name, k.name, versions[t.version], t.lufs, t.gain, l, top(t.audio));
            }
        }
    }
    fclose(key), fclose(sheet);
    printf("%d groups, largest loudness error %.3f LU\n", group, worst);
    return worst > .2;
}
