#include <Arduino.h>

#include "AudioEngine.h"

#include "BluetoothManager.h"

#include "DisplayManager.h"

#include "Equalizer.h"
#include "VisualMode.h"
#include "SpectrumAnalyzer.h"
#include "InputManager.h"
#include "AppState.h"
#include "AppController.h"

// ==================================================

// LOOP

// ==================================================

void setup()
{
    Serial.begin(115200);
    beginInput();
    beginAudioEngine();
    loadEQSettings();
    updateEQCoefficients();
    // Start reconnecting while the display initializes.
    beginBluetooth();

    tft.init();
    tft.setRotation(3);
    if (!btConnected) showBluetoothPrompt();
}

void loop()
{
    serviceEQSave();
    updateSignalScreenState();
    updateKey0();

    if (signalScreenState == SCREEN_RUNNING)
    {
        updateEncoder();
        updateButton();
    }

    // A paused source can stop sending frames entirely. Clear stale levels
    // once, without touching the audio callback's sample buffers.
    static uint32_t lastFrameMs = 0;
    static bool hasFrame = false;
    constexpr uint32_t frameTimeoutMs = 150;
    if (signalScreenState != SCREEN_RUNNING)
    {
        hasFrame = false;
    }
    else if (fftFrame.load() == FFTFrame::Ready)
    {
        lastFrameMs = millis();
        hasFrame = true;
        if (visualMode < DUAL_GAUGE) processFFT();
        if (visualMode != EQUALIZER) drawSpectrum(true);
        fftFrame.store(FFTFrame::Capturing);
    }
    else if (hasFrame && millis() - lastFrameMs >= frameTimeoutMs)
    {
        hasFrame = false;
        fftFrame.store(FFTFrame::Reset);
        if (visualMode != EQUALIZER)
        {
            resetVisualState();
            drawSpectrum(false);
        }
    }

    if (signalScreenState == SCREEN_RUNNING) drawOverlay();
    delay(1);
}
