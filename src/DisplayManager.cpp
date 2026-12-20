#include "DisplayManager.h"
#include "DisplayStyle.h"
#include "SpectrumDisplay.h"
#include "SplashScreen.h"
#include <cstring>
#include "AudioEngine.h"
#include <math.h>

TFT_eSPI tft;

const char* const visualModeNames[] =
{
    "Classic LED",
    "Neon Dynamic",
    "Center Bars",
    "Mirror LED",
    "Peak Hold",
    "Rainbow LED",
    "Retro Green",
    "Vertical Rainbow",
    "Color Wave",
    "Pixel Matrix",
    "Winamp Classic",
    "Winamp Fire",
    "Dual Gauge",
    "Retro VU",
    "Scope CRT",
    "Scope Stereo",
    "Equalizer"
};
static_assert(sizeof(visualModeNames) / sizeof(visualModeNames[0]) == MODE_COUNT,
              "Each visual mode needs a display name");

using namespace DisplayStyle;

static const char* overlayText = nullptr;
static const char* overlayTextLine2 = nullptr;
static unsigned long overlayStart = 0;
static unsigned long lastOverlayDraw = 0;
constexpr unsigned long OVERLAY_DURATION = 1800;
constexpr unsigned long OVERLAY_REFRESH = 60;

static uint16_t shade(uint16_t c, uint8_t brightness)
{
    return brightness == 255 ? c : dim(c, (brightness * 32 + 127) / 255);
}

void drawScreenHeader(uint8_t brightness)
{
    const bool enabled = audioProcessingEnabled;
    auto lit = [=](uint16_t c) { return shade(c, brightness); };
    tft.startWrite();
    paint(0, 0, 320, 30, [&](int x, int y) {
        if (y == 0) return lit(rgb(67, 83, 106));
        if (y >= 26) return lit(dim(rail(x), y == 27 ? 32 : y == 29 ? 3 : 10));
        return lit(mix(panel, rgb(61, 75, 96), y < 14 ? 18 - y : (y - 14) / 2));
    });

    // Five italic light pipes and a fine interference pattern echo the splash.
    constexpr int lengths[] = {7, 13, 19, 9, 15};
    for (int i = 0; i < 5; ++i)
    {
        const int half = lengths[i] / 2;
        for (int y = -half; y <= half; ++y)
        {
            const int x = 9 + 5 * i - (y + 9) / 4;
            const uint16_t c = rail(79 * i);
            tft.drawFastHLine(x, 13 + y, 3, lit(y == -half ? silver : c));
        }
    }

    const char* title = visualMode == EQUALIZER
        ? (uiState == EQ_EDIT_MODE ? "Equalizer  /  EDIT" : "Equalizer  /  PLAY")
        : visualModeNames[visualMode];
    tft.setTextDatum(TL_DATUM);
    tft.setTextColor(TFT_BLACK);
    tft.drawString(title, 38, 6, 2);
    tft.setTextColor(lit(silver));
    tft.drawString(title, 37, 5, 2);

    for (int x = 166; x < 236; x += 2)
    {
        const int amp = min(10, min(x - 166, 236 - x) / 2);
        for (int j = 0; j < 5; ++j)
        {
            const int y = 13 + lroundf(amp * sinf((x - 166) * .105f + j * .45f) * .82f);
            tft.drawPixel(x, y, lit(dim(rail((x - 166) * 4), 11 + j * 4)));
        }
    }

    tft.fillRoundRect(242, 3, 72, 21, 7, lit(rgb(95, 109, 131)));
    tft.fillRoundRect(242, 2, 72, 21, 7, TFT_BLACK);
    tft.fillRoundRect(243, 3, 70, 19, 6, lit(panel));
    const uint16_t lamp = enabled ? cyan : rgb(122, 129, 143);
    tft.fillCircle(251, 13, 5, lit(dim(lamp, 8)));
    tft.fillCircle(251, 13, 3, lit(lamp));
    tft.drawFastHLine(250, 11, 2, lit(silver));
    tft.setTextDatum(MC_DATUM);
    tft.setTextColor(lit(enabled ? silver : rgb(171, 183, 199)));
    tft.drawString(enabled ? "DSP ON" : "DSP OFF", 285, 13, 2);

    // Recessed opening. Everything that moves stays inside x=5..314, y=33..234.
    constexpr uint16_t steel[] = {rgb(79, 91, 108), rgb(38, 48, 65), rgb(21, 28, 42),
                                  rgb(4, 6, 12), rgb(1, 2, 6)};
    for (int i = 0; i < 5; ++i)
    {
        tft.drawFastVLine(i, 30, 210, lit(steel[i]));
        tft.drawFastVLine(319 - i, 30, 210, lit(steel[(i + 1) % 5]));
        tft.drawFastHLine(i, 239 - i, 320 - 2 * i, lit(steel[(i + 2) % 5]));
    }
    tft.fillRect(5, 30, 310, 3, lit(steel[3]));
    tft.endWrite();
}

// Five brushed aluminium faders with recessed scales and red index lines.
constexpr int EQ_TOP = 37, EQ_CENTER_Y = 115, EQ_HEIGHT = 157;
constexpr int eqCenters[EQ_BAND_COUNT] = {48, 104, 160, 216, 272};
static bool eqTrackCacheValid[EQ_BAND_COUNT] = {};
static float eqTrackCachedGain[EQ_BAND_COUNT] = {};
static bool eqTrackCachedSelected[EQ_BAND_COUNT] = {};

static int eqMarkerY(float gain)
{
    return EQ_CENTER_Y - int(roundf(constrain(gain, -12.0f, 12.0f) * 5.75f));
}

