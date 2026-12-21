#include "Locator.h"
#include <cmath>
#include <algorithm>
namespace lyrics {
std::optional<size_t> Locator::locate(const Frame &f, const Snapshot &s) {
    if (!s.active || s.epoch != f.epoch || f.mode != Mode::Timed || f.manual || f.scroll >= 99.99 ||
        f.scroll < 0)
        return {};
    // The inline player uses a top inset in logical units. Calibrate against the
    // first exposed row when scroll is zero, then track the same inset across wraps.
    const double scale = (f.dpi ? f.dpi : 96) / 96.;
    if (f.scroll == 0 && !f.rows.empty()) {
        for (const auto &r : f.rows)
            if (r.height > 0) {
                if (r.y / scale > 40 && r.y / scale < 80)
                    inset = r.y / scale;
                break;
            }
    }
    std::optional<size_t> candidate;
    for (size_t i = 0; i < f.rows.size(); i++) {
        const Row &r = f.rows[i];
        // Incoming lines slide up. The departing line can be just above the inset,
        // particularly on a short two-line transition. Only anticipate from below.
        const double delta = r.y / scale - inset;
        // The distance travelled is set by the departing row, which can wrap.
        double outgoing = i ? f.rows[i - 1].height / scale : 0.;
        const double lead = std::clamp(std::max(r.height / scale, outgoing) * .45, 22., 46.);
        if (r.height <= 0 || delta < -6 || delta > lead)
            continue;
        if (candidate)
            return candidate;
        candidate = i;
    }
    return candidate;
}
View compose(const Frame &f, std::optional<size_t> row, bool translate, bool english) {
    View v{f.title, f.artist};
    switch (f.mode) {
    case Mode::Ask:
        v.secondary = english ? L"Click to choose whether to open the lyrics panel" : L"点击这里，选择是否自动打开歌词面板";
        return v;
    case Mode::Loading:
        v.secondary = english ? L"Loading lyrics…" : L"正在载入歌词…";
        return v;
    case Mode::Unavailable:
        v.secondary = english ? L"Lyrics are currently unavailable" : L"暂时无法读取歌词";
        return v;
    case Mode::Instrumental:
        v.secondary = english ? L"Instrumental" : L"纯音乐，敬请欣赏";
        return v;
    case Mode::Info:
        return v;
    default:
        break;
    }
    if (f.mode == Mode::Text && !row && !f.rows.empty())
        row = 0;
    if (!row || *row >= f.rows.size()) {
        v.scrollable = !f.rows.empty();
        return v;
    }
    const auto &r = f.rows[*row];
    v.primary = r.text.empty() ? L"•  •  •" : r.text;
    v.highlight = !r.text.empty() && f.mode == Mode::Timed;
    v.scrollable = f.mode == Mode::Text;
    v.index = static_cast<int>(*row);
    for (size_t i = *row; i > 0; --i) {
        if (!f.rows[i - 1].text.empty()) {
            v.previous = f.rows[i - 1].text;
            break;
        }
    }
    v.secondary = translate ? r.translation : L"";
    if (v.secondary.empty())
        for (size_t i = *row + 1; i < f.rows.size(); ++i) {
            if (!f.rows[i].text.empty()) {
                v.secondary = f.rows[i].text;
                break;
            }
        }
    return v;
}
} // namespace lyrics
