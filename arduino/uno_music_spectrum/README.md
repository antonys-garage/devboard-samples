# 🎵 Arduino TFT Audio Visualizer (8 Modes)

A real-time, multi-mode audio visualizer built for Arduino using a 1.44" ST7735 TFT LCD display and an electret microphone amplifier (such as the MAX4466). Cycle through 8 distinct visual animations with the press of a button!

---

## ✨ Features & Visualization Modes

Press the push-button to cycle seamlessly through **8 unique audio visualization modes**:

1. **Scroll Bars (`1: SCROLL BARS`)**: Classic 16-band scrolling equalizer history with color-coded intensity (Green $\rightarrow$ Yellow $\rightarrow$ Red).
2. **Center Wave (`2: CENTER WAVE`)**: Symmetrical mirrored waveform scrolling horizontally across the center axis, shifting from cyan to magenta on loud peaks.
3. **Pulse Rings (`3: PULSE RINGS`)**: Concentric rings expanding and contracting from the center in sync with audio amplitude.
4. **Peak VU Meter (`4: PEAK VU METER`)**: Horizontal segmented volume unit meter featuring a falling white peak-hold indicator.
5. **Oscilloscope (`5: OSCILLOSCOPE`)**: Real-time raw audio waveform plot sampling directly from the microphone's analog signal.
6. **Starburst (`6: STARBURST`)**: 8-directional radial rays that shoot outward dynamically with sound intensity.
7. **Beat Diamond (`7: BEAT DIAMOND`)**: Concentric geometric diamond shapes that pulse and shift colors on every beat.
8. **Analog VU (`8: ANALOG VU`)**: Retro needle-style analog VU meter complete with a calibrated degree scale and redline zone.

---

## 🛠️ Hardware Requirements

* **Microcontroller**: Arduino Uno, Nano, Pro Mini, or compatible ATmega328P board
* **Display**: 1.44" 128x128 SPI TFT LCD (`ST7735` driver, Green Tab variant)
* **Microphone**: Electret Microphone Amplifier (e.g., **MAX4466** with adjustable gain)
* **Input**: 1x Tactile Push-Button
* **Misc**: Breadboard & jumper wires

---

## 🔌 Wiring & Pinout

### 1. ST7735 1.44" TFT Display (SPI)
| TFT Pin | Arduino Pin | Notes |
| :--- | :--- | :--- |
| **VCC** | `5V` or `3.3V` | Check your display module's voltage regulator specs |
| **GND** | `GND` | Common ground |
| **CS** | `D10` | Chip Select |
| **RESET** | `D8` | Display Reset |
| **A0 / DC** | `D9` | Data / Command |
| **SDA / MOSI** | `D11` | Hardware SPI MOSI |
| **SCK** | `D13` | Hardware SPI Clock |
| **LED** | `3.3V` | Backlight power |

### 2. Microphone & Mode Button
| Component Pin | Arduino Pin | Notes |
| :--- | :--- | :--- |
| **MAX4466 VCC** | `3.3V` | *Recommended for cleaner analog reference & 1.65V DC bias* |
| **MAX4466 GND** | `GND` | Common ground |
| **MAX4466 OUT** | `A0` | Analog audio input |
| **Push Button** | `D2` & `GND` | Uses internal pull-up (`INPUT_PULLUP`); no external resistor needed |

---

## 📚 Required Libraries

Install the following libraries via the **Arduino IDE Library Manager** (`Sketch` $\rightarrow$ `Include Library` $\rightarrow$ `Manage Libraries...`):

1. **Adafruit GFX Library** by Adafruit
2. **Adafruit ST7735 and ST7789 Library** by Adafruit
3. **SPI** (Built-in with Arduino IDE)

---

## 🚀 Installation & Setup

1. Clone or download this repository and open the `.ino` sketch in the Arduino IDE.
2. Wire the components according to the pinout table above.
3. Install the required Adafruit libraries.
4. Select your board and COM port under **Tools**.
5. Click **Upload**.

---

## ⚙️ Calibration & Troubleshooting

* **Screen Tab Color**: The code initializes the display with `tft.initR(INITR_144GREENTAB);`. If your screen has visual artifacts, inverted colors, or offset borders, try changing this line in `setup()` to `INITR_BLACKTAB` or `INITR_REDTAB`.
* **Microphone Sensitivity**:
  * Use a small screwdriver to adjust the gain potentiometer on the back of the MAX4466 board.
  * If the visualizer triggers on background noise, increase the noise floor threshold (`if (peakToPeak < 20) return 0;`) in `readVolume()`.
  * If bars max out too easily, increase the upper constraint (`constrain(peakToPeak, 0, 450)`) to a higher value (up to `1023`).
* **Oscilloscope Centering**: Mode 5 centers around an analog reading of `340` ($\approx 1.65\text{V}$ DC offset on a $5\text{V}$ Arduino ADC when powering the mic at $3.3\text{V}$). If you power the MAX4466 from $5\text{V}$, change `340` in `drawOscilloscope()` to `512`.