#include <Arduino.h>
#include <BluetoothA2DPSink.h>
#include "BluetoothManager.h"
#include "AudioEngine.h"
#include "AppState.h"

BluetoothA2DPSink a2dpSink(i2s);
void btConnectionStateChanged(
    esp_a2d_connection_state_t state,
    void*
)
{
    if (state == ESP_A2D_CONNECTION_STATE_CONNECTING)
    {
        Serial.printf("[BT %lu ms] Connecting\n", millis());
    }
    else if (state == ESP_A2D_CONNECTION_STATE_CONNECTED)
    {
        Serial.printf("[BT %lu ms] Connected\n", millis());
        btConnected = true;
        btConnectionChanged = true;
    }
    else if (state == ESP_A2D_CONNECTION_STATE_DISCONNECTED)
    {
        btConnected = false;
        btConnectionChanged = true;
    }
}
void beginBluetooth()
{
    a2dpSink.set_on_connection_state_changed(btConnectionStateChanged);
    a2dpSink.set_stream_reader(audioCallback,false);
    // Let A2DP remember the last source and limit retries so others can pair.
    a2dpSink.set_auto_reconnect(true, 3);
    a2dpSink.set_reconnect_delay(0);
    Serial.printf("[BT %lu ms] Starting A2DP\n", millis());
    a2dpSink.start("Marocco's BT Audio Receiver");
    Serial.println("Bluetooth A2DP + DSP EQ started");
    Serial.println("Waiting for BT audio...");
}
