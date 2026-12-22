#pragma once
#include "lyrics/Locator.h"
#include "Appearance.h"
#include "Controls.h"
#include "Canvas.h"
namespace lyrics {
struct LyricPainter {
    struct Impl;
    std::unique_ptr<Impl> impl;
    LyricPainter();
    ~LyricPainter();
    float measure(Canvas &, const View &, const Theme &, float width);
    Box paint(Canvas &, Box, const View &, const Theme &, int tone, const Cover &cover = {},
              const View *from = nullptr, float progress = 1);
};
struct Renderer {
    HWND window{};
    Canvas surface;
    LyricPainter painter;
    std::unique_ptr<Canvas> controls;
    explicit Renderer(HWND w) : window(w) {}
    Theme theme;
    float bar{}, moreAlpha = 1;
    int hover = -1, tone = -1, delay{}, volume = -1;
    bool playing{}, seek{}, locked{}, favorite{};
    Cover artwork;
    long long pos{}, duration{};
    RECT content{};
    float height(float width, const View &v) { return painter.measure(surface, v, theme, width); }
    void draw(const View &, const View *from = nullptr, float progress = 1);
    void drawBar(HWND, const Controls &);
};
} // namespace lyrics
