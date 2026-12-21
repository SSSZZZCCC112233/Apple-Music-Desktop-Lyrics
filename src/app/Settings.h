#pragma once
#include "Preferences.h"
#include "overlay/Appearance.h"
#include <functional>
namespace lyrics {
namespace settings {
constexpr int navFirst = 200;
enum Page { General, Appearance, Layout, Effects, Sync, Interaction, About };
enum Id {
    First = 13,
    Second,
    Font = 20,
    ManualColor,
    GradientColor,
    Blend,
    Album,
    Import = 30,
    Export,
    Reset,
    Color,
    AlbumGlow,
    StyleMenu,
    RowMenu,
    Alignment,
    GlassMenu,
    SchemeMenu,
    Accent,
    LanguageMenu,
    Boot,
    Translation,
    Official,
    Online,
    Local,
    Retry,
    Automatic,
    Lock,
    Restore,
    Folder,
    Latest,
    Github,
    Preset,
    White,
    Neon,
    Size = 100,
    Weight,
    Spacing,
    Opacity,
    Outline,
    Shadow,
    Glow,
    Gap,
    Motion,
    Minimum,
    Hover,
    Delay
};
} // namespace settings
struct SettingsHooks {
    std::function<void()> changed, closed;
    std::function<void(int)> action;
    std::function<std::wstring()> source;
    std::function<Cover()> artwork;
    std::function<bool()> startup;
    std::function<void(bool)> setStartup;
    bool hotkey{};
};
HWND editStyle(HINSTANCE, Preferences &, SettingsHooks);
} // namespace lyrics
