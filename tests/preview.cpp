// The launcher's 18 s listening example through the current engine: 4 s of the dry loop, 7/8 from 4 s, and from 11 s
// swing, shorter gates and Character. The audition's synthetic loop at 120 BPM, clicks off, mono 24-bit 48 kHz.
//   g++ -std=c++20 -O3 tests/preview.cpp -o build/preview && build/preview build/Ringo-Comparison.wav
#include "../src/Engine.h"
#include <cstdio>
#include <vector>
using namespace ringo;
int main(int argc, char **argv) {
    const int FS = 48000, N = 18 * FS;
    static Engine e;
    e.prepare(FS);
    e.reset();
    auto source = [&](int i) {
        int k = i / 12000 % 16;
        double t = double(i) / FS, s = (i % 12000) / double(FS), z = randomize(uint32_t(i)) / 2147483648. - 1;
        double kick = k == 0 || k == 3 || k == 8 || k == 11 ? .8 * std::sin(2 * M_PI * (48 * s + 9 * (1 - std::exp(-40 * s)))) * std::exp(-9 * s) : 0;
        double snare = k == 4 || k == 12 ? (.35 * z + .3 * std::sin(2 * M_PI * 190 * s)) * std::exp(-22 * s) : 0;
        double hat = (.11 + .05 * (k % 2)) * z * std::exp(-90 * s) * (k % 4 == 2 ? 2 : 1);
        double bass = .3 * std::sin(2 * M_PI * (k < 8 ? 41.2 : 49) * t) * std::exp(-2.2 * ((i % 48000) / double(FS)));
        float x = float((kick + snare + bass + hat) * .6);
        return Frame{x, x};
    };
    Settings p, first;
    Grid g;
    g.update(p);
    std::vector<int32_t> out;
    const int L = e.latency();
    double peak = 0;
    for (int i = 0; i < N + L; ++i) {
        // Settings change on the host's clock; the output reaches the file one latency later.
        if (i == 4 * FS)
            p.out = {7, 8}, g.update(p);
        if (i == 11 * FS)
            p.swing = .3f, p.gate = .85f, p.character = true, p.colour = .4f, p.punch = .3f, p.body = .6f, p.clarity = .3f, g.update(p);
        Frame y = e.process(source(i), p, g, i / 24000., 120);
        if (i >= L) {
            double v = (y.l + y.r) / 2;
            peak = std::max(peak, std::abs(v));
            out.push_back(int32_t(std::lround(std::clamp(v, -1., 1.) * 8388607)));
        }
    }
    FILE *f = fopen(argc > 1 ? argv[1] : "build/Ringo-Comparison.wav", "wb");
    if (!f)
        return 1;
    uint32_t bytes = uint32_t(out.size() * 3);
    auto put = [&](uint32_t v, int n) { fwrite(&v, 1, size_t(n), f); };
    fwrite("RIFF", 1, 4, f), put(36 + bytes, 4), fwrite("WAVEfmt ", 1, 8, f), put(16, 4), put(1, 2), put(1, 2), put(FS, 4), put(FS * 3, 4), put(3, 2),
        put(24, 2), fwrite("data", 1, 4, f), put(bytes, 4);
    for (int32_t v : out)
        put(uint32_t(v), 3);
    fclose(f);
    printf("%zu samples, peak %.2f dBFS\n", out.size(), 20 * std::log10(peak));
}
