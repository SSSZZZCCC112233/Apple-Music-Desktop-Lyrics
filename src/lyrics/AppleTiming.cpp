#include "AppleTiming.h"
#include <algorithm>
#include <fstream>
#include <shlobj.h>
#include <winrt/Windows.Data.Json.h>
#include <winrt/Windows.Foundation.Collections.h>
namespace lyrics {
namespace fs = std::filesystem;
using namespace winrt::Windows::Data::Json;
fs::path appleLyricFolder() {
    PWSTR raw = nullptr;
    if (FAILED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &raw)))
        return {};
    fs::path folder(raw);
    CoTaskMemFree(raw);
    return folder / L"Packages/AppleInc.AppleMusicWin_nzyj5cx40ttqa/AC/INetCache";
}
namespace {
bool lyricName(const fs::path &file) {
    auto name = file.filename().wstring();
    if (!name.ends_with(L".json"))
        return false;
    name.resize(name.size() - 5);
    if (auto pos = name.find(L'['); pos != std::wstring::npos) {
        if (!name.ends_with(L"]") || pos + 2 >= name.size() ||
            name.find_first_not_of(L"0123456789", pos + 1) != name.size() - 1)
            return false;
        name.resize(pos);
    }
    return name == L"syllable-lyrics" || name == L"ttmlLyrics";
}
struct Line {
    std::wstring key;
    int row;
    bool aside;
};
bool aside(std::wstring_view text) {
    return (text.starts_with(L"(") && text.ends_with(L")")) ||
           (text.starts_with(L"（") && text.ends_with(L"）"));
}
// Require the whole ordered text. With a close duration, tolerate one
// parenthesized backing line in the middle, never in the first two or last three.
bool agrees(const std::vector<Line> &expected, Cues &cues, int64_t delta) {
    std::vector<Line> timed;
    for (int i = 0; i < int(cues.size()); ++i) {
        if (lyricBreak(cues[i].text))
            continue;
        auto key = normal(cues[i].text);
        if (!key.empty())
            timed.push_back({std::move(key), i, aside(cues[i].text)});
    }
    const size_t shorter = std::min(timed.size(), expected.size());
    const bool extra = timed.size() != expected.size();
    if (extra && (delta > 1500 || shorter < 9 || std::max(timed.size(), expected.size()) != shorter + 1))
        return false;
    size_t i = 0, j = 0;
    int omit = -1;
    while (i < expected.size() && j < timed.size()) {
        if (expected[i].key != timed[j].key) {
            if (!extra || i != j || i < 2 || i + 3 > shorter)
                return false;
            if (expected.size() > timed.size() && expected[i].aside)
                ++i;
            else if (timed.size() > expected.size() && timed[j].aside)
                omit = timed[j++].row;
            else
                return false;
            continue;
        }
        cues[timed[j++].row].row = expected[i++].row;
    }
    if (i != expected.size() || j != timed.size())
        return false;
    if (omit >= 0)
        cues.erase(cues.begin() + omit);
    return true;
}
Cues candidate(const fs::path &path, int64_t duration, size_t &remaining,
               const std::vector<Line> &expected, bool strongText) {
    try {
        auto bytes = fs::file_size(path);
        if (!bytes || bytes > 1024 * 1024 || bytes > remaining)
            return {};
        remaining -= bytes;
        std::string data(size_t(bytes), '\0');
        if (!std::ifstream(path, std::ios::binary)
                 .read(data.data(), static_cast<std::streamsize>(bytes)))
            return {};
        auto attributes = JsonObject::Parse(winrt::to_hstring(data))
                              .GetNamedArray(L"data")
                              .GetObjectAt(0)
                              .GetNamedObject(L"attributes");
        for (auto field : {L"ttmlLocalizations", L"ttml"}) {
            auto xml = std::wstring(attributes.GetNamedString(field, L""));
            if (xml.empty())
                continue;
            for (bool leadOnly : {false, true}) {
                if (leadOnly && xml.find(L"x-") == xml.npos)
                    break;
                int64_t declared = -1;
                auto cues = parseTtml(xml, &declared, leadOnly);
                auto delta = std::abs(declared - duration);
                if (declared <= 0 || delta > (strongText ? 3000 : 1500))
                    break;
                if (!cues.empty() && cues.back().start <= std::min(declared, duration) &&
                    agrees(expected, cues, delta))
                    return cues;
            }
        }
    } catch (...) {
    }
    return {};
}
bool sameTime(const Cues &a, const Cues &b) {
    return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [](auto &x, auto &y) {
               return x.start == y.start && x.end == y.end && x.row == y.row;
           });
}
} // namespace
Cues matchAppleTiming(const fs::path &folder, const Frame &f, int64_t duration,
                      const std::atomic_bool &cancel, AppleSearch *search) {
    if (folder.empty() || cancel || duration <= 0 || f.rows.size() < 3 || f.rows.size() > 4096)
        return {};
    auto attrs = GetFileAttributesW(folder.c_str());
    if (attrs == INVALID_FILE_ATTRIBUTES || (attrs & FILE_ATTRIBUTE_REPARSE_POINT))
        return {};
    std::vector<Line> expected;
    for (int i = 0; i < int(f.rows.size()); ++i) {
        if (lyricBreak(f.rows[i].text))
            continue;
        auto key = normal(f.rows[i].text);
        if (!key.empty())
            expected.push_back({std::move(key), i, aside(f.rows[i].text)});
    }
    std::vector<std::wstring_view> distinct;
    for (auto &line : expected) {
        if (std::find(distinct.begin(), distinct.end(), line.key) == distinct.end())
            distinct.push_back(line.key);
        if (distinct.size() >= 4)
            break;
    }
    if (distinct.size() < 3)
        return {};
    const bool strongText = expected.size() >= 8 && distinct.size() >= 4;
    std::vector<std::pair<fs::file_time_type, fs::path>> files;
    std::error_code ec;
    auto endAt = GetTickCount64() + 1200;
    int entries = 0;
    for (fs::recursive_directory_iterator it(folder, fs::directory_options::skip_permission_denied, ec),
         end;
         !ec && it != end; it.increment(ec)) {
        if (cancel || GetTickCount64() > endAt || ++entries > 20000)
            return {};
        if (it.depth() >= 4)
            it.disable_recursion_pending();
        if (it->is_directory(ec)) {
            if (GetFileAttributesW(it->path().c_str()) & FILE_ATTRIBUTE_REPARSE_POINT)
                it.disable_recursion_pending();
            continue;
        }
        if (!lyricName(it->path()) ||
            (GetFileAttributesW(it->path().c_str()) & FILE_ATTRIBUTE_REPARSE_POINT))
            continue;
        auto stamp = it->last_write_time(ec);
        if (!ec)
            files.emplace_back(stamp, it->path());
    }
    std::sort(files.rbegin(), files.rend());
    size_t budget = 8 * 1024 * 1024;
    Cues best;
    unsigned checked = 0;
    for (size_t i = 0; i < files.size() && checked < 32 && budget; i++) {
        if (cancel || GetTickCount64() > endAt)
            return {};
        // Always retry the most recent two files in case a write was incomplete.
        // Spend the rest of the same budget on new or changed candidates.
        if (search && i >= 2 && search->misses.contains(files[i]))
            continue;
        ++checked;
        auto previous = budget;
        auto lines = candidate(files[i].second, duration, budget, expected, strongText);
        if (lines.empty()) {
            if (search && previous != budget && search->misses.size() < 192)
                search->misses.insert(files[i]);
            continue;
        }
        if (!best.empty() && !sameTime(best, lines))
            return {};
        best = std::move(lines);
    }
    // Carry the matched row data across the async boundary. The panel can
    // disappear before the playback thread receives this result.
    for (auto &cue : best) {
        if (cue.row >= 0) {
            cue.text = f.rows[cue.row].text;
            cue.translation = f.rows[cue.row].translation;
        }
    }
    return best;
}
} // namespace lyrics
