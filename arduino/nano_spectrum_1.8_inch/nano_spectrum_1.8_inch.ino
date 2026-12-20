#include <SPI.h>
#include <Adafruit_GFX.h>
#include <Adafruit_ST7735.h>

#define TFT_CS   10
#define TFT_DC   9
#define TFT_RST  8
#define MIC_PIN  A0
#define BTN_PIN  2

Adafruit_ST7735 tft = Adafruit_ST7735(TFT_CS, TFT_DC, TFT_RST);

const int NUM_MODES = 12;
int mode = 0;

// Button handling (Short press = next mode, Long press 1s = Auto-cycle)
bool lastBtnState = HIGH;
unsigned long btnPressTime = 0;
bool longPressHandled = false;
bool autoCycle = false;
unsigned long lastAutoSwitch = 0;
const unsigned long AUTO_INTERVAL = 8000; // 8 seconds per mode in Auto-cycle

// Shared state (128x160 screen, usable Y: 16..159, center Y: 88)
const int NUM_BARS = 16;
int bars[NUM_BARS] = {0};
int barPeaks[NUM_BARS] = {0};
int prevRadius = 2;
int peakHold = 0;
uint8_t oscY[128];
int prevRayLen = 4;
int prevDia = 4;
float prevAngle = -1.0;

// New mode states
int rainY[NUM_BARS];
float helixPhase = 0.0;
int ecgX = 0;
int prevEcgY = 105;
int towerPeakL = 0, towerPeakR = 0;

void setup() {
  pinMode(BTN_PIN, INPUT_PULLUP);
  // INITR_GREENTAB aligns the 128x160 RAM origin to fill outer edges cleanly
  tft.initR(INITR_GREENTAB);
  tft.setRotation(0);
  resetScreen();
}

void resetScreen() {
  // Clear slightly outside 128x160 to wipe any 1-2px edge offset static
  tft.fillRect(-3, -3, 134, 166, ST77XX_BLACK);

  for (int i = 0; i < NUM_BARS; i++) {
    bars[i] = 0;
    barPeaks[i] = 0;
    rainY[i] = random(18, 150);
  }
  for (int i = 0; i < 128; i++) oscY[i] = 88;

  prevRadius = 2;
  peakHold = 0;
  prevRayLen = 4;
  prevDia = 4;
  prevAngle = -1.0;
  helixPhase = 0.0;
  ecgX = 0;
  prevEcgY = 105;
  towerPeakL = 0;
  towerPeakR = 0;

  // Title bar
  tft.setTextColor(ST77XX_CYAN);
  tft.setTextSize(1);
  tft.setCursor(4, 4);
  if (mode == 0)       tft.print("1: SCROLL BARS");
  else if (mode == 1)  tft.print("2: CENTER WAVE");
  else if (mode == 2)  tft.print("3: PULSE RINGS");
  else if (mode == 3)  tft.print("4: PEAK VU METER");
  else if (mode == 4)  tft.print("5: OSCILLOSCOPE");
  else if (mode == 5)  tft.print("6: STARBURST");
  else if (mode == 6)  tft.print("7: BEAT DIAMOND");
  else if (mode == 7) {
    tft.print("8: ANALOG VU");
    drawVuScale();
  }
  else if (mode == 8)  tft.print("9: MATRIX RAIN");
  else if (mode == 9)  tft.print("10: DNA HELIX");
  else if (mode == 10) tft.print("11: STEREO TOWERS");
  else if (mode == 11) tft.print("12: HEARTBEAT ECG");

  if (autoCycle) {
    tft.setTextColor(ST77XX_YELLOW);
    tft.setCursor(108, 4);
    tft.print("[A]");
  }

  tft.drawFastHLine(0, 15, 128, ST77XX_WHITE);
}

