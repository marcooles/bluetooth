#include "DisplayManager.h"
#include "DisplayStyle.h"
#include "PanelText.h"
#include "SpectrumDisplay.h"
#include "SplashScreen.h"
#include <cstring>
#include "AudioEngine.h"
#include <math.h>

TFT_eSPI tft;

const char* const visualModeNames[] =
{
    "CLASSIC LED",
    "NEON DYNAMIC",
    "CENTER BARS",
    "MIRROR LED",
    "PEAK HOLD",
    "RAINBOW LED",
    "RETRO GREEN",
    "VERTICAL RAINBOW",
    "COLOR WAVE",
    "PIXEL MATRIX",
    "WINAMP CLASSIC",
    "WINAMP FIRE",
    "DUAL GAUGE",
    "RETRO VU",
    "SCOPE CRT",
    "SCOPE STEREO",
    "EQUALIZER"
};
static_assert(sizeof(visualModeNames) / sizeof(visualModeNames[0]) == MODE_COUNT,
              "Each visual mode needs a display name");

using namespace DisplayStyle;
using PanelText::Align;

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

    // Satin graphite faceplate, with a detent on the rail for each mode.
    auto finish = [&](int, int y) {
        return lit(mix(panel, rgb(55, 66, 79), y == 0 ? 32 : 16 - y / 2));
    };
    paint(0, 0, 320, 28, finish);
    tft.fillRect(0, 28, 320, 5, TFT_BLACK);
    for (int i = 0; i < MODE_COUNT; ++i)
    {
        const int x = 5 + i * 310 / MODE_COUNT;
        const int w = 5 + (i + 1) * 310 / MODE_COUNT - x - 2;
        tft.fillRect(x + 1, 29, w, 2, lit(i == visualMode ? accent : rgb(49, 61, 72)));
    }

    // Matching fader symbol on every page.
    constexpr int stops[] = {11, 18, 9};
    for (int i = 0; i < 3; ++i)
    {
        const int x = 12 + i * 7;
        tft.drawFastVLine(x, 6, 16, lit(dim(accent, 22)));
        tft.fillRect(x - 2, stops[i] - 2, 5, 6, lit(panel));
        tft.fillRect(x - 2, stops[i] - 1, 5, 4, lit(accent));
    }

    PanelText::drawOn(PanelText::title, visualModeNames[visualMode], 38, 14,
                      lit(white), finish, Align::Left);
    if (visualMode == EQUALIZER)
    {
        const bool edit = uiState == EQ_EDIT_MODE;
        PanelText::drawOn(PanelText::scale, edit ? "EDIT" : "PLAY", 153, 14,
                          lit(edit ? accent : muted), finish, Align::Left, 1);
    }

    tft.drawFastVLine(228, 6, 16, lit(rgb(6, 9, 14)));
    tft.drawFastVLine(229, 6, 16, lit(rgb(64, 75, 88)));
    const uint16_t lamp = enabled ? accent : warm;
    tft.fillCircle(242, 14, 5, lit(dim(lamp, 8)));
    tft.fillCircle(242, 14, 3, lit(lamp));
    tft.drawFastHLine(241, 12, 2, lit(white));
    PanelText::drawOn(PanelText::label, enabled ? "DSP ON" : "DSP OFF", 282, 15,
                      lit(enabled ? white : warm), finish);

    // Recessed opening. Everything that moves stays inside x=5..314, y=33..234.
    constexpr uint16_t steel[] = {rgb(67, 79, 91), rgb(38, 48, 61), rgb(21, 28, 38),
                                  rgb(4, 6, 10), rgb(1, 2, 5)};
    for (int i = 0; i < 5; ++i)
    {
        tft.drawFastVLine(i, 30, 210, lit(steel[i]));
        tft.drawFastVLine(319 - i, 30, 210, lit(steel[(i + 1) % 5]));
        tft.drawFastHLine(i, 239 - i, 320 - 2 * i, lit(steel[(i + 2) % 5]));
    }
    tft.endWrite();
}

// The side scales, engraved ticks and faders all use the same zero reference.
constexpr int EQ_CENTER_Y = 113;
constexpr int EQ_TOP = 35, EQ_END = 191;
static bool eqTrackCacheValid[EQ_BAND_COUNT] = {};
static float eqTrackCachedGain[EQ_BAND_COUNT] = {};
static bool eqTrackCachedSelected[EQ_BAND_COUNT] = {};

