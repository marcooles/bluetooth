# Marocco's BT Audio Receiver

An **ESP32-WROOM** Bluetooth Classic A2DP receiver with a five-band EQ, a stereo peak limiter and **17 display modes** on a 320 × 240 TFT. A PCM5102A DAC receives 44.1 kHz, 16-bit stereo audio over I²S.

[![Preview of the 12 spectrum views, two stereo meters, two oscilloscopes, equalizer and Bluetooth waiting screen](./preview_visualizations.png)](./preview_visualizations.png)

All 12 spectrum views label the same five EQ frequencies at **80 Hz, 250 Hz, 1 kHz, 4 kHz and 10 kHz**. Automatic display scaling leaves playback volume unchanged. The meters show relative levels.

## Wiring

| Component | ESP32 GPIO |
| --- | --- |
| PCM5102A DAC | BCLK 26 · LRCK/WS 25 · DATA 22 |
| ST7789 TFT | MOSI 23 · SCLK 18 · CS 5 · DC 27 · RST 4 |
| EC11 rotary encoder | A 32 · B 33 · Push 21 |
| KEY0 button | 19 |

Connect all grounds together and the TFT backlight to 3.3 V. Pin assignments are in [HardwareConfig.h](./src/HardwareConfig.h) and [platformio.ini](./platformio.ini). PlatformIO configures TFT_eSPI directly.

## Build and connect

The PlatformIO project targets a **4 MB ESP32-WROOM**. The `no_ota.csv` partition layout leaves out the second OTA slot. Repartitioning or erasing flash can clear saved EQ settings.

From the project root, build and upload over USB.

```sh
pio run -e esp32dev
pio run -e esp32dev -t upload
```

After the [startup splash screen](./preview_320x240.png), pair your phone with **Marocco's BT Audio Receiver** and start playback. The display switches from the waiting screen to the selected visualization when it detects audio.

## Controls

| Action | Result |
| --- | --- |
| Turn the EC11 during playback | Browse the 17 modes. |
| Press the EC11 on **Equalizer** with DSP on | Start at 80 Hz. Each press advances one band. Press again at 10 kHz to finish. |
| Turn the EC11 while editing | Adjust the selected band from −12 to +12 dB in 1 dB steps. |
| Press KEY0 | Toggle the EQ and limiter together. DSP off passes PCM through unchanged and exits EQ editing. |

The ESP32 saves all five gains **3 seconds after the last adjustment** and restores them on startup. To verify a save, look for `[EQ NVS] Saved 5 bands` in the serial monitor at 115200 baud.
