#include <cstring>
#include "DisplayManager.h"
#include "DisplayStyle.h"
#include "PanelText.h"
#include "SpectrumDisplay.h"
#include "SpectrumBackgrounds.h"

namespace SpectrumDisplay
{
using namespace DisplayStyle;

namespace
{
// Keep the original quantisation, response curves and peak motion.
// Only one mode is visible at a time, so all of them share the dirty state.
namespace art = SpectrumBackgrounds;
enum Scene { Landscape, Horizon, Waves, Matrix };

struct Style
{
    int bands, steps, pitch;
    float exponent;
    Scene scene;
    uint16_t light;
    const uint8_t* pixels = nullptr;
    const uint16_t* palette = nullptr;
};

constexpr Style styles[] = {
    {16, 29, 6, 2.45f, Landscape, violet,             art::orbit,     art::neon},     // Neon Dynamic
    {16, 88, 1, 2.00f, Horizon,   cyan},                                             // Center Bars
    {16, 12, 7, 2.20f, Horizon,   pink},                                             // Mirror LED
    {16, 25, 7, 1.55f, Landscape, rgb(49, 201, 188),  art::city,      art::peak},     // Peak Hold
    {16, 25, 7, 2.35f, Landscape, cyan,               art::aurora,    art::rainbow},  // Rainbow LED
    {12, 23, 8, 2.05f, Landscape, cyan,               art::mountains, art::vertical}, // Vertical Rainbow
    {12, 25, 7, 2.20f, Waves,     pink},                                             // Color Wave
    {12, 18, 10, 1.95f, Matrix,   cyan},                                             // Pixel Matrix
    {16, 26, 7, 1.60f, Landscape, rgb(132, 178, 255), art::sunset,    art::winamp},   // Winamp Classic
    {16, 26, 7, 1.43f, Landscape, rgb(255, 88, 24),   art::city,      art::fire}      // Winamp Fire
};
static_assert(sizeof(styles) / sizeof(*styles) == WINAMP_FIRE + 1,
              "Keep spectrum styles in VisualMode order");
static_assert(BAND_COUNT == 16 && BAND12_COUNT == 12, "Review bar widths and groupings");

constexpr int center = 125;
constexpr int floorY = 217;
constexpr int left = 8;
constexpr int span = 304;
constexpr int barWidth = 17;
constexpr int matrixRadius = 5;

// Keep band centers independent of the rendered column width.
constexpr int barCenter(int count, int band)
{
    const int pitch = span / count;
    return left + (span - count * pitch) / 2 + band * pitch + pitch / 2;
}
uint8_t height[BAND_COUNT], marker[BAND_COUNT];
float peaks[BAND_COUNT];
uint16_t lastColor[BAND_COUNT];
uint32_t lastTick;
bool ready;

// Two crossing ribbons of light. A parabolic half-wave gives the dotted
// mesh a smooth bend without evaluating trig functions for each pixel.
int waveHeight(int phase)
{
    const int t = (phase & 127) - 64;
    const int h = (4096 - t * t) / 128;
    return phase & 128 ? -h : h;
}

uint16_t sky(const Style& style, int x, int y)
{
    // Use the same coordinates on entry and when restoring a falling LED.
    if (style.scene == Landscape)
    {
        static_assert(art::width == 310 && art::height >= floorY - 33,
                      "Background artwork must fit the spectrum window");
        const int offset = (y - 33) * art::width + (x - 5);
        return style.palette[style.pixels[offset]];
    }
    const uint16_t light = style.light;
    const int dx = x - 160;
    const int dy = abs(y - center);
    // Fixed grain breaks up bands in the dark end of the RGB565 gradients.
    const uint32_t seed = (x + 321 * y) * 2654435761u;
    const int grain = ((seed >> 24) ^ (seed >> 12)) & 31;
    const int hash = (seed ^ (seed >> 11)) & 1023;
    if (style.scene == Waves)
    {
        const int a = y - 98 - waveHeight(x + 76);
        const int b = y - 90 - waveHeight(x + 150) / 2;
        const int d = min(abs(a), abs(b));
        int power = max(0, 7 - d / 4);
        if (x % 3 == 0 && ((a >= 0 && a % 5 == 0) || (b >= 0 && b % 3 == 0)))
            power += max(0, 21 - d / 2);
        if (hash < 6) power += 4;
        return mix(rgb(3, 5, 16), rail(x), power);
    }
    if (style.scene == Horizon)
    {
        // A vanishing point behind the two halves of the analyser.
        const int z = 108 - dy;
        const int ray = (abs(dx) * 32) % (dy * 6 + 54);
        const bool line = (dy > 8 && ray < 30) || dy == 8 || dy == 15 || dy == 26 ||
                          dy == 42 || dy == 66 || dy == 101;
        uint16_t c = mix(violet, light, z / 4);
        const int intensity = dy == 0 ? 17 : line ? 8 : (z * 2 + grain) / 32;
        return mix(rgb(4, 6, 18), c, intensity);
    }

    return panel;
}

uint16_t rainbow(uint8_t p)
{
    // Keep the green -> blue -> red -> yellow wheel bright between primaries.
    if (p < 85) return rgb(26, min(255, 425 - 4 * p), min(255, 6 * p));
    if (p < 170) return rgb(min(255, 26 + (p - 85) * 5), 85 - (p - 85) / 2,
                            min(255, (170 - p) * 6));
    return rgb(255, 43 + (p - 170) * 212 / 85, 0);
}

constexpr uint16_t green = rgb(36, 233, 128);
constexpr uint16_t amber = rgb(255, 159, 32);
constexpr uint16_t red = rgb(255, 57, 48);
constexpr uint16_t yellow = rgb(255, 213, 48);

uint16_t segmentColor(int seg, float level, uint16_t bandColor)
{
    switch (visualMode)
    {
        case NEON_DYNAMIC:
            return level < .50f ? cyan : level < .75f ? rgb(53, 89, 255) :
                   level < .92f ? pink : TFT_WHITE;
        case MIRROR_LED: return level < .55f ? cyan : level < .82f ? pink : TFT_WHITE;
        case PEAK_HOLD: return level < .68f ? green : level < .88f ? amber : red;
        case VERTICAL_RAINBOW:
        case PIXEL_MATRIX:
            return level < .35f ? cyan : level < .65f ? green :
                   level < .82f ? yellow : level < .90f ? amber : red;
        case WINAMP_CLASSIC:
            return seg >= 23 ? red : seg >= 19 ? rgb(255, 193, 26) : rgb(116, 240, 46);
        case WINAMP_FIRE:
            return seg >= 22 ? red : seg >= 15 ? rgb(255, 107, 12) : rgb(255, 181, 24);
        default: return bandColor;
    }
}

// Light strikes the top-left facet. The bottom and far end are seen in
// shadow, with a bright strip reflected in the glass along the upper edge.
uint16_t led(int x, int y, int w, int h, uint16_t color)
{
    const int edge = min(x, w - 1 - x);
    if (visualMode == PIXEL_MATRIX)
    {
        // Scale the horizontal distance to retain the original lens height.
        const int u = x - (x < w / 2 ? matrixRadius : w - 1 - matrixRadius);
        const int r2 = (u * u * 16 + 12) / 25 + (y - 3) * (y - 3);
        if (r2 > 17) return panel;
        if (u == -1 && y == 1) return mix(color, TFT_WHITE, color == rgb(21, 43, 53) ? 5 : 20);
        return dim(color, max(5, 32 - r2 - y));
    }
    if (visualMode == NEON_DYNAMIC)
    {
        if (edge == 0) return dim(color, 8);
        if (y == 0 || y == h - 1) return dim(color, edge < 2 ? 6 : 13);
        if (x >= w - 3) return dim(color, 19);
        if (x == 2 || y == 1) return mix(color, TFT_WHITE, x < 5 ? 26 : 15);
        return y == 2 ? color : dim(color, 24);
    }
    if (y == h - 1 || x == w - 1) return dim(color, 8);
    if (y == 0) return edge == 0 ? panel : mix(color, TFT_WHITE, 15 - x * 10 / w);
    if (x == 0) return dim(color, 17);
    if (x == 1) return mix(color, TFT_WHITE, 9);
    if (x == w - 2) return dim(color, 17);
    if (visualMode == WINAMP_FIRE || visualMode == WINAMP_CLASSIC)
        return y == h - 2 ? dim(color, 21) : color;
    return dim(color, 32 - (y - 1) * 11 / (h - 3) - x * 3 / w);
}

void segment(const Style& style, int x, int w, int seg, uint16_t color, bool peak,
             uint16_t& cachedTile)
{
    const bool mirror = visualMode == MIRROR_LED;
    const int y = (mirror ? center : floorY) - (seg + 1) * style.pitch;
    const int gap = visualMode == WINAMP_CLASSIC ? 2 : 1;
    const int h = style.pitch - gap;
    const int mark = visualMode == WINAMP_CLASSIC ? gap : 0;
    if (!color && style.scene == Matrix) color = rgb(21, 43, 53);

    // Consecutive identical LEDs in this band fit in one scratch tile.
    // Particularly useful when Color Wave changes hue on every lit segment.
    const bool reusable = color && !peak && !mirror && !mark && w * h <= bufferPixels;
    if (reusable && cachedTile == color)
    {
        tft.pushImage(x, y, w, h, scratch());
        return;
    }
    cachedTile = reusable ? color : 0;
    for (int side = 0; side <= int(mirror); ++side)
    {
        const int top = side ? center + seg * style.pitch + 1 : y - mark;
        // Winamp's peak floats in the two-row gap. Peak Hold sits on the LED.
        paint(x, top, w, h + mark, [&](int i, int j) -> uint16_t {
            const int row = j - top;
            if (peak && row < (mark ? 2 : 3))
                return row == 0 ? silver : TFT_WHITE;
            if (row < mark || !color) return sky(style, i, j);
            return led(i - x, side ? h - row - 1 : row - mark, w, h,
                       side ? dim(color, 23) : color);
        });
    }
}

void cylinder(const Style& style, int x, int w, int old, int active, uint16_t color, bool recolor)
{
    // Only the two moving ends need a refresh unless the level changed hue.
    const int from = recolor ? 0 : max(0, min(old, active) - 4);
    const int to = max(old, active);
    for (int side = 0; side < 2; ++side)
    {
        const int y = side ? center + from : center - to;
        paint(x, y, w, to - from, [&](int i, int j) -> uint16_t {
            const int v = side ? j - center : center - 1 - j;
            const int u = i - x;
            const int end = active - v;
            const int edge = min(u, w - 1 - u);
            if (end <= 0 || (end == 1 && edge < 3) || (end == 2 && !edge))
                return sky(style, i, j);
            if (v == 0) return silver;
            const int highlight = max(0, 20 - 6 * abs(u - 4));
            uint16_t c = dim(color, min(32, 7 + edge * 4));
            if (end < 3) c = side ? dim(color, 10) : mix(color, TFT_WHITE, 20);
            else if (end == 3) c = dim(color, 14);
            else c = mix(c, TFT_WHITE, highlight);
            return side ? dim(c, 21) : c;
        });
    }
}

void reflection(int x, int w, uint16_t color)
{
    paint(x, floorY, w, 3, [=](int i, int y) -> uint16_t {
        const int row = y - floorY;
        const int edge = min(i - x, x + w - i - 1);
        const int light = row == 0 ? 17 : row == 1 ? 8 : 3;
        return mix(panel, color, edge < 2 ? light / 2 : light);
    });
}

// Representative frequencies within each FFT interval. Keep the five EQ
// anchors identical even where adjacent columns are merged in 12-band views.
constexpr int hz16[] = {
    43, 80, 130, 190, 250, 390, 560, 820,
    1000, 1700, 2400, 3400, 4000, 6800, 10000, 16000
};
constexpr int hz12[] = {
    43, 80, 170, 250, 470, 820, 1000, 2500, 4000, 6800, 10000, 16000
};

template <size_t N>
constexpr bool labelsMatchBands(const int (&hz)[N])
{
    if (N != BAND_COUNT && N != BAND12_COUNT) return false;
    int eq = 0;
    for (size_t i = 0; i < N; ++i)
    {
        const int bin = int(hz[i] * FFT_SIZE / SAMPLE_RATE + 0.5f);
        const int first = N == BAND_COUNT ? i : groupedEdges[i];
        const int next = N == BAND_COUNT ? i + 1 : groupedEdges[i + 1];
        if (bin < rtaBinEdges[first] || bin >= rtaBinEdges[next]) return false;
        if (eq < EQ_BAND_COUNT && hz[i] == eqBandHz[eq]) ++eq;
    }
    return eq == EQ_BAND_COUNT;
}
static_assert(labelsMatchBands(hz16) && labelsMatchBands(hz12));

void frequencyScale(int count)
{
    const int* hz = count == BAND_COUNT ? hz16 : hz12;
    tft.fillRect(5, floorY, 310, 235 - floorY, panel);
    int eq = 0;
    const int pitch = span / count;
    for (int i = 0; i < count; ++i)
    {
        const int f = hz[i];
        const bool anchor = eq < EQ_BAND_COUNT && f == eqBandHz[eq];
        char label[16];
        if (f < 1000) snprintf(label, sizeof(label), "%d", f);
        else if (f % 1000) snprintf(label, sizeof(label), "%d.%dk", f / 1000, f / 100 % 10);
        else snprintf(label, sizeof(label), "%dk", f / 1000);
        const int centerX = barCenter(count, i);
        const uint16_t bg = i % 2 ? panel : rgb(22, 32, 44);
        tft.fillRect(centerX - pitch / 2, 220, pitch, 15, bg);
        PanelText::draw(PanelText::scale, label, centerX, 228,
                        anchor ? accent : silver, bg, PanelText::Align::Center,
                        count == BAND_COUNT && strlen(label) >= 3 ? -1 : 0);
        if (anchor) ++eq;
    }
}

void drawBand(const Style& style, int band, float delta, uint8_t wave)
{
    const int w = (visualMode == VERTICAL_RAINBOW || visualMode == COLOR_WAVE)
        ? barWidth + 4 : visualMode == PIXEL_MATRIX ? 4 * matrixRadius + 3 : barWidth;
    const int x = barCenter(style.bands, band) - w / 2;
    const bool winamp = visualMode == WINAMP_CLASSIC || visualMode == WINAMP_FIRE;
    float n;
    if (style.bands == BAND12_COUNT)
        n = get12Band(band, style.exponent);
    else
    {
        const float input = visualMode == PEAK_HOLD
            ? 0.70f * bands[band] + 0.30f * smoothedBands[band] : smoothedBands[band];
        const float level = input / (winamp ? fmaxf(autoPeak, 1.0f) : autoPeak);
        n = powf(constrain(level, 0.0f, 1.0f), style.exponent);
    }
    const int active = constrain(int(n * style.steps + (winamp ? .5f : 0.f)), 0, style.steps);
    const int old = height[band];
    height[band] = active;

    uint16_t color = 0;
    if (visualMode == COLOR_WAVE) color = rainbow(wave + band * 21);
    if (visualMode == RAINBOW_LED) color = rainbow(band * 255 / (BAND_COUNT - 1));
    if (visualMode == CENTER_BARS) color = n < .5f ? cyan : n < .8f ? yellow : red;
    const bool recolor = lastColor[band] != color;
    lastColor[band] = color;

    if (visualMode == CENTER_BARS)
    {
        if (active != old || recolor) cylinder(style, x, w, old, active, color, recolor);
        return;
    }

    int peak = 0;
    if (visualMode == PEAK_HOLD || visualMode == WINAMP_CLASSIC)
    {
        // Segments per millisecond, independent of the redraw rate.
        const float fall = delta * (visualMode == PEAK_HOLD ? .020f : .027f);
        peaks[band] = fmaxf(active, peaks[band] - fall);
        peak = visualMode == PEAK_HOLD ? int(peaks[band]) : int(ceilf(peaks[band]));
    }
    const int oldPeak = marker[band];
    marker[band] = peak;
    if (ready && !recolor && old == active && peak == oldPeak) return;

    uint16_t cachedTile = 0;
    for (int seg = 0; seg < style.steps; ++seg)
    {
        const bool changed = (seg < old) != (seg < active);
        const bool moved = peak != oldPeak && (seg + 1 == peak || seg + 1 == oldPeak);
        if (!changed && !moved && !(recolor && seg < active) && (ready || style.scene != Matrix))
            continue;

        const uint16_t tint = seg < active ?
            segmentColor(seg, float(seg + 1) / style.steps, color) : 0;
        segment(style, x, w, seg, tint, peak == seg + 1, cachedTile);
    }
    if (style.scene != Horizon && (!ready || !active || !old || recolor))
        reflection(x, w, active ? segmentColor(0, 0, color) : dim(style.light, 5));
}
} // namespace

void reset()
{
    ready = false;
    lastTick = millis();
    memset(height, 0, sizeof(height));
    memset(peaks, 0, sizeof(peaks));
    memset(marker, 0, sizeof(marker));
    memset(lastColor, 0, sizeof(lastColor));
}

void draw()
{
    const Style& style = styles[visualMode];
    const uint32_t now = millis();
    const float delta = float(now - lastTick);
    lastTick = now;
    tft.startWrite();
    if (!ready)
    {
        if (style.scene == Matrix)
            tft.fillRect(5, 33, 310, floorY - 33, panel);
        else
            paint(5, 33, 310, floorY - 33, [&](int x, int y) { return sky(style, x, y); });
        frequencyScale(style.bands);
    }
    for (int i = 0; i < style.bands; ++i) drawBand(style, i, delta, now / 30);
    tft.endWrite();
    ready = true;
}
} // namespace SpectrumDisplay