static int eqMarkerY(float gain)
{
    return EQ_CENTER_Y - int(roundf(constrain(gain, -12.0f, 12.0f) * 5.5f));
}

static uint16_t gainColor(float gain)
{
    return gain > .05f ? warm : gain < -.05f ? accent : white;
}

// Recessed rail with a luminous strip between unity and the current gain.
static uint16_t track(int x, int y, int marker, bool selected, uint16_t light)
{
    const int d = abs(x);
    const int offset = abs(y - EQ_CENTER_Y);
    const int db = (offset * 2 + 5) / 11;
    const int edge = min(25 - d, min(y - EQ_TOP, EQ_END - 1 - y));
    if (edge == 0) return selected ? dim(accent, 24) : rgb(4, 8, 14);
    if (edge == 1) return selected ? dim(accent, 9) : rgb(46, 56, 68);

    if (d <= 5 && offset <= 71)
    {
        const bool active = y >= min(marker, EQ_CENTER_Y) && y <= max(marker, EQ_CENTER_Y);
        if (d == 5) return x < 0 ? rgb(6, 9, 14) : rgb(73, 83, 94);
        if (d == 4) return rgb(13, 19, 26);
        if (active) return d <= 1 ? light : dim(light, 9);
        return rgb(1, 3, 6);
    }

    const int length = db == 0 ? 23 : db % 6 == 0 ? 20 : db % 3 == 0 ? 16 : 12;
    if (d >= 9 && d <= length && db <= 12 && offset == (db * 11 + 1) / 2)
    {
        if (db == 0) return selected ? accent : white;
        return db % 3 == 0 ? muted : rgb(86, 101, 114);
    }
    const int grain = (y * 13 + d / 6) & 3;
    const int value = 40 - (y - EQ_TOP) / 10 + grain;
    return selected ? rgb(value - 14, value + 15, value + 25)
                    : rgb(value - 5, value, value + 8);
}

static uint16_t fader(int x, int y, int marker, bool selected, uint16_t light)
{
    const int v = y - marker;
    const int d = abs(x);
    const uint16_t base = track(x, y, marker, selected, light);
    if (v < -10 || v > 11 || d > 21) return base;
    if (v > 9 || d > 19) return dim(base, v > -8 && x > -20 ? 10 : 24);
    if (d == 19 || v == 9) return rgb(5, 9, 15);
    if (v == -10) return d < 17 ? white : base;
    if (abs(v) <= 2 && d < 17)
    {
        if (v == 0 || v == -1) return d < 15 ? light : dim(light, 16);
        return rgb(9, 15, 21);
    }
    // A curled lip and two grip ridges catch the light above and below the index.
    constexpr int profile[] = {0, 213, 144, 105, 237, 177, 246, 202, 177, 171, 164,
                               157, 151, 185, 138, 197, 118, 89, 49};
    int intensity = profile[v + 10] - (x + 19) / 2;
    if (d >= 17) intensity = x < 0 ? intensity + 6 : intensity / 2 + 10;
    return rgb(intensity - 11, intensity, min(255, intensity + 11));
}

void drawEqBand(uint8_t i, uint8_t brightness)
{
    if (i >= EQ_BAND_COUNT) return;
    const int cx = eqCenters[i];
    const bool selected = uiState == EQ_EDIT_MODE && selectedEqBand == i;
    const bool full = brightness != 255 || !eqTrackCacheValid[i] ||
                      selected != eqTrackCachedSelected[i];
    if (!full && eqGain[i] == eqTrackCachedGain[i]) return;
    lastOverlayDraw = 0;
    auto lit = [=](uint16_t c) { return shade(c, brightness); };
    const int marker = eqMarkerY(eqGain[i]);
    const int old = eqMarkerY(eqTrackCachedGain[i]);
    const uint16_t light = selected ? accent : gainColor(eqGain[i]);

    // Repaint only the travel of the cap and the exposed portion of the rail.
    const int top = full ? EQ_TOP : min(marker, old) - 10;
    const int bottom = full ? EQ_END : max(marker, old) + 12;
    paint(cx - 25, top, 51, bottom - top, [&](int x, int y) {
        return lit(fader(x - cx, y, marker, selected, light));
    });
    if (full)
    {
        const uint16_t strip = lit(selected ? accent : rgb(35, 44, 56));
        tft.fillRect(cx - 25, 192, 51, 19, strip);
        PanelText::draw(PanelText::label, eqBandNames[i], cx, 202,
                        lit(selected ? panel : white), strip);
    }
    const uint16_t well = lit(rgb(3, 7, 11));
    tft.fillRect(cx - 25, 212, 51, 22, well);
    char gain[12] = "0";
    if (fabsf(eqGain[i]) >= .05f)
        snprintf(gain, sizeof(gain), "%+.0f", eqGain[i]);
    PanelText::draw(PanelText::title, gain, cx, 223, lit(gainColor(eqGain[i])), well);

    eqTrackCacheValid[i] = brightness == 255;
    eqTrackCachedGain[i] = eqGain[i];
    eqTrackCachedSelected[i] = selected;
}

