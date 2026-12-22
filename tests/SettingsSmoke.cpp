// Real Win32 controls with synthetic data and process-local preferences.
#include "app/Settings.h"
#include "VisualSnapshot.h"
#include <commctrl.h>
#include <winrt/base.h>
#include <cstdio>
#include <string>
using namespace lyrics;
using namespace lyrics::settings;
#define CHECK(expr)                                                                                     \
    if (!(expr)) {                                                                                      \
        std::printf("failure %d %s\n", __LINE__, #expr);                                                \
        return 1;                                                                                       \
    }
int main(int argc, char **argv) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    winrt::init_apartment(winrt::apartment_type::single_threaded);
    Preferences p;
    int changes = 0, closes = 0, requested = 0;
    const auto path = L"settings-smoke.test.json";
    auto open = [&] {
        SettingsHooks h;
        h.changed = [&] {
            if (savePrefs(p, path))
                ++changes;
        };
        h.closed = [&] { ++closes; };
        h.action = [&](int action) { requested = action; };
        h.source = [] { return std::wstring(L"Offline test"); };
        return editStyle(GetModuleHandle(nullptr), p, std::move(h));
    };
    auto h = open();
    CHECK(h && IsWindow(h));
    if (argc == 2 && std::string(argv[1]) == "--hold") {
        auto until = GetTickCount64() + 6500;
        MSG m;
        while (IsWindow(h) && GetTickCount64() < until) {
            while (PeekMessage(&m, nullptr, 0, 0, PM_REMOVE)) {
                TranslateMessage(&m);
                DispatchMessage(&m);
            }
            Sleep(12);
        }
        if (IsWindow(h))
            DestroyWindow(h);
        return 0;
    }
    auto click = [&](int id) {
        SendMessage(h, WM_COMMAND, MAKEWPARAM(id, BN_CLICKED), 0);
        UpdateWindow(h);
    };
    auto slide = [&](int id, int n) {
        auto s = GetDlgItem(h, id);
        if (!s)
            return false;
        SendMessage(s, TBM_SETPOS, TRUE, n);
        SendMessage(h, WM_HSCROLL, TB_ENDTRACK, reinterpret_cast<LPARAM>(s));
        UpdateWindow(h);
        return true;
    };
    CHECK(changes == 0);
    CHECK(snapshot::window(h, "native-settings", true));
    CHECK(slide(Size, 43) && p.theme.lines[0].size == 43);
    CHECK(loadPrefs(path).theme.lines[0].size == 43);
    click(Second);
    CHECK(slide(Size, 25) && p.theme.lines[1].size == 25);
    click(Album);
    CHECK(p.theme.cover && loadPrefs(path).theme.cover);
    CHECK(snapshot::window(h, "album-color"));
    click(navFirst + Interaction);
    CHECK(slide(Hover, 37));
    CHECK(p.hoverMs == 3700 && loadPrefs(path).hoverMs == 3700);
    click(navFirst + Appearance);
    click(Reset);
    CHECK(p.theme == Theme{} && p.hoverMs == 3700);
    click(navFirst + Sync);
    CHECK(slide(Delay, -4) && p.delay == -200 && loadPrefs(path).delay == -200);
    CHECK(slide(Delay, 3) && p.delay == 150 && loadPrefs(path).delay == 150);
    CHECK(slide(Delay, 0) && p.delay == 0);
    click(Translation);
    CHECK(requested == 0 && !p.translate);
    click(Official);
    CHECK(requested == 13 && !p.appleTiming);
    for (int i = 0; i < 7; i++) {
        click(navFirst + i);
        CHECK(IsWindowVisible(GetDlgItem(h, navFirst + i)));
    }
    DestroyWindow(h);
    CHECK(closes == 1);
    p = loadPrefs(path);
    p.scheme = Scheme::Light;
    p.language = Language::English;
    h = open();
    CHECK(snapshot::window(h, "english-light"));
    click(navFirst + Interaction);
    CHECK(SendDlgItemMessage(h, Hover, TBM_GETPOS, 0, 0) == 37);
    click(Reset);
    CHECK(p.hoverMs == 2000 && loadPrefs(path).hoverMs == 2000);
    CHECK(p.language == Language::English && !p.translate);
    DestroyWindow(h);
    CHECK(closes == 2 && DeleteFile(path));
    puts("Live changes, native sliders, page navigation, source consent routing, page reset and reopen "
         "OK");
}
