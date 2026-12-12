#include "taskbar/taskbar_host.hpp"

std::optional<TaskbarTone> TaskbarHost::ReadTone(HWND taskbar, const TaskbarPlacement& p) {
    // Sample one row in the taskbar margin, clear of the widget even during
    // hover and capsule transitions. Never read outside the visible taskbar.
    RECT visible{};
    if (!p.shouldShow || p.occludedByFullscreen || !IntersectRect(&visible, &p.rcTaskbar, &p.rcMonitor)) return {};
    const int x = p.ptWidget.x, width = p.szWidget.cx;
    if (width < 5 || x < visible.left || x + width > visible.right) return {};
    const int bottom = p.ptWidget.y + p.szWidget.cy;
    if (p.ptWidget.y < visible.top || bottom > visible.bottom) return {};
    int y;
    if (p.ptWidget.y - visible.top >= 3) y = p.ptWidget.y - (p.ptWidget.y - visible.top) / 2;
    else if (visible.bottom - bottom >= 3) y = bottom + (visible.bottom - bottom) / 2;
    else return {};

    return m_layout.ReadTone(taskbar, {x, y, x + width, y + 1});
}

std::optional<TaskbarTone> TaskbarLayoutReader::SampleTaskbarTone(
    HWND taskbar, RECT rowRect, std::optional<TaskbarTone> previous) {
    const int x = rowRect.left, y = rowRect.top, width = rowRect.right - rowRect.left;
    std::array<uint32_t, 5> samples;
    for (int i = 0; i < 5; ++i) {
        POINT point{x + width * (2 * i + 1) / 10, y};
        if (GetAncestor(WindowFromPoint(point), GA_ROOT) != taskbar) return {};
    }

    HDC screen = GetDC(nullptr);
    if (!screen) return {};
    HDC dc = CreateCompatibleDC(screen);
    BITMAPINFO bi{};
    bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth = width;
    bi.bmiHeader.biHeight = 1;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;
    void* pixels = nullptr;
    HBITMAP row = CreateDIBSection(screen, &bi, DIB_RGB_COLORS, &pixels, nullptr, 0);
    bool valid = false;
    if (dc && row && pixels) {
        HGDIOBJ old = SelectObject(dc, row);
        if (old && BitBlt(dc, 0, 0, width, 1, screen, x, y, SRCCOPY) && GdiFlush()) {
            for (int i = 0; i < 5; ++i) {
                samples[i] = static_cast<const uint32_t*>(pixels)[width * (2 * i + 1) / 10];
            }
            valid = true;
        }
        if (old) SelectObject(dc, old);
    }
    if (row) DeleteObject(row);
    if (dc) DeleteDC(dc);
    ReleaseDC(nullptr, screen);
    if (!valid) return {};
    return ClassifyTaskbar(samples, previous);
}
