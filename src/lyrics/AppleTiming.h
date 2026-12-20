#pragma once
#include "Sync.h"
#include <atomic>
#include <filesystem>
#include <set>
namespace lyrics {
std::filesystem::path appleLyricFolder();
// Retain only file identities already ruled out for this song and panel.
struct AppleSearch {
    std::set<std::pair<std::filesystem::file_time_type, std::filesystem::path>> misses;
};
Cues matchAppleTiming(const std::filesystem::path &, const Frame &, int64_t, const std::atomic_bool &,
                      AppleSearch *search = nullptr);
} // namespace lyrics
