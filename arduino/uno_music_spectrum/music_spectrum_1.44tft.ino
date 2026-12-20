#include <SPI.h>
#include <Adafruit_GFX.h>
#include <Adafruit_ST7735.h>

#define TFT_CS   10
#define TFT_DC   9
#define TFT_RST  8
#define MIC_PIN  A0
#define BTN_PIN  2

Adafruit_ST7735 tft = Adafruit_ST7735(TFT_CS, TFT_DC, TFT_RST);

const int NUM_MODES = 8;
int mode = 0;

// Button debounce
bool lastBtnState = HIGH;
unsigned long lastDebounce = 0;

// Shared state
const int NUM_BARS = 16;
int bars[NUM_BARS] = {0};
int prevRadius = 2;
int peakHold = 0;
uint8_t oscY[128];
int prevRayLen = 4;
int prevDia = 4;
float prevAngle = -1.0;

void setup() {
  pinMode(BTN_PIN, INPUT_PULLUP);
  tft.initR(INITR_144GREENTAB);   // 1.44" 128x128
  tft.setRotation(0);
  for (int i = 0; i < 128; i++) oscY[i] = 72;
  resetScreen();
}

void resetScreen() {
  tft.fillScreen(ST77XX_BLACK);
  for (int i = 0; i < NUM_BARS; i++) bars[i] = 0;
  for (int i = 0; i < 128; i++) oscY[i] = 72;
  prevRadius = 2;
  peakHold = 0;
  prevRayLen = 4;
  prevDia = 4;
  prevAngle = -1.0;

  // Title bar
  tft.setTextColor(ST77XX_CYAN);
  tft.setTextSize(1);
  tft.setCursor(4, 4);
  if (mode == 0)      tft.print("1: SCROLL BARS");
  else if (mode == 1) tft.print("2: CENTER WAVE");
  else if (mode == 2) tft.print("3: PULSE RINGS");
  else if (mode == 3) tft.print("4: PEAK VU METER");
  else if (mode == 4) tft.print("5: OSCILLOSCOPE");
  else if (mode == 5) tft.print("6: STARBURST");
  else if (mode == 6) tft.print("7: BEAT DIAMOND");
  else if (mode == 7) {
    tft.print("8: ANALOG VU");
    drawVuScale();
  }

  tft.drawFastHLine(0, 15, 128, ST77XX_WHITE);
}

void checkButton() {
  bool reading = digitalRead(BTN_PIN);
  if (reading == LOW && lastBtnState == HIGH && (millis() - lastDebounce > 250)) {
    lastDebounce = millis();
    mode = (mode + 1) % NUM_MODES;
    resetScreen();
  }
  lastBtnState = reading;
}

int readVolume() {
  unsigned long startMillis = millis();
  unsigned int signalMax = 0;
  unsigned int signalMin = 1024;

  while (millis() - startMillis < 25) {
    unsigned int sample = analogRead(MIC_PIN);
    if (sample < 1024) {
      if (sample > signalMax) signalMax = sample;
      if (sample < signalMin) signalMin = sample;
    }
  }

  int peakToPeak = signalMax - signalMin;
  if (peakToPeak < 20) return 0;
  return constrain(peakToPeak, 0, 450);
}

void loop() {
  checkButton();

  // Oscilloscope samples raw audio directly
  if (mode == 4) {
    drawOscilloscope();
    return;
  }

  int vol = readVolume();
  if (mode == 0)      drawScrollBars(vol);
  else if (mode == 1) drawCenterWave(vol);
  else if (mode == 2) drawPulseRings(vol);
  else if (mode == 3) drawVuMeter(vol);
  else if (mode == 5) drawStarburst(vol);
  else if (mode == 6) drawBeatDiamond(vol);
  else if (mode == 7) drawAnalogVu(vol);
}

// --- MODE 0: Scrolling Equalizer Bars ---
void drawScrollBars(int vol) {
  const int MAX_H = 105;
  const int BASE_Y = 124;
  int newH = map(vol, 0, 450, 0, MAX_H);

  for (int i = 0; i < NUM_BARS - 1; i++) bars[i] = bars[i + 1];
  bars[NUM_BARS - 1] = newH;

  for (int i = 0; i < NUM_BARS; i++) {
    int x = i * 8 + 1;
    int h = bars[i];
    uint16_t color = ST77XX_GREEN;
    if (h > MAX_H * 0.75)      color = ST77XX_RED;
    else if (h > MAX_H * 0.45) color = ST77XX_YELLOW;

    tft.fillRect(x, BASE_Y - MAX_H, 6, MAX_H - h, ST77XX_BLACK);
    if (h > 0) tft.fillRect(x, BASE_Y - h, 6, h, color);
  }
}

// --- MODE 1: Symmetrical Center Waveform ---
void drawCenterWave(int vol) {
  const int MID_Y = 72;
  const int MAX_HALF = 50;
  int newH = map(vol, 0, 450, 1, MAX_HALF);

  for (int i = 0; i < NUM_BARS - 1; i++) bars[i] = bars[i + 1];
  bars[NUM_BARS - 1] = newH;

  for (int i = 0; i < NUM_BARS; i++) {
    int x = i * 8 + 1;
    int h = bars[i];
    uint16_t color = (h > 35) ? ST77XX_MAGENTA : ST77XX_CYAN;

    tft.fillRect(x, MID_Y - MAX_HALF, 6, MAX_HALF - h, ST77XX_BLACK);
    tft.fillRect(x, MID_Y + h, 6, MAX_HALF - h, ST77XX_BLACK);
    tft.fillRect(x, MID_Y - h, 6, h * 2, color);
  }
}

