#pragma once

#include "DisplayStyle.h"
#include "PanelFontData.h"

namespace PanelText
{
enum class Align { Left, Center, Right };

inline const Glyph& glyph(const Font& font, char c)
{
    return font.glyphs[(c >= ' ' && c <= '~' ? c : '?') - ' '];
}

inline int width(const Font& font, const char* text, int spacing)
{
    int w = 0;
    for (; *text; ++text)
        w += glyph(font, *text).advance + (text[1] ? spacing : 0);
    return w;
}

// All sizes share a capital-height centre line. Composite each glyph in
// the display scratch buffer, even over shaded metal or a backlit dial.
template <typename Background>
void drawOn(const Font& font, const char* text, int x, int centerY,
            uint16_t color, Background background, Align align = Align::Center,
            int spacing = 0)
{
    if (align != Align::Left)
        x -= width(font, text, spacing) / (align == Align::Center ? 2 : 1);
    const int baseline = centerY + font.capHeight / 2;
    for (; *text; ++text)
    {
        const Glyph& g = glyph(font, *text);
        const int x0 = x + g.left;
        const int y0 = baseline - g.top;
        if (g.width)
        {
            DisplayStyle::paint(x0, y0, g.width, g.height, [&](int i, int j) {
                const int p = (j - y0) * g.width + (i - x0);
                const uint8_t pair = font.bitmap[g.offset + p / 2];
                const int coverage = p & 1 ? pair & 15 : pair >> 4;
                return DisplayStyle::mix(background(i, j), color, (coverage * 32 + 7) / 15);
            });
        }
        x += g.advance + spacing;
    }
}

inline void draw(const Font& font, const char* text, int x, int centerY,
                 uint16_t color, uint16_t background, Align align = Align::Center,
                 int spacing = 0)
{
    drawOn(font, text, x, centerY, color, [=](int, int) { return background; }, align, spacing);
}
}
