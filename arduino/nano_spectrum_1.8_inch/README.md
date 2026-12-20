# 🎵 Arduino TFT Audio Visualizer (12 Modes)

A real-time, 12-mode audio visualizer built for Arduino using a 1.8" ST7735 TFT LCD display (`1.8TFT SPI 128*160 V1.1`) and an electret microphone amplifier (such as the MAX4466). Cycle through 12 distinct visual animations with a short press, or hold the button to enable Auto-Cycle Demo Mode!

## ✨ Features & Visualization Modes

### 🎛️ Controls

* **Short Press (`D2`)**: Cycle manually through all **12 audio visualization modes**.
* **Long Press (`1 second` on `D2`)**: Toggle **Auto-Cycle Demo Mode** (`[A]` appears in the top-right header), automatically switching visuals every 8 seconds.

### 🎨 12 Visualization Modes

1. **Scroll Bars (`1: SCROLL BARS`)**: Classic 16-band scrolling equalizer history with color-coded intensity (Green $\rightarrow$ Yellow $\rightarrow$ Red) and falling white peak-hold caps.
2. **Center Wave (`2: CENTER WAVE`)**: Symmetrical mirrored waveform scrolling horizontally across the center axis, shifting from cyan to magenta on loud peaks.
3. **Pulse Rings (`3: PULSE RINGS`)**: Concentric rings expanding and contracting from the center in sync with audio amplitude.
4. **Peak VU Meter (`4: PEAK VU METER`)**: Horizontal segmented volume unit meter featuring a falling white peak-hold indicator.
5. **Oscilloscope (`5: OSCILLOSCOPE`)**: Real-time raw audio waveform plot sampling directly from the microphone's analog signal.
6. **Starburst (`6: STARBURST`)**: 8-directional radial rays that shoot outward dynamically with sound intensity.
7. **Beat Diamond (`7: BEAT DIAMOND`)**: Concentric geometric diamond shapes that pulse and shift colors on every beat.
8. **Analog VU (`8: ANALOG VU`)**: Retro needle-style analog VU meter complete with a calibrated degree scale and redline zone.
9. **Matrix Rain (`9: MATRIX RAIN`)**: Audio-reactive digital rain columns that accelerate and glow bright white on louder beats.
10. **DNA Helix (`10: DNA HELIX`)**: Twin intertwined sine-wave strands that twist and expand dynamically with volume.
11. **Stereo Towers (`11: STEREO TOWERS`)**: Dual vertical segmented level meters with falling white peak-hold bars.
12. **Heartbeat ECG (`12: HEARTBEAT ECG`)**: Scrolling medical-style pulse trace that spikes sharply on bass hits and beats.

## 🛠️ Hardware Requirements

* **Microcontroller**: Arduino Uno, Nano, Pro Mini, or compatible 5V AVR board
* **Display**: 1.8" 128x160 SPI TFT LCD (`ST7735` driver, `1.8TFT SPI 128*160 V1.1` red PCB)
* **Microphone**: Electret Microphone Amplifier (e.g., **MAX4466** with adjustable gain)
* **Input**: 1x Tactile Push-Button
* **Protection Resistors**: 5x `1 kΩ` resistors (recommended for 5V-to-3.3V SPI logic level protection)
* **Misc**: Breadboard & jumper wires

## 🔌 Wiring & Pinout

### 1. ST7735 1.8" TFT Display (`1.8TFT SPI 128*160 V1.1`)

> **Important:** Wire **VCC to `5V`** so the onboard 3.3V regulator (`U1`) powers the display cleanly without screen flicker. On 5V Arduino boards, place a **1 kΩ resistor** in series on `CS`, `RESET`, `A0`, `SDA`, and `SCK`.

| TFT Pin | Arduino Pin | Notes |
| :--- | :--- | :--- |
| **VCC** | `5V` | Feeds onboard 3.3V regulator (`U1`) |
| **GND** | `GND` | Common ground |
| **CS** | `D10` | Chip Select (`1 kΩ` inline resistor) |
| **RESET** | `D8` | Display Reset (`1 kΩ` inline resistor) |
| **A0** | `D9` | Data / Command (`DC`) — wire to **Digital `D9`**, not Analog `A0` (`1 kΩ` inline resistor) |
| **SDA** | `D11` | Hardware SPI MOSI (`1 kΩ` inline resistor) |
| **SCK** | `D13` | Hardware SPI Clock (`1 kΩ` inline resistor) |
| **LED** | `3.3V` | Backlight power |

*(Leave the 4-pin SD card header on the opposite edge of the display disconnected.)*

### 2. Microphone & Mode Button

| Component Pin | Arduino Pin | Notes |
| :--- | :--- | :--- |
| **MAX4466 VCC** | `3.3V` | *Recommended for cleaner analog reference & 1.65V DC bias* |
| **MAX4466 GND** | `GND` | Common ground |
| **MAX4466 OUT** | `A0` | Analog audio input |
| **Push Button** | `D2` & `GND` | Uses internal pull-up (`INPUT_PULLUP`); no external resistor needed |

## 📚 Required Libraries

Install the following libraries via the **Arduino IDE Library Manager** (`Sketch` $\rightarrow$ `Include Library` $\rightarrow$ `Manage Libraries...`):

1. **Adafruit GFX Library** by Adafruit
2. **Adafruit ST7735 and ST7789 Library** by Adafruit
3. **SPI** (Built-in with Arduino IDE)

## 🚀 Installation & Setup

1. Clone or download this repository and open the `.ino` sketch in the Arduino IDE.
2. Wire the components according to the pinout table above (making sure `VCC` is on `5V` and `A0` is on `D9`).
3. Install the required Adafruit libraries.
4. Select your board and COM port under **Tools**.
5. Click **Upload**.

## ⚙️ Calibration & Troubleshooting

* **Screen Edge Offset (`INITR` Tab Color)**: The 1.8" `128x160` code initializes the display with `tft.initR(INITR_GREENTAB);` and clears a `134x166` window to align the pixels cleanly with the glass edges. If a thin 1–2 pixel border still remains on your specific batch, try changing `INITR_GREENTAB` in `setup()` to `INITR_REDTAB` or `INITR_BLACKTAB`.
* **Microphone Sensitivity**:
  * Use a small screwdriver to adjust the gain potentiometer on the back of the MAX4466 board.
  * If the visualizer triggers on background noise, increase the noise floor threshold (`if (peakToPeak < 20) return 0;`) in `readVolume()`.
  * If bars max out too easily, increase the upper constraint (`constrain(peakToPeak, 0, 450)`) to a higher value (up to `1023`).
* **Oscilloscope Centering**: Mode 5 centers around an analog reading of `340` ($\approx 1.65\text{ V}$ DC bias when powered by $3.3\text{ V}$). If you power the MAX4466 with $5\text{ V}$, change `340` to `512` inside `drawOscilloscope()`.