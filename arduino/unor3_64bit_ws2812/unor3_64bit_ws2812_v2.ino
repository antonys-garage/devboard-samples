#include <Adafruit_NeoPixel.h>

#define DATA_PIN   6
#define SERPENTINE false   // set true if the picture looks scrambled row by row
#define BRIGHTNESS 40      // 0-255, keep low on USB power

Adafruit_NeoPixel strip(64, DATA_PIN, NEO_GRB + NEO_KHZ800);

const unsigned long MODE_TIME = 10000;  // ms per mode when auto-cycling
unsigned long modeStart = 0;
unsigned long tick = 0;
byte mode = 0;
bool autoCycle = true;
int rotation = 0;          // 0, 90, 180, 270 (clockwise)

// Distance from centre and angle of every pixel, computed once in setup()
float R[64];
float A[64];

// ---------- helpers ----------
uint32_t wheel(uint8_t p) {
  p = 255 - p;
  if (p < 85)  return strip.Color(255 - p * 3, 0, p * 3);
  if (p < 170) { p -= 85;  return strip.Color(0, p * 3, 255 - p * 3); }
  p -= 170;
  return strip.Color(p * 3, 255 - p * 3, 0);
}

// Scale a colour's brightness, s = 0..255
uint32_t scaleColor(uint32_t c, uint8_t s) {
  uint8_t r = (c >> 16) & 255, g = (c >> 8) & 255, b = c & 255;
  return strip.Color(((uint16_t)r * s) >> 8, ((uint16_t)g * s) >> 8, ((uint16_t)b * s) >> 8);
}

int pixelIndex(int x, int y) {
  if (SERPENTINE && (y % 2)) return y * 8 + (7 - x);
  return y * 8 + x;
}

// Draw in logical 8x8 coordinates; mapped to the panel by rotation
void setPx(int lx, int ly, uint32_t c) {
  if (lx < 0 || ly < 0 || lx >= 8 || ly >= 8) return;
  int x, y;
  switch (rotation) {
    case 0:   x = lx;      y = ly;      break;
    case 90:  x = 7 - ly;  y = lx;      break;
    case 180: x = 7 - lx;  y = 7 - ly;  break;
    default:  x = ly;      y = 7 - lx;  break;  // 270
  }
  strip.setPixelColor(pixelIndex(x, y), c);
}

// ---------- 1. Pinwheel (your version) ----------
void pinwheel() {
  float a = tick * 0.35;
  bool swirl = (tick / 40) % 2;
  for (int i = 0; i < 64; i++) {
    float t = A[i] - a - (swirl ? R[i] * 0.35 : 0);
    if (cos(4 * t) > 0.15)
      setPx(i % 8, i / 8, wheel((int)(R[i] * 22) + tick * 4));
  }
}

// ---------- 2. Rainbow sweep ----------
void rainbowSweep() {
  for (int i = 0; i < 64; i++)
    setPx(i % 8, i / 8, wheel((int)((A[i] + PI) * 40.7) + tick * 5));
}

// ---------- 3. Spiral ----------
void spiral() {
  float a = tick * 0.25;
  for (int i = 0; i < 64; i++) {
    float v = sin(3 * A[i] - R[i] * 1.5 + a);
    if (v > 0.1) setPx(i % 8, i / 8, wheel((int)(R[i] * 30) + tick * 3));
  }
}

// ---------- 4. Ripple ----------
void ripple() {
  for (int i = 0; i < 64; i++) {
    float v = sin(R[i] * 1.8 - tick * 0.45);
    uint8_t s = (uint8_t)((v + 1.0) * 127);
    setPx(i % 8, i / 8, scaleColor(wheel((int)(R[i] * 10) + tick * 2), s));
  }
}

// ---------- 5. Radar ----------
void radar() {
  float a = tick * 0.2;
  for (int i = 0; i < 64; i++) {
    float d = fmod(a - A[i], TWO_PI);
    if (d < 0) d += TWO_PI;
    int b = 255 - (int)(d * 60);
    if (b > 0) setPx(i % 8, i / 8, scaleColor(strip.Color(0, 255, 60), b));
  }
}

