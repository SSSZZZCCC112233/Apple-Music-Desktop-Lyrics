#pragma once
#include "Reader.h"
#include <functional>
namespace lyrics {
// Process-local only. Metadata and the accessibility tree can switch songs in either order.
struct TrackGuard {
    uint64_t generation{};
    size_t signature{};
    bool known{}, waiting{};
    std::wstring title, artist;
    int64_t duration{};
    uint64_t changed{};
    bool acceptTrack(const Snapshot &s, size_t fp, double scroll) {
        if (s.epoch < generation)
            return false;
        if (s.epoch != generation)
            changed = s.tick;
        if (!accept(s.epoch, fp)) {
            // A repeat can legitimately expose the same tree. Require matching
            // metadata, a settled seek and a viewport consistent with the restart.
            if (title.empty() || artist.empty() || duration <= 0 || title != s.title ||
                artist != s.artist || duration != s.duration || s.tick < changed + 1200 ||
                scroll < 0 || scroll >= 99.99 || (s.position <= 12000 ? scroll != 0 : scroll == 0))
                return false;
            waiting = false;
        }
        title = s.title;
        artist = s.artist;
        duration = s.duration;
        return true;
    }
    bool accept(uint64_t epoch, size_t fingerprint) {
        if (epoch < generation)
            return false;
        if (epoch != generation) {
            generation = epoch;
            waiting = known;
        }
        if (waiting && fingerprint == signature)
            return false;
        known = true;
        waiting = false;
        signature = fingerprint;
        return true;
    }
};
inline size_t fingerprint(const Frame &frame) {
    size_t key = frame.rows.size();
    for (const auto &row : frame.rows)
        key = key * 1099511628211ull ^ std::hash<std::wstring>{}(row.text);
    return key;
}
inline void opened(PanelState &s) { s.open = s.owned = true; }
inline void observe(PanelState &s, bool open, bool transition) {
    if (s.open && !open && !transition) {
        s.manual = true;
        s.owned = false;
    }
    s.open = open;
}
inline uint64_t retryAt(unsigned n, uint64_t now) {
    // Back off passive reads on slow loads. The separate three-toggle limit
    // still applies, so a closed panel is never forced open by these retries.
    if (n > 3)
        return now + (n == 4 ? 4000 : n == 5 ? 12000 : 30000);
    return now + (250ull << (n - 1));
}
inline bool canBridge(const Frame &f) {
    return f.mode == Mode::Timed && !f.manual && f.scroll >= 0 && f.scroll < 99.99;
}
inline float primaryOpacity(bool highlight) { return highlight ? 1.f : .73f; }
} // namespace lyrics