static uint16_t track(int x, int y)
{
    const int d = abs(x);
    if (d >= 19 || y == EQ_TOP || y == EQ_TOP + EQ_HEIGHT - 1) return rgb(28, 37, 53);
    if (d <= 2) return rgb(3, 6, 11);
    if (d == 3) return x < 0 ? rgb(32, 39, 49) : silver;
    const int db = (abs(y - EQ_CENTER_Y) * 4 + 11) / 23;
    const int tick = abs(y - EQ_CENTER_Y) - (db * 23 + 2) / 4;
    if (db <= 12 && d >= 7 && d <= (db % 3 == 0 ? 17 : 11))
    {
        if (tick == 0) return db == 0 ? rgb(189, 24, 44) : rgb(32, 43, 62);
        if (tick == 1) return silver;
    }
    const int grain = ((y * 17 + x / 6) & 7) - 3;
    int v = 179 - (y - EQ_TOP) / 3 + grain + (y < EQ_CENTER_Y + x / 3 ? 17 : 0);
    if (x < -15 || x > 14) v -= 40;
    if (x > -14 && x < -10) v += 17;
    return rgb(v - 12, v, v + 18);
}

static uint16_t fader(int x, int y, int marker)
{
    const int dy = y - marker;
    const int d = abs(x);
    const uint16_t base = track(x, y);
    if (d > 17 || dy < -8 || dy > 9) return base;
    if (dy > 7 || (d == 17 && abs(dy) > 5)) return dim(base, 8);
    if (d == 17 || dy == 7) return rgb(16, 20, 32);
    if (dy == 0) return d > 14 ? rgb(167, 10, 22) : rgb(255, 43, 52);
    if (abs(dy) == 1) return dy < 0 ? rgb(67, 2, 11) : rgb(255, 133, 129);
    constexpr int profile[] = {255, 205, 143, 225, 175, 226, 190, 0, 0, 0,
                               149, 115, 163, 99, 65, 36};
    const int v = profile[dy + 8];
    const uint16_t metal = rgb(v - 15, v - 5, min(255, v + 8));
    return d >= 15 ? dim(metal, x > 0 ? 16 : 27) : metal;
}

void drawEqBand(uint8_t i, uint8_t brightness)
{
    if (i >= EQ_BAND_COUNT) return;
    lastOverlayDraw = 0;
    const int cx = eqCenters[i];
    const bool selected = uiState == EQ_EDIT_MODE && selectedEqBand == i;
    const bool cached = brightness == 255 && eqTrackCacheValid[i];
    auto lit = [=](uint16_t c) { return shade(c, brightness); };
    if (!cached || selected != eqTrackCachedSelected[i])
    {
        tft.drawRect(cx - 23, EQ_TOP - 3, 46, EQ_HEIGHT + 6,
                     lit(selected ? rgb(166, 16, 39) : rgb(18, 24, 36)));
        tft.drawRect(cx - 22, EQ_TOP - 2, 44, EQ_HEIGHT + 4,
                     lit(selected ? rgb(255, 52, 69) : rgb(47, 58, 76)));
        tft.drawRect(cx - 21, EQ_TOP - 1, 42, EQ_HEIGHT + 2,
                     lit(selected ? rgb(255, 172, 171) : rgb(137, 156, 177)));
        tft.fillRoundRect(cx - 22, 200, 44, 18, 4, lit(selected ? rgb(147, 15, 41) : panel));
        tft.setTextDatum(MC_DATUM);
        tft.setTextColor(lit(selected ? TFT_WHITE : silver));
        tft.drawString(eqBandNames[i], cx, 209, 2);
    }

    if (!cached || eqGain[i] != eqTrackCachedGain[i])
    {
        const int marker = eqMarkerY(eqGain[i]);
        const int old = eqMarkerY(eqTrackCachedGain[i]);
        const int top = cached ? min(marker, old) - 8 : EQ_TOP;
        const int bottom = cached ? max(marker, old) + 10 : EQ_TOP + EQ_HEIGHT;
        paint(cx - 20, top, 40, bottom - top, [&](int x, int y) {
            return lit(fader(x - cx, y, marker));
        });
        char gain[12];
        snprintf(gain, sizeof(gain), "%+.0f", eqGain[i]);
        tft.fillRect(cx - 20, 218, 40, 17, lit(panel));
        tft.setTextDatum(MC_DATUM);
        tft.setTextColor(lit(eqGain[i] > .05f ? rgb(255, 79, 88) : cyan));
        tft.drawString(gain, cx, 226, 2);
    }

    eqTrackCacheValid[i] = brightness == 255;
    eqTrackCachedGain[i] = eqGain[i];
    eqTrackCachedSelected[i] = selected;
}

void drawEqualizerFull(uint8_t brightness)
{
    tft.fillRect(5, 33, 310, 202, shade(panel, brightness));
    drawScreenHeader(brightness);
    tft.startWrite();
    for (uint8_t i = 0; i < EQ_BAND_COUNT; ++i)
    {
        eqTrackCacheValid[i] = false;
        drawEqBand(i, brightness);
    }
    tft.setTextDatum(MC_DATUM);
    for (int db = -12; db <= 12; db += 3)
    {
        const int y = eqMarkerY(db);
        const uint16_t c = shade(db % 12 == 0 ? rgb(255, 69, 82) : silver, brightness);
        tft.drawFastHLine(23, y, 2, c);
        tft.drawFastHLine(295, y, 2, c);
        if (db % 6) continue;
        char label[5];
        snprintf(label, sizeof(label), db > 0 ? "+%d" : "%d", db);
        tft.setTextColor(shade(silver, brightness));
        tft.drawString(label, 14, y, 1);
        tft.drawString(label, 306, y, 1);
    }
    tft.setTextColor(shade(rgb(146, 165, 184), brightness));
    tft.drawString("Hz", 15, 209, 1);
    tft.drawString("dB", 15, 226, 1);
    tft.endWrite();
}

constexpr uint8_t SCREEN_FADE_STEPS = 2;
constexpr uint16_t SCREEN_FADE_STEP_MS = 15;

void fadeEqualizerIn()
{
    for (uint8_t step = 0;
         step <= SCREEN_FADE_STEPS;
         step++)
    {
        uint8_t brightness =
            (uint16_t(step) * 255) /
            SCREEN_FADE_STEPS;

        drawEqualizerFull(brightness);
        delay(SCREEN_FADE_STEP_MS);
    }
}

