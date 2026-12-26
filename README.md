# Marocco's BT Audio Receiver

Play music from your phone through powered speakers or a stereo system, even if they don't have Bluetooth. The receiver lets you adjust the sound with a five-band equalizer and watch the music move across a color screen.

## Start listening

1. Connect the receiver's left and right audio outputs to **AUX** or **LINE IN** on your powered speakers or amplifier. Passive speakers need a separate amplifier.
2. Power on the receiver. The [startup screen](./preview_320x240.png) shows **Waiting for BT connection** until a device connects.
3. The first time, open your phone's Bluetooth settings and select **Marocco's BT Audio Receiver**. On later starts, the receiver tries to reconnect to the last connected device. If it doesn't connect automatically, select the receiver manually.
4. Once connected, the selected view appears. Play a song on your phone to see it respond. When you pause, the view stays on screen and the meters return to zero. You can still change views or adjust the equalizer.

## Using the controls

| To do this | Use this control |
| --- | --- |
| Change the display | Turn the knob while connected to browse **14 modes**. Use your phone or amplifier for volume. |
| Adjust the sound | Select **Equalizer** with sound processing (DSP) on. Press the knob to select the first band, then turn it to boost or cut that band. |
| Move to the next band | Press the knob again. One more press after the last band finishes editing. |
| Compare with the original sound | Press **KEY0** to switch the equalizer and peak limiter off together. This also ends editing. Press again to switch them back on. |

For more bass, try raising **80 Hz** by **2 dB**. The other bands adjust warmth (250 Hz), midrange (1 kHz), clarity (4 kHz) and treble (10 kHz). Hertz (Hz) measure frequency, and 1 kHz equals 1,000 Hz. Decibels (dB) measure how much you boost or cut each band, from −12 to +12 in 1 dB steps.

The receiver saves your settings **3 seconds after the last adjustment** and restores them on startup.

## How it works

[![Music travels from the phone over Bluetooth to the ESP32, then over I²S to the PCM5102A converter and out to powered speakers. The ESP32 also drives the display.](./receiver-block-diagram.png)](./receiver-block-diagram.svg)

1. **Bluetooth (BT)** carries stereo music from your phone. The receiver uses **A2DP**, the Bluetooth Classic standard for streaming audio.
2. **ESP32** is the chip that receives the music and processes it digitally. This is called **digital signal processing (DSP)**. The **equalizer (EQ)** changes the balance between bass, midrange and treble. The **peak limiter** briefly lowers both stereo channels together when a loud peak could cause distortion.
3. **I²S** is the wired connection inside the receiver that carries digital stereo audio to the **PCM5102A**. This chip is a **digital-to-analog converter (DAC)**. It turns the digital audio into the electrical signal your speakers or amplifier accept through their line input.

## What the display shows

The receiver starts in **Rainbow LED**. A white marker tracks each column’s peak and falls as the sound fades. The screen follows the same audio sent to the DAC. The 10 spectrum views show which frequencies are strongest, the Dual Gauge meter shows left and right levels, and the two oscilloscopes trace the sound waves over time. The 14th view is the equalizer. The graphs scale automatically without changing playback volume.

Every spectrum column uses the same gain. If the studio boosted the bass or you raise it with the equalizer, the bass bars reflect that change. The columns share one automatic scale, so they show the balance within a track rather than absolute loudness across tracks.

Frequencies increase from left to right. Each column shows a range of frequencies. The number below it gives a representative frequency in Hz, so **1.7k** means **1,700 Hz**. The five numbers in cyan match the equalizer controls. Views with 12 columns combine some of the ranges shown separately in the 16-column views.

[![All 14 display modes including 10 spectrum views, Dual Gauge, two oscilloscopes and the equalizer](./preview_visualizations.png)](./preview_visualizations.png)

## For builders

### Software modules

[![Receiver software showing how controls change audio processing and how output samples drive the display](./software-modules.svg)](./software-modules.svg)

[main.cpp](./src/main.cpp) starts the receiver and runs the control and display loop. [AppState](./src/AppState.h) holds the connection status, selected view and processing settings.

- **Controls** — [InputManager](./src/InputManager.cpp) turns knob movements and button presses into events. [AppController](./src/AppController.cpp) changes the view or asks [Equalizer](./src/Equalizer.cpp) to update the filters and save the gains.
- **Playback** — [BluetoothManager](./src/BluetoothManager.cpp) registers a callback that receives decoded stereo samples (PCM). [AudioEngine](./src/AudioEngine.cpp) processes those samples and sends them to the DAC over I²S.
- **Display** — [DisplayManager](./src/DisplayManager.cpp) uses stereo peaks for Dual Gauge and waveform samples for the scopes. For spectrum views, [SpectrumAnalyzer](./src/SpectrumAnalyzer.cpp) measures the frequencies and [SpectrumDisplay](./src/SpectrumDisplay.cpp) draws the columns. Playback continues while the screen refreshes.

### Wiring

| Component | ESP32 GPIO |
| --- | --- |
| PCM5102A DAC | BCLK 26 · LRCK/WS 25 · DATA 22 |
| ST7789 TFT | MOSI 23 · SCLK 18 · CS 5 · DC 27 · RST 4 |
| EC11 rotary encoder | A 32 · B 33 · Push 21 |
| KEY0 button | 19 |

Connect all grounds together and the TFT backlight to 3.3 V. Pin assignments are in [HardwareConfig.h](./src/HardwareConfig.h) and [platformio.ini](./platformio.ini). PlatformIO configures TFT_eSPI directly.

### Spectrum analysis

The analyzer averages the left and right output samples and uses a 2,048-point fast Fourier transform (FFT) with a Hamming window. At 44.1 kHz, each window spans 46.4 ms and the FFT bins are 21.53 Hz apart. Windows overlap by 50%, so a new analysis can start every 23.2 ms. If rendering falls behind, the receiver skips a display update and keeps collecting continuous audio.

The analyzer sums the power in each band and maps it onto a shared 42 dB range before applying each view’s response curve. Neighboring columns can still respond to a tone near a band boundary. The 130 Hz column covers FFT bins 5 through 7, centered around 129 Hz.

### Build and upload

The PlatformIO project targets a **4 MB ESP32-WROOM**. The `no_ota.csv` partition layout leaves out the second OTA slot. Repartitioning or erasing flash can clear saved EQ settings.

From the project root, build and upload over USB.

```sh
pio run -e esp32dev
pio run -e esp32dev -t upload
```

The ESP32-WROOM sends 44.1 kHz, 16-bit stereo audio to the DAC and drives a 320 × 240 TFT color display. The EC11 is the push-button knob. To verify an EQ save, look for `[EQ NVS] Saved 5 bands` in the serial monitor at 115200 baud.