void checkButton() {
  bool reading = digitalRead(BTN_PIN);

  if (reading == LOW && lastBtnState == HIGH) {
    btnPressTime = millis();
    longPressHandled = false;
  }

  // Long press (1000ms) toggles Auto-Cycle Demo Mode
  if (reading == LOW && !longPressHandled && (millis() - btnPressTime > 1000)) {
    longPressHandled = true;
    autoCycle = !autoCycle;
    lastAutoSwitch = millis();
    resetScreen();
  }

  // Short press switches to next mode
  if (reading == HIGH && lastBtnState == LOW && !longPressHandled) {
    if (millis() - btnPressTime > 50) {
      autoCycle = false;
      mode = (mode + 1) % NUM_MODES;
      resetScreen();
    }
  }

  lastBtnState = reading;

  // Handle automatic mode rotation if enabled
  if (autoCycle && (millis() - lastAutoSwitch > AUTO_INTERVAL)) {
    lastAutoSwitch = millis();
    mode = (mode + 1) % NUM_MODES;
    resetScreen();
  }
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

  if (mode == 4) {
    drawOscilloscope();
    return;
  }

  int vol = readVolume();
  if (mode == 0)       drawScrollBars(vol);
  else if (mode == 1)  drawCenterWave(vol);
  else if (mode == 2)  drawPulseRings(vol);
  else if (mode == 3)  drawVuMeter(vol);
  else if (mode == 5)  drawStarburst(vol);
  else if (mode == 6)  drawBeatDiamond(vol);
  else if (mode == 7)  drawAnalogVu(vol);
  else if (mode == 8)  drawMatrixRain(vol);
  else if (mode == 9)  drawDnaHelix(vol);
  else if (mode == 10) drawStereoTowers(vol);
  else if (mode == 11) drawHeartbeatEcg(vol);
}

// --- MODE 0: Scrolling Equalizer Bars + Peak Hold Caps ---
void drawScrollBars(int vol) {
  const int MAX_H = 136;
  const int BASE_Y = 156;
  int newH = map(vol, 0, 450, 0, MAX_H);

  for (int i = 0; i < NUM_BARS - 1; i++) {
    bars[i] = bars[i + 1];
    barPeaks[i] = barPeaks[i + 1];
  }
  bars[NUM_BARS - 1] = newH;
  if (newH > barPeaks[NUM_BARS - 1]) barPeaks[NUM_BARS - 1] = newH;

  for (int i = 0; i < NUM_BARS; i++) {
    if (barPeaks[i] > bars[i] && barPeaks[i] > 2) barPeaks[i] -= 2;
    else barPeaks[i] = bars[i];

    int x = i * 8 + 1;
    int h = bars[i];
    int p = barPeaks[i];
    uint16_t color = ST77XX_GREEN;
    if (h > MAX_H * 0.75)      color = ST77XX_RED;
    else if (h > MAX_H * 0.45) color = ST77XX_YELLOW;

    tft.fillRect(x, BASE_Y - MAX_H, 6, MAX_H - h, ST77XX_BLACK);
    if (h > 0) tft.fillRect(x, BASE_Y - h, 6, h, color);
    if (p > 2) tft.fillRect(x, BASE_Y - p - 2, 6, 2, ST77XX_WHITE);
  }
}

// --- MODE 1: Symmetrical Center Waveform ---
void drawCenterWave(int vol) {
  const int MID_Y = 88;
  const int MAX_HALF = 66;
  int newH = map(vol, 0, 450, 1, MAX_HALF);

  for (int i = 0; i < NUM_BARS - 1; i++) bars[i] = bars[i + 1];
  bars[NUM_BARS - 1] = newH;

  for (int i = 0; i < NUM_BARS; i++) {
    int x = i * 8 + 1;
    int h = bars[i];
    uint16_t color = (h > 46) ? ST77XX_MAGENTA : ST77XX_CYAN;

    tft.fillRect(x, MID_Y - MAX_HALF, 6, MAX_HALF - h, ST77XX_BLACK);
    tft.fillRect(x, MID_Y + h, 6, MAX_HALF - h, ST77XX_BLACK);
    tft.fillRect(x, MID_Y - h, 6, h * 2, color);
  }
}

