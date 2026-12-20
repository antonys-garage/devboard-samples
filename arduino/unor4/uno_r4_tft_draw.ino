// 2.4" 8-bit parallel TFT shield (ID 0x9338) + resistive touch on Uno R4 WiFi, no libraries
const int LCD_CS = A3, LCD_RS = A2, LCD_WR = A1, LCD_RD = A0, LCD_RST = A4;
const int DATA[8] = {8, 9, 2, 3, 4, 5, 6, 7};      // D0..D7

const uint16_t BLACK = 0x0000, RED = 0xF800, GREEN = 0x07E0, BLUE = 0x001F;
const uint16_t WHITE = 0xFFFF, YELLOW = 0xFFE0;
const int W = 240, H = 320;

// ---- after one good run, paste the values printed in the Serial Monitor here ----
const bool  USE_SAVED  = false;
const int   SAVED_CAND = 0;
const float SAVED_CAL[6] = {0, 0, 0, 0, 0, 0};

// ================= LCD low level =================
inline void putBus(uint8_t v) { for (int i = 0; i < 8; i++) digitalWrite(DATA[i], (v >> i) & 1); }
inline void wrPulse() { digitalWrite(LCD_WR, LOW); digitalWrite(LCD_WR, HIGH); }

void cmd(uint8_t c) {
  digitalWrite(LCD_CS, LOW); digitalWrite(LCD_RS, LOW);
  putBus(c); wrPulse();
  digitalWrite(LCD_CS, HIGH);
}
void data8(uint8_t d) {
  digitalWrite(LCD_CS, LOW); digitalWrite(LCD_RS, HIGH);
  putBus(d); wrPulse();
  digitalWrite(LCD_CS, HIGH);
}
void cmdData(uint8_t c, const uint8_t *d, uint8_t n) { cmd(c); for (uint8_t i = 0; i < n; i++) data8(d[i]); }
#define CMD(c, ...) { const uint8_t d_[] = {__VA_ARGS__}; cmdData(c, d_, sizeof(d_)); }

void setWindow(int x0, int y0, int x1, int y1) {
  cmd(0x2A); data8(x0 >> 8); data8(x0 & 0xFF); data8(x1 >> 8); data8(x1 & 0xFF);
  cmd(0x2B); data8(y0 >> 8); data8(y0 & 0xFF); data8(y1 >> 8); data8(y1 & 0xFF);
  cmd(0x2C);
}

void fillRect(int x, int y, int w, int h, uint16_t color) {
  if (x < 0) { w += x; x = 0; }
  if (y < 0) { h += y; y = 0; }
  if (x + w > W) w = W - x;
  if (y + h > H) h = H - y;
  if (w <= 0 || h <= 0) return;
  setWindow(x, y, x + w - 1, y + h - 1);
  uint8_t hi = color >> 8, lo = color & 0xFF;
  digitalWrite(LCD_CS, LOW); digitalWrite(LCD_RS, HIGH);
  long n = (long)w * h;
  for (long i = 0; i < n; i++) { putBus(hi); wrPulse(); putBus(lo); wrPulse(); }
  digitalWrite(LCD_CS, HIGH);
}

void lcdInit() {
  digitalWrite(LCD_RST, HIGH); delay(5);
  digitalWrite(LCD_RST, LOW);  delay(20);
  digitalWrite(LCD_RST, HIGH); delay(150);
  cmd(0x01); delay(150);
  CMD(0xCF, 0x00, 0xC1, 0x30);
  CMD(0xED, 0x64, 0x03, 0x12, 0x81);
  CMD(0xE8, 0x85, 0x00, 0x78);
  CMD(0xCB, 0x39, 0x2C, 0x00, 0x34, 0x02);
  CMD(0xF7, 0x20);
  CMD(0xEA, 0x00, 0x00);
  CMD(0xC0, 0x23);
  CMD(0xC1, 0x10);
  CMD(0xC5, 0x3E, 0x28);
  CMD(0xC7, 0x86);
  CMD(0x36, 0x48);                                  // change to 0x40 if red and blue are swapped
  CMD(0x3A, 0x55);
  CMD(0xB1, 0x00, 0x18);
  CMD(0xB6, 0x08, 0x82, 0x27);
  CMD(0xF2, 0x00);
  CMD(0x26, 0x01);
  CMD(0xE0, 0x0F, 0x31, 0x2B, 0x0C, 0x0E, 0x08, 0x4E, 0xF1, 0x37, 0x07, 0x10, 0x03, 0x0E, 0x09, 0x00);
  CMD(0xE1, 0x00, 0x0E, 0x14, 0x03, 0x11, 0x07, 0x31, 0xC1, 0x48, 0x08, 0x0F, 0x0C, 0x31, 0x36, 0x0F);
  cmd(0x11); delay(150);
  cmd(0x29); delay(50);
}

