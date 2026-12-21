#include "overlay/Renderer.h"
#include <vector>
#include <cstdio>
#include <cmath>
#include <algorithm>

int main() {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    const int width = 850, height = 120;
    int x = 20, y = GetSystemMetrics(SM_CYSCREEN) - height - 240;
    if (y < 0)
        return 3;
    auto previous = GetForegroundWindow();
    HWND back =
        CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, L"STATIC", L"",
                        WS_POPUP | SS_GRAYRECT, x, y, width, height, 0, 0, GetModuleHandleW(nullptr), 0);
    HWND layer =
        CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_LAYERED | WS_EX_NOACTIVATE, L"STATIC",
                        L"", WS_POPUP, x, y, width, height, 0, 0, GetModuleHandleW(nullptr), 0);
    if (!layer || !back)
        return 4;
    ShowWindow(back, SW_SHOWNOACTIVATE);
    UpdateWindow(back);
    lyrics::Renderer r(layer);
    r.theme.lineCount = 1;
    r.theme.lines[0].size = MulDiv(35, 96, GetDpiForWindow(layer));
    r.draw({L"晚风吹过街角的灯", L"影子落在窗前", true});
    ShowWindow(layer, SW_SHOWNOACTIVATE);
    Sleep(170);
    HDC screen = GetDC(nullptr), memory = CreateCompatibleDC(screen);
    BITMAPINFO info{};
    auto &head = info.bmiHeader;
    head.biSize = sizeof(head);
    head.biWidth = width;
    head.biHeight = height;
    head.biBitCount = 32;
    head.biPlanes = 1;
    head.biCompression = BI_RGB;
    void *data = nullptr;
    HBITMAP bmp = CreateDIBSection(memory, &info, DIB_RGB_COLORS, &data, nullptr, 0);
    auto old = SelectObject(memory, bmp);
    if (!BitBlt(memory, 0, 0, width, height, screen, x, y, SRCCOPY | CAPTUREBLT))
        return 5;
    GdiFlush();
    bool focus = GetForegroundWindow() == previous;
    DestroyWindow(layer);
    DestroyWindow(back);
    auto p = static_cast<unsigned *>(data);
    unsigned background = p[0] & 0xffffffU;
    // Do not save desktop pixels. Only report counts and geometry.
    int edges[2][2] = {{width, 0}, {width, 0}}, pixels[2] = {};
    int firstY = height, lastY = 0;
    for (int j = 0; j < height; j++)
        for (int i = 0; i < width; i++) {
            if ((p[j * width + i] & 0xffffffU) == background)
                continue;
            firstY = std::min(firstY, j);
            lastY = std::max(lastY, j);
            int k = j < height / 2;
            edges[k][0] = std::min(edges[k][0], i);
            edges[k][1] = std::max(edges[k][1], i);
            pixels[k]++;
        }
    SelectObject(memory, old);
    DeleteObject(bmp);
    DeleteDC(memory);
    ReleaseDC(nullptr, screen);
    printf("background=%06x focusRetained=%d\n", background, focus);
    printf("ink rows %d..%d\n", firstY, lastY);
    if (lastY - firstY > 51 || std::abs(firstY + lastY - height) > 10) {
        puts("Single line still displays secondary text or is not vertically centered");
        return 8;
    }
    if (!focus || !background)
        return 6;
    for (int k = 0; k < 2; k++) {
        printf("line=%d ink=%d x=%d..%d\n", k, pixels[k], edges[k][0], edges[k][1]);
        if (pixels[k] < 350 || edges[k][0] < 100 || std::abs(edges[k][0] + edges[k][1] - width) > 10)
            return 7;
    }
    return 0;
}
