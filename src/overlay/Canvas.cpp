#include "Canvas.h"
#include "Appearance.h"
#include <stdexcept>
#include <cmath>
namespace lyrics {
void checkDraw(HRESULT hr) {
    if (FAILED(hr))
        throw std::runtime_error("Direct2D drawing failure");
}
Canvas::Canvas() {
    checkDraw(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, factory.GetAddressOf()));
    checkDraw(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                                  reinterpret_cast<IUnknown **>(text.GetAddressOf())));
    dc = CreateCompatibleDC(nullptr);
    if (!dc)
        throw std::runtime_error("No drawing surface");
}
Canvas::~Canvas() {
    brush.Reset();
    target.Reset();
    if (old)
        SelectObject(dc, old);
    if (bitmap)
        DeleteObject(bitmap);
    DeleteDC(dc);
}
void Canvas::begin(int w, int h, float factor, int bg, float opacity) {
    if (w <= 0 || h <= 0 || factor <= 0)
        throw std::runtime_error("Invalid canvas bounds");
    if (width != w || height != h || !target || !brush) {
        brush.Reset();
        target.Reset();
        if (old)
            SelectObject(dc, old);
        old = nullptr;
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
            throw std::runtime_error("No bitmap");
        old = SelectObject(dc, bitmap);
        width = w;
        height = h;
        auto props = D2D1::RenderTargetProperties(
            D2D1_RENDER_TARGET_TYPE_DEFAULT,
            D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96, 96);
        checkDraw(factory->CreateDCRenderTarget(&props, &target));
        RECT rc{0, 0, w, h};
        checkDraw(target->BindDC(dc, &rc));
        target->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
        checkDraw(target->CreateSolidColorBrush(D2D1::ColorF(0xffffff), &brush));
    }
    scale = factor;
    target->SetDpi(96 * factor, 96 * factor);
    target->BeginDraw();
    target->SetTransform(D2D1::Matrix3x2F::Identity());
    target->Clear(D2D1::ColorF(UINT32(bg), opacity));
}
bool Canvas::finish() {
    auto status = target->EndDraw();
    if (status == D2DERR_RECREATE_TARGET) {
        target.Reset();
        return false;
    }
    checkDraw(status);
    return true;
}
void Canvas::present(HWND hwnd, RECT bounds, float opacity) {
    POINT dest{bounds.left, bounds.top}, src{};
    SIZE size{width, height};
    BLENDFUNCTION blend{AC_SRC_OVER, 0, BYTE(255 * std::clamp(opacity, 0.f, 1.f)), AC_SRC_ALPHA};
    if (!UpdateLayeredWindow(hwnd, nullptr, &dest, &size, dc, &src, 0, &blend, ULW_ALPHA))
        throw std::runtime_error("Layered window update");
}
ID2D1SolidColorBrush *Canvas::ink(int rgb, float alpha) {
    brush->SetColor(D2D1::ColorF(UINT32(rgb), alpha));
    return brush.Get();
}
void Canvas::rect(Box r, int rgb, float alpha, float radius) {
    target->FillRoundedRectangle(D2D1::RoundedRect(r, radius, radius), ink(rgb, alpha));
}
void Canvas::edge(Box r, float radius, int rgb, float alpha, float size) {
    target->DrawRoundedRectangle(D2D1::RoundedRect(r, radius, radius), ink(rgb, alpha), size);
}
void Canvas::segment(float x, float y, float a, float b, int rgb, float line, float alpha) {
    target->DrawLine({x, y}, {a, b}, ink(rgb, alpha), line);
}
void Canvas::dot(float x, float y, float radius, int rgb, float alpha) {
    target->FillEllipse(D2D1::Ellipse({x, y}, radius, radius), ink(rgb, alpha));
}
void Canvas::wash(Box r, float radius, int start, int end, float alpha, bool across) {
    D2D1_GRADIENT_STOP stops[] = {{0, D2D1::ColorF(UINT32(start), alpha)},
                                  {1, D2D1::ColorF(UINT32(end), alpha)}};
    ComPtr<ID2D1GradientStopCollection> colors;
    ComPtr<ID2D1LinearGradientBrush> gradient;
    checkDraw(target->CreateGradientStopCollection(stops, 2, &colors));
    checkDraw(target->CreateLinearGradientBrush(
        D2D1::LinearGradientBrushProperties({r.left, r.top}, {across ? r.right : r.left, r.bottom}),
        colors.Get(), &gradient));
    target->FillRoundedRectangle(D2D1::RoundedRect(r, radius, radius), gradient.Get());
}
void Canvas::label(std::wstring_view caption, Box r, int rgb, float size, int weight,
                   DWRITE_TEXT_ALIGNMENT align, float alpha, const wchar_t *family) {
    if (caption.empty() || r.right <= r.left || r.bottom <= r.top)
        return;
    ComPtr<IDWriteTextFormat> fmt;
    checkDraw(text->CreateTextFormat(family, nullptr, DWRITE_FONT_WEIGHT(weight),
                                     DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, size,
                                     L"zh-CN", &fmt));
    fmt->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
    fmt->SetTextAlignment(align);
    fmt->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    target->DrawText(caption.data(), UINT32(caption.size()), fmt.Get(), r, ink(rgb, alpha),
                     D2D1_DRAW_TEXT_OPTIONS_CLIP);
}
void Canvas::glyph(wchar_t symbol, float x, float y, float size, int rgb, float alpha) {
    label(std::wstring_view(&symbol, 1), {x - size, y - size, x + size, y + size}, rgb, size, 400,
          DWRITE_TEXT_ALIGNMENT_CENTER, alpha, L"Segoe Fluent Icons");
}
void Canvas::glass(Box r, float radius, bool liquid, int tint, bool pale) {
    // Static layers only. Never sample or capture windows behind the lyrics.
    int base = pale ? 0xfafafa : 0x202135;
    if (!liquid) {
        rect(r, base, .90f, radius);
        edge(r, radius, 0xffffff, .22f);
        return;
    }
    int hue = tint < 0 ? 0xb8b8ef : tint;
    wash(r, radius, mixRGB(base, hue, pale ? .04f : .24f), mixRGB(base, hue, pale ? .02f : .06f),
         pale ? .97f : .83f, true);
    edge(r, radius, 0xffffff, pale ? .84f : .48f);
    edge({r.left + 1.7f, r.top + 1.7f, r.right - 1.7f, r.bottom - 1.7f}, radius - 1.7f, 0xffffff, .095f,
         2);
    segment(r.left + radius, r.top + .35f, r.right - radius, r.top + .35f, 0xffffff, 1, .36f);
}
void Canvas::image(const unsigned char *bgra, int w, int h, Box r, float radius) {
    ComPtr<ID2D1Bitmap> bmp;
    auto props = D2D1::BitmapProperties(
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
    checkDraw(target->CreateBitmap({UINT32(w), UINT32(h)}, bgra, w * 4, props, &bmp));
    ComPtr<ID2D1BitmapBrush> pattern;
    checkDraw(target->CreateBitmapBrush(bmp.Get(), &pattern));
    pattern->SetTransform(D2D1::Matrix3x2F::Scale((r.right - r.left) / w, (r.bottom - r.top) / h) *
                          D2D1::Matrix3x2F::Translation(r.left, r.top));
    target->FillRoundedRectangle(D2D1::RoundedRect(r, radius, radius), pattern.Get());
}
} // namespace lyrics
