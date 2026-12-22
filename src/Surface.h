// Device-pixel drawing tools for the editor: one complete frame in window coordinates, a resampler whose result does
// not depend on the region being refreshed, and text drawn from unhinted outlines.
#pragma once
#include <windows.h>
#include <gdiplus.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <map>
#include <memory>
#include <vector>
namespace ringo {
// The one frame the window shows. Source and destination of the blit always share coordinates, so a clipped paint can
// only copy the right pixels (docs/beta4/README.md, F01).
class Surface {
    HDC dc = nullptr;
    HBITMAP bitmap = nullptr;
    HGDIOBJ old = nullptr;

  public:
    uint32_t *px = nullptr;
    int w = 0, h = 0;
    Surface() = default;
    Surface(const Surface &) = delete;
    Surface &operator=(const Surface &) = delete;
    ~Surface() { release(); }
    void release() {
        if (dc && old)
            SelectObject(dc, old);
        if (bitmap)
            DeleteObject(bitmap);
        if (dc)
            DeleteDC(dc);
        dc = nullptr, bitmap = nullptr, old = nullptr, px = nullptr, w = h = 0;
    }
    bool create(int width, int height) {
        if (px && w == width && h == height)
            return true;
        release();
        if (width <= 0 || height <= 0)
            return false;
        BITMAPINFO bi{};
        bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        bi.bmiHeader.biWidth = width, bi.bmiHeader.biHeight = -height;
        bi.bmiHeader.biPlanes = 1, bi.bmiHeader.biBitCount = 32;
        dc = CreateCompatibleDC(nullptr);
        void *bits = nullptr;
        bitmap = dc ? CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &bits, nullptr, 0) : nullptr;
        if (!bitmap) {
            release();
            return false;
        }
        old = SelectObject(dc, bitmap);
        px = static_cast<uint32_t *>(bits), w = width, h = height;
        return true;
    }
    bool show(HDC target) const {
        GdiFlush();
        return px && BitBlt(target, 0, 0, w, h, dc, 0, 0, SRCCOPY);
    }
};

// Separable resampling from the 1x/2x artwork to device pixels: exact area when reducing, linear when enlarging.
// Every device pixel is a fixed function of the source, so refreshing part of the face equals refreshing all of it.
class Resampler {
    struct Axis {
        std::vector<int> first, weight;
        int taps = 1;
        void build(int src, int dst, double ratio) { // ratio: source pixels per device pixel
            taps = int(std::ceil(std::max(1., ratio))) + 1;
            first.assign(size_t(dst), 0), weight.assign(size_t(dst) * taps, 0);
            std::vector<double> w(size_t(taps), 0.);
            for (int i = 0; i < dst; ++i) {
                std::fill(w.begin(), w.end(), 0.);
                double sum = 0;
                int f;
                if (ratio >= 1) {
                    double a = i * ratio, b = std::min(double(src), (i + 1) * ratio);
                    f = std::min(int(a + 1e-9), src - 1);
                    for (int k = 0; k < taps; ++k)
                        w[size_t(k)] = std::max(0., std::min(b, f + k + 1.) - std::max(a, double(f + k)));
                } else {
                    double c = std::clamp((i + .5) * ratio - .5, 0., double(src - 1));
                    f = int(c);
                    w[0] = 1 - (c - f), w[1] = c - f;
                }
                for (int k = 0; k < taps; ++k) {
                    if (f + k >= src || w[size_t(k)] < 1e-6)
                        w[size_t(k)] = 0;
                    sum += w[size_t(k)];
                }
                int left = 1 << 14, big = 0;
                for (int k = 0; k < taps; ++k) {
                    int q = int(std::lround(w[size_t(k)] / sum * (1 << 14)));
                    weight[size_t(i) * taps + k] = q, left -= q;
                    if (w[size_t(k)] > w[size_t(big)])
                        big = k;
                }
                weight[size_t(i) * taps + big] += left;
                first[size_t(i)] = f;
            }
        }
    } ax, ay;
    std::vector<uint16_t> row;
    int rows = 0;

