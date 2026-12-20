#include <Adafruit_NeoPixel.h>

#define DATA_PIN   6
#define SERPENTINE false    // set false if the picture looks scrambled row by row
#define BRIGHTNESS 40      // 0-255, keep low on USB power

Adafruit_NeoPixel strip(64, DATA_PIN, NEO_GRB + NEO_KHZ800);

int rotation = 0;          // 0, 90, 180, 270 (clockwise)
unsigned long tick = 0;

// Rainbow colour from a 0-255 position
uint32_t wheel(uint8_t p) {
  p = 255 - p;
  if (p < 85)  return strip.Color(255 - p * 3, 0, p * 3);
  if (p < 170) { p -= 85;  return strip.Color(0, p * 3, 255 - p * 3); }
  p -= 170;
  return strip.Color(p * 3, 255 - p * 3, 0);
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

// Pinwheel: 4 arms spinning around the exact centre, straight then swirled
void spinner() {
  strip.clear();
  float a = tick * 0.35;                  // spin speed
  bool swirl = (tick / 40) % 2;           // switch style every ~40 frames

  for (int y = 0; y < 8; y++) {
    for (int x = 0; x < 8; x++) {
      float dx = x - 3.5;
      float dy = y - 3.5;
      float r = sqrt(dx * dx + dy * dy);
      float t = atan2(dy, dx) - a - (swirl ? r * 0.35 : 0);
      if (cos(4 * t) > 0.15)              // 4 arms
        setPx(x, y, wheel((int)(r * 22) + tick * 4));
    }
  }
}

void setup() {
  Serial.begin(9600);
  pinMode(LED_BUILTIN, OUTPUT);
  strip.begin();
  strip.setBrightness(BRIGHTNESS);
  strip.show();
  Serial.println(F("Send 'r' to rotate the display by 90 degrees."));
}

void loop() {
  if (Serial.available()) {
    char c = Serial.read();
    if (c == 'r' || c == 'R') rotation = (rotation + 90) % 360;
  }

  spinner();
  strip.show();
  digitalWrite(LED_BUILTIN, (tick / 3) % 2);

  tick++;
  delay(60);
}