#include "SpectrumAnalyzer.h"
#include "Equalizer.h"
#include <arduinoFFT.h>

#include "AppState.h"

// Single-precision FFT keeps the workspace the same size as the old
// 1024-point double transform. Cache the symmetric Hamming window.
float vReal[FFT_SIZE];
static float vImag[FFT_SIZE];
static ArduinoFFT<float> FFT(vReal, vImag, FFT_SIZE, SAMPLE_RATE, true);
std::atomic<FFTFrame> fftFrame{FFTFrame::Capturing};

float bands[BAND_COUNT] = {};
float smoothedBands[BAND_COUNT] = {};

static_assert(FFT_SIZE == 2048 && SAMPLE_RATE == 44100.0f && BAND_COUNT == 16,
              "Review RTA bin edges for the new FFT configuration");

constexpr float DISPLAY_RANGE_DB = 42.0f;
constexpr float REFERENCE_DECAY_DB_PER_SEC = 10.0f;
constexpr float DISPLAY_HEADROOM = 1.025f;
static float referenceDb;
static uint32_t lastAnalysisMs;

void resetSpectrumLevels()
{
    memset(bands, 0, sizeof(bands));
    memset(smoothedBands, 0, sizeof(smoothedBands));
    referenceDb = 0.0f;
    lastAnalysisMs = millis();
}

void processFFT()
{
    memset(vImag, 0, sizeof(vImag));
    FFT.windowing(FFT_WIN_TYP_HAMMING, FFT_FORWARD);
    FFT.compute(FFT_FORWARD);

    // Integrate complex power directly. The common FFT scale cancels in
    // the dB difference, and no per-bin square roots are needed.
    float peakDb = 0.0f;
    for (int i = 0; i < BAND_COUNT; ++i)
    {
        float power = 0.0f;
        for (int k = rtaBinEdges[i]; k < rtaBinEdges[i + 1]; ++k)
            power += vReal[k] * vReal[k] + vImag[k] * vImag[k];
        bands[i] = 10.0f * log10f(max(1.0f, power));
        peakDb = max(peakDb, bands[i]);
    }

    const uint32_t now = millis();
    const float dt = constrain(float(now - lastAnalysisMs), 1.0f, 150.0f);
    lastAnalysisMs = now;

    // One shared reference preserves the relative balance across bands.
    referenceDb = max(peakDb, referenceDb - dt * REFERENCE_DECAY_DB_PER_SEC / 1000.0f);

    const bool fast = visualMode == MIRROR_LED || visualMode == RAINBOW_LED ||
                      visualMode == VERTICAL_RAINBOW || visualMode == COLOR_WAVE ||
                      visualMode == PIXEL_MATRIX;
    const float attackMs = visualMode == NEON_DYNAMIC ? 7.0f : fast ? 10.0f : 14.0f;
    const float releaseMs = visualMode == NEON_DYNAMIC ? 48.0f : fast ? 65.0f : 85.0f;
    const float rise = 1.0f - expf(-dt / attackMs);
    const float fall = 1.0f - expf(-dt / releaseMs);
    const float floorDb = max(0.0f, referenceDb - DISPLAY_RANGE_DB);
    for (int i = 0; i < BAND_COUNT; ++i)
    {
        bands[i] = max(0.0f, bands[i] - floorDb) / (DISPLAY_RANGE_DB * DISPLAY_HEADROOM);
        const float delta = bands[i] - smoothedBands[i];
        smoothedBands[i] += delta * (delta > 0 ? rise : fall);
    }
}

// ==================================================

// 12-BAND MAPPING

// ==================================================

float get12Band(uint8_t band, float exponent)
{
    if (band >= BAND12_COUNT) return 0.0f;
    float value = 0.0f;
    for (uint8_t i = groupedEdges[band]; i < groupedEdges[band + 1]; ++i)
        value = max(value, smoothedBands[i]);

    return powf(constrain(value, 0.0f, 1.0f), exponent);
}
