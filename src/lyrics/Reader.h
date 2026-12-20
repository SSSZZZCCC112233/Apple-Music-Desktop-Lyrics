#pragma once
#include "Panel.h"
#include "playback/Session.h"
#include <memory>
#include <vector>
#include <windows.h>
namespace lyrics {
HWND appleWindow();
enum class Mode { Loading, Ask, Info, Unavailable, Timed, Text, Instrumental };
struct Row {
    std::wstring text, translation;
    int y{-99999}, height{};
};
struct Frame {
    std::vector<Row> rows;
    Mode mode{Mode::Loading};
    uint64_t epoch{};
    std::wstring title, artist;
    double scroll{-1};
    unsigned dpi{96};
    bool manual{};
};
inline bool validScrubber(double low, double high, int64_t duration, bool readOnly) {
    double delta = (high - low) * 1000.0 - duration;
    return !readOnly && low == 0 && high > low && duration > 0 && delta >= -1500 && delta <= 1500;
}
class Reader {
    struct Impl;
    std::unique_ptr<Impl> impl;

  public:
    Reader();
    ~Reader();
    bool scrubber(int64_t duration, int permille = -1);
    Frame read(const Snapshot &, int permission = -1, bool hidden = false, bool independent = false);
};
} // namespace lyrics
