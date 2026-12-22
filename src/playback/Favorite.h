#pragma once
#include "Session.h"
#include <functional>
#include <string_view>

namespace lyrics {
enum class Favorite { Unknown, Available, Saved, Sent };

inline Favorite favoriteState(std::wstring_view label, int checked = -1) {
    // The plain transport button has the same name in both states. Only a
    // matching toggle in the now-playing menu can establish membership.
    const bool add = label == L"喜爱" || label == L"标记为喜爱" || label == L"Favorite" ||
                     label == L"Favourite" || label == L"Add to Favorites" || label == L"加入喜爱歌曲";
    const bool saved = label == L"取消喜爱" || label == L"撤销喜爱" || label == L"撤销“喜爱”" ||
                       label == L"已喜爱" || label == L"从喜爱歌曲中移除" || label == L"Undo Favorite" ||
                       label == L"Undo Favourite" || label == L"Unfavorite" || label == L"Remove from Favorites" ||
                       label == L"Favorited" || label == L"Favourited";
    if ((add || saved) && checked == 1)
        return Favorite::Saved;
    if (add && checked == 0)
        return Favorite::Available;
    return Favorite::Unknown;
}

inline bool matchesPlayer(const Snapshot &s, std::wstring_view title, std::wstring_view artist) {
    return s.active && !s.title.empty() && !s.artist.empty() && title == s.title && artist == s.artist;
}

struct FavoriteGuard {
    uint64_t sentEpoch{};

    template <typename Current, typename Invoke>
    Favorite run(const Snapshot &s, uint64_t requested, Favorite state, bool add,
                 Current current, Invoke invoke) {
        if (!s.active || !requested || requested != s.epoch || !current())
            return Favorite::Unknown;
        if (!add || state != Favorite::Available)
            return state;
        // Never repeat a toggle after an ambiguous response.
        if (sentEpoch != requested) {
            sentEpoch = requested;
            invoke();
        }
        return Favorite::Sent;
    }

    template <typename Current, typename Read>
    Favorite verify(Current current, Read read) const {
        for (int wait : {300, 700}) {
            if (!current())
                break;
            if (read(wait) == Favorite::Saved && current())
                return Favorite::Saved;
        }
        return Favorite::Sent;
    }
};

Favorite playerFavorite(const Snapshot &, FavoriteGuard &, uint64_t requested, bool add,
                        const std::function<bool()> &current) noexcept;
} // namespace lyrics