// ================= touch =================
int XP = 8, XM = A2, YP = A3, YM = 9;               // set from CANDS[]
const int MIN_P = 100;                              // pressure threshold

void restoreLcdPins() {
  pinMode(LCD_CS, OUTPUT); digitalWrite(LCD_CS, HIGH);
  pinMode(LCD_WR, OUTPUT); digitalWrite(LCD_WR, HIGH);
  pinMode(LCD_RD, OUTPUT); digitalWrite(LCD_RD, HIGH);
  pinMode(LCD_RS, OUTPUT);
  for (int i = 0; i < 8; i++) pinMode(DATA[i], OUTPUT);
}

void rawRead(int &x, int &y, int &p) {
  pinMode(YP, INPUT); pinMode(YM, INPUT);
  pinMode(XP, OUTPUT); digitalWrite(XP, HIGH);
  pinMode(XM, OUTPUT); digitalWrite(XM, LOW);
  delayMicroseconds(30);
  x = analogRead(YP);
  pinMode(XP, INPUT); pinMode(XM, INPUT);
  pinMode(YP, OUTPUT); digitalWrite(YP, HIGH);
  pinMode(YM, OUTPUT); digitalWrite(YM, LOW);
  delayMicroseconds(30);
  y = analogRead(XM);
  pinMode(XP, OUTPUT); digitalWrite(XP, LOW);
  pinMode(YM, OUTPUT); digitalWrite(YM, HIGH);
  pinMode(XM, INPUT); pinMode(YP, INPUT);
  delayMicroseconds(30);
  int z1 = analogRead(XM), z2 = analogRead(YP);
  p = 1023 - (z2 - z1);
}

bool touchNow(int &x, int &y, int &p) {
  long sx = 0, sy = 0, sp = 0;
  int minx = 1023, maxx = 0, miny = 1023, maxy = 0;
  for (int k = 0; k < 4; k++) {
    int tx, ty, tp;
    rawRead(tx, ty, tp);
    sx += tx; sy += ty; sp += tp;
    if (tx < minx) minx = tx;
    if (tx > maxx) maxx = tx;
    if (ty < miny) miny = ty;
    if (ty > maxy) maxy = ty;
  }
  restoreLcdPins();
  x = sx / 4; y = sy / 4; p = sp / 4;
  return p > MIN_P && (maxx - minx) < 25 && (maxy - miny) < 25 &&
         x > 20 && x < 1003 && y > 20 && y < 1003;
}

struct Cand { int xp, xm, yp, ym; };
const Cand CANDS[] = {
  {8, A2, A3, 9}, {9, A2, A3, 8}, {6, A1, A2, 7}, {7, A1, A2, 6},
  {9, A3, A2, 8}, {8, A3, A2, 9}, {7, A2, A1, 6}
};
const int NC = sizeof(CANDS) / sizeof(CANDS[0]);
int foundCand = 0;

void useCand(int i) {
  XP = CANDS[i].xp; XM = CANDS[i].xm; YP = CANDS[i].yp; YM = CANDS[i].ym;
  foundCand = i;
}

