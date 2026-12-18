#pragma once
#include "Reader.h"
#include <optional>
namespace lyrics {
struct Locator {
    double inset{60.0};
    std::optional<size_t> locate(const Frame &, const Snapshot &);
};
// Independent of the geometric locator. Never treat projected lines as
// observations, even when the same text occurs earlier in the song.
class TailTimeline {
    uint64_t epoch{};
    std::optional<size_t> last;
    std::vector<int64_t> starts;
    std::vector<int64_t> tail;
    size_t first{};
    int64_t anchor{-1};
    void schedule(const Frame &, const Snapshot &);

  public:
    std::optional<size_t> update(const Frame &, const Snapshot &, std::optional<size_t> observed);
};
struct View {
    std::wstring primary, secondary;
    bool highlight{}, scrollable{};
    int index{-1};
    bool operator==(const View &) const = default;
};
View compose(const Frame &, std::optional<size_t>, bool);
} // namespace lyrics