  public:
    void build(int sw, int sh, int dw, int dh, double ratio) { rows = sh, ax.build(sw, dw, ratio), ay.build(sh, dh, ratio); }
    void run(const uint32_t *src, int sw, uint32_t *dst, int stride, int x0, int y0, int x1, int y1) {
        if (x1 <= x0 || y1 <= y0)
            return;
        int n = x1 - x0, top = ay.first[size_t(y0)];
        int bottom = ay.first[size_t(y1 - 1)] + ay.taps;
        row.assign(size_t(n) * 3 * (bottom - top), 0);
        for (int y = top; y < bottom; ++y) {
            if (y >= rows)
                break; // past the artwork every weight is zero
            const uint32_t *s = src + size_t(y) * sw;
            uint16_t *o = &row[size_t(y - top) * n * 3];
            for (int x = x0; x < x1; ++x, o += 3) {
                const int *w = &ax.weight[size_t(x) * ax.taps];
                int f = ax.first[size_t(x)], r = 0, g = 0, b = 0;
                for (int k = 0; k < ax.taps; ++k)
                    if (w[k]) {
                        uint32_t p = s[f + k];
                        r += int(p >> 16 & 255) * w[k], g += int(p >> 8 & 255) * w[k], b += int(p & 255) * w[k];
                    }
                o[0] = uint16_t(r >> 6), o[1] = uint16_t(g >> 6), o[2] = uint16_t(b >> 6);
            }
        }
        for (int y = y0; y < y1; ++y) {
            const int *w = &ay.weight[size_t(y) * ay.taps];
            int f = ay.first[size_t(y)] - top;
            uint32_t *o = dst + size_t(y) * stride + x0;
            for (int x = 0; x < n; ++x) {
                int64_t c[3]{};
                for (int k = 0; k < ay.taps; ++k)
                    if (w[k]) {
                        const uint16_t *q = &row[(size_t(f + k) * n + x) * 3];
                        c[0] += int64_t(q[0]) * w[k], c[1] += int64_t(q[1]) * w[k], c[2] += int64_t(q[2]) * w[k];
                    }
                auto out = [](int64_t v) { return uint32_t(std::min<int64_t>(255, (v + (1 << 21)) >> 22)); };
                o[x] = 0xFF000000u | out(c[0]) << 16 | out(c[1]) << 8 | out(c[2]);
            }
        }
    }
};

// Text from outlines built once at 1000 units: the same advances at every scale and no grid fitting, which turns
// IBM Plex Mono into jagged strokes at small sizes. Baselines sit on whole device pixels.
class Outlines {
    struct Glyph {
        std::unique_ptr<Gdiplus::GraphicsPath> path;
        float advance = 0;
    };
    Gdiplus::FontFamily *family = nullptr;
    std::unique_ptr<Gdiplus::Font> face;
    std::unique_ptr<Gdiplus::Bitmap> scratch;
    std::map<wchar_t, Glyph> cache;
    float ascent = 0;
    // The embedded TrueType file. Shapes come straight from its tables, so they are the designer's outlines and
    // the same in every editor: GDI+ hands out slightly different ones each time a private font is loaded.
    const uint8_t *file = nullptr;
    size_t length = 0;
    size_t cmap = 0, glyf = 0, loca = 0, hmtx = 0;
    unsigned units = 0, metrics = 0, glyphs = 0;
    bool wide = false;
    unsigned u8(size_t p) const { return p < length ? file[p] : 0; }
    unsigned u16(size_t p) const { return u8(p) << 8 | u8(p + 1); }
    int s16(size_t p) const { return int16_t(u16(p)); }
    size_t u32(size_t p) const { return size_t(u16(p)) << 16 | u16(p + 2); }
    size_t table(const char *tag) const {
        for (unsigned i = 0, n = u16(4); i < n; ++i)
            if (12 + i * 16 + 16 <= length && !std::memcmp(file + 12 + i * 16, tag, 4))
                return u32(12 + i * 16 + 8);
        return 0;
    }
    unsigned index(wchar_t c) const { // cmap format 4; 0 = not in this font
        unsigned n = u16(cmap + 6);
        for (unsigned i = 0; i < n; i += 2) {
            size_t end = cmap + 14 + i, start = end + n + 2, delta = start + n, range = delta + n;
            if (unsigned(c) > u16(end))
                continue;
            if (unsigned(c) < u16(start))
                return 0;
            if (!u16(range))
                return (c + u16(delta)) & 0xFFFF;
            unsigned g = u16(range + u16(range) + 2 * (c - u16(start)));
            return g ? (g + u16(delta)) & 0xFFFF : 0;
        }
        return 0;
    }
    void outline(Gdiplus::GraphicsPath &path, unsigned g, float dx, float dy, int depth = 0) const {
        if (g >= glyphs || depth > 4)
            return;
        size_t a = wide ? u32(loca + g * 4) : u16(loca + g * 2) * 2, b = wide ? u32(loca + g * 4 + 4) : u16(loca + g * 2 + 2) * 2;
        if (b <= a || glyf + b > length)
            return;
        size_t p = glyf + a;
        int contours = s16(p);
        p += 10;
        if (contours < 0) { // composite: accents and the like, by plain offsets
            for (unsigned flags = 32; flags & 32;) {
                flags = u16(p);
                unsigned part = u16(p + 2);
                int x = flags & 1 ? s16(p + 4) : int8_t(u8(p + 4)), y = flags & 1 ? s16(p + 6) : int8_t(u8(p + 5));
                p += (flags & 1 ? 8 : 6) + (flags & 8 ? 2 : flags & 64 ? 4 : flags & 128 ? 8 : 0);
                outline(path, part, dx + x, dy + y, depth + 1);
            }
            return;
        }
        std::vector<unsigned> ends;
        for (int i = 0; i < contours; ++i, p += 2)
            ends.push_back(u16(p));
        p += 2 + u16(p);
        size_t count = ends.empty() ? 0 : ends.back() + 1;
        std::vector<uint8_t> flag;
        while (flag.size() < count && p < length) {
            uint8_t f = uint8_t(u8(p++));
            for (unsigned k = f & 8 ? u8(p++) + 1 : 1; k-- && flag.size() < count;)
                flag.push_back(f);
        }
        flag.resize(count);
        std::vector<Gdiplus::PointF> at(count);
        for (int axis = 0; axis < 2; ++axis) {
            int v = 0, small = axis ? 4 : 2, same = axis ? 32 : 16;
            for (size_t i = 0; i < count; ++i) {
                if (flag[i] & small)
                    v += flag[i] & same ? int(u8(p)) : -int(u8(p)), ++p;
                else if (!(flag[i] & same))
                    v += s16(p), p += 2;
                (axis ? at[i].Y : at[i].X) = axis ? -(v + dy) * 1000 / units : (v + dx) * 1000 / units;
            }
        }
        auto middle = [](Gdiplus::PointF a, Gdiplus::PointF b) { return Gdiplus::PointF((a.X + b.X) / 2, (a.Y + b.Y) / 2); };
        for (size_t from = 0, k = 0; k < ends.size(); from = ends[k++] + 1) {
            size_t n = ends[k] + 1 > from ? ends[k] + 1 - from : 0;
            if (n < 2)
                continue;
            size_t first = 0;
            while (first < n && !(flag[from + first] & 1))
                ++first;
            bool none = first == n; // only curve points: start half way between two of them
            Gdiplus::PointF start = none ? middle(at[from], at[from + n - 1]) : at[from + first], pen = start, bend;
            bool bent = false;
            auto line = [&](Gdiplus::PointF to) {
                if (bent)
                    path.AddBezier(pen, {pen.X + (bend.X - pen.X) * 2 / 3, pen.Y + (bend.Y - pen.Y) * 2 / 3},
                                   {to.X + (bend.X - to.X) * 2 / 3, to.Y + (bend.Y - to.Y) * 2 / 3}, to);
                else
                    path.AddLine(pen, to);
                pen = to, bent = false;
            };
            path.StartFigure();
            for (size_t i = none ? 0 : 1; i < n; ++i) {
                size_t q = from + (none ? i : (first + i) % n);
                if (flag[q] & 1)
                    line(at[q]);
                else {
                    if (bent)
                        line(middle(bend, at[q]));
                    bend = at[q], bent = true;
                }
            }
            line(start);
            path.CloseFigure();
        }
    }