void fadeEqualizerOut()
{
    for (int step = SCREEN_FADE_STEPS;
         step >= 0;
         step--)
    {
        uint8_t brightness =
            (uint16_t(step) * 255) /
            SCREEN_FADE_STEPS;

        drawEqualizerFull(brightness);
        delay(SCREEN_FADE_STEP_MS);
    }

    tft.fillScreen(TFT_BLACK);
}

static void statusPlate(int y, const char* text, const char* second, uint8_t brightness)
{
    const int h = second ? 52 : 34;
    tft.startWrite();
    tft.fillRoundRect(21, y + 2, 278, h, 8, TFT_BLACK);
    tft.fillRoundRect(21, y, 278, h, 8, shade(rgb(102, 122, 147), brightness));
    tft.fillRoundRect(22, y + 1, 276, h - 2, 7, shade(panel, brightness));
    paint(29, y + h - 3, 262, 1, [=](int x, int) { return shade(rail(x), brightness); });
    for (int i = 0; i < 3; ++i)
    {
        tft.drawFastVLine(34 + 4 * i, y + h / 2 - 3 - i * 2, 6 + i * 4, shade(cyan, brightness));
        tft.drawFastVLine(285 - 4 * i, y + h / 2 - 3 - i * 2, 6 + i * 4, shade(pink, brightness));
    }
    tft.setTextDatum(MC_DATUM);
    tft.setTextColor(shade(silver, brightness));
    tft.drawString(text, 160, y + 16, 2);
    if (second)
    {
        tft.setTextColor(shade(cyan, brightness));
        tft.drawString(second, 160, y + 35, 2);
    }
    tft.endWrite();
}

void showOverlayTwoLines(const char* line1, const char* line2)
{
    overlayText = line1;
    overlayTextLine2 = line2;
    overlayStart = millis();
    lastOverlayDraw = 0;
}

void showOverlay(const char* text)
{
    showOverlayTwoLines(text, nullptr);
}

void drawOverlay()
{
    if (!overlayText) return;
    const unsigned long now = millis();
    if (now - overlayStart >= OVERLAY_DURATION)
    {
        overlayText = overlayTextLine2 = nullptr;
        if (visualMode == EQUALIZER && signalScreenState == SCREEN_RUNNING)
            drawEqualizerFull();
        else
            resetVisualState();
        return;
    }
    // On the static EQ screen the plate stays intact until a fader is redrawn.
    if (lastOverlayDraw && (visualMode == EQUALIZER || now - lastOverlayDraw < OVERLAY_REFRESH))
        return;
    lastOverlayDraw = now;
    statusPlate(overlayTextLine2 ? 108 : 117, overlayText, overlayTextLine2, 255);
}

void showVisualModeOverlay()
{
    // Kept for compatibility. Screen titles now live in the fixed header.
    drawScreenHeader();
}

// Reset on entry so the first frame includes the complete face or graticule.
static bool gaugeFaceReady = false;
static float gaugeLevel[2] = {0.0f, 0.0f};
static float gaugeDrawnAngle[2] = {-999.0f, -999.0f};
static uint32_t gaugeLastUpdate = 0;
static bool retroFaceReady = false;
static float retroLevel[2] = {0.0f, 0.0f};
static float retroAngle[2] = {-999.0f, -999.0f};
static uint32_t retroLastUpdate = 0;
static constexpr int SCOPE_POINTS = 160;
static int16_t scopePrevY[2][SCOPE_POINTS] = {};
static bool scopePrevValid = false;
static uint32_t scopeLastFrame = 0;

void resetVisualState()
{
    scopePrevValid = false;
    scopeLastFrame = 0;
    gaugeFaceReady = false;
    retroFaceReady = false;
    SpectrumDisplay::reset();
    retroLevel[0] = retroLevel[1] = 0.0f;
    retroAngle[0] = retroAngle[1] = -999.0f;
    gaugeLevel[0] = gaugeLevel[1] = 0.0f;
    gaugeDrawnAngle[0] = gaugeDrawnAngle[1] = -999.0f;

    memset(smoothedBands, 0, sizeof(smoothedBands));
    autoPeak = 1.0f;
}

// Shared visual calibration and ballistics for BOTH analog stereo meters.
// These values refer to display-calibrated dBFS peak levels, not acoustic SPL.
static constexpr float VU_DISPLAY_MIN_DB = -15.0f;
static constexpr float VU_DISPLAY_MAX_DB =   6.0f;
static constexpr float VU_DISPLAY_TRIM_DB = 9.0f;
static constexpr float VU_ATTACK_MS = 12.0f;
static constexpr float VU_RELEASE_MS = 190.0f;
static constexpr float VU_MIN_VISIBLE_CHANGE_DEG = 0.8f;

static float vuDisplayPosition(float level)
{
    const float db = 20.0f * log10f(fmaxf(level, 0.0001f)) + VU_DISPLAY_TRIM_DB;
    return constrain((db - VU_DISPLAY_MIN_DB) /
                     (VU_DISPLAY_MAX_DB - VU_DISPLAY_MIN_DB), 0.0f, 1.0f);
}

// STEREO ANALOG GAUGE - STATIC 3D FACE, DYNAMIC NEEDLES
// ==================================================

// Stereo needle meters: two matching inset aluminium panels.
// Fixed faces are painted once; needle movement touches only the clear
// centre of each dial and never overdraws tick marks or labels.
static constexpr int GAUGE_PIVOT_Y = 193;
static constexpr int GAUGE_TIP_R = 70;  // preserve margin including 3D shadow at both sweep ends
static constexpr float GAUGE_START_DEG = 210.0f;
static constexpr float GAUGE_SWEEP_DEG = 120.0f;  // inset at right scale endpoint
static constexpr uint16_t GAUGE_REFRESH_MS = 33; // ~30 FPS; reduce TFT load
// Shared trim: VU_DISPLAY_TRIM_DB applies to both meters.

static constexpr int RETRO_CY = 126;
static constexpr int RETRO_PIVOT_Y = 168;
static constexpr int RETRO_NEEDLE_LENGTH = 57;
static constexpr float RETRO_FIRST_ANGLE = 208.0f;
static constexpr float RETRO_LAST_ANGLE = 332.0f;
static constexpr uint32_t RETRO_REFRESH_MS = 33;

