#include "overlay/Delivery.h"
#include "lyrics/Guard.h"
#include "lyrics/Locator.h"
#include "lyrics/Panel.h"
#include "playback/Session.h"
#include <iostream>
using namespace lyrics;
#define CHECK(x)                                                                                        \
    do {                                                                                                \
        if (!(x)) {                                                                                     \
            std::cerr << __FILE__ << ":" << __LINE__ << " " << #x << "\n";                              \
            return 1;                                                                                   \
        }                                                                                               \
    } while (false)
int main(int argc, char **argv) {
    if (argc != 2)
        return 2;
    std::string test = argv[1];
    if (test == "OldTree") {
        TrackGuard guard;
        CHECK(guard.accept(1, 123));
        CHECK(!guard.accept(2, 123));
        CHECK(!guard.accept(2, 123));
        CHECK(!guard.accept(3, 123));
        CHECK(guard.accept(3, 456));
        CHECK(!guard.accept(2, 123));
        return 0;
    }
    if (test == "Dismissal") {
        PanelState p;
        p.permission = 1;
        opened(p);
        observe(p, false, false);
        CHECK(decidePanel(p) == Action::Leave);
        return 0;
    }
    if (test == "RetryLimit") {
        CHECK(retryAt(1, 10) == 260);
        CHECK(retryAt(2, 10) == 510);
        CHECK(retryAt(3, 10) == 1010);
        CHECK(retryAt(4, 10) == UINT64_MAX);
        return 0;
    }
    if (test == "BrowseStyle") {
        Frame tail;
        tail.scroll = 100;
        tail.mode = Mode::Timed;
        CHECK(!canBridge(tail));
        tail.scroll = 12;
        tail.manual = true;
        CHECK(!canBridge(tail));
        CHECK(primaryOpacity(false) < primaryOpacity(true));
        return 0;
    }
    if (test == "SessionEpoch") {
        Session timeline;
        MediaEvent sample{L"AppleInc.AppleMusicWin_nzyj5cx40ttqa!App",
                          L"A",
                          L"Artist",
                          77000,
                          240000,
                          true,
                          false,
                          100};
        timeline.apply(sample);
        sample.tick = 160;
        sample.position = 79000;
        CHECK(!timeline.apply(sample).relocate);
        sample.tick += 80;
        sample.position = 12000;
        CHECK(timeline.apply(sample).relocate);
        Session s;
        MediaEvent e{L"browser", L"title", L"artist", 2000, 180000, true};
        CHECK(!s.apply(e).active);
        e.app = L"AppleInc.AppleMusicWin_nzyj5cx40ttqa!App";
        auto a = s.apply(e);
        CHECK(a.active && a.clearRows);
        CHECK(!s.apply(e).clearRows);
        e.playing = false;
        CHECK(!s.apply(e).relocate);
        e.playing = true;
        CHECK(!s.apply(e).relocate);
        e.newItem = true;
        auto b = s.apply(e);
        CHECK(b.epoch > a.epoch && b.clearRows && !s.accepts(a.epoch));
        e.newItem = false;
        e.position = 30000;
        CHECK(s.apply(e).relocate);
        TrackGuard replay;
        a.tick = 100;
        CHECK(replay.acceptTrack(a, 123, 0));
        b.tick = 200;
        CHECK(!replay.acceptTrack(b, 123, 95));
        b.tick = 1700;
        CHECK(!replay.acceptTrack(b, 123, 95));
        CHECK(replay.acceptTrack(b, 123, 0));
        ++b.epoch;
        b.title = L"other";
        CHECK(!replay.acceptTrack(b, 123, 0));
        b.tick = 8000;
        CHECK(!replay.acceptTrack(b, 123, 0));
        CHECK(!s.apply({}).active && !s.accepts(b.epoch));
        return 0;
    }
    if (test == "PanelOwnership") {
        CHECK(decodePermission('1') == 1);
        CHECK(decodePermission('0') == 0);
        CHECK(decodePermission('Y') == -1);
        CHECK(decodePermission('\0') == -1);
        CHECK(onManualInput(1000, 980, true, true));
        CHECK(!onManualInput(1000, 800, true, true));
        CHECK(!onManualInput(1000, 980, false, true));
        CHECK(!onManualInput(1000, 980, true, false));
        PanelState manual;
        manual.owned = manual.open = true;
        manual.permission = 0;
        CHECK(decidePanel(manual) == Action::Restore);
        manual.minimized = true;
        CHECK(decidePanel(manual) == Action::Leave);
        manual.hidden = true;
        CHECK(decidePanel(manual) == Action::Restore);
        manual.owned = false;
        CHECK(decidePanel(manual) == Action::Leave);
        PanelState p;
        CHECK(decidePanel(p) == Action::AskOnce);
        p.manual = true;
        CHECK(decidePanel(p) == Action::Leave);
        p.manual = false;
        p.minimized = true;
        CHECK(decidePanel(p) == Action::OpenInBackground);
        p.hidden = true;
        CHECK(decidePanel(p) == Action::Leave);
        p.open = p.owned = true;
        CHECK(decidePanel(p) == Action::Restore);
        p.manual = true;
        CHECK(decidePanel(p) == Action::Leave);
        p = {};
        p.requiresActivation = true;
        CHECK(decidePanel(p) == Action::Leave);
        p = {};
        p.permission = 0;
        CHECK(decidePanel(p) == Action::Leave);
        p.minimized = true;
        CHECK(decidePanel(p) == Action::OpenInBackground);
        return 0;
    }
    if (test == "SongTail") {
        Frame f;
        f.mode = Mode::Timed;
        f.epoch = 7;
        f.scroll = 80;
        f.rows.resize(10);
        for (int i = 0; i < 10; i++)
            f.rows[i].text = std::to_wstring(i);
        Snapshot s;
        s.active = s.playing = true;
        s.epoch = 7;
        s.duration = 44000;
        TailTimeline tail;
        for (size_t i = 1; i <= 5; i++) {
            s.position = (i + 1) * 4000;
            tail.update(f, s, i);
        }
        f.scroll = 100;
        for (int i = 5; i < 10; i++) {
            f.rows[i].y = i == 5 ? 0 : 30 + 92 * (i - 6);
            f.rows[i].height = i == 5 ? 30 : 92;
        }
        for (int i = 6; i < 10; i++) {
            s.position = (i + 1) * 4000;
            CHECK(tail.update(f, s, {}) == size_t(i));
        }
        s.position = 43000;
        CHECK(tail.update(f, s, {}) == 9);
        s.position = 28000;
        s.relocate = true;
        CHECK(tail.update(f, s, {}) == 6);
        s.relocate = false;
        f.manual = true;
        CHECK(!tail.update(f, s, {}));
        f.manual = false;
        f.epoch = 8;
        CHECK(!tail.update(f, s, {}));
        s.epoch = 8;
        s.duration = 299000;
        f.rows.resize(43);
        for (int i = 0; i < 43; i++)
            f.rows[i].text = std::to_wstring(i);
        for (int i = 0; i < 43; i++) {
            f.rows[i].y = i < 34 ? -99999 : i == 34 ? 0 : 30 + (i - 35) * 92;
            f.rows[i].height = i < 34 ? 0 : i == 34 ? 30 : 92;
        }
        s.position = 255000;
        auto first = tail.update(f, s, {});
        CHECK(first && *first >= 35 && *first < 42);
        s.position = 288000;
        auto later = tail.update(f, s, {});
        CHECK(later && *later > *first);
        s.position = 298000;
        CHECK(tail.update(f, s, {}) == 42);
        f.scroll = 55;
        CHECK(!tail.update(f, s, 20));
        f.mode = Mode::Text;
        f.scroll = 100;
        CHECK(!tail.update(f, s, {}));
        return 0;
    }
    if (test == "LineSelection") {
        Frame f;
        f.epoch = 3;
        f.mode = Mode::Timed;
        f.dpi = 144;
        f.scroll = 40;
        f.rows.resize(4);
        f.rows.push_back({L"原句", L"译句", 90, 160});
        f.rows.push_back({L"下一句", {}, 250, 90});
        Snapshot s;
        s.epoch = 3;
        s.active = true;
        Frame start;
        start.mode = Mode::Timed;
        start.scroll = 0;
        start.dpi = 96;
        start.rows = {{L"a", {}, 60, 62}, {L"b", {}, 122, 62}};
        Locator calibration;
        start.epoch = s.epoch;
        CHECK(calibration.locate(start, s) == 0);
        start.scroll = 5;
        start.rows[0].height = 43;
        start.rows[0].y = 0;
        start.rows[1].y = 43;
        CHECK(!calibration.locate(start, s));
        start.rows[1].y = 85;
        CHECK(calibration.locate(start, s) == 1);
        start.rows[1].y = 60;
        start.rows.push_back({L"c", {}, 122, 60});
        CHECK(calibration.locate(start, s) == 1);
        start.rows[0].height = 0;
        start.rows[1].y = 0;
        start.rows[1].height = 20;
        start.rows[2].y = 20;
        CHECK(!calibration.locate(start, s));
        Frame tall = f;
        tall.rows = {{L"wrapped", {}, 0, 150}, {L"incoming", {}, 150, 90}};
        CHECK(calibration.locate(tall, s) == 1);
        Locator l;
        CHECK(l.locate(f, s) == 4);
        f.rows[4].y = 114;
        CHECK(l.locate(f, s) == 4);
        f.rows[4].y = 90;
        f.manual = true;
        CHECK(!l.locate(f, s));
        f.manual = false;
        f.scroll = 100;
        CHECK(!l.locate(f, s));
        CHECK(compose(f, 4, true).secondary == L"译句");
        CHECK(compose(f, 4, false).secondary == L"下一句");
        f.rows[4].translation = {};
        CHECK(compose(f, 4, true).secondary == L"下一句");
        f.mode = Mode::Instrumental;
        CHECK(compose(f, {}, false).secondary == L"纯音乐，敬请欣赏");
        f.mode = Mode::Unavailable;
        CHECK(!compose(f, {}, false).highlight);
        f.mode = Mode::Text;
        CHECK(compose(f, {}, false).scrollable);
        f.mode = Mode::Info;
        f.artist = L"Singer";
        CHECK(compose(f, {}, false).secondary == L"Singer");
        f.mode = Mode::Timed;
        f.scroll = 50;
        f.rows[4].y = 15;
        CHECK(!l.locate(f, s));
        f.mode = Mode::Text;
        f.rows = {{L"甲"}, {L"乙"}, {L"丙"}};
        auto body = compose(f, {}, false);
        CHECK(body.primary == L"甲" && body.secondary == L"乙" && body.scrollable && !body.highlight);
        CHECK(compose(f, 2, false).primary == L"丙");
        CHECK(compose(f, 2, false).secondary.empty());
        f.mode = Mode::Timed;
        f.scroll = 100;
        auto unknown = compose(f, {}, true);
        CHECK(!unknown.highlight && unknown.scrollable);
        CHECK(compose(f, 1, false).primary == L"乙");
        return 0;
    }
    if (test == "SyncGate") {
        Delivery delivery;
        FollowThrough lines;
        CHECK(lines.select(3, 100, false) == 3);
        CHECK(lines.select(4, 110, false) == 3);
        CHECK(lines.select(4, 155, false) == 3);
        CHECK(lines.select(4, 220, false) == 3);
        CHECK(lines.select(4, 250, false) == 4);
        CHECK(lines.select(3, 300, false) == 4);
        CHECK(lines.select(4, 325, false) == 4);
        CHECK(lines.select(6, 340, false) == 4);
        CHECK(lines.select(6, 480, false) == 6);
        CHECK(lines.select(1, 490, true) == 1);
        CHECK(!lines.select({}, 500, true));
        SeekGuard afterGap;
        CHECK(!afterGap.confirm(-1, 10, true));
        CHECK(!afterGap.confirm(-1, 2150, false));
        CHECK(!afterGap.confirm(14, 2400, false));
        CHECK(afterGap.confirm(14, 2500, false));
        SeekGuard scrolling;
        CHECK(!scrolling.confirm(-1, 0, true));
        CHECK(!scrolling.confirm(18, 1000, false));
        CHECK(!scrolling.confirm(11, 1375, false));
        CHECK(!scrolling.confirm(8, 1515, false));
        CHECK(!scrolling.confirm(7, 1719, false));
        CHECK(scrolling.confirm(7, 1950, false));
        CHECK(scrolling.confirm(8, 4400, false));
        Delivery connecting;
        CHECK(!connecting.accept(8, 8, 44000, 37, 7000, true));
        CHECK(!connecting.accept(8, 8, 44000, 19, 7400));
        CHECK(connecting.accept(8, 8, 45000, 12, 8150));
        CHECK(transitionWait(55, true, false) == 55);
        CHECK(transitionWait(180, false, false) == 180);
        CHECK(transitionWait(800, false, false) == 0);
        CHECK(transitionWait(40, true, true) == 0);
        CHECK(delivery.accept(4, 4, 100000, 16, 18));
        CHECK(!delivery.accept(3, 4, 100000, 17, 50));
        CHECK(!delivery.accept(5, 5, 85000, 0, 80));
        CHECK(delivery.accept(5, 5, 85000, 22, 230));
        CHECK(!delivery.accept(5, 5, 85000, 0, 240, true));
        CHECK(delivery.accept(5, 5, 500, 0, 300));
        return 0;
    }
    return 2;
}
