#pragma once
#include "Locator.h"
namespace lyrics {
struct PlaybackClock {
    uint64_t epoch{}, tick{};
    int64_t value{}, raw{}, hold{};
    bool playing{};
    int64_t update(const Snapshot &);
};
struct Cue {
    int64_t start{}, end{-1};
    std::wstring text;
    int row{-1};
    std::wstring translation;
};
using Cues = std::vector<Cue>;
Cues parseLrc(const std::wstring &);
Cues parseTtml(const std::wstring &, int64_t *duration = nullptr, bool leadOnly = false);
std::wstring normal(std::wstring_view);
bool lyricBreak(std::wstring_view);
class TailTimeline {
    uint64_t epoch{}, checkedAt{};
    Cues cues;
    bool strict{}, local{}, matched{}, rejected{}, complete{};
    size_t signature{};
    std::vector<int> toTime;
    int last{-1};
    std::vector<int64_t> samples;
    int64_t offset{};
    void bind(const Frame &);
    void observe(int index, int64_t position);

  public:
    void set(uint64_t, Cues, bool verified, bool requireAnchors = false);
    bool ready() const {
        return !cues.empty() && (local || (matched && !rejected && (!strict || samples.size() >= 3)));
    }
    bool independent() const {
        return ready() && (local || (complete && samples.size() >= 4));
    }
    bool mismatch() const {
        return rejected || (!local && !cues.empty() && !toTime.empty() && !matched);
    }
    std::optional<View> update(const Frame &, const Snapshot &, std::optional<size_t>,
                               bool translate = true);
};
} // namespace lyrics
