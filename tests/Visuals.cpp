#include "app/Preferences.h"
#include "lyrics/Sync.h"
#include <cstdio>
#include <string>
#include "overlay/Controls.h"
#include "overlay/Appearance.h"
using namespace lyrics;
#define CHECK(x)                                                                                        \
    if (!(x)) {                                                                                         \
        std::fprintf(stderr, "failed at %d: %s\n", __LINE__, #x);                                       \
        return 1;                                                                                       \
    }
int main(int argc, char **argv) {
    std::string name = argc == 2 ? argv[1] : "";
    if (name == "AdaptiveToolbar") {
        const RECT work{-1920, 30, 0, 1050};
        for (UINT dpi : {96u, 120u, 144u, 192u, 240u}) {
            for (int left : {-1920, -1375, -425}) {
                for (int y : {30, 31, 410, 875, 900}) {
                    RECT anchor{left, y, left + 425, y + 150};
                    auto small = controlsFor(anchor, work, dpi, false);
                    auto big = controlsFor(anchor, work, dpi, true);
                    CHECK(small.below == big.below);
                    CHECK(big.below == (y < 50));
                    CHECK(big.bounds.left >= work.left && big.bounds.right <= work.right);
                    CHECK(big.bounds.top >= work.top && big.bounds.bottom <= work.bottom);
                    CHECK(big.below ? big.bounds.top > anchor.bottom : big.bounds.bottom < anchor.top);
                    CHECK(small.mainTop() == big.mainTop());
                    CHECK(small.bounds.left == big.bounds.left);
                    CHECK(big.bridges({(big.bounds.left + big.bounds.right) / 2,
                                       big.below ? anchor.bottom + 1 : anchor.top - 1}));
                    CHECK(!big.bridges({work.right + 12, 30}));
                    for (int id : {0, 1, 2, 9, 10, 12, 3, 6, 7, 8, 11, 13}) {
                        auto pos = big.center(id);
                        CHECK(big.hit(pos) == id);
                        if (id == 9 || id == 12 || id < 3 || id == 10)
                            CHECK(small.hit(small.center(id)) == id);
                    }
                    CHECK(big.hit({-5, 0}) < 0 && small.hit({0, 1000}) < 0);
                    CHECK(big.slider(6, big.center(6).x) >= 490 &&
                          big.slider(6, big.center(6).x) <= 510);
                    CHECK(big.slider(6, 0) == 0 && big.slider(13, 5000) == 1000);
                }
            }
        }
        auto tiny = controlsFor({50, 90, 295, 180}, {45, 0, 300, 270}, 192, true);
        CHECK(tiny.bounds.top >= 0 && tiny.bounds.bottom <= 270 && tiny.bounds.right <= 300);
        CHECK(tiny.bounds.bottom <= 90 || tiny.bounds.top >= 180);
        auto center = controlsFor({0, 110, 800, 210}, {0, 0, 800, 530}, 96, false);
        CHECK(center.below);
        auto spanning = controlsFor({0, 90, 800, 390}, {0, 0, 800, 480}, 96, true);
        CHECK(spanning.bounds.top >= 0 && spanning.bounds.bottom <= 480);
        return 0;
    }
    if (name == "PreviousLyric") {
        Frame f;
        f.mode = Mode::Timed;
        f.rows = {{L"First"}, {L""}, {L"Middle", L"译文"}, {L"Last"}};
        auto v = compose(f, 2, true);
        CHECK(compose(f, 2, true, true).primary == L"Middle");
        CHECK(compose(f, 2, true, true).secondary == L"译文");
        Frame status;
        status.mode = Mode::Loading;
        CHECK(compose(status, {}, false, true).secondary == L"Loading lyrics…");
        CHECK(v.previous == L"First" && v.secondary == L"译文");
        CHECK(compose(f, 3, false).previous == L"Middle");
        CHECK(compose(f, 0, false).previous.empty());
        TailTimeline timed;
        timed.set(1, {{1000, 1500, L"One"}, {2000, 2400, L"Two"}, {3000, 3500, L"Three"}}, true);
        Snapshot song{};
        song.active = true;
        song.epoch = f.epoch = 1;
        song.position = 3050;
        auto last = timed.update(f, song, {}, false);
        CHECK(last && last->primary == L"Three" && last->previous == L"Two" && last->secondary.empty());
        song.position = 1050;
        auto first = timed.update(f, song, {}, false);
        CHECK(first && first->previous.empty());
        return 0;
    }
    if (name == "AlbumTone") {
        Theme theme;
        theme.lines[0].color = 0x40a040;
        theme.lines[0].blend = true;
        theme.lines[1].color = 0x8844ff;
        auto normal = palette(theme, 0xffcfac);
        CHECK(normal.lines[0].color == 0x40a040 && normal.lines[0].blend && normal.glow == 0xffcfac);
        theme.cover = true;
        auto tint = palette(theme, 0xffcfac);
        CHECK(tint.lines[0].color == 0xffcfac && tint.lines[1].color == 0xffcfac);
        CHECK(!tint.lines[0].blend && tint.lines[1].opacity < tint.lines[0].opacity);
        CHECK(palette(theme, -1).lines[0].color == 0x40a040);
        theme.style = Style::Paper;
        CHECK(palette(theme, 0xffffff).lines[0].color < 0x808080);
        theme.cover = false;
        CHECK(palette(theme, -1).lines[0].color == 0x080809);
        theme.style = Style::Clear;
        CHECK(palette(theme, -1).lines[0].color == 0x40a040);
        constexpr unsigned char sample[]{252, 56, 24, 255, 244, 65, 30,  255,
                                         250, 58, 20, 255, 0,   0,  255, 255};
        auto color = albumTone(sample);
        CHECK((color >> 16) > (color & 255) && (color & 255) >= 100);
        constexpr unsigned char gray[]{30, 30, 30, 255, 60, 60, 60, 255};
        int neutral = albumTone(gray);
        CHECK(neutral >= 0 && (neutral >> 16) == (neutral & 255));
        CHECK(mixRGB(0x112233, 0x334455, .5f) == 0x223344);
        return 0;
    }
    return 2;
}
