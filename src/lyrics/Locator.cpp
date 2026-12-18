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
void TailTimeline::schedule(const Frame &f, const Snapshot &s) {
    const size_t count = f.rows.size();
    size_t visible = count;
    for (size_t i = 0; i < count; ++i) {
        const auto &r = f.rows[i];
        if (r.height > 0 && r.y > 0) {
            visible = i;
            break;
        }
    }
    if (visible == count) {
        for (size_t i = 0; i < count; i++)
            if (f.rows[i].height > 0) {
                visible = i;
                break;
            }
    }
    if (visible == count)
        return;
    const bool continuous = last && *last < count && *last + 2 >= visible && starts[*last] >= 0 &&
                            s.position >= starts[*last] && s.position - starts[*last] < 30000;
    const auto startIndex = continuous ? std::min(*last + 1, count - 1) : visible;
    // An anchor learned at natural entry survives a seek within the same song.
    if (anchor < 0 || continuous)
        first = startIndex;
    std::vector<int64_t> intervals;
    for (size_t i = first; i > 1 && intervals.size() < 9; --i) {
        int64_t length = starts[i - 1] - starts[i - 2];
        if (starts[i - 2] >= 0 && length >= 1200 && length <= 12000)
            intervals.push_back(length);
    }
    std::sort(intervals.begin(), intervals.end());
    const auto typical = intervals.empty() ? std::clamp<int64_t>(s.duration / int64_t(count), 2200, 5500)
                                           : intervals[intervals.size() / 2];
    std::vector<int64_t> lengths(count - first, typical);
    // Prefer a measured phrase duration for an identical pair of adjacent
    // lines (e.g. a repeated chorus). No lyric text is persisted.
    for (size_t i = first; i + 1 < count; i++) {
        if (f.rows[i].text.empty())
            continue;
        for (size_t j = first; j > 1; --j) {
            const size_t k = j - 2;
            if (starts[k] < 0 || starts[k + 1] < 0)
                continue;
            const auto duration = starts[k + 1] - starts[k];
            if (duration >= 1000 && duration <= 14000 && f.rows[k].text == f.rows[i].text &&
                f.rows[k + 1].text == f.rows[i + 1].text) {
                lengths[i - first] = duration;
                break;
            }
        }
    }
    int64_t span = 0;
    for (auto length : lengths)
        span += length;
    if (continuous)
        anchor = s.position;
    const auto start = anchor >= 0 ? anchor : std::max<int64_t>(0, s.duration - span);
    // A long instrumental outro should not stretch the vocals to song end.
    const auto budget = std::min(span, std::max<int64_t>(1, s.duration - start));
    int64_t offset = 0;
    for (auto length : lengths) {
        tail.push_back(start + offset * budget / span);
        offset += length;
    }
}
std::optional<size_t> TailTimeline::update(const Frame &f, const Snapshot &s,
                                           std::optional<size_t> observed) {
    if (s.epoch != epoch || (!f.rows.empty() && starts.size() != f.rows.size())) {
        *this = {};
        epoch = s.epoch;
        starts.assign(f.rows.size(), -1);
    }
    if (s.relocate) {
        last.reset();
        tail.clear();
    }
    if (!s.active || f.epoch != s.epoch || f.mode != Mode::Timed || f.rows.empty() || f.manual ||
        f.scroll < 0) {
        last.reset();
        tail.clear();
        return {};
    }
    if (f.scroll < 99.99) {
        tail.clear();
        anchor = -1;
        if (observed && *observed < starts.size() && observed != last) {
            last = observed;
            if (!s.relocate)
                starts[*observed] = s.position;
        }
        return {};
    }
    if (s.duration <= 0 || s.position < 0)
        return {};
    if (tail.empty())
        schedule(f, s);
    if (tail.empty())
        return {};
    auto end = std::upper_bound(tail.begin(), tail.end(), s.position);
    size_t index = first + (end == tail.begin() ? 0 : size_t(end - tail.begin() - 1));
    while (index > first && f.rows[index].text.empty() && index + 1 == f.rows.size())
        --index;
    return index;
}
View compose(const Frame &f, std::optional<size_t> row, bool translate) {
    View v{f.title, f.artist};
    switch (f.mode) {
    case Mode::Ask:
        v.secondary = L"点击这里，选择是否自动打开歌词面板";
        return v;
    case Mode::Loading:
        v.secondary = L"正在载入歌词…";
        return v;
    case Mode::Unavailable:
        v.secondary = L"暂时无法读取歌词";
        return v;
    case Mode::Instrumental:
        v.secondary = L"纯音乐，敬请欣赏";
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
