#include <U8g2lib.h>
#include <Wire.h>

// Native 72x40 constructor for the ER 0.42" OLED
U8G2_SSD1306_72X40_ER_F_HW_I2C u8g2(U8G2_R0, /* reset=*/ U8X8_PIN_NONE);

#define SDA_PIN 5
#define SCL_PIN 6

// Onboard single-color (blue) LED, PWM driven.
// GPIO8 is the reported pin for the non-NeoPixel Aitver/01space variant.
// If it doesn't light up, try GPIO2 instead (some clones swap it).
#define LED_PIN 8

// Eye geometry (base size)
const int EYE_W = 20;
const int EYE_H = 18;
const int CY = 20;
const int BASE_LEFT_X = 14;
const int BASE_RIGHT_X = 38;

enum Expression { NEUTRAL, HAPPY, SAD };

// ---------- LED helpers (single-color PWM) ----------

int ledLevel = 0; // tracks current brightness so ramps can start from "here"

void setLED(int v) {
  v = constrain(v, 0, 255);
  ledLevel = v;
  analogWrite(LED_PIN, v);
  // If your ESP32 core doesn't support analogWrite(), replace the two lines
  // above with the LEDC API instead:
  //   ledcAttach(LED_PIN, 5000, 8);   // once, in setup()
  //   ledcWrite(LED_PIN, v);          // here, instead of analogWrite
}

void ledOff() { setLED(0); }

// smooth ramp from the current level to `to` over `steps`
void ledRamp(int to, int steps, int stepDelay) {
  int from = ledLevel;
  for (int i = 0; i <= steps; i++) {
    setLED(from + (to - from) * i / steps);
    delay(stepDelay);
  }
}

void ledStrobe(int times, int onMs, int offMs) {
  for (int i = 0; i < times; i++) {
    setLED(255); delay(onMs);
    setLED(0);   delay(offMs);
  }
}

void ledHeartbeat(int beats) {
  for (int i = 0; i < beats; i++) {
    ledRamp(255, 4, 8);
    ledRamp(70, 4, 8);
    ledRamp(220, 3, 8);
    ledRamp(0, 6, 15);
    delay(150);
  }
}

void ledFlicker(int frames) {
  randomSeed(millis());
  for (int i = 0; i < frames; i++) {
    setLED(random(0, 256));
    delay(50);
  }
}

// ---------- core eye drawing ----------

void drawEyesRaw(int w, int h, int offsetX, int offsetY, Expression expr) {
  int lx = BASE_LEFT_X + (EYE_W - w) / 2 + offsetX;
  int rx = BASE_RIGHT_X + (EYE_W - w) / 2 + offsetX;
  int cy = CY + offsetY;
  int rxE = max(w / 2, 1);
  int ryE = max(h / 2, 1);

  if (expr == HAPPY) {
    u8g2.drawFilledEllipse(lx + rxE, cy, rxE, ryE, U8G2_DRAW_UPPER_LEFT | U8G2_DRAW_UPPER_RIGHT);
    u8g2.drawFilledEllipse(rx + rxE, cy, rxE, ryE, U8G2_DRAW_UPPER_LEFT | U8G2_DRAW_UPPER_RIGHT);
  } else if (expr == SAD) {
    u8g2.drawFilledEllipse(lx + rxE, cy, rxE, ryE, U8G2_DRAW_LOWER_LEFT | U8G2_DRAW_LOWER_RIGHT);
    u8g2.drawFilledEllipse(rx + rxE, cy, rxE, ryE, U8G2_DRAW_LOWER_LEFT | U8G2_DRAW_LOWER_RIGHT);
  } else {
    int radius = min(4, h / 2);
    u8g2.drawRBox(lx, cy - ryE, w, h, radius);
    u8g2.drawRBox(rx, cy - ryE, w, h, radius);
  }
}

void drawEyes(int w, int h, int offsetX, int offsetY, Expression expr) {
  u8g2.clearBuffer();
  drawEyesRaw(w, h, offsetX, offsetY, expr);
  u8g2.sendBuffer();
}

void drawHeart(int cx, int cy, int size) {
  int r = size / 3;
  u8g2.drawDisc(cx - r, cy - r / 2, r);
  u8g2.drawDisc(cx + r, cy - r / 2, r);
  u8g2.drawTriangle(cx - size / 2, cy - r / 3,
                     cx + size / 2, cy - r / 3,
                     cx, cy + size / 2);
}

void drawX(int cx, int cy, int size) {
  u8g2.drawLine(cx - size, cy - size, cx + size, cy + size);
  u8g2.drawLine(cx - size, cy + size, cx + size, cy - size);
}

// ---------- basic animations ----------

void blink() {
  ledRamp(25, 5, 3); // faint flicker while blinking
  for (int h = EYE_H; h >= 2; h -= 4) { drawEyes(EYE_W, h, 0, 0, NEUTRAL); delay(15); }
  for (int h = 2; h <= EYE_H; h += 4) { drawEyes(EYE_W, h, 0, 0, NEUTRAL); delay(15); }
  ledOff();
}

void lookAround() {
  for (int x = 0; x >= -8; x -= 2) { drawEyes(EYE_W, EYE_H, x, 0, NEUTRAL); delay(40); }
  delay(300);
  for (int x = -8; x <= 8; x += 2) { drawEyes(EYE_W, EYE_H, x, 0, NEUTRAL); delay(40); }
  delay(300);
  for (int x = 8; x >= 0; x -= 2) { drawEyes(EYE_W, EYE_H, x, 0, NEUTRAL); delay(40); }
}

