#pragma once
#include <Arduino.h>
#include <atomic>
#include "VisualMode.h"

enum UiState { PLAYBACK_MODE, EQ_EDIT_MODE };
enum SignalScreenState { SCREEN_WAITING_BT, SCREEN_RUNNING };

extern VisualMode visualMode;
extern UiState uiState;
extern uint8_t selectedEqBand;
extern SignalScreenState signalScreenState;
extern std::atomic<bool> btConnected;
extern std::atomic<bool> btConnectionChanged;
extern std::atomic<bool> audioProcessingEnabled;

extern const char* const TEXT_WAITING_BT;
