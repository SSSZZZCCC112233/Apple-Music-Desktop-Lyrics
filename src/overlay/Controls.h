#pragma once
#include <windows.h>
#include <algorithm>
#include <cmath>

namespace lyrics {
// Coordinates inside the toolbar are DIPs. Its window and the lyric window
// have separate bounds, so expansion never changes the saved lyric position.
struct Controls {
    RECT anchor{}, bounds{};
    bool below{}, expanded{};
    float scale = 1;
    static constexpr int width = 316, height = 56, extra = 88;
    int px(float d) const { return int(std::lround(d * scale)); }
    int mainY() const { return expanded && !below ? extra : 0; }
    int panelY() const { return below ? height + 8 : 0; }
    LONG mainTop() const { return bounds.top + px(float(mainY())); }
    bool bridges(POINT screen) const {
        if (PtInRect(&bounds, screen))
            return true;
        RECT r{bounds.left, below ? anchor.bottom : bounds.bottom, bounds.right,
               below ? bounds.top : anchor.top};
        return PtInRect(&r, screen) != FALSE;
    }
    struct Cell {
        int id, left, right;
    };
    static constexpr Cell main[]{{0, 8, 56},     {1, 56, 108},  {2, 108, 156},
                                 {10, 170, 216}, {9, 216, 262}, {12, 262, 308}};
    static constexpr Cell tools[]{
        {3, 9, 44}, {13, 44, 145}, {7, 145, 216}, {8, 216, 262}, {11, 262, 307}};
    static constexpr int seekStart = 57, seekEnd = width - 57, volStart = 72, volEnd = 135;
    POINT center(int id) const {
        for (auto cell : main)
            if (cell.id == id)
                return {px((cell.left + cell.right) * .5f), px(mainY() + 28.f)};
        for (auto cell : tools)
            if (cell.id == id)
                return {px((cell.left + cell.right) * .5f), px(panelY() + 55.f)};
        return {px(width / 2.f), px(panelY() + 21.f)};
    }
    int hit(POINT client) const {
        float x = client.x / scale, y = client.y / scale;
        if (y >= mainY() + 3 && y < mainY() + height - 3)
            for (auto cell : main)
                if (x >= cell.left && x < cell.right)
                    return cell.id;
        if (!expanded)
            return -1;
        y -= float(panelY());
        if (y >= 5 && y < 36 && x >= seekStart - 5 && x <= seekEnd + 5)
            return 6;
        if (y >= 36 && y < 76)
            for (auto cell : tools)
                if (x >= cell.left && x < cell.right)
                    return cell.id;
        return -1;
    }
    int slider(int id, int x) const {
        const int a = id == 6 ? seekStart : volStart, b = id == 6 ? seekEnd : volEnd;
        return std::clamp(int(std::lround(1000.f * (x / scale - a) / (b - a))), 0, 1000);
    }
};

inline Controls controlsFor(RECT anchor, RECT work, UINT dpi, bool expanded) {
    Controls g{anchor, {}, false, expanded, std::max(dpi, 48u) / 96.f};
    const int above = std::max(0L, anchor.top - work.top);
    const int below = std::max(0L, work.bottom - anchor.bottom);
    const int room = std::max(above, below);
    const int available = std::max(1L, work.right - work.left);
    g.scale = std::min(g.scale, available / float(g.width));
    // Reserve room for More even when collapsed. No flip under the pointer.
    constexpr float full = float(Controls::height + Controls::extra);
    g.below = above < g.px(full + 8) && below > above;
    if (room > 0)
        g.scale = std::min(g.scale, std::max(.5f, room / (full + 8)));
    const int gap = g.px(8), w = std::min(available, g.px(float(g.width)));
    const int h = std::min<int>(work.bottom - work.top, g.px(expanded ? full : float(g.height)));
    const LONG x =
        std::clamp(anchor.left + (anchor.right - anchor.left - w) / 2, work.left, work.right - w);
    const LONG y =
        std::clamp(g.below ? anchor.bottom + gap : anchor.top - gap - h, work.top, work.bottom - h);
    g.bounds = {x, y, x + w, y + h};
    return g;
}
} // namespace lyrics