void drawEqualizerFull(uint8_t brightness)
{
    const uint16_t bg = shade(panel, brightness);
    tft.fillRect(5, 33, 310, 202, bg);
    drawScreenHeader(brightness);
    tft.startWrite();
    for (uint8_t i = 0; i < EQ_BAND_COUNT; ++i)
    {
        eqTrackCacheValid[i] = false;
        drawEqBand(i, brightness);
    }
    for (int x : {15, 305})
    {
        for (int db = -12; db <= 12; db += 3)
        {
            char label[13];
            snprintf(label, sizeof(label), db > 0 ? "+%d" : "%d", db);
            PanelText::draw(PanelText::scale, label, x, eqMarkerY(db),
                            shade(db == 0 ? white : muted, brightness), bg);
        }
        PanelText::draw(PanelText::scale, "Hz", x, 202, shade(muted, brightness), bg);
        PanelText::draw(PanelText::scale, "dB", x, 223, shade(muted, brightness), bg);
    }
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
    const uint16_t bg = shade(panel, brightness);
    const uint16_t color = shade(second ? warm : accent, brightness);
    tft.startWrite();
    tft.fillRoundRect(21, y + 2, 278, h, 5, TFT_BLACK);
    tft.fillRoundRect(21, y, 278, h, 5, shade(rgb(105, 121, 139), brightness));
    tft.fillRoundRect(22, y + 1, 276, h - 2, 4, bg);
    for (int x : {31, 288})
        tft.fillRect(x, y + 8, 2, h - 16, color);
    PanelText::draw(PanelText::title, text, 160, y + 16, shade(white, brightness), bg);
    if (second)
        PanelText::draw(PanelText::label, second, 160, y + 36, color, bg);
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

// Follow the exact needle sweep, using a fine line and one tick per dB.
// No ink inside the needle restoration radius, even at the end stops.
static uint16_t scaleInk(bool retro, int x, int y, uint16_t paper)
{
    const int v = y - (retro ? RETRO_PIVOT_Y : GAUGE_PIVOT_Y);
    const int r = retro ? 68 : 76;
    const int inner = (retro ? RETRO_NEEDLE_LENGTH : GAUGE_TIP_R) + 2;
    const int d2 = x * x + v * v;
    if (v >= 0 || d2 <= inner * inner || d2 >= (r + 3) * (r + 3)) return paper;

    const float sweep = retro ? RETRO_LAST_ANGLE - RETRO_FIRST_ANGLE : GAUGE_SWEEP_DEG;
    const float step = sweep * DEG_TO_RAD / (VU_DISPLAY_MAX_DB - VU_DISPLAY_MIN_DB);
    const float db = atan2f(float(x), float(-v)) / step + (VU_DISPLAY_MAX_DB + VU_DISPLAY_MIN_DB) * .5f;
    if (db < VU_DISPLAY_MIN_DB - .17f || db > VU_DISPLAY_MAX_DB + .17f) return paper;
    const float distance = sqrtf(float(d2)) - r;
    const int tick = lroundf(db);
    const bool major = tick % 5 == 0 || tick == 6;
    const bool hot = db >= -.08f;
    const uint16_t ink = hot ? rgb(203, 35, 29) :
                         retro ? rgb(68, 34, 12) : rgb(22, 38, 57);
    const float arc = (hot ? 1.95f : 1.05f) - fabsf(distance - (hot ? .65f : 0.f));
    const float mark = distance >= (major ? inner - r : -2.f) && distance < .5f
        ? (major ? 1.5f : 1.05f) - fabsf(db - tick) * r * step : 0.f;
    const int alpha = constrain(int(max(mark, arc) * 32), 0, 32);
    return mix(paper, ink, alpha);
}

static void meterScale(bool retro, int cx)
{
    constexpr const char* labels[] = {"-15", "-10", "-5", "0", "+6"};
    constexpr int dx[] = {-55, -36, -4, 36, 55};
    constexpr int dy[] = {-69, -81, -89, -81, -69};
    constexpr int retroY[] = {-63, -73, -80, -73, -63};
    for (int i = 0; i < 5; ++i)
    {
        const int x = cx + (retro ? dx[i] * 88 / 100 : dx[i]);
        const int y = retro ? RETRO_PIVOT_Y + retroY[i] : GAUGE_PIVOT_Y + dy[i];
        const uint16_t ink = i >= 3 ? rgb(196, 24, 21) :
                             retro ? rgb(56, 28, 12) : panel;
        PanelText::drawOn(PanelText::scale, labels[i], x, y, ink,
                          [=](int u, int v) { return dialPaper(retro, u - cx, v); });
    }
}

static uint16_t channelColor(int channel)
{
    return channel == 0 ? accent : warm;
}

static void channelPlate(int cx, int y, int channel)
{
    tft.fillRoundRect(cx - 43, y - 9, 86, 19, 4, chrome(3));
    tft.fillRoundRect(cx - 42, y - 9, 84, 18, 3, chrome(17));
    tft.fillRoundRect(cx - 41, y - 8, 82, 16, 3, panel);
    const uint16_t c = channelColor(channel);
    for (int side : {-1, 1})
    {
        const int x = cx + side * 33;
        tft.fillRect(x - 1, y - 5, 3, 10, dim(c, 9));
        tft.drawFastVLine(x, y - 4, 8, c);
    }
    PanelText::draw(PanelText::label, channel ? "RIGHT" : "LEFT", cx, y + 1,
                    white, panel, Align::Center, 1);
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
        return scaleInk(false, u, y, spindle(false, u, y - GAUGE_PIVOT_Y, dialPaper(false, u, y)));
    });
    meterScale(false, cx);
    // Stamped wings above a recessed enamel badge.
    for (int j = 0; j < 3; ++j)
    {
        tft.drawFastHLine(cx - 49 + j * 6, 62 + j * 3, 28 - j * 6, chrome(12));
        tft.drawFastHLine(cx + 21, 62 + j * 3, 28 - j * 6, chrome(12));
    }
    tft.fillRoundRect(cx - 17, 54, 35, 22, 3, panel);
    PanelText::draw(PanelText::title, "VU", cx, 65, white, panel);
    PanelText::drawOn(PanelText::scale, "dB", cx, 86, chrome(3),
                      [=](int x, int y) { return dialPaper(false, x - cx, y); });
    channelPlate(cx, 214, side);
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
static void drawRetroFace(uint8_t ch)
{
    const int cx = ch ? 240 : 80;
    paint(ch ? 160 : 5, 33, 155, 202, [=](int x, int y) {
        const int u = x - cx, v = y - RETRO_CY;
        const int d = u * u + v * v;
        if (d > 75 * 75) return grille(x, y);
        if (d <= 63 * 63)
            return scaleInk(true, u, y, spindle(true, u, y - RETRO_PIVOT_Y, dialPaper(true, u, y)));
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
    channelPlate(cx, 204, ch);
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
    const int light = max(0, 6 - (u * u + 2 * v * v) / 5100);
    const uint16_t phosphor = stereo ? rgb(51, 142, 175) : rgb(48, 151, 92);
    int level = light + (y & 1);
    if (u % 32 == 0 || offset % 20 == 0) level += 6;
    if (u % 8 == 0 && offset % 5 == 0) level += 4;
    if (u == 0 || offset == 0) level += 4;
    if ((u % 8 == 0 && offset < 3) || (offset % 5 == 0 && u < 3)) level = 24;
    if (stereo && (y == 136 || y == 137)) level = y == 136 ? 1 : 16;
    uint16_t c = mix(stereo ? panel : rgb(2, 9, 11), phosphor, level);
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
    const int start = 28;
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
        for (int ch = 0; ch < (stereo ? 2 : 1); ++ch)
        {
            const uint16_t ink = stereo ? channelColor(ch) : rgb(98, 243, 145);
            const char* channel = stereo ? (ch ? "R" : "L") : "M";
            tft.fillRoundRect(11, cy[ch] - 9, 16, 18, 3, ink);
            PanelText::draw(PanelText::label, channel, 19, cy[ch] + 1, panel, ink);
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
