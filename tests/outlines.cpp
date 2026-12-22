// Letter shapes: loads the embedded fonts 20 times through GDI+ and through the editor's own reader.
// GDI+ is reported only (on Windows it can hand out another typeface); the reader must give the same outline
// every time and match the font's true metrics (tests/fixtures/letters.h).
//   outlines.exe [Ringo.vst3]
#include <windows.h>
#include <objidl.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <set>
#include <span>
#include <string>
#include "../src/Surface.h"
#include "fixtures/letters.h"
using namespace ringo;
static uint64_t hash(const Gdiplus::GraphicsPath &p, float advance) {
    int n = p.GetPointCount();
    std::vector<Gdiplus::PointF> at(size_t(n) + 1);
    p.GetPathPoints(at.data(), n);
    uint64_t h = 1469598103934665603ull;
    auto add = [&](float v) {
        uint32_t k;
        std::memcpy(&k, &v, 4);
        h = (h ^ k) * 1099511628211ull;
    };
    add(advance);
    for (int i = 0; i < n; ++i)
        add(at[size_t(i)].X), add(at[size_t(i)].Y);
    return h;
}
int main(int argc, char **argv) {
    setbuf(stdout, nullptr);
    auto module = LoadLibraryExA(argc > 1 ? argv[1] : "Ringo.vst3", nullptr, LOAD_LIBRARY_AS_DATAFILE);
    ULONG_PTR token = 0;
    Gdiplus::GdiplusStartupInput startup;
    Gdiplus::GdiplusStartup(&token, &startup, nullptr);
    int bad = 0;
    for (int id : {2, 3}) {
        auto r = FindResourceW(module, MAKEINTRESOURCEW(id), MAKEINTRESOURCEW(10));
        if (!r)
            return puts("font resource missing"), 1;
        auto data = LockResource(LoadResource(module, r));
        DWORD size = SizeofResource(module, r);
        std::span<const Letter> truth = id == 2 ? std::span<const Letter>(kNarrowTruth) : std::span<const Letter>(kMonoTruth);
        std::vector<std::set<uint64_t>> seen[2]{std::vector<std::set<uint64_t>>(truth.size()), std::vector<std::set<uint64_t>>(truth.size())};
        float apart[2]{};
        int wrongLoads = 0;
        for (int load = 0; load < 20; ++load) {
            Gdiplus::PrivateFontCollection all;
            Gdiplus::FontFamily family[1];
            int found = 0;
            if (all.AddMemoryFont(data, INT(size)) != Gdiplus::Ok || all.GetFamilies(1, family, &found) != Gdiplus::Ok || found != 1)
                return puts("font did not load"), 1;
            Outlines shapes[2];
            shapes[0].use(family), shapes[1].use(family, data, size);
            bool off = false;
            for (int k = 0; k < 2; ++k)
                for (size_t i = 0; i < truth.size(); ++i) {
                    auto &t = truth[i];
                    auto &q = shapes[k].glyph(t.c);
                    seen[k][i].insert(hash(*q.path, q.advance));
                    Gdiplus::RectF b;
                    q.path->GetBounds(&b);
                    float d = std::max({std::fabs(b.X - t.l), std::fabs(b.Y - t.t), std::fabs(b.GetRight() - t.r), std::fabs(b.GetBottom() - t.b),
                                        std::fabs(q.advance - t.advance)});
                    apart[k] = std::max(apart[k], d);
                    off = off || (!k && d > 40);
                }
            wrongLoads += off;
        }
        size_t varied[2]{};
        for (int k = 0; k < 2; ++k)
            for (auto &s : seen[k])
                varied[k] += s.size() > 1;
        printf("font %d, %zu letters, 20 loads: GDI+ wrong on %d loads (up to %.0f of 1000 units), %zu letters varied; "
               "the editor's reader within %.0f units, %zu varied\n", id, truth.size(), wrongLoads, apart[0], varied[0], apart[1], varied[1]);
        bad += varied[1] != 0 || apart[1] > 25;
    }
    puts(bad ? "FAILED" : "PASS");
    return bad;
}
