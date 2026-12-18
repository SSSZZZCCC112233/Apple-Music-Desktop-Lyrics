#pragma once
#include "lyrics/Locator.h"
#include "app/Preferences.h"
#include <memory>
namespace lyrics {
struct Renderer {
    struct Impl;
    std::unique_ptr<Impl> impl;
    explicit Renderer(HWND);
    ~Renderer();
    Theme theme;
    float bar{};
    int hover = -1, cover = -1, delay{};
    bool playing = false, seek = false, marquee = false, locked = false;
    long long pos{}, duration{};
    uint64_t elapsed{};
    void draw(const View &v, float offset = 0);
};
} // namespace lyrics
