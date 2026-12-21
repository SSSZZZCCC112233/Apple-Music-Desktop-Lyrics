#include "Renderer.h"
#include "lyrics/Guard.h"
#include <cmath>
#include <utility>
namespace lyrics {
namespace {
struct RowLayout {
    ComPtr<IDWriteTextLayout> data;
    float w{}, h{}, size{};
    void reset(Canvas &c, const std::wstring &str, const Line &style, float maxW, int minimum,
               Align align, float cap = 90) {
        *this = {};
        if (str.empty())
            return;
        size = std::min(float(style.size), cap);
        float floor = std::min(size, std::max(float(minimum), size * .82f));
        // First try natural size, then shrink a little before wrapping at word
        // or grapheme boundaries. Never keep a scrolling timer for long text.
        for (int pass = 0; pass < 2; ++pass) {
            ComPtr<IDWriteTextFormat> fmt;
            checkDraw(c.text->CreateTextFormat(
                style.font.c_str(), nullptr, DWRITE_FONT_WEIGHT(style.weight), DWRITE_FONT_STYLE_NORMAL,
                DWRITE_FONT_STRETCH_NORMAL, size, L"zh-CN", &fmt));
            fmt->SetWordWrapping(pass ? DWRITE_WORD_WRAPPING_EMERGENCY_BREAK
                                      : DWRITE_WORD_WRAPPING_NO_WRAP);
            fmt->SetTextAlignment(align == Align::Left    ? DWRITE_TEXT_ALIGNMENT_LEADING
                                  : align == Align::Right ? DWRITE_TEXT_ALIGNMENT_TRAILING
                                                          : DWRITE_TEXT_ALIGNMENT_CENTER);
            data.Reset();
            checkDraw(
                c.text->CreateTextLayout(str.data(), UINT32(str.size()), fmt.Get(), maxW, 65535, &data));
            if (style.spacing) {
                ComPtr<IDWriteTextLayout1> ext;
                if (SUCCEEDED(data.As(&ext)))
                    ext->SetCharacterSpacing(0, float(style.spacing), 0, {0, UINT32(str.size())});
            }
            DWRITE_TEXT_METRICS m{};
            checkDraw(data->GetMetrics(&m));
            w = std::min(maxW, m.width);
            h = m.height;
            if (pass || m.width <= maxW + .05f)
                break;
            size = std::max(floor, size * (maxW - 1) / m.width);
        }
    }
    void draw(Canvas &c, float x, float y, Line style, int glow, float alpha, float zoom = 1) const {
        if (!data || alpha < .001f)
            return;
        alpha *= style.opacity * .01f;
        auto target = c.target.Get();
        D2D1_MATRIX_3X2_F transform{};
        target->GetTransform(&transform);
        // Scale around the row centre so the line never reflows during motion.
        float left = x;
        if (data->GetTextAlignment() == DWRITE_TEXT_ALIGNMENT_CENTER)
            left += (data->GetMaxWidth() - w) * .5f;
        if (data->GetTextAlignment() == DWRITE_TEXT_ALIGNMENT_TRAILING)
            left += data->GetMaxWidth() - w;
        if (zoom != 1)
            target->SetTransform(D2D1::Matrix3x2F::Scale(zoom, zoom, {left + w / 2, y + h / 2}) *
                                 transform);
        auto at = [&](float dx, float dy) {
            target->DrawTextLayout({x + dx, y + dy}, data.Get(), c.brush.Get(),
                                   D2D1_DRAW_TEXT_OPTIONS_NO_SNAP);
        };
        if (style.shadow) {
            c.ink(0x101322, .35f * alpha);
            at(0, style.shadow * .72f);
        }
        auto ring = [&](float r) {
            for (int k = 0; k < 8; k++)
                at(r * std::cos(.78539816f * k), r * std::sin(.78539816f * k));
        };
        if (style.glow) {
            c.ink(glow >= 0 ? glow : style.color, alpha * .047f);
            ring(.92f * style.glow);
        }
        if (style.outline) {
            c.ink(0x090b15, .48f * alpha);
            ring(float(style.outline));
        }
        if (style.blend) {
            D2D1_GRADIENT_STOP stops[] = {{0, D2D1::ColorF(UINT32(style.color), alpha)},
                                          {1, D2D1::ColorF(UINT32(style.gradient), alpha)}};
            ComPtr<ID2D1GradientStopCollection> colors;
            ComPtr<ID2D1LinearGradientBrush> gradient;
            checkDraw(target->CreateGradientStopCollection(stops, 2, &colors));
            checkDraw(target->CreateLinearGradientBrush(
                D2D1::LinearGradientBrushProperties({left, y}, {left + w + 1, y}), colors.Get(),
                &gradient));
            target->DrawTextLayout({x, y}, data.Get(), gradient.Get(), D2D1_DRAW_TEXT_OPTIONS_NO_SNAP);
        } else {
            c.ink(style.color, alpha);
            at(0, 0);
        }
        if (zoom != 1)
            target->SetTransform(transform);
    }
};
struct Block {
    View view;
    Theme theme;
    float width{}, inner{}, height{}, padding{}, inset{}, maxText{};
    RowLayout before, main, after;
    void layout(Canvas &c, const View &v, const Theme &t, float w) {
        if (width == w && view == v && theme == t)
            return;
        width = w;
        theme = t;
        view = v;
        const bool island = t.style == Style::Island;
        const bool info = v.index < 0 && !v.highlight;
        const bool bare = t.style == Style::Clear;
        padding = bare ? 9.f : island ? 12.f : 17.f;
        inset = bare ? 16.f : island ? 77.f : 36.f;
        inner = std::max(12.f, w - 2 * inset);
        const int count = info ? 2 : island ? 1 : t.lineCount;
        const auto &first = t.lines[0], &other = t.lines[1];
        main.reset(c, v.primary, first, inner, t.minimum, t.alignment, island ? 26.f : 90.f);
        before.reset(c, count == 3 ? v.previous : L"", other, inner, t.minimum, t.alignment);
        after.reset(c, count >= 2 ? v.secondary : L"", other, inner, t.minimum, t.alignment,
                    island ? 20.f : 90.f);
        maxText = std::max({main.w, before.w, after.w});
        height =
            2 * padding + main.h + after.h + before.h + t.gap * float((after.h > 0) + (before.h > 0));
        if (island)
            height = std::max(height, 70.f);
    }
    struct Location {
        Box card;
        float start, top, center, tail;
    };
    Location at(Box area) const {
        float x = area.left + inset;
        float y = (area.top + area.bottom - height) * .5f;
        float left = x;
        if (theme.alignment == Align::Center)
            left += (inner - maxText) / 2;
        if (theme.alignment == Align::Right)
            left += inner - maxText;
        float firstY = y + padding + (before.h ? before.h + theme.gap : 0);
        if (theme.style == Style::Island && !after.h)
            firstY = y + (height - main.h) / 2;
        return {{left - inset + 1, y + 1, left + maxText + inset - 1, y + height - 1},
                x,
                y + padding,
                firstY,
                firstY + main.h + theme.gap};
    }
};
} // namespace
struct LyricPainter::Impl {
    Block active, previous;
};
LyricPainter::LyricPainter() : impl(std::make_unique<Impl>()) {}
LyricPainter::~LyricPainter() = default;
float LyricPainter::measure(Canvas &c, const View &v, const Theme &t, float w) {
    impl->active.layout(c, v, t, w);
    return impl->active.height;
}
Box LyricPainter::paint(Canvas &c, Box area, const View &v, const Theme &theme, int tone,
                        const Cover &art, const View *from, float progress) {
    auto &b = impl->active;
    float width = area.right - area.left;
    b.layout(c, v, theme, width);
    auto p = b.at(area);
    auto card = p.card;
    auto colors = palette(theme, tone);
    auto &active = colors.lines[0], &other = colors.lines[1];
    c.target->PushAxisAlignedClip(area, D2D1_ANTIALIAS_MODE_ALIASED);
    switch (theme.style) {
    case Style::Island: {
        float cy = (card.top + card.bottom) * .5f, cx = card.left + 34;
        c.rect(card, 0x060609, .98f, std::min(36.f, b.height / 2));
        if (art)
            c.image(art->bgra.data(), art->edge, art->edge, {cx - 23, cy - 23, cx + 23, cy + 23}, 23);
        else {
            c.dot(cx, cy, 23, 0x34343b);
            c.glyph(0xE8D6, cx, cy, 21, 0xffffff);
        }
        float x = card.right - 51;
        for (float h : {10.f, 21.f, 16.f, 26.f, 12.f}) {
            c.rect({x, cy - h / 2, x + 3, cy + h / 2}, tone >= 0 ? tone : active.color, 1, 1.5f);
            x += 6;
        }
        break;
    }
    case Style::Paper:
        c.rect(card, 0xffffff, 1, 25);
        c.edge(card, 25, 0, .12f);
        break;
    case Style::Glass:
    case Style::Frost:
        c.glass(card, 25, theme.style == Style::Glass && theme.glass == Glass::Liquid, tone);
        break;
    default:
        break;
    }
    float a = primaryOpacity(v.highlight);
    float t = std::clamp(progress, 0.f, 1.f);
    float rest = (1 - t) * (1 - t) * (1 - t);
    if (from && theme.motion && rest > 0 && from->highlight && v.highlight) {
        auto &src = impl->previous;
        src.layout(c, *from, theme, width);
        auto q = src.at(area);
        const float reach = std::min(1.f, theme.motion / 65.f);
        const float travel = std::min(72.f, (src.main.h + src.after.h) / 2 + theme.gap) * reach;
        if (b.before.h > 0 && v.previous == from->primary) {
            float start = q.center + (src.main.h - b.before.h) / 2;
            b.before.draw(c, p.start, p.top + (start - p.top) * rest, other, colors.glow,
                          .56f + .44f * rest, 1 + rest * .18f);
        } else {
            src.main.draw(c, q.start, q.center - (1 - rest) * travel, active, colors.glow, rest,
                          1 - .10f * (1 - rest));
        }
        if (src.after.h && from->secondary != v.primary)
            src.after.draw(c, q.start, q.tail - (1 - rest) * travel, other, colors.glow, rest);
        const bool promote = src.after.h && from->secondary == v.primary;
        const float lift = promote ? (q.tail + (src.after.h - b.main.h) * .5f - p.center) * reach
                                   : std::min(14.f, travel * .4f);
        float ratio = promote ? std::clamp(src.after.size / b.main.size, .6f, 1.f) : .93f;
        b.main.draw(c, p.start, p.center + lift * rest, active, colors.glow, (1 - .28f * rest) * a,
                    1 - (1 - ratio) * rest);
        b.after.draw(c, p.start, p.tail + travel * .5f * rest, other, colors.glow, 1 - rest);
    } else {
        b.before.draw(c, p.start, p.top, other, colors.glow, .56f);
        b.main.draw(c, p.start, p.center, active, colors.glow, a);
        b.after.draw(c, p.start, p.tail, other, colors.glow, 1);
    }
    c.target->PopAxisAlignedClip();
    return card;
}
void Renderer::draw(const View &v, const View *from, float progress) {
    RECT rc{};
    GetWindowRect(window, &rc);
    int w = rc.right - rc.left, h = rc.bottom - rc.top;
    if (w <= 0 || h <= 0)
        return;
    float scale = GetDpiForWindow(window) / 96.f;
    // Only fill gaps between glyphs when the user can drag the lyric window.
    surface.begin(w, h, scale, 0, locked ? 0.f : 1.f / 255);
    auto card =
        painter.paint(surface, {0, 0, w / scale, h / scale}, v, theme, tone, artwork, from, progress);
    content = {
        rc.left + LONG(std::floor(card.left * scale)), rc.top + LONG(std::floor(card.top * scale)),
        rc.left + LONG(std::ceil(card.right * scale)), rc.top + LONG(std::ceil(card.bottom * scale))};
    IntersectRect(&content, &content, &rc);
    if (surface.finish())
        surface.present(window, rc);
}
} // namespace lyrics
