#pragma once
#include <windows.h>
#include <cstdint>
#include <cstdlib>
namespace lyrics {
// A click-through window gets no WM_MOUSEMOVE. Sample the cursor from the
// existing frame notifications, and only become interactive after dwelling.
struct ToolbarHover {
    static constexpr int minMs = 100, maxMs = 10000, defaultMs = 2000;
    bool tracking{}, open{};
    POINT origin{};
    uint64_t since{};
    void leave() { tracking = open = false; }
    bool update(POINT pt, uint64_t now, int durationMs, bool inside, bool buttonsDown = false,
                int tolerance = 3) {
        if (!inside || (!open && buttonsDown)) {
            leave();
            return false;
        }
        if (open)
            return true;
        if (!tracking || std::abs(pt.x - origin.x) > tolerance ||
            std::abs(pt.y - origin.y) > tolerance) {
            origin = pt;
            since = now;
            tracking = true;
        }
        open = now - since >= static_cast<uint64_t>(durationMs);
        return open;
    }
    bool passThrough(bool locked) const { return locked || !open; }
    bool canClick(float opacity) const { return open && opacity > 0; }
};
} // namespace lyrics
