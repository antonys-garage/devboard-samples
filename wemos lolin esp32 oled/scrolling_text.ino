#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>

#define SCREEN_WIDTH 128
#define SCREEN_HEIGHT 64
#define OLED_RESET -1

Adafruit_SSD1306 display(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, OLED_RESET);

const char* message = "  HELLO! I AM ESP32  WEMOS LOLIN OLED  ";
int scrollPos = SCREEN_WIDTH;

void setup() {
  Serial.begin(115200);
  Wire.begin(5, 4);
  
  if(!display.begin(SSD1306_SWITCHCAPVCC, 0x3C)) {
    Serial.println(F("SSD1306 allocation failed"));
    for(;;);
  }
  
  display.clearDisplay();
  display.setTextSize(2);
  display.setTextColor(SSD1306_WHITE);
}

void loop() {
  display.clearDisplay();
  display.setCursor(scrollPos, 20);
  display.print(message);
  display.display();
  
  scrollPos--;
  
  // Reset when text scrolls off screen
  int textWidth = strlen(message) * 12; // ~12px per char at size 2
  if (scrollPos < -textWidth) {
    scrollPos = SCREEN_WIDTH;
  }
  
  delay(30);
}