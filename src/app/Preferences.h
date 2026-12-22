#pragma once
#include <windows.h>
#include "overlay/ToolbarHover.h"
#include <algorithm>
#include <array>
#include <filesystem>
#include <string>
namespace lyrics {
struct Line {
    std::wstring font = L"Microsoft YaHei UI";
    int size = 35, weight = 700, spacing = 0, color = 0xffffff, opacity = 100, outline = 0, shadow = 2,
        gradient = 0xff6486, glow = 4;
    bool blend = false;
    bool operator==(const Line &) const = default;
};
enum class Style { Clear, Frost, Glass, Island, Paper };
enum class Align { Center, Left, Right };
enum class Glass { Liquid, Frosted };
enum class Scheme { System, Light, Dark };
enum class Language { Chinese, English };
struct Theme {
    Line lines[2];
    std::array<int, 2> paper{0x080809, 0x323236};
    int gap = 6, motion = 65, minimum = 15;
    bool cover = false, albumGlow = true;
    int lineCount = 2;
    Style style = Style::Clear;
    Align alignment = Align::Center;
    Glass glass = Glass::Liquid;
    bool usesArt() const { return cover || albumGlow || style == Style::Island; }
    bool operator==(const Theme &) const = default;
    Theme() {
        lines[1].size = 24;
        lines[1].weight = 600;
        lines[1].opacity = 74;
        lines[1].color = 0xffffff;
        lines[1].glow = 0;
    }
};
struct Preferences {
    Theme theme;
    Scheme scheme = Scheme::System;
    Language language = Language::Chinese;
    bool albumAccent{};
    int hoverMs = ToolbarHover::defaultMs;
    int left = 0, top = 0, width = 890, height = 154, permission = -1, delay = 0;
    bool placed = false, locked = false, translate = true, online = false, appleTiming = false;
};
inline Theme preset(int index) {
    Theme t;
    if (index == 1) {
        for (auto &l : t.lines) {
            l.weight = 500;
            l.color = 0xffffff;
            l.glow = 0;
            l.outline = 0;
        }
        t.motion = 0;
        t.albumGlow = false;
    }
    if (index == 2) {
        auto &l = t.lines[0];
        l.color = 0x71faff;
        l.gradient = 0xff7bdf;
        l.blend = true;
        l.glow = 6;
        t.lines[1].color = 0xdcd4ff;
        t.motion = 90;
        t.albumGlow = false;
    }
    return t;
}
inline bool visible(bool active, bool hidden, uint64_t paused) {
    return active && !hidden && paused < 5000;
}
inline bool lockAllowed(bool wanted, bool tray, bool hotkey) { return wanted && (tray || hotkey); }
inline int sizeAt(int logical, UINT dpi) { return MulDiv(logical, dpi, 96); }
struct Absence {
    uint64_t absent{};
    bool expired(bool found, uint64_t now) {
        if (found) {
            absent = 0;
            return false;
        }
        if (!absent)
            absent = now;
        return now - absent >= 4500;
    }
};
inline DWORD layerStyle(bool locked) {
    return WS_EX_LAYERED | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW | WS_EX_TOPMOST |
           (locked ? WS_EX_TRANSPARENT : 0);
}
inline RECT fit(RECT r, RECT a, UINT dpi) {
    auto w = std::min(a.right - a.left, std::max<LONG>(MulDiv(490, dpi, 96), r.right - r.left));
    auto h = std::min(a.bottom - a.top, std::max<LONG>(MulDiv(128, dpi, 96), r.bottom - r.top));
    auto x = std::clamp(r.left, a.left, a.right - w), y = std::clamp(r.top, a.top, a.bottom - h);
    return {x, y, x + w, y + h};
}
inline bool canSeek(long long duration, bool writable) { return duration > 0 && writable; }
inline int delayMs(int d) { return std::clamp(d, -3000, 3000); }
inline int commandAt(int x, int width) { return x < 0 || x >= width ? -1 : x * 12 / width; }
std::wstring encode(const Theme &);
bool decode(const std::wstring &, Theme &);
bool exportTheme(const Theme &, const std::filesystem::path &);
bool importTheme(Theme &, const std::filesystem::path &);
Preferences loadPrefs(std::filesystem::path path = {});
bool savePrefs(const Preferences &, std::filesystem::path path = {});
} // namespace lyrics
