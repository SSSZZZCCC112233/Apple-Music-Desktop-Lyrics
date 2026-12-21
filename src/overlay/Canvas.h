#pragma once
#include <windows.h>
#include <d2d1.h>
#include <dwrite_1.h>
#include <wrl/client.h>
#include <string_view>
namespace lyrics {
using Microsoft::WRL::ComPtr;
using Box = D2D1_RECT_F;
void checkDraw(HRESULT);
struct Canvas {
    HDC dc{};
    HBITMAP bitmap{};
    HGDIOBJ old{};
    void *pixels{};
    int width{}, height{};
    float scale = 1.f;
    ComPtr<ID2D1Factory> factory;
    ComPtr<IDWriteFactory> text;
    ComPtr<ID2D1DCRenderTarget> target;
    ComPtr<ID2D1SolidColorBrush> brush;
    Canvas();
    Canvas(const Canvas &) = delete;
    ~Canvas();
    void begin(int w, int h, float factor, int bg = 0, float opacity = 0);
    bool finish();
    void present(HWND, RECT, float opacity = 1.f);
    ID2D1SolidColorBrush *ink(int rgb, float alpha = 1);
    void rect(Box, int rgb, float alpha = 1, float radius = 0);
    void edge(Box, float radius, int rgb, float alpha, float size = 1);
    void segment(float x1, float y1, float x2, float y2, int rgb, float size = 1, float alpha = 1);
    void dot(float x, float y, float r, int rgb, float alpha = 1);
    void wash(Box, float radius, int start, int end, float alpha = 1, bool across = false);
    void label(std::wstring_view caption, Box, int rgb, float size, int weight = 400,
               DWRITE_TEXT_ALIGNMENT align = DWRITE_TEXT_ALIGNMENT_LEADING, float alpha = 1,
               const wchar_t *family = L"Microsoft YaHei UI");
    void glyph(wchar_t symbol, float x, float y, float size, int rgb, float alpha = 1);
    void glass(Box, float radius, bool liquid, int tint, bool pale = false);
    void image(const unsigned char *bgra, int w, int h, Box box, float radius);
};
} // namespace lyrics
