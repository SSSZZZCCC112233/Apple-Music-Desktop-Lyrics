#include "Settings.h"
#include <commctrl.h>
#include <commdlg.h>
#include <dwmapi.h>
#include <memory>
#include <array>
#include <windowsx.h>
namespace lyrics {
namespace {
constexpr int W = 554, H = 589;
struct Editor {
    HWND window{};
    Theme theme;
    int hoverMs = ToolbarHover::defaultMs;
    void updateHoverLabel() {
        wchar_t label[32];
        swprintf_s(label, L"%d.%d 秒", hoverMs / 1000, (hoverMs / 100) % 10);
        SetWindowText(item(130), label);
    }
    Preview preview;
    HFONT font{}, title{};
    HBRUSH bg = CreateSolidBrush(RGB(30, 28, 36));
    HBRUSH section = CreateSolidBrush(RGB(44, 40, 50));
    int row{}, dpi = 96;
    bool done{}, loading{};
    ~Editor() {
        DeleteObject(font);
        DeleteObject(title);
        DeleteObject(bg);
        DeleteObject(section);
    }
    int px(int x) { return MulDiv(x, dpi, 96); }
    HWND item(int id) { return GetDlgItem(window, id); }
    HWND add(const wchar_t *cls, const wchar_t *label, int x, int y, int w, int h, int id,
             DWORD flags = 0) {
        HWND c =
            CreateWindowEx(0, cls, label, WS_CHILD | WS_VISIBLE | flags, px(x), px(y), px(w), px(h),
                           window, (HMENU)(INT_PTR)id, GetModuleHandle(nullptr), nullptr);
        SendMessage(c, WM_SETFONT, (WPARAM)font, TRUE);
        return c;
    }
    void button(int id, const wchar_t *text, int x, int y, int width) {
        add(L"BUTTON", text, x, y, width, 32, id, WS_TABSTOP | BS_OWNERDRAW);
    }
    struct Field {
        const wchar_t *label;
        int low, high;
    };
    static constexpr Field fields[] = {
        {L"字号", 10, 90},     {L"字重", 100, 900}, {L"字距", -2, 15}, {L"不透明度", 5, 100},
        {L"描边", 0, 6},       {L"阴影", 0, 12},    {L"辉光", 0, 12},  {L"行距", 0, 40},
        {L"动效强度", 0, 100}, {L"最小字号", 9, 40}};
    int &field(int i) {
        auto &l = theme.lines[row];
        int *p[] = {&l.size,   &l.weight, &l.spacing, &l.opacity,    &l.outline,
                    &l.shadow, &l.glow,   &theme.gap, &theme.motion, &theme.minimum};
        return *p[i];
    }
    void refresh() {
        loading = true;
        auto &l = theme.lines[row];
        SendMessage(item(110), TBM_SETPOS, TRUE, hoverMs / 100);
        updateHoverLabel();
        SetWindowText(item(20), l.font.c_str());
        for (int i = 0; i < 10; i++) {
            SendMessage(item(100 + i), TBM_SETPOS, TRUE, field(i));
            SetWindowText(item(120 + i), std::to_wstring(field(i)).c_str());
        }
        SetWindowText(item(23), l.blend ? L"渐变  开" : L"渐变  关");
        SetWindowText(item(24), theme.cover ? L"封面配色  开" : L"封面配色  关");
        InvalidateRect(window, nullptr, TRUE);
        RedrawWindow(window, nullptr, nullptr, RDW_INVALIDATE | RDW_ALLCHILDREN);
        loading = false;
        preview(theme, hoverMs, false, false);
    }
    void init() {
        dpi = GetDpiForWindow(window);
        auto face = [&](int size, int weight) {
            return CreateFont(-px(size), 0, 0, 0, weight, 0, 0, 0, DEFAULT_CHARSET, 0, 0,
                              CLEARTYPE_QUALITY, 0, L"Microsoft YaHei UI");
        };
        font = face(14, 500);
        title = face(23, 700);
        BOOL dark = TRUE;
        DWORD backdrop = 3;
        DwmSetWindowAttribute(window, 20, &dark, sizeof dark);
        DwmSetWindowAttribute(window, 38, &backdrop, sizeof backdrop);
        auto heading = add(L"STATIC", L"歌词外观", 24, 18, 192, 38, 1, SS_CENTERIMAGE);
        SendMessage(heading, WM_SETFONT, (WPARAM)title, TRUE);
        button(30, L"导入", 375, 20, 72);
        button(31, L"导出", 455, 20, 74);
        button(10, L"原生风格", 24, 70, 110);
        button(11, L"极简白", 143, 70, 110);
        button(12, L"霓虹渐变", 262, 70, 110);
        button(24, L"", 381, 70, 148);
        button(13, L"当前句", 24, 118, 93);
        button(14, L"第二行", 122, 118, 93);
        button(20, L"", 224, 118, 305);
        button(21, L"文字颜色", 24, 161, 155);
        button(22, L"渐变末色", 188, 161, 155);
        button(23, L"", 352, 161, 177);
        for (int i = 0; i < 10; i++) {
            int x = 24 + (i % 2) * 258, y = 216 + (i / 2) * 52;
            add(L"STATIC", fields[i].label, x, y, 84, 23, 140 + i, SS_CENTERIMAGE);
            add(L"STATIC", L"", x + 180, y, 61, 23, 120 + i, SS_RIGHT | SS_CENTERIMAGE);
            auto slider =
                add(TRACKBAR_CLASS, L"", x, y + 22, 244, 25, 100 + i, TBS_NOTICKS | WS_TABSTOP);
            SendMessage(slider, TBM_SETRANGE, TRUE, MAKELPARAM(fields[i].low, fields[i].high));
        }
        add(L"STATIC", L"控制栏悬停时间", 24, 477, 126, 25, 150, SS_CENTERIMAGE);
        auto hover = add(TRACKBAR_CLASS, L"", 151, 477, 295, 25, 110, TBS_NOTICKS | WS_TABSTOP);
        SendMessage(hover, TBM_SETRANGE, TRUE,
                    MAKELPARAM(ToolbarHover::minMs / 100, ToolbarHover::maxMs / 100));
        SendMessage(hover, TBM_SETPAGESIZE, 0, 10);
        add(L"STATIC", L"", 447, 477, 79, 25, 130, SS_RIGHT | SS_CENTERIMAGE);
        add(L"STATIC", L"浮窗实时预览    ·    Ctrl + Alt + L  切换锁定", 24, 505, 505, 22, 3);
        button(32, L"恢复默认", 24, 536, 110);
        button(33, L"取消", 320, 536, 95);
        button(34, L"保存", 425, 536, 104);
        refresh();
    }
    void chooseColor(bool end) {
        auto &l = theme.lines[row];
        int &value = end ? l.gradient : l.color;
        static COLORREF custom[16]{};
        CHOOSECOLOR cc{sizeof(cc)};
        cc.hwndOwner = window;
        cc.lpCustColors = custom;
        cc.Flags = CC_FULLOPEN | CC_RGBINIT;
        cc.rgbResult = RGB(value >> 16, value >> 8, value);
        if (ChooseColor(&cc)) {
            value = RGB(GetBValue(cc.rgbResult), GetGValue(cc.rgbResult), GetRValue(cc.rgbResult));
            if (end)
                l.blend = true;
            else if (row == 0)
                theme.cover = false;
        }
    }
    void file(bool save) {
        wchar_t name[1024] = L"";
        OPENFILENAME f{sizeof(f)};
        f.hwndOwner = window;
        f.lpstrFilter = L"歌词主题 (*.json)\0*.json\0\0";
        f.lpstrDefExt = L"json";
        f.lpstrFile = name;
        f.nMaxFile = 1024;
        f.Flags =
            OFN_NOCHANGEDIR | OFN_PATHMUSTEXIST | (save ? OFN_OVERWRITEPROMPT : OFN_FILEMUSTEXIST);
        if ((save ? GetSaveFileName(&f) : GetOpenFileName(&f)) &&
            !(save ? exportTheme(theme, name) : importTheme(theme, name)))
            MessageBox(window, L"主题文件不可用，已保留原样式。", L"桌面歌词", MB_ICONWARNING);
    }
    void click(int id) {
        auto &l = theme.lines[row];
        switch (id) {
        case 10:
        case 11:
        case 12:
            theme = preset(id - 10);
            break;
        case 13:
        case 14:
            row = id - 13;
            break;
        case 20: {
            LOGFONT lf{};
            wcscpy_s(lf.lfFaceName, l.font.c_str());
            lf.lfHeight = -px(l.size);
            lf.lfWeight = l.weight;
            CHOOSEFONT cf{sizeof(cf)};
            cf.hwndOwner = window;
            cf.lpLogFont = &lf;
            cf.Flags = CF_SCREENFONTS | CF_INITTOLOGFONTSTRUCT | CF_NOVERTFONTS;
            if (ChooseFont(&cf)) {
                l.font = lf.lfFaceName;
                l.size = std::clamp(MulDiv(cf.iPointSize, 96, 720), 10, 90);
                l.weight = std::clamp(int(lf.lfWeight), 100, 900);
            }
            break;
        }
        case 21:
        case 22:
            chooseColor(id == 22);
            break;
        case 23:
            l.blend = !l.blend;
            break;
        case 24:
            theme.cover = !theme.cover;
            break;
        case 30:
        case 31:
            file(id == 31);
            break;
        case 32:
            theme = Theme{};
            hoverMs = ToolbarHover::defaultMs;
            break;
        case 33:
        case 34:
            done = id == 34;
            DestroyWindow(window);
            return;
        default:
            return;
        }
        refresh();
    }
    void draw(DRAWITEMSTRUCT &d) {
        RECT r = d.rcItem;
        HDC dc = d.hDC;
        int i = d.CtlID;
        FillRect(dc, &r, bg);
        auto &l = theme.lines[row];
        bool active = i == 34 || i == row + 13 || (i == 23 && l.blend) || (i == 24 && theme.cover);
        auto old = SelectObject(dc, GetStockObject(DC_BRUSH));
        auto pen = SelectObject(dc, GetStockObject(NULL_PEN));
        SetDCBrushColor(dc, (d.itemState & ODS_SELECTED) ? RGB(150, 39, 76)
                            : active                     ? RGB(213, 39, 83)
                                                         : RGB(63, 57, 73));
        RoundRect(dc, 0, 0, r.right, r.bottom, px(15), px(15));
        if (i == 21 || i == 22) {
            int color = i == 21 ? l.color : l.gradient;
            SetDCBrushColor(dc, RGB(color >> 16, color >> 8, color));
            Ellipse(dc, px(12), px(8), px(28), px(24));
            r.left += px(13);
        }
        SetTextColor(dc, RGB(255, 247, 252));
        SetBkMode(dc, TRANSPARENT);
        wchar_t text[96];
        GetWindowText(d.hwndItem, text, 96);
        DrawText(dc, text, -1, &r, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
        if (d.itemState & ODS_FOCUS)
            DrawFocusRect(dc, &r);
        SelectObject(dc, old);
        SelectObject(dc, pen);
    }
    static LRESULT CALLBACK proc(HWND h, UINT m, WPARAM w, LPARAM l) {
        auto *e = (Editor *)GetWindowLongPtr(h, GWLP_USERDATA);
        if (!e)
            return DefWindowProc(h, m, w, l);
        switch (m) {
        case WM_ERASEBKGND: {
            RECT r;
            GetClientRect(h, &r);
            FillRect((HDC)w, &r, e->bg);
            return 1;
        }
        case WM_CTLCOLORSTATIC:
        case WM_CTLCOLORBTN:
            SetTextColor((HDC)w, RGB(239, 233, 243));
            SetBkColor((HDC)w, RGB(30, 28, 36));
            return (LRESULT)e->bg;
        case WM_DRAWITEM:
            e->draw(*(DRAWITEMSTRUCT *)l);
            return TRUE;
        case WM_COMMAND:
            if (HIWORD(w) == BN_CLICKED)
                e->click(LOWORD(w));
            return 0;
        case WM_HSCROLL:
            if (!e->loading && l) {
                int i = GetDlgCtrlID((HWND)l) - 100;
                if (i == 10) {
                    e->hoverMs = int(SendMessage((HWND)l, TBM_GETPOS, 0, 0)) * 100;
                    e->updateHoverLabel();
                    return 0;
                }
                if (i < 0 || i >= 10)
                    return 0;
                e->field(i) = int(SendMessage((HWND)l, TBM_GETPOS, 0, 0));
                SetWindowText(e->item(120 + i), std::to_wstring(e->field(i)).c_str());
                e->preview(e->theme, e->hoverMs, false, false);
            }
            return 0;
        case WM_NCDESTROY:
            SetWindowLongPtr(h, GWLP_USERDATA, 0);
            e->preview(e->theme, e->hoverMs, true, e->done);
            delete e;
            break;
        }
        return DefWindowProc(h, m, w, l);
    }
};
} // namespace
HWND editStyle(HINSTANCE inst, Theme theme, int hoverMs, Preview preview) {
    INITCOMMONCONTROLSEX init{sizeof(init), ICC_BAR_CLASSES};
    InitCommonControlsEx(&init);
    WNDCLASS wc{};
    wc.lpfnWndProc = Editor::proc;
    wc.hInstance = inst;
    wc.lpszClassName = L"AMLyrics.Style";
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    RegisterClass(&wc);
    UINT dpi = GetDpiForSystem();
    DWORD style = WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
    RECT r{0, 0, MulDiv(W, dpi, 96), MulDiv(H, dpi, 96)};
    AdjustWindowRectExForDpi(&r, style, FALSE, 0, dpi);
    auto h = CreateWindowEx(WS_EX_APPWINDOW, wc.lpszClassName, L"Apple Music 桌面歌词", style,
                            CW_USEDEFAULT, CW_USEDEFAULT, r.right - r.left, r.bottom - r.top,
                            nullptr, nullptr, inst, nullptr);
    if (h) {
        auto e = new Editor;
        e->window = h;
        e->theme = std::move(theme);
        e->hoverMs = hoverMs;
        e->preview = std::move(preview);
        SetWindowLongPtr(h, GWLP_USERDATA, (LONG_PTR)e);
        e->init();
        ShowWindow(h, SW_SHOWNORMAL);
        SetForegroundWindow(h);
    }
    return h;
}
} // namespace lyrics
