#include "Session.h"
#include <cstdlib>
namespace lyrics {
Snapshot Session::apply(const MediaEvent &e) {
    Snapshot next{};
    next.epoch = current.epoch;
    if (e.app == L"AppleInc.AppleMusicWin_nzyj5cx40ttqa!App") {
        static_cast<MediaEvent &>(next) = e;
        next.active = true;
    }
    // MediaPropertiesChanged may just republish metadata in the middle of
    // playback. Only keep a known recording across a continuous progress tick.
    const bool continuous = current.playing && e.playing && current.position > 12000 &&
                            e.tick >= current.tick && e.tick - current.tick <= 1500 &&
                            e.position >= current.position && e.position - current.position <= 2000 &&
                            !e.title.empty() && !e.artist.empty() && e.duration > 0;
    next.clearRows =
        next.active != current.active ||
        (next.active && ((e.newItem && !continuous) || current.title != e.title ||
                         current.artist != e.artist || current.album != e.album ||
                         current.duration != e.duration));
    if (next.clearRows)
        ++next.epoch;
    const auto expected =
        current.position + (current.playing ? static_cast<int64_t>(e.tick - current.tick) : 0);
    // The Apple session publishes whole seconds and occasionally skips one second.
    next.relocate =
        next.clearRows || next.position - expected > 2200 || expected - next.position > 1550;
    return current = next;
}
} // namespace lyrics
