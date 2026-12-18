#pragma once
#include "Sync.h"
#include <filesystem>
#include <atomic>
namespace lyrics {
Cues parseReply(const Snapshot &, const std::wstring &);
std::wstring queryFor(const Snapshot &);
std::filesystem::path lyricsFolder();
Cues readFile(const std::filesystem::path &);
enum class SourceState { Native, Loading, Online, Local, NoMatch, Failed, Invalid, Checking };
class Sources {
    struct Job;
    std::shared_ptr<Job> job;
    uint64_t epoch{}, due{};
    bool enabled{}, started{}, selected{};
    SourceState state{};
    TailTimeline track;

  public:
    ~Sources();
    bool poll(const Snapshot &, bool allow, const std::filesystem::path &file, bool reset);
    SourceState status() const;
    std::optional<View> update(const Frame &f, const Snapshot &s, std::optional<size_t> row,
                               bool translate) {
        return track.update(f, s, row, translate);
    }
};
} // namespace lyrics
