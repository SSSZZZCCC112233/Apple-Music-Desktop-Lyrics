#pragma once
#include "app/Preferences.h"
#include <array>
#include <span>
#include <cmath>
#include <memory>
namespace lyrics {
struct Artwork {
    static constexpr int edge = 48;
    std::array<unsigned char, edge * edge * 4> bgra{};
    int color = -1;
};
using Cover = std::shared_ptr<const Artwork>;

inline int mixRGB(int a, int b, float t) {
    int result = 0;
    for (auto shift : {16, 8, 0}) {
        int x = (a >> shift) & 255, y = (b >> shift) & 255;
        result |= int(std::lround(x + (y - x) * std::clamp(t, 0.f, 1.f))) << shift;
    }
    return result;
}

// Score small RGB clusters instead of selecting a single saturated outlier.
// The thumbnail comes from the media session once per track and stays in RAM.
inline int albumTone(std::span<const unsigned char> rgba) {
    struct Bin {
        int r{}, g{}, b{}, n{}, score{};
    };
    std::array<Bin, 64> bins{};
    Bin *best = nullptr;
    for (size_t i = 0; i + 3 < rgba.size(); i += 4) {
        int r = rgba[i], g = rgba[i + 1], b = rgba[i + 2];
        auto &bin = bins[(r >> 6) * 16 + (g >> 6) * 4 + (b >> 6)];
        bin.r += r;
        bin.g += g;
        bin.b += b;
        ++bin.n;
        bin.score += 20 + std::max({r, g, b}) - std::min({r, g, b});
        if (!best || bin.score > best->score)
            best = &bin;
    }
    if (!best)
        return -1;
    int rgb = (best->r / best->n << 16) | (best->g / best->n << 8) | (best->b / best->n);
    return mixRGB(rgb, 0xffffff, .49f);
}
struct Palette {
    Line lines[2];
    int glow;
};
inline Palette palette(const Theme &theme, int tone) {
    Palette p{{theme.lines[0], theme.lines[1]}, -1};
    bool paper = theme.style == Style::Paper;
    if (paper) {
        for (int i = 0; i < 2; i++)
            p.lines[i].color = theme.paper[i];
    }
    if (theme.cover && tone >= 0) {
        for (auto &l : p.lines) {
            l.color = paper ? mixRGB(tone, 0, .7f) : tone;
            l.blend = false;
        }
    }
    if (theme.albumGlow && tone >= 0)
        p.glow = tone;
    return p;
}
} // namespace lyrics