// --- MODE 2: Pulsing Concentric Rings ---
void drawPulseRings(int vol) {
  int r = map(vol, 0, 450, 4, 52);
  int cx = 64, cy = 72;

  tft.drawCircle(cx, cy, prevRadius, ST77XX_BLACK);
  if (prevRadius > 10) tft.drawCircle(cx, cy, prevRadius - 8, ST77XX_BLACK);

  uint16_t color = ST77XX_CYAN;
  if (r > 38)      color = ST77XX_RED;
  else if (r > 22) color = ST77XX_YELLOW;

  tft.drawCircle(cx, cy, r, color);
  if (r > 10) tft.drawCircle(cx, cy, r - 8, ST77XX_BLUE);
  prevRadius = r;
}

// --- MODE 3: Horizontal Segmented VU Meter ---
void drawVuMeter(int vol) {
  int level = map(vol, 0, 450, 0, 116);
  if (level > peakHold) peakHold = level;
  else if (peakHold > 0) peakHold -= 3;

  for (int x = 0; x < 116; x += 6) {
    uint16_t color = ST77XX_BLACK;
    if (x < level) {
      if (x > 85)      color = ST77XX_RED;
      else if (x > 50) color = ST77XX_YELLOW;
      else             color = ST77XX_GREEN;
    }
    tft.fillRect(6 + x, 54, 4, 36, color);
  }

  tft.fillRect(6, 46, 116, 4, ST77XX_BLACK);
  if (peakHold > 2) tft.fillRect(6 + peakHold - 2, 46, 3, 4, ST77XX_WHITE);
}

// --- MODE 4: Live Oscilloscope ---
void drawOscilloscope() {
  for (int x = 0; x < 128; x++) {
    int raw = analogRead(MIC_PIN);
    // Center around 340 (approx 1.65V DC bias on 3.3V MAX4466)
    int y = constrain(72 + (raw - 340) / 3, 20, 124);

    tft.drawPixel(x, oscY[x], ST77XX_BLACK); // Erase old point
    tft.drawPixel(x, y, ST77XX_GREEN);       // Draw new point
    oscY[x] = y;
  }
}

// --- MODE 5: Radial Starburst ---
void drawStarburst(int vol) {
  int len = map(vol, 0, 450, 5, 52);
  int cx = 64, cy = 72;

  // Erase previous 8 rays
  drawRays(cx, cy, prevRayLen, ST77XX_BLACK);

  uint16_t color = ST77XX_CYAN;
  if (len > 38)      color = ST77XX_MAGENTA;
  else if (len > 22) color = ST77XX_YELLOW;

  drawRays(cx, cy, len, color);
  prevRayLen = len;
}

void drawRays(int cx, int cy, int len, uint16_t color) {
  int diag = (len * 7) / 10; // ~len * 0.707
  tft.drawLine(cx, cy, cx, cy - len, color);
  tft.drawLine(cx, cy, cx, cy + len, color);
  tft.drawLine(cx, cy, cx - len, cy, color);
  tft.drawLine(cx, cy, cx + len, cy, color);
  tft.drawLine(cx, cy, cx - diag, cy - diag, color);
  tft.drawLine(cx, cy, cx + diag, cy - diag, color);
  tft.drawLine(cx, cy, cx - diag, cy + diag, color);
  tft.drawLine(cx, cy, cx + diag, cy + diag, color);
}

// --- MODE 6: Beat Diamond ---
void drawBeatDiamond(int vol) {
  int d = map(vol, 0, 450, 6, 50);
  int cx = 64, cy = 72;

  drawDiamond(cx, cy, prevDia, ST77XX_BLACK);
  if (prevDia > 12) drawDiamond(cx, cy, prevDia - 10, ST77XX_BLACK);

  uint16_t color = ST77XX_GREEN;
  if (d > 36)      color = ST77XX_RED;
  else if (d > 22) color = ST77XX_ORANGE;

  drawDiamond(cx, cy, d, color);
  if (d > 12) drawDiamond(cx, cy, d - 10, ST77XX_WHITE);
  prevDia = d;
}

void drawDiamond(int cx, int cy, int d, uint16_t color) {
  tft.drawLine(cx, cy - d, cx + d, cy, color);
  tft.drawLine(cx + d, cy, cx, cy + d, color);
  tft.drawLine(cx, cy + d, cx - d, cy, color);
  tft.drawLine(cx - d, cy, cx, cy - d, color);
}

// --- MODE 7: Classic Analog VU Needle ---
void drawVuScale() {
  int cx = 64, cy = 118, r = 75;
  for (int deg = -50; deg <= 50; deg += 10) {
    float rad = deg * 0.0174533;
    int x1 = cx + sin(rad) * (r - 6);
    int y1 = cy - cos(rad) * (r - 6);
    int x2 = cx + sin(rad) * r;
    int y2 = cy - cos(rad) * r;
    uint16_t c = (deg >= 20) ? ST77XX_RED : ST77XX_WHITE;
    tft.drawLine(x1, y1, x2, y2, c);
  }
  tft.fillCircle(cx, cy, 4, ST77XX_WHITE);
}

void drawAnalogVu(int vol) {
  int cx = 64, cy = 118, len = 66;
  float deg = map(vol, 0, 450, -50, 50);
  float rad = deg * 0.0174533;

  // Erase old needle
  if (prevAngle != -1.0) {
    tft.drawLine(cx, cy, cx + sin(prevAngle) * len, cy - cos(prevAngle) * len, ST77XX_BLACK);
  }

  // Draw new needle
  uint16_t color = (deg >= 20) ? ST77XX_RED : ST77XX_YELLOW;
  tft.drawLine(cx, cy, cx + sin(rad) * len, cy - cos(rad) * len, color);
  tft.fillCircle(cx, cy, 4, ST77XX_WHITE);
  prevAngle = rad;
}