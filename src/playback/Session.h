#pragma once
#include <string>
#include <cstdint>
namespace lyrics {
struct MediaEvent {
    std::wstring app, title, artist;
    int64_t position{}, duration{};
    bool playing{}, newItem{};
    uint64_t tick{};
    std::wstring album;
    int64_t age{};
};
struct Snapshot : MediaEvent {
    uint64_t epoch{};
    bool active{}, clearRows{}, relocate{};
};
class Session {
    Snapshot current{};

  public:
    Snapshot apply(const MediaEvent &);
    bool accepts(uint64_t epoch) const { return current.active && epoch == current.epoch; }
};
} // namespace lyrics
