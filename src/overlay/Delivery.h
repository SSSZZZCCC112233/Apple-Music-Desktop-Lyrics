#pragma once
#include <cstdint>
#include <optional>
namespace lyrics {
inline int transitionWait(int elapsed, bool moving, bool seek) {
    return !seek && elapsed < (moving ? 550 : 250) ? elapsed : 0;
}
// Wait through the initial crossfade for normal line changes. During a bounce or an
// unusually large scroll, let the animation settle before accepting the jump.
struct FollowThrough {
    std::optional<size_t> current, pending;
    uint64_t since{};
    std::optional<size_t> select(std::optional<size_t> row, uint64_t now, bool reset,
                                 bool nearInset = false) {
        if (reset || !current) {
            pending.reset();
            return current = row;
        }
        if (!row || row == current) {
            pending.reset();
            return row;
        }
        if (row != pending) {
            pending = row;
            since = now;
        }
        const uint64_t delay = *row == *current + 1 ? (nearInset ? 95 : 135) : 120;
        if (now - since < delay)
            return current;
        pending.reset();
        return current = row;
    }
};
struct SeekGuard {
    int previous = -1;
    uint64_t changed{}, started{};
    bool waiting{};
    // Reacquire a steady row after an actual seek. Ordinary changes use FollowThrough.
    bool confirm(int row, uint64_t now, bool seek) {
        if (seek) {
            waiting = true;
            started = now;
            previous = -1;
            changed = now;
        }
        if (!waiting)
            return true;
        if (row != previous) {
            previous = row;
            changed = now;
        }
        // After a long gap the seek animation is over. Keep a short confirmation
        // for the first readable row instead of adding the full delay again.
        const uint64_t settle = changed - started >= 2000 ? 85 : 210;
        if (row < 0 || now - changed < settle)
            return false;
        waiting = false;
        return true;
    }
};
struct Delivery {
    uint64_t epoch{}, since{}, settleUntil{};
    bool accept(uint64_t frame, uint64_t current, int64_t position, double percent, uint64_t now,
                bool seek = false) {
        if (frame != current)
            return false;
        if (epoch != current || seek) {
            since = now;
            epoch = current;
            settleUntil = seek && position > 12000 ? now + 1000 : now;
        }
        return (position <= 12000 || now >= settleUntil) &&
               !(position > 12000 && percent == 0 && now - since < 2200);
    }
};
} // namespace lyrics
