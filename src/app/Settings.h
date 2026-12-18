#pragma once
#include "Preferences.h"
#include <functional>
namespace lyrics {
using Preview = std::function<void(const Theme &, int, bool, bool)>;
HWND editStyle(HINSTANCE, Theme, int hoverMs, Preview);
} // namespace lyrics