// --- MODE 2: Pulsing Concentric Rings ---
void drawPulseRings(int vol) {
  int r = map(vol, 0, 450, 4, 58);
  int cx = 64, cy = 88;

  tft.drawCircle(cx, cy, prevRadius, ST77XX_BLACK);
  if (prevRadius > 10) tft.drawCircle(cx, cy, prevRadius - 8, ST77XX_BLACK);

  uint16_t color = ST77XX_CYAN;
  if (r > 42)      color = ST77XX_RED;
  else if (r > 25) color = ST77XX_YELLOW;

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
    tft.fillRect(6 + x, 70, 4, 42, color);
  }

  tft.fillRect(6, 62, 116, 4, ST77XX_BLACK);
  if (peakHold > 2) tft.fillRect(6 + peakHold - 2, 62, 3, 4, ST77XX_WHITE);
}

// --- MODE 4: Live Oscilloscope ---
void drawOscilloscope() {
  for (int x = 0; x < 128; x++) {
    int raw = analogRead(MIC_PIN);
    int y = constrain(88 + (raw - 340) / 2, 18, 156);

    tft.drawPixel(x, oscY[x], ST77XX_BLACK);
    tft.drawPixel(x, y, ST77XX_GREEN);
    oscY[x] = y;
  }
}

// --- MODE 5: Radial Starburst ---
void drawStarburst(int vol) {
  int len = map(vol, 0, 450, 5, 58);
  int cx = 64, cy = 88;

  drawRays(cx, cy, prevRayLen, ST77XX_BLACK);

  uint16_t color = ST77XX_CYAN;
  if (len > 42)      color = ST77XX_MAGENTA;
  else if (len > 25) color = ST77XX_YELLOW;

  drawRays(cx, cy, len, color);
  prevRayLen = len;
}

void drawRays(int cx, int cy, int len, uint16_t color) {
  int diag = (len * 7) / 10;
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
  int d = map(vol, 0, 450, 6, 56);
  int cx = 64, cy = 88;

  drawDiamond(cx, cy, prevDia, ST77XX_BLACK);
  if (prevDia > 12) drawDiamond(cx, cy, prevDia - 10, ST77XX_BLACK);

  uint16_t color = ST77XX_GREEN;
  if (d > 40)      color = ST77XX_RED;
  else if (d > 24) color = ST77XX_ORANGE;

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
  int cx = 64, cy = 146, r = 84;
  for (int deg = -45; deg <= 45; deg += 9) {
    float rad = deg * 0.0174533;
    int x1 = cx + sin(rad) * (r - 6);
    int y1 = cy - cos(rad) * (r - 6);
    int x2 = cx + sin(rad) * r;
    int y2 = cy - cos(rad) * r;
    uint16_t c = (deg >= 18) ? ST77XX_RED : ST77XX_WHITE;
    tft.drawLine(x1, y1, x2, y2, c);
  }
  tft.fillCircle(cx, cy, 4, ST77XX_WHITE);
}

void drawAnalogVu(int vol) {
  int cx = 64, cy = 146, len = 74;
  float deg = map(vol, 0, 450, -45, 45);
  float rad = deg * 0.0174533;

  if (prevAngle != -1.0) {
    tft.drawLine(cx, cy, cx + sin(prevAngle) * len, cy - cos(prevAngle) * len, ST77XX_BLACK);
  }

  uint16_t color = (deg >= 18) ? ST77XX_RED : ST77XX_YELLOW;
  tft.drawLine(cx, cy, cx + sin(rad) * len, cy - cos(rad) * len, color);
  tft.fillCircle(cx, cy, 4, ST77XX_WHITE);
  prevAngle = rad;
}

