#pragma once
#include "Reader.h"
#include <optional>
namespace lyrics {
struct Locator {
    double inset{60.0};
    std::optional<size_t> locate(const Frame &, const Snapshot &);
};
struct View {
    std::wstring primary, secondary;
    bool highlight{}, scrollable{};
    int index{-1};
    bool operator==(const View &) const = default;
};
View compose(const Frame &, std::optional<size_t>, bool);
} // namespace lyrics