static uint16_t chrome(int light)
{
    return mix(rgb(29, 34, 45), rgb(252, 254, 255), constrain(light, 0, 32));
}

static uint16_t dialPaper(bool retro, int x, int y)
{
    const int v = y - RETRO_CY;
    if (retro)
    {
        const int edge = (x * x + v * v) / 200;
        const int glow = max(0, 16 - ((v + 46) * (v + 46) + 2 * x * x) / 100);
        const int reflection = (v < -x / 3 - 22) ? 4 : 0;
        return mix(rgb(255, 242, 189), rgb(170, 81, 5),
                   max(0, edge + v / 9 - glow - reflection));
    }
    const int edge = max(0, abs(x) - 54) + max(0, abs(y - 134) - 76);
    const int glare = (y < 109 - x / 3) ? 0 : 4;
    return mix(rgb(251, 253, 255), rgb(111, 133, 158),
               min(32, edge + glare + (y - 44) / 27));
}

static uint16_t spindle(bool retro, int u, int v, uint16_t paper)
{
    const int r = retro ? 9 : 11;
    const int d = u * u + v * v;
    if (d > r * r)
        return (u - 2) * (u - 2) + (v - 3) * (v - 3) <= r * r ? dim(paper, 19) : paper;
    if (d > (r - 1) * (r - 1)) return chrome(1);
    if (d > (r - 3) * (r - 3)) return chrome(23 - u - v);
    if (d > (r - 4) * (r - 4)) return chrome(2);
    return chrome((retro ? 4 : 14) + max(0, 16 - 4 * abs(u + v + 5)) - v);
}

// Red lacquer, a tapered highlight and a soft offset shadow. Restrict each
// scanline to the unprinted part of the dial and resample the exact paper
// beneath the old hand, including the lamp gradient and glass reflection.
static void needle(bool retro, int cx, float angle, bool erase)
{
    const int cy = retro ? RETRO_PIVOT_Y : GAUGE_PIVOT_Y;
    const int length = retro ? RETRO_NEEDLE_LENGTH : GAUGE_TIP_R;
    const float a = angle * DEG_TO_RAD;
    const float ux = cosf(a), uy = sinf(a);
    const int radius = length + 2;
    const int extent = radius * radius;
    const int tip = lroundf(uy * length);
    const float slope = ux / uy;
    tft.startWrite();
    for (int v = tip - 2; v <= 3; ++v)
    {
        const int axis = lroundf(slope * constrain(v, tip, 0));
        int left = axis - 7, right = axis + 9;
        while (left <= right && left * left + v * v > extent) ++left;
        while (right >= left && right * right + v * v > extent) --right;
        if (right < left) continue;
        paint(cx + left, cy + v, right - left + 1, 1, [&](int x, int y) {
            const int u = x - cx;
            uint16_t c = dialPaper(retro, u, y);
            if (v >= -11)
            {
                c = spindle(retro, u, v, c);
                if (u * u + v * v <= (retro ? 81 : 121)) return c;
            }
            if (erase) return c;
            const float along = u * ux + v * uy;
            const float across = v * ux - u * uy;
            const float shadow = fabsf(across - 3 * ux + 2 * uy);
            if (shadow < 3 && along < length - 1)
                c = dim(c, 21 + int(3 * shadow));
            if (along < 0 || along > length) return c;
            const float width = 2.2f - 1.4f * along / length;
            const float coverage = width + .5f - fabsf(across);
            if (coverage <= 0) return c;
            const uint16_t ink = across < -.25f ? rgb(255, 81, 58) :
                                 across < .55f ? rgb(231, 16, 24) : rgb(122, 8, 24);
            return mix(c, ink, min(32, int(coverage * 32)));
        });
    }
    tft.endWrite();
}

static void screw(int x, int y)
{
    tft.fillCircle(x, y, 4, chrome(0));
    tft.fillCircle(x, y, 3, chrome(15));
    tft.drawLine(x - 2, y + 1, x + 1, y - 2, chrome(32));
    tft.drawLine(x - 2, y + 2, x + 2, y - 2, chrome(1));
}

// The red zone starts at the same zero-dB position as the moving hand.
// Ticks follow the entire sweep, including the end stops.
static void meterScale(bool retro, int cx)
{
    const int cy = retro ? RETRO_PIVOT_Y : GAUGE_PIVOT_Y;
    const int r = retro ? 68 : 77;
    const float start = retro ? RETRO_FIRST_ANGLE : GAUGE_START_DEG;
    const float sweep = retro ? RETRO_LAST_ANGLE - start : GAUGE_SWEEP_DEG;
    const uint16_t ink = retro ? rgb(66, 34, 14) : rgb(22, 38, 57);
    const uint16_t hot = rgb(202, 25, 26);
    for (int i = 0; i <= 168; ++i)
    {
        const float a = (start + sweep * i / 168) * DEG_TO_RAD;
        const bool major = i % 40 == 0 || i == 168;
        const bool overload = i >= 120;
        const int inner = major ? r - (retro ? 6 : 4) : i % 8 == 0 ? r - 2 : r - int(overload);
        const int outer = r + int(retro && overload);
        for (int k = inner; k <= outer; ++k)
            tft.drawPixel(cx + lroundf(cosf(a) * k), cy + lroundf(sinf(a) * k),
                          overload ? hot : ink);
    }
    constexpr const char* labels[] = {"-15", "-10", "-5", "0", "+6"};
    constexpr int dx[] = {-53, -31, -3, 34, 54};
    constexpr int dy[] = {-75, -84, -90, -84, -75};
    tft.setTextDatum(MC_DATUM);
    for (int i = 0; i < 5; ++i)
    {
        tft.setTextColor(i >= 3 ? hot : ink);
        tft.drawString(labels[i], cx + (retro ? dx[i] * 9 / 10 : dx[i]),
                       cy + dy[i] + (retro ? 11 : 0), 1);
    }
}

