#include "Settings.h"
#include "overlay/Renderer.h"
#include <commctrl.h>
#include <commdlg.h>
#include <dwmapi.h>
#include <windowsx.h>
#include <wincodec.h>
#include <shellapi.h>
#include <array>
#include <vector>
#include <map>
#include <string>
#include <stdexcept>
#include <algorithm>
namespace lyrics {
namespace {
constexpr float rowHeight = 49;
using namespace settings;
struct Skin {
    int base, card, text, muted, track, segment, selected, link, accent;
};
struct Picture {
    std::vector<unsigned char> bytes;
    UINT w{}, h{};
    void read(IWICImagingFactory *wic, IWICBitmapSource *source) {
        if (!source || FAILED(source->GetSize(&w, &h)) || !w || !h || w > 2048 || h > 2048)
            return;
        ComPtr<IWICFormatConverter> converter;
        if (FAILED(wic->CreateFormatConverter(&converter)) ||
            FAILED(converter->Initialize(source, GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone,
                                         nullptr, 0, WICBitmapPaletteTypeCustom)))
            return;
        bytes.resize(w * h * 4);
        if (FAILED(converter->CopyPixels(nullptr, w * 4, UINT(bytes.size()), bytes.data())))
            bytes.clear();
    }
};
struct Field {
    HWND control{};
    bool visible{}, slider{};
    int low{}, high{};
    Box rect{};
};
struct Editor {
    HWND window{};
    Preferences &prefs;
    SettingsHooks hooks;
    Theme &theme;
    Canvas c;
    LyricPainter painter;
    Picture sky, logo;
    Skin skin{};
    std::map<int, Field> fields;
    int page = Appearance, row{}, hoverId = -1, sliding = -1;
    int width{}, height{};
    float scale{}, w{}, h{}, side{}, left{}, right{}, y{}, clip{}, scroll{}, scrollMax{};
    bool english{}, dark{}, highContrast{}, painting{}, keyboard{}, boot{}, scrollAgain{};
    std::wstring status;

    Editor(Preferences &p, SettingsHooks callbacks)
        : prefs(p), hooks(std::move(callbacks)), theme(p.theme) {}

