#pragma once
#include <windows.h>
#include <cstdio>
#include <fstream>
#include <string>
#include <vector>
namespace snapshot {
inline bool dump(const std::string &file, int w, int h, const unsigned *pixels) {
    BITMAPINFOHEADER b{};
    b.biSize = sizeof b;
    b.biWidth = w;
    b.biHeight = -h;
    b.biPlanes = 1;
    b.biBitCount = 32;
    b.biSizeImage = w * h * 4;
    BITMAPFILEHEADER header{};
    header.bfType = 0x4d42;
    header.bfOffBits = sizeof header + sizeof b;
    header.bfSize = header.bfOffBits + b.biSizeImage;
    std::ofstream out(file, std::ios::binary);
    out.write(reinterpret_cast<const char *>(&header), sizeof header);
    out.write(reinterpret_cast<const char *>(&b), sizeof b);
    out.write(reinterpret_cast<const char *>(pixels), b.biSizeImage);
    return bool(out);
}
// Only our own demo client. Never request the desktop DC or the player.
inline bool window(HWND h, const std::string &name, bool diagnose = false) {
    RECT rc{};
    GetClientRect(h, &rc);
    int w = rc.right, height = rc.bottom;
    HDC dc = CreateCompatibleDC(nullptr);
    BITMAPINFO info{};
    auto &head = info.bmiHeader;
    head.biSize = sizeof(head);
    head.biWidth = w;
    head.biHeight = -height;
    head.biBitCount = 32;
    head.biPlanes = 1;
    void *bits = nullptr;
    HBITMAP bmp = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
    auto prev = SelectObject(dc, bmp);
    auto data = static_cast<unsigned *>(bits);
    auto count = [&]() {
        GdiFlush();
        int nonBlack = 0, rich = 0, opaque = 0;
        for (int i = 0; i < w * height; ++i) {
            auto color = data[i];
            if ((color & 0xffffff) != 0)
                ++nonBlack;
            if ((color & 0xffffff) != (data[0] & 0xffffff))
                ++rich;
            if (color >> 24)
                ++opaque;
        }
        printf("%s %dx%d nonblack=%d diff=%d alpha=%d\n", name.c_str(), w, height, nonBlack, rich,
               opaque);
        return nonBlack > w * height / 4 && rich > w * height / 10;
    };
    if (diagnose) {
        printf("PrintWindow returned %d, ", PrintWindow(h, dc, 3));
        count();
        PatBlt(dc, 0, 0, w, height, BLACKNESS);
        HDC own = GetDC(h);
        printf("User window DC sample (non-sensitive test viewport) %06lx\n",
               GetPixel(own, w / 2, height / 2));
        ReleaseDC(h, own);
    }
    SendMessage(h, WM_PRINTCLIENT, (WPARAM)dc, PRF_CLIENT);
    bool ok = count() && (name.empty() || dump(name + ".bmp", w, height, data));
    SelectObject(dc, prev);
    DeleteObject(bmp);
    DeleteDC(dc);
    return ok;
}
} // namespace snapshot
