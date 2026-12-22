// Owner audition renders (Data Pack §10.2) through the current engine, clicks off.
//   g++ -std=c++20 -O3 -DRELEASE=1 -Isrc -Ibuild tests/audition.cpp -o build/audition-tool && build/audition-tool build/audition
// Writes technical/*.wav (untouched 32-bit float) and listening/*.wav (pairs trimmed to equal RMS
// within 0.2 dB, both lowered together if needed for headroom). Source material is synthetic: an
// original 120 BPM drum loop with distinct kick, snare and hat voices plus a mono 808 line.
// No owner audio is used. The owner decides musical acceptance.
#include "../src/Presets.h"
#include "../src/Version.h"
#include <cstdio>
#include <string>
#include <vector>
using namespace ringo;
static const int FS = 48000;
static Frame source(int i) {
    double t = double(i) / FS;
    int eighth = i / 12000, k = eighth % 16;
    double e = (i % 12000) / double(FS);
    double z = randomize(uint32_t(i)) / 2147483648. - 1;
    double kick = (k == 0 || k == 3 || k == 8 || k == 11) ? .8 * std::sin(2 * M_PI * (48 * e + 9 * (1 - std::exp(-40 * e)))) * std::exp(-9 * e) : 0;
    double snare = (k == 4 || k == 12) ? (.35 * z + .3 * std::sin(2 * M_PI * 190 * e)) * std::exp(-22 * e) : 0;
    double hat = (.11 + .05 * (k % 2)) * z * std::exp(-90 * e) * (k % 4 == 2 ? 2 : 1);
    double bass = .3 * std::sin(2 * M_PI * (k < 8 ? 41.2 : 49) * t) * std::exp(-2.2 * ((i % 48000) / double(FS)));
    double l = kick + snare + bass + hat * .9, r = kick + snare + bass + hat * 1.1;
    return {float(l * .7), float(r * .7)};
}
struct Clip {
    std::vector<float> l, r;
};
static Clip render(Settings p, double warm, double seconds) {
    static Engine e;
    static bool ready = false;
    if (!ready)
        e.prepare(FS), ready = true;
    e.reset();
    Grid g;
    g.update(p);
    int L = e.latency(), start = int(warm * FS), n = int(seconds * FS);
    Clip c;
    for (int i = 0; i < start + n + L; ++i) {
        Frame y = e.process(source(i), p, g, i / 24000., 120);
        if (i >= start + L)
            c.l.push_back(y.l), c.r.push_back(y.r);
    }
    return c;
}
static void wav(const std::string &path, const Clip &c, float gain = 1) {
    FILE *f = fopen(path.c_str(), "wb");
    if (!f)
        return;
    uint32_t n = uint32_t(c.l.size()), bytes = n * 8;
    auto u32 = [&](uint32_t x) { fwrite(&x, 4, 1, f); };
    auto u16 = [&](uint16_t x) { fwrite(&x, 2, 1, f); };
    fwrite("RIFF", 1, 4, f), u32(36 + bytes), fwrite("WAVEfmt ", 1, 8, f), u32(16), u16(3), u16(2), u32(FS),
        u32(FS * 8), u16(8), u16(32), fwrite("data", 1, 4, f), u32(bytes);
    for (uint32_t i = 0; i < n; ++i) {
        float a = c.l[i] * gain, b = c.r[i] * gain;
        fwrite(&a, 4, 1, f), fwrite(&b, 4, 1, f);
    }
    fclose(f);
}
static double rms(const Clip &c) {
    double s = 0;
    for (size_t i = 0; i < c.l.size(); ++i)
        s += double(c.l[i]) * c.l[i] + double(c.r[i]) * c.r[i];
    return std::sqrt(s / (2. * c.l.size()));
}
static double peak(const Clip &c) {
    double p = 0;
    for (size_t i = 0; i < c.l.size(); ++i)
        p = std::max({p, double(std::abs(c.l[i])), double(std::abs(c.r[i]))});
    return p;
}
static std::string dir;
static FILE *sheet;
static void pair(const std::string &name, const Settings &a, const Settings &b, const char *listen, double warm = 14,
                 double seconds = 14) {
    Clip x = render(a, warm, seconds), y = render(b, warm, seconds);
    wav(dir + "/technical/" + name + "-A.wav", x);
    wav(dir + "/technical/" + name + "-B.wav", y);
    double ga = 1, gb = rms(x) / std::max(1e-12, rms(y));
    double head = std::max(peak(x) * ga, peak(y) * gb);
    if (head > .98)
        ga *= .98 / head, gb *= .98 / head;
    wav(dir + "/listening/" + name + "-A.wav", x, float(ga));
    wav(dir + "/listening/" + name + "-B.wav", y, float(gb));
    fprintf(sheet, "| %s | %.2f dB | %.2f dB | %s |\n", name.c_str(), 20 * std::log10(ga), 20 * std::log10(gb), listen);
    printf("%s: B trimmed %+.2f dB relative to A\n", name.c_str(), 20 * std::log10(gb / ga));
}
static Settings preset(int n) { return decode(recipe(n), 0, true); }
int main(int argc, char **argv) {
    dir = argc > 1 ? argv[1] : "build/audition";
    std::string mk = "mkdir -p " + dir + "/technical " + dir + "/listening";
    if (system(mk.c_str()) != 0)
        return 1;
    sheet = fopen((dir + "/listening/README.md").c_str(), "w");
    fprintf(sheet, "# Ringo " RINGO_VERSION " audition pairs\n\nSynthetic 120 BPM drum loop with a mono 808 line, input 4/4, "
                   "clicks off, 14 s warm-up then a 14 s excerpt unless stated. A and B are trimmed to equal RMS "
                   "(listening only); technical/ holds the untouched float renders. Listen blind: randomise A/B.\n\n"
                   "| Pair | A trim | B trim | Listen for |\n|---|---|---|---|\n");
    Settings seven = preset(3); // Seven Steps, Tempo
    Settings sevenBar = seven;
    sevenBar.fit = true;
    pair("01-seven-steps-tempo-vs-bar", seven, sevenBar, "Tempo returns every 1.750 s, Bar every 2.000 s");
    Settings init;
    pair("02-init-vs-seven-steps", init, seven, "the downbeat moves every seven eighths");
    Settings g1 = seven, g2 = seven, g3 = seven;
    g2.groups = 41, g3.groups = 37;
    pair("03-groups-2+2+3-vs-3+2+2", g1, g2, "secondary push moves from pulse 3 to 4 and from 5 to 6");
    pair("04-groups-2+2+3-vs-2+3+2", g1, g3, "the third group start moves from pulse 5 to pulse 6");
    Settings s1, s2;
    s1.variation = s2.variation = .25f;
    s1.seed = 7920, s2.seed = 15839;
    pair("05-regenerate-seed-7920-vs-15839", s1, s2, "a different weak slot is replaced");
    Settings c1, c2, c3;
    c1.chop = 1 / 3.f, c2.chop = 2 / 3.f, c3.chop = 1;
    c1.gate = c2.gate = c3.gate = .6f;
    pair("06-chop-2x-vs-4x-gate-60", c1, c2, "clear subdivisions, no buzz");
    Settings sw = c2;
    sw.swing = .35f;
    pair("07-chop-4x-straight-vs-swing-35", c2, sw, "consistent swing relative to each group");
    pair("08-crooked-pocket-vs-eleven-after-midnight", preset(24), preset(13), "two characterful rhythmic presets");
    const char *knobs[] = {"colour", "punch", "thickness", "clarity"};
    for (int k = 0; k < 4; ++k) {
        Settings off, on;
        on.character = true;
        on.colour = on.punch = on.body = on.clarity = 0;
        (k == 0 ? on.colour : k == 1 ? on.punch : k == 2 ? on.body : on.clarity) = k == 0 ? .5f : 1.f;
        char name[64];
        snprintf(name, sizeof name, "%02d-character-off-vs-%s-%s", 9 + k, knobs[k], k == 0 ? "50" : "100");
        const char *what[] = {"density and harmonic weight", "front edge on kicks and snares",
                              "kick and 808 weight without woolly lows", "top detail without spitty hats"};
        pair(name, off, on, what[k], 4, 8);
    }
    const int combined[] = {56, 57, 58, 59};
    const char *names[] = {"heavy-hands", "bent-cassette", "low-shelf", "thin-air"};
    for (int k = 0; k < 4; ++k) {
        Settings off = preset(combined[k]);
        off.character = false;
        char name[64];
        snprintf(name, sizeof name, "%02d-%s-character-off-vs-on", 13 + k, names[k]);
        pair(name, off, preset(combined[k]), "Character at equal loudness", 4, 8);
    }
    fclose(sheet);
}
