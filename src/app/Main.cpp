#include "playback/Media.h"
#include "overlay/Renderer.h"
#include "overlay/ToolbarHover.h"
#include "overlay/Delivery.h"
#include "lyrics/Guard.h"
#include <atomic>
#include <mutex>
#include "app/Settings.h"
#include <deque>
#include <windowsx.h>
#include <thread>
#include <cstdio>
#include <shellapi.h>
#include <algorithm>
using namespace lyrics;

namespace {
constexpr UINT refreshMsg = WM_APP + 10, trayMsg = WM_APP + 11;
struct Packet {
    View view;
    uint64_t epoch{};
    int64_t pos{};
    Mode mode{};
    bool show{}, playing{};
    int64_t duration{};
    bool seek{};
    int tint = -1;
};
class Window {
  public:
    HWND hwnd{};
    std::unique_ptr<Renderer> renderer;
    std::mutex lock;
    Packet current{};
    View shown{};
    std::atomic_bool stopping{}, hidden{};
    std::atomic_int permission{-1}, wheel{};
    std::atomic_uint64_t generation{};
    uint64_t lastEpoch{}, anim{};
    bool qa{}, demo{}, shownOnce{};
    FILE *log{};
    NOTIFYICONDATAW nid{};
    uint64_t started = GetTickCount64(), second = started;
    int stats[4] = {-1, -1, -1, 0}, drawn{};
    Preferences prefs;
    std::atomic_int lag{}, command{-1};
    std::atomic_bool useCover{}, translate{true};
    HWND editor{};
    ToolbarHover toolbar;
    bool hotkey{}, sizing{};
    int hover = -1;
    uint64_t began{}, pauseFrame{};
    UINT taskbar = RegisterWindowMessage(L"TaskbarCreated");
    void notify(const wchar_t *text) {
        nid.uFlags |= NIF_INFO;
        wcscpy_s(nid.szInfoTitle, L"Apple Music 桌面歌词");
        wcsncpy_s(nid.szInfo, text, _TRUNCATE);
        nid.dwInfoFlags = NIIF_INFO;
        Shell_NotifyIcon(NIM_MODIFY, &nid);
        nid.uFlags &= ~NIF_INFO;
    }
    void persist() {
        if (!demo && !qa && !savePrefs(prefs))
            notify(L"无法保存设置，请检查本地应用数据目录。");
    }
    RECT bounded(RECT r) {
        MONITORINFO m{sizeof(m)};
        GetMonitorInfo(MonitorFromRect(&r, MONITOR_DEFAULTTONEAREST), &m);
        return fit(r, m.rcWork, hwnd ? GetDpiForWindow(hwnd) : GetDpiForSystem());
    }
    void place(RECT r) {
        r = bounded(r);
        SetWindowPos(hwnd, nullptr, r.left, r.top, r.right - r.left, r.bottom - r.top,
                     SWP_NOZORDER | SWP_NOACTIVATE);
    }
    void remember() {
        RECT r{};
        GetWindowRect(hwnd, &r);
        prefs.left = r.left;
        prefs.top = r.top;
        int dpi = GetDpiForWindow(hwnd);
        prefs.width = MulDiv(r.right - r.left, 96, dpi);
        prefs.height = MulDiv(r.bottom - r.top, 96, dpi);
        prefs.placed = true;
        persist();
    }
    void repaint() {
        if (!renderer || (!shownOnce && !editor))
            return;
        auto now = GetTickCount64();
        auto &r = *renderer;
        r.locked = prefs.locked;
        r.hover = hover;
        r.delay = lag;
        r.elapsed = (pauseFrame ? pauseFrame : now) - began;
        float t = anim ? std::min(1.f, (now - anim) / 220.f) : 1.f;
        if (t >= 1)
            anim = 0;
        if (editor && !shownOnce)
            r.draw({L"晚风吹过街角的灯", L"影子落在窗前", true});
        else if (lastEpoch == generation) {
            if (shown.secondary == L"正在载入歌词…" && r.playing && r.theme.motion) {
                View pending = shown;
                pending.secondary = L"正在载入歌词" + std::wstring(1 + (r.elapsed / 350) % 3, L'·');
                r.draw(pending);
            } else
                r.draw(shown, 7.f * r.theme.motion / 65.f * (1 - t) * (1 - t));
        }
        if (now - second >= 1000) {
            second = now;
            drawn = 0;
        }
        stats[3] = std::max(stats[3], ++drawn);
        if (anim || r.bar != (toolbar.open ? 1.f : 0.f))
            SetTimer(hwnd, 1, 17, nullptr);
        else if (r.marquee && r.playing)
            SetTimer(hwnd, 1, 34, nullptr);
        else if (shownOnce && shown.secondary == L"正在载入歌词…" && r.playing && r.theme.motion)
            SetTimer(hwnd, 1, 350, nullptr);
        else
            KillTimer(hwnd, 1);
    }
    bool trayAvailable{};
    void addTray() {
        trayAvailable = Shell_NotifyIcon(NIM_ADD, &nid) != FALSE;
        if (trayAvailable)
            KillTimer(hwnd, 3);
        else
            SetTimer(hwnd, 3, 3500, nullptr);
        if (prefs.locked && !lockAllowed(true, trayAvailable, hotkey)) {
            prefs.locked = false;
            cancelToolbar();
            repaint();
        }
    }
    void cancelToolbar() {
        toolbar.leave();
        SetWindowLongPtr(hwnd, GWL_EXSTYLE, layerStyle(true));
        hover = -1;
        renderer->bar = 0;
    }
    void samplePointer() {
        if (sizing || prefs.locked || hidden || !shownOnce)
            return;
        POINT pt{};
        RECT box{};
        const bool inside = GetCursorPos(&pt) && GetWindowRect(hwnd, &box) && PtInRect(&box, pt);
        if (!inside && !toolbar.tracking)
            return;
        bool held = inside && ((GetAsyncKeyState(VK_LBUTTON) | GetAsyncKeyState(VK_RBUTTON) |
                                GetAsyncKeyState(VK_MBUTTON)) &
                               0x8000);
        const bool wasOpen = toolbar.open;
        toolbar.update(pt, GetTickCount64(), prefs.hoverMs, inside, held,
                       MulDiv(3, GetDpiForWindow(hwnd), 96));
        if (wasOpen == toolbar.open)
            return;
        if (toolbar.open) {
            ScreenToClient(hwnd, &pt);
            hover = pick(pt);
            renderer->bar = .16f;
            repaint();
            SetWindowLongPtr(hwnd, GWL_EXSTYLE, layerStyle(false));
            TRACKMOUSEEVENT watch{sizeof(watch), TME_LEAVE, hwnd, 0};
            TrackMouseEvent(&watch);
        } else {
            SetWindowLongPtr(hwnd, GWL_EXSTYLE, layerStyle(true));
            hover = -1;
            SetTimer(hwnd, 1, 17, nullptr);
        }
    }
    void toggle() {
        if (!prefs.locked && !lockAllowed(true, trayAvailable, hotkey)) {
            MessageBoxW(hwnd, L"托盘和解锁快捷键暂时不可用，请稍后再试。", L"无法锁定",
                        MB_ICONINFORMATION);
            return;
        }
        prefs.locked = !prefs.locked;
        cancelToolbar();
        persist();
        repaint();
        if (prefs.locked)
            notify(hotkey ? L"已锁定。按 Ctrl + Alt + L 或点托盘图标解锁。"
                          : L"快捷键被占用，请点托盘图标解锁。");
    }
    void settings() {
        if (editor) {
            ShowWindow(editor, SW_RESTORE);
            SetForegroundWindow(editor);
            return;
        }
        editor = editStyle(GetModuleHandle(nullptr), prefs.theme, prefs.hoverMs,
                           [this](const Theme &t, int hoverMs, bool closed, bool apply) {
                               if (closed) {
                                   editor = nullptr;
                                   if (apply) {
                                       prefs.theme = t;
                                       if (prefs.hoverMs != hoverMs)
                                           cancelToolbar();
                                       prefs.hoverMs = hoverMs;
                                       persist();
                                   }
                               }
                               renderer->theme = closed ? prefs.theme : t;
                               useCover = renderer->theme.cover;
                               if (closed)
                                   onFrame();
                               repaint();
                           });
        if (editor) {
            repaint();
            ShowWindow(hwnd, SW_SHOWNOACTIVATE);
        }
    }
    void setDelay(int value) {
        prefs.delay = delayMs(value);
        lag = prefs.delay;
        persist();
        repaint();
    }
    int pick(POINT pt) {
        RECT r{};
        GetClientRect(hwnd, &r);
        if (pt.y < 0 || pt.y >= MulDiv(34, GetDpiForWindow(hwnd), 96))
            return -1;
        return commandAt(pt.x, r.right);
    }
    void action(int id, int x) {
        if (id == 8) {
            auto a = appleWindow();
            if (a) {
                if (IsIconic(a))
                    ShowWindowAsync(a, SW_RESTORE);
                SetForegroundWindow(a);
            }
            return;
        }
        if (id == 9) {
            settings();
            return;
        }
        if (id == 10) {
            toggle();
            return;
        }
        if (id == 11) {
            hidden = true;
            onFrame();
            return;
        }
        if (id == 7) {
            HMENU menu = CreatePopupMenu();
            for (int n : {0, 50, 100, 150, 200, 250, 300, 400, 500, 750, 1000, 1500, 2000, 3000}) {
                auto label = L"延后 " + std::to_wstring(n) + L" 毫秒";
                AppendMenu(menu, MF_STRING | (lag == n ? MF_CHECKED : 0), n + 1, label.c_str());
            }
            POINT p;
            GetCursorPos(&p);
            int sel = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON, p.x, p.y, 0, hwnd, nullptr);
            DestroyMenu(menu);
            if (sel)
                setDelay(sel - 1);
            return;
        }
        if (id == 3) {
            notify(L"无法确认当前喜爱状态，未更改资料库。");
            return;
        }
        if (demo)
            return;
        if (id == 6) {
            if (!renderer->seek) {
                notify(L"当前会话仅支持显示进度。");
                return;
            }
            RECT r;
            GetClientRect(hwnd, &r);
            command = 6000 + std::clamp((x * 12 - r.right * 6) * 1000 / r.right, 0L, 999L);
        } else
            command = id * 1000;
    }
    void present(const View &view, uint64_t epoch) {
        if (epoch != generation.load())
            return;
        bool changed = epoch != lastEpoch;
        if (!changed && shownOnce && shown == view)
            return;
        if (changed || !view.highlight) {
            KillTimer(hwnd, 1);
            anim = 0;
        }
        bool move =
            view.highlight && shownOnce && !changed && view.index >= 0 && view.index != shown.index;
        lastEpoch = epoch;
        shown = view;
        shownOnce = true;
        began = GetTickCount64();
        pauseFrame = renderer->playing ? 0 : began;
        anim = move && renderer->theme.motion ? began : 0;
        repaint();
        ShowWindow(hwnd, SW_SHOWNOACTIVATE);
        if (stats[1] < 0)
            stats[1] = int(GetTickCount64() - started);
        if (view.highlight && stats[2] < 0)
            stats[2] = int(GetTickCount64() - started);
    }
    void onFrame() {
        Packet p;
        {
            std::lock_guard guard(lock);
            p = current;
        }
        if (p.epoch != generation)
            return;
        if (!p.show || hidden) {
            if (!shownOnce && editor && IsWindowVisible(hwnd))
                return;
            shownOnce = false;
            cancelToolbar();
            KillTimer(hwnd, 1);
            if (editor) {
                repaint();
                ShowWindow(hwnd, SW_SHOWNOACTIVATE);
            } else
                ShowWindow(hwnd, SW_HIDE);
            return;
        }
        bool update = (toolbar.open && renderer->pos / 1000 != p.pos / 1000) ||
                      renderer->cover != p.tint || renderer->playing != p.playing;
        if (p.playing && pauseFrame) {
            began += GetTickCount64() - pauseFrame;
            pauseFrame = 0;
        }
        if (!p.playing && !pauseFrame)
            pauseFrame = GetTickCount64();
        renderer->playing = p.playing;
        renderer->duration = p.duration;
        renderer->pos = p.pos;
        renderer->seek = p.seek;
        renderer->cover = p.tint;
        const bool changed = !shownOnce || p.view != shown || p.epoch != lastEpoch;
        present(p.view, p.epoch);
        if (!changed && update)
            repaint();
        if (log && changed && lastEpoch == p.epoch && shown == p.view) {
            fprintf(log, "%llu,%llu,%lld,%d,%d,%d,%d,1\n", GetTickCount64(), p.epoch, p.pos,
                    p.view.index, int(p.mode), p.playing, int(p.view.highlight));
            fflush(log);
        }
    }
    void post(Packet p) {
        {
            std::lock_guard guard(lock);
            current = std::move(p);
        }
        PostMessageW(hwnd, refreshMsg, 0, 0);
    }
    void worker() {
        winrt::init_apartment();
        Session session;
        Locator locator;
        TailTimeline tail;
        int tailAdjust = 0;
        Delivery delivery;
        SeekGuard scrolling;
        FollowThrough lines;
        uint64_t pauseAt = 0, lastValid = 0;
        Absence absence;
        auto closeIfGone = [&]() {
            if (!absence.expired(appleWindow() != nullptr, GetTickCount64()))
                return false;
            PostMessage(hwnd, WM_CLOSE, 0, 0);
            return true;
        };
        int manualRow = 0, previousRow = 0;
        while (!stopping) {
            try {
                Media media;
                Reader reader;
                std::deque<std::pair<uint64_t, View>> queue;
                View delayed;
                int oldDelay = 0;
                bool seekable = false;
                uint64_t capabilities = 0;
                while (!stopping) {
                    auto s = session.apply(media.poll());
                    generation = s.epoch;
                    int request = command.exchange(-1);
                    if (request >= 0) {
                        bool ok = false;
                        if (!s.clearRows && s.active && !media.pending()) {
                            int id = request / 1000, value = request % 1000;
                            if (id == 6 && !media.seekable())
                                ok = reader.scrubber(s.duration, value);
                            else
                                ok = media.command(id, value);
                        }
                        if (!ok)
                            PostMessage(hwnd, WM_APP + 12, 0, 0);
                    }
                    if (s.active && (s.clearRows || s.tick >= capabilities)) {
                        if (closeIfGone())
                            return;
                        seekable = media.seekable() || (!hidden && reader.scrubber(s.duration));
                        capabilities = s.tick + (seekable ? 6000 : 2500);
                    }
                    if (s.clearRows || s.relocate || hidden || !s.playing) {
                        queue.clear();
                        delayed = {};
                    }
                    if (!s.active) {
                        if (closeIfGone())
                            return;
                    }
                    if (s.clearRows) {
                        wheel = 0;
                        manualRow = previousRow = 0;
                        locator = {};
                        post({{s.title, L"正在载入歌词…"},
                              s.epoch,
                              s.position,
                              Mode::Loading,
                              s.playing,
                              s.playing});
                    }
                    if (s.playing || s.clearRows)
                        pauseAt = 0;
                    if (!s.playing && !pauseAt)
                        pauseAt = GetTickCount64();
                    bool show = visible(s.active, hidden, pauseAt ? GetTickCount64() - pauseAt : 0);
                    if (!s.playing && s.active && !s.relocate && !hidden) {
                        Packet paused;
                        {
                            std::lock_guard guard(lock);
                            paused = current;
                        }
                        if (paused.epoch == s.epoch) {
                            paused.show = show && paused.show;
                            paused.playing = false;
                            post(std::move(paused));
                            Sleep(250);
                            continue;
                        }
                    }
                    auto frame = reader.read(s, permission, hidden);
                    if (media.pending())
                        continue;
                    auto row = locator.locate(frame, s);
                    auto estimate = tail.update(frame, s, row);
                    if (!estimate || s.relocate)
                        tailAdjust = 0;
                    if (estimate) {
                        const int base = int(*estimate);
                        tailAdjust = std::clamp(tailAdjust + wheel.exchange(0), -base,
                                                int(frame.rows.size()) - base - 1);
                        row = size_t(base + tailAdjust);
                    }
                    if (!delivery.accept(frame.epoch, s.epoch, s.position, frame.scroll, s.tick,
                                         s.relocate))
                        row.reset();
                    if (!scrolling.confirm(row ? int(*row) : -1, s.tick, s.relocate))
                        row.reset();
                    if (s.relocate) {
                        lastValid = 0;
                        manualRow = 0;
                    }
                    row = lines.select(row, s.tick, s.relocate || !canBridge(frame));
                    if (row)
                        lastValid = s.tick;
                    if (!row && canBridge(frame) && lastValid &&
                        transitionWait(int(s.tick - lastValid), true, s.relocate)) {
                        Sleep(26);
                        continue;
                    }
                    if (!row)
                        lastValid = 0;
                    if (row) {
                        previousRow = static_cast<int>(*row);
                        manualRow = previousRow;
                        wheel = 0;
                    }
                    const bool browsing =
                        frame.mode == Mode::Text || (!row && !estimate && !frame.manual &&
                                                     frame.mode == Mode::Timed && frame.scroll >= 99.99);
                    if (browsing && !frame.rows.empty()) {
                        frame.mode = Mode::Text;
                        manualRow =
                            std::clamp(manualRow + wheel.exchange(0), 0, int(frame.rows.size()) - 1);
                        row = static_cast<size_t>(manualRow);
                    }
                    View v = compose(frame, row, translate);
                    const bool projected = estimate.has_value() && row.has_value();
                    if (projected) {
                        v.primary = L"≈ " + v.primary;
                        v.highlight = false;
                        v.scrollable = true;
                    }
                    if (frame.mode == Mode::Timed && !row) {
                        if (frame.manual)
                            v.secondary = L"正在浏览歌词";
                        else if (frame.scroll == 0)
                            v.secondary = L"正在定位歌词…";
                        else if (frame.scroll >= 99.99)
                            v.secondary = L"正在定位末段歌词…";
                    }
                    const int wait = lag;
                    if (wait != oldDelay || (!v.highlight && !projected)) {
                        queue.clear();
                        delayed = {};
                        oldDelay = wait;
                    }
                    if (wait && (v.highlight || projected) && s.playing) {
                        if ((queue.empty() ? delayed : queue.back().second) != v)
                            queue.emplace_back(s.tick + wait, v);
                        while (!queue.empty() && queue.front().first <= s.tick) {
                            delayed = std::move(queue.front().second);
                            queue.pop_front();
                        }
                        v = delayed.primary.empty() ? View{s.title, s.artist} : delayed;
                    }
                    post({std::move(v), s.epoch, s.position, frame.mode, show, s.playing, s.duration,
                          canSeek(s.duration, seekable), media.cover(useCover)});
                    Sleep(s.playing && !hidden ? 34 : 300);
                }
            } catch (...) {
                if (closeIfGone())
                    return;
                auto s = session.apply({});
                generation = s.epoch;
                post({{}, s.epoch});
                Sleep(700);
            }
        }
    }
    void setConsent(int choice) {
        permission = choice;
        prefs.permission = choice;
        persist();
    }
    void popup() {
        HMENU menu = CreatePopupMenu();
        AppendMenuW(menu, MF_STRING, 1, hidden ? L"显示桌面歌词" : L"隐藏桌面歌词");
        AppendMenuW(menu, MF_STRING | (permission == 1 ? MF_CHECKED : 0), 2,
                    L"允许自动打开前台歌词面板");
        AppendMenuW(menu, MF_STRING | (prefs.locked ? MF_CHECKED : 0), 4,
                    hotkey ? L"锁定穿透\tCtrl+Alt+L" : L"锁定穿透（快捷键被占用）");
        AppendMenuW(menu, MF_STRING, 5, L"歌词外观…");
        AppendMenuW(menu, MF_STRING, 6, L"恢复默认位置和尺寸");
        AppendMenuW(menu, MF_STRING | (translate ? MF_CHECKED : 0), 7, L"有官方中文译文时优先显示");
        AppendMenuW(menu, MF_STRING, 8, L"歌词延后…");
        AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(menu, MF_STRING, 3, L"退出");
        POINT pt{};
        GetCursorPos(&pt);
        SetForegroundWindow(hwnd);
        auto id = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON, pt.x, pt.y, 0, hwnd, nullptr);
        DestroyMenu(menu);
        if (id == 1) {
            hidden = !hidden;
            onFrame();
        }
        if (id == 2)
            setConsent(permission == 1 ? 0 : 1);
        if (id == 4)
            toggle();
        if (id == 5)
            settings();
        if (id == 6) {
            prefs.placed = false;
            prefs.width = 890;
            prefs.height = 154;
            place(initial());
            persist();
        }
        if (id == 7) {
            prefs.translate = !prefs.translate;
            translate = prefs.translate;
            persist();
        }
        if (id == 8)
            action(7, 0);
        if (id == 3)
            PostMessage(hwnd, WM_CLOSE, 0, 0);
    }
    LRESULT message(UINT msg, WPARAM w, LPARAM l) {
        if (msg == taskbar && taskbar) {
            addTray();
            return 0;
        }
        switch (msg) {
        case WM_APP + 13:
            return w < 4 ? stats[w] : -1;
        case WM_APP + 12:
            notify(L"Apple Music 未接受这次操作。");
            return 0;
        case WM_HOTKEY:
            if (w == 1)
                toggle();
            return 0;
        case WM_DISPLAYCHANGE: {
            RECT r{};
            GetWindowRect(hwnd, &r);
            place(r);
            remember();
            return 0;
        }
        case WM_DPICHANGED:
            place(*reinterpret_cast<RECT *>(l));
            repaint();
            return 0;
        case WM_SIZE:
            repaint();
            return 0;
        case WM_ENTERSIZEMOVE:
            sizing = true;
            break;
        case WM_EXITSIZEMOVE:
            sizing = false;
            remember();
            repaint();
            return 0;
        case WM_GETMINMAXINFO: {
            auto *mi = (MINMAXINFO *)l;
            auto dpi = GetDpiForWindow(hwnd);
            mi->ptMinTrackSize = {MulDiv(490, dpi, 96), MulDiv(128, dpi, 96)};
            mi->ptMaxTrackSize.y = MulDiv(540, dpi, 96);
            return 0;
        }
        case WM_NCHITTEST: {
            if (toolbar.passThrough(prefs.locked))
                return HTTRANSPARENT;
            POINT pt{GET_X_LPARAM(l), GET_Y_LPARAM(l)};
            ScreenToClient(hwnd, &pt);
            RECT r{};
            GetClientRect(hwnd, &r);
            int edge = MulDiv(6, GetDpiForWindow(hwnd), 96);
            bool left = pt.x<edge, right = pt.x> r.right - edge;
            if (pt.y >= r.bottom - edge)
                return left ? HTBOTTOMLEFT : right ? HTBOTTOMRIGHT : HTBOTTOM;
            if (pt.y < edge / 2)
                return left ? HTTOPLEFT : right ? HTTOPRIGHT : HTTOP;
            return left ? HTLEFT : right ? HTRIGHT : HTCLIENT;
        }
        case WM_MOUSEMOVE: {
            if (toolbar.passThrough(prefs.locked))
                return 0;
            int i = pick({GET_X_LPARAM(l), GET_Y_LPARAM(l)});
            if (hover != i) {
                hover = i;
                repaint();
            }
            return 0;
        }
        case WM_MOUSELEAVE:
            samplePointer();
            return 0;
        case WM_CLOSE:
            stopping = true;
            PostQuitMessage(0);
            return 0;
        case refreshMsg:
            onFrame();
            samplePointer();
            return 0;
        case WM_TIMER:
            if (w == 4 && demo) {
                samplePointer();
                return 0;
            }
            if (w == 3) {
                addTray();
                return 0;
            }
            if (w == 2)
                PostMessage(hwnd, WM_CLOSE, 0, 0);
            else if (w == 1) {
                if (renderer->bar != (toolbar.open ? 1.f : 0.f))
                    renderer->bar = std::clamp(renderer->bar + (toolbar.open ? .16f : -.12f), 0.f, 1.f);
                repaint();
            }
            return 0;
        case WM_LBUTTONDOWN: {
            if (toolbar.passThrough(prefs.locked))
                return 0;
            int i = pick({GET_X_LPARAM(l), GET_Y_LPARAM(l)});
            if (i >= 0 && toolbar.canClick(renderer->bar)) {
                action(i, GET_X_LPARAM(l));
                return 0;
            }
            Mode mode;
            {
                std::lock_guard guard(lock);
                mode = current.mode;
            }
            if (mode == Mode::Ask) {
                setConsent(MessageBoxW(hwnd,
                                       L"在 Apple Music "
                                       L"窗口可见时，允许自动打开右侧歌词面板吗？\n\n选择“否”时仅在最小"
                                       L"化后自动打开。可在托盘菜单修改。",
                                       L"桌面歌词", MB_YESNO | MB_ICONQUESTION) == IDYES
                               ? 1
                               : 0);
            } else {
                ReleaseCapture();
                POINT p{};
                GetCursorPos(&p);
                SendMessage(hwnd, WM_NCLBUTTONDOWN, HTCAPTION, MAKELPARAM(p.x, p.y));
            }
            return 0;
        }
        case WM_RBUTTONUP:
            if (!toolbar.passThrough(prefs.locked))
                popup();
            return 0;
        case trayMsg:
            if (l == WM_RBUTTONUP || l == WM_LBUTTONUP)
                popup();
            return 0;
        case WM_MOUSEWHEEL:
            if (!toolbar.passThrough(prefs.locked) && shown.scrollable)
                wheel += GET_WHEEL_DELTA_WPARAM(w) > 0 ? -1 : 1;
            return 0;
        case WM_MOUSEACTIVATE:
            return MA_NOACTIVATE;
        }
        return DefWindowProc(hwnd, msg, w, l);
    }
    static LRESULT CALLBACK proc(HWND h, UINT m, WPARAM w, LPARAM l) {
        auto self = reinterpret_cast<Window *>(GetWindowLongPtr(h, GWLP_USERDATA));
        if (!self)
            return DefWindowProc(h, m, w, l);
        try {
            return self->message(m, w, l);
        } catch (...) {
            PostQuitMessage(4);
            return 0;
        }
    }
    RECT initial() {
        RECT a{};
        SystemParametersInfo(SPI_GETWORKAREA, 0, &a, 0);
        auto dpi = hwnd && prefs.placed ? GetDpiForWindow(hwnd) : GetDpiForSystem();
        int w = sizeAt(prefs.width, dpi), h = sizeAt(prefs.height, dpi);
        int left = prefs.placed ? prefs.left : (a.left + a.right - w) / 2,
            top = prefs.placed ? prefs.top : a.bottom - h - 25;
        return bounded({left, top, left + w, top + h});
    }
    int run(HINSTANCE inst, unsigned seconds) {
        WNDCLASSW wc{};
        wc.hInstance = inst;
        wc.lpfnWndProc = proc;
        wc.lpszClassName = demo ? L"AMLyrics.Demo" : L"AMLyrics.Layer";
        wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
        RegisterClassW(&wc);
        if (!qa && !demo)
            prefs = loadPrefs();
        if (!qa)
            permission = prefs.permission;
        lag = prefs.delay;
        useCover = prefs.theme.cover;
        translate = prefs.translate;
        auto rect = initial();
        hwnd = CreateWindowEx(layerStyle(true), wc.lpszClassName, L"Apple Music 桌面歌词", WS_POPUP,
                              rect.left, rect.top, rect.right - rect.left, rect.bottom - rect.top,
                              nullptr, nullptr, inst, nullptr);
        if (!hwnd)
            return 3;
        if (prefs.placed)
            place(initial());
        SetWindowLongPtr(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
        renderer = std::make_unique<Renderer>(hwnd);
        renderer->theme = prefs.theme;
        hotkey = !demo && RegisterHotKey(hwnd, 1, MOD_CONTROL | MOD_ALT | MOD_NOREPEAT, 'L') != 0;
        nid.cbSize = sizeof(nid);
        nid.hWnd = hwnd;
        nid.uID = 1;
        nid.uFlags = NIF_MESSAGE | NIF_TIP | NIF_ICON;
        nid.uCallbackMessage = trayMsg;
        nid.hIcon = LoadIcon(inst, MAKEINTRESOURCE(101));
        if (!nid.hIcon)
            nid.hIcon = LoadIcon(nullptr, IDI_APPLICATION);
        wcscpy_s(nid.szTip, L"Apple Music 桌面歌词");
        addTray();
        if (!hotkey && !qa && !demo)
            notify(L"Ctrl + Alt + L 被占用，可通过托盘菜单解除锁定。");
        stats[0] = int(GetTickCount64() - started);
        if (seconds)
            SetTimer(hwnd, 2, seconds * 1000, nullptr);
        std::thread thread;
        if (demo) {
            SetTimer(hwnd, 4, 50, nullptr);
            current = {
                {L"晚风吹过街角的灯", L"影子落在窗前", true}, 0, 32000, Mode::Timed, true, true, 180000};
            onFrame();
        } else
            thread = std::thread(&Window::worker, this);
        MSG m{};
        while (GetMessage(&m, nullptr, 0, 0) > 0) {
            if (editor && IsDialogMessage(editor, &m))
                continue;
            TranslateMessage(&m);
            DispatchMessage(&m);
        }
        stopping = true;
        if (thread.joinable())
            thread.join();
        if (editor)
            DestroyWindow(editor);
        if (hotkey)
            UnregisterHotKey(hwnd, 1);
        Shell_NotifyIcon(NIM_DELETE, &nid);
        if (log)
            fclose(log);
        renderer.reset();
        DestroyWindow(hwnd);
        return static_cast<int>(m.wParam);
    }
};
} // namespace
int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, PWSTR args, int) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    HANDLE one = CreateMutex(nullptr, FALSE,
                             wcscmp(args, L"--demo") == 0 ? L"Local\\AppleMusicLyrics.Demo"
                                                          : L"Local\\AppleMusicLyrics.Overlay.v1");
    if (!one || GetLastError() == ERROR_ALREADY_EXISTS)
        return 0;
    winrt::init_apartment(winrt::apartment_type::single_threaded);
    Window app;
    unsigned seconds = 0;
    if (wcsncmp(args, L"--probe ", 8) == 0) {
        app.qa = true;
        app.permission = 1;
        seconds = std::clamp(_wtoi(args + 8), 1, 3600);
        _wfopen_s(&app.log, L"work\\qa\\present.csv", L"w");
    }
    if (wcscmp(args, L"--demo") == 0) {
        app.demo = true;
        seconds = 12;
    }

    return app.run(inst, seconds);
}
