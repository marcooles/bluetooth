#pragma once

#include <Arduino.h>
#include <atomic>
#include "VisualMode.h"

constexpr uint16_t FFT_SIZE = 2048;
constexpr uint16_t FFT_HOP = FFT_SIZE / 2;
constexpr uint8_t BAND_COUNT = 16;
constexpr uint8_t BAND12_COUNT = 12;

// Half-open FFT bin intervals shared by analysis and the display ruler.
constexpr uint16_t rtaBinEdges[BAND_COUNT + 1] = {
    1, 3, 5, 8, 10, 14, 22, 32, 43, 61, 94, 133, 172, 243, 383, 588, 1024
};

// Merge only between EQ markers. Bands 1, 4, 8, 12 and 14 retain their
// full-resolution bin ranges in both layouts.
constexpr uint8_t groupedEdges[BAND12_COUNT + 1] = {
    0, 1, 2, 4, 5, 7, 8, 9, 12, 13, 14, 15, 16
};

// The callback owns the overlap history. The loop owns the published
// window until it releases it, so a slow display cannot corrupt the FFT.
enum class FFTFrame : uint32_t { Capturing, Ready, Reset };
extern std::atomic<FFTFrame> fftFrame;
extern float vReal[FFT_SIZE];
extern float bands[BAND_COUNT];
extern float smoothedBands[BAND_COUNT];

void resetSpectrumLevels();
void processFFT();
float get12Band(uint8_t band, float exponent);
