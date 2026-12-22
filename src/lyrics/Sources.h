#pragma once
#include "Sync.h"
#include <filesystem>
#include <atomic>
namespace lyrics {
Cues parseReply(const Snapshot &, const std::wstring &);
std::wstring queryFor(const Snapshot &);
std::filesystem::path lyricsFolder();
Cues readFile(const std::filesystem::path &);
enum class SourceState { Native, Loading, Online, Local, NoMatch, Failed, Invalid, Checking, Apple };
struct AppleSearch;
class Sources {
    struct Job;
    std::shared_ptr<Job> job, cacheJob;
    std::shared_ptr<const Frame> panel;
    std::shared_ptr<AppleSearch> search;
    uint64_t nextPanelCheck{};
    bool refreshed{};
    uint64_t epoch{}, due{}, onlineAt{};
    bool enabled{}, started{}, selected{};
    std::filesystem::path cacheFolder;
    bool apple{};
    int attempts{};
    uint64_t until{};
    SourceState state{};
    TailTimeline track;

  public:
    explicit Sources(std::filesystem::path folder = {}) : cacheFolder(std::move(folder)) {}
    ~Sources();
    bool poll(const Snapshot &, bool allow, const std::filesystem::path &file, bool reset,
              bool useApple = false);
    SourceState status() const;
    bool independent() const { return track.independent(); }
    int64_t nextChange() const { return track.nextChange(); }
    bool calibrating(uint64_t now) const { return track.calibrating(now); }
    bool needsAnchor(const Snapshot &s) const { return track.needsAnchor(s); }
    int correction() const { return int(track.correction()); }
    std::optional<View> update(const Frame &f, const Snapshot &s, std::optional<size_t> row,
                               bool translate, int delayMs = 0);
};
} // namespace lyrics