static uint16_t grille(int x, int y)
{
    const int light = (y + x / 4) % 4 == 0 ? 2 : 0;
    return rgb(10 + light * 3, 15 + light * 3, 24 + light * 4);
}

static void drawGaugeFace(uint8_t side)
{
    const int cx = side ? 240 : 80;
    paint(side ? 160 : 5, 33, 155, 202, [=](int x, int y) {
        const int u = x - cx, v = y - 134;
        const int dx = 74 - abs(u), dy = 97 - abs(v);
        const int inset = min(min(dx, dy), dx + dy - 6);
        const int light = 13 - v / 9 - u / 12 + max(0, 17 - abs(u + v + 36) / 2);
        if (inset < 0) return grille(x, y);
        if (inset == 0) return chrome(2);
        if (inset == 1) return chrome(light + 7);
        if (inset <= 4) return chrome(light);
        if (inset <= 6) return chrome(0);
        if (inset == 7) return chrome(16 - light / 2);
        return spindle(false, u, y - GAUGE_PIVOT_Y, dialPaper(false, u, y));
    });
    meterScale(false, cx);
    // Stamped wings above a recessed enamel badge.
    for (int j = 0; j < 3; ++j)
    {
        tft.drawFastHLine(cx - 49 + j * 6, 62 + j * 3, 28 - j * 6, chrome(12));
        tft.drawFastHLine(cx + 21, 62 + j * 3, 28 - j * 6, chrome(12));
    }
    tft.fillRoundRect(cx - 16, 55, 33, 20, 4, chrome(1));
    tft.setTextDatum(MC_DATUM);
    tft.setTextColor(silver);
    tft.drawString("VU", cx, 65, 2);
    tft.setTextColor(chrome(3));
    tft.drawString("dB", cx, 86, 1);
    tft.drawString(side ? "RIGHT" : "LEFT", cx, 213, 2);
    for (int k : {-1, 1})
    {
        screw(cx + k * 56, 55);
        screw(cx + k * 56, 212);
    }
}

static void drawDualGauge()
{
    if (!gaugeFaceReady)
    {
        // Avoid one long TFT SPI transaction during a full redraw.
        drawGaugeFace(0);
        delay(1); // Let BT/FreeRTOS tasks run before the second face.
        drawGaugeFace(1);
        delay(1);
        gaugeFaceReady = true;
        gaugeLastUpdate = millis();
        gaugeDrawnAngle[0] = gaugeDrawnAngle[1] = -999.0f;
    }

    const uint32_t now = millis();
    if (now - gaugeLastUpdate < GAUGE_REFRESH_MS) return;
    const float dt = constrain(static_cast<float>(now - gaugeLastUpdate),
                               1.0f, 70.0f);
    gaugeLastUpdate = now;
    const float in[2] = {stereoPeakLeft / 32768.0f,
                         stereoPeakRight / 32768.0f};
    // Short independent draw calls; never hold the SPI transaction over
    // both complete needle updates.
    for (uint8_t ch = 0; ch < 2; ++ch)
    {
        const float tau = in[ch] > gaugeLevel[ch] ? VU_ATTACK_MS : VU_RELEASE_MS;
        const float alpha = 1.0f - expf(-dt / tau);
        gaugeLevel[ch] += (in[ch] - gaugeLevel[ch]) * alpha;

        const float pos = vuDisplayPosition(gaugeLevel[ch]);
        const float angle = constrain(GAUGE_START_DEG + pos * GAUGE_SWEEP_DEG,
                                      GAUGE_START_DEG, GAUGE_START_DEG + GAUGE_SWEEP_DEG);

        if (fabsf(angle - gaugeDrawnAngle[ch]) >= VU_MIN_VISIBLE_CHANGE_DEG)
        {
            if (gaugeDrawnAngle[ch] > -100.0f)
                needle(false, ch ? 240 : 80, gaugeDrawnAngle[ch], true);
            needle(false, ch ? 240 : 80, angle, false);
            gaugeDrawnAngle[ch] = angle;
        }
    }
}

