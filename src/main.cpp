#include <Arduino.h>

#include "AudioEngine.h"

#include "BluetoothManager.h"

#include "DisplayManager.h"
#include "SplashScreen.h"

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
    delay(1000);
    beginInput();
    beginAudioEngine();
    tft.init();
    tft.setRotation(3);
    SplashScreen::show(tft);
    fadeMessageIn(TEXT_WAITING_BT);
    signalScreenState = SCREEN_WAITING_BT;
    loadEQSettings();
    updateEQCoefficients();
    beginBluetooth();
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

    // ----------------------------------------------
    // FIRST / NEXT AUDIO FRAME
    // ----------------------------------------------

    if (fftFrame.load() == FFTFrame::Ready)
    {
        const uint32_t lastSignal = lastAudioSignalMs.load();
        if (
            waitingForAudio &&
            btConnected &&
            lastSignal > 0 &&
            (millis() - lastSignal) < 250
        )
        {
            enterRunningScreen();

            Serial.println(
                "BT audio received"
            );
        }

        // ------------------------------------------
        // FFT
        // ------------------------------------------

        // Preserve the audio-frame refresh trigger for meters and scopes.
        // Only spectrum modes consume the transformed samples.
        if (signalScreenState == SCREEN_RUNNING &&
            visualMode != EQUALIZER && visualMode != DUAL_GAUGE &&
            visualMode != RETRO_VU && visualMode != SCOPE_CRT &&
            visualMode != SCOPE_STEREO)
        {
            processFFT();
        }

        if (
            signalScreenState == SCREEN_RUNNING &&
            visualMode != EQUALIZER
        )
        {
            drawSpectrum();
        }

        fftFrame.store(FFTFrame::Capturing);
    }

    // ----------------------------------------------
    // OVERLAY
    // ----------------------------------------------

    if (
        signalScreenState == SCREEN_RUNNING
    )
    {
        drawOverlay();
    }

    delay(1);
}