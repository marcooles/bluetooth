#include "AppState.h"

VisualMode visualMode = NEON_DYNAMIC;
UiState uiState = PLAYBACK_MODE;
uint8_t selectedEqBand = 0;
SignalScreenState signalScreenState = SCREEN_WAITING_BT;
std::atomic<bool> btConnected{false};
std::atomic<bool> btConnectionChanged{false};
std::atomic<bool> audioProcessingEnabled{true};
const char* const TEXT_WAITING_BT = "Waiting for BT connection";