// ==================================================
// RETRO VU — illuminated ivory meter pair with machined chrome cases.
// These meters use the EXISTING stereo peak taps, no extra FFT.
// ==================================================
// Smooth, bold italic arcade lettering inspired by the reference logo.
// 2-bit antialiased glyphs embedded in flash; no extra TFT fonts or SPI bitmap assets.
static const uint8_t retroLabelLEFT[] PROGMEM = {
    0x0B, 0xE0, 0x00, 0x3F, 0xFF, 0xE0, 0x7F, 0xFF, 0xC7, 0xFF, 0xFF, 0xF0, 0xFD, 0x00, 0x03, 0xFF,
    0xFD, 0x0B, 0xFF, 0xFC, 0xBF, 0xFF, 0xFF, 0x0F, 0xC0, 0x00, 0x7F, 0x55, 0x40, 0xBE, 0x55, 0x45,
    0x5F, 0xE5, 0x40, 0xFC, 0x00, 0x0B, 0xE0, 0x00, 0x0F, 0xC0, 0x00, 0x00, 0xFC, 0x00, 0x1F, 0x80,
    0x00, 0xFE, 0x55, 0x00, 0xFE, 0x55, 0x00, 0x0F, 0xC0, 0x02, 0xF8, 0x00, 0x0F, 0xFF, 0xF4, 0x1F,
    0xFF, 0xF0, 0x01, 0xFC, 0x00, 0x3F, 0x40, 0x00, 0xFF, 0xFF, 0x02, 0xFF, 0xFE, 0x00, 0x2F, 0x80,
    0x03, 0xF0, 0x00, 0x1F, 0xC0, 0x00, 0x2F, 0x40, 0x00, 0x02, 0xF4, 0x00, 0x3F, 0x00, 0x02, 0xF8,
    0x00, 0x03, 0xF0, 0x00, 0x00, 0x3F, 0x00, 0x07, 0xF5, 0x54, 0x3F, 0x95, 0x50, 0x3F, 0x00, 0x00,
    0x03, 0xF0, 0x00, 0xBF, 0xFF, 0xC3, 0xFF, 0xFF, 0x07, 0xF0, 0x00, 0x00, 0x7F, 0x00, 0x0F, 0xFF,
    0xFC, 0x3F, 0xFF, 0xE0, 0xBE, 0x00, 0x00, 0x0B, 0xE0, 0x00
};
static const uint8_t retroLabelRIGHT[] PROGMEM = {
    0x07, 0xFF, 0x90, 0x01, 0xF8, 0x00, 0x6F, 0xF9, 0x00, 0xF8, 0x01, 0xF8, 0x7F, 0xFF, 0xFE, 0x0B,
    0xFF, 0xF8, 0x02, 0xF8, 0x03, 0xFF, 0xFF, 0x41, 0xFC, 0x02, 0xF8, 0xFF, 0xFF, 0xFF, 0x0F, 0xE6,
    0xFD, 0x03, 0xF4, 0x0F, 0xF5, 0x5B, 0x02, 0xF8, 0x02, 0xF4, 0xAA, 0xFF, 0xA9, 0x0F, 0xC0, 0xFD,
    0x03, 0xF0, 0x3F, 0xC0, 0x00, 0x03, 0xF4, 0x03, 0xF4, 0x00, 0xFC, 0x00, 0x1F, 0xC0, 0xFC, 0x07,
    0xF0, 0x7F, 0x00, 0x00, 0x03, 0xF0, 0x03, 0xF0, 0x00, 0xFC, 0x00, 0x1F, 0xD6, 0xF8, 0x07, 0xE0,
    0xFE, 0x00, 0x54, 0x07, 0xFF, 0xFF, 0xF0, 0x01, 0xFC, 0x00, 0x2F, 0xFF, 0xE0, 0x0B, 0xE0, 0xFD,
    0x03, 0xFF, 0x07, 0xFF, 0xFF, 0xE0, 0x02, 0xF8, 0x00, 0x3F, 0xFF, 0xD0, 0x0F, 0xD0, 0xFC, 0x07,
    0xFE, 0x0B, 0xF6, 0x5F, 0xD0, 0x02, 0xF4, 0x00, 0x3F, 0x0B, 0xF0, 0x0F, 0xC0, 0xFD, 0x00, 0xBD,
    0x0F, 0xD0, 0x0F, 0xD0, 0x03, 0xF4, 0x00, 0x7F, 0x03, 0xF4, 0x1F, 0xC0, 0xFE, 0x00, 0xBD, 0x0F,
    0xC0, 0x0F, 0xC0, 0x03, 0xF0, 0x00, 0x7E, 0x02, 0xF8, 0x1F, 0x80, 0xBF, 0x95, 0xFC, 0x0F, 0xC0,
    0x1F, 0xC0, 0x07, 0xF0, 0x00, 0xBE, 0x01, 0xFC, 0x2F, 0x80, 0x2F, 0xFF, 0xFC, 0x1F, 0xC0, 0x2F,
    0x80, 0x0B, 0xE0, 0x00, 0xBD, 0x00, 0xFC, 0x2F, 0x40, 0x07, 0xFF, 0x90, 0x1F, 0x40, 0x2F, 0x40,
    0x0B, 0xD0, 0x00
};

static void drawRetroPlateLabel(uint8_t ch, int cx)
{
    const uint8_t* const glyph = ch ? retroLabelRIGHT : retroLabelLEFT;
    const int w = ch ? 60 : 46;
    const int h = ch ? 13 : 12;
    const int x0 = cx - w / 2;
    const int y0 = 192 + (12 - h) / 2;

    // Keep all pixels inside the steel nameplate, well below needle travel.
    // Cool lower-right outline plus warm silver letterface, like an italic
    // 1990s media-player logo but legible at 320x240.
    const uint16_t shadow = tft.color565(35, 45, 63);
    const uint16_t edge = tft.color565(79, 71, 91);
    const uint16_t inkMid = tft.color565(220, 217, 228);
    const uint16_t inkHigh = tft.color565(255, 253, 239);

    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
        {
            const int idx = y * w + x;
            const uint8_t packed = pgm_read_byte(glyph + idx / 4);
            const uint8_t a = (packed >> (6 - 2 * (idx % 4))) & 3;
            if (a >= 2 && y0+y+1 <= 203)
                tft.drawPixel(x0+x+1, y0+y+1, shadow);
        }

    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
        {
            const int idx = y * w + x;
            const uint8_t packed = pgm_read_byte(glyph + idx / 4);
            const uint8_t a = (packed >> (6 - 2 * (idx % 4))) & 3;
            if (a)
                tft.drawPixel(x0+x, y0+y,
                    a == 1 ? edge : (a == 2 ? inkMid : inkHigh));
        }
}

static void drawRetroFace(uint8_t ch)
{
    const int cx = ch ? 240 : 80;
    paint(ch ? 160 : 5, 33, 155, 202, [=](int x, int y) {
        const int u = x - cx, v = y - RETRO_CY;
        const int d = u * u + v * v;
        if (d > 75 * 75) return grille(x, y);
        if (d <= 63 * 63) return spindle(true, u, y - RETRO_PIVOT_Y, dialPaper(true, u, y));
        // Alternating bands of polished brass, black gasket and spun chrome.
        const int glint = max(0, 20 - abs(u - v - 23) / 2);
        const int light = 16 - v / 6 + glint - abs(u + v + 8) / 8;
        if (d <= 65 * 65) return mix(rgb(114, 55, 4), rgb(255, 193, 81), 16 + v / 5);
        if (d <= 67 * 67) return chrome(0);
        if (d <= 69 * 69) return chrome(30 - light);
        if (d <= 72 * 72) return chrome(light);
        if (d <= 73 * 73) return chrome(light + 10);
        return chrome(light / 2);
    });
    meterScale(true, cx);
    tft.fillCircle(cx, RETRO_CY - 54, 4, rgb(255, 248, 189));
    tft.fillCircle(cx, RETRO_CY - 54, 2, TFT_WHITE);
    for (int i : {-1, 1})
    {
        screw(cx + i * 53, RETRO_CY - 46);
        screw(cx + i * 53, RETRO_CY + 46);
    }
    tft.fillRoundRect(cx - 46, 187, 92, 24, 5, chrome(0));
    tft.fillRoundRect(cx - 44, 188, 88, 21, 4, chrome(18));
    tft.fillRoundRect(cx - 43, 189, 86, 19, 3, chrome(3));
    tft.drawFastHLine(cx - 39, 188, 78, silver);
    drawRetroPlateLabel(ch, cx);
}

