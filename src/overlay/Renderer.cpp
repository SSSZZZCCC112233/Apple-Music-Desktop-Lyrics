#include "Renderer.h"
#include "lyrics/Guard.h"
#include <d2d1.h>
#include <dwrite_1.h>
#include <cmath>
#include <wrl/client.h>
#include <algorithm>
#include <stdexcept>
using Microsoft::WRL::ComPtr;
namespace lyrics {
static void checked(HRESULT hr) {
    if (FAILED(hr))
        throw std::runtime_error("drawing");
}
struct Renderer::Impl {
    HWND window;
    HDC dc = CreateCompatibleDC(nullptr);
    HBITMAP bitmap{};
    HGDIOBJ old{};
    ComPtr<ID2D1Factory> factory;
    ComPtr<IDWriteFactory> text;
    ComPtr<ID2D1DCRenderTarget> target;
    ComPtr<ID2D1SolidColorBrush> brush;
    int width{}, height{};
    void *pixels{};
    explicit Impl(HWND hwnd) : window(hwnd) {
        checked(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, factory.GetAddressOf()));
        checked(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                                    reinterpret_cast<IUnknown **>(text.GetAddressOf())));
    }
    void resize(int w, int h) {
        if (width == w && height == h && target)
            return;
        brush.Reset();
        target.Reset();
        if (old)
            SelectObject(dc, old);
        if (bitmap)
            DeleteObject(bitmap);
        BITMAPINFO info{};
        auto &b = info.bmiHeader;
        b.biSize = sizeof(b);
        b.biWidth = w;
        b.biHeight = -h;
        b.biPlanes = 1;
        b.biBitCount = 32;
        b.biCompression = BI_RGB;
        bitmap = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &pixels, nullptr, 0);
        if (!bitmap)
            throw std::runtime_error("bitmap");
        old = SelectObject(dc, bitmap);
        width = w;
        height = h;
        auto props = D2D1::RenderTargetProperties(
            D2D1_RENDER_TARGET_TYPE_DEFAULT,
            D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96, 96);
        checked(factory->CreateDCRenderTarget(&props, &target));
        RECT rc{0, 0, w, h};
        checked(target->BindDC(dc, &rc));
        target->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
        checked(target->CreateSolidColorBrush(D2D1::ColorF(0xffffff), &brush));
    }
    ~Impl() {
        target.Reset();
        if (old)
            SelectObject(dc, old);
        if (bitmap)
            DeleteObject(bitmap);
        DeleteDC(dc);
    }

    bool line(const std::wstring &str, Line style, float center, float maxHeight, float scale,
              float minSize, float opacity, uint64_t elapsed) {
        if (str.empty())
            return false;
        float size = std::min(style.size * scale, maxHeight * .78f);
        const float w = float(width) - 32 * scale;
        float minimum = std::min(size, minSize * scale);
        ComPtr<IDWriteTextLayout> layout;
        DWRITE_TEXT_METRICS m{};
        for (int pass = 0; pass < 3; pass++) {
            ComPtr<IDWriteTextFormat> format;
            checked(text->CreateTextFormat(
                style.font.c_str(), nullptr, DWRITE_FONT_WEIGHT(style.weight),
                DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, size, L"zh-CN", &format));
            format->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
            format->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
            layout.Reset();
            checked(text->CreateTextLayout(str.data(), UINT32(str.size()), format.Get(), w,
                                           maxHeight, &layout));
            if (style.spacing) {
                ComPtr<IDWriteTextLayout1> extra;
                if (SUCCEEDED(layout.As(&extra)))
                    extra->SetCharacterSpacing(0, style.spacing * scale, 0,
                                               {0, UINT32(str.size())});
            }
            layout->GetMetrics(&m);
            if (m.width <= w || size <= minimum)
                break;
            size = std::max(minimum, size * (w - 1) / m.width);
        }
        float x = (width - m.width) / 2.f, y = center - maxHeight * .5f;
        bool longLine = m.width > w + .5f;
        if (longLine) {
            float distance = m.width - w;
            float travel = distance / (42 * scale);
            float phase = std::fmod(elapsed / 1000.f, 2 * travel + 2);
            float seconds = std::clamp(std::min(phase - 1, 2 * travel + 1 - phase), 0.f, travel);
            x = 16 * scale - seconds * 42 * scale;
        }
        target->PushAxisAlignedClip(
            D2D1::RectF(5, center - maxHeight / 2 - 3, width - 5.f, center + maxHeight / 2 + 3),
            D2D1_ANTIALIAS_MODE_ALIASED);
        auto drawAt = [&](float dx, float dy) {
            target->DrawTextLayout(D2D1::Point2F(x + dx, y + dy), layout.Get(), brush.Get());
        };
        float alpha = style.opacity * .01f * opacity;
        if (style.shadow) {
            brush->SetColor(D2D1::ColorF(0x090710, .48f * alpha));
            drawAt(0, style.shadow * scale);
        }
        auto ring = [&](float radius) {
            for (int i = 0; i < 8; i++) {
                float a = i * .78539816f;
                drawAt(std::cos(a) * radius, std::sin(a) * radius);
            }
        };
        if (style.glow) {
            brush->SetColor(D2D1::ColorF(style.color, alpha * .065f));
            ring(style.glow * scale * .68f);
        }
        if (style.outline) {
            brush->SetColor(D2D1::ColorF(0x120e19, .42f * alpha));
            ring(style.outline * scale);
        }
        if (style.blend) {
            D2D1_GRADIENT_STOP stops[] = {{0, D2D1::ColorF(style.color, alpha)},
                                          {1, D2D1::ColorF(style.gradient, alpha)}};
            ComPtr<ID2D1GradientStopCollection> colors;
            ComPtr<ID2D1LinearGradientBrush> gradient;
            checked(target->CreateGradientStopCollection(stops, 2, &colors));
            checked(target->CreateLinearGradientBrush(
                D2D1::LinearGradientBrushProperties({x, y}, {x + m.width + 1, y}), colors.Get(),
                &gradient));
            target->DrawTextLayout(D2D1::Point2F(x, y), layout.Get(), gradient.Get());
        } else {
            brush->SetColor(D2D1::ColorF(style.color, alpha));
            drawAt(0, 0);
        }
        target->PopAxisAlignedClip();
        return longLine;
    }
    void toolbar(Renderer &s, float scale) {
        float h = 34 * scale, cell = width / 12.f, alpha = s.bar;
        brush->SetColor(D2D1::ColorF(0x1d1724, .92f * alpha));
        target->FillRoundedRectangle(D2D1::RoundedRect({1, 1, width - 1.f, h}, h / 2, h / 2),
                                     brush.Get());
        wchar_t clock[32], lag[32];
        swprintf_s(clock, L"%lld:%02lld", s.pos / 60000, s.pos / 1000 % 60);
        swprintf_s(lag, L"+%dms", s.delay);
        const wchar_t *labels[] = {L"上首",     s.playing ? L"暂停" : L"播放",
                                   L"下首",     L"♡",
                                   L"音量−",    L"音量+",
                                   clock,       lag,
                                   L"回播放器", L"设置",
                                   L"锁定",     L"隐藏"};
        ComPtr<IDWriteTextFormat> fmt;
        checked(text->CreateTextFormat(L"Microsoft YaHei UI", nullptr, DWRITE_FONT_WEIGHT_SEMI_BOLD,
                                       DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
                                       std::min(13 * scale, cell / 4.45f), L"zh-CN", &fmt));
        fmt->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        fmt->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        for (int i = 0; i < 12; ++i) {
            float x = i * cell;
            if (s.hover == i && i != 3) {
                brush->SetColor(D2D1::ColorF(0xfa315e, alpha * .96f));
                target->FillRoundedRectangle(
                    D2D1::RoundedRect({x + 3, 3, x + cell - 3, h - 3}, h / 2, h / 2), brush.Get());
            }
            brush->SetColor(
                D2D1::ColorF(0xffffff, alpha * (i == 3 || (i == 6 && !s.seek) ? .42f : 1)));
            target->DrawText(labels[i], UINT32(wcslen(labels[i])), fmt.Get(), {x, 0, x + cell, h},
                             brush.Get());
        }
        if (s.duration > 0) {
            float x = cell * 6;
            brush->SetColor(D2D1::ColorF(0xffffff, alpha * .32f));
            target->DrawLine({x + 4, h - 4}, {x + cell - 4, h - 4}, brush.Get(), 2);
            brush->SetColor(D2D1::ColorF(0xff658f, alpha));
            target->DrawLine(
                {x + 4, h - 4},
                {x + 4 + (cell - 8) * std::clamp(float(s.pos) / s.duration, 0.f, 1.f), h - 4},
                brush.Get(), 2);
        }
    }
};
Renderer::Renderer(HWND w) : impl(std::make_unique<Impl>(w)) {}
Renderer::~Renderer() = default;
void Renderer::draw(const View &v, float offset) {
    auto &r = *impl;
    RECT rc{};
    GetWindowRect(r.window, &rc);
    int w = rc.right - rc.left, h = rc.bottom - rc.top;
    if (w <= 0 || h <= 0)
        return;
    r.resize(w, h);
    r.target->BeginDraw();
    // Alpha 1 gives the free window a hit surface, even between glyphs.
    r.target->Clear(D2D1::ColorF(0, locked ? 0.f : 1.f / 255));
    float scale = GetDpiForWindow(r.window) / 96.f;
    float toolbarH = std::min(36 * scale, h * .25f);
    float space = h - toolbarH;
    auto a = theme.lines[0], b = theme.lines[1];
    if (theme.cover && cover >= 0) {
        a.color = cover;
        a.blend = false;
    }
    float gap = std::min(theme.gap * scale, space * .28f);
    float total = std::min(space - gap, scale * (a.size + b.size) * 1.48f);
    float first = total * a.size / (a.size + b.size), second = total - first;
    float top = toolbarH + (space - total - gap) / 2 + offset * scale;
    marquee = r.line(v.primary, a, top + first / 2, first, scale, float(theme.minimum),
                     primaryOpacity(v.highlight), elapsed);
    marquee |= r.line(v.secondary, b, top + first + gap + second / 2, second, scale,
                      float(theme.minimum), 1.f, elapsed);
    if (bar > 0 && !locked)
        r.toolbar(*this, scale);
    auto status = r.target->EndDraw();
    if (status == D2DERR_RECREATE_TARGET) {
        r.target.Reset();
        return;
    }
    checked(status);
    SIZE size{w, h};
    POINT dest{rc.left, rc.top}, src{};
    BLENDFUNCTION blend{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
    if (!UpdateLayeredWindow(r.window, nullptr, &dest, &size, r.dc, &src, 0, &blend, ULW_ALPHA))
        throw std::runtime_error("layer");
}
} // namespace lyrics
