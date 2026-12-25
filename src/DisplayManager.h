#pragma once

#include <Arduino.h>
#include <TFT_eSPI.h>
#include "VisualMode.h"
#include "SpectrumAnalyzer.h"
#include "Equalizer.h"
#include "AppState.h"

extern TFT_eSPI tft;

void drawEqBand(uint8_t i, uint8_t brightness = 255);
void drawEqualizerFull(uint8_t brightness = 255);
void resetVisualState();
void drawSpectrum(bool live);
void drawScreenHeader(uint8_t brightness = 255);
void showOverlayTwoLines(const char* line1, const char* line2);
void drawOverlay();
void showBluetoothPrompt();
