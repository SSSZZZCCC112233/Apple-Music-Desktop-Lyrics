#pragma once
#include "Sync.h"
#include <atomic>
#include <filesystem>
namespace lyrics {
std::filesystem::path appleLyricFolder();
Cues matchAppleTiming(const std::filesystem::path &, const Frame &, int64_t, const std::atomic_bool &);
} // namespace lyrics
