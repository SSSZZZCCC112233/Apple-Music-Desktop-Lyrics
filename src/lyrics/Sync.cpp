#include "Sync.h"
#include "Guard.h"
#include <algorithm>
#include <cwctype>
#include <shlwapi.h>
#include <xmllite.h>
#include <winrt/base.h>
namespace lyrics {
int64_t PlaybackClock::update(const Snapshot &s) {
    const auto age = s.age >= 0 && s.age <= 1200 && s.playing ? s.age : 0;
    auto sample = std::max<int64_t>(0, s.position);
    // A slightly older precise publication can arrive after a newer one.
    // Keep the high-water mark, except for a seek or a change of track.
    if (s.active && playing && s.playing && s.epoch == epoch && !s.relocate &&
        s.tick >= tick && sample < raw && raw - sample <= 120 && sample > 0)
        sample = raw;
    const auto elapsed = static_cast<int64_t>(s.tick - tick);
    const bool jump = s.relocate || epoch != s.epoch || !s.active || s.tick < tick || sample < raw ||
                      sample > raw + elapsed + 2200;
    if (jump) {
        value = sample + age;
        hold = 0;
    } else if (!playing) {
        hold = 0;
        if (sample != raw)
            value = sample + age;
    } else {
        const auto before = value;
        const auto wait = std::min(hold, elapsed);
        hold -= wait;
        value += elapsed - wait;
        if (sample != raw) {
            // Whole-second readings are not fresh timestamps on every poll.
            // Keep the monotonic phase through small fluctuations, reset on discontinuities.
            const auto reported = sample + age;
            if (sample % 1000 == 0 && raw % 1000 == 0 &&
                value >= reported && value < reported + 1000) {
                // A whole-second update can refer to any instant in this second.
                // Keep the phase through a late publication instead of pausing
                // interpolation for the apparent fractional-second difference.
                hold = 0;
            } else if (sample % 1000 != 0 && std::abs(reported - value) <= 120) {
                // Smooth precision jitter without reversing a line already shown.
                const auto limit = std::min<int64_t>(12, elapsed / 3);
                value += std::clamp(reported - value, -limit, limit);
                value = std::max(before, value);
                hold = 0;
            } else if (std::abs(reported - value) > 350 || sample % 1000 != 0) {
                // A delayed publish can lag a rendered line. Let the raw clock catch up.
                hold = std::max<int64_t>(0, before - reported);
                value = std::max(before, reported);
            } else
                value = std::max(value, sample);
        }
        value = std::min(value, sample + 2200);
    }
    epoch = s.epoch;
    raw = sample;
    tick = s.tick;
    playing = s.playing;
    if (s.duration > 0)
        value = std::min(value, s.duration);
    return value;
}

using Str = std::wstring_view;
static Str trim(Str s) {
    while (!s.empty() && (iswspace(s.front()) || s.front() == 0xfeff))
        s.remove_prefix(1);
    while (!s.empty() && iswspace(s.back()))
        s.remove_suffix(1);
    return s;
}
bool lyricBreak(Str s) {
    return s.find_first_not_of(L" \t\r\n　.…。·•⋯♪♫♬♩🎵🎶") == Str::npos;
}
std::wstring normal(Str s) {
    std::wstring out;
    for (wchar_t ch : s) {
        WORD type{};
        GetStringTypeW(CT_CTYPE1, &ch, 1, &type);
        if (!(type & (C1_PUNCT | C1_SPACE | C1_CNTRL)) && ch != 0xfeff)
            out += towlower(ch);
    }
    return out;
}
static int number(Str s) {
    if (s.empty() || s.size() > 7)
        return -1;
    int value = 0;
    for (auto c : s) {
        if (c < L'0' || c > L'9')
            return -1;
        value = value * 10 + c - L'0';
    }
    return value;
}
static int64_t timestamp(Str s, bool xml = false) {
    if (s.size() > 23)
        return -1;
    bool seconds = xml && (s.ends_with(L"s") || s.find(L':') == Str::npos);
    if (seconds && s.ends_with(L"s")) {
        s.remove_suffix(1);
        if (s.ends_with(L"m"))
            return number(s.substr(0, s.size() - 1));
    }
    int ms = 0, h = 0, m = 0;
    if (auto dot = s.find(L'.'); dot != Str::npos) {
        auto part = s.substr(dot + 1);
        if (part.empty() || part.size() > 7)
            return -1;
        ms = number(part.substr(0, 3));
        if (ms < 0)
            return -1;
        if (part.size() == 1)
            ms *= 100;
        if (part.size() == 2)
            ms *= 10;
        s = s.substr(0, dot);
    }
    if (!seconds) {
        auto sep = s.find(L':');
        if (sep == Str::npos)
            return -1;
        m = number(s.substr(0, sep));
        s.remove_prefix(sep + 1);
        if (xml && (sep = s.find(L':')) != Str::npos) {
            h = m;
            m = number(s.substr(0, sep));
            s.remove_prefix(sep + 1);
            if (m >= 60)
                return -1;
        }
    }
    int sec = number(s);
    if (sec < 0 || (!seconds && sec >= 60) || m < 0 || h < 0 || m > 1440 || h > 24 || sec > 86400)
        return -1;
    return ((h * 60LL + m) * 60 + sec) * 1000 + ms;
}
static Cues finish(Cues cues, int offset = 0) {
    if (cues.empty() || cues.size() > 4096)
        return {};
    std::stable_sort(cues.begin(), cues.end(), [](auto &a, auto &b) { return a.start < b.start; });
    Cues out;
    bool words = false;
    for (auto &c : cues) {
        c.start = std::max<int64_t>(0, c.start - offset);
        if (c.text.size() > 4096)
            return {};
        words |= !c.text.empty();
        if (out.empty() || c.start != out.back().start)
            out.push_back(std::move(c));
        else if (!c.text.empty()) {
            auto &prev = out.back();
            if (!prev.text.empty())
                prev.text += L" / ";
            prev.text += c.text;
            if (prev.text.size() > 4096)
                return {};
            prev.end = std::max(prev.end, c.end);
        }
    }
    if (!words)
        return {};
    return out;
}
Cues parseLrc(const std::wstring &text) {
    Str data(text);
    Cues cues;
    int offset = 0;
    size_t copied = 0;
    while (!data.empty()) {
        auto nl = data.find(L'\n');
        auto line = trim(data.substr(0, nl));
        data.remove_prefix(nl == Str::npos ? data.size() : nl + 1);
        size_t first = cues.size();
        while (line.starts_with(L"[")) {
            auto end = line.find(L']');
            if (end == Str::npos)
                break;
            auto tag = line.substr(1, end - 1);
            if (tag.starts_with(L"offset:")) {
                auto n = trim(tag.substr(7));
                bool minus = n.starts_with(L"-");
                if (minus || n.starts_with(L"+"))
                    n.remove_prefix(1);
                int v = number(n);
                if (v >= 0)
                    offset = minus ? -v : v;
            } else {
                auto t = timestamp(tag);
                if (t < 0)
                    break;
                if (cues.size() >= 4096)
                    return {};
                cues.push_back({t});
            }
            line = trim(line.substr(end + 1));
        }
        copied += (cues.size() - first) * line.size();
        if (copied > 524288)
            return {};
        for (auto i = first; i < cues.size(); i++)
            cues[i].text = line;
    }
    return finish(std::move(cues), offset);
}
Cues parseTtml(const std::wstring &xml, int64_t *duration, bool leadOnly) {
    if (duration)
        *duration = -1;
    if (xml.empty() || xml.size() > 524288)
        return {};
    try {
        auto bytes = winrt::to_string(xml);
        winrt::com_ptr<IStream> stream;
        stream.attach(SHCreateMemStream(reinterpret_cast<const BYTE *>(bytes.data()),
                                        static_cast<UINT>(bytes.size())));
        if (!stream)
            return {};
        winrt::com_ptr<IXmlReader> reader;
        winrt::check_hresult(CreateXmlReader(__uuidof(IXmlReader), reader.put_void(), nullptr));
        winrt::check_hresult(
            reader->SetProperty(XmlReaderProperty_DtdProcessing, DtdProcessing_Prohibit));
        winrt::check_hresult(reader->SetProperty(XmlReaderProperty_MaxElementDepth, 48));
        winrt::check_hresult(reader->SetInput(stream.get()));
        auto value = [&]() {
            const wchar_t *v{};
            UINT n{};
            winrt::check_hresult(reader->GetValue(&v, &n));
            return Str(v, n);
        };
        auto attr = [&](const wchar_t *key) -> int64_t {
            if (reader->MoveToAttributeByName(key, nullptr) != S_OK)
                return -1;
            auto t = timestamp(value(), true);
            reader->MoveToElement();
            return t;
        };
        auto auxiliary = [&]() {
            if (reader->MoveToAttributeByName(L"role", L"http://www.w3.org/ns/ttml#metadata") != S_OK &&
                reader->MoveToAttributeByName(L"role", nullptr) != S_OK)
                return false;
            auto roles = trim(value());
            bool omit = false;
            while (!roles.empty()) {
                auto sep = roles.find_first_of(L" \r\n\t");
                auto role = roles.substr(0, sep);
                if (role == L"x-bg" || role == L"x-translation" || role == L"x-roman" ||
                    role == L"x-romanization") {
                    omit = true;
                    break;
                }
                if (sep == Str::npos)
                    break;
                roles = trim(roles.substr(sep + 1));
            }
            reader->MoveToElement();
            return omit;
        };
        XmlNodeType node{};
        HRESULT hr;
        Cues out;
        Cue current;
        bool inLine = false, body = false, metadata = false;
        int skip = 0;
        int64_t correction = 0;
        while ((hr = reader->Read(&node)) == S_OK) {
            if (skip) {
                if (node == XmlNodeType_Element && !reader->IsEmptyElement())
                    ++skip;
                else if (node == XmlNodeType_EndElement)
                    --skip;
                continue;
            }
            if (node == XmlNodeType_Element || node == XmlNodeType_EndElement) {
                const wchar_t *name{};
                winrt::check_hresult(reader->GetLocalName(&name, nullptr));
                if (!body && Str(name) == L"iTunesMetadata") {
                    metadata = node == XmlNodeType_Element && !reader->IsEmptyElement();
                    continue;
                }
                if (metadata && node == XmlNodeType_Element && Str(name) == L"audio" &&
                    reader->MoveToAttributeByName(L"lyricOffset", nullptr) == S_OK) {
                    auto offset = trim(value());
                    const bool negative = offset.starts_with(L"-");
                    if (negative || offset.starts_with(L"+"))
                        offset.remove_prefix(1);
                    auto ms = timestamp(offset, true);
                    if (ms >= 0 && ms <= 10000)
                        correction = negative ? -ms : ms;
                    reader->MoveToElement();
                    continue;
                }
                if (Str(name) == L"body") {
                    body = node == XmlNodeType_Element;
                    if (duration && body)
                        *duration = attr(L"dur");
                    continue;
                }
                if (duration && !body)
                    continue;
                const bool paragraph = Str(name) == L"p";
                const bool lineBreak = Str(name) == L"br";
                if (leadOnly && node == XmlNodeType_Element &&
                    (paragraph || Str(name) == L"span") && auxiliary()) {
                    if (!reader->IsEmptyElement())
                        skip = 1;
                    continue;
                }
                if (paragraph) {
                    if (node == XmlNodeType_Element) {
                        if (inLine)
                            return {};
                        current = {attr(L"begin"), attr(L"end"), {}};
                        inLine = !reader->IsEmptyElement();
                    } else if (inLine) {
                        inLine = false;
                        current.text = trim(current.text);
                        if (current.start >= 0 && (current.end < 0 || current.end > current.start))
                            out.push_back(std::move(current));
                        if (out.size() > 4096)
                            return {};
                    }
                } else if (inLine && node == XmlNodeType_Element && lineBreak)
                    current.text += L" ";
            } else if (inLine && (node == XmlNodeType_Text || node == XmlNodeType_CDATA ||
                                  node == XmlNodeType_Whitespace)) {
                current.text += value();
                if (current.text.size() > 4096)
                    return {};
            }
        }
        if (hr != S_FALSE || inLine || skip)
            return {};
        // lyricOffset is a signed shift of every cue, not of the media clock.
        if (correction) {
            for (auto &cue : out) {
                cue.start = std::max<int64_t>(0, cue.start + correction);
                if (cue.end >= 0)
                    cue.end = std::max<int64_t>(0, cue.end + correction);
            }
        }
        return finish(std::move(out));
    } catch (...) {
        return {};
    }
}

void TailTimeline::set(uint64_t id, Cues lines, bool verified, bool requireAnchors) {

    *this = {};
    epoch = id;
    // An empty LRC marker ends the preceding phrase. Keep the actual text so
    // an outro, including one with several empty markers, can still show it.
    cues.reserve(lines.size());
    for (auto &line : lines) {
        if (!lyricBreak(line.text))
            cues.push_back(std::move(line));
        else if (!cues.empty() && (cues.back().end < 0 || line.start < cues.back().end))
            cues.back().end = line.start;
    }
    local = verified;
    strict = requireAnchors;
}
void TailTimeline::bind(const Frame &f) {
    matched = false;
    last = -1;
    samples.clear();
    offset = 0;
    rejected = false;
    toTime.assign(f.rows.size(), -1);
    std::vector<int> toNative(cues.size(), -1);
    // Work back from the last line. Preserve the order of repeated choruses,
    // tolerate isolated omissions earlier, and never invent a missing mapping.
    struct LineKey {
        int index;
        std::wstring text;
    };
    std::vector<LineKey> native, times;
    for (int i = 0; i < int(f.rows.size()); ++i) {
        if (lyricBreak(f.rows[i].text))
            continue;
        auto key = normal(f.rows[i].text);
        if (!key.empty())
            native.push_back({i, std::move(key)});
    }
    for (int j = 0; j < int(cues.size()); ++j) {
        auto key = normal(cues[j].text);
        if (!key.empty())
            times.push_back({j, std::move(key)});
    }
    int hits = 0;
    std::vector<std::wstring_view> distinct;
    int i = int(native.size()) - 1, j = int(times.size()) - 1;
    while (i >= 0 && j >= 0) {
        if (native[i].text != times[j].text) {
            if (hits < 3)
                break;
            bool extraNative = i > 0 && native[i - 1].text == times[j].text;
            bool extraTime = j > 0 && native[i].text == times[j - 1].text;
            if (extraNative == extraTime) {
                --i;
                --j;
            } else if (extraNative)
                --i;
            else
                --j;
            continue;
        }
        if (distinct.size() < 3 &&
            std::find(distinct.begin(), distinct.end(), native[i].text) == distinct.end())
            distinct.push_back(native[i].text);
        toNative[times[j].index] = native[i].index;
        toTime[native[i].index] = times[j].index;
        ++hits;
        --i;
        --j;
    }
    matched = distinct.size() >= 3 && hits >= (strict ? 8 : 3) &&
              hits * 10 >= int(std::max(native.size(), times.size())) * (strict ? 9 : 7);
    if (matched) {
        complete = std::find(toNative.begin(), toNative.end(), -1) == toNative.end();
        for (size_t n = 0; n < cues.size(); ++n) {
            auto &cue = cues[n];
            cue.row = toNative[n];
            if (cue.row >= 0) {
                cue.text = f.rows[cue.row].text;
                cue.translation = f.rows[cue.row].translation;
            }
        }
    }
}
void TailTimeline::observe(int index, int64_t position) {
    if (last == index)
        return;
    auto old = last;
    last = index;
    if (old < 0 || index != old + 1 || toTime[index] < 0)
        return;
    const auto error = position - cues[toTime[index]].start;
    samples.push_back(error);
    if (samples.size() > 5)
        samples.erase(samples.begin());
    if (samples.size() < 3)
        return;
    auto sorted = samples;
    std::sort(sorted.begin(), sorted.end());
    auto center = sorted[sorted.size() / 2];
    int good = 0;
    for (auto v : samples)
        if (std::abs(v - center) <= 300)
            good++;
    if (std::abs(center) > 2000 || good < 3) {
        rejected = true;
        return;
    }
    rejected = false;
    offset = center;
}
// Only spend panel reads close to a potential transition. A long intro or
// instrumental break should not exhaust the observation budget.
bool TailTimeline::needsAnchor(const Snapshot &s) const {
    if (!calibrating(s.tick) || !s.playing || s.relocate || s.epoch != epoch)
        return false;
    auto it = std::lower_bound(cues.begin(), cues.end(), s.position - 600,
                               [](const Cue &cue, int64_t t) { return cue.start < t; });
    return it != cues.end() && it->start <= s.position + 2200;
}
// A validated Apple document gives the line times, but a whole-second media
// clock can start between ticks. Only correct a consistent phase difference.
void TailTimeline::calibrate(const Frame &f, const Snapshot &s, std::optional<size_t> row) {
    // Losing the accessibility tree during a window transition is temporary.
    // Preserve good samples, but do not count an unseen jump as a new anchor.
    if (f.manual || !s.playing || s.relocate) {
        last = -1;
        return;
    }
    if (f.mode != Mode::Timed) {
        if (panelTick && s.tick - panelTick > 500)
            last = -1;
        return;
    }
    panelTick = s.tick;
    // Scroll can briefly report the bottom during initial positioning.
    if (!canBridge(f)) {
        last = -1;
        return;
    }
    if (!row || *row >= f.rows.size() || int(*row) == last)
        return;
    const int previous = last;
    last = int(*row);
    if (previous < 0 || last != previous + 1)
        return;
    auto it = std::lower_bound(cues.begin(), cues.end(), s.position - 1200,
                               [](const Cue &cue, int64_t t) { return cue.start < t; });
    for (; it != cues.end() && it->start <= s.position + 1200; ++it) {
        if (it->row != last || it->text != f.rows[*row].text || it == cues.begin() ||
            (it - 1)->row != previous || (it - 1)->text != f.rows[previous].text)
            continue;
        // Follow a confirmed adjacent transition without shifting any later
        // cue. The panel may scroll on before three useful anchors exist.
        if ((it - 1)->start <= s.position && s.position < it->start)
            confirmedStart = it->start;
        samples.push_back(s.position - it->start);
        if (samples.size() < 3)
            return;
        auto sorted = samples;
        std::sort(sorted.begin(), sorted.end());
        if (sorted.size() == 4)
            calibrationUntil = 0;
        for (size_t i = 2; i < sorted.size(); ++i) {
            if (sorted[i] - sorted[i - 2] > 180)
                continue;
            calibrationUntil = 0;
            const auto center = sorted[i - 1];
            if (std::abs(center) >= 180) {
                phase = center;
                // A positive correction must not roll the visible line back.
                phaseFloor = s.position;
            }
            return;
        }
        return;
    }
}
std::optional<View> TailTimeline::update(const Frame &f, const Snapshot &s,
                                         std::optional<size_t> observed, bool translate, int delayMs) {
    nextMs = -1;
    if (cues.empty() || s.epoch != epoch || f.epoch != epoch || !s.active)
        return {};
    if (s.relocate || f.manual) {
        last = -1;
        if (s.relocate) {
            phase = 0;
            phaseFloor = -1;
            confirmedStart = -1;
            if (appleClock)
                startCalibration(s.tick);
        }
        // Seeking invalidates the previous transition, not a verified song offset.
        if (!ready()) {
            samples.clear();
            offset = 0;
        }
    }
    if (calibrating(s.tick)) {
        if (needsAnchor(s))
            ++anchorReads;
        calibrate(f, s, observed);
    }
    if (!local) {
        if (f.manual && !ready())
            return {};
        const bool haveRows = f.mode == Mode::Timed && !f.rows.empty();
        if (!matched && haveRows && (toTime.size() != f.rows.size() || checkedAt <= s.tick)) {
            const size_t key = fingerprint(f);
            if (toTime.size() != f.rows.size() || signature != key) {
                signature = key;
                bind(f);
            }
            checkedAt = s.tick + 1200;
        }
        // A validated snapshot belongs to this track, even if the panel later
        // stops scrolling or its accessibility tree disappears completely.
        if (matched && haveRows && observed && canBridge(f) && s.playing && !s.relocate &&
            *observed < toTime.size() && int(*observed) != last && fingerprint(f) == signature)
            observe(int(*observed), s.position);
        if (!ready())
            return {};
    }
    // Keep the user adjustment out of the observed per-track offset.
    auto pos = std::max(phaseFloor, s.position - phase) - offset - delayMs;
    if (!delayMs)
        pos = std::max(pos, confirmedStart);
    auto it = std::upper_bound(cues.begin(), cues.end(), pos,
                               [](auto t, const Cue &c) { return t < c.start; });
    if (it != cues.end())
        nextMs = it->start - pos;
    if (it == cues.begin())
        return View{s.title, s.artist};
    --it;
    const int index = int(it - cues.begin());
    const auto next = it + 1;
    const bool ended = it->end >= 0 && pos >= it->end;
    if (it->end > pos && it->end >= 0 && (nextMs < 0 || it->end - pos < nextMs))
        nextMs = it->end - pos;
    // A short breath should not flash the song title. A longer instrumental
    // previews the upcoming line. Keep the final phrase dimmed until track change.
    if (!local && it->row < 0)
        return {};
    if (ended && next != cues.end() && next->start - it->end >= 4000 && (local || next->row >= 0))
        return View{L"•  •  •", next->text};
    auto second = translate ? it->translation : L"";
    if (second.empty() && next != cues.end() && (local || next->row >= 0))
        second = next->text;
    const bool hasPrevious = index > 0 && (local || (it - 1)->row >= 0);
    return View{it->text, std::move(second), !ended, false, it->row < 0 ? index : it->row,
                hasPrevious ? (it - 1)->text : std::wstring{}};
}
} // namespace lyrics
