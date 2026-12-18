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
    const int64_t sample = std::max<int64_t>(0, s.position);
    const auto elapsed = static_cast<int64_t>(s.tick - tick);
    const bool jump = s.relocate || epoch != s.epoch || !s.active || s.tick < tick || sample < raw ||
                      sample > raw + elapsed + 2200;
    if (jump) {
        value = sample + age;
        hold = 0;
    } else if (!playing) {
        hold = 0;
        if (sample != raw)
            value = sample;
    } else {
        const auto before = value;
        const auto wait = std::min(hold, elapsed);
        hold -= wait;
        value += elapsed - wait;
        if (sample != raw) {
            // Whole-second readings are not fresh timestamps on every poll.
            // Keep the monotonic phase through small fluctuations, reset on discontinuities.
            const auto reported = sample + age;
            if (std::abs(reported - value) > 350 || sample % 1000 != 0) {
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
Cues parseTtml(const std::wstring &xml, int64_t *duration) {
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
        XmlNodeType node{};
        HRESULT hr;
        Cues out;
        Cue current;
        bool inLine = false, body = false;
        while ((hr = reader->Read(&node)) == S_OK) {
            if (node == XmlNodeType_Element || node == XmlNodeType_EndElement) {
                const wchar_t *name{};
                winrt::check_hresult(reader->GetLocalName(&name, nullptr));
                if (Str(name) == L"body") {
                    body = node == XmlNodeType_Element;
                    if (duration && body)
                        *duration = attr(L"dur");
                    continue;
                }
                if (duration && !body)
                    continue;
                if (Str(name) == L"p") {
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
                } else if (inLine && node == XmlNodeType_Element && Str(name) == L"br")
                    current.text += L" ";
            } else if (inLine && (node == XmlNodeType_Text || node == XmlNodeType_CDATA ||
                                  node == XmlNodeType_Whitespace)) {
                current.text += value();
                if (current.text.size() > 4096)
                    return {};
            }
        }
        if (hr != S_FALSE || inLine)
            return {};
        return finish(std::move(out));
    } catch (...) {
        return {};
    }
}

void TailTimeline::set(uint64_t id, Cues lines, bool localFile, bool requireAnchors) {

    *this = {};
    epoch = id;
    cues = std::move(lines);
    local = localFile;
    strict = requireAnchors;
}
void TailTimeline::bind(const Frame &f) {
    matched = false;
    last = -1;
    samples.clear();
    offset = 0;
    rejected = false;
    toTime.assign(f.rows.size(), -1);
    toNative.assign(cues.size(), -1);
    // Work back from the last line. Preserve the order of repeated choruses,
    // tolerate isolated omissions earlier, and never invent a missing mapping.
    struct LineKey {
        int index;
        std::wstring text;
    };
    std::vector<LineKey> native, times;
    for (int i = 0; i < int(f.rows.size()); ++i) {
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
std::optional<View> TailTimeline::update(const Frame &f, const Snapshot &s,
                                         std::optional<size_t> observed, bool translate) {
    if (cues.empty() || s.epoch != epoch || f.epoch != epoch || !s.active)
        return {};
    if (s.relocate || f.manual) {
        last = -1;
        samples.clear();
        offset = 0;
        rejected = false;
    }
    if (f.manual)
        return {};
    if (!local) {
        if (f.mode != Mode::Timed || f.rows.empty() || f.scroll < 0)
            return {};
        const bool tail = f.scroll >= 99.99;
        if (toTime.size() != f.rows.size() || checkedAt <= s.tick || (tail && !wasTail)) {
            const size_t key = fingerprint(f);
            if (toTime.size() != f.rows.size() || signature != key) {
                signature = key;
                bind(f);
            }
            checkedAt = s.tick + 1200;
        }
        wasTail = tail;
        if (!matched || (tail && !ready()))
            return {};
        if (!tail) {
            if (observed && *observed < f.rows.size() && s.playing && !s.relocate)
                observe(int(*observed), s.position);
            return {};
        }
    }
    auto pos = s.position - offset;
    auto it = std::upper_bound(cues.begin(), cues.end(), pos,
                               [](auto t, const Cue &c) { return t < c.start; });
    if (it == cues.begin())
        return View{s.title, s.artist};
    --it;
    if (it->text.empty() || (it->end >= 0 && pos >= it->end))
        return View{s.title, s.artist};
    const int index = int(it - cues.begin());
    if (!local) {
        if (toNative[index] < 0)
            return {};
        return compose(f, size_t(toNative[index]), translate);
    }
    View v{it->text, L"", true, false, index};
    for (++it; it != cues.end(); ++it)
        if (!it->text.empty()) {
            v.secondary = it->text;
            break;
        }
    return v;
}
} // namespace lyrics
