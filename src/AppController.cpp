#include <Arduino.h>
#include "AppController.h"
#include "AppState.h"
#include "InputManager.h"
#include "AudioEngine.h"
#include "BluetoothManager.h"
#include "DisplayManager.h"
#include "Equalizer.h"
#include "SpectrumAnalyzer.h"

void changeVisualMode(

    int direction

)

{

    if (

        uiState ==

        EQ_EDIT_MODE

    )

    {

        if (!audioProcessingEnabled)
        {
            uiState =
                PLAYBACK_MODE;

            drawEqualizerFull();

            showOverlayTwoLines(
                "Audio Processing OFF.",
                "Switch ON to continue."
            );

            return;
        }

        const float gain = constrain(eqGain[selectedEqBand] + direction, -12.0f, 12.0f);
        if (gain == eqGain[selectedEqBand]) return;
        eqGain[selectedEqBand] = gain;

        updateEQCoefficients();
        scheduleEQSave();

        drawEqBand(

            selectedEqBand

        );

        Serial.printf(

            "EQ %s Hz: %+.0f dB\n",

            eqBandNames[

                selectedEqBand

            ],

            eqGain[

                selectedEqBand

            ]

        );

        return;

    }

    int mode =

        int(visualMode) +

        direction;

    if (mode >=

        MODE_COUNT)

    {

        mode =

            0;

    }

    if (mode < 0)

    {

        mode =

            MODE_COUNT -

            1;

    }

    visualMode =

        static_cast<

            VisualMode

        >(mode);

    showSelectedMode();
}

void handleButtonPress()

{

    if (

        visualMode !=

        EQUALIZER

    )

    {

        return;

    }

    if (

        uiState ==

        PLAYBACK_MODE

    )

    {

        if (!audioProcessingEnabled)
        {
            showOverlayTwoLines(
                "Audio Processing OFF.",
                "Switch ON to continue."
            );

            return;
        }

        uiState =

            EQ_EDIT_MODE;

        selectedEqBand =

            0;

        drawEqBand(

            0

        );

        drawScreenHeader();

        return;

    }

    uint8_t oldBand =

        selectedEqBand;

    selectedEqBand++;

    if (

        selectedEqBand >=

        EQ_BAND_COUNT

    )

    {

        selectedEqBand =

            0;

        uiState =

            PLAYBACK_MODE;

        drawEqBand(

            oldBand

        );

        drawScreenHeader();

        return;

    }

    drawEqBand(

        oldBand

    );

    drawEqBand(

        selectedEqBand

    );

}
void setAudioProcessing(

    bool enabled

)

{

    if (

        audioProcessingEnabled ==

        enabled

    )

    {

        return;

    }

    audioProcessingEnabled =

        enabled;

    // Editing is never allowed while bypass is active.
    if (
        !enabled &&
        uiState == EQ_EDIT_MODE
    )
    {
        uiState =
            PLAYBACK_MODE;

        if (
            visualMode ==
            EQUALIZER
        )
        {
            drawEqualizerFull();
        }
    }

    if (enabled)
    {
        if (signalScreenState == SCREEN_RUNNING)
            drawScreenHeader();

        Serial.println(
            "Audio Processing ON"
        );
    }
    else
    {
        if (signalScreenState == SCREEN_RUNNING)
            drawScreenHeader();

        Serial.println(
            "Audio Processing OFF - true PCM bypass"
        );
    }

}
void onRotate(int step) { changeVisualMode(step); }
void onEncoderPress() { handleButtonPress(); }
void onKey0Press() { setAudioProcessing(!audioProcessingEnabled); }

void showSelectedMode()
{
    tft.fillScreen(TFT_BLACK);
    resetVisualState();
    drawScreenHeader();
    if (visualMode == EQUALIZER)
        drawEqualizerFull();
    else
        drawSpectrum(false);
}

void updateSignalScreenState()
{
    if (!btConnectionChanged.exchange(false)) return;

    fftFrame.store(FFTFrame::Reset);
    if (btConnected)
    {
        signalScreenState = SCREEN_RUNNING;
        showSelectedMode();
        Serial.println("BT connected");
    }
    else
    {
        signalScreenState = SCREEN_WAITING_BT;
        showBluetoothPrompt();
        Serial.println("BT disconnected");
    }
}
