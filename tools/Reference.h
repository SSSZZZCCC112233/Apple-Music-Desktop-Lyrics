#pragma once
#include <windows.h>
#include <algorithm>
namespace reference {
struct Sample {
    int row = -1, y = -1, contrast = -1;
};
// WGC does not supply new frames for stationary content. Never extend a
// sample across a geometry change, a blank frame or a prolonged stall.
struct LastSample {
    ULONGLONG time{};
    Sample sample;
    double scroll = -1;
    void record(ULONGLONG now, Sample value, double percent = -1) {
        scroll = percent;
        time = now;
        sample = value;
    }
    Sample at(ULONGLONG now, double percent = -1) const {
        if (percent >= 0 && scroll >= 0 && percent != scroll)
            return {};
        const ULONGLONG limit = percent >= 0 && percent == scroll ? 5000 : 1300;
        return now - time <= limit ? sample : Sample{};
    }
};
inline RECT region(RECT bounds, RECT area, int width, int height) {
    RECT c{area.left - bounds.left + 18, area.top - bounds.top, area.right - bounds.left - 45,
           area.bottom - bounds.top};
    if (c.left < 0 || c.top < 0 || c.right > width || c.bottom > height || c.right - c.left < 30 ||
        c.bottom - c.top < 30)
        return {};
    return c;
}
// Match the independent desktop sampler's 470 px viewport while scrolling.
// The bottom controls can overlap several offscreen lyric buttons. At the
// final scroll position the active line is free to move down the panel.
inline int lyricHeight(int height, double scroll) {
    return scroll >= 0 && scroll < 99.99 ? std::min(height, 470) : height;
}
inline int contrast(const unsigned *pixels, int stride, int w, int h, int y, int bottom) {
    if (!pixels || w > stride || y < 0 || y >= h || bottom - y < 20)
        return -1;
    int lo = 255, hi = 0;
    for (int j = y + 7; j < std::min(h, bottom - 6); j += 3)
        for (int x = 0; x < w; x += 4) {
            unsigned c = pixels[j * stride + x];
            auto b = static_cast<int>(((c & 255) + ((c >> 8) & 255) + ((c >> 16) & 255)) / 3);
            lo = std::min(lo, b);
            hi = std::max(hi, b);
        }
    return hi - lo;
}
} // namespace reference