static void drawRetroVU()
{
    if (!retroFaceReady)
    {
        drawRetroFace(0);
        delay(1); // preserve the SPI-safe behavior of DUAL GAUGE
        drawRetroFace(1);
        delay(1);
        retroFaceReady = true;
        retroLastUpdate = millis();
        retroAngle[0] = retroAngle[1] = -999.0f;
    }
    const uint32_t now=millis();
    if(now-retroLastUpdate < RETRO_REFRESH_MS) return;
    const float dt=constrain(float(now-retroLastUpdate),1.0f,70.0f);
    retroLastUpdate=now;
    const float levels[2]={stereoPeakLeft/32768.0f,stereoPeakRight/32768.0f};
    for(uint8_t ch=0;ch<2;ch++)
    {
        const float tau=levels[ch]>retroLevel[ch]?VU_ATTACK_MS:VU_RELEASE_MS;
        retroLevel[ch]+=(levels[ch]-retroLevel[ch])*(1.0f-expf(-dt/tau));
        const float p=vuDisplayPosition(retroLevel[ch]);
        const float deg=constrain(RETRO_FIRST_ANGLE+p*(RETRO_LAST_ANGLE-RETRO_FIRST_ANGLE),
                                  RETRO_FIRST_ANGLE,RETRO_LAST_ANGLE);
        if(fabsf(deg-retroAngle[ch])>=VU_MIN_VISIBLE_CHANGE_DEG)
        {
            if (retroAngle[ch] > -100.0f)
                needle(true, ch ? 240 : 80, retroAngle[ch], true);
            needle(true, ch ? 240 : 80, deg, false);
            retroAngle[ch]=deg;
        }
    }
}

// ==================================================
// WINAMP-STYLE REAL PCM OSCILLOSCOPES
// Draw a 160-sample trace at <= 30 FPS.
// ==================================================
// Scope uses its OWN display-only auto-scaling on a 160-sample PCM window.
// AudioEngine stores raw post-DSP PCM in the scope ring; never touch I2S.
// Target RMS ~42% full scale gives a readable waveform without fixing its
// height to the phone volume. One gain for both channels preserves stereo.
static constexpr float SCOPE_TARGET_RMS = 0.42f;
static constexpr float SCOPE_MIN_RMS = 0.0006f; // avoid boosting digital silence/noise
static constexpr float SCOPE_MAX_GAIN = 512.0f;
// Graticule under curved glass. The grid, scanlines and reflections are
// deterministic so a moving trace never needs a full background repaint.
static uint16_t scopeGlass(bool stereo, int x, int y)
{
    const int u = abs(x - 160), v = abs(y - 135);
    const int dx = 151 - u - v * v / 1800;
    const int dy = 97 - v - u * u / 4400;
    const int edge = min(min(dx, dy), dx + dy - 7);
    if (edge < -4) return grille(x, y);
    if (edge <= 0)
    {
        if (edge == -4) return chrome(12);
        if (edge == -3) return chrome(5);
        return chrome(edge == 0 && y > 135 ? 10 : 0);
    }
    const int cy = stereo ? (y < 137 ? 90 : 185) : 135;
    const int offset = abs(y - cy);
    const int light = max(0, 7 - (u * u + 2 * v * v) / 4200);
    const uint16_t phosphor = stereo ? rgb(31, 159, 192) : rgb(29, 152, 64);
    int level = light + (y & 1);
    if (u % 32 == 0 || offset % 20 == 0) level += 5;
    if (u == 0 || offset == 0) level += 5;
    if ((u % 8 == 0 && offset < 3) || (offset % 5 == 0 && u < 3)) level = 22;
    if (stereo && (y == 136 || y == 137)) level = y == 136 ? 1 : 15;
    uint16_t c = mix(stereo ? panel : rgb(0, 6, 6), phosphor, level);
    // Specular streak on the upper-left shoulder of the glass.
    const int shine = 95 - x / 5 - y;
    if (shine > 0) c = mix(c, silver, min(5, 1 + shine / 11));
    return edge < 6 ? dim(c, 9 + edge * 4) : c;
}

struct Beam
{
    int low, high, top, bottom;
};

static Beam beam(int a, int b, int top, int bottom)
{
    return {min(a, b), max(a, b), max(top, min(a, b) - 4), min(bottom, max(a, b) + 4)};
}

static void scopeTrace(bool stereo, int ch, const int16_t* samples)
{
    const uint16_t color = !stereo ? rgb(63, 255, 91) :
                           ch == 0 ? rgb(34, 249, 246) : rgb(255, 156, 43);
    const uint16_t core = mix(color, TFT_WHITE, 17);
    const int top = ch ? 139 : 44, bottom = stereo && !ch ? 134 : 227;
    const int16_t* old = scopePrevY[ch];
    const int start = stereo ? 25 : 21;
    int x = start;
    for (int i = 1; i < SCOPE_POINTS; ++i)
    {
        // Keep all 160 samples. Each interval spans one or two LCD columns.
        const int end = start + i * (300 - start) / (SCOPE_POINTS - 1);
        const int a = samples[i - 1], b = samples[i];
        if (scopePrevValid && a == old[i - 1] && b == old[i])
        {
            x = end;
            continue;
        }
        const Beam lit = beam(a, b, top, bottom);
        int y0 = lit.top, y1 = lit.bottom;
        if (scopePrevValid)
        {
            const Beam prev = beam(old[i - 1], old[i], top, bottom);
            // Merge overlapping old and new spans, skipping any empty gap.
            if (prev.bottom < y0 || prev.top > y1)
                paint(x, prev.top, end - x, prev.bottom - prev.top + 1,
                      [=](int u, int v) { return scopeGlass(stereo, u, v); });
            else
            {
                y0 = min(y0, prev.top);
                y1 = max(y1, prev.bottom);
            }
        }
        const int mid = (a + b) / 2;
        paint(x, y0, end - x, y1 - y0 + 1, [&](int u, int v) {
            const int first = u == x ? a : mid;
            const int last = u == end - 1 ? b : mid;
            const int dist = max(min(first, last) - v, v - max(first, last));
            if (dist <= 0) return core;
            const int halo = min(dist, 2 + max(0, max(lit.low - v, v - lit.high)));
            const uint16_t bg = scopeGlass(stereo, u, v);
            constexpr uint8_t bloom[] = {32, 24, 11, 6, 3};
            return halo <= 4 ? mix(bg, color, bloom[halo]) : bg;
        });
        x = end;
    }
}

