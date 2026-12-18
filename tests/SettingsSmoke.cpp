// Run explicitly in an interactive session. No live player or saved user data.
#include "app/Settings.h"
#include <commctrl.h>
#include <winrt/base.h>
#include <cstdio>
using namespace lyrics;
int main(int argc, char **) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    winrt::init_apartment(winrt::apartment_type::single_threaded);
    int saved = ToolbarHover::defaultMs;
    auto open = [&] {
        return editStyle(GetModuleHandle(nullptr), Theme{}, saved,
                         [&](const Theme &, int ms, bool closed, bool apply) {
                             if (closed && apply)
                                 saved = ms;
                         });
    };
    auto h = open();
    if (!h)
        return 1;
    auto slider = GetDlgItem(h, 110);
    auto check = [&](int pos, const wchar_t *expected) {
        wchar_t text[40]{};
        GetDlgItemText(h, 130, text, 40);
        return SendMessage(slider, TBM_GETPOS, 0, 0) == pos && !wcscmp(text, expected);
    };
    auto click = [&](int id) { SendMessage(h, WM_COMMAND, MAKEWPARAM(id, BN_CLICKED), 0); };
    if (!check(20, L"2.0 秒"))
        return 2;
    if (argc > 1) {
        auto end = GetTickCount64() + 2000;
        MSG msg;
        while (GetTickCount64() < end) {
            while (PeekMessage(&msg, nullptr, 0, 0, PM_REMOVE))
                DispatchMessage(&msg);
            Sleep(10);
        }
    }
    SendMessage(slider, TBM_SETPOS, TRUE, 37);
    SendMessage(h, WM_HSCROLL, TB_ENDTRACK, reinterpret_cast<LPARAM>(slider));
    click(12);
    click(14);
    if (!check(37, L"3.7 秒"))
        return 3;
    click(34);
    if (saved != 3700)
        return 4;
    h = open();
    slider = GetDlgItem(h, 110);
    if (!check(37, L"3.7 秒"))
        return 5;
    click(32);
    if (!check(20, L"2.0 秒"))
        return 6;
    click(33);
    if (saved != 3700)
        return 7;
    puts("Hover slider, theme switch, save, reopen, reset and cancel OK");
}