void wink() {
  for (int h = EYE_H; h >= 2; h -= 4) {
    u8g2.clearBuffer();
    drawEyesRaw(EYE_W, EYE_H, 0, 0, NEUTRAL);
    int rx = BASE_RIGHT_X;
    u8g2.setDrawColor(0);
    u8g2.drawBox(rx, CY - EYE_H / 2, EYE_W, EYE_H);
    u8g2.setDrawColor(1);
    int ryE = max(h / 2, 1);
    u8g2.drawRBox(rx, CY - ryE, EYE_W, h, min(4, ryE));
    u8g2.sendBuffer();
    delay(20);
  }
  delay(400);
  drawEyes(EYE_W, EYE_H, 0, 0, NEUTRAL);
}

void showHappy() {
  ledRamp(180, 10, 15); // steady confident glow
  for (int h = EYE_H; h >= 8; h -= 2) { drawEyes(EYE_W, h, 0, 0, HAPPY); delay(30); }
  delay(600);
  for (int h = 8; h <= EYE_H; h += 2) { drawEyes(EYE_W, h, 0, 0, NEUTRAL); delay(30); }
  ledRamp(0, 10, 15);
}

void showLove() {
  for (int size = 4; size <= 16; size += 2) {
    u8g2.clearBuffer();
    drawHeart(BASE_LEFT_X + EYE_W / 2, CY, size);
    drawHeart(BASE_RIGHT_X + EYE_W / 2, CY, size);
    u8g2.sendBuffer();
    delay(40);
  }
  ledHeartbeat(3); // thump-thump pattern
  drawEyes(EYE_W, EYE_H, 0, 0, NEUTRAL);
}

void showSad() {
  ledRamp(35, 10, 15); // low, quiet glow
  for (int y = 0; y <= 4; y++) { drawEyes(EYE_W, EYE_H - 4, 0, y, SAD); delay(50); }
  delay(600);
  drawEyes(EYE_W, EYE_H, 0, 0, NEUTRAL);
  ledRamp(0, 10, 15);
  delay(300);
}

void showCry() {
  int tearY[2] = {26, 30};
  for (int frame = 0; frame < 20; frame++) {
    u8g2.clearBuffer();
    drawEyesRaw(EYE_W, EYE_H - 4, 0, 2, SAD);
    for (int i = 0; i < 2; i++) {
      int tx = (i == 0) ? BASE_LEFT_X + 6 : BASE_RIGHT_X + 6;
      u8g2.drawDisc(tx, tearY[i], 2);
      tearY[i] += 2;
      if (tearY[i] > 40) tearY[i] = 26 + i * 4;
    }
    u8g2.sendBuffer();
    // dim pulse in time with each tear drop cycle
    setLED((frame % 5 == 0) ? 90 : 15);
    delay(80);
  }
  ledOff();
  drawEyes(EYE_W, EYE_H, 0, 0, NEUTRAL);
}

void showAngry() {
  for (int rep = 0; rep < 6; rep++) {
    u8g2.clearBuffer();
    int shake = (rep % 2 == 0) ? -1 : 1;
    drawEyesRaw(EYE_W, EYE_H - 6, shake, 2, NEUTRAL);
    u8g2.drawLine(BASE_LEFT_X, 2, BASE_LEFT_X + EYE_W, 7);
    u8g2.drawLine(BASE_RIGHT_X, 7, BASE_RIGHT_X + EYE_W, 2);
    u8g2.sendBuffer();
    delay(60);
  }
  ledStrobe(5, 40, 40); // hard, fast strobe for aggression
  ledOff();
  drawEyes(EYE_W, EYE_H, 0, 0, NEUTRAL);
}

void showSurprised() {
  setLED(255); // instant flash
  for (int w = EYE_W; w <= EYE_W + 8; w += 2) { drawEyes(w, w, 0, 0, NEUTRAL); delay(30); }
  ledRamp(0, 8, 20); // quick fade out
  delay(300);
  for (int w = EYE_W + 8; w >= EYE_W; w -= 2) { drawEyes(w, w, 0, 0, NEUTRAL); delay(30); }
}

void showDizzy() {
  for (int frame = 0; frame < 30; frame++) {
    u8g2.clearBuffer();
    int wobble = (frame % 6 < 3) ? 1 : -1;
    drawX(BASE_LEFT_X + EYE_W / 2, CY + wobble, 6);
    drawX(BASE_RIGHT_X + EYE_W / 2, CY - wobble, 6);
    u8g2.sendBuffer();
    delay(60);
  }
  ledFlicker(15); // erratic random brightness = disoriented
  ledOff();
  drawEyes(EYE_W, EYE_H, 0, 0, NEUTRAL);
}

void showSleepy() {
  for (int h = EYE_H; h >= 4; h -= 2) { drawEyes(EYE_W, h, 0, 4, NEUTRAL); delay(60); }
  ledRamp(0, 15, 60); // slow fade to off as eyes close
  delay(1000);
  for (int h = 4; h <= EYE_H; h += 2) { drawEyes(EYE_W, h, 0, 0, NEUTRAL); delay(60); }
}

void setup() {
  Wire.begin(SDA_PIN, SCL_PIN);
  u8g2.begin();
  pinMode(LED_PIN, OUTPUT);
  ledOff();
  drawEyes(EYE_W, EYE_H, 0, 0, NEUTRAL);
  delay(1000);
}

void loop() {
  blink();          delay(500);
  lookAround();     delay(400);
  wink();           delay(400);
  showHappy();      delay(400);
  showLove();       delay(400);
  showSad();        delay(400);
  showCry();        delay(400);
  showAngry();      delay(400);
  showSurprised();  delay(400);
  showDizzy();      delay(400);
  showSleepy();     delay(800);
}