static void drawScope(bool stereo)
{
    const uint32_t now = millis();
    if ((uint32_t)(now - scopeLastFrame) < 33) return;
    scopeLastFrame = now;

    // Snapshot the circular buffer read pointer once. No allocation/locks.
    const uint16_t end = scopeWriteIndex;
    int16_t l[SCOPE_POINTS], r[SCOPE_POINTS];
    // Pick a rising zero crossing in the recent 320 samples for a less
    // wandering waveform. The final visible window contains 160 samples.
    uint16_t start = (end - 200) & (SCOPE_RING_SIZE - 1);
    int16_t previous = scopeRingL[start];
    for (uint16_t i = 1; i < 40; ++i)
    {
        uint16_t j = (start + i) & (SCOPE_RING_SIZE - 1);
        int16_t current = scopeRingL[j];
        if (previous < 0 && current >= 0) { start = j; break; }
        previous = current;
    }
    for (int i = 0; i < SCOPE_POINTS; ++i)
    {
        const uint16_t j = (start + i) & (SCOPE_RING_SIZE - 1);
        l[i] = scopeRingL[j];
        r[i] = scopeRingR[j];
    }

    // Measure the CURRENT plotted window instead of tracking phone volume
    // using a slow audio AGC. A single stereo-linked gain avoids L/R pumping.
    double energy = 0.0;
    for (int i = 0; i < SCOPE_POINTS; ++i)
    {
        const float a = static_cast<float>(l[i]) / 32768.0f;
        const float b = static_cast<float>(r[i]) / 32768.0f;
        energy += 0.5 * (static_cast<double>(a) * a +
                         static_cast<double>(b) * b);
    }
    const float windowRms = sqrtf(static_cast<float>(energy / SCOPE_POINTS));
    const float scopeGain = windowRms >= SCOPE_MIN_RMS
        ? constrain(SCOPE_TARGET_RMS / windowRms, 0.01f, SCOPE_MAX_GAIN)
        : 0.0f;

    // Scope gain affects only coordinates, never the DAC audio.
    const int cy[2] = {stereo ? 90 : 135, stereo ? 185 : 135};
    const int half = stereo ? 39 : 76;
    int16_t currentY[2][SCOPE_POINTS];
    for (int i = 0; i < SCOPE_POINTS; ++i)
    {
        const int16_t m = (int16_t)((int32_t(l[i]) + int32_t(r[i])) / 2);
        const int32_t value0 = stereo ? l[i] : m;
        const int32_t value1 = stereo ? r[i] : m;
        const int y0 = cy[0] - static_cast<int>(
            (static_cast<float>(value0) / 32768.0f) * half * scopeGain);
        const int y1 = cy[1] - static_cast<int>(
            (static_cast<float>(value1) / 32768.0f) * half * scopeGain);
        currentY[0][i] = constrain(y0, stereo ? 44 : 48, stereo ? 133 : 221);
        currentY[1][i] = constrain(y1, 140, 226);
    }

    tft.startWrite();
    if (!scopePrevValid)
    {
        paint(5, 33, 310, 202, [=](int x, int y) { return scopeGlass(stereo, x, y); });
        if (stereo)
        {
            tft.setTextDatum(MC_DATUM);
            tft.setTextColor(cyan, panel);
            tft.drawString("L", 18, cy[0], 2);
            tft.setTextColor(rgb(255, 167, 76), panel);
            tft.drawString("R", 18, cy[1], 2);
        }
    }
    scopeTrace(stereo, 0, currentY[0]);
    if (stereo) scopeTrace(true, 1, currentY[1]);
    tft.endWrite();
    memcpy(scopePrevY, currentY, sizeof(currentY));
    scopePrevValid = true;
}

// ==================================================

// DRAW VISUALIZATION
void drawSpectrum()
{
    switch (visualMode)
    {
        case CLASSIC_LED:
        case NEON_DYNAMIC:
        case CENTER_BARS:
        case MIRROR_LED:
        case PEAK_HOLD:
        case RAINBOW_LED:
        case RETRO_GREEN:
        case VERTICAL_RAINBOW:
        case COLOR_WAVE:
        case PIXEL_MATRIX:
        case WINAMP_CLASSIC:
        case WINAMP_FIRE:
            SpectrumDisplay::draw();
            break;
        case DUAL_GAUGE:   drawDualGauge(); break;
        case RETRO_VU:     drawRetroVU(); break;
        case SCOPE_CRT:    drawScope(false); break;
        case SCOPE_STEREO: drawScope(true); break;
        default: break; // EQ redraws only on user interaction.
    }
}

static void drawCenteredMessage(const char* message, uint8_t brightness)
{
    SplashScreen::draw(tft);
    statusPlate(190, message, nullptr, brightness);
}

// Keep legacy API names to avoid changing AppController and main.cpp.
// Waiting screens are now drawn immediately, with no fade or delay.
void fadeMessageIn(
    const char* message
)
{
    drawCenteredMessage(message, 255);
}

void fadeMessageOut(
    const char* message
)
{
    // Next screen redraws its own background immediately.
    // Avoid an intermediate black/blank frame and unnecessary SPI writes.
    (void)message;
}

void transitionMessage(
    const char* from,
    const char* to
)
{
    (void)from;
    drawCenteredMessage(to, 255);
}
