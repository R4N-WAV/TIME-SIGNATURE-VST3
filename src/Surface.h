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

  public:
    void use(Gdiplus::FontFamily *f) {
        family = f;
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
    void clear() { cache.clear(), face.reset(), scratch.reset(), family = nullptr; }
};
} // namespace ringo
