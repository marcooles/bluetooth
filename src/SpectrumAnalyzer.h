#pragma once

#include <Arduino.h>
#include <atomic>
#include "VisualMode.h"

constexpr uint16_t FFT_SIZE = 1024;
constexpr uint8_t BAND_COUNT = 16;
constexpr uint8_t BAND12_COUNT = 12;

// Half-open FFT bin intervals shared by analysis and the display ruler.
constexpr uint16_t rtaBinEdges[BAND_COUNT + 1] = {
    1, 2, 3, 4, 6, 8, 11, 16, 23, 33, 47, 66, 93, 132, 187, 264, 512
};

// Merge only between EQ markers. Bands 1, 4, 8, 12 and 14 retain their
// full-resolution bin ranges in both layouts.
constexpr uint8_t groupedEdges[BAND12_COUNT + 1] = {
    0, 1, 2, 4, 5, 7, 8, 9, 12, 13, 14, 15, 16
};

// Single FFT buffer. The callback owns the write index. The loop can
// discard a partial frame without modifying the index during capture.
enum class FFTFrame : uint32_t { Capturing, Ready, Reset };
extern std::atomic<FFTFrame> fftFrame;
extern double vReal[FFT_SIZE];
extern double vImag[FFT_SIZE];
extern float bands[BAND_COUNT];
extern float smoothedBands[BAND_COUNT];
extern float autoPeak;

void resetSpectrumLevels();
void processFFT();
float get12Band(uint8_t band, float exponent);