    const wchar_t *tr(const wchar_t *zh, const wchar_t *en) const { return english ? en : zh; }
    int px(float value) const { return int(std::lround(value * scale)); }
    int &value(int id) {
        auto &l = theme.lines[row];
        switch (id) {
        case Size:
            return l.size;
        case Weight:
            return l.weight;
        case Spacing:
            return l.spacing;
        case Opacity:
            return l.opacity;
        case Outline:
            return l.outline;
        case Shadow:
            return l.shadow;
        case Glow:
            return l.glow;
        case Gap:
            return theme.gap;
        case Motion:
            return theme.motion;
        case Minimum:
            return theme.minimum;
        case Hover:
            return prefs.hoverMs;
        default:
            return prefs.delay;
        }
    }
    static int step(int id) { return id == Hover ? 100 : id == Delay ? 50 : id == Weight ? 10 : 1; }
    void assets() {
        ComPtr<IWICImagingFactory> wic;
        if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                    IID_PPV_ARGS(&wic))))
            return;
        auto inst = GetModuleHandle(nullptr);
        auto icon = HICON(LoadImage(inst, MAKEINTRESOURCE(101), IMAGE_ICON, 96, 96, LR_DEFAULTCOLOR));
        if (icon) {
            ComPtr<IWICBitmap> bmp;
            if (SUCCEEDED(wic->CreateBitmapFromHICON(icon, &bmp)))
                logo.read(wic.Get(), bmp.Get());
            DestroyIcon(icon);
        }
        auto res = FindResource(inst, MAKEINTRESOURCE(102), RT_RCDATA);
        if (!res)
            return;
        auto data = static_cast<BYTE *>(LockResource(LoadResource(inst, res)));
        ComPtr<IWICStream> stream;
        ComPtr<IWICBitmapDecoder> decoder;
        ComPtr<IWICBitmapFrameDecode> frame;
        if (data && SUCCEEDED(wic->CreateStream(&stream)) &&
            SUCCEEDED(stream->InitializeFromMemory(data, SizeofResource(inst, res))) &&
            SUCCEEDED(wic->CreateDecoderFromStream(stream.Get(), nullptr, WICDecodeMetadataCacheOnDemand,
                                                   &decoder)) &&
            SUCCEEDED(decoder->GetFrame(0, &frame)))
            sky.read(wic.Get(), frame.Get());
    }
    void updateSkin() {
        english = prefs.language == Language::English;
        DWORD light = 1, sz = sizeof(light);
        RegGetValue(HKEY_CURRENT_USER,
                    L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                    L"AppsUseLightTheme", RRF_RT_REG_DWORD, nullptr, &light, &sz);
        dark = prefs.scheme == Scheme::Dark || (prefs.scheme == Scheme::System && !light);
        HIGHCONTRAST hc{sizeof hc};
        highContrast = SystemParametersInfo(SPI_GETHIGHCONTRAST, sizeof hc, &hc, 0) &&
                       (hc.dwFlags & HCF_HIGHCONTRASTON);
        if (highContrast)
            dark = GetRValue(GetSysColor(COLOR_WINDOW)) < 128;
        skin = dark ? Skin{0x202023, 0x2c2c30, 0xf6f6f8, 0xbdbdc7, 0x56565e,
                           0x424247, 0x696972, 0x70b8ff, 0x2585ff}
                    : Skin{0xf6f6f8, 0xffffff, 0x17171a, 0x595961, 0xdedee4,
                           0xeeeef1, 0xffffff, 0x0564cf, 0x0674ed};
        if (highContrast)
            skin = dark ? Skin{0, 0, 0xffffff, 0xffffff, 0xffffff, 0x282828, 0, 0x70eeff, 0x0074bb}
                        : Skin{0xffffff, 0xffffff, 0, 0, 0, 0xececec, 0xffffff, 0x0034aa, 0x004699};
        BOOL useDark = dark;
        DwmSetWindowAttribute(window, 20, &useDark, sizeof useDark);
        DWORD round = 2;
        DwmSetWindowAttribute(window, 33, &round, sizeof round);
        SetWindowText(window, tr(L"Apple Music 桌面歌词", L"Apple Music Desktop Lyrics"));
        boot = hooks.startup && hooks.startup();
    }
    void changed() {
        if (hooks.changed)
            hooks.changed();
        InvalidateRect(window, nullptr, FALSE);
    }
    void changeSlider(int id, int n) {
        auto &f = fields.at(id);
        n = std::clamp(n, f.low, f.high);
        if (value(id) == n)
            return;
        value(id) = n;
        changed();
    }
    void seekSlider(int id, HWND control, LPARAM l) {
        RECT r{};
        GetClientRect(control, &r);
        auto &f = fields.at(id);
        float a =
            std::clamp((GET_X_LPARAM(l) - px(9)) / float(std::max(1L, r.right - 2 * px(9))), 0.f, 1.f);
        changeSlider(id, f.low + step(id) * int(std::lround(a * (f.high - f.low) / step(id))));
    }
    void scrollBy(float delta) {
        float next = std::clamp(scroll + delta, 0.f, scrollMax);
        if (scroll != next) {
            scroll = next;
            InvalidateRect(window, nullptr, FALSE);
            UpdateWindow(window);
        }
    }
    void focus(int id) {
        if (id >= navFirst || id == First || id == Second)
            return;
        auto it = fields.find(id);
        if (it == fields.end())
            return;
        auto &r = it->second.rect;
        if (r.top < clip + 3)
            scrollBy(r.top - clip - 8);
        else if (r.bottom > h - 4)
            scrollBy(r.bottom - h + 10);
    }
    static LRESULT CALLBACK sub(HWND hnd, UINT m, WPARAM wparam, LPARAM lp, UINT_PTR key,
                                DWORD_PTR ref) {
        auto &e = *reinterpret_cast<Editor *>(ref);
        int id = int(key);
        if (m == WM_NCDESTROY) {
            RemoveWindowSubclass(hnd, sub, key);
            return DefSubclassProc(hnd, m, wparam, lp);
        }
        auto &field = e.fields.at(id);
        switch (m) {
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT: {
            PAINTSTRUCT ps{};
            BeginPaint(hnd, &ps);
            EndPaint(hnd, &ps);
            return 0;
        }
        case WM_PRINTCLIENT:
        case WM_PRINT:
            return 0;
        case WM_MOUSEWHEEL:
            return SendMessage(e.window, m, wparam, lp);
        case WM_KEYDOWN:
            e.keyboard = true;
            if (wparam == VK_ESCAPE) {
                PostMessage(e.window, WM_CLOSE, 0, 0);
                return 0;
            }
            if (wparam == VK_NEXT || wparam == VK_PRIOR) {
                e.scrollBy((e.h - e.clip - 60) * (wparam == VK_NEXT ? 1.f : -1.f));
                return 0;
            }
            if (wparam == VK_RETURN && !field.slider) {
                SendMessage(hnd, BM_CLICK, 0, 0);
                return 0;
            }
            break;
        case WM_SETFOCUS:
            if (!e.painting)
                e.focus(id);
            [[fallthrough]];
        case WM_KILLFOCUS:
            InvalidateRect(e.window, nullptr, FALSE);
            break;
        case WM_MOUSELEAVE:
            if (e.hoverId == id) {
                e.hoverId = -1;
                InvalidateRect(e.window, nullptr, FALSE);
            }
            break;
        case WM_LBUTTONDOWN:
            e.keyboard = false;
            if (field.slider) {
                SetFocus(hnd);
                SetCapture(hnd);
                e.sliding = id;
                e.seekSlider(id, hnd, lp);
                return 0;
            }
            break;
        case WM_MOUSEMOVE:
            if (e.hoverId != id) {
                e.hoverId = id;
                TRACKMOUSEEVENT track{sizeof track, TME_LEAVE, hnd, 0};
                TrackMouseEvent(&track);
                InvalidateRect(e.window, nullptr, FALSE);
            }
            if (e.sliding == id) {
                e.seekSlider(id, hnd, lp);
                return 0;
            }
            break;
        case WM_LBUTTONUP:
            if (e.sliding == id) {
                e.seekSlider(id, hnd, lp);
                ReleaseCapture();
                return 0;
            }
            break;
        case WM_CAPTURECHANGED:
            if (e.sliding == id)
                e.sliding = -1;
            break;
        }
        return DefSubclassProc(hnd, m, wparam, lp);
    }
    // Native child windows expose labels, keyboard navigation and range values.
    // One composited parent pass paints them, including the rounded card beneath.
    void field(int id, Box r, const std::wstring &name, int low = 0, int high = 0) {
        auto &f = fields[id];
        bool slider = high > low;
        if (!f.control) {
            f.slider = slider;
            f.control =
                CreateWindowExW(WS_EX_TRANSPARENT, slider ? TRACKBAR_CLASS : L"BUTTON", L"",
                                WS_CHILD | WS_TABSTOP | (slider ? TBS_NOTICKS : BS_OWNERDRAW), 0, 0, 0,
                                0, window, (HMENU)(INT_PTR)id, GetModuleHandle(nullptr), nullptr);
            if (!f.control || !SetWindowSubclass(f.control, sub, id, (DWORD_PTR)this))
                throw std::runtime_error("Control creation failed");
        }
        f.visible = true;
        f.rect = r;
        f.low = low;
        f.high = high;
        wchar_t title[260]{};
        GetWindowText(f.control, title, 260);
        if (name != title)
            SetWindowText(f.control, name.c_str());
        if (slider) {
            SendMessage(f.control, TBM_SETRANGEMIN, FALSE, low / step(id));
            SendMessage(f.control, TBM_SETRANGEMAX, FALSE, high / step(id));
            SendMessage(f.control, TBM_SETPOS, FALSE, value(id) / step(id));
        }
        int x = px(r.left), top = px(r.top);
        int bottom = std::min(height, px(r.bottom));
        const bool fixed = id >= navFirst;
        if (!fixed)
            top = std::max(top, px(clip));
        int cw = std::max(0, px(r.right) - x);
        int ch = std::max(0, bottom - top);
        SetWindowPos(f.control, nullptr, x, top, cw, ch,
                     SWP_NOACTIVATE | SWP_NOZORDER | SWP_NOCOPYBITS | SWP_NOREDRAW | SWP_SHOWWINDOW);
        if (keyboard && GetFocus() == f.control)
            c.edge(r, 7, skin.link, 1.f, 2);
    }
    void choice(int id, const std::wstring &name, const std::wstring &selected) {
        float cy = y + rowHeight / 2;
        Box r{left + 12, y + 4, right - 12, y + rowHeight - 4};
        if (hoverId == id)
            c.rect(r, skin.text, .045f, 8);
        c.label(name, {left + 17, y, left + (right - left) * .49f, y + rowHeight}, skin.text, 14);
        c.label(selected, {left + (right - left) * .49f, y, right - 37, y + rowHeight}, skin.muted, 14,
                400, DWRITE_TEXT_ALIGNMENT_TRAILING);
        c.glyph(0xE70D, right - 22, cy, 11, skin.muted);
        field(id, r, name + L"   " + selected);
        nextRow();
    }
    void flag(int id, const std::wstring &name, bool enabled) {
        float cy = y + rowHeight / 2;
        c.label(name, {left + 17, y, right - 71, y + rowHeight}, skin.text, 14);
        c.rect({right - 55, cy - 11.5f, right - 17, cy + 11.5f},
               enabled ? (highContrast ? skin.accent : 0x30be61) : skin.track, 1, 12);
        c.dot(right - (enabled ? 28.5f : 43.5f), cy + .7f, 10, 0, .15f);
        c.dot(right - (enabled ? 28.5f : 43.5f), cy, 9.6f, 0xffffff);
        if (hoverId == id)
            c.edge({right - 56, cy - 12.5f, right - 16, cy + 12.5f}, 12, skin.text, .20f);
        field(id, {left + 10, y + 5, right - 11, y + rowHeight - 5},
              name + (enabled ? tr(L" 已开启", L" On") : tr(L" 已关闭", L" Off")));
        nextRow();
    }
    void range(int id, const std::wstring &name, int low, int high, const std::wstring &unit = L"") {
        int n = value(id);
        std::wstring number = std::to_wstring(n) + unit;
        if (id == Hover)
            number =
                std::to_wstring(n / 1000) + L"." + std::to_wstring((n / 100) % 10) + tr(L" 秒", L" s");
        float cy = y + rowHeight / 2, end = right - 101;
        float start = std::max(left + (right - left) * .42f, end - 187);
        float pos = start + float(n - low) / (high - low) * (end - start);
        c.label(name, {left + 17, y, start - 15, y + rowHeight}, skin.text, 14);
        c.rect({start, cy - 2, end, cy + 2}, skin.track, 1, 2);
        if (pos > start)
            c.rect({start, cy - 2, pos, cy + 2}, skin.accent, 1, 2);
        c.dot(pos, cy + 1, 10, 0, .10f);
        c.dot(pos, cy, hoverId == id ? 10.f : 8.7f, 0xffffff);
        if (highContrast)
            c.edge({pos - 9, cy - 9, pos + 9, cy + 9}, 9, 0, 1);
        c.rect({right - 78, cy - 13, right - 17, cy + 13}, skin.segment, 1, 7);
        c.label(number, {right - 78, y, right - 17, y + rowHeight}, skin.text, 13, 450,
                DWRITE_TEXT_ALIGNMENT_CENTER);
        field(id, {start - 9, y + 6, end + 9, y + rowHeight - 6}, name, low, high);
        nextRow();
    }
    void link(int id, const std::wstring &name, bool bare = false) {
        float cy = y + rowHeight / 2;
        Box r{left + 8, y + 5, right - 8, y + rowHeight - 5};
        if (hoverId == id)
            c.rect(r, skin.accent, .065f, 8);
        if (bare)
            c.glyph(0xE72C, left + 10, cy, 13, skin.link);
        c.label(name, {left + (bare ? 24 : 17), y, right - 30, y + rowHeight}, skin.link,
                bare ? 13.f : 14.f);
        if (!bare)
            c.glyph(0xE76C, right - 22, cy, 12, skin.muted);
        if (bare) {
            r.left = left;
            r.right = std::min(right, left + 215);
        }
        field(id, r, name);
        if (bare)
            y += rowHeight;
        else
            nextRow();
    }
    void info(const std::wstring &name) {
        c.label(name, {left + 17, y, right - 17, y + rowHeight}, skin.muted, 13);
        nextRow();
    }
    void segments(int a, int b, float x, float cy, float length, const wchar_t *one, const wchar_t *two,
                  bool second) {
        c.rect({x, cy - 16, x + length, cy + 16}, skin.segment, 1, 9);
        float each = (length - 6) / 2;
        for (int k = 0; k < 2; k++) {
            float l = x + 3 + each * k;
            Box button{l, cy - 13, l + each, cy + 13};
            int id = k ? b : a;
            if (second == bool(k)) {
                c.rect({l, cy - 12, l + each, cy + 14}, 0, .09f, 7);
                c.rect(button, skin.selected, 1, 7);
            } else if (hoverId == id)
                c.rect(button, skin.text, .06f, 7);
            c.label(k ? two : one, button, skin.text, 13, second == bool(k) ? 600 : 400,
                    DWRITE_TEXT_ALIGNMENT_CENTER);
            field(id, button,
                  std::wstring(k ? two : one) + (second == bool(k) ? tr(L" 已选", L" Selected") : L""));
        }
    }
    int remaining{};
    void nextRow() {
        y += rowHeight;
        if (--remaining > 0)
            c.segment(left + 17, y, right - 17, y, skin.text, 1, .09f);
    }
    void section(const std::wstring &name, int count, bool lineTabs = false) {
        y += 14;
        c.label(name, {left + 3, y, right, y + 32}, skin.text, 14, 600);
        if (lineTabs)
            segments(First, Second, right - 176, y + 16, 176, tr(L"当前句", L"Current"),
                     tr(L"其他行", L"Other lines"), row != 0);
        y += 40;
        remaining = count;
        Box group{left, y, right, y + count * rowHeight};
        c.rect(group, skin.card, 1, 14);
        c.edge(group, 14, skin.text, highContrast ? .9f : .085f, .85f);
    }
    void content(int tone) {
        auto &l = theme.lines[row];
        switch (page) {
        case General: {
            section(tr(L"界面", L"Interface"), 3);
            choice(SchemeMenu, tr(L"外观", L"Appearance"),
                   prefs.scheme == Scheme::System  ? tr(L"跟随系统", L"System")
                   : prefs.scheme == Scheme::Light ? tr(L"浅色", L"Light")
                                                   : tr(L"深色", L"Dark"));
            choice(LanguageMenu, tr(L"语言", L"Language"), tr(L"简体中文", L"English"));
            flag(Accent, tr(L"强调色跟随专辑", L"Use album accent"), prefs.albumAccent);
            section(tr(L"启动", L"Startup"), 2);
            flag(Boot, tr(L"登录 Windows 时启动监听", L"Start watcher at sign-in"), boot);
            info(tr(L"打开 Apple Music 后自动显示桌面歌词。",
                    L"Show lyrics automatically when Apple Music opens."));
            break;
        }
        case Appearance: {
            section(tr(L"文字", L"Text"), 4, true);
            choice(Font, tr(L"字体", L"Font"), l.font);
            range(Size, tr(L"字号", L"Size"), 10, 90);
            range(Weight, tr(L"字重", L"Weight"), 100, 900);
            float cy = y + rowHeight / 2;
            float len = english ? 181.f : 164.f;
            c.label(tr(L"文字颜色", L"Text color"), {left + 17, y, right - 240, y + rowHeight},
                    skin.text, 14);
            segments(ManualColor, Album, right - 16 - len, cy, len, tr(L"自选颜色", L"Custom"),
                     tr(L"专辑单色", L"Album tint"), theme.cover);
            float x = right - len - 41;
            c.dot(x, cy, 12, skin.text, .18f);
            c.dot(x, cy, 11, skin.card);
            c.dot(x, cy, 9.7f, palette(theme, tone).lines[row].color);
            field(Color, {x - 15, cy - 15, x + 15, cy + 15}, tr(L"选择文字颜色", L"Choose text color"));
            nextRow();
            section(tr(L"专辑氛围", L"Album glow"), 2);
            flag(AlbumGlow, tr(L"光晕跟随专辑封面", L"Use album color for glow"), theme.albumGlow);
            range(Glow, tr(L"光晕强度", L"Glow strength"), 0, 12);
            y += 3;
            link(Reset, tr(L"恢复本页默认设置", L"Reset this page"), true);
            section(tr(L"更多文字选项", L"More text options"), 5 + int(l.blend && !theme.cover));
            range(Spacing, tr(L"字距", L"Letter spacing"), -2, 15);
            range(Opacity, tr(L"不透明度", L"Opacity"), 5, 100, L"%");
            range(Outline, tr(L"描边", L"Outline"), 0, 6);
            range(Shadow, tr(L"阴影", L"Shadow"), 0, 12);
            if (theme.cover)
                info(tr(L"专辑单色应用于所有行，切换到自选颜色可使用渐变。",
                        L"Album tint applies to all lines. Custom colors support gradients."));
            else {
                flag(Blend, tr(L"文字渐变", L"Text gradient"), l.blend);
                if (l.blend)
                    link(GradientColor, tr(L"选择渐变末色", L"Choose end color"));
            }
            section(tr(L"主题", L"Themes"), 5);
            link(Preset, tr(L"原生风格", L"Original"));
            link(White, tr(L"极简白", L"Simple white"));
            link(Neon, tr(L"霓虹渐变", L"Neon gradient"));
            link(Import, tr(L"导入主题…", L"Import theme…"));
            link(Export, tr(L"导出主题…", L"Export theme…"));
            return;
        }
        case Layout: {
            section(tr(L"浮窗", L"Overlay"), 3);
            choice(StyleMenu, tr(L"显示风格", L"Style"), styleNames().at(int(theme.style)));
            if (theme.style == Style::Island)
                info(tr(L"迷你胶囊使用单行，其他风格保留原行数。",
                        L"Mini player uses one line and keeps your layout for other styles."));
            else
                choice(RowMenu, tr(L"歌词行数", L"Lines"), std::to_wstring(theme.lineCount));
            choice(Alignment, tr(L"水平对齐", L"Alignment"), alignNames().at(int(theme.alignment)));
            section(tr(L"排版与换行", L"Typesetting"), 3);
            range(Gap, tr(L"行距", L"Line spacing"), 0, 40);
            range(Minimum, tr(L"最小字号", L"Minimum size"), 9, 40);
            range(Motion, tr(L"滚动动效强度", L"Motion"), 0, 100, L"%");
            break;
        }
        case Effects:
            section(tr(L"材质", L"Material"), 2);
            choice(GlassMenu, tr(L"玻璃效果", L"Glass style"),
                   theme.glass == Glass::Liquid ? tr(L"轻量液态玻璃", L"Lightweight glass")
                                                : tr(L"节能磨砂玻璃", L"Frosted glass"));
            info(tr(L"只绘制透明层和边缘光，不采集桌面画面。",
                    L"Translucent surfaces and highlights, without desktop capture."));
            y += 20;
            c.glass({left, y, right, y + 56}, 28, theme.glass == Glass::Liquid, tone);
            c.glyph(0xE892, (left + right) / 2 - 55, y + 28, 19, 0xffffff);
            c.dot((left + right) / 2, y + 28, 20, 0xffffff);
            c.glyph(0xE769, (left + right) / 2, y + 28, 15, 0x222333);
            c.glyph(0xE893, (left + right) / 2 + 55, y + 28, 19, 0xffffff);
            y += 64;
            break;
        case Sync:
            section(tr(L"同步", L"Timing"), 4);
            info(status);
            range(Delay, tr(L"提前需时间轴 / 延后", L"Early (timed) / Late"), -3000, 3000, L" ms");
            flag(Translation, tr(L"优先显示官方中文译文", L"Prefer Chinese translations"),
                 prefs.translate);
            flag(Automatic, tr(L"允许自动打开前台歌词面板", L"Open foreground lyrics panel"),
                 prefs.permission == 1);
            section(tr(L"时间轴来源", L"Timing sources"), 5);
            flag(Official, tr(L"使用 Apple Music 本机时间轴", L"Use local Apple Music timing"),
                 prefs.appleTiming);
            flag(Online, tr(L"允许联网匹配 LRCLIB", L"Allow online LRCLIB matching"), prefs.online);
            link(Local, tr(L"本曲选择 LRC 或 TTML 文件…", L"Choose a local LRC or TTML file…"));
            link(Retry, tr(L"恢复自动匹配并重试", L"Retry automatic matching"));
            link(Folder, tr(L"打开本地歌词目录", L"Open local lyrics folder"));
            break;
        case Interaction:
            section(tr(L"鼠标与快捷键", L"Pointer and keyboard"), 4);
            range(Hover, tr(L"控制栏悬停时间", L"Hover delay"), 100, 10000);
            flag(Lock, tr(L"锁定穿透", L"Always click through"), prefs.locked);
            info(hooks.hotkey ? tr(L"Ctrl + Alt + L  切换锁定", L"Ctrl + Alt + L  Toggle lock")
                              : tr(L"快捷键不可用，可从托盘解锁。",
                                   L"Shortcut unavailable. Unlock from the tray."));
            link(Restore, tr(L"恢复浮窗位置和尺寸", L"Restore window size and position"));
            break;
        case About:
            section(tr(L"关于", L"About"), 4);
            info(tr(L"Apple Music 桌面歌词    0.4.4    ·    MIT",
                    L"Apple Music Desktop Lyrics    0.4.4    ·    MIT"));
            link(Latest, tr(L"在 GitHub 查看更新", L"View releases on GitHub"));
            link(Github, tr(L"项目主页", L"Project home"));
            info(tr(L"独立社区项目，与 Apple Inc. 无隶属关系。",
                    L"Independent community project. Not affiliated with Apple Inc."));
            return;
        }
        y += 3;
        link(Reset, tr(L"恢复本页默认设置", L"Reset this page"), true);
    }
    std::vector<const wchar_t *> styleNames() const {
        return {tr(L"原生透明", L"Transparent"), tr(L"磨砂玻璃", L"Frosted"),
                tr(L"液态玻璃", L"Liquid glass"), tr(L"迷你胶囊", L"Mini player"),
                tr(L"白底黑字", L"Paper")};
    }
    std::vector<const wchar_t *> alignNames() const {
        return {tr(L"居中", L"Center"), tr(L"左对齐", L"Left"), tr(L"右对齐", L"Right")};
    }
    void render() {
        auto art = hooks.artwork ? hooks.artwork() : Cover{};
        int tone = art ? art->color : -1;
        // The preview remains useful when nothing is playing. Never substitute
        // its sample color for a missing album cover on the real desktop.
        int previewTone = tone < 0 ? 0xffcfac : tone;
        const auto s = skin;
        if (prefs.albumAccent && tone >= 0 && !highContrast) {
            skin.accent = mixRGB(tone, 0x111829, .49f);
            skin.link = dark ? tone : mixRGB(tone, 0x0b1520, .67f);
        }
        const wchar_t *titles[] = {tr(L"通用", L"General"),
                                   tr(L"歌词外观", L"Appearance"),
                                   tr(L"布局与动画", L"Layout & motion"),
                                   tr(L"玻璃与效果", L"Glass & effects"),
                                   tr(L"歌词同步", L"Lyric timing"),
                                   tr(L"交互与快捷键", L"Interaction"),
                                   tr(L"关于", L"About")};
        constexpr int colors[] = {0x858991, 0x0a79f3, 0x9259e3, 0x05a9ba, 0xeb5574, 0xea912c, 0x7c8391};
        constexpr wchar_t icons[] = {0xe713, 0xe8d2, 0xe8a1, 0xe81e, 0xe823, 0xe765, 0xe946};
        c.begin(width, height, scale, skin.base, 1);
        float margin = w < 790 ? 18.f : 30.f;
        side = w < 790 ? 174.f : 214.f;
        left = side + margin;
        right = w - margin;
        const bool shortMode = h < 610;
        float top = shortMode ? 52.f : 69.f;
        if (highContrast)
            c.rect({0, 0, side, h}, skin.card);
        else {
            int start = dark ? 0x292534 : 0xf5f2fa, end = dark ? 0x111425 : 0xe8ecf3;
            if (theme.glass == Glass::Liquid && prefs.albumAccent && tone >= 0)
                start = mixRGB(start, tone, dark ? .075f : .12f);
            c.wash({0, 0, side, h}, 0, start, end);
        }
        c.segment(side, 0, side, h, skin.text, 1, .10f);
        if (!logo.bytes.empty())
            c.image(logo.bytes.data(), logo.w, logo.h, {18, top / 2 - 19, 56, top / 2 + 19}, 9);
        c.label(tr(L"桌面歌词", L"Desktop Lyrics"), {64, 0, side - 5, top}, skin.text,
                w < 790 ? 14.f : 16.f, 650);
        for (int i = 0; i < 7; i++) {
            float yy = top + 9 + (shortMode ? 40 : 44) * float(i);
            if (i == page)
                c.rect({12, yy, side - 12, yy + 39}, mixRGB(skin.accent, 0, .085f), 1, 10);
            else if (hoverId == navFirst + i)
                c.rect({12, yy, side - 12, yy + 39}, skin.text, .07f, 10);
            if (i != page)
                c.rect({24, yy + 8, 47, yy + 31}, colors[i], 1, 6);
            c.glyph(icons[i], 35.5f, yy + 19.5f, 15, 0xffffff);
            c.label(titles[i], {56, yy, side - 16, yy + 39}, i == page ? 0xffffff : skin.text, 14,
                    i == page ? 600 : 400);
            field(navFirst + i, {12, yy, side - 12, yy + 39}, titles[i]);
        }
        c.label(titles[page], {left, 0, right, top}, skin.text, 22, 650);
        float ph = std::clamp(h * .225f, 86.f, 158.f);
        Box image{left, top, right, top + ph};
        if (!sky.bytes.empty())
            c.image(sky.bytes.data(), sky.w, sky.h, image, 16);
        else
            c.wash(image, 16, 0x7d5577, 0x142244);
        const View demoView =
            english ? View{L"Evening lights",       L"Shadows at the window", true, false, 2,
                           L"Before the last train"}
                    : View{L"晚风吹过街角的灯", L"影子落在窗前", true, false, 2, L"月色落在屋檐"};
        float avail = right - left - 8;
        float factor = std::min(.93f, avail / 400.f);
        float block = painter.measure(c, demoView, theme, avail / factor);
        factor = std::min(factor, (ph - 6) / std::max(1.f, block));
        float span = avail / factor;
        c.target->SetTransform(D2D1::Matrix3x2F::Scale(factor, factor) *
                               D2D1::Matrix3x2F::Translation(left + 4, top));
        painter.paint(c, {0, 0, span, ph / factor}, demoView, theme, previewTone, art);
        c.target->SetTransform(D2D1::Matrix3x2F::Identity());
        clip = top + ph + 4;
        c.target->PushAxisAlignedClip({side + 1, clip, w, h}, D2D1_ANTIALIAS_MODE_ALIASED);
        y = clip - scroll;
        content(previewTone);
        float total = y + scroll - clip + 13;
        scrollMax = std::max(0.f, total - (h - clip));
        if (scroll > scrollMax) {
            scroll = scrollMax;
            scrollAgain = true;
        }
        if (scrollMax > 0) {
            const float thumb = (h - clip) * (h - clip) / total;
            float offset = (h - clip - thumb) * scroll / scrollMax;
            c.rect({w - 8, clip + offset, w - 4, clip + offset + thumb}, skin.muted, .38f, 2);
        }
        c.target->PopAxisAlignedClip();
        skin = s;
        if (!c.finish())
            InvalidateRect(window, nullptr, FALSE);
    }
    void paint(HDC out) {
        if (painting)
            return;
        RECT rc{};
        GetClientRect(window, &rc);
        if (rc.right <= 0 || rc.bottom <= 0)
            return;
        painting = true;
        scale = GetDpiForWindow(window) / 96.f;
        // Narrow work areas can still show every control at high display scaling.
        scale = std::min({scale, rc.right / 660.f, rc.bottom / 395.f});
        width = rc.right;
        height = rc.bottom;
        w = width / scale;
        h = height / scale;
        for (auto &[id, fieldView] : fields)
            fieldView.visible = false;
        scrollAgain = false;
        render();
        for (auto &[id, fieldView] : fields)
            if (!fieldView.visible && IsWindowVisible(fieldView.control))
                ShowWindow(fieldView.control, SW_HIDE);
        BitBlt(out, 0, 0, width, height, c.dc, 0, 0, SRCCOPY);
        painting = false;
        if (scrollAgain)
            InvalidateRect(window, nullptr, FALSE);
    }
    int menu(int id, const std::vector<const wchar_t *> &names, int current) {
        auto list = CreatePopupMenu();
        if (!list)
            return current;
        for (int i = 0; i < int(names.size()); i++)
            AppendMenu(list, MF_STRING | (i == current ? MF_CHECKED : 0), i + 1, names[i]);
        RECT rc{};
        GetWindowRect(fields.at(id).control, &rc);
        auto choice = TrackPopupMenu(list, TPM_RETURNCMD | TPM_RIGHTALIGN | TPM_RIGHTBUTTON, rc.right,
                                     rc.bottom, 0, window, nullptr);
        DestroyMenu(list);
        return choice ? choice - 1 : current;
    }
    void chooseColor(bool end) {
        auto &l = theme.lines[row];
        int &n = end ? l.gradient : theme.style == Style::Paper ? theme.paper[row] : l.color;
        static COLORREF custom[16]{};
        CHOOSECOLOR cc{sizeof(cc)};
        cc.hwndOwner = window;
        cc.lpCustColors = custom;
        cc.Flags = CC_FULLOPEN | CC_RGBINIT;
        cc.rgbResult = RGB(n >> 16, n >> 8, n);
        if (ChooseColor(&cc)) {
            n = RGB(GetBValue(cc.rgbResult), GetGValue(cc.rgbResult), GetRValue(cc.rgbResult));
            theme.cover = false;
            l.blend = end;
        }
    }
    void chooseFont() {
        auto &l = theme.lines[row];
        LOGFONT lf{};
        wcscpy_s(lf.lfFaceName, l.font.c_str());
        lf.lfHeight = -px(float(l.size));
        lf.lfWeight = l.weight;
        CHOOSEFONT cf{sizeof cf};
        cf.hwndOwner = window;
        cf.lpLogFont = &lf;
        cf.Flags = CF_SCREENFONTS | CF_INITTOLOGFONTSTRUCT | CF_NOVERTFONTS;
        if (ChooseFont(&cf)) {
            l.font = lf.lfFaceName;
            l.size = std::clamp(MulDiv(cf.iPointSize, 96, 720), 10, 90);
            l.weight = std::clamp(int(lf.lfWeight), 100, 900);
        }
    }
    void themeFile(bool save) {
        wchar_t name[1024]{};
        OPENFILENAME f{sizeof f};
        f.hwndOwner = window;
        f.lpstrFilter =
            english ? L"Lyrics theme (*.json)\0*.json\0\0" : L"歌词主题 (*.json)\0*.json\0\0";
        f.lpstrDefExt = L"json";
        f.lpstrFile = name;
        f.nMaxFile = 1024;
        f.Flags = OFN_NOCHANGEDIR | OFN_PATHMUSTEXIST | (save ? OFN_OVERWRITEPROMPT : OFN_FILEMUSTEXIST);
        if ((save ? GetSaveFileName(&f) : GetOpenFileName(&f)) &&
            !(save ? exportTheme(theme, name) : importTheme(theme, name)))
            MessageBox(window,
                       tr(L"主题文件不可用，已保留原样式。",
                          L"Could not use this theme file. Your existing theme is unchanged."),
                       tr(L"桌面歌词", L"Desktop Lyrics"), MB_ICONWARNING);
    }
    void command(int action) {
        if (hooks.action)
            hooks.action(action);
    }
    void reset() {
        Preferences defaults;
        auto &t = defaults.theme;
        switch (page) {
        case General:
            prefs.scheme = Scheme::System;
            prefs.language = Language::Chinese;
            prefs.albumAccent = false;
            updateSkin();
            break;
        case Appearance:
            theme.lines[0] = t.lines[0];
            theme.lines[1] = t.lines[1];
            theme.paper = t.paper;
            theme.cover = t.cover;
            theme.albumGlow = t.albumGlow;
            break;
        case Layout:
            theme.lineCount = t.lineCount;
            theme.alignment = t.alignment;
            theme.style = t.style;
            theme.motion = t.motion;
            theme.gap = t.gap;
            theme.minimum = t.minimum;
            break;
        case Effects:
            theme.glass = t.glass;
            break;
        case Sync:
            prefs.delay = 0;
            prefs.translate = true;
            if (prefs.appleTiming)
                command(13);
            if (prefs.online)
                command(9);
            if (prefs.permission == 1)
                command(2);
            break;
        case Interaction:
            prefs.hoverMs = defaults.hoverMs;
            if (prefs.locked)
                command(4);
            break;
        }
        scroll = 0;
    }
    void click(int id) {
        if (id == IDCANCEL) {
            PostMessage(window, WM_CLOSE, 0, 0);
            return;
        }
        if (id >= navFirst && id < navFirst + 7) {
            page = id - navFirst;
            scroll = 0;
            if (page == Sync && hooks.source) {
                status = hooks.source();
                SetTimer(window, 1, 900, nullptr);
            } else
                KillTimer(window, 1);
            InvalidateRect(window, nullptr, FALSE);
            UpdateWindow(window);
            return;
        }
        auto it = fields.find(id);
        if (it == fields.end() || !it->second.visible)
            return;
        switch (id) {
        case First:
        case Second:
            row = id - First;
            InvalidateRect(window, nullptr, FALSE);
            return;
        case Font:
            chooseFont();
            break;
        case ManualColor:
            if (theme.cover)
                theme.cover = false;
            else
                chooseColor(false);
            break;
        case Color:
            chooseColor(false);
            break;
        case GradientColor:
            chooseColor(true);
            break;
        case Blend:
            theme.lines[row].blend = !theme.lines[row].blend;
            break;
        case Album:
            theme.cover = true;
            break;
        case AlbumGlow:
            theme.albumGlow = !theme.albumGlow;
            break;
        case Import:
        case Export:
            themeFile(id == Export);
            break;
        case Preset:
        case White:
        case Neon:
            theme = preset(id - Preset);
            scroll = 0;
            break;
        case StyleMenu:
            theme.style = Style(menu(id, styleNames(), int(theme.style)));
            break;
        case RowMenu:
            theme.lineCount = menu(id, {L"1", L"2", L"3"}, theme.lineCount - 1) + 1;
            break;
        case Alignment:
            theme.alignment = Align(menu(id, alignNames(), int(theme.alignment)));
            break;
        case SchemeMenu:
            prefs.scheme = Scheme(
                menu(id, {tr(L"跟随系统", L"System"), tr(L"浅色", L"Light"), tr(L"深色", L"Dark")},
                     int(prefs.scheme)));
            updateSkin();
            break;
        case LanguageMenu:
            prefs.language = Language(menu(id, {L"简体中文", L"English"}, int(prefs.language)));
            updateSkin();
            break;
        case GlassMenu:
            theme.glass = Glass(menu(
                id, {tr(L"轻量液态玻璃", L"Lightweight glass"), tr(L"节能磨砂玻璃", L"Frosted glass")},
                int(theme.glass)));
            break;
        case Boot:
            if (hooks.setStartup)
                hooks.setStartup(!boot);
            updateSkin();
            break;
        case Accent:
            prefs.albumAccent = !prefs.albumAccent;
            break;
        case Translation:
            prefs.translate = !prefs.translate;
            break;
        case Official:
            command(13);
            break;
        case Online:
            command(9);
            break;
        case Local:
            command(10);
            break;
        case Retry:
            command(11);
            break;
        case Folder:
            command(12);
            break;
        case Automatic:
            command(2);
            break;
        case Lock:
            command(4);
            break;
        case Restore:
            command(6);
            break;
        case Latest:
        case Github:
            ShellExecute(window, L"open",
                         id == Latest
                             ? L"https://github.com/SSSZZZCCC112233/Apple-Music-Desktop-Lyrics/releases"
                             : L"https://github.com/SSSZZZCCC112233/Apple-Music-Desktop-Lyrics",
                         nullptr, nullptr, SW_SHOWNORMAL);
            return;
        case Reset:
            reset();
            break;
        default:
            return;
        }
        changed();
        UpdateWindow(window);
    }
    LRESULT message(UINT m, WPARAM wp, LPARAM lp) {
        switch (m) {
        case WM_GETMINMAXINFO: {
            auto *limits = (MINMAXINFO *)lp;
            UINT dpi = GetDpiForWindow(window);
            MONITORINFO mi{sizeof mi};
            GetMonitorInfo(MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST), &mi);
            limits->ptMinTrackSize = {
                std::min<LONG>(sizeAt(676, dpi), mi.rcWork.right - mi.rcWork.left),
                std::min<LONG>(sizeAt(460, dpi), mi.rcWork.bottom - mi.rcWork.top)};
            return 0;
        }
        case WM_DPICHANGED: {
            auto r = (RECT *)lp;
            SetWindowPos(window, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top,
                         SWP_NOACTIVATE | SWP_NOZORDER);
            return 0;
        }
        case WM_SETTINGCHANGE:
        case WM_THEMECHANGED:
            updateSkin();
            [[fallthrough]];
        case WM_SIZE:
            if (!IsIconic(window))
                InvalidateRect(window, nullptr, FALSE);
            return 0;
        case WM_ERASEBKGND:
            return 1;
        case WM_DRAWITEM:
            return TRUE;
        case WM_PAINT: {
            PAINTSTRUCT ps{};
            HDC dc = BeginPaint(window, &ps);
            try {
                paint(dc);
            } catch (...) {
                EndPaint(window, &ps);
                throw;
            }
            EndPaint(window, &ps);
            return 0;
        }
        case WM_PRINTCLIENT:
            paint((HDC)wp);
            return 0;
        case WM_MOUSEWHEEL:
            scrollBy(-GET_WHEEL_DELTA_WPARAM(wp) * .82f);
            return 0;
        case WM_KEYDOWN:
            if (wp == VK_ESCAPE)
                DestroyWindow(window);
            return 0;
        case WM_COMMAND:
            if (HIWORD(wp) == BN_CLICKED)
                click(LOWORD(wp));
            return 0;
        case WM_HSCROLL:
            if (lp && !painting) {
                int id = GetDlgCtrlID((HWND)lp);
                auto it = fields.find(id);
                if (it != fields.end() && it->second.visible && it->second.slider)
                    changeSlider(id, int(SendMessage((HWND)lp, TBM_GETPOS, 0, 0)) * step(id));
            }
            return 0;
        case WM_TIMER:
            if (hooks.source && page == Sync) {
                auto updated = hooks.source();
                if (updated != status) {
                    status = updated;
                    InvalidateRect(window, nullptr, FALSE);
                }
            }
            return 0;
        }
        return DefWindowProc(window, m, wp, lp);
    }
    static LRESULT CALLBACK proc(HWND hnd, UINT m, WPARAM wp, LPARAM lp) {
        auto *e = reinterpret_cast<Editor *>(GetWindowLongPtr(hnd, GWLP_USERDATA));
        if (!e)
            return DefWindowProc(hnd, m, wp, lp);
        if (m == WM_NCDESTROY) {
            SetWindowLongPtr(hnd, GWLP_USERDATA, 0);
            if (e->hooks.closed)
                e->hooks.closed();
            delete e;
            return DefWindowProc(hnd, m, wp, lp);
        }
        try {
            return e->message(m, wp, lp);
        } catch (...) {
            PostMessage(hnd, WM_CLOSE, 0, 0);
            return 0;
        }
    }
};
} // namespace
HWND editStyle(HINSTANCE inst, Preferences &prefs, SettingsHooks hooks) {
    INITCOMMONCONTROLSEX init{sizeof(init), ICC_BAR_CLASSES};
    InitCommonControlsEx(&init);
    WNDCLASSW wc{};
    wc.lpfnWndProc = Editor::proc;
    wc.hInstance = inst;
    wc.lpszClassName = L"AMLyrics.Style";
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.hIcon = LoadIcon(inst, MAKEINTRESOURCE(101));
    RegisterClass(&wc);
    POINT p{};
    GetCursorPos(&p);
    MONITORINFO mi{sizeof mi};
    GetMonitorInfo(MonitorFromPoint(p, MONITOR_DEFAULTTONEAREST), &mi);
    const auto a = mi.rcWork;
    DWORD style = WS_OVERLAPPEDWINDOW;
    auto h = CreateWindowEx(WS_EX_APPWINDOW, wc.lpszClassName, L"Apple Music 桌面歌词", style,
                            a.left + 20, a.top + 20, 640, 480, nullptr, nullptr, inst, nullptr);
    if (!h)
        return nullptr;
    UINT dpi = GetDpiForWindow(h);
    RECT r{0, 0, sizeAt(912, dpi), sizeAt(694, dpi)};
    AdjustWindowRectExForDpi(&r, style, FALSE, 0, dpi);
    int w = std::min(a.right - a.left, r.right - r.left),
        height = std::min(a.bottom - a.top, r.bottom - r.top);
    SetWindowPos(h, nullptr, a.left + (a.right - a.left - w) / 2,
                 a.top + (a.bottom - a.top - height) / 2, w, height, SWP_NOZORDER | SWP_NOACTIVATE);
    auto e = std::make_unique<Editor>(prefs, std::move(hooks));
    e->window = h;
    e->assets();
    e->updateSkin();
    SetWindowLongPtr(h, GWLP_USERDATA, (LONG_PTR)e.release());
    ShowWindow(h, SW_SHOWNORMAL);
    // A launcher may set SW_HIDE for the very first ShowWindow call.
    if (!IsWindowVisible(h))
        ShowWindow(h, SW_SHOW);
    UpdateWindow(h);
    SetForegroundWindow(h);
    return h;
}
} // namespace lyrics