// --- MODE 8: Audio-Reactive Matrix Rain ---
void drawMatrixRain(int vol) {
  int speed = map(vol, 0, 450, 2, 12);
  for (int i = 0; i < NUM_BARS; i++) {
    int x = i * 8 + 2;
    int y = rainY[i];

    // Erase tail behind drop
    int tailY = y - 24;
    if (tailY >= 18) tft.fillRect(x, tailY, 4, speed + 4, ST77XX_BLACK);

    // Draw glowing green trail and bright white head
    if (y >= 18 && y < 154) {
      tft.fillRect(x, y, 4, 4, (vol > 220) ? ST77XX_WHITE : ST77XX_GREEN);
      if (y - 6 >= 18) tft.fillRect(x, y - 6, 4, 6, ST77XX_GREEN);
    }

    rainY[i] += speed;
    if (rainY[i] > 180) {
      tft.fillRect(x, 140, 4, 20, ST77XX_BLACK);
      rainY[i] = random(18, 40);
    }
  }
}

// --- MODE 9: Twin DNA Helix Wave ---
void drawDnaHelix(int vol) {
  int amp = map(vol, 0, 450, 8, 56);
  const int MID_Y = 88;
  helixPhase += 0.25 + (vol / 900.0);

  for (int x = 4; x < 124; x += 6) {
    // Clear vertical column slice
    tft.fillRect(x - 1, 24, 5, 128, ST77XX_BLACK);

    float angle = (x * 0.06) + helixPhase;
    int y1 = MID_Y + sin(angle) * amp;
    int y2 = MID_Y - sin(angle) * amp;

    // Connecting rung every second node
    if ((x / 6) % 2 == 0) {
      tft.drawFastVLine(x + 1, min(y1, y2), abs(y1 - y2), 0x39E7); // Dim gray rung
    }
    tft.fillCircle(x + 1, y1, 2, ST77XX_CYAN);
    tft.fillCircle(x + 1, y2, 2, ST77XX_MAGENTA);
  }
}

// --- MODE 10: Dual Vertical Stereo Towers ---
void drawStereoTowers(int vol) {
  const int BASE_Y = 152;
  const int MAX_H = 128;
  int levelL = map(vol, 0, 450, 0, MAX_H);
  // Right channel adds subtle dynamic offset so towers dance independently
  int levelR = constrain(levelL + random(-14, 15), 0, MAX_H);

  if (levelL > towerPeakL) towerPeakL = levelL;
  else if (towerPeakL > 2) towerPeakL -= 2;

  if (levelR > towerPeakR) towerPeakR = levelR;
  else if (towerPeakR > 2) towerPeakR -= 2;

  for (int y = 0; y < MAX_H; y += 6) {
    uint16_t zoneColor = ST77XX_GREEN;
    if (y > MAX_H * 0.75)      zoneColor = ST77XX_RED;
    else if (y > MAX_H * 0.45) zoneColor = ST77XX_YELLOW;

    tft.fillRect(22, BASE_Y - y - 4, 34, 4, (y < levelL) ? zoneColor : ST77XX_BLACK);
    tft.fillRect(72, BASE_Y - y - 4, 34, 4, (y < levelR) ? zoneColor : ST77XX_BLACK);
  }

  // Peak hold bars
  if (towerPeakL > 4) tft.fillRect(22, BASE_Y - towerPeakL - 3, 34, 2, ST77XX_WHITE);
  if (towerPeakR > 4) tft.fillRect(72, BASE_Y - towerPeakR - 3, 34, 2, ST77XX_WHITE);
}

// --- MODE 11: Scrolling Heartbeat / ECG Pulse ---
void drawHeartbeatEcg(int vol) {
  const int BASE_Y = 105;
  int spike = map(vol, 0, 450, 0, 75);
  int nextX = (ecgX + 3) % 126;

  // Clear ahead of cursor
  tft.fillRect(nextX, 20, 8, 136, ST77XX_BLACK);

  // Create sharp upward R-wave spike when volume jumps, followed by slight downward S-dip
  int newY = BASE_Y;
  if (spike > 18) {
    newY = (ecgX % 6 == 0) ? (BASE_Y - spike) : (BASE_Y + spike / 4);
  }
  newY = constrain(newY, 22, 152);

  if (nextX > ecgX) {
    tft.drawLine(ecgX, prevEcgY, nextX, newY, (spike > 45) ? ST77XX_RED : ST77XX_GREEN);
  }
  ecgX = nextX;
  prevEcgY = newY;
}