// ---------- 6. Pookalam (rangoli flower) ----------
void pookalam() {
  float a = tick * 0.08;
  for (int i = 0; i < 64; i++) {
    float rho = 1.2 + 3.1 * fabs(cos(2 * (A[i] - a)));     // 4 petals
    if (R[i] < 1.1)
      setPx(i % 8, i / 8, strip.Color(255, 180, 0));        // gold centre
    else if (R[i] <= rho)
      setPx(i % 8, i / 8, wheel((int)((A[i] + PI) * 40) + tick * 3));
  }
}

// ---------- 7. Plasma ----------
void plasma() {
  float a = tick * 0.15;
  for (int i = 0; i < 64; i++) {
    int x = i % 8, y = i / 8;
    float v = sin(x * 0.9 + a) + sin(y * 0.8 + a * 1.3)
            + sin((x + y) * 0.6 + a * 0.7) + sin(R[i] * 1.2 - a);   // -4..4
    setPx(x, y, wheel((int)((v + 4) * 32) + tick));
  }
}

// ---------- 8. Polar checker (tunnel) ----------
void polarChecker() {
  for (int i = 0; i < 64; i++) {
    int sector = (int)((A[i] + PI + tick * 0.08) * 1.2732);   // 8 sectors
    int ring   = (int)(R[i] * 0.9 + tick * 0.12);
    if (((sector + ring) % 2) == 0)
      setPx(i % 8, i / 8, wheel(ring * 50 + tick * 3));
  }
}

// ---------- 9. Counter-rotating rings ----------
void counterRotate() {
  float a = tick * 0.3;
  for (int i = 0; i < 64; i++) {
    int x = i % 8, y = i / 8;
    if (R[i] < 2.3) {
      if (cos(6 * (A[i] - a)) > 0.2) setPx(x, y, wheel((int)(R[i] * 30) + tick * 4));
    } else {
      if (cos(8 * (A[i] + a)) > 0.2) setPx(x, y, wheel((int)(R[i] * 20) + tick * 4 + 128));
    }
  }
}

// ---------- 10. Pulse disc ----------
void pulseDisc() {
  float s = (sin(tick * 0.12) + 1.0) / 2.0;
  float rad = 1.0 + 3.6 * s;
  for (int i = 0; i < 64; i++)
    if (R[i] < rad) {
      uint8_t b = 255 - (uint8_t)(R[i] / rad * 100);
      setPx(i % 8, i / 8, scaleColor(wheel((int)(R[i] * 35) + tick * 3), b));
    }
}

// ---------- mode table ----------
typedef void (*Mode)();
const Mode modes[] = {
  pinwheel, rainbowSweep, spiral, ripple, radar,
  pookalam, plasma, polarChecker, counterRotate, pulseDisc
};
const byte NUM_MODES = sizeof(modes) / sizeof(modes[0]);

void nextMode() {
  mode = (mode + 1) % NUM_MODES;
  modeStart = millis();
  tick = 0;
  Serial.print(F("Mode "));
  Serial.println(mode + 1);
}

// ---------- main ----------
void setup() {
  Serial.begin(9600);
  pinMode(LED_BUILTIN, OUTPUT);
  strip.begin();
  strip.setBrightness(BRIGHTNESS);
  strip.show();

  for (int y = 0; y < 8; y++)
    for (int x = 0; x < 8; x++) {
      float dx = x - 3.5, dy = y - 3.5;
      R[y * 8 + x] = sqrt(dx * dx + dy * dy);
      A[y * 8 + x] = atan2(dy, dx);
    }

  modeStart = millis();
  Serial.println(F("r = rotate 90 deg, n = next mode, a = auto-cycle on/off"));
}

void loop() {
  if (Serial.available()) {
    char c = Serial.read();
    if (c == 'r' || c == 'R') rotation = (rotation + 90) % 360;
    if (c == 'n' || c == 'N') nextMode();
    if (c == 'a' || c == 'A') {
      autoCycle = !autoCycle;
      Serial.println(autoCycle ? F("Auto-cycle ON") : F("Auto-cycle OFF"));
    }
  }

  if (autoCycle && millis() - modeStart > MODE_TIME) nextMode();

  strip.clear();
  modes[mode]();
  strip.show();
  digitalWrite(LED_BUILTIN, (tick / 3) % 2);

  tick++;
  delay(60);
}