#include "Sources.h"
#include "AppleTiming.h"
#include "app/Consent.h"
#include <fstream>
#include <thread>
#include <winhttp.h>
#include <winrt/Windows.Data.Json.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Foundation.h>
namespace lyrics {
namespace fs = std::filesystem;
using namespace winrt::Windows::Data::Json;
static constexpr size_t maxBytes = 512 * 1024;
static std::atomic_uint64_t retryAtMs{}, nextRequest{};
static std::atomic_bool busy{};
static std::wstring escape(const std::wstring &str) {
    return std::wstring(winrt::Windows::Foundation::Uri::EscapeComponent(str));
}
std::wstring queryFor(const Snapshot &s) {
    if (s.title.empty() || s.artist.empty() || s.title.size() > 300 || s.artist.size() > 300 ||
        s.album.size() > 300 || s.duration < 1000 || s.duration > 86400000)
        return {};
    auto url = L"/api/get?track_name=" + escape(s.title) + L"&artist_name=" + escape(s.artist);
    if (!s.album.empty())
        url += L"&album_name=" + escape(s.album);
    return url + L"&duration=" + std::to_wstring((s.duration + 500) / 1000);
}
static std::wstring baseTitle(std::wstring title) {
    auto pos = title.find_first_of(L"(（[");
    if (pos != std::wstring::npos) {
        auto suffix = normal(title.substr(pos));
        if (suffix.starts_with(L"feat") || suffix.starts_with(L"ft"))
            title.resize(pos);
    }
    return title;
}
Cues parseReply(const Snapshot &s, const std::wstring &raw) {
    Cues best;
    double rank = -1;
    auto consider = [&](const JsonObject &o, bool fallback) {
        try {
            auto title = std::wstring(o.GetNamedString(L"trackName"));
            bool sameTitle = normal(title) == normal(s.title);
            bool artist = normal(o.GetNamedString(L"artistName").c_str()) == normal(s.artist);
            bool album = s.album.empty() ||
                         normal(o.GetNamedString(L"albumName", L"").c_str()) == normal(s.album);
            auto delta = std::abs(o.GetNamedNumber(L"duration") * 1000 - s.duration);
            if (delta > 2000)
                return;
            if (!fallback && (!sameTitle || !artist || !album))
                return;
            if (fallback &&
                (normal(baseTitle(title)) != normal(baseTitle(s.title)) || (!artist && delta > 1000)))
                return;
            double score =
                (artist ? 10000 : 0) + (sameTitle ? 5000 : 0) + (album ? 2500 : 0) + 2000 - delta;
            if (score <= rank)
                return;
            auto times = parseLrc(o.GetNamedString(L"syncedLyrics").c_str());
            if (times.empty() || times.back().start > s.duration + 2000)
                return;
            rank = score;
            best = std::move(times);
        } catch (...) {
        }
    };
    try {
        auto start = raw.find_first_not_of(L" \t\n\r");
        if (start != raw.npos && raw[start] == L'[') {
            auto records = JsonArray::Parse(raw);
            for (unsigned i = 0; i < std::min(20u, records.Size()); ++i) {
                if (records.GetAt(i).ValueType() == JsonValueType::Object)
                    consider(records.GetObjectAt(i), true);
            }
        } else
            consider(JsonObject::Parse(raw), false);
    } catch (...) {
    }
    return best;
}
Cues readFile(const fs::path &file) {
    try {
        auto size = fs::file_size(file);
        if (size == 0 || size > maxBytes)
            return {};
        std::string raw(size_t(size), '\0');
        if (!std::ifstream(file, std::ios::binary).read(raw.data(), static_cast<std::streamsize>(size)))
            return {};
        std::wstring str(winrt::to_hstring(raw));
        if (str.find(L'\0') != std::wstring::npos)
            return {};
        if (!_wcsicmp(file.extension().c_str(), L".ttml"))
            return parseTtml(str);
        if (!_wcsicmp(file.extension().c_str(), L".lrc"))
            return parseLrc(str);
    } catch (...) {
    }
    return {};
}
fs::path lyricsFolder() {
    auto path = consentPath();
    return path.empty() ? fs::path{} : path.parent_path() / L"Lyrics";
}
static fs::path findFile(const Snapshot &s) {
    if (s.artist.empty() || s.title.empty())
        return {};
    auto dir = lyricsFolder();
    if (dir.empty())
        return {};
    auto name = s.artist + L" - " + s.title;
    if (name.size() > 230)
        return {};
    for (auto &ch : name)
        if (ch < 32 || wcschr(L"\\/:*?\"<>|", ch))
            ch = L'_';
    for (auto ext : {L".lrc", L".ttml"}) {
        auto path = dir / (name + ext);
        std::error_code ec;
        if (fs::is_regular_file(path, ec))
            return path;
    }
    return {};
}
struct Internet {
    HINTERNET h;
    ~Internet() {
        if (h)
            WinHttpCloseHandle(h);
    }
};
// All handles and results belong to this request. The playback thread never waits for I/O.
struct Sources::Job {
    std::atomic_bool cancelled{}, done{};
    SourceState result = SourceState::Failed;
    Cues cues;
    bool transient{}, fallback{}, cache{};
    void run(const Snapshot &s) {
        if (cancelled)
            return;
        transient = false;
        result = SourceState::Failed;
        auto path = fallback ? L"/api/search?track_name=" + escape(baseTitle(s.title)) : queryFor(s);
        if (path.empty())
            return;
        Internet session{WinHttpOpen(L"Apple-Music-Desktop-Lyrics/0.2.3 "
                                     L"(https://github.com/SSSZZZCCC112233/Apple-Music-Desktop-Lyrics)",
                                     WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME,
                                     WINHTTP_NO_PROXY_BYPASS, 0)};
        if (!session.h || !WinHttpSetTimeouts(session.h, 3000, 3500, 3500, 4500))
            return;
        Internet conn{WinHttpConnect(session.h, L"lrclib.net", INTERNET_DEFAULT_HTTPS_PORT, 0)};
        if (!conn.h)
            return;
        Internet req{WinHttpOpenRequest(conn.h, L"GET", path.c_str(), nullptr, WINHTTP_NO_REFERER,
                                        WINHTTP_DEFAULT_ACCEPT_TYPES,
                                        WINHTTP_FLAG_SECURE | WINHTTP_FLAG_ESCAPE_DISABLE)};
        if (!req.h)
            return;
        DWORD off = WINHTTP_DISABLE_COOKIES | WINHTTP_DISABLE_REDIRECTS | WINHTTP_DISABLE_AUTHENTICATION;
        if (!WinHttpSetOption(req.h, WINHTTP_OPTION_DISABLE_FEATURE, &off, sizeof off) || cancelled)
            return;
        if (!WinHttpSendRequest(req.h, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0,
                                0) ||
            cancelled || !WinHttpReceiveResponse(req.h, nullptr)) {
            const DWORD error = GetLastError();
            transient = error == ERROR_WINHTTP_TIMEOUT || error == ERROR_WINHTTP_CANNOT_CONNECT ||
                        error == ERROR_WINHTTP_CONNECTION_ERROR ||
                        error == ERROR_WINHTTP_NAME_NOT_RESOLVED;
            return;
        }
        DWORD status{}, len = sizeof status;
        if (!WinHttpQueryHeaders(req.h, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                                 WINHTTP_HEADER_NAME_BY_INDEX, &status, &len, WINHTTP_NO_HEADER_INDEX))
            return;
        if (status == 429) {
            DWORD wait = 60;
            len = sizeof wait;
            if (!WinHttpQueryHeaders(req.h, WINHTTP_QUERY_RETRY_AFTER | WINHTTP_QUERY_FLAG_NUMBER,
                                     WINHTTP_HEADER_NAME_BY_INDEX, &wait, &len, WINHTTP_NO_HEADER_INDEX))
                wait = 60;
            retryAtMs = GetTickCount64() + 1000ull * wait + 350;
        }
        if (status != 200) {
            if (status == 404)
                result = SourceState::NoMatch;
            return;
        }
        std::string raw;
        char buf[8192];
        while (!cancelled) {
            DWORD got{};
            if (!WinHttpReadData(req.h, buf, sizeof buf, &got) || raw.size() + got > maxBytes)
                return;
            if (!got)
                break;
            raw.append(buf, got);
        }
        if (cancelled)
            return;
        cues = parseReply(s, std::wstring(winrt::to_hstring(raw)));
        result = cues.empty() ? SourceState::NoMatch : SourceState::Online;
    }
};
Sources::~Sources() {
    if (job)
        job->cancelled = true;
}
SourceState Sources::status() const {
    if (state == SourceState::Online || state == SourceState::Apple) {
        if (track.mismatch())
            return SourceState::NoMatch;
        if (!track.ready())
            return SourceState::Checking;
    }
    return state;
}
std::optional<View> Sources::update(const Frame &f, const Snapshot &s, std::optional<size_t> row,
                                    bool translate) {
    if (apple && !started && !selected && !job && attempts < 2 && s.epoch == epoch && s.active &&
        s.playing && s.tick >= due && s.tick < until && f.epoch == epoch && f.mode == Mode::Timed &&
        !f.manual && f.rows.size() >= 3) {
        try {
            job = std::make_shared<Job>();
            job->cache = true;
            ++attempts;
            state = SourceState::Loading;
            std::thread([item = job, frame = f, duration = s.duration, folder = cacheFolder] {
                try {
                    winrt::init_apartment();
                    try {
                        item->cues = matchAppleTiming(folder.empty() ? appleLyricFolder() : folder,
                                                      frame, duration, item->cancelled);
                    } catch (...) {
                    }
                    winrt::uninit_apartment();
                } catch (...) {
                }
                item->done = true;
            }).detach();
        } catch (...) {
            job.reset();
            attempts = 2;
            state = SourceState::Native;
        }
    }
    return track.update(f, s, row, translate);
}
bool Sources::poll(const Snapshot &s, bool allow, const fs::path &file, bool reset, bool useApple) {
    bool changed = false;
    if (epoch != s.epoch || reset || !file.empty() || enabled != allow || apple != useApple) {
        apple = useApple;
        enabled = allow;
        if (job)
            job->cancelled = true;
        job.reset();
        if (epoch != s.epoch || reset || !file.empty() || !selected) {
            changed = true;
            epoch = s.epoch;
            started = selected = false;
            track = {};
            state = SourceState::Native;
            due = s.tick + 650;
            until = due + 3600;
            attempts = 0;
            if (s.active) {
                auto path = file.empty() ? findFile(s) : file;
                if (!path.empty()) {
                    auto data = readFile(path);
                    if (!data.empty()) {
                        track.set(epoch, std::move(data), true);
                        state = SourceState::Local;
                        selected = started = true;
                    } else {
                        state = SourceState::Invalid;
                        started = !file.empty();
                    }
                }
            }
        }
    }
    if (!s.active || selected)
        return changed;
    if (job && job->cache) {
        if (!job->done)
            return changed;
        auto result = std::move(job);
        if (!result->cues.empty()) {
            track.set(epoch, std::move(result->cues), false);
            state = SourceState::Apple;
            started = true;
            return true;
        }
        state = SourceState::Native;
        if (attempts < 2)
            due = s.tick + 1350;
    }
    // A session may be paused for minutes before its first playable lyric frame.
    if (apple && !started && attempts < 2 && !s.playing)
        until = s.tick + 4250;
    if (apple && !started && attempts < 2 && s.tick < until)
        return changed;
    if (!enabled)
        return changed;
    if (job && job->done) {
        state = job->result;
        if (!job->cancelled && state == SourceState::Online) {
            track.set(epoch, std::move(job->cues), false, job->fallback);
            changed = true;
        }
        job.reset();
    }
    if (!started && s.playing && s.tick >= due && s.tick >= nextRequest && s.tick >= retryAtMs &&
        !s.title.empty() && !s.artist.empty() && s.duration > 0 && !busy.exchange(true)) {
        started = true;
        try {
            nextRequest = s.tick + 1000;
            state = SourceState::Loading;
            job = std::make_shared<Job>();
            std::thread([item = job, s] {
                try {
                    winrt::init_apartment();
                    try {
                        item->run(s);
                        if (item->transient && !item->cancelled) {
                            // One transport retry, never retry a server response such as HTTP 429.
                            for (int i = 0; i < 15 && !item->cancelled; ++i)
                                Sleep(100);
                            if (!item->cancelled)
                                item->run(s);
                        }
                        if (item->result == SourceState::NoMatch && !item->cancelled &&
                            normal(baseTitle(s.title)).size() >= 2) {
                            Sleep(500);
                            item->fallback = true;
                            item->run(s);
                        }
                    } catch (...) {
                    }
                    winrt::uninit_apartment();
                } catch (...) {
                }
                item->done = true;
                busy = false;
            }).detach();
        } catch (...) {
            job.reset();
            busy = false;
            state = SourceState::Failed;
        }
    }
    return changed;
}
} // namespace lyrics
