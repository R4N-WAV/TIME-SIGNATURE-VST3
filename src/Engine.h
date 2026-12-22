#pragma once
// Ringo 1.0.0-beta.4 engine. Causal, drum-first slice processor with a fixed 24 ms latency.
//
//   n  absolute input sample (clock)        L = round(.024 Fs)  published latency
//   u = n − R  rhythm render position       H = 64              Character FIR budget inside L
//   v = n − L  output (dry-aligned) sample  R = L − H           rhythmic render delay
//
// Rhythm decisions come from one boundary table (Grid) used for taps, gate, group contour,
// markers and the editor. See docs/Engineering.md.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <vector>

namespace ringo {
using std::clamp;
using Time = int64_t;
struct Frame {
    float l = 0, r = 0;
    Frame operator+(Frame b) const { return {l + b.l, r + b.r}; }
    Frame operator-(Frame b) const { return {l - b.l, r - b.r}; }
    Frame operator*(float x) const { return {l * x, r * x}; }
    float peak() const { return std::max(std::abs(l), std::abs(r)); }
};
struct Meter {
    int n = 4, d = 4;
    double beats() const { return n * 4.0 / d; }
    bool operator==(const Meter &) const = default;
};
struct Settings {
    Meter in, out;
    bool fit = false, locked = false, evolve = false, inputClick = false, outputClick = false;
    bool character = false, bypass = false;
    float swing = 0, chop = 0, variation = 0, gate = 1, mix = 1;
    float colour = .25f, punch = .3f, body = .23f, clarity = .12f;
    uint32_t seed = 1, groups = 0; // bit i marks a group start before output pulse i. 0 = Auto.
    double anchor = 0;             // source bar origin in quarter notes
    int revision = 1;              // sound revision: 0 = beta.3 Character and clicks, 1 = beta.4
};
// Default partition: pairs with a trailing three for odd N ≥ 5, threes for multiples of three > 3.
inline uint32_t autoGroup(int n) {
    uint32_t bits = 1;
    int step = (n % 3 == 0 && n > 3) ? 3 : 2;
    for (int i = step; i <= n - 2; i += step)
        bits |= 1u << i;
    return bits;
}
inline uint32_t validMask(int n) { return n >= 32 ? 0xFFFFFFFFu : (uint32_t(1) << n) - 1; }
inline uint32_t effectiveGroups(uint32_t mask, int n) {
    return mask ? ((mask & validMask(n)) | 1u) : autoGroup(n);
}
inline uint32_t randomize(uint32_t x) {
    x ^= x >> 16;
    x *= 0x7feb352d;
    x ^= x >> 15;
    x *= 0x846ca68b;
    return x ^ (x >> 16);
}
inline uint32_t hash3(uint32_t a, uint32_t b, uint32_t domain) {
    return randomize(a * 0x9E3779B1u ^ randomize(b + 0x85EBCA77u * domain));
}
// Chop keeps its continuous host lane. Legacy decode: floor(3.999 v) → 1×, 2×, 4×, 8×.
inline int chopIndex(float v) { return clamp(int(clamp(v, 0.f, 1.f) * 3.999f), 0, 3); }
inline double raised(double x) { // S(x) = 0.5 − 0.5 cos(π clamp(x,0,1))
    x = clamp(x, 0., 1.);
    return .5 - .5 * std::cos(3.14159265358979323846 * x);
}
constexpr int kMaxCells = 256;

// One boundary table for rendering, gate, contour, markers and UI.
struct Grid {
    double beat = 1, bar = 4, step = 1; // pulse, output bar and base cell, in quarter notes
    double inBar = 4;                   // I = 4·InN/InD
    int cuts = 1, n = 4, cells = 4, sources = 4;
    uint32_t groups = autoGroup(4);
    bool explicitGroups = false, neutral = true, contour = false;
    double compensation = 0; // static contour loudness trim in dB, |x| ≤ 2
    uint64_t key = 0;        // structural identity: meters, fit, chop bin, groups
    uint64_t compKey = ~0ull;
    void update(const Settings &p) {
        n = clamp(p.out.n, 1, 32);
        inBar = p.in.beats();
        bar = p.fit ? inBar : p.out.beats();
        beat = bar / n;
        cuts = 1 << chopIndex(p.chop);
        cells = n * cuts;
        step = bar / cells;
        sources = std::max(1, int(std::lround(inBar * p.out.d * .25 * cuts)));
        explicitGroups = p.groups != 0;
        groups = effectiveGroups(p.groups, n);
        bool same = p.in == p.out;
        neutral = same && !explicitGroups && p.swing == 0 && p.variation == 0 && p.gate >= 1 && cuts == 1;
        contour = !neutral && (!same || explicitGroups);
        key = uint64_t(p.in.n) | uint64_t(p.in.d) << 6 | uint64_t(p.out.n) << 12 | uint64_t(p.out.d) << 18 |
              uint64_t(p.fit) << 24 | uint64_t(chopIndex(p.chop)) << 25 | uint64_t(groups) << 28;
        if (!contour)
            compensation = 0, compKey = ~0ull;
        else if (key != compKey) {
            compKey = key;
            // Equal-energy calibration on a stationary carrier, one static value per pattern.
            double power = 0;
            for (int i = 0; i < n; ++i)
                for (int k = 0; k < 64; ++k)
                    power += std::pow(10., contourDB(i, (k + .5) / 64.) / 10.);
            compensation = clamp(-10 * std::log10(power / (n * 64.)), -2., 2.);
        }
    }
    bool groupStart(int pulse) const { return (groups >> (pulse & 31)) & 1u; }
    bool cellGroupStart(int j) const { return j % cuts == 0 && groupStart(j / cuts); }
    int groupStartCell(int j) const {
        int pulse = j / cuts;
        while (pulse > 0 && !groupStart(pulse))
            --pulse;
        return pulse * cuts;
    }
    // Swing moves odd cells relative to their own group start. Group starts never move.
    double offset(int j, float swing) const {
        if (!swing || j <= 0 || j >= cells || cellGroupStart(j))
            return 0;
        return ((j - groupStartCell(j)) & 1) ? .43 * swing : 0;
    }
    // Quarter-note position of local boundary j (0…cells) inside a cycle starting at zero.
    double boundary(int j, float swing) const { return j >= cells ? bar : (j + offset(j, swing)) * step; }
    double boundary(Time id, float swing) const {
        Time c = floorDiv(id, cells);
        return c * bar + boundary(int(id - c * cells), swing);
    }
    static Time floorDiv(Time a, Time b) { return a >= 0 ? a / b : -((-a + b - 1) / b); }
    // Absolute cell id containing quarter position q (cycle·cells + j).
    Time cellAt(double q, float swing) const {
        Time c = Time(std::floor(q / bar));
        double local = q - c * bar;
        int j = clamp(int(std::floor(local / step)), 0, cells - 1);
        if (local < boundary(j, swing))
            --j;
        else if (j + 1 < cells && local >= boundary(j + 1, swing))
            ++j;
        if (j < 0)
            return c * cells - 1;
        return c * cells + j;
    }
    Time cell(double q, float swing) const { return cellAt(q, swing); }
    int pCount() const { return n; }
    double weight(int pulse) const { return pulse == 0 ? 1. : groupStart(pulse) ? .85 : .17; }
    // Linked group contour in dB at phase t∈[0,1) of a pulse (unswung, h scaled to the pulse).
    double contourDB(int pulse, double t, double hFraction = .08) const {
        double w = weight(pulse), next = weight((pulse + 1) % n);
        double b = raised((t - 1 + hFraction) / hFraction);
        double a = (1 - b) * w * std::exp(-t / .42) + b * next;
        return -4 + 6 * a;
    }
};

// Pattern plan: deterministic, bounded, nonidentity substitutions (Data Pack §5.3).
struct Plan {
    int16_t src[kMaxCells]{};
    int count = 0, eligible = 0;
    bool oneSource = false;
};
inline int baseSource(int j, int cells, int sources) {
    return int(std::floor(double(j) * sources / cells + .5)) % sources;
}
inline void makePlan(const Grid &g, uint32_t seed, float variation, Plan &out) {
    int K = std::min(g.cells, kMaxCells), M = g.sources;
    for (int j = 0; j < K; ++j)
        out.src[j] = int16_t(baseSource(j, g.cells, M));
    out.count = out.eligible = 0;
    out.oneSource = M < 2;
    if (M < 2)
        return;
    int order[kMaxCells], weak[kMaxCells], nWeak = 0, E = 0;
    uint32_t score[kMaxCells];
    if (K == 1)
        order[E++] = 0;
    else
        for (int j = 1; j < K; ++j) {
            order[E++] = j;
            if (!g.cellGroupStart(j))
                weak[nWeak++] = j;
        }
    out.eligible = E;
    if (variation <= 0 || E == 0)
        return;
    int reserved = nWeak ? weak[seed % uint32_t(nWeak)] : -1;
    for (int i = 0; i < E; ++i) {
        int j = order[i];
        uint32_t s = hash3(seed, uint32_t(j), 1) >> 8;
        if (g.cellGroupStart(j))
            s += 1u << 24; // weak cells first
        score[i] = j == reserved ? 0 : s + 1;
    }
    // Insertion sort, at most 255 entries, deterministic ties by slot.
    for (int i = 1; i < E; ++i)
        for (int k = i; k > 0 && (score[k] < score[k - 1] || (score[k] == score[k - 1] && order[k] < order[k - 1]));
             --k) {
            std::swap(score[k], score[k - 1]);
            std::swap(order[k], order[k - 1]);
        }
    int take = clamp(int(std::lround(variation * E)), 1, E);
    for (int i = 0; i < take; ++i) {
        int j = order[i];
        int s0 = out.src[j];
        out.src[j] = int16_t((s0 + 1 + hash3(seed, uint32_t(j), 2) % uint32_t(M - 1)) % M);
    }
    out.count = take;
}
inline uint32_t evolveSeed(uint32_t seed, uint32_t cycle) { return (seed + 761u * cycle) & 65535u; }
inline bool samePlan(const Plan &a, const Plan &b, int cells) {
    for (int j = 0; j < std::min(cells, kMaxCells); ++j)
        if (a.src[j] != b.src[j])
            return false;
    return true;
}
// Regenerate: step the seed by 7919 until the planned source vector really changes (≤ 8 tries).
// Zero Variation becomes 25% in the same edit. Returns false when no alternative plan exists.
struct Regeneration {
    uint32_t seed = 1;
    float variation = .25f;
    bool changed = false;
};
inline Regeneration regenerate(const Settings &p) {
    Grid g;
    g.update(p);
    Plan before, after;
    makePlan(g, p.seed, p.variation, before);
    Regeneration r;
    r.variation = p.variation > 0 ? p.variation : .25f;
    uint32_t seed = p.seed;
    for (int i = 0; i < 8; ++i) {
        seed = (seed + 7919u) & 65535u;
        makePlan(g, seed, r.variation, after);
        if (!samePlan(before, after, g.cells)) {
            r.seed = seed, r.changed = true;
            return r;
        }
    }
    r.seed = (p.seed + 7919u) & 65535u;
    return r;
}

} // namespace ringo
#include "Legacy.h"
namespace ringo {
// Tuning of the beta.4 Character. Compile-time constants in the product; tests/study.cpp defines RINGO_STUDY
// to run ablations of exactly this code.
struct Tuning {
    double punch = 10, tail = 2.8, floor = .008, punchTrim = -5, clarityTrim = -2;
    double airMax = 8, airSpan = 3, midCut = 1.6;
    double rec[4] = {.88, 1.35, .75, .45}, lift[4] = {1, 3.5, .4, 0}, compress = 1;
    double bodyAttack = 1, bodyRelease = 22;
    double drive = 8, even = .22, comp = 5;
    double interaction = 3;   // dB given back only when all four controls are up (× c·b·p·h), see docs/beta4
    int compDelay = 0;        // base samples of extra delay on the compensation envelope
    bool correlation = true;  // even term follows the L/R common component
};
#ifdef RINGO_STUDY
inline Tuning tune;
#else
inline constexpr Tuning tune{};
#endif

// Thickness: four independently controlled bands (Data Pack §4). A difference bank of one-poles at 95, 400 and
// 3500 Hz telescopes to the input, so equal gains reconstruct it exactly. Each band has its own 2 ms power,
// 400 ms reference, relative threshold, 8 dB knee, attack/release, and a 160 ms recovery that returns part of
// the achieved reduction. The four gains share nothing but the knob.
struct Body {
    double low[2][3]{}, P[4]{}, S[4]{}, G[4]{}, M[4]{};
    double T[4]{}, D[4]{}, U[4]{}; // last threshold, requested reduction and applied gain in dB, for traces
    double k[3]{}, a[4]{}, r[4]{}, kp = 0, ks = 0, km = 0;
    void prepare(double fs) {
        auto tau = [=](double ms) { return -std::expm1(-1000 / (fs * ms)); };
        const double f[] = {95, 400, 3500}, at[] = {6, tune.bodyAttack, 3, 2}, re[] = {75, tune.bodyRelease, 45, 40};
        for (int j = 0; j < 3; ++j)
            k[j] = tau(1000 / (6.283185307179586 * std::min(f[j], .45 * fs)));
        for (int j = 0; j < 4; ++j)
            a[j] = tau(at[j]), r[j] = tau(re[j]);
        kp = tau(2), ks = tau(400), km = tau(160);
        reset();
    }
    void reset() {
        for (auto &c : low)
            std::fill(std::begin(c), std::end(c), 0.);
        for (auto *x : {P, S, G, M, T, D, U})
            std::fill(x, x + 4, 0.);
    }
    static double db(double u) { return 10 * std::log10(std::max(1e-12, u)); }
    static double knee(double z) { return z <= -4 ? 0 : z >= 4 ? z : (z + 4) * (z + 4) / 16; }
    Frame step(Frame x, double b, double h) {
        constexpr double off[] = {3, 6, 3, 1}, slope[] = {.55, .72, .56, .4}, cap[] = {7, 10, 7, 5};
        const double in[] = {x.l, x.r};
        double B[2][4], y[] = {x.l, x.r};
        for (int c = 0; c < 2; ++c) {
            double prev = 0;
            for (int j = 0; j < 3; ++j) {
                double &v = low[c][j];
                v += k[j] * (in[c] - v);
                if (std::abs(v) < 1e-30)
                    v = 0;
                B[c][j] = v - prev;
                prev = v;
            }
            B[c][3] = in[c] - prev;
        }
        bool active = b > 0 || h > 0;
        for (int j = 0; j < 4; ++j) {
            double e = .5 * (B[0][j] * B[0][j] + B[1][j] * B[1][j]);
            P[j] += kp * (e - P[j]) + 1e-30, S[j] += ks * (e - S[j]) + 1e-30; // the bias keeps decays normal
            double A = db(S[j]), valid = clamp((A + 65) / 15, 0., 1.);
            T[j] = clamp(A - off[j], -52., -9.);
            D[j] = tune.compress * valid * std::min(cap[j], knee(db(P[j]) - T[j]) * slope[j]);
            G[j] += (D[j] > G[j] ? a[j] : r[j]) * (D[j] - G[j]);
            M[j] += km * (G[j] - M[j]);
            if (!active) {
                U[j] = 0;
                continue;
            }
            double u = b * clamp(tune.rec[j] * M[j] + tune.lift[j] * valid - G[j], -9., 5.);
            if (j == 3)
                u += h * (tune.airMax - tune.airSpan * clamp((A + 30) / 18, 0., 1.));
            if (j == 2)
                u -= tune.midCut * h;
            U[j] = u;
            double dg = std::expm1(.1151292546497023 * u);
            for (int c = 0; c < 2; ++c)
                y[c] += dg * B[c][j];
        }
        return active ? Frame{float(y[0]), float(y[1])} : x; // exact input at neutral
    }
};

// Character: Punch, Thickness and Clarity at the base rate, then the oversampled asymmetric Colour residual.
class Character {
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
    double aF = 0, rF = 0, aS = 0, rS = 0;
    double aE = 0, rE = 0, k720 = 0, k9 = 0, kC = 0, smooth = 0;
    double fast = 0, slow = 0, e = 0;
    double l720[2]{}, l9[2]{}, common = 0, total = 0;
    double iDelay[64]{}, eDelay[64]{};
    Body bands;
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
    const Body &trace() const { return bands; }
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
        bands.prepare(fs);
        kC = tau(.010, F);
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
        bands.reset();
        std::fill(std::begin(iDelay), std::end(iDelay), 0.);
        hot = false;
    }
    void clearColour() {
        for (auto &r : res)
            std::fill(r.begin(), r.end(), 0.f);
        resPos = 0;
        e = common = total = 0;
        std::fill(std::begin(eDelay), std::end(eDelay), 0.);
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
        double attack = clamp((fast - slow) / (fast + tune.floor), 0., 1.);
        double gain = tune.punchTrim * p + tune.clarityTrim * hgt +
                      p * (tune.punch * attack - tune.tail * (1 - attack) * slow / (slow + .05));
        Frame w = bands.step(x, b, hgt);
        if (gain != 0)
            w = w * float(std::pow(10., gain / 20));
        const float z[] = {w.l, w.r};
        // Delay the linear path by the 64-sample FIR round trip.
        Frame y{zDelay[0][zPos], zDelay[1][zPos]};
        float cOut = cDelay[zPos];
        zDelay[0][zPos] = z[0];
        zDelay[1][zPos] = z[1];
        cDelay[zPos] = float(c);
        double inter = iDelay[zPos];
        iDelay[zPos] = tune.interaction * c * b * p * hgt;
        int slotNow = zPos;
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
        double d = 1 + tune.drive * c, makeup = std::pow(10., 3.8 * c * c / 20);
        float high[2][8];
        for (int ph = 0; ph < M; ++ph) {
            const float *k = &up[ph * 72];
            for (int ch = 0; ch < 2; ++ch)
                high[ch][ph] = dot(k, &hist[ch][histPos + 128 - 64], 65);
            double lvl = std::max(std::abs(high[0][ph]), std::abs(high[1][ph]));
            e += (lvl > e ? aE : rE) * (lvl - e);
            // Even harmonics of opposite channels would add in mono: scale the even term by the common share.
            double sum = high[0][ph] + high[1][ph];
            common += kC * (sum * sum - common) + 1e-30;
            total += kC * (2. * (high[0][ph] * double(high[0][ph]) + high[1][ph] * double(high[1][ph])) - total) + 1e-30;
            double even = tune.even * c * (tune.correlation ? clamp(common / (total + 1e-12), 0., 1.) : 1.);
            double sag = 1 / (1 + .38 * c * std::min(2., e / .25));
            for (int ch = 0; ch < 2; ++ch) {
                double hi = high[ch][ph];
                l720[ch] += k720 * (hi - l720[ch]);
                double u = hi + c * (.26 * l720[ch] - .09 * (hi - l720[ch]));
                double q = std::tanh(d * sag * u);
                double delta = makeup * (q + even * q * q) / d - hi;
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
        // Bounded make-up for the sag, only while the material is hot enough to have been pulled down.
        eDelay[slotNow] = e;
        double env = tune.compDelay ? eDelay[(slotNow + 64 - tune.compDelay) & 63] : e;
        double post = tune.comp * cOut * cOut * clamp((env - .12) / .22, 0., 1.) + inter;
        float g = post != 0 ? float(std::pow(10., post / 20)) : 1.f;
        return {(y.l + cOut * down[0]) * g, (y.r + cOut * down[1]) * g};
    }
};

// Finite raised-cosine ramp. Restarts from the current value and lands exactly on the target.
struct Ramp {
    double value = 0, from = 0, to = 0;
    int pos = 0, length = 1;
    void jump(double x) { value = from = to = x, pos = length; }
    void set(double x) {
        if (x != to) {
            from = value, to = x, pos = 0;
        }
    }
    double next() {
        if (pos >= length)
            return value = to;
        ++pos;
        value = from + (to - from) * raised(double(pos) / length);
        return value;
    }
};

// One metronome clock (Data Pack §6): the sounding click, one releasing click and, when both are busy, a held
// value that fades. Its length is fixed in time and never follows the latency.
class Click {
    struct Voice {
        int age = -1;
        double hz = 0, gain = 0;
    } cur, rel;
    int length = 1, fade = 1, relAge = 0, relLen = 1, holdAge = 0;
    double fs = 48000, hold = 0, last = 0;
    double sound(const Voice &v) const {
        if (v.age < 0 || v.age >= length)
            return 0;
        double t = v.age / fs;
        return v.gain * std::sin(6.283185307179586 * v.hz * t) * std::exp(-180 * t) * std::min(1., (.024 - t) / .004);
    }

  public:
    void prepare(double rate) {
        fs = rate, length = int(std::ceil(.024 * fs)), fade = std::max(1, int(.001 * fs));
        reset();
    }
    void reset() { cur = rel = Voice{}, hold = last = 0, holdAge = 0; }
    bool active() const { return cur.age >= 0 || rel.age >= 0 || hold != 0; }
    int age() const { return cur.age; }
    void scale(double x) { cur.gain *= x; }
    void release() {
        if (cur.age < 0)
            return;
        if (rel.age >= 0) // both occupied: crossfade from the current sum
            hold = last, holdAge = 0, rel.age = -1;
        else
            rel = cur, relAge = 0, relLen = std::max(1, std::min(fade, length - cur.age));
        cur.age = -1;
    }
    void trigger(double hz, double gain) {
        release();
        cur = {0, hz, gain};
    }
    double next() {
        double y = sound(cur);
        if (cur.age >= 0 && ++cur.age >= length)
            cur.age = -1;
        if (rel.age >= 0) {
            y += sound(rel) * (1 - raised(double(relAge) / relLen));
            ++rel.age;
            if (++relAge >= relLen)
                rel.age = -1;
        }
        if (hold != 0) {
            y += hold * (1 - raised(double(holdAge) / fade));
            if (++holdAge >= fade)
                hold = 0;
        }
        return last = y;
    }
};

class Engine {
    double fs = 48000;
    int lag = 0, render = 0, wMax = 1, hop = 1, minWindow = 1;
    static constexpr int H = 64;
    std::vector<Frame> audio;
    std::vector<double> stamps; // quarter position of every 32nd input sample
    Time clock = 0;
    struct Attack {
        Time time = -1;
        float score = 0;
    };
    std::vector<Attack> events;
    float bandEnv[3]{}, prevLevel[3]{};
    double slowSum = 0, kSlow = 0, kFast = 0, kLow = 0, kMid = 0;
    Frame low, mid;
    struct Voice {
        Time delay = 0, start = 0, id = INT64_MIN;
        double length = 1; // samples
        bool dense = false;
    };
    Voice cur, next;
    bool pending = false, started = false;
    Time fadeFrom = 0, fadeTo = 0, lastSwitch = INT64_MIN / 2;
    Voice bridge;
    Time bridgeFrom = 0, bridgeTo = 0;
    uint64_t gridKey = ~0ull;
    Frame baseRing[128]{};
    Time markers[256]{};
    int markHead = 0, markTail = 0;
    Character tone;
    LegacyCharacter tone3;
    Click inClick, outClick;
    Ramp revisionMix; // 0 = beta.3 sound, 1 = beta.4 sound
    int revisionWarm = 0;
    bool run3 = false, run4 = true;
    Ramp rhythmMix, contourMix, charMix, mixRamp, bypassRamp;
    bool first = true;
    int warm = 0;
    Time lastIn = INT64_MIN, lastOut = INT64_MIN;
    int tickAge = 0;
    float tickHz = 0, tickGain = 0;
    uint32_t lockedSeed = 0, evolveOffset = 0;
    bool wasLocked = false, wasEvolving = false;
    uint32_t planSeed = ~0u;
    uint64_t planKey = ~0ull;
    float planVariation = -1;
    Plan plan;

    Frame read(Time i) const {
        if (i < oldest() || i > clock)
            return {};
        return audio[size_t(i) % audio.size()];
    }
    Time oldest() const { return std::max<Time>(0, clock - Time(audio.size()) + 1); }
    void analyse(Frame x) {
        low = low + (x - low) * float(kLow);
        mid = mid + (x - mid) * float(kMid);
        float levels[] = {low.peak(), (mid - low).peak(), (x - mid).peak()};
        double flux = 0, sum = 0;
        for (int i = 0; i < 3; ++i) {
            flux += std::max(0.f, levels[i] - bandEnv[i]);
            bandEnv[i] += float(kFast) * (levels[i] - bandEnv[i]);
            sum += levels[i];
        }
        slowSum += kSlow * (sum - slowSum);
        float score = x.peak() < .001f ? 0.f : float(flux / (slowSum + .003));
        auto &a = events[size_t(clock / hop) % events.size()];
        if (clock % hop == 0 || score > a.score)
            a = {clock, score};
    }
    // Normalised positive novelty, local maximum, proximity weighting.
    Time attackNear(Time center, Time radius) const {
        Time best = -1;
        double bestScore = 0;
        Time limit = clock - hop;
        for (Time b = std::max<Time>(0, (center - radius) / hop); b <= (center + radius) / hop; ++b) {
            auto a = events[size_t(b) % events.size()];
            if (a.time < oldest() + radius || a.time > limit || std::abs(a.time - center) > radius || a.score < .35f)
                continue;
            auto prev = events[size_t(b + events.size() - 1) % events.size()];
            auto nxt = events[size_t(b + 1) % events.size()];
            bool prevNear = prev.time < a.time && a.time - prev.time <= 2 * hop;
            bool nextNear = nxt.time > a.time && nxt.time - a.time <= 2 * hop && nxt.time <= limit;
            if ((prevNear && prev.score > a.score) || (nextNear && nxt.score > a.score))
                continue;
            double s = a.score * (1 - .6 * double(std::abs(a.time - center)) / double(radius));
            if (s > bestScore)
                bestScore = s, best = a.time;
        }
        if (best < 0)
            return -1;
        // Walk back up to 1 ms to the attack foot.
        float threshold = .16f * read(best).peak();
        Time foot = best;
        while (foot > best - hop && foot > oldest() && read(foot).peak() > threshold)
            --foot;
        return foot;
    }
    // Match a stationary join: stereo squared error over the fade, small offset penalty.
    Time correlate(Time r, Time b, int W, Time oldDelay, Time radius, int lags, int points) const {
        if (W < 2 || radius < 1)
            return r;
        double best = 1e300;
        Time choice = r;
        double energy0 = 0;
        for (int m = 0; m < points; ++m) {
            Time t = b - W + Time(m) * W / points;
            energy0 += read(t - oldDelay).peak();
        }
        if (energy0 == 0)
            return r;
        for (int i = 0; i < lags; ++i) {
            Time off = -radius + (2 * radius * i) / std::max(1, lags - 1);
            Time c = r + off;
            if (c - W < oldest() || c + radius > clock)
                continue;
            double err = 0, energy = 0;
            for (int m = 0; m < points; ++m) {
                Time t = b - W + Time(m) * W / points;
                Frame a = read(t - oldDelay), n = read(c + t - b);
                Frame d = a - n;
                err += double(d.l) * d.l + double(d.r) * d.r;
                energy += double(a.l) * a.l + double(a.r) * a.r + double(n.l) * n.l + double(n.r) * n.r;
            }
            double score = err / (energy + 1e-12) + .01 * double(off) * off / (double(radius) * radius);
            if (score < best || (score == best && std::abs(off) < std::abs(choice - r)))
                best = score, choice = c;
        }
        return choice;
    }
    // Sample position of an absolute quarter-note position, using stored history stamps.
    double sampleAt(double q, Time u, double qu, double spq) const {
        if (q >= qu || stamps.empty())
            return u + (q - qu) * spq;
        Time newest = clock / 32, first = (oldest() + 31) / 32;
        if (newest - first < 1)
            return u + (q - qu) * spq;
        auto at = [&](Time k) { return stamps[size_t(k) % stamps.size()]; };
        if (q >= at(newest))
            return u + (q - qu) * spq;
        if (q < at(first))
            return double(first * 32) + (q - at(first)) * spq;
        Time lo = first, hi = newest;
        while (hi - lo > 1) {
            Time mid = (lo + hi) / 2;
            (at(mid) <= q ? lo : hi) = mid;
        }
        double a = at(lo), b = at(hi);
        return 32. * lo + (b > a ? 32. * (q - a) / (b - a) : 0.);
    }
    uint32_t seedFor(Time id, const Grid &g, const Settings &p) {
        uint32_t cycle = uint32_t(Grid::floorDiv(id, g.cells));
        if (p.locked)
            return lockedSeed;
        if (p.evolve && p.variation > 0)
            return evolveSeed(p.seed, cycle + evolveOffset);
        return p.seed & 65535u;
    }
    const Plan &planFor(const Grid &g, uint32_t seed, float variation) {
        if (seed != planSeed || g.key != planKey || variation != planVariation) {
            makePlan(g, seed, variation, plan);
            planSeed = seed, planKey = g.key, planVariation = variation;
        }
        return plan;
    }
    // Choose the source for cell id starting at sample b. Returns the integer tap delay.
    Voice choose(Time id, Time b, double length, const Settings &p, const Grid &g, Time u, double qu, double spq,
                 int W, const Voice *old) {
        Voice v;
        v.id = id, v.start = b, v.length = length;
        v.dense = length < minWindow;
        int j = int(id - Grid::floorDiv(id, g.cells) * g.cells);
        uint32_t seed = seedFor(id, g, p);
        const Plan &pl = planFor(g, seed, p.variation);
        int src = j < kMaxCells ? pl.src[j] : baseSource(j, g.cells, g.sources);
        current = j, activeSeed = seed, source = src;
        double I = g.inBar, phase = src * I / g.sources;
        double Qb = g.boundary(id, p.swing);
        double reach = double(render - wMax - (wMax + hop) - hop) / fs; // seconds of usable future
        double lookQ = std::max(0., std::min(.012, reach)) * fs / spq; // quarters
        double target = p.anchor + phase + I * std::floor((Qb - p.anchor - phase + lookQ) / I);
        Time radius = Time(std::min(.005 * fs, .2 * length));
        Time r = Time(std::floor(sampleAt(target, u, qu, spq) + .5));
        Time floorValid = oldest() + W + radius + 1;
        limited = false;
        if (r < floorValid) {
            // Most recent complete source slot, then live input.
            double slot = I / g.sources;
            double q2 = std::floor((Qb + lookQ) / slot - 1e-9) * slot;
            Time r2 = Time(std::floor(sampleAt(q2, u, qu, spq) + .5));
            limited = true;
            r = r2 >= floorValid ? r2 : b;
            if (r < floorValid)
                r = b;
        }
        bool identity = old && r == b - old->delay;
        if (!identity && r != b && length >= .003 * fs) {
            Time a = attackNear(r, radius);
            if (a >= 0 && a >= floorValid)
                r = a;
            else if (old) {
                bool small = length < .010 * fs;
                Time rad = Time(std::min(.002 * fs, .2 * length));
                r = correlate(r, b, W, old->delay, rad, small ? 17 : 65, small ? 12 : 24);
            }
        }
        // A tap reads r + (t − b): never beyond the newest written sample.
        v.delay = b - r;
        if (v.delay < -(render - hop))
            v.delay = -(render - hop);
        return v;
    }
    double gateAt(const Voice &v, Time t, float g) const {
        if (g >= 1)
            return 1;
        double duty = .04 + .96 * g;
        double out;
        if (v.dense)
            out = duty;
        else {
            double a = double(t - v.start);
            if (a < 0)
                return 1;
            double T = v.length, end = duty * T;
            double edge = std::max(1., std::min({.005 * fs, .03 * T, .5 * end}));
            out = raised((end - a) / edge);
        }
        if (g > .97)
            out += (1 - out) * raised((g - .97) / .03);
        return out;
    }
    Frame tap(const Voice &v, Time t, float g) const { return read(t - v.delay) * float(gateAt(v, t, g)); }
    void mark(Time b) {
        markers[markHead & 255] = b;
        ++markHead;
        if (markHead - markTail > 256)
            markTail = markHead - 256;
    }
    Frame rhythm(Time u, double qu, double spq, const Settings &p, const Grid &g) {
        double qe = qu + (.5 - 1e-9) / spq; // a boundary at sample b belongs to b (ties later)
        Time id = g.cellAt(qe, p.swing);
        auto sampleOf = [&](double Q) { return u + Time(std::floor((Q - qu) * spq + .5)); };
        auto lengthOf = [&](Time k) { return (g.boundary(k + 1, p.swing) - g.boundary(k, p.swing)) * spq; };
        bool structural = g.key != gridKey;
        if (pending && u >= next.start) {
            bridge = cur, bridgeFrom = fadeFrom, bridgeTo = fadeTo;
            cur = next;
            pending = false;
            lastSwitch = u;
            ++physical;
            mark(cur.start);
        }
        if (!started || structural || (id != cur.id && !pending)) {
            Time b = sampleOf(g.boundary(id, p.swing));
            double length = lengthOf(id);
            bool dense = length < minWindow;
            bool due = !started || structural || !dense || u - lastSwitch >= minWindow;
            if (due) {
                logical += started && id > cur.id ? id - cur.id : 1;
                Voice old = cur;
                bool had = started;
                int W = had ? std::min(wMax, std::max(2, int(.4 * minWindow))) : 0;
                if (had && !dense && !structural)
                    W = std::min<int>(wMax, std::max(2, int(.4 * std::min(old.length, length))));
                cur = choose(id, b, length, p, g, u, qu, spq, W, had ? &old : nullptr);
                if (had) {
                    bridge = old, bridgeFrom = u, bridgeTo = u + W;
                }
                if (b == u || !had || (dense && !structural))
                    mark(b < u ? u : b);
                lastSwitch = u;
                ++physical;
                pending = false;
                gridKey = g.key;
                started = true;
            }
        }
        // Plan the next boundary once, ahead of time, and fade into it before b.
        if (!pending && started) {
            Time nid = cur.id + 1;
            double Qn = g.boundary(nid, p.swing);
            Time b = sampleOf(Qn);
            double length = lengthOf(nid);
            if (b - u <= wMax && length >= minWindow) {
                int W = std::min<int>(wMax, int(.4 * std::min(cur.length, length)));
                W = int(std::min<Time>(W, std::max<Time>(0, b - u)));
                if (W >= 2 || b - u <= 1) {
                    next = choose(nid, b, length, p, g, u, qu, spq, W, &cur);
                    fadeFrom = b - W, fadeTo = b;
                    pending = true;
                }
            }
        }
        dense = cur.dense;
        Frame y = tap(cur, u, p.gate);
        if (pending && u >= fadeFrom && fadeTo > fadeFrom) {
            int W = int(fadeTo - fadeFrom);
            double w = W > 1 ? .5 - .5 * std::cos(3.14159265358979323846 * double(u - fadeFrom) / (W - 1)) : 1;
            y = y * float(1 - w) + tap(next, u, p.gate) * float(w);
        } else if (u < bridgeTo && bridgeTo > bridgeFrom) {
            int W = int(bridgeTo - bridgeFrom);
            double w = W > 1 ? .5 - .5 * std::cos(3.14159265358979323846 * double(u - bridgeFrom) / (W - 1)) : 1;
            y = tap(bridge, u, p.gate) * float(1 - w) + y * float(w);
        }
        return y;
    }
    // Linked accent contour per written pulse. Swung pulses use their actual span at 1×.
    double contourGain(double qu, double spq, const Settings &p, const Grid &g) const {
        double local = qu - std::floor(qu / g.bar) * g.bar;
        double start, end;
        int pulse;
        if (g.cuts == 1 && p.swing != 0) {
            Time id = g.cellAt(qu, p.swing);
            int j = int(id - Grid::floorDiv(id, g.cells) * g.cells);
            pulse = j;
            start = g.boundary(j, p.swing), end = g.boundary(j + 1, p.swing);
            if (local < start)
                local += g.bar;
        } else {
            pulse = clamp(int(std::floor(local / g.beat)), 0, g.n - 1);
            start = pulse * g.beat, end = start + g.beat;
        }
        double T = (end - start) * spq, t = (local - start) * spq;
        double h = std::min(.003 * fs, .08 * T);
        double w = g.weight(pulse), nw = g.weight((pulse + 1) % g.n);
        double b = raised((t - T + h) / h);
        double a = (1 - b) * w * std::exp(-t / (.42 * T)) + b * nw;
        return std::pow(10., (-4 + 6 * a + g.compensation) / 20);
    }

  public:
    uint32_t cycle = 0, activeSeed = 1;
    int current = 0, source = 0;
    Frame lastDry; // input aligned with the output sample, for the editor's Compare trace
    bool characterNeutral() const { return run4 ? tone.neutral() : tone3.neutral(); }
    const Body &trace() const { return tone.trace(); }
    uint32_t faults = 0; // nonfinite samples contained so far
    double cyclePosition = 0; // fraction of the output cycle at the output sample
    bool cut = false, tick = false, dense = false, limited = false;
    uint64_t logical = 0, physical = 0;
    int latency() const { return lag; }
    int renderDelay() const { return render; }
    static constexpr int characterDelay() { return H; }
    void prepare(double rate) {
        fs = rate;
        lag = int(.024 * fs + .5);
        render = lag - H;
        wMax = std::max(2, int(std::lround(.005 * fs)));
        minWindow = std::max(2, int(std::lround(.001 * fs)));
        hop = std::max(1, int(fs * .001));
        audio.assign(size_t(fs * 12) + lag, Frame{});
        events.assign(audio.size() / hop + 2, Attack{});
        stamps.assign(audio.size() / 32 + 2, 0.);
        auto coeff = [&](double t) { return -std::expm1(-1 / (fs * t)); };
        kLow = coeff(1 / (180 * 6.283185));
        kMid = coeff(1 / (4500 * 6.283185));
        kFast = coeff(.001);
        kSlow = coeff(.030);
        int fade = std::max(1, int(std::lround(.005 * fs)));
        for (Ramp *r : {&rhythmMix, &contourMix, &charMix, &mixRamp, &bypassRamp})
            r->length = fade;
        revisionMix.length = std::max(1, int(std::lround(.010 * fs)));
        tone.prepare(rate);
        tone3.prepare(rate);
        inClick.prepare(rate);
        outClick.prepare(rate);
        reset();
    }
    void reset() {
        clock = 0;
        started = pending = false;
        cur = next = bridge = Voice{};
        bridgeFrom = bridgeTo = fadeFrom = fadeTo = 0;
        lastSwitch = INT64_MIN / 2;
        gridKey = ~0ull;
        markHead = markTail = 0;
        for (auto &f : baseRing)
            f = {};
        lastIn = lastOut = INT64_MIN;
        tickAge = lag;
        tickGain = 0;
        first = true;
        warm = 0;
        low = mid = {};
        slowSum = 0;
        for (int i = 0; i < 3; ++i)
            bandEnv[i] = prevLevel[i] = 0;
        for (auto &a : events)
            a = {};
        tone.reset();
        tone3.reset();
        inClick.reset();
        outClick.reset();
        revisionWarm = 0;
        logical = physical = 0;
        cycle = 0;
        dense = limited = false;
        wasLocked = false;
        evolveOffset = 0;
        planSeed = ~0u;
    }
    Frame process(Frame x, const Settings &p, const Grid &g, double ppq, double bpm) {
        if (!(std::abs(x.l) < 1e15f && std::abs(x.r) < 1e15f)) // NaN, infinity or a value no host means
            x = {}, ++faults;
        audio[size_t(clock) % audio.size()] = x;
        if (clock % 32 == 0)
            stamps[size_t(clock / 32) % stamps.size()] = ppq;
        analyse(x);
        double spq = fs * 60 / bpm;
        // Lock captures the audible seed once; unlock continues the same plan.
        if (p.locked && !wasLocked)
            lockedSeed = started ? activeSeed : (p.evolve && p.variation > 0 ? evolveSeed(p.seed, 0) : p.seed);
        if (!p.locked && wasLocked && p.evolve) {
            // Solve seed + 761·(cycle + offset) ≡ lockedSeed (mod 65536). 761 is odd and invertible.
            uint32_t inv = 761u;
            for (int i = 0; i < 4; ++i)
                inv *= 2u - 761u * inv;
            evolveOffset = ((lockedSeed - p.seed) * inv - cycle) & 65535u;
        }
        wasLocked = p.locked;
        cut = tick = false;
        if (first) {
            rhythmMix.jump(g.neutral ? 0 : 1);
            contourMix.jump(g.contour ? 1 : 0);
            charMix.jump(p.character ? 1 : 0);
            mixRamp.jump(p.mix);
            bypassRamp.jump(p.bypass ? 1 : 0);
            revisionMix.jump(p.revision ? 1 : 0);
            run4 = p.revision != 0, run3 = !run4;
            tone.setControls(p, true);
            tone3.setControls(p, true);
            first = false;
        }
        // ---- rhythm at u = n − R
        Time u = clock - render;
        double qu = ppq - render / spq;
        rhythmMix.set(g.neutral ? 0 : 1);
        contourMix.set(g.contour ? 1 : 0);
        double rm = rhythmMix.next(), cm = contourMix.next();
        Frame base{};
        if (u >= 0) {
            Frame in = read(u);
            if (rm > 0 || !g.neutral || started) {
                Frame r = rhythm(u, qu, spq, p, g);
                if (cm > 0)
                    r = r * float(1 + cm * (contourGain(qu, spq, p, g) - 1));
                base = rm >= 1 ? r : rm <= 0 ? in : in + (r - in) * float(rm);
            } else
                base = in;
            cycle = uint32_t(Grid::floorDiv(cur.id == INT64_MIN ? 0 : cur.id, g.cells));
        }
        // ---- Character at u, emerges H later at v
        bool want = p.character && !p.bypass;
        if (want && charMix.to == 0 && charMix.value == 0 && warm == 0)
            warm = 2 * H + 32; // prewarm the FIR history before fading up
        // A recalled beta.3 sound and the beta.4 sound share one latency. Switching warms the incoming path
        // for 200 ms (its FIR needs 160 samples, its level detectors longer), crossfades for 10 ms, then runs a
        // single path again.
        bool &incoming = p.revision ? run4 : run3;
        if (!incoming) {
            incoming = true;
            if (p.revision)
                tone.reset(), tone.setControls(p, true);
            else
                tone3.reset(), tone3.setControls(p, true);
            revisionWarm = std::max(2 * H + 32, int(.2 * fs));
        }
        if (revisionWarm > 0)
            --revisionWarm;
        else
            revisionMix.set(p.revision ? 1 : 0);
        double rv = revisionMix.next();
        if (revisionWarm == 0 && rv == (p.revision ? 1 : 0))
            (p.revision ? run3 : run4) = false;
        bool running = want || charMix.value > 0 || warm > 0;
        Frame shaped{}, shaped3{};
        if (run4) {
            tone.setControls(p, false);
            shaped = tone.process(base, running);
            if (!std::isfinite(shaped.l) || !std::isfinite(shaped.r))
                tone.reset(), shaped = {}, ++faults;
        }
        if (run3) {
            tone3.setControls(p, false);
            shaped3 = tone3.process(base, running);
            if (!std::isfinite(shaped3.l) || !std::isfinite(shaped3.r))
                tone3.reset(), shaped3 = {}, ++faults;
        }
        if (!run4 || rv <= 0)
            shaped = shaped3;
        else if (run3 && rv < 1)
            shaped = shaped3 + (shaped - shaped3) * float(rv);
        if (warm > 0 && --warm == 0)
            charMix.set(1);
        if (!want) {
            warm = 0;
            charMix.set(0);
        } else if (warm == 0)
            charMix.set(1);
        double chm = charMix.next();
        Frame baseV = baseRing[size_t(clock - H) & 127];
        baseRing[size_t(clock) & 127] = base;
        // ---- output at v = n − L
        Time vIdx = clock - lag;
        Frame dry = read(vIdx);
        lastDry = dry;
        Frame wet = chm <= 0 ? baseV : chm >= 1 ? shaped : baseV + (shaped - baseV) * float(chm);
        mixRamp.set(p.mix);
        double mx = mixRamp.next();
        Frame y = mx <= 0 ? dry : mx >= 1 ? wet : dry + (wet - dry) * float(mx);
        bool processed = mx > 0 && (rm > 0 || (chm > 0 && !characterNeutral()));
        double q = ppq - lag / spq;
        cyclePosition = q / g.bar - std::floor(q / g.bar);
        if (clock >= lag) {
            // beta.4 counts the input meter from the host's bar origin; beta.3 counted from zero.
            double qi = p.revision ? q - p.anchor : q;
            double ea = qi * p.in.d * .25, eb = q / g.beat;
            Time a = Time(std::floor(ea + 1e-10)), b = Time(std::floor(eb + 1e-10));
            bool i = p.inputClick && a != lastIn, o = p.outputClick && b != lastOut;
            if (p.revision) {
                // Starting or enabling between two pulses is not an event.
                i = i && ea - double(a) < p.in.d * .25 / spq;
                o = o && eb - double(b) < 1 / (g.beat * spq);
                if (!p.bypass && (i || o)) {
                    constexpr double half = .70710678118654752;
                    int pulse = int((b % g.n + g.n) % g.n);
                    if (i) {
                        bool strong = (a % p.in.n + p.in.n) % p.in.n == 0;
                        inClick.trigger(strong ? 1485 : 990, strong ? .42 : .28);
                    }
                    if (o)
                        outClick.trigger(pulse == 0 ? 1760 : g.groupStart(pulse) ? 1584 : 1320,
                                         pulse == 0 ? .42 : g.groupStart(pulse) ? .34 : .28);
                    // Pulses that coincide (rounding may split them by one sample) share the headroom.
                    if (i && o)
                        inClick.scale(half), outClick.scale(half);
                    else if ((i && outClick.age() == 1) || (o && inClick.age() == 1))
                        inClick.scale(half), outClick.scale(half);
                    tick = true;
                }
            } else if ((i || o) && !p.bypass && tickAge >= int(fs * .003)) {
                bool strong = (i && a % p.in.n == 0) || (o && b % g.n == 0);
                bool group = o && g.groupStart(int((b % g.n + g.n) % g.n));
                tickHz = strong ? 1760.f : o ? 1320.f : 990.f;
                tickGain = strong ? .18f : group ? .135f : .105f;
                tickAge = 0;
                tick = true;
            }
            lastIn = a;
            lastOut = b;
        }
        if (!(p.inputClick || p.outputClick))
            tickAge = lag;
        if (!p.inputClick || !p.revision)
            inClick.release();
        if (!p.outputClick || !p.revision)
            outClick.release();
        bool clicking = tickAge < lag;
        if (clicking) {
            double t = tickAge++ / fs;
            float v = float(tickGain * std::sin(6.283185 * tickHz * t) * std::exp(-350 * t));
            y = y + Frame{v, v};
        }
        if (inClick.active() || outClick.active()) {
            float v = float(inClick.next() + outClick.next());
            y = y + Frame{v, v};
            clicking = true;
        }
        if ((processed || clicking) && y.peak() > .95f) {
            float a = y.peak();
            y = y * ((.95f + .05f * std::tanh((a - .95f) * 20)) / a);
        }
        bypassRamp.set(p.bypass ? 1 : 0);
        double bw = bypassRamp.next();
        if (bw >= 1)
            y = dry;
        else if (bw > 0)
            y = y + (dry - y) * float(bw);
        // Markers emerge when the boundary reaches the output, once.
        while (markTail != markHead && markers[markTail & 255] + lag < clock)
            ++markTail;
        if (markTail != markHead && markers[markTail & 255] + lag == clock && clock >= lag) {
            cut = rm > 0;
            ++markTail;
        }
        ++clock;
        return y;
    }
};
} // namespace ringo
