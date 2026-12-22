#pragma once
#include "Plugin.h"
namespace ringo {
struct Recipe {
    const wchar_t *name;
    int n, d, swing, chop, var, gate;
    bool fit = false;
    int colour = 0, punch = 0, body = 0, air = 0;
};
constexpr Recipe factory[] = {{L"Init", 4, 4, 0, 0, 0, 100},
                              {L"Three Steps", 3, 4, 0, 0, 0, 100},
                              {L"Five Alive", 5, 4, 8, 30, 0, 96},
                              {L"Seven Steps", 7, 8, 0, 0, 0, 100},
                              {L"Triplet Engine", 12, 8, 0, 0, 0, 93, true},
                              {L"Half Measure", 2, 4, 0, 26, 0, 100},
                              {L"Six In Four", 6, 8, 0, 30, 0, 92, true},
                              {L"Long Nine", 9, 8, 0, 26, 0, 100},
                              {L"Five In Four", 5, 4, 0, 0, 0, 94, true},
                              {L"Seven In Four", 7, 8, 0, 0, 0, 95, true},
                              {L"Soft Waltz", 3, 4, 12, 30, 4, 97},
                              {L"Twelve", 12, 8, 0, 27, 8, 86},
                              {L"Missing Beat", 7, 8, -12, 28, 14, 85},
                              {L"Eleven After Midnight", 11, 8, 9, 0, 16, 93},
                              {L"Thirteen", 13, 8, 16, 27, 11, 90},
                              {L"Short Change", 5, 8, 24, 0, 19, 74},
                              {L"Fifteen", 15, 16, 0, 0, 8, 96},
                              {L"Unbalanced", 7, 4, 10, 50, 25, 75},
                              {L"Five Over Three", 5, 3, 0, 30, 9, 100},
                              {L"Sevens", 7, 12, -9, 0, 13, 96},
                              {L"Three Groups", 9, 8, 8, 0, 14, 95},
                              {L"Rolling Eleven", 11, 16, 18, 27, 10, 80, true},
                              {L"Off Axis", 8, 12, 14, 28, 10, 95},
                              {L"Remainder", 17, 16, 8, 0, 9, 97},
                              {L"Crooked Pocket", 4, 4, 36, 53, 9, 76, false, 30, 34, 28, 12},
                              {L"Tokyo Shuffle", 4, 4, 43, 52, 16, 86, false, 23, 36, 30, 15},
                              {L"Late Train", 7, 8, 37, 30, 17, 85, false, 35, 26, 32, 12},
                              {L"Pocket Drummer", 4, 4, 25, 54, 4, 96, false, 12, 23, 22, 8},
                              {L"Flip Side", 6, 8, 20, 27, 27, 84, true, 33, 25, 18, 14},
                              {L"Basement", 4, 4, 19, 52, 22, 61, false, 41, 38, 31, 6},
                              {L"Dust Cover", 5, 4, 25, 57, 11, 81, false, 41, 18, 35, 8},
                              {L"Loose Ends", 9, 8, 34, 27, 16, 82, false, 22, 33, 16, 16},
                              {L"Broken Machine", 4, 4, -14, 75, 41, 68},
                              {L"Warehouse", 4, 4, 0, 55, 16, 51, false, 13, 50, 22, 9},
                              {L"Skip", 7, 8, 14, 27, 26, 62, true},
                              {L"Pressure", 3, 4, 0, 51, 29, 72, false, 14, 54, 37, 9},
                              {L"Motor", 8, 8, 0, 31, 24, 52},
                              {L"Staircase", 6, 4, 9, 51, 13, 60},
                              {L"After Hours", 5, 8, 22, 31, 18, 68, true},
                              {L"Ratchet", 4, 4, 18, 80, 43, 32},
                              {L"Split Tape", 11, 12, -36, 81, 72, 74},
                              {L"Glass", 19, 16, 42, 84, 81, 45},
                              {L"Splice", 7, 8, 0, 78, 95, 92},
                              {L"Pinwheel", 5, 7, 20, 53, 52, 60},
                              {L"Crosscurrent", 13, 12, -12, 78, 65, 75},
                              {L"Needle Drop", 4, 4, 12, 85, 84, 25},
                              {L"Negative Space", 7, 16, -31, 34, 42, 14},
                              {L"Loose Contacts", 9, 11, 32, 88, 87, 42},
                              {L"Long Phrases", 3, 4, 0, 0, 6, 100},
                              {L"Open Fifth", 5, 4, 0, 0, 8, 100},
                              {L"Slow Orbit", 6, 4, 0, 0, 11, 100, true},
                              {L"Refrain", 4, 4, 0, 0, 21, 100},
                              {L"Velvet", 3, 2, 0, 0, 8, 100, false, 14, 5, 21, 10},
                              {L"Bridge", 7, 4, 0, 0, 14, 100},
                              {L"Chorus Cut", 4, 4, 0, 25, 16, 92},
                              {L"Unfold", 9, 4, 0, 0, 13, 100, true},
                              {L"Heavy Hands", 4, 4, 0, 0, 0, 100, false, 12, 68, 36, 10},
                              {L"Bent Cassette", 4, 4, 0, 0, 0, 100, false, 70, 10, 22, 7},
                              {L"Low Shelf", 4, 4, 0, 0, 0, 100, false, 0, 0, 60, 0},
                              {L"Thin Air", 4, 4, 0, 0, 0, 100, false, 0, 4, 0, 35},
                              {L"Kick Weight", 4, 4, 0, 0, 0, 100, false, 18, 30, 53, 3},
                              {L"Brushes", 4, 4, 0, 0, 0, 100, false, 12, 18, 7, 25},
                              {L"Warm Print", 4, 4, 0, 0, 0, 100, false, 38, 9, 25, 8},
                              {L"Drum Glue", 4, 4, 0, 0, 0, 100, false, 25, 30, 23, 12}};
static_assert(std::size(factory) == 64);
// Browser categories in bank order. Factory identities and order never change.
constexpr const wchar_t *categories[] = {L"Meters", L"Odd time", L"Pockets", L"Machines", L"Phrases", L"Character"};
constexpr int categoryStart[] = {0, 10, 24, 32, 48, 56, 64};
inline int categoryOf(int n) {
    for (int c = 0; c < 6; ++c)
        if (n < categoryStart[c + 1])
            return c;
    return 5;
}
// User preset file. Version 2 is "RNGP", uint32 2, 25 doubles and one sound revision byte: 209 bytes.
// Version 1 (208 bytes) and the older raw 200-byte snapshot carry no revision and keep the beta.3 sound.
// Builds up to beta.3 do not read version 2.
constexpr uint32_t kPresetMagic = 0x504e4752, kPresetVersion = 2;
constexpr size_t kPresetSize = 8 + sizeof(Values) + 1;
inline bool decodePreset(const unsigned char *data, size_t size, Values &out, int &revision) {
    auto header = [&](uint32_t version) {
        return size >= 8 && std::memcmp(data, &kPresetMagic, 4) == 0 && std::memcmp(data + 4, &version, 4) == 0;
    };
    Values v;
    int r = 0;
    if (size == sizeof(Values))
        std::memcpy(v.data(), data, sizeof v);
    else if (size == 8 + sizeof(Values) && header(1))
        std::memcpy(v.data(), data + 8, sizeof v);
    else if (size == kPresetSize && header(2) && data[size - 1] <= 1)
        std::memcpy(v.data(), data + 8, sizeof v), r = data[size - 1];
    else
        return false;
    if (!validValues(v))
        return false;
    out = v, revision = r;
    return true;
}
inline std::array<unsigned char, kPresetSize> encodePreset(const Values &v, int revision) {
    std::array<unsigned char, kPresetSize> b{};
    std::memcpy(b.data(), &kPresetMagic, 4);
    std::memcpy(b.data() + 4, &kPresetVersion, 4);
    std::memcpy(b.data() + 8, v.data(), sizeof v);
    b.back() = (unsigned char)(revision ? 1 : 0);
    return b;
}
inline Values recipe(int n) {
    auto &f = factory[n];
    auto v = defaults();
    v[OutN] = normal(OutN, f.n);
    v[OutD] = normal(OutD, f.d);
    v[Fit] = f.fit;
    v[Swing] = normal(Swing, f.swing);
    v[Chop] = f.chop * .01;
    v[Variation] = f.var * .01;
    v[Gate] = f.gate * .01;
    if (f.colour + f.punch + f.body + f.air) {
        v[Character] = 1;
        v[Colour] = f.colour * .01;
        v[Punch] = f.punch * .01;
        v[Thickness] = f.body * .01;
        v[Clarity] = f.air * .01;
    }
    if (n)
        v[Seed] = normal(Seed, 1 + 317 * n);
    return v;
}
} // namespace ringo
