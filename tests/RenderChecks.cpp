// Offline pixel checks. No screenshots, media sessions, or user preferences.
#include "overlay/Renderer.h"
#include "VisualSnapshot.h"
#include <chrono>
#include <cmath>
#include <string>
#include <cstdio>
using namespace lyrics;
#define CHECK(expr)                                                                                     \
    do {                                                                                                \
        if (!(expr)) {                                                                                  \
            std::printf("failure %d %s\n", __LINE__, #expr);                                            \
            return 1;                                                                                   \
        }                                                                                               \
    } while (false)
struct Ink {
    int x1 = 99999, x2 = -1, y1 = 99999, y2 = -1, count = 0, red = 0, blue = 0;
};
static Ink ink(Canvas &c, int lo = 0, int hi = 99999) {
    Ink r;
    auto data = static_cast<const unsigned *>(c.pixels);
    GdiFlush();
    for (int y = lo; y < std::min(hi, c.height); y++)
        for (int x = 0; x < c.width; x++) {
            unsigned pixel = data[y * c.width + x];
            if ((pixel >> 24) < 96)
                continue;
            r.x1 = std::min(r.x1, x);
            r.x2 = std::max(r.x2, x);
            r.y1 = std::min(r.y1, y);
            r.y2 = std::max(r.y2, y);
            ++r.count;
            r.red += (pixel >> 16) & 255;
            r.blue += pixel & 255;
        }
    return r;
}
static void stamp(Canvas &dest, Canvas &src, float x, float y) {
    GdiFlush();
    dest.image(static_cast<const unsigned char *>(src.pixels), src.width, src.height,
               {x, y, x + src.width, y + src.height}, 0);
}
int main(int argc, char **argv) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    const bool record = argc == 2 && std::string(argv[1]) == "--images";
    Canvas c;
    LyricPainter painter;
    Theme t;
    View v{L"晚风吹过街角的灯", L"影子落在窗前", true, false, 1, L"月色落在屋檐"};
    auto draw = [&](const View &view, int w = 620, int h = 208, int tone = -1) {
        c.begin(w, h, 1);
        auto box = painter.paint(c, {0, 0, float(w), float(h)}, view, t, tone);
        if (!c.finish())
            throw std::runtime_error("target lost");
        return box;
    };
    t.lineCount = 1;
    draw(v);
    auto single = ink(c);
    CHECK(single.count > 1000 && std::abs(single.x1 + single.x2 - 620) < 8 &&
          single.y2 - single.y1 < 50);
    t.alignment = Align::Left;
    draw(v);
    CHECK(ink(c).x1 < 24);
    t.alignment = Align::Right;
    draw(v);
    CHECK(ink(c).x2 > 595);
    t.alignment = Align::Center;
    t.lineCount = 2;
    draw(v);
    auto pair = ink(c);
    CHECK(pair.count > single.count && pair.y1 < single.y1 && pair.y2 > single.y2);
    t.cover = true;
    draw(v, 620, 208, 0xffce92);
    for (auto band : {ink(c, 0, 106), ink(c, 106, 208)}) {
        CHECK(band.blue > 0 && band.red > band.blue * 1.35f);
    }
    t.lineCount = 3;
    draw(v);
    CHECK(ink(c).y1 < pair.y1 && ink(c).y2 > pair.y2);
    View longLine{L"暮色越过安静的海面，沿着沙滩一直走到最远的灯塔，风带着远处的浪声", L"直到星星亮起来",
                  true};
    CHECK(painter.measure(c, longLine, t, 490) > 160);
    auto card = draw(longLine, 490, 330);
    auto longInk = ink(c);
    CHECK(longInk.y2 - longInk.y1 > 110 && longInk.x1 > 4 && longInk.x2 < 486);
    CHECK(card.top >= 0 && card.bottom <= 330);
    t.lineCount = 2;
    auto instance = GetModuleHandle(nullptr);
    auto make = [&] {
        return CreateWindowEx(layerStyle(true), L"STATIC", L"", WS_POPUP, 0, 0, 700, 180, nullptr,
                              nullptr, instance, nullptr);
    };
    HWND anchor = make(), popup = make();
    CHECK(anchor && popup);
    Renderer r(anchor);
    r.locked = true;
    r.playing = true;
    r.seek = true;
    r.volume = 620;
    r.duration = 192000;
    r.pos = 52000;
    r.tone = 0xffcfac;
    r.bar = 1;
    r.theme = t;
    Canvas sheet;
    for (int i = 0; i < 5; i++) {
        r.theme.style = Style(i);
        r.draw(v);
        CHECK(ink(r.surface).count > 100);
        if (i == 0)
            CHECK(ink(r.surface).count < 22000);
        else
            CHECK(ink(r.surface).count > 10000);
        if (record) {
            sheet.begin(810, 400, 1);
            sheet.wash({0, 0, 810, 400}, 0, 0x504482, 0x1c2438, 1, true);
            auto g = controlsFor({0, 220, 810, 380}, {0, 0, 810, 400}, 96, true);
            r.drawBar(popup, g);
            stamp(sheet, *r.controls, float(g.bounds.left), float(g.bounds.top));
            stamp(sheet, r.surface, 55, 210);
            CHECK(sheet.finish());
            GdiFlush();
            CHECK(snapshot::dump("overlay-" + std::to_string(i) + ".bmp", sheet.width, sheet.height,
                                 static_cast<unsigned *>(sheet.pixels)));
        }
    }
    for (auto dpi : {96u, 120u, 144u, 192u}) {
        for (int y : {0, 800}) {
            for (bool expand : {false, true}) {
                auto g = controlsFor({0, y, 810, y + 170}, {0, 0, 810, 970}, dpi, expand);
                r.drawBar(popup, g);
                auto &s = *r.controls;
                auto rect = ink(s);
                CHECK(rect.count > 11200 && rect.x1 < 6 && rect.x2 > s.width - 7);
                CHECK(rect.y1 < 6 && rect.y2 > s.height - 7);
                CHECK(s.height == g.bounds.bottom - g.bounds.top);
                CHECK(s.width == g.bounds.right - g.bounds.left);
                if (expand) {
                    const auto heart = g.center(3);
                    const int radius = g.px(10);
                    const auto before = ink(s, heart.y - radius, heart.y + radius);
                    r.favorite = true;
                    r.drawBar(popup, g);
                    const auto saved = ink(s, heart.y - radius, heart.y + radius);
                    CHECK(saved.red - saved.blue > before.red - before.blue + 1000);
                    r.favorite = false;
                }
            }
        }
    }
    r.theme = Theme{};
    View next{v.secondary, L"月光穿过云层", true, false, 2, v.primary};
    auto start = std::chrono::steady_clock::now();
    for (int i = 0; i < 120; i++)
        r.draw(next, &v, float(i % 13) / 12.f);
    auto end = std::chrono::steady_clock::now();
    std::printf("120 animated frames %.3f ms/frame\n",
                std::chrono::duration<double, std::milli>(end - start).count() / 120);
    DestroyWindow(anchor);
    DestroyWindow(popup);
    std::puts("Alignment, line counts, tone, wrapping, overlay styles, control pixels and animation OK");
}
