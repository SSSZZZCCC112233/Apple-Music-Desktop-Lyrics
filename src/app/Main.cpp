#include "playback/Media.h"
#include "playback/Favorite.h"
#include "overlay/Renderer.h"
#include "overlay/ToolbarHover.h"
#include "overlay/Delivery.h"
#include "lyrics/Guard.h"
#include "lyrics/Sources.h"
#include <commdlg.h>
#include <atomic>
#include <mutex>
#include "app/Settings.h"
#include "app/Startup.h"
#include <deque>
#include <windowsx.h>
#include <thread>
#include <future>
#include <cstdio>
#include <shellapi.h>
#include <algorithm>
#include <cmath>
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
    Cover art;
    int timingSource{};
    int correction{};
};
class Window {
  public:
    HWND hwnd{};
    std::unique_ptr<Renderer> renderer;
    std::mutex lock;
    Packet current{};
    View shown{}, departing{};
    HWND barWindow{};
    Controls geometry;
    bool more{}, menuActive{}, allowMotion{true}, adjusting{};
    int dragging = -1, dragValue{}, colorStart{}, colorEnd{}, startHeight{};
    LONG restTop{};
    RECT beforeMove{};
    uint64_t colorBegan{};
    std::atomic_int volumeRequest{-2};
    std::atomic_bool stopping{}, hidden{};
    std::atomic_int permission{-1}, wheel{};
    std::atomic_uint64_t generation{};
    std::atomic_uint64_t favoriteRequest{};
    uint64_t lastEpoch{}, anim{};
    bool qa{}, demo{}, shownOnce{};
    FILE *log{};
    NOTIFYICONDATAW nid{};
    uint64_t started = GetTickCount64(), second = started;
    int stats[4] = {-1, -1, -1, 0}, drawn{};
    Preferences prefs;
    std::atomic_int lag{}, command{-1};
    std::atomic_bool englishUI{}, useCover{}, translate{true}, online{}, appleTiming{};
    std::atomic<SourceState> source{SourceState::Native};
    std::filesystem::path pendingFile;
    std::atomic_bool pendingSource{};
    uint64_t fileEpoch{};
    HWND editor{};
    ToolbarHover toolbar;
    bool hotkey{}, sizing{};
    int hover = -1;
    UINT taskbar = RegisterWindowMessage(L"TaskbarCreated");
    bool dirtyPrefs{};
    const wchar_t *tr(const wchar_t *zh, const wchar_t *en) const { return englishUI.load() ? en : zh; }
    void notify(const wchar_t *text) {
        nid.uFlags |= NIF_INFO;
        wcscpy_s(nid.szInfoTitle, tr(L"Apple Music 桌面歌词", L"Apple Music Desktop Lyrics"));
        wcsncpy_s(nid.szInfo, text, _TRUNCATE);
        nid.dwInfoFlags = NIIF_INFO;
        Shell_NotifyIcon(NIM_MODIFY, &nid);
        nid.uFlags &= ~NIF_INFO;
    }
    void persist() {
        KillTimer(hwnd, 5);
        dirtyPrefs = false;
        if (editor)
            InvalidateRect(editor, nullptr, FALSE);
        if (!demo && !qa && !savePrefs(prefs))
            notify(tr(L"无法保存设置，请检查本地应用数据目录。",
                      L"Could not save settings. Check the local app data folder."));
    }
    RECT bounded(RECT r) {
        MONITORINFO m{sizeof(m)};
        GetMonitorInfo(MonitorFromRect(&r, MONITOR_DEFAULTTONEAREST), &m);
        return fit(r, m.rcWork, hwnd ? GetDpiForWindow(hwnd) : GetDpiForSystem());
    }
    void place(RECT r) {
        r = bounded(r);
        restTop = r.top;
        adjusting = true;
        SetWindowPos(hwnd, nullptr, r.left, r.top, r.right - r.left, r.bottom - r.top,
                     SWP_NOZORDER | SWP_NOACTIVATE);
        adjusting = false;
    }
    void remember() {
        RECT r{};
        GetWindowRect(hwnd, &r);
        prefs.left = r.left;
        const bool resized = (r.bottom - r.top) != (beforeMove.bottom - beforeMove.top);
        int normal = sizeAt(prefs.height, GetDpiForWindow(hwnd));
        restTop = resized ? r.top : r.top + (r.bottom - r.top - normal) / 2;
        prefs.top = restTop;
        int dpi = GetDpiForWindow(hwnd);
        prefs.width = MulDiv(r.right - r.left, 96, dpi);
        if (resized)
            prefs.height = MulDiv(r.bottom - r.top, 96, dpi);
        prefs.placed = true;
        persist();
    }
    RECT workArea(RECT r) const {
        MONITORINFO m{sizeof(m)};
        if (GetMonitorInfo(MonitorFromRect(&r, MONITOR_DEFAULTTONEAREST), &m))
            return m.rcWork;
        SystemParametersInfo(SPI_GETWORKAREA, 0, &m.rcWork, 0);
        return m.rcWork;
    }
    void arrange(const View &v, float t) {
        if (sizing || adjusting)
            return;
        RECT rc{};
        GetWindowRect(hwnd, &rc);
        const auto work = workArea(rc);
        const float scale = GetDpiForWindow(hwnd) / 96.f;
        int w = rc.right - rc.left;
        float wanted = renderer->height(w / scale, v);
        const int normal = std::lround(prefs.height * scale);
        int h = std::min<int>(work.bottom - work.top, std::max(normal, int(std::ceil(wanted * scale))));
        if (t < 1 && startHeight > 0)
            h += int(std::lround((startHeight - h) * (1 - t) * (1 - t)));
        h = std::clamp(h, 1, int(work.bottom - work.top));
        int top = std::clamp(int(restTop) + (normal - h) / 2, int(work.top), int(work.bottom) - h);
        if (h == rc.bottom - rc.top && top == rc.top)
            return;
        adjusting = true;
        SetWindowPos(hwnd, nullptr, rc.left, top, w, h, SWP_NOZORDER | SWP_NOACTIVATE);
        adjusting = false;
    }
    void paintBar() {
        if (!barWindow || !renderer)
            return;
        auto &r = *renderer;
        if (r.bar <= 0 || prefs.locked || !shownOnce || sizing) {
            ShowWindow(barWindow, SW_HIDE);
            return;
        }
        RECT anchor = r.content;
        if (IsRectEmpty(&anchor))
            GetWindowRect(hwnd, &anchor);
        geometry = controlsFor(anchor, workArea(anchor), GetDpiForWindow(hwnd), more);
        r.hover = hover;
        r.delay = lag;
        auto pos = r.pos;
        auto volume = r.volume;
        if (dragging == 6)
            r.pos = dragValue * r.duration / 1000;
        if (dragging == 13)
            r.volume = dragValue;
        r.drawBar(barWindow, geometry);
        r.pos = pos;
        r.volume = volume;
        if (!IsWindowVisible(barWindow))
            ShowWindow(barWindow, SW_SHOWNOACTIVATE);
    }
    void repaint() {
        if (!renderer || !shownOnce || adjusting || lastEpoch != generation)
            return;
        const auto now = GetTickCount64();
        auto &r = *renderer;
        r.locked = prefs.locked;
        const float t = anim ? std::min(1.f, (now - anim) / 215.f) : 1.f;
        if (t >= 1)
            anim = 0;
        if (colorBegan) {
            float fade = std::min(1.f, (now - colorBegan) / 320.f);
            r.tone = mixRGB(colorStart, colorEnd, fade);
            if (fade >= 1)
                colorBegan = 0;
        }
        arrange(shown, t);
        r.draw(shown, anim ? &departing : nullptr, t);
        paintBar();
        if (now - second >= 1000) {
            second = now;
            drawn = 0;
        }
        stats[3] = std::max(stats[3], ++drawn);
        armAnimation();
    }
    void armAnimation() {
        if (shownOnce && (anim || colorBegan || renderer->bar != (toolbar.open ? 1.f : 0.f) ||
                          (more && renderer->moreAlpha < 1)))
            SetTimer(hwnd, 1, 17, nullptr);
        else
            KillTimer(hwnd, 1);
    }
    void animationTick() {
        auto &r = *renderer;
        r.bar = std::clamp(r.bar + (toolbar.open ? .18f : -.2f), 0.f, 1.f);
        r.moreAlpha = std::min(1.f, r.moreAlpha + .18f);
        if (anim || colorBegan)
            repaint();
        else {
            paintBar();
            armAnimation();
        }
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
        if (barWindow && GetCapture() == barWindow)
            ReleaseCapture();
        dragging = hover = -1;
        more = false;
        renderer->bar = 0;
        SetWindowLongPtr(hwnd, GWL_EXSTYLE, layerStyle(true));
        if (barWindow) {
            SetWindowLongPtr(barWindow, GWL_EXSTYLE, layerStyle(true));
            ShowWindow(barWindow, SW_HIDE);
        }
    }
    void samplePointer() {
        if (sizing || prefs.locked || hidden || !shownOnce || dragging >= 0 || menuActive)
            return;
        POINT pt{};
        RECT box{};
        bool inside = GetCursorPos(&pt) && GetWindowRect(hwnd, &box) &&
                      (PtInRect(&box, pt) || (toolbar.open && geometry.bridges(pt)));
        if (inside && editor && IsWindowVisible(editor) && !IsIconic(editor)) {
            RECT settingsRect{};
            if (GetWindowRect(editor, &settingsRect) && PtInRect(&settingsRect, pt))
                inside = false;
        }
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
        hover = -1;
        if (toolbar.open) {
            more = false;
            renderer->bar = allowMotion ? .18f : 1.f;
            paintBar();
        } else if (!allowMotion) {
            renderer->bar = 0;
            paintBar();
        }
        SetWindowLongPtr(hwnd, GWL_EXSTYLE, layerStyle(!toolbar.open));
        SetWindowLongPtr(barWindow, GWL_EXSTYLE, layerStyle(!toolbar.open));
        if (toolbar.open) {
            TRACKMOUSEEVENT watch{sizeof(watch), TME_LEAVE, hwnd, 0};
            TrackMouseEvent(&watch);
        }
        armAnimation();
    }
    void toggle() {
        if (!prefs.locked && !lockAllowed(true, trayAvailable, hotkey)) {
            MessageBoxW(hwnd,
                        tr(L"托盘和解锁快捷键暂时不可用，请稍后再试。",
                           L"The tray and unlock shortcut are unavailable. Try again later."),
                        tr(L"无法锁定", L"Cannot lock"), MB_ICONINFORMATION);
            return;
        }
        prefs.locked = !prefs.locked;
        cancelToolbar();
        persist();
        repaint();
        if (prefs.locked)
            notify(hotkey ? tr(L"已锁定。按 Ctrl + Alt + L 或点托盘图标解锁。",
                               L"Locked. Press Ctrl + Alt + L or use the tray to unlock.")
                          : tr(L"快捷键被占用，请点托盘图标解锁。",
                               L"Shortcut in use. Unlock from the tray."));
    }
    void settings() {
        if (editor) {
            ShowWindow(editor, SW_RESTORE);
            SetForegroundWindow(editor);
            return;
        }
        cancelToolbar();
        SettingsHooks ui;
        ui.hotkey = hotkey;
        ui.changed = [this] {
            if (toolbar.tracking)
                cancelToolbar();
            englishUI = prefs.language == Language::English;
            renderer->theme = prefs.theme;
            useCover = prefs.theme.usesArt() || prefs.albumAccent;
            translate = prefs.translate;
            lag = prefs.delay;
            anim = 0;
            repaint();
            // Apply each edit immediately. Batch writes while dragging a slider.
            dirtyPrefs = true;
            if (!SetTimer(hwnd, 5, 180, nullptr))
                persist();
        };
        ui.closed = [this] {
            editor = nullptr;
            if (dirtyPrefs)
                persist();
        };
        ui.source = [this] { return std::wstring(sourceLabel()); };
        ui.action = [this](int id) { menuCommand(id); };
        ui.artwork = [this] { return renderer->artwork; };
        if (!demo && !qa) {
            ui.startup = Startup::enabled;
            ui.setStartup = [this](bool enable) {
                if (!Startup::set(enable))
                    MessageBox(editor,
                               tr(L"无法修改登录启动项。请确认当前版本已安装。",
                                  L"Could not change startup. Check the installed copy."),
                               tr(L"桌面歌词", L"Desktop Lyrics"), MB_ICONWARNING);
            };
        }
        editor = editStyle(GetModuleHandle(nullptr), prefs, std::move(ui));
    }
    void setDelay(int value) {
        prefs.delay = delayMs(value);
        lag = prefs.delay;
        persist();
        repaint();
    }
    void beginSlider(int id, int x) {
        if (id == 6 && !renderer->seek) {
            notify(tr(L"当前会话仅支持显示进度。", L"Seeking is unavailable for this session."));
            return;
        }
        if (id == 13 && renderer->volume < 0) {
            if (!demo)
                volumeRequest = -1;
            return;
        }
        dragging = id;
        dragValue = geometry.slider(id, x);
        SetCapture(barWindow);
        paintBar();
    }
    LRESULT toolbarMessage(UINT msg, WPARAM w, LPARAM l) {
        const POINT p{GET_X_LPARAM(l), GET_Y_LPARAM(l)};
        switch (msg) {
        case WM_MOUSEACTIVATE:
            return MA_NOACTIVATE;
        case WM_NCHITTEST:
            return toolbar.passThrough(prefs.locked) ? HTTRANSPARENT : HTCLIENT;
        case WM_MOUSEMOVE: {
            if (!toolbar.open)
                return 0;
            if (dragging >= 0) {
                dragValue = geometry.slider(dragging, p.x);
                paintBar();
                return 0;
            }
            int next = geometry.hit(p);
            if (next != hover) {
                hover = next;
                paintBar();
            }
            TRACKMOUSEEVENT tracking{sizeof tracking, TME_LEAVE, barWindow, 0};
            TrackMouseEvent(&tracking);
            return 0;
        }
        case WM_MOUSELEAVE:
            hover = -1;
            samplePointer();
            if (toolbar.open)
                paintBar();
            return 0;
        case WM_LBUTTONDOWN: {
            if (!toolbar.canClick(renderer->bar))
                return 0;
            int id = geometry.hit(p);
            if (id == 6 || id == 13)
                beginSlider(id, p.x);
            else if (id >= 0)
                action(id);
            return 0;
        }
        case WM_LBUTTONUP:
            if (dragging >= 0) {
                int id = dragging;
                dragging = -1;
                ReleaseCapture();
                if (!toolbar.open)
                    return 0;
                const int value = geometry.slider(id, p.x);
                if (id == 13) {
                    renderer->volume = value;
                    if (!demo)
                        volumeRequest = value;
                } else if (!demo && renderer->seek)
                    command = 6000 + std::min(999, value);
                paintBar();
                samplePointer();
            }
            return 0;
        case WM_CAPTURECHANGED:
            dragging = -1;
            return 0;
        case WM_RBUTTONUP:
            if (toolbar.open)
                popup();
            return 0;
        case WM_CLOSE:
            cancelToolbar();
            return 0;
        }
        return DefWindowProc(barWindow, msg, w, l);
    }
    void action(int id) {
        if (id == 12) {
            more = !more;
            renderer->moreAlpha = (more && allowMotion) ? .05f : 1.f;
            if (more) {
                if (demo)
                    renderer->volume = 620;
                else {
                    renderer->volume = -1;
                    volumeRequest = -1;
                }
            }
            paintBar();
            armAnimation();
            return;
        }
        if (id == 8 && !demo) {
            auto a = appleWindow();
            if (a) {
                if (IsIconic(a))
                    ShowWindowAsync(a, SW_RESTORE);
                SetForegroundWindow(a);
            }
            return;
        }
        if (id == 9) {
            cancelToolbar();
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
            for (int n : {-3000, -2000, -1000, -500, -300, -200, -150, -100, -50, 0, 50, 100,
                          150, 200, 250, 300, 400, 500, 750, 1000, 1500, 2000, 3000}) {
                auto label = (n < 0 ? tr(L"提前（需时间轴）", L"Early (timed) ") : tr(L"延后 ", L"Delay ")) +
                             std::to_wstring(std::abs(n)) + tr(L" 毫秒", L" ms");
                AppendMenu(menu, MF_STRING | (lag == n ? MF_CHECKED : 0), n + 3001, label.c_str());
            }
            POINT p;
            GetCursorPos(&p);
            menuActive = true;
            int sel = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON, p.x, p.y, 0, hwnd, nullptr);
            menuActive = false;
            DestroyMenu(menu);
            if (sel)
                setDelay(sel - 3001);
            return;
        }
        if (id == 3) {
            if (!demo && !qa && lastEpoch && generation.load() == lastEpoch)
                favoriteRequest = lastEpoch;
            return;
        }
        if (!demo && id >= 0 && id <= 2)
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
        if (changed) {
            cancelToolbar();
            departing = {};
            renderer->favorite = false;
        }
        if (move) {
            RECT rc{};
            GetWindowRect(hwnd, &rc);
            startHeight = rc.bottom - rc.top;
            departing = shown;
        }
        lastEpoch = epoch;
        shown = view;
        shownOnce = true;
        anim = move && allowMotion && renderer->theme.motion ? GetTickCount64() : 0;
        repaint();
        ShowWindow(hwnd, SW_SHOWNOACTIVATE);
        if (!IsWindowVisible(hwnd))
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
            if (shownOnce) {
                shownOnce = false;
                anim = colorBegan = 0;
                cancelToolbar();
                KillTimer(hwnd, 1);
                ShowWindow(hwnd, SW_HIDE);
            }
            return;
        }
        bool update = renderer->artwork != p.art || renderer->playing != p.playing;
        bool timeChanged = toolbar.open && more &&
                           (renderer->pos / 1000 != p.pos / 1000 || renderer->duration != p.duration ||
                            renderer->seek != p.seek);
        renderer->playing = p.playing;
        renderer->duration = p.duration;
        renderer->pos = p.pos;
        renderer->seek = p.seek;
        if (renderer->artwork != p.art) {
            renderer->artwork = p.art;
            colorEnd = p.art ? p.art->color : -1;
            colorStart = renderer->tone >= 0 ? renderer->tone : prefs.theme.lines[0].color;
            if (colorEnd >= 0 && allowMotion && prefs.theme.motion && colorStart != colorEnd)
                colorBegan = GetTickCount64();
            else {
                colorBegan = 0;
                renderer->tone = colorEnd;
            }
            if (editor)
                InvalidateRect(editor, nullptr, FALSE);
        }
        const bool changed = !shownOnce || p.view != shown || p.epoch != lastEpoch;
        present(p.view, p.epoch);
        if (!changed && update)
            repaint();
        else if (!changed && timeChanged)
            paintBar();
        if (log && changed && lastEpoch == p.epoch && shown == p.view) {
            fprintf(log, "%llu,%llu,%lld,%d,%d,%d,%d,1,%d,%d\n", GetTickCount64(), p.epoch, p.pos,
                    p.view.index, int(p.mode), p.playing, int(p.view.highlight), p.timingSource,
                    p.correction);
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
        PlaybackClock clock;
        FavoriteGuard favorites;
        std::future<Favorite> favoriteJob;
        uint64_t favoriteEpoch = 0;
        Sources sources;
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
        int manualRow = -1;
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
                    s.position = clock.update(s);
                    std::filesystem::path file;
                    bool reset = false;
                    if (pendingSource.exchange(false)) {
                        std::lock_guard guard(lock);
                        if (fileEpoch == s.epoch) {
                            file = std::move(pendingFile);
                            reset = true;
                        }
                    }
                    if (sources.poll(s, online, file, reset, appleTiming)) {
                        queue.clear();
                        delayed = {};
                        wheel = 0;
                    }
                    source = sources.status();
                    // Do not block lyric timing while the native menu opens or refreshes.
                    const auto requested = favoriteRequest.exchange(0);
                    if (favoriteJob.valid()) {
                        if (favoriteJob.wait_for(std::chrono::milliseconds(0)) == std::future_status::ready)
                            PostMessage(hwnd, WM_APP + 15, favoriteEpoch, int(favoriteJob.get()));
                    } else if (requested && requested == s.epoch && s.active && !s.clearRows) {
                        favoriteEpoch = requested;
                        favoriteJob = std::async(std::launch::async,
                            [this, s, &favorites, changes = media.changes()] {
                                try {
                                    winrt::init_apartment();
                                    auto result = playerFavorite(s, favorites, s.epoch, true, [&] {
                                        return !stopping && !changes->load() && generation == s.epoch &&
                                               command.load() < 0;
                                    });
                                    winrt::uninit_apartment();
                                    return result;
                                } catch (...) {
                                    return Favorite::Unknown;
                                }
                            });
                    }
                    int volume = volumeRequest.exchange(-2);
                    if (volume != -2 && !s.clearRows && s.active)
                        PostMessage(hwnd, WM_APP + 14, 0, media.volume(volume));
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
                        manualRow = -1;
                        locator = {};
                        post({{s.title, tr(L"正在载入歌词…", L"Loading lyrics…")},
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
                    const bool sampling = sources.needsAnchor(s);
                    Frame frame;
                    if (!sampling && sources.calibrating(s.tick) && !hidden && !s.relocate) {
                        // Keep the validated track and panel ownership between short reads.
                        frame.epoch = s.epoch;
                    } else {
                        frame = reader.read(s, permission, hidden || source == SourceState::Local,
                                            sources.independent() && !sampling);
                    }
                    if (media.pending())
                        continue;
                    auto row = locator.locate(frame, s);
                    if (!delivery.accept(frame.epoch, s.epoch, s.position, frame.scroll, s.tick,
                                         s.relocate))
                        row.reset();
                    if (!scrolling.confirm(row ? int(*row) : -1, s.tick, s.relocate))
                        row.reset();
                    if (s.relocate) {
                        lastValid = 0;
                        manualRow = -1;
                    }
                    const bool settled = row && std::abs(frame.rows[*row].y * 96.0 /
                        (frame.dpi ? frame.dpi : 96) - locator.inset) <= 6.0;
                    row = lines.select(row, s.tick, s.relocate || !canBridge(frame), settled);
                    if (row)
                        lastValid = s.tick;
                    const int adjustment = lag;
                    auto timed = sources.update(frame, s, row, translate, adjustment);
                    source = sources.status();
                    if (!timed && !row && canBridge(frame) && lastValid &&
                        transitionWait(int(s.tick - lastValid), true, s.relocate)) {
                        Sleep(26);
                        continue;
                    }
                    if (!row)
                        lastValid = 0;
                    if (row) {
                        manualRow = static_cast<int>(*row);
                        wheel = 0;
                    }
                    const bool unconfirmed = !timed && !row && !frame.manual &&
                                             frame.mode == Mode::Timed && frame.scroll >= 99.99;
                    if (!timed && (frame.mode == Mode::Text || unconfirmed) && !frame.rows.empty()) {
                        frame.mode = Mode::Text;
                        if (manualRow < 0 && unconfirmed) {
                            for (size_t i = 0; i < frame.rows.size(); i++) {
                                if (frame.rows[i].height > 0 && frame.rows[i].y >= 0) {
                                    manualRow = int(i);
                                    break;
                                }
                            }
                        }
                        manualRow = std::clamp(std::max(0, manualRow) + wheel.exchange(0), 0,
                                               int(frame.rows.size()) - 1);
                        row = size_t(manualRow);
                    }
                    View v = timed ? std::move(*timed) : compose(frame, row, translate, englishUI);
                    if (timed) {
                        frame.mode = Mode::Timed;
                        wheel = 0;
                    } else if (unconfirmed && row) {
                        v.primary = tr(L"手动 · ", L"Manual · ") + v.primary;
                    }
                    if (!timed && frame.mode == Mode::Timed && !row) {
                        if (frame.manual)
                            v.secondary = tr(L"正在浏览歌词", L"Browsing lyrics");
                        else if (frame.scroll == 0)
                            v.secondary = tr(L"正在定位歌词…", L"Locating lyrics…");
                        else if (frame.scroll >= 99.99)
                            v.secondary = tr(L"正在定位末段歌词…", L"Locating final lines…");
                    }
                    const int wait = timed ? 0 : std::max(0, adjustment);
                    if (wait != oldDelay || (!v.highlight && !timed)) {
                        queue.clear();
                        delayed = {};
                        oldDelay = wait;
                    }
                    if (wait && (v.highlight || timed) && s.playing) {
                        if ((queue.empty() ? delayed : queue.back().second) != v)
                            queue.emplace_back(s.tick + wait, v);
                        while (!queue.empty() && queue.front().first <= s.tick) {
                            delayed = std::move(queue.front().second);
                            queue.pop_front();
                        }
                        v = delayed.primary.empty() ? View{s.title, s.artist} : delayed;
                    }
                    post({std::move(v), s.epoch, s.position, frame.mode, show, s.playing, s.duration,
                          canSeek(s.duration, seekable), media.cover(useCover),
                          timed ? int(source.load()) : 0, sources.correction()});
                    DWORD interval = 34;
                    if (timed && sources.independent()) {
                        const auto due = sources.nextChange();
                        const auto spent = static_cast<int64_t>(GetTickCount64() - s.tick);
                        const DWORD ceiling = sampling ? 40 : 80;
                        interval = due < 0 ? ceiling : DWORD(std::clamp<int64_t>(due - spent, 8, ceiling));
                    }
                    Sleep(s.playing && !hidden ? interval : 300);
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
    void chooseFile(bool automatic) {
        const auto epoch = generation.load();
        wchar_t path[4096]{};
        if (!automatic) {
            OPENFILENAMEW dialog{sizeof dialog};
            dialog.hwndOwner = editor ? editor : hwnd;
            dialog.lpstrTitle =
                tr(L"为当前歌曲选择时间文件（仅本次播放）", L"Choose a timing file for this track");
            dialog.lpstrFilter = tr(L"同步歌词 (*.lrc, *.ttml)\0*.lrc;*.ttml\0\0",
                                    L"Timed lyrics (*.lrc, *.ttml)\0*.lrc;*.ttml\0\0");
            dialog.lpstrFile = path;
            dialog.nMaxFile = DWORD(std::size(path));
            dialog.Flags = OFN_FILEMUSTEXIST | OFN_NOCHANGEDIR | OFN_PATHMUSTEXIST;
            if (!GetOpenFileNameW(&dialog))
                return;
        }
        if (epoch != generation) {
            notify(tr(L"歌曲已更换，请重新选择。", L"Track changed. Select the file again."));
            return;
        }
        std::lock_guard guard(lock);
        pendingFile = path;
        fileEpoch = epoch;
        pendingSource = true;
    }
    const wchar_t *sourceLabel() {
        switch (source.load()) {
        case SourceState::Loading:
            return tr(L"时间轴 · 正在查找…", L"Timing · Searching…");
        case SourceState::Apple:
            return tr(L"时间轴 · Apple Music 本机已匹配", L"Timing · Apple Music cache matched");
        case SourceState::Online:
            return tr(L"时间轴 · LRCLIB 已匹配", L"Timing · LRCLIB matched");
        case SourceState::Local:
            return tr(L"时间轴 · 使用本地文件", L"Timing · Local file");
        case SourceState::NoMatch:
            return tr(L"时间轴 · 未找到匹配版本", L"Timing · No match");
        case SourceState::Failed:
            return tr(L"时间轴 · 联网失败，使用原生歌词", L"Timing · Offline, using native lyrics");
        case SourceState::Invalid:
            return tr(L"时间轴 · 文件读取失败，请检查格式", L"Timing · Invalid file");
        case SourceState::Checking:
            return tr(L"时间轴 · 等待原生歌词核对", L"Timing · Verifying lyrics");
        default:
            return tr(L"时间轴 · 原生歌词", L"Timing · Native lyrics");
        }
    }
    void popup() {
        HMENU menu = CreatePopupMenu();
        AppendMenuW(menu, MF_STRING, 1,
                    hidden ? tr(L"显示桌面歌词", L"Show lyrics") : tr(L"隐藏桌面歌词", L"Hide lyrics"));
        AppendMenuW(menu, MF_STRING | (permission == 1 ? MF_CHECKED : 0), 2,
                    tr(L"允许自动打开前台歌词面板", L"Allow opening foreground lyrics panel"));
        AppendMenuW(menu, MF_STRING | (prefs.locked ? MF_CHECKED : 0), 4,
                    hotkey ? tr(L"锁定穿透\tCtrl+Alt+L", L"Lock click-through\tCtrl+Alt+L")
                           : tr(L"锁定穿透（快捷键被占用）", L"Lock click-through (shortcut in use)"));
        AppendMenuW(menu, MF_STRING, 5, tr(L"设置…", L"Settings…"));
        AppendMenuW(menu, MF_STRING, 6, tr(L"恢复默认位置和尺寸", L"Restore size and position"));
        AppendMenuW(menu, MF_STRING | (translate ? MF_CHECKED : 0), 7,
                    tr(L"有官方中文译文时优先显示", L"Prefer Chinese translations"));
        AppendMenuW(menu, MF_STRING, 8, tr(L"歌词偏移…", L"Lyric offset…"));
        AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(menu, MF_STRING | MF_GRAYED, 0, sourceLabel());
        AppendMenuW(menu, MF_STRING | (appleTiming ? MF_CHECKED : 0), 13,
                    tr(L"优先使用 Apple Music 本机时间轴", L"Prefer local Apple Music timing"));
        AppendMenuW(menu, MF_STRING | (online ? MF_CHECKED : 0), 9,
                    tr(L"允许联网匹配时间轴（LRCLIB）", L"Allow online LRCLIB matching"));
        AppendMenuW(menu, MF_STRING, 10, tr(L"本曲选择 LRC / TTML…", L"Select LRC or TTML file…"));
        AppendMenuW(menu, MF_STRING, 11, tr(L"恢复自动匹配并重试", L"Retry automatic matching"));
        AppendMenuW(menu, MF_STRING, 12, tr(L"打开本地歌词目录", L"Open lyrics folder"));
        AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
        AppendMenuW(menu, MF_STRING, 3, tr(L"退出", L"Quit"));
        POINT pt{};
        GetCursorPos(&pt);
        SetForegroundWindow(hwnd);
        menuActive = true;
        auto id = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON, pt.x, pt.y, 0, hwnd, nullptr);
        menuActive = false;
        DestroyMenu(menu);
        menuCommand(id);
        samplePointer();
    }
    void menuCommand(int id) {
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
            repaint();
            persist();
        }
        if (id == 7) {
            prefs.translate = !prefs.translate;
            translate = prefs.translate;
            persist();
        }
        if (id == 8)
            action(7);
        auto owner = editor ? editor : hwnd;
        if (id == 13 && !demo && !qa) {
            if (appleTiming ||
                MessageBoxW(
                    owner,
                    tr(L"只读检查 Apple Music "
                       L"本机缓存中的歌词时间文件，按时长和原生歌词顺序核对。不会另存或上传歌词。\n"
                       L"\n本机未匹配时，是否联网由 LRCLIB 开关单独控制。",
                       L"Check cached Apple Music timing files locally against duration and lyric "
                       L"order? Lyrics are not saved or uploaded. Online fallback is controlled "
                       L"separately."),
                    tr(L"允许读取本机歌词时间？", L"Allow local lyric timing?"),
                    MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) == IDYES) {
                prefs.appleTiming = !prefs.appleTiming;
                appleTiming = prefs.appleTiming;
                persist();
            }
        }
        if (id == 9 && !demo && !qa) {
            if (online ||
                MessageBoxW(
                    owner,
                    tr(L"启用后，程序会向 lrclib.net "
                       L"发送曲名、艺人、专辑和时长，匹配整首歌的时间轴。\n\n不发送 Apple "
                       L"账号或本地歌词。可随时在托盘菜单关闭。",
                       L"Send title, artist, album and duration to lrclib.net for timing? Your Apple "
                       L"account and local lyrics are never sent. Disable anytime from the tray."),
                    tr(L"允许联网匹配？", L"Allow online matching?"),
                    MB_YESNO | MB_DEFBUTTON2 | MB_ICONQUESTION) == IDYES) {
                prefs.online = !prefs.online;
                online = prefs.online;
                persist();
            }
        }
        if ((id == 10 || id == 11) && !demo && !qa)
            chooseFile(id == 11);
        if (id == 12 && !demo && !qa) {
            auto dir = lyricsFolder();
            std::error_code ec;
            if (!dir.empty())
                std::filesystem::create_directories(dir, ec);
            if (dir.empty() || ec ||
                INT_PTR(ShellExecuteW(hwnd, L"open", dir.c_str(), nullptr, nullptr, SW_SHOWNORMAL)) <=
                    32)
                notify(tr(L"无法打开本地歌词目录。", L"Could not open the lyrics folder."));
            else
                notify(
                    tr(L"文件名请用「艺人 - 曲名.lrc」或「艺人 - 曲名.ttml」，放好后选择恢复自动匹配。",
                       L"Use Artist - Title.lrc or Artist - Title.ttml, then retry matching."));
        }
        if (id == 3)
            PostMessage(hwnd, WM_CLOSE, 0, 0);
    }
    LRESULT message(UINT msg, WPARAM w, LPARAM l) {
        if (msg == taskbar && taskbar) {
            addTray();
            return 0;
        }
        switch (msg) {
        case WM_APP + 15: {
            if (w != lastEpoch || w != generation.load() || !renderer)
                return 0;
            const auto result = Favorite(l);
            renderer->favorite = result == Favorite::Saved;
            if (toolbar.open && more)
                paintBar();
            if (renderer->favorite)
                notify(tr(L"这首歌已在「喜爱歌曲」中。", L"This song is in Favorite Songs."));
            else if (result == Favorite::Sent)
                notify(tr(L"尚未确认收藏结果，未重复操作。请在 Apple Music 中查看。",
                          L"Favorite not confirmed. No retry was made. Check Apple Music."));
            else
                notify(tr(L"无法核对当前歌曲或喜爱状态，请在 Apple Music 中确认。",
                          L"Could not verify this song or its favorite status. Check Apple Music."));
            return 0;
        }
        case WM_APP + 14:
            renderer->volume = int(l);
            if (toolbar.open && more)
                paintBar();
            return 0;
        case WM_APP + 13:
            // Numeric source state for local verification. Never return song metadata or text.
            if (w == 4)
                return int(source.load());
            return w < 4 ? stats[w] : -1;
        case WM_APP + 12:
            notify(tr(L"Apple Music 未接受这次操作。", L"Apple Music did not accept the command."));
            return 0;
        case WM_HOTKEY:
            if (w == 1)
                toggle();
            return 0;
        case WM_SETTINGCHANGE: {
            BOOL active = TRUE;
            SystemParametersInfo(SPI_GETCLIENTAREAANIMATION, 0, &active, 0);
            allowMotion = active != FALSE;
            if (!allowMotion) {
                anim = colorBegan = 0;
                renderer->tone = colorEnd;
            }
            if (w != SPI_SETWORKAREA) {
                repaint();
                return 0;
            }
            [[fallthrough]];
        }
        case WM_DISPLAYCHANGE: {
            cancelToolbar();
            RECT r{};
            GetWindowRect(hwnd, &r);
            r.top = restTop;
            r.bottom = r.top + sizeAt(prefs.height, GetDpiForWindow(hwnd));
            place(r);
            repaint();
            return 0;
        }
        case WM_DPICHANGED:
            place(*reinterpret_cast<RECT *>(l));
            repaint();
            return 0;
        case WM_SIZE:
            repaint();
            return 0;
        case WM_MOVE:
            if (!adjusting && !sizing) {
                RECT box{};
                GetWindowRect(hwnd, &box);
                restTop = box.top;
                repaint();
            }
            break;
        case WM_ENTERSIZEMOVE:
            GetWindowRect(hwnd, &beforeMove);
            sizing = true;
            ShowWindow(barWindow, SW_HIDE);
            break;
        case WM_EXITSIZEMOVE:
            sizing = false;
            remember();
            repaint();
            samplePointer();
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
        case WM_MOUSEMOVE:
            if (hover != -1) {
                hover = -1;
                paintBar();
            }
            return 0;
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
            if (w == 5) {
                if (dirtyPrefs)
                    persist();
                else
                    KillTimer(hwnd, 5);
                return 0;
            }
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
            else if (w == 1)
                animationTick();
            return 0;
        case WM_LBUTTONDOWN: {
            if (toolbar.passThrough(prefs.locked))
                return 0;
            Mode mode;
            {
                std::lock_guard guard(lock);
                mode = current.mode;
            }
            if (mode == Mode::Ask) {
                setConsent(MessageBoxW(
                               hwnd,
                               tr(L"在 Apple Music "
                                  L"窗口可见时，允许自动打开右侧歌词面板吗？\n\n选择“否”时仅在最小"
                                  L"化后自动打开。可在托盘菜单修改。",
                                  L"Allow opening the lyrics panel when Apple Music is visible? Choose "
                                  L"No to allow it only while minimized. Change this in the tray menu."),
                               tr(L"桌面歌词", L"Desktop Lyrics"), MB_YESNO | MB_ICONQUESTION) == IDYES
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
            if (h == self->barWindow)
                return self->toolbarMessage(m, w, l);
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
        if (!demo)
            prefs = loadPrefs();
        permission = prefs.permission;
        lag = prefs.delay;
        englishUI = prefs.language == Language::English;
        useCover = prefs.theme.usesArt() || prefs.albumAccent;
        BOOL active = TRUE;
        SystemParametersInfo(SPI_GETCLIENTAREAANIMATION, 0, &active, 0);
        allowMotion = active != FALSE;
        translate = prefs.translate;
        online = prefs.online;
        appleTiming = prefs.appleTiming;
        auto rect = initial();
        hwnd = CreateWindowEx(layerStyle(true), wc.lpszClassName,
                              tr(L"Apple Music 桌面歌词", L"Apple Music Desktop Lyrics"), WS_POPUP,
                              rect.left, rect.top, rect.right - rect.left, rect.bottom - rect.top,
                              nullptr, nullptr, inst, nullptr);
        if (!hwnd)
            return 3;
        restTop = rect.top;
        if (prefs.placed)
            place(initial());
        wc.lpszClassName = demo ? L"AMLyrics.DemoControls" : L"AMLyrics.Controls";
        RegisterClassW(&wc);
        barWindow =
            CreateWindowEx(layerStyle(true), wc.lpszClassName, tr(L"歌词控制栏", L"Playback controls"),
                           WS_POPUP, 0, 0, 1, 1, hwnd, nullptr, inst, nullptr);
        if (!barWindow)
            return 3;
        SetWindowLongPtr(barWindow, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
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
        wcscpy_s(nid.szTip, tr(L"Apple Music 桌面歌词", L"Apple Music Desktop Lyrics"));
        addTray();
        if (!hotkey && !qa && !demo)
            notify(tr(L"Ctrl + Alt + L 被占用，可通过托盘菜单解除锁定。",
                      L"Shortcut in use. Unlock from the tray."));
        stats[0] = int(GetTickCount64() - started);
        if (seconds)
            SetTimer(hwnd, 2, seconds * 1000, nullptr);
        std::thread thread;
        if (demo) {
            SetTimer(hwnd, 4, 50, nullptr);
            current = {{L"晚风吹过街角的灯", L"影子落在窗前", true, false, 1, L"月色落在屋檐"},
                       0,
                       52000,
                       Mode::Timed,
                       true,
                       true,
                       192000,
                       true};
            onFrame();
        } else
            thread = std::thread(&Window::worker, this);
        MSG m{};
        while (GetMessage(&m, nullptr, 0, 0) > 0) {
            if (editor && (m.hwnd == editor || IsChild(editor, m.hwnd)) && IsDialogMessage(editor, &m))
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
        SetWindowLongPtr(barWindow, GWLP_USERDATA, 0);
        DestroyWindow(barWindow);
        SetWindowLongPtr(hwnd, GWLP_USERDATA, 0);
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
        seconds = std::clamp(_wtoi(args + 8), 1, 3600);
        _wfopen_s(&app.log, L"work\\qa\\present.csv", L"w");
    }
    if (wcscmp(args, L"--demo") == 0) {
        app.demo = true;
        seconds = 12;
    }

    return app.run(inst, seconds);
}
