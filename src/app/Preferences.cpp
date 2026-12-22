#include "Preferences.h"
#include "Consent.h"
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Data.Json.h>
#include <cmath>
#include <stdexcept>
namespace lyrics {
using namespace winrt::Windows::Data::Json;
using Path = std::filesystem::path;
static void put(JsonObject const &o, const wchar_t *k, int n) {
    o.SetNamedValue(k, JsonValue::CreateNumberValue(n));
}
static int get(JsonObject const &o, const wchar_t *k, int low, int high) {
    double v = o.GetNamedNumber(k);
    if (!std::isfinite(v) || v < low || v > high || v != std::floor(v))
        throw std::runtime_error("invalid value");
    return static_cast<int>(v);
}
static const wchar_t *key(int i) { return i ? L"secondary" : L"primary"; }
std::wstring encode(const Theme &t) {
    JsonObject root;
    put(root, L"version", 1);
    put(root, L"motion", t.motion);
    put(root, L"gap", t.gap);
    put(root, L"minimum", t.minimum);
    put(root, L"cover", t.cover);
    put(root, L"style", int(t.style));
    put(root, L"alignment", int(t.alignment));
    put(root, L"lineCount", t.lineCount);
    put(root, L"glass", int(t.glass));
    put(root, L"albumGlow", t.albumGlow);
    for (int i = 0; i < 2; ++i) {
        const auto &l = t.lines[i];
        JsonObject o;
        o.SetNamedValue(L"font", JsonValue::CreateStringValue(l.font));
        put(o, L"size", l.size);
        put(o, L"weight", l.weight);
        put(o, L"spacing", l.spacing);
        put(o, L"color", l.color);
        put(o, L"paperColor", t.paper[i]);
        put(o, L"opacity", l.opacity);
        put(o, L"outline", l.outline);
        put(o, L"shadow", l.shadow);
        put(o, L"gradient", l.gradient);
        put(o, L"glow", l.glow);
        put(o, L"blend", l.blend);
        root.SetNamedValue(key(i), o);
    }
    return root.Stringify().c_str();
}
bool decode(const std::wstring &json, Theme &target) {
    try {
        Theme t;
        auto root = JsonObject::Parse(json);
        get(root, L"version", 1, 1);
        t.motion = get(root, L"motion", 0, 100);
        t.gap = get(root, L"gap", 0, 40);
        t.minimum = get(root, L"minimum", 9, 40);
        t.cover = get(root, L"cover", 0, 1) != 0;
        // v0.3.1 themes and preferences share the same envelope.
        if (root.HasKey(L"style"))
            t.style = Style(get(root, L"style", 0, int(Style::Paper)));
        if (root.HasKey(L"alignment"))
            t.alignment = Align(get(root, L"alignment", 0, int(Align::Right)));
        if (root.HasKey(L"lineCount"))
            t.lineCount = get(root, L"lineCount", 1, 3);
        if (root.HasKey(L"glass"))
            t.glass = Glass(get(root, L"glass", 0, 1));
        if (root.HasKey(L"albumGlow"))
            t.albumGlow = get(root, L"albumGlow", 0, 1) != 0;
        for (int i = 0; i < 2; ++i) {
            auto &l = t.lines[i];
            auto o = root.GetNamedObject(key(i));
            auto font = o.GetNamedString(L"font");
            if (font.empty() || font.size() >= LF_FACESIZE || wcslen(font.c_str()) != font.size())
                return false;
            l.font = font.c_str();
            l.size = get(o, L"size", 10, 90);
            l.weight = get(o, L"weight", 100, 900);
            l.spacing = get(o, L"spacing", -2, 15);
            l.color = get(o, L"color", 0, 0xffffff);
            if (o.HasKey(L"paperColor"))
                t.paper[i] = get(o, L"paperColor", 0, 0xffffff);
            l.opacity = get(o, L"opacity", 5, 100);
            l.outline = get(o, L"outline", 0, 6);
            l.shadow = get(o, L"shadow", 0, 12);
            l.gradient = get(o, L"gradient", 0, 0xffffff);
            l.glow = get(o, L"glow", 0, 12);
            l.blend = get(o, L"blend", 0, 1) != 0;
        }
        target = t;
        return true;
    } catch (...) {
        return false;
    }
}
static std::wstring readJson(const Path &p) {
    std::ifstream f(p, std::ios::binary | std::ios::ate);
    if (!f || f.tellg() <= 0 || f.tellg() > 65536)
        return {};
    std::string s(size_t(f.tellg()), '\0');
    f.seekg(0);
    if (!f.read(s.data(), s.size()))
        return {};
    if (s.starts_with("\xef\xbb\xbf"))
        s.erase(0, 3);
    if (s.find('\0') != std::string::npos)
        return {};
    return winrt::to_hstring(s).c_str();
}
static bool writeJson(const Path &p, const std::wstring &data) {
    try {
        if (p.empty())
            return false;
        if (!p.parent_path().empty())
            std::filesystem::create_directories(p.parent_path());
        Path tmp = p;
        tmp += L".tmp." + std::to_wstring(GetCurrentProcessId());
        std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
        f << winrt::to_string(data);
        f.close();
        if (f && MoveFileEx(tmp.c_str(), p.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
            return true;
        DeleteFile(tmp.c_str());
        return false;
    } catch (...) {
        return false;
    }
}
bool exportTheme(const Theme &t, const Path &p) { return writeJson(p, encode(t)); }
bool importTheme(Theme &t, const Path &p) {
    try {
        return decode(readJson(p), t);
    } catch (...) {
        return false;
    }
}
static Path pathOf(Path p) {
    if (!p.empty())
        return p;
    auto q = consentPath();
    return q.empty() ? Path{} : q.parent_path() / L"preferences.json";
}
bool savePrefs(const Preferences &p, Path path) {
    try {
        JsonObject o;
        put(o, L"version", 1);
        o.SetNamedValue(L"theme", JsonObject::Parse(encode(p.theme)));
        put(o, L"left", p.left);
        put(o, L"top", p.top);
        put(o, L"width", p.width);
        put(o, L"height", p.height);
        put(o, L"permission", p.permission);
        put(o, L"delay", p.delay);
        put(o, L"hoverMs", p.hoverMs);
        put(o, L"scheme", int(p.scheme));
        put(o, L"language", int(p.language));
        put(o, L"albumAccent", p.albumAccent);
        put(o, L"placed", p.placed);
        put(o, L"locked", p.locked);
        put(o, L"translate", p.translate);
        put(o, L"onlineLRCLIB", p.online);
        put(o, L"appleTiming", p.appleTiming);
        return writeJson(pathOf(path), o.Stringify().c_str());
    } catch (...) {
        return false;
    }
}
Preferences loadPrefs(Path path) {
    try {
        auto o = JsonObject::Parse(readJson(pathOf(path)));
        get(o, L"version", 1, 1);
        Preferences p;
        p.left = get(o, L"left", -100000, 100000);
        p.top = get(o, L"top", -100000, 100000);
        p.width = get(o, L"width", 100, 16000);
        p.height = get(o, L"height", 60, 4000);
        p.permission = get(o, L"permission", -1, 1);
        p.delay = get(o, L"delay", -3000, 3000);
        // A missing or invalid optional field must not discard older preferences.
        const double ms = o.GetNamedNumber(L"hoverMs", ToolbarHover::defaultMs);
        if (ms >= ToolbarHover::minMs && ms <= ToolbarHover::maxMs && std::fmod(ms, 100.0) == 0)
            p.hoverMs = static_cast<int>(ms);
        const double scheme = o.GetNamedNumber(L"scheme", 0);
        if (scheme == 1 || scheme == 2)
            p.scheme = Scheme(int(scheme));
        p.language = o.GetNamedNumber(L"language", 0) == 1 ? Language::English : Language::Chinese;
        p.albumAccent = o.GetNamedNumber(L"albumAccent", 0) == 1;
        p.placed = get(o, L"placed", 0, 1) != 0;
        p.locked = get(o, L"locked", 0, 1) != 0;
        p.translate = get(o, L"translate", 0, 1) != 0;
        p.online = o.GetNamedNumber(L"onlineLRCLIB", 0) == 1;
        p.appleTiming = o.GetNamedNumber(L"appleTiming", 0) == 1;
        decode(o.GetNamedObject(L"theme").Stringify().c_str(), p.theme);
        return p;
    } catch (...) {
        Preferences p;
        if (path.empty())
            p.permission = readConsent();
        return p;
    }
}
} // namespace lyrics
