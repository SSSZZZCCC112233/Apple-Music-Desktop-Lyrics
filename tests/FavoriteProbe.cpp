// Explicit, read-only integration check. No library writes or metadata output.
#include "playback/Favorite.h"
#include "playback/Media.h"
#include <cstdio>
using namespace lyrics;
int main() {
    winrt::init_apartment();
    Media media;
    Session session;
    FavoriteGuard guard;
    auto s = session.apply(media.poll());
    if (!s.active)
        return 2;
    auto state = playerFavorite(s, guard, s.epoch, false, [&] { return !media.pending(); });
    std::printf("state=%d invocations=%d\n", int(state), int(guard.sentEpoch != 0));
    return guard.sentEpoch || state == Favorite::Unknown ? 1 : 0;
}
