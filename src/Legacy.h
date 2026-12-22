#pragma once
// FROZEN. Character exactly as shipped in 1.0.0-beta.3 (2c9b544, src/Engine.h). Sessions and user presets
// saved by earlier builds select it, so they recall sample for sample (tests/beta4.cpp compares it with
// tests/fixtures/Engine-beta3.h). Never edit the arithmetic. Included by Engine.h after its basic types.
namespace ringo {
// Character: Thickness, Clarity, Punch (base rate) then oversampled odd Colour residual.
class LegacyCharacter {
    double fs = 48000;
    int M = 8, taps = 513;
    std::vector<float> up, h; // reversed polyphase interpolation (M·h) and reversed decimation taps
    float hist[2][256]{};     // base-rate history, written twice so every window is contiguous
    int histPos = 0;
    std::vector<float> res[2]; // high-rate residual history, also mirrored
    int resPos = 0, resMask = 0, resSize = 0;
    static float dot(const float *a, const float *b, int n) {
        float acc[8]{};
        int i = 0;
        for (; i + 8 <= n; i += 8)
            for (int k = 0; k < 8; ++k)
                acc[k] += a[i + k] * b[i + k];
        float s = 0;
        for (; i < n; ++i)
            s += a[i] * b[i];
        return ((acc[0] + acc[4]) + (acc[1] + acc[5])) + ((acc[2] + acc[6]) + (acc[3] + acc[7])) + s;
    }
    float zDelay[2][64]{};
    float cDelay[64]{};
    int zPos = 0;
    double aF = 0, rF = 0, aS = 0, rS = 0, k38 = 0, k175 = 0, k3800 = 0;
    double aE = 0, rE = 0, k720 = 0, k9 = 0, smooth = 0;
    double fast = 0, slow = 0, e = 0;
    double l38[2]{}, l175[2]{}, l3800[2]{}, l720[2]{}, l9[2]{};
    double ctl[4]{};
    bool hot = false;
    static double bessel0(double x) {
        double s = 1, t = 1;
        for (int k = 1; k < 40; ++k) {
            t *= (x / (2 * k)) * (x / (2 * k));
            s += t;
        }
        return s;
    }
    static double lp(double f, double rate) {
        return -std::expm1(-2 * 3.14159265358979323846 * std::min(f, .45 * rate) / rate);
    }
    static double tau(double t, double rate) { return -std::expm1(-1 / (t * rate)); }