  public:
    void use(Gdiplus::FontFamily *f, const void *data = nullptr, size_t size = 0) {
        family = f, file = (const uint8_t *)data, length = size;
        if (file) {
            size_t head = table("head"), hhea = table("hhea"), maxp = table("maxp"), map = table("cmap");
            glyf = table("glyf"), loca = table("loca"), hmtx = table("hmtx"), cmap = 0;
            for (unsigned i = 0, n = u16(map + 2); map && i < n; ++i)
                if (size_t t = map + u32(map + 4 + i * 8 + 4); u16(t) == 4)
                    cmap = t;
            units = u16(head + 18), wide = u16(head + 50) != 0, metrics = u16(hhea + 34), glyphs = u16(maxp + 4);
            if (!head || !hhea || !maxp || !cmap || !glyf || !loca || !hmtx || !units || !metrics)
                file = nullptr;
        }
        if (!f)
            return;
        face = std::make_unique<Gdiplus::Font>(f, 1000.f, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
        scratch = std::make_unique<Gdiplus::Bitmap>(1, 1, PixelFormat32bppARGB);
        ascent = 1000.f * f->GetCellAscent(Gdiplus::FontStyleRegular) / f->GetEmHeight(Gdiplus::FontStyleRegular);
    }
    const Glyph &glyph(wchar_t c) {
        auto it = cache.find(c);
        if (it != cache.end())
            return it->second;
        Glyph g;
        if (unsigned k = file ? index(c) : 0) {
            g.advance = u16(hmtx + std::min(k, metrics - 1) * 4) * 1000.f / units;
            g.path = std::make_unique<Gdiplus::GraphicsPath>(Gdiplus::FillModeWinding);
            outline(*g.path, k, 0, 0);
            return cache.emplace(c, std::move(g)).first->second;
        }
        // A letter the embedded font does not have (a preset named in another script): let Windows find it.
        Gdiplus::StringFormat sf(Gdiplus::StringFormat::GenericTypographic());
        sf.SetFormatFlags(sf.GetFormatFlags() | Gdiplus::StringFormatFlagsMeasureTrailingSpaces);
        Gdiplus::Graphics m(scratch.get());
        m.SetTextRenderingHint(Gdiplus::TextRenderingHintAntiAlias);
        Gdiplus::RectF box;
        m.MeasureString(&c, 1, face.get(), Gdiplus::PointF(0, 0), &sf, &box);
        g.advance = box.Width;
        g.path = std::make_unique<Gdiplus::GraphicsPath>();
        g.path->AddString(&c, 1, family, Gdiplus::FontStyleRegular, 1000.f, Gdiplus::PointF(0, -ascent), &sf); // baseline at y = 0
        return cache.emplace(c, std::move(g)).first->second;
    }
    explicit operator bool() const { return family != nullptr; }
    void clear() { cache.clear(), face.reset(), scratch.reset(), family = nullptr, file = nullptr; }
};
} // namespace ringo
