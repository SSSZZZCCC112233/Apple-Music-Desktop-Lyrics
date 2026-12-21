#include "Renderer.h"
#include <cstdio>
namespace lyrics {
namespace {
constexpr int white = 0xffffff;
void transport(Canvas &c, int id, float x, float y, int color, bool playing) {
    if (id == 1 && playing) {
        for (float dx : {-6.f, 2.f})
            c.rect({x + dx, y - 8, x + dx + 4.5f, y + 8}, color, 1, 1.4f);
        return;
    }
    const float d = id == 0 ? -1.f : 1.f;
    if (id != 1)
        c.rect({x + 7 * d - 1.4f, y - 7.5f, x + 7 * d + 1.4f, y + 7.5f}, color, 1, 1.2f);
    float a = x - (id == 1 ? 5 : 8) * d, b = x + (id == 1 ? 9 : 5) * d;
    ComPtr<ID2D1PathGeometry> tri;
    ComPtr<ID2D1GeometrySink> sink;
    checkDraw(c.factory->CreatePathGeometry(&tri));
    checkDraw(tri->Open(&sink));
    sink->BeginFigure({a, y - 8}, D2D1_FIGURE_BEGIN_FILLED);
    sink->AddLine({b, y});
    sink->AddLine({a, y + 8});
    sink->EndFigure(D2D1_FIGURE_END_CLOSED);
    checkDraw(sink->Close());
    c.target->FillGeometry(tri.Get(), c.ink(color));
}
std::wstring clockLabel(long long ms) {
    wchar_t buf[36];
    ms = std::max(0LL, ms);
    swprintf_s(buf, L"%lld:%02lld", ms / 60000, ms / 1000 % 60);
    return buf;
}
} // namespace
void Renderer::drawBar(HWND hwnd, const Controls &g) {
    if (!controls)
        controls = std::make_unique<Canvas>();
    auto &c = *controls;
    auto rect = g.bounds;
    c.begin(rect.right - rect.left, rect.bottom - rect.top, g.scale);
    const bool liquid = theme.glass == Glass::Liquid;
    const bool paper = theme.style == Style::Paper;
    const int ink = paper ? 0x121216 : white;
    float y = g.mainY() + 28.f;
    c.glass({1, y - 27, 315, y + 27}, 27, liquid, tone, paper);
    c.segment(163, y - 10, 163, y + 10, ink, 1, .24f);
    for (auto cell : Controls::main) {
        int id = cell.id;
        float x = (cell.left + cell.right) * .5f;
        if (id == 1)
            c.dot(x, y, hover == 1 ? 22.f : 20.f,
                  paper ? 0x121217 : (theme.cover && tone >= 0 ? tone : white));
        else if (id == hover || (id == 12 && g.expanded))
            c.dot(x, y, 19, ink, .17f);
        if (id <= 2)
            transport(c, id, x, y, id == 1 ? (paper ? white : 0x272335) : ink, playing);
        else if (id == 12) {
            for (int k = -1; k <= 1; ++k)
                c.dot(x + 6 * k, y, 1.7f, ink);
        } else
            c.glyph(id == 10 ? 0xE72E : 0xE713, x, y, 18, ink);
    }
    if (g.expanded && moreAlpha > 0) {
        float top = float(g.panelY());
        // Open away from the main row. Its hit targets never move.
        float dy = (1 - moreAlpha) * (g.below ? -7.f : 7.f);
        c.target->SetTransform(D2D1::Matrix3x2F::Translation(0, dy));
        c.glass({1, top + 1, 315, top + 79}, 21, liquid, tone, paper);
        auto rail = [&](float x, float end, float cy, float part, int id, bool enabled) {
            c.rect({x, cy - 2, end, cy + 2}, ink, .25f, 2);
            float posX = x + (end - x) * std::clamp(part, 0.f, 1.f);
            if (posX > x)
                c.rect({x, cy - 2, posX, cy + 2}, ink, enabled ? 1.f : .48f, 2);
            if (enabled)
                c.dot(posX, cy, hover == id ? 6.f : 4.5f, ink);
        };
        auto text = [&](const std::wstring &v, float x, float cy, float half) {
            c.label(v, {x - half, cy - 13, x + half, cy + 13}, ink, 12.5f, 550,
                    DWRITE_TEXT_ALIGNMENT_CENTER, moreAlpha, L"Segoe UI");
        };
        text(clockLabel(pos), 29, top + 21, 27);
        text(duration > 0 ? clockLabel(duration) : L"–:––", 287, top + 21, 27);
        rail(g.seekStart, g.seekEnd, top + 21, duration > 0 ? float(pos) / duration : 0, 6, seek);
        y = top + 55;
        for (auto cell : Controls::tools) {
            const float x = (cell.left + cell.right) * .5f;
            if (cell.id == hover && cell.id != 3)
                c.rect({cell.left + 1.f, y - 16, cell.right - 1.f, y + 16}, ink, .13f, 16);
            switch (cell.id) {
            case 3: // The client doesn't expose a reliable library state.
                c.glyph(0xEB51, x, y, 16, ink, .42f);
                break;
            case 13:
                c.glyph(0xE767, 55, y, 16, ink, volume < 0 ? .45f : 1.f);
                rail(g.volStart, g.volEnd, y, volume * .001f, 13, volume >= 0);
                break;
            case 7:
                c.glyph(0xE823, x - 22, y, 15, ink);
                text(std::to_wstring(delay) + L" ms", x + 10, y, 25);
                break;
            case 8:
                c.glyph(0xE8A7, x, y, 17, ink);
                break;
            case 11:
                c.glyph(0xED1A, x, y, 18, ink);
                break;
            }
        }
    }
    if (c.finish())
        c.present(hwnd, rect, bar);
}
} // namespace lyrics
