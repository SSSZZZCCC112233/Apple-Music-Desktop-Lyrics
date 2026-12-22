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
    int64_t offset{}, nextMs{-1};
    uint64_t calibrationUntil{}, panelTick{};
    unsigned anchorReads{};
    bool appleClock{};
    int64_t phase{}, phaseFloor{-1}, confirmedStart{-1};
    void calibrate(const Frame &, const Snapshot &, std::optional<size_t>);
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
                               bool translate = true, int delayMs = 0);
    int64_t nextChange() const { return nextMs; }
    void startCalibration(uint64_t now) {
        if (local) {
            appleClock = true;
            last = -1;
            samples.clear();
            anchorReads = 0;
            panelTick = 0;
            calibrationUntil = now + 90000;
        }
    }
    bool calibrating(uint64_t now) const { return now < calibrationUntil && anchorReads < 320; }
    bool needsAnchor(const Snapshot &) const;
    int64_t correction() const { return offset + phase; }
};
} // namespace lyrics
