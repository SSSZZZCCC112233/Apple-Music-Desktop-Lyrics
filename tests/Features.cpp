#include "overlay/ToolbarHover.h"
#include "lyrics/Reader.h"
#include "app/Preferences.h"
#include "app/Lifecycle.h"
#include <winrt/base.h>
#include <iostream>
#include <fstream>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Data.Json.h>
using namespace lyrics;
#define VERIFY(t)                                                                                       \
    if (!(t)) {                                                                                         \
        std::cerr << __LINE__ << " " << #t << "\n";                                                     \
        return 1;                                                                                       \
    }
int main(int argc, char **argv) {
    winrt::init_apartment();
    std::string test = argc > 1 ? argv[1] : "";
    if (test == "WindowRecovery") {
        auto r = fit({5000, 100, 5800, 250}, {-1280, 0, 0, 900}, 96);
        VERIFY(r.left >= -1280 && r.right <= 0 && r.bottom <= 900);
        VERIFY(visible(true, false, 4999) && !visible(true, false, 5000) && !visible(true, true, 0));
        VERIFY(layerStyle(true) & WS_EX_TRANSPARENT);
        VERIFY(!(layerStyle(false) & WS_EX_TRANSPARENT));
        VERIFY(!lockAllowed(true, false, false) && lockAllowed(true, true, false) &&
               lockAllowed(true, false, true));
        VERIFY(sizeAt(890, 144) == 1335);
        Absence absence;
        VERIFY(!absence.expired(false, 1000) && !absence.expired(false, 5400));
        VERIFY(absence.expired(false, 5600) && !absence.expired(true, 5610));
        Preferences p;
        p.locked = true;
        p.width = 777;
        p.permission = 1;
        VERIFY(savePrefs(p, L"preferences.test.json"));
        auto q = loadPrefs(L"preferences.test.json");
        VERIFY(q.locked && q.width == 777 && q.permission == 1);
    } else if (test == "HoverPreference") {
        Preferences p;
        VERIFY(p.hoverMs == 2000);
        p.width = 777;
        p.locked = true;
        p.hoverMs = 3700;
        const auto path = L"hover.test.json";
        VERIFY(savePrefs(p, path));
        auto q = loadPrefs(path);
        VERIFY(q.hoverMs == 3700 && q.width == 777 && q.locked);
        ToolbarHover bar;
        VERIFY(!bar.update({2, 2}, 0, q.hoverMs, true));
        VERIFY(!bar.update({2, 2}, 3699, q.hoverMs, true));
        VERIFY(bar.update({2, 2}, 3700, q.hoverMs, true));
        VERIFY(encode(p.theme).find(L"hoverMs") == std::wstring::npos);
        using namespace winrt::Windows::Data::Json;
        std::ifstream in(path);
        std::string body;
        std::getline(in, body);
        in.close();
        auto json = JsonObject::Parse(winrt::to_hstring(body));
        json.Remove(L"hoverMs");
        std::ofstream(path) << winrt::to_string(json.Stringify());
        q = loadPrefs(path);
        VERIFY(q.hoverMs == 2000 && q.locked && q.width == 777);
        json.SetNamedValue(L"hoverMs", JsonValue::CreateNumberValue(-50));
        std::ofstream(path) << winrt::to_string(json.Stringify());
        q = loadPrefs(path);
        VERIFY(q.hoverMs == 2000 && q.locked && q.width == 777);
    } else if (test == "Toolbar") {
        ToolbarHover bar;
        VERIFY(bar.passThrough(false));
        VERIFY(!bar.update({15, 15}, 0, 2000, true));
        VERIFY(!bar.update({30, 15}, 1900, 2000, true));
        VERIFY(!bar.update({30, 15}, 3899, 2000, true));
        VERIFY(bar.passThrough(false));
        VERIFY(bar.update({30, 15}, 3900, 2000, true));
        VERIFY(!bar.passThrough(false) && bar.passThrough(true));
        VERIFY(bar.update({120, 15}, 3910, 2000, true));
        VERIFY(bar.canClick(1.f));
        VERIFY(!bar.update({120, 15}, 3920, 2000, false));
        VERIFY(!bar.canClick(1.f) && bar.passThrough(false));
        VERIFY(!bar.update({120, 15}, 5000, 100, true, true));
        VERIFY(!bar.update({120, 15}, 7000, 100, true, true));
        VERIFY(!bar.update({120, 15}, 7100, 100, true));
        VERIFY(bar.update({120, 15}, 7200, 100, true));
        bar.leave();
        VERIFY(!bar.update({20, 2}, 0, 10000, true));
        VERIFY(!bar.update({20, 2}, 9999, 10000, true));
        VERIFY(bar.update({20, 2}, 10000, 10000, true));
        VERIFY(validScrubber(0, 240, 240000, false));
        VERIFY(!validScrubber(0, 240, 240000, true));
        VERIFY(!validScrubber(0, 200, 240000, false));
        VERIFY(!validScrubber(20, 10, 240000, false));
        VERIFY(!canSeek(0, true) && !canSeek(300, false) && canSeek(300, true));
        VERIFY(delayMs(-100) == 0 && delayMs(11000) == 3000);
        VERIFY(commandAt(0, 600) == 0 && commandAt(599, 600) == 11 && commandAt(600, 600) == -1);
    } else if (test == "Themes") {
        auto t = preset(2);
        t.lines[1].size = 28;
        auto json = encode(t);
        VERIFY(json.find(L"permission") == std::wstring::npos);
        Theme other;
        VERIFY(decode(json, other) && other.lines[1].size == 28);
        VERIFY(!decode(L"{}", other) && other.lines[1].size == 28);
        t.lines[0].size = 65535;
        VERIFY(!decode(encode(t), other) && other.lines[1].size == 28);
    } else if (test == "Startup") {
        Lifecycle life;
        for (DWORD i = 1; i <= 5; i++) {
            VERIFY(life.shouldLaunch(i));
            life.started(i);
            VERIFY(!life.shouldLaunch(i));
            VERIFY(!life.shouldLaunch(0));
        }
    } else
        return 2;
}
