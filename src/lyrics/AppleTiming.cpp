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
Cues candidate(const fs::path &path, int64_t duration, size_t &remaining) {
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
        auto xml = attributes.GetNamedString(L"ttmlLocalizations", L"");
        if (xml.empty())
            xml = attributes.GetNamedString(L"ttml", L"");
        if (xml.empty())
            return {};
        int64_t declared = -1;
        auto cues = parseTtml(std::wstring(xml), &declared);
        if (cues.empty() || declared <= 0 || std::abs(declared - duration) > 1500 ||
            cues.back().start > declared)
            return {};
        return cues;
    } catch (...) {
        return {};
    }
}
// Compare ordered lines, including repeated choruses. Never pick by file age alone.
bool agrees(const std::vector<std::wstring> &expected, const Cues &cues) {
    size_t next = 0;
    for (auto &cue : cues) {
        auto word = normal(cue.text);
        if (word.empty())
            continue;
        if (next >= expected.size() || word != expected[next++])
            return false;
    }
    return next == expected.size();
}
bool sameTime(const Cues &a, const Cues &b) {
    return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [](auto &x, auto &y) {
               return x.start == y.start && x.end == y.end;
           });
}
} // namespace
Cues matchAppleTiming(const fs::path &folder, const Frame &f, int64_t duration,
                      const std::atomic_bool &cancel) {
    if (folder.empty() || cancel || duration <= 0 || f.rows.size() < 3 || f.rows.size() > 4096)
        return {};
    auto attrs = GetFileAttributesW(folder.c_str());
    if (attrs == INVALID_FILE_ATTRIBUTES || (attrs & FILE_ATTRIBUTE_REPARSE_POINT))
        return {};
    std::vector<std::wstring> expected;
    for (auto &row : f.rows) {
        auto key = normal(row.text);
        if (!key.empty())
            expected.push_back(std::move(key));
    }
    std::vector<std::wstring_view> distinct;
    for (auto &text : expected) {
        if (std::find(distinct.begin(), distinct.end(), text) == distinct.end())
            distinct.push_back(text);
        if (distinct.size() >= 3)
            break;
    }
    if (distinct.size() < 3)
        return {};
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
    for (size_t i = 0; i < files.size() && i < 32 && budget; i++) {
        if (cancel || GetTickCount64() > endAt)
            return {};
        auto lines = candidate(files[i].second, duration, budget);
        if (lines.empty() || !agrees(expected, lines))
            continue;
        if (!best.empty() && !sameTime(best, lines))
            return {};
        best = std::move(lines);
    }
    return best;
}
} // namespace lyrics
