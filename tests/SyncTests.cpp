#include "lyrics/Sync.h"
#include "lyrics/AppleTiming.h"
#include "lyrics/Sources.h"
#include "app/Preferences.h"
#include <iostream>
#include <fstream>
#include <winrt/base.h>
using namespace lyrics;
#define CHECK(x)                                                                                        \
    do {                                                                                                \
        if (!(x)) {                                                                                     \
            std::cerr << __LINE__ << " " << #x << "\n";                                                 \
            return 1;                                                                                   \
        }                                                                                               \
    } while (0)
static Snapshot song() {
    Snapshot s;
    s.active = s.playing = true;
    s.duration = 233000;
    s.epoch = 7;
    s.tick = 10000;
    s.title = L"Demo";
    s.artist = L"Test";
    s.album = L"Studio";
    return s;
}
int main(int argc, char **argv) {
    winrt::init_apartment();
    if (argc != 2)
        return 2;
    std::string test(argv[1]);
    auto s = song();
    if (test == "PublicExample") {
        s.artist = L"Borislav Slavov";
        s.title = L"I Want to Live";
        s.album = L"Baldur's Gate 3 (Original Game Soundtrack)";
        Sources source;
        auto start = GetTickCount64();
        do {
            s.tick = GetTickCount64();
            source.poll(s, true, {}, false);
            if (source.status() != SourceState::Native && source.status() != SourceState::Loading)
                break;
            Sleep(50);
        } while (GetTickCount64() - start < 22000);
        std::cout << "Fixture state=" << int(source.status())
                  << " elapsed ms=" << GetTickCount64() - start << "\n";
        CHECK(source.status() == SourceState::Checking);
        source.poll(s, false, {}, false);
        CHECK(source.status() == SourceState::Native);
        return 0;
    }
    if (test == "SourceSwitch") {
        Sources source;
        auto path = std::filesystem::absolute(L"sync-import-test.lrc");
        std::ofstream(path) << "[00:05.12]one\n[00:06.34]two\n[00:10.23]\n";
        Frame f;
        f.epoch = s.epoch;
        s.position = 6339;
        CHECK(source.poll(s, false, path, true));
        std::filesystem::remove(path);
        CHECK(source.status() == SourceState::Local);
        CHECK(source.update(f, s, {}, false).value().primary == L"one");
        s.position++;
        CHECK(source.update(f, s, {}, false).value().primary == L"two");
        s.position = 10230;
        CHECK(!source.update(f, s, {}, false).value().highlight);
        ++s.epoch;
        f.epoch = s.epoch;
        CHECK(source.poll(s, false, {}, false));
        CHECK(source.status() == SourceState::Native);
        CHECK(!source.update(f, s, {}, false));
        source.poll(s, false, path, true);
        CHECK(source.status() == SourceState::Invalid);
        CHECK(!source.update(f, s, {}, false));
        return 0;
    }
    if (test == "OutroReplay") {
        // Simulated 1 Hz media session, independent 34 ms presentation checks.
        // Deliberately uneven spacing, one rest, a repeated line and a long outro.
        Frame f;
        f.mode = Mode::Timed;
        f.scroll = 100;
        f.epoch = s.epoch;
        const int starts[] = {173040, 178100, 181700, 184840, 187890, 190990, 193950, 200310, 205720};
        Cues cues;
        for (int i = 0; i < 9; i++) {
            auto word = i == 1 || i == 8 ? L"" : L"Phrase " + std::to_wstring(i == 6 ? 2 : i);
            cues.push_back({starts[i], -1, word});
            f.rows.push_back({word});
        }
        TailTimeline time;
        time.set(s.epoch, std::move(cues), false);
        PlaybackClock clock;
        int transition = 0, peak = 0;
        for (int pos = 172000; pos < 217000; pos += 34) {
            s.tick = pos + 12000;
            s.position = (pos / 1000) * 1000;
            s.age = pos % 1000;
            s.position = clock.update(s);
            auto line = time.update(f, s, {});
            CHECK(line.has_value());
            if (transition < 9 && pos >= starts[transition]) {
                peak = std::max(peak, pos - starts[transition]);
                transition++;
            }
            if (transition == 0 || transition == 2 || transition == 9)
                CHECK(!line->highlight);
            else
                CHECK(line->highlight && line->index == transition - 1);
        }
        CHECK(transition == 9 && peak < 34);
        std::cout << "Simulated markers=" << transition << " max delay ms=" << peak << "\n";
        return 0;
    }
    if (test == "PlaybackClock") {
        PlaybackClock clock;
        s.position = 4000;
        s.age = 100;
        CHECK(clock.update(s) == 4100);
        s.tick += 370;
        CHECK(clock.update(s) == 4470);
        s.tick += 50;
        s.playing = false;
        auto freeze = clock.update(s);
        s.tick += 2800;
        CHECK(clock.update(s) == freeze && freeze >= 4470);
        s.playing = true;
        CHECK(clock.update(s) == freeze);
        s.tick += 90;
        CHECK(clock.update(s) == freeze + 90);
        s.tick += 100;
        s.position = 110000;
        s.age = 0;
        s.relocate = true;
        CHECK(clock.update(s) == 110000);
        s.relocate = false;
        s.tick += 300;
        CHECK(clock.update(s) == 110300);
        s.tick += 800;
        s.position = 111000;
        CHECK(clock.update(s) >= 111000);
        s.tick += 4500;
        CHECK(clock.update(s) <= 113200);
        ++s.epoch;
        s.position = 0;
        CHECK(clock.update(s) == 0);
        s.tick += 550;
        CHECK(clock.update(s) == 550);
        s.tick += 500;
        s.position = 1000;
        CHECK(clock.update(s) >= 1000);
        s.tick += 100;
        s.position = 100;
        CHECK(clock.update(s) == 100);
        s.tick += 1450;
        CHECK(clock.update(s) == 1550);
        s.tick += 15;
        s.position = 1000;
        CHECK(clock.update(s) >= 1550); // A late coarse tick cannot rewind the cue.
        s.tick += 690;
        CHECK(clock.update(s) >= 1650 && clock.update(s) <= 1800);
        return 0;
    }
    if (test == "AppleTiming") {
        namespace fs = std::filesystem;
        auto dir = fs::absolute(L"timing-fixture-" + std::to_wstring(GetCurrentProcessId()));
        CHECK(fs::create_directory(dir));
        auto p = dir / L"syllable-lyrics[2].json", q = dir / L"ttmlLyrics[1].json";
        Frame f;
        f.epoch = s.epoch;
        f.mode = Mode::Timed;
        f.scroll = 100;
        f.rows = {{L"A"}, {L"B"}, {L""}, {L"Again"}, {L"Again"}, {L"Last"}};
        std::atomic_bool stop{};
        std::string xml =
            R"(<tt><head><p begin='1.00'>ignore</p></head><body dur='3:53.700'><div><p begin='1.001'>A</p><p begin='2.001'>B</p><p begin='193.2'>Again</p><p begin='200.123'>Again</p><p begin='3:26.123'><span>Last</span></p></div></body></tt>)";
        auto write = [&](fs::path path, std::string key, std::string text) {
            std::ofstream(path) << "{\"data\":[{\"attributes\":{\"" << key << "\":\"" << text
                                << "\"}}]}";
        };
        auto match = [&] { return matchAppleTiming(dir, f, s.duration, stop); };
        write(p, "ttmlLocalizations", xml);
        auto data = match();
        CHECK(data.size() == 5 && data[3].start == 200123);
        TailTimeline timeline;
        timeline.set(s.epoch, std::move(data), false);
        s.position = 206122;
        CHECK(timeline.update(f, s, {}).value().index == 4);
        ++s.position;
        CHECK(timeline.update(f, s, {}).value().index == 5);
        Sources pipeline(dir);
        s.playing = false;
        CHECK(pipeline.poll(s, false, {}, false, true));
        s.tick += 10000;
        pipeline.poll(s, false, {}, false, true);
        s.playing = true;
        s.tick += 1000;
        pipeline.poll(s, false, {}, false, true);
        pipeline.update(f, s, {}, false);
        CHECK(pipeline.status() == SourceState::Loading);
        for (int n = 0; n < 200 && pipeline.status() == SourceState::Loading; ++n) {
            Sleep(10);
            s.tick += 10;
            pipeline.poll(s, false, {}, false, true);
        }
        auto line = pipeline.update(f, s, {}, false);
        CHECK(line && line->index == 5 && pipeline.status() == SourceState::Apple);
        CHECK(pipeline.poll(s, false, {}, false, false));
        CHECK(!pipeline.update(f, s, {}, false));
        stop = true;
        CHECK(match().empty());
        stop = false;
        s.duration = 222000;
        CHECK(match().empty());
        s.duration = 233000;
        std::swap(f.rows[0], f.rows[1]);
        CHECK(match().empty());
        std::swap(f.rows[0], f.rows[1]);
        write(q, "ttml", xml);
        CHECK(match().size() == 5);
        xml.replace(xml.find("200.123"), 7, "201.123");
        write(q, "ttml", xml);
        CHECK(match().empty());
        fs::remove(p);
        CHECK(match().size() == 5);
        fs::remove(q);
        auto skip = dir / L"other.json";
        write(skip, "ttml", xml);
        CHECK(match().empty());
        fs::remove(skip);
        Preferences prefs;
        CHECK(!prefs.appleTiming);
        prefs.appleTiming = true;
        auto json = dir / L"prefs.json";
        CHECK(savePrefs(prefs, json));
        CHECK(loadPrefs(json).appleTiming);
        fs::remove(json);
        fs::remove(dir);
        return 0;
    }
    if (test == "TimeFiles") {
        auto apple = parseTtml(
            LR"(<tt><body dur="3:48.773"><div><p begin="42.319" end="47.950"><span>Native</span> time</p></div></body></tt>)");
        CHECK(apple.size() == 1 && apple.front().start == 42319 && apple.front().end == 47950);
        auto a = parseLrc(L"\ufeff[ar:artist]\n[00:03.21][00:05.500]甲\r\n[00:01.0]首\n[00:03.21]乙\n["
                          L"00:04.55]\n[offset:+100]\n[00:61]bad");
        CHECK(a.size() == 4 && a[0].start == 900 && a[1].start == 3110 && a[1].text == L"甲 / 乙");
        CHECK(a[2].text.empty() && a[3].start == 5400 && a[3].text == L"甲");
        CHECK(parseLrc(L"[ar:a]\nplain lyrics\n[00:03]").empty());
        CHECK(parseLrc(L"[00:05.10]last\n[offset:-260]")[0].start == 5360);
        auto b = parseTtml(
            LR"(<tt xmlns="http://www.w3.org/ns/ttml"><body><div><p begin="00:00:04.123" end="6s"><span>One</span> two &amp; three</p><p begin="1:01.20">四</p></div></body></tt>)");
        CHECK(b.size() == 2 && b[0].text == L"One two & three" && b[0].start == 4123 &&
              b[0].end == 6000 && b[1].start == 61200);
        CHECK(parseTtml(L"<!DOCTYPE x [<!ENTITY y 'no'>]><tt><p begin='1s'>&y;</p></tt>").empty());
        CHECK(parseTtml(L"<tt><p begin='2s'>x</p>").empty());
        TailTimeline local;
        local.set(7, std::move(b), true);
        Frame f;
        f.epoch = 7;
        s.position = 4122;
        CHECK(local.update(f, s, {}).value().primary == s.title);
        s.position = 4123;
        CHECK(local.update(f, s, {}).value().primary == L"One two & three");
        s.position = 6000;
        CHECK(!local.update(f, s, {}).value().highlight);
        s.position = 61200;
        CHECK(local.update(f, s, {}).value().primary == L"四");
        return 0;
    }
    if (test == "Alignment") {
        Frame f;
        f.epoch = s.epoch;
        f.scroll = 100;
        f.mode = Mode::Timed;
        Cues c;
        for (int i = 0; i < 12; ++i) {
            auto line = L"Verse " + std::to_wstring(i);
            f.rows.push_back({line});
            c.push_back({10000 * i, -1, line});
        }
        s.position = 100000;
        TailTimeline track;
        // A single earlier transcription change must not discard a verified ending.
        f.rows[5].text = L"Alternate";
        track.set(7, c, false);
        auto result = track.update(f, s, {});
        CHECK(result && result->index == 10);
        f.rows[5].text = c[5].text;
        // Reject a conflicting segment, recover when several later anchors agree.
        track.set(7, c, false);
        f.scroll = 80;
        for (int i = 0; i < 4; ++i) {
            s.position = i * 10000 + i * 900;
            track.update(f, s, i);
        }
        CHECK(track.mismatch());
        for (int i = 4; i < 9; ++i) {
            s.position = i * 10000 + 100;
            track.update(f, s, i);
        }
        CHECK(track.ready());
        f.scroll = 100;
        s.position = 100099;
        result = track.update(f, s, {});
        CHECK(result && result->index == 9);
        track.set(7, c, false, true);
        CHECK(!track.update(f, s, {})); // A search result alone is never enough.
        CHECK(!track.ready());
        f.scroll = 66;
        for (int i = 1; i <= 4; i++) {
            s.position = i * 10000 + 50;
            track.update(f, s, i);
        }
        CHECK(track.ready());
        f.scroll = 100;
        s.position = 100050;
        result = track.update(f, s, {});
        CHECK(result && result->index == 10);
        s.relocate = true;
        CHECK(!track.update(f, s, {}));
        s.relocate = false;
        // No independent anchors when the entire lyric is one repeated phrase.
        for (auto &line : c)
            line.text = L"la";
        for (auto &row : f.rows)
            row.text = L"la";
        track.set(7, c, false);
        CHECK(!track.update(f, s, {}));
        return 0;
    }
    if (test == "SongTail") {
        Frame f;
        f.mode = Mode::Timed;
        f.epoch = 7;
        f.scroll = 100;
        for (auto str :
             {L"Start", L"Second!", L"Third", L"Fourth", L"Long line", L"Repeat", L"Final", L"Repeat"})
            f.rows.push_back({str});
        auto cues = parseLrc(L"[00:01]start\n[00:05]second\n[00:09]third\n[00:13]fourth\n[02:53.04]long "
                             L"line\n[03:01.70]Repeat\n[03:20.31]Final\n[03:28]Repeat\n[03:30.2]");
        TailTimeline track;
        s.position = 195220;
        CHECK(!track.update(f, s, {}));
        track.set(7, cues, false);
        CHECK(track.update(f, s, {}).value().index == 5);
        s.position = 200309;
        CHECK(track.update(f, s, {}).value().index == 5);
        s.position = 200310;
        CHECK(track.update(f, s, {}).value().primary == L"Final");
        s.position = 210200;
        CHECK(!track.update(f, s, {}).value().highlight);
        s.relocate = true;
        s.position = 181699;
        CHECK(track.update(f, s, {}).value().index == 4);
        s.relocate = false;
        f.manual = true;
        CHECK(!track.update(f, s, {}));
        f.manual = false;
        f.epoch = 8;
        CHECK(!track.update(f, s, {}));
        f.epoch = 7;
        f.scroll = 50;
        for (int i = 0; i < 4; i++) {
            s.position = 1000 + 4000 * i + 450;
            CHECK(!track.update(f, s, i));
            s.position += 1200;
            CHECK(!track.update(f, s, i));
        }
        f.scroll = 100;
        s.position = 200759;
        CHECK(track.update(f, s, {}).value().index == 5);
        s.position++;
        CHECK(track.update(f, s, {}).value().index == 6);
        s.epoch++;
        CHECK(!track.update(f, s, {}));
        s.epoch--;
        track.set(7, cues, false);
        f.rows[6].text = L"Unrelated";
        CHECK(!track.update(f, s, {}));
        f.rows[6].text = L"Final";
        f.rows.erase(f.rows.begin() + 5);
        track.set(7, cues, false);
        CHECK(!track.update(f, s, {}));
        return 0;
    }
    if (test == "SourceValidation") {
        Preferences prefs;
        CHECK(!prefs.online);
        auto path = std::filesystem::path(L"sync-prefs-test.json");
        prefs.online = true;
        CHECK(savePrefs(prefs, path));
        CHECK(loadPrefs(path).online);
        std::filesystem::remove(path);
        std::wstring reply =
            LR"({"trackName":"Demo","artistName":"Test","albumName":"Studio","duration":233,"syncedLyrics":"[00:04.0]a\n[00:08]b"})";
        CHECK(parseReply(s, reply).size() == 2);
        auto alternatives = L"[{}, " + reply + L"]";
        CHECK(parseReply(s, alternatives).size() == 2);
        s.title = L"Another";
        CHECK(parseReply(s, alternatives).empty());
        s.title = L"Demo";
        s.duration = 240000;
        CHECK(parseReply(s, reply).empty());
        s.duration = 233000;
        s.title = L"Demo (Live)";
        CHECK(parseReply(s, reply).empty());
        s.title = L"Demo";
        s.album = L"Live";
        CHECK(parseReply(s, reply).empty());
        s.album = L"Studio";
        CHECK(parseReply(s, L"not json").empty());
        s.title = L"A & B/中";
        auto query = queryFor(s);
        CHECK(query.find(L"A%20%26%20B%2F%E4%B8%AD") != std::wstring::npos);
        CHECK(query.find(L"&duration=233") != std::wstring::npos);
        s.artist.clear();
        CHECK(queryFor(s).empty());
        return 0;
    }
    return 2;
}
