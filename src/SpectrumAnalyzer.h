#pragma once

#include <Arduino.h>
#include <atomic>
#include "VisualMode.h"

constexpr uint16_t FFT_SIZE = 1024;
constexpr uint8_t BAND_COUNT = 16;
constexpr uint8_t BAND12_COUNT = 12;

// Single FFT buffer. The callback owns the write index. The loop can
// discard a partial frame without modifying the index during capture.
enum class FFTFrame : uint32_t { Capturing, Ready, Reset };
extern std::atomic<FFTFrame> fftFrame;
extern double vReal[FFT_SIZE];
extern double vImag[FFT_SIZE];
extern float bands[BAND_COUNT];
extern float smoothedBands[BAND_COUNT];
extern float autoPeak;

void calculateRTABands();
void processFFT();
float get12Band(uint8_t band, float exponent);
