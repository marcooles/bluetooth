#include "SpectrumAnalyzer.h"
#include "Equalizer.h"
#include <arduinoFFT.h>

#include "AppState.h"

// ==================================================

// FFT

// ==================================================



double vReal[FFT_SIZE];

double vImag[FFT_SIZE];

ArduinoFFT<double> FFT(

    vReal,

    vImag,

    FFT_SIZE,

    SAMPLE_RATE

);

std::atomic<FFTFrame> fftFrame{FFTFrame::Capturing};

// ==================================================

// SPECTRUM

// ==================================================





float bands[BAND_COUNT] = {0};

float smoothedBands[BAND_COUNT] = {0};

float autoPeak = 1.0f;

// Visualization-only frequency balance. These factors do NOT change PCM or EQ.
// Bass is attenuated gently relative to mids/highs; adjust gradually if needed.
constexpr float DISPLAY_BAND_GAIN[BAND_COUNT] =
{
    0.78f, 0.82f, 0.87f, 0.92f,
    0.96f, 1.00f, 1.00f, 1.00f,
    1.00f, 1.00f, 1.00f, 1.00f,
    1.00f, 1.00f, 1.00f, 1.00f
};

// Extra visual headroom makes it harder for the tallest bar to remain
// pinned to 100%. This affects only the shared visual scale.
constexpr float DISPLAY_HEADROOM = 1.025f;
static uint32_t lastAnalysisMs;

void resetSpectrumLevels()
{
    memset(bands, 0, sizeof(bands));
    memset(smoothedBands, 0, sizeof(smoothedBands));
    autoPeak = 1.0f;
    lastAnalysisMs = millis();
}

static_assert(FFT_SIZE == 1024 && SAMPLE_RATE == 44100.0f && BAND_COUNT == 16,
              "Review RTA bin edges for the new FFT configuration");

static void calculateRTABands()
{
    for (uint8_t band = 0; band < BAND_COUNT; ++band)
    {
        const uint16_t startBin = rtaBinEdges[band];
        const uint16_t endBinExclusive = rtaBinEdges[band + 1];

        double sumSquares = 0.0;
        uint16_t binCount = 0;

        for (uint16_t bin = startBin;
             bin < endBinExclusive;
             bin++)
        {
            double magnitude =
                vReal[bin];

            sumSquares +=
                magnitude *
                magnitude;

            binCount++;
        }

        if (binCount > 0)
        {
            // RTA: integrated power across the frequency band.
            // Unlike average power per FFT bin, this preserves
            // the energy contributed by the band's bandwidth.
            // Keep the existing log display mapping in this step.
            double rmsMagnitude = sqrt(sumSquares);

            bands[band] =
                log10f(
                    static_cast<float>(
                        rmsMagnitude
                    ) +
                    1.0f
                );
        }
        else
        {
            bands[band] = 0.0f;
        }
    }
}

void processFFT()

{

    FFT.windowing(

        FFT_WIN_TYP_HAMMING,

        FFT_FORWARD

    );

    FFT.compute(

        FFT_FORWARD

    );

    FFT.complexToMagnitude();

    // All visual modes use the same RTA frequency partition.
    // They differ only in rendering and smoothing.
    calculateRTABands();

    const uint32_t now = millis();
    const float dt = constrain(float(now - lastAnalysisMs), 1.0f, 150.0f);
    lastAnalysisMs = now;

    float framePeak = 0.0f;
    for (int i = 0; i < BAND_COUNT; ++i)
    {
        // Suppress low-level FFT leakage to improve contrast between bands.
        bands[i] = max(0.0f, bands[i] - 1.5f) * DISPLAY_BAND_GAIN[i];
        framePeak = max(framePeak, bands[i]);
    }

    // Follow new peaks immediately and relax the reference slowly.
    autoPeak = max(1.0f, max(framePeak * DISPLAY_HEADROOM,
                              autoPeak * expf(-dt / 2300.0f)));

    const bool fast = visualMode == MIRROR_LED || visualMode == RAINBOW_LED ||
                      visualMode == VERTICAL_RAINBOW || visualMode == COLOR_WAVE ||
                      visualMode == PIXEL_MATRIX;
    const float attackMs = visualMode == NEON_DYNAMIC ? 7.0f : fast ? 10.0f : 14.0f;
    const float releaseMs = visualMode == NEON_DYNAMIC ? 48.0f : fast ? 65.0f : 85.0f;
    const float rise = 1.0f - expf(-dt / attackMs);
    const float fall = 1.0f - expf(-dt / releaseMs);
    for (int i = 0; i < BAND_COUNT; ++i)
    {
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

    return powf(constrain(value / autoPeak, 0.0f, 1.0f), exponent);
}