bool findTouchPins() {
  unsigned long t0 = millis(), lastPrint = 0;
  while (millis() - t0 < 30000) {
    bool doPrint = (millis() - lastPrint > 700);
    for (int i = 0; i < NC; i++) {
      useCand(i);
      int x, y, p;
      bool ok = touchNow(x, y, p);
      if (ok) ok = touchNow(x, y, p) && touchNow(x, y, p);
      if (doPrint) {
        Serial.print("candidate "); Serial.print(i);
        Serial.print(": x="); Serial.print(x);
        Serial.print(" y="); Serial.print(y);
        Serial.print(" p="); Serial.println(p);
      }
      if (ok) { Serial.print("FOUND candidate "); Serial.println(i); return true; }
    }
    if (doPrint) { Serial.println("--"); lastPrint = millis(); }
  }
  return false;
}

// ================= calibration (affine, 4 corners) =================
const int M = 20;                                   // cross distance from the edges
float cal[6];                                       // sx = c0*rx + c1*ry + c2 ; sy = c3*rx + c4*ry + c5

void drawCross(int cx, int cy, uint16_t c) {
  fillRect(cx - 10, cy - 1, 21, 3, c);
  fillRect(cx - 1, cy - 10, 3, 21, c);
}

// wait for a touch, ignore the first moments, average the settled readings, wait for lift
bool captureAverage(int &ax, int &ay) {
  int rx, ry, p;
  while (!touchNow(rx, ry, p)) delay(5);
  long sx = 0, sy = 0; int n = 0;
  unsigned long t0 = millis();
  while (millis() - t0 < 500) {
    if (millis() - t0 > 150 && touchNow(rx, ry, p)) { sx += rx; sy += ry; n++; }
    delay(5);
  }
  unsigned long t = millis();                        // wait until lifted
  while (millis() - t < 300) { if (touchNow(rx, ry, p)) t = millis(); delay(5); }
  if (n < 8) return false;
  ax = sx / n; ay = sy / n;
  return true;
}

void solve3(const float *rx, const float *ry, const float *s, float *a, float *b, float *c) {
  float det = rx[0] * (ry[1] - ry[2]) + rx[1] * (ry[2] - ry[0]) + rx[2] * (ry[0] - ry[1]);
  *a = (s[0] * (ry[1] - ry[2]) + s[1] * (ry[2] - ry[0]) + s[2] * (ry[0] - ry[1])) / det;
  *b = (rx[0] * (s[1] - s[2]) + rx[1] * (s[2] - s[0]) + rx[2] * (s[0] - s[1])) / det;
  *c = (rx[0] * (ry[1] * s[2] - ry[2] * s[1]) + rx[1] * (ry[2] * s[0] - ry[0] * s[2]) +
        rx[2] * (ry[0] * s[1] - ry[1] * s[0])) / det;
}

void toScreen(int rx, int ry, int &sx, int &sy) {
  float fx = cal[0] * rx + cal[1] * ry + cal[2];
  float fy = cal[3] * rx + cal[4] * ry + cal[5];
  sx = constrain((int)(fx + 0.5f), 0, W - 1);
  sy = constrain((int)(fy + 0.5f), 0, H - 1);
}

void calibrate() {
  const int tx[4] = {M, W - 1 - M, M, W - 1 - M};          // TL, TR, BL, BR
  const int ty[4] = {M, M, H - 1 - M, H - 1 - M};
  const uint16_t col[4] = {RED, GREEN, BLUE, YELLOW};
  const char *name[4] = {"TOP-LEFT (red)", "TOP-RIGHT (green)", "BOTTOM-LEFT (blue)", "BOTTOM-RIGHT (yellow)"};
  float rx[4], ry[4];

  for (int i = 0; i < 4; i++) {
    bool ok = false;
    while (!ok) {
      fillRect(0, 0, W, H, BLACK);
      drawCross(tx[i], ty[i], col[i]);
      Serial.print("Press and HOLD the stylus on the cross: "); Serial.println(name[i]);
      int ax, ay;
      ok = captureAverage(ax, ay);
      if (ok) { rx[i] = ax; ry[i] = ay; }
      else Serial.println("  Too short, try again and hold a little longer");
    }
    Serial.print("  raw "); Serial.print(rx[i], 0); Serial.print(", "); Serial.println(ry[i], 0);
  }

  float sxT[3] = {(float)tx[0], (float)tx[1], (float)tx[2]};
  float syT[3] = {(float)ty[0], (float)ty[1], (float)ty[2]};
  solve3(rx, ry, sxT, &cal[0], &cal[1], &cal[2]);
  solve3(rx, ry, syT, &cal[3], &cal[4], &cal[5]);

  int bx, by;                                          // check using the 4th corner
  toScreen((int)rx[3], (int)ry[3], bx, by);
  Serial.print("Check, bottom-right should be "); Serial.print(tx[3]); Serial.print(","); Serial.print(ty[3]);
  Serial.print(" and maps to "); Serial.print(bx); Serial.print(","); Serial.println(by);
  Serial.print("Error: "); Serial.print(abs(bx - tx[3])); Serial.print(" px across, ");
  Serial.print(abs(by - ty[3])); Serial.println(" px down");
}

