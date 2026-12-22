// Letter shapes: loads the embedded fonts 20 times through GDI+ and through the editor's own reader.
// GDI+ is reported only; the reader must give the same outline every time and agree with GDI+ on size.
//   outlines.exe [Ringo.vst3]
#include <windows.h>
#include <objidl.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <set>
#include <string>
#include "../src/Surface.h"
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
    std::wstring letters;
    for (wchar_t c = 33; c < 127; ++c)
        letters += c;
    letters += L"·→…éÅüß";
    for (int id : {2, 3}) {
        auto r = FindResourceW(module, MAKEINTRESOURCEW(id), MAKEINTRESOURCEW(10));
        if (!r)
            return puts("font resource missing"), 1;
        auto data = LockResource(LoadResource(module, r));
        DWORD size = SizeofResource(module, r);
        std::vector<std::set<uint64_t>> seen[2]{std::vector<std::set<uint64_t>>(letters.size()), std::vector<std::set<uint64_t>>(letters.size())};
        float apart = 0, wider = 0;
        wchar_t worst = 0;
        for (int load = 0; load < 20; ++load) {
            Gdiplus::PrivateFontCollection all;
            Gdiplus::FontFamily family[1];
            int found = 0;
            if (all.AddMemoryFont(data, INT(size)) != Gdiplus::Ok || all.GetFamilies(1, family, &found) != Gdiplus::Ok || found != 1)
                return puts("font did not load"), 1;
            Outlines gdi, own;
            gdi.use(family), own.use(family, data, size);
            for (size_t i = 0; i < letters.size(); ++i) {
                auto &a = gdi.glyph(letters[i]);
                auto &b = own.glyph(letters[i]);
                seen[0][i].insert(hash(*a.path, a.advance)), seen[1][i].insert(hash(*b.path, b.advance));
                Gdiplus::RectF x, y;
                a.path->GetBounds(&x), b.path->GetBounds(&y);
                float d = std::max({std::fabs(x.X - y.X), std::fabs(x.Y - y.Y), std::fabs(x.GetRight() - y.GetRight()), std::fabs(x.GetBottom() - y.GetBottom())});
                if (d > apart)
                    apart = d, worst = letters[i];
                wider = std::max(wider, std::fabs(a.advance - b.advance));
            }
        }
        size_t varied[2]{};
        for (int k = 0; k < 2; ++k)
            for (auto &s : seen[k])
                varied[k] += s.size() > 1;
        printf("font %d, %zu letters, 20 loads: GDI+ gave more than one outline for %zu, the editor's reader for %zu; "
               "largest difference between them %.1f of 1000 units at U+%04X, advance %.1f\n",
               id, letters.size(), varied[0], varied[1], apart, unsigned(worst), wider);
        bad += varied[1] != 0 || apart > 25 || wider > 25;
    }
    puts(bad ? "FAILED" : "PASS");
    return bad;
}