  public:
    int factor() const { return M; }
    bool neutral() const { return ctl[0] == 0 && ctl[1] == 0 && ctl[2] == 0 && ctl[3] == 0; }
    void prepare(double rate) {
        fs = rate;
        M = rate >= 176400 ? 2 : rate >= 88200 ? 4 : 8;
        taps = 64 * M + 1;
        std::vector<double> h0(taps);
        double sum = 0, c = 32. * M;
        for (int i = 0; i < taps; ++i) {
            double x = (i - c) / M, r = (i - c) / c;
            double sinc = x == 0 ? 1 : std::sin(3.14159265358979323846 * x) / (3.14159265358979323846 * x);
            h0[i] = sinc * bessel0(9.5 * std::sqrt(std::max(0., 1 - r * r))) / bessel0(9.5) / M;
            sum += h0[i];
        }
        h.assign(taps, 0);
        for (int i = 0; i < taps; ++i)
            h[taps - 1 - i] = float(h0[i] / sum); // the FIR is symmetric; reversed for a forward dot
        // Phase ph uses taps ph + m·M, m = 0…64, with M·h gain for the zero-stuffed stream.
        // Stored reversed: up[ph][64 − m] multiplies x[k − m].
        up.assign(size_t(M) * 72, 0.f);
        for (int ph = 0; ph < M; ++ph)
            for (int m = 0; m < 65; ++m)
                up[ph * 72 + 64 - m] = ph + m * M < taps ? float(M * h0[ph + m * M] / sum) : 0.f;
        int size = 1;
        while (size < taps + M)
            size <<= 1;
        for (auto &r : res)
            r.assign(size_t(2 * size), 0.f);
        resMask = size - 1;
        resSize = size;
        double F = fs * M;
        aF = tau(.0006, fs), rF = tau(.014, fs), aS = tau(.018, fs), rS = tau(.095, fs);
        k38 = lp(38, fs), k175 = lp(175, fs), k3800 = lp(3800, fs);
        aE = tau(.004, F), rE = tau(.085, F), k720 = lp(720, F), k9 = lp(9, F);
        smooth = tau(.003, fs);
        reset();
    }
    void reset() {
        for (auto &c : hist)
            std::fill(std::begin(c), std::end(c), 0.f);
        for (auto &c : zDelay)
            std::fill(std::begin(c), std::end(c), 0.f);
        std::fill(std::begin(cDelay), std::end(cDelay), 0.f);
        clearColour();
        histPos = zPos = 0;
        fast = slow = 0;
        for (int c = 0; c < 2; ++c)
            l38[c] = l175[c] = l3800[c] = 0;
        hot = false;
    }
    void clearColour() {
        for (auto &r : res)
            std::fill(r.begin(), r.end(), 0.f);
        resPos = 0;
        e = 0;
        for (int c = 0; c < 2; ++c)
            l720[c] = l9[c] = 0;
    }
    void setControls(const Settings &p, bool snap) {
        double target[] = {p.colour, p.punch, p.body, p.clarity};
        for (int i = 0; i < 4; ++i) {
            ctl[i] = snap ? target[i] : ctl[i] + smooth * (target[i] - ctl[i]);
            if (std::abs(ctl[i] - target[i]) < 1e-6)
                ctl[i] = target[i];
        }
    }
    // Linear states run every sample so enabling never starts from a cold filter.
    Frame process(Frame x, bool colourActive) {
        double c = ctl[0], p = ctl[1], b = ctl[2], hgt = ctl[3];
        double level = x.peak();
        fast += (level > fast ? aF : rF) * (level - fast);
        slow += (level > slow ? aS : rS) * (level - slow);
        double attack = clamp((fast - slow) / (fast + .025), 0., 1.);
        double punchDB = p * (7.5 * attack - (1 - attack) * slow / (slow + .10));
        double pg = std::pow(10., punchDB / 20);
        double bodyGain = .85 * b / (1 + 1.3 * b * slow);
        double detailGain = .68 * hgt * (1 - .60 * attack) / (1 + 1.25 * hgt * fast);
        float z[2], in[2] = {x.l, x.r};
        for (int ch = 0; ch < 2; ++ch) {
            l38[ch] += k38 * (in[ch] - l38[ch]);
            l175[ch] += k175 * (in[ch] - l175[ch]);
            l3800[ch] += k3800 * (in[ch] - l3800[ch]);
            double body = bodyGain * (l175[ch] - l38[ch]);
            double detail = detailGain * (in[ch] - l3800[ch]);
            z[ch] = float((in[ch] + body + detail) * pg);
        }
        // Delay the linear path by the 64-sample FIR round trip.
        Frame y{zDelay[0][zPos], zDelay[1][zPos]};
        float cOut = cDelay[zPos];
        zDelay[0][zPos] = z[0];
        zDelay[1][zPos] = z[1];
        cDelay[zPos] = float(c);
        zPos = (zPos + 1) & 63;
        histPos = (histPos + 1) & 127;
        for (int ch = 0; ch < 2; ++ch)
            hist[ch][histPos] = hist[ch][histPos + 128] = z[ch];
        if (!colourActive || (c <= 0 && cOut <= 0)) {
            if (hot) {
                clearColour();
                hot = false;
            }
            return y;
        }
        hot = true;
        double d = 1 + 8 * c, makeup = std::pow(10., 3.8 * c * c / 20);
        float high[2][8];
        for (int ph = 0; ph < M; ++ph) {
            const float *k = &up[ph * 72];
            for (int ch = 0; ch < 2; ++ch)
                high[ch][ph] = dot(k, &hist[ch][histPos + 128 - 64], 65);
            double lvl = std::max(std::abs(high[0][ph]), std::abs(high[1][ph]));
            e += (lvl > e ? aE : rE) * (lvl - e);
            double sag = 1 / (1 + .38 * c * std::min(2., e / .25));
            for (int ch = 0; ch < 2; ++ch) {
                double hi = high[ch][ph];
                l720[ch] += k720 * (hi - l720[ch]);
                double u = hi + c * (.26 * l720[ch] - .09 * (hi - l720[ch]));
                double delta = makeup * std::tanh(d * sag * u) / d - hi;
                l9[ch] += k9 * (delta - l9[ch]);
                int w = (resPos + ph) & resMask;
                res[ch][w] = res[ch][w + resSize] = float(delta - l9[ch]);
            }
        }
        // Decimate at the first phase of this input sample: total delay 64M high = 64 base.
        int at = resPos;
        float down[2];
        for (int ch = 0; ch < 2; ++ch)
            down[ch] = dot(h.data(), &res[ch][size_t(at + resSize - taps + 1)], taps);
        resPos = (resPos + M) & resMask;
        return {y.l + cOut * down[0], y.r + cOut * down[1]};
    }
};
} // namespace ringo