void printSaved() {
  Serial.println("\n// Paste these at the top of the sketch to skip setup next time:");
  Serial.println("const bool  USE_SAVED  = true;");
  Serial.print("const int   SAVED_CAND = "); Serial.print(foundCand); Serial.println(";");
  Serial.print("const float SAVED_CAL[6] = {");
  for (int i = 0; i < 6; i++) { Serial.print(cal[i], 6); if (i < 5) Serial.print(", "); }
  Serial.println("};\n");
}

// ================= main =================
int brush = 5;                      // dot size in pixels (1 to 21, odd numbers look best)

void showBrush() {                  // preview of the current size in the top bar
  fillRect(90, 0, 100, 40, BLACK);
  fillRect(140 - brush / 2, 20 - brush / 2, brush, brush, WHITE);
}

void drawUI() {                     // top button bar
  fillRect(0, 0, W, 40, BLACK);
  fillRect(0, 0, 40, 40, BLUE);     // minus button
  fillRect(10, 18, 20, 4, WHITE);
  fillRect(44, 0, 40, 40, GREEN);   // plus button
  fillRect(54, 18, 20, 4, BLACK);
  fillRect(62, 10, 4, 20, BLACK);
  fillRect(W - 40, 0, 40, 40, RED); // clear button
  showBrush();
}

void setup() {
  Serial.begin(115200);
  unsigned long t0 = millis();
  while (!Serial && millis() - t0 < 3000) {}

  restoreLcdPins();
  pinMode(LCD_RST, OUTPUT);
  lcdInit();

  if (USE_SAVED) {
    useCand(SAVED_CAND);
    for (int i = 0; i < 6; i++) cal[i] = SAVED_CAL[i];
    Serial.println("Using saved touch settings.");
  } else {
    fillRect(0, 0, W, H, BLUE);
    fillRect(70, 110, 100, 100, WHITE);
    Serial.println("Press and HOLD the stylus firmly on the white square...");
    if (!findTouchPins()) {
      Serial.println("No touch pins found.");
      while (true) {}
    }
    lcdInit();
    fillRect(0, 0, W, H, GREEN);
    Serial.println("Touch pins found. Lift the stylus.");
    delay(1500);

    calibrate();
    printSaved();
  }

  fillRect(0, 0, W, H, BLACK);
  drawUI();
  Serial.println("Ready. Draw with the stylus. Touch the red square to clear.");
}

void loop() {
  int rx, ry, p;
  if (touchNow(rx, ry, p)) {
    int sx, sy;
    toScreen(rx, ry, sx, sy);
    if (sy < 40) {                                    // button bar
      if (sx < 40)                  { brush = max(1, brush - 2);  showBrush(); delay(250); }
      else if (sx >= 44 && sx < 84) { brush = min(21, brush + 2); showBrush(); delay(250); }
      else if (sx >= W - 40)        { fillRect(0, 0, W, H, BLACK); drawUI(); }
    } else {
      fillRect(sx - brush / 2, sy - brush / 2, brush, brush, WHITE);
    }
  }
}