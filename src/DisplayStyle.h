#pragma once

#include <TFT_eSPI.h>
#include "Equalizer.h"

extern TFT_eSPI tft;

namespace DisplayStyle
{
// Fader centers on the equalizer screen.
constexpr int eqCenters[EQ_BAND_COUNT] = {50, 105, 160, 215, 270};

constexpr uint16_t rgb(int r, int g, int b)
{
    return ((r & 248) << 8) | ((g & 252) << 3) | (b >> 3);
}

// Blend in RGB565. The gaps between channels allow a five-bit weight.
inline uint16_t mix(uint16_t a, uint16_t b, int weight)
{
    constexpr uint32_t mask = 0x07e0f81f;
    const uint32_t u = (a | (uint32_t(a) << 16)) & mask;
    const uint32_t v = (b | (uint32_t(b) << 16)) & mask;
    const uint32_t c = (u + (((v - u) * weight) >> 5)) & mask;
    return c | (c >> 16);
}

inline uint16_t dim(uint16_t color, int light)
{
    return mix(0, color, light); // 0..32
}

constexpr uint16_t cyan = rgb(36, 219, 255);
constexpr uint16_t violet = rgb(104, 87, 255);
constexpr uint16_t pink = rgb(255, 54, 174);
constexpr uint16_t silver = rgb(223, 236, 250);
constexpr uint16_t panel = rgb(11, 16, 23);
constexpr uint16_t white = rgb(242, 247, 252);
constexpr uint16_t muted = rgb(158, 177, 194);
constexpr uint16_t accent = rgb(56, 225, 238);
constexpr uint16_t warm = rgb(255, 171, 75);

// The two halves of the splash logo's light rail meet at indigo.
inline uint16_t rail(int x)
{
    return x < 160 ? mix(cyan, violet, x / 5) : mix(violet, pink, (x - 160) / 5);
}

// One shared row (or a small rectangle) for the UI thread. pushImage expects
// wire order. Leave the global byte order alone, including across splash draws.
constexpr int bufferPixels = 320;
inline uint16_t* scratch()
{
    alignas(4) static uint16_t pixels[bufferPixels];
    return pixels;
}

template <typename Pixel>
void paint(int x, int y, int w, int h, Pixel pixel)
{
    uint16_t* const data = scratch();
    if (w <= 0 || w > bufferPixels) return;
    const int rows = bufferPixels / w;
    while (h > 0)
    {
        const int n = h < rows ? h : rows;
        uint16_t* out = data;
        for (int j = y; j < y + n; ++j)
            for (int i = x; i < x + w; ++i)
                *out++ = __builtin_bswap16(pixel(i, j));
        tft.pushImage(x, y, w, n, data);
        y += n;
        h -= n;
    }
}
}
