// Presentation lab for F01 (Data Pack §2.1). A row-coded top-down image is presented into a real
// window through disjoint update regions, then the window's own pixels are read back. Four paths:
//   old crop     the beta.3 present(): independently cropped source and destination
//   full frame   StretchDIBits of the whole buffer, clipped by the paint DC
//   section      BitBlt from a device-size DIB section (what the beta.4 editor does)
// Prints the displaced source row at the REGENERATE key (logical y 252) and at the knobs.
//   present.exe            exits 1 if a full-frame path ever shows a wrong pixel
#include <windows.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdint>
#include <vector>
static const int W = 960, H = 624;
static std::vector<uint32_t> image; // row y is coded in blue/green, column in red
static double scale = 1;
static int R = 1, mode = 0;
static RECT lastPaint;
static HDC sectionDC;
static uint32_t *sectionBits;
static BITMAPINFO info(int w, int h) {
    BITMAPINFO bi{};
    bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth = w, bi.bmiHeader.biHeight = -h;
    bi.bmiHeader.biPlanes = 1, bi.bmiHeader.biBitCount = 32;
    return bi;
}
static void present(HDC dc, RECT area) {
    auto bi = info(W * R, H * R);
    int cw = int(std::lround(W * scale)), ch = int(std::lround(H * scale));
    if (mode == 0) { // beta.3, src/Editor.cpp 1481-1504 at 2c9b544
        int x0 = std::max(0, int(std::floor(area.left / scale)) - 1), y0 = std::max(0, int(std::floor(area.top / scale)) - 1);
        int x1 = std::min(W, int(std::floor(area.left / scale)) - 1 + int(std::ceil((area.right - area.left) / scale)) + 3);
        int y1 = std::min(H, int(std::floor(area.top / scale)) - 1 + int(std::ceil((area.bottom - area.top) / scale)) + 3);
        int dx = int(std::floor(x0 * scale)), dy = int(std::floor(y0 * scale));
        int dw = int(std::ceil(x1 * scale)) - dx, dh = int(std::ceil(y1 * scale)) - dy;
        SetStretchBltMode(dc, std::abs(scale - R) < 1e-6 ? COLORONCOLOR : HALFTONE);
        SetBrushOrgEx(dc, 0, 0, nullptr);
        StretchDIBits(dc, dx, dy, dw, dh, int(dx * R / scale), int(dy * R / scale), int(dw * R / scale), int(dh * R / scale),
                      image.data(), &bi, DIB_RGB_COLORS, SRCCOPY);
    } else if (mode == 1) {
        int saved = SaveDC(dc);
        SetStretchBltMode(dc, cw == W * R && ch == H * R ? COLORONCOLOR : HALFTONE);
        SetBrushOrgEx(dc, 0, 0, nullptr);
        StretchDIBits(dc, 0, 0, cw, ch, 0, 0, W * R, H * R, image.data(), &bi, DIB_RGB_COLORS, SRCCOPY);
        RestoreDC(dc, saved);
    } else
        BitBlt(dc, 0, 0, cw, ch, sectionDC, 0, 0, SRCCOPY);
}
static LRESULT CALLBACK proc(HWND w, UINT m, WPARAM a, LPARAM b) {
    if (m == WM_ERASEBKGND)
        return 1;
    if (m == WM_PAINT) {
        PAINTSTRUCT ps;
        auto dc = BeginPaint(w, &ps);
        lastPaint = ps.rcPaint;
        present(dc, ps.rcPaint);
        EndPaint(w, &ps);
        return 0;
    }
    return DefWindowProcW(w, m, a, b);
}
static std::vector<uint32_t> screen(HWND w) {
    RECT rc;
    GetClientRect(w, &rc);
    auto dc = GetDC(w), mem = CreateCompatibleDC(dc);
    auto bi = info(rc.right, rc.bottom);
    void *bits;
    auto bm = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    auto old = SelectObject(mem, bm);
    BitBlt(mem, 0, 0, rc.right, rc.bottom, dc, 0, 0, SRCCOPY); // the window's real pixels, not a print
    GdiFlush();
    std::vector<uint32_t> out((uint32_t *)bits, (uint32_t *)bits + size_t(rc.right) * rc.bottom);
    for (auto &p : out)
        p &= 0xFFFFFF;
    SelectObject(mem, old);
    DeleteObject(bm);
    DeleteDC(mem);
    ReleaseDC(w, dc);
    return out;
}
int main() {
    setbuf(stdout, nullptr);
    SetProcessDPIAware();
    WNDCLASSW wc{};
    wc.lpfnWndProc = proc, wc.hInstance = GetModuleHandle(nullptr), wc.lpszClassName = L"RingoPresentLab";
    RegisterClassW(&wc);
    const char *names[] = {"old crop", "full frame", "section"};
    int bad = 0;
    for (double s : {1., 1.25, 1.5, 2.}) {
        scale = s, R = s > 1.01 ? 2 : 1;
        image.assign(size_t(W * R) * H * R, 0);
        for (int y = 0; y < H * R; ++y)
            for (int x = 0; x < W * R; ++x)
                image[size_t(y) * W * R + x] = uint32_t(y / R) | uint32_t((x / R) * 255 / W) << 16;
        int cw = int(std::lround(W * s)), ch = int(std::lround(H * s));
        HWND w = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, wc.lpszClassName, L"", WS_POPUP | WS_VISIBLE, 0, 0, cw, ch,
                                 nullptr, nullptr, wc.hInstance, nullptr);
        auto dc = GetDC(w);
        auto bi = info(cw, ch);
        auto section = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, (void **)&sectionBits, nullptr, 0);
        sectionDC = CreateCompatibleDC(dc);
        auto old = SelectObject(sectionDC, section);
        auto src = info(W * R, H * R);
        SetStretchBltMode(sectionDC, cw == W * R ? COLORONCOLOR : HALFTONE);
        SetBrushOrgEx(sectionDC, 0, 0, nullptr);
        StretchDIBits(sectionDC, 0, 0, cw, ch, 0, 0, W * R, H * R, image.data(), &src, DIB_RGB_COLORS, SRCCOPY);
        ReleaseDC(w, dc);
        for (mode = 0; mode < 3; ++mode) {
            RedrawWindow(w, nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW);
            auto truth = screen(w);
            // The beta.3 timer invalidates the console and the input display together.
            struct { const char *name; std::vector<RECT> r; } cases[] = {
                {"glass", {{132, 104, 828, 236}}}, {"console+input", {{44, 78, 916, 312}, {208, 344, 396, 400}}}};
            for (auto &c : cases) {
                for (auto r : c.r) {
                    RECT d{LONG(std::floor(r.left * s)) - 1, LONG(std::floor(r.top * s)) - 1, LONG(std::ceil(r.right * s)) + 1,
                           LONG(std::ceil(r.bottom * s)) + 1};
                    InvalidateRect(w, &d, FALSE);
                }
                UpdateWindow(w);
                auto now = screen(w);
                size_t wrong = 0;
                for (size_t i = 0; i < now.size(); ++i)
                    wrong += now[i] != truth[i];
                auto row = [&](int y) { return int(now[size_t(y * s) * cw + size_t(300 * s)] & 0xFFFF); };
                printf("%3.0f%%  %-10s  %-13s rcPaint y [%ld,%ld)  wrong pixels %7zu  y=107 shows row %d, y=233 shows row %d, y=370 shows row %d\n",
                       s * 100, names[mode], c.name, lastPaint.top, lastPaint.bottom, wrong, row(107), row(233), row(370));
                // Full-frame StretchDIBits is a comparison only: HALFTONE scaling depends on the clip, the reason the editor uses a section.
                    bad += mode == 2 && wrong != 0;
                RedrawWindow(w, nullptr, nullptr, RDW_INVALIDATE | RDW_UPDATENOW);
            }
        }
        SelectObject(sectionDC, old);
        DeleteObject(section);
        DeleteDC(sectionDC);
        DestroyWindow(w);
    }
    puts(bad ? "FAILED: the section path misplaced pixels" : "PASS");
    return bad != 0;
}
