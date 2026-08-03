#include <WiFi.h>
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>

#define SCREEN_WIDTH 128
#define SCREEN_HEIGHT 64
#define OLED_RESET -1

Adafruit_SSD1306 display(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, OLED_RESET);

void setup() {
  Serial.begin(115200);
  Wire.begin(5, 4);
  
  if(!display.begin(SSD1306_SWITCHCAPVCC, 0x3C)) {
    Serial.println(F("SSD1306 allocation failed"));
    for(;;);
  }
  
  WiFi.mode(WIFI_STA);
  WiFi.disconnect();
  delay(100);
  
  display.clearDisplay();
  display.setTextSize(1);
  display.setTextColor(SSD1306_WHITE);
  display.setCursor(0, 0);
  display.println("WiFi Scanner");
  display.display();
}

void loop() {
  display.clearDisplay();
  display.setCursor(0, 0);
  display.println("Scanning...");
  display.display();
  
  int n = WiFi.scanNetworks();
  
  display.clearDisplay();
  display.setCursor(0, 0);
  
  if (n == 0) {
    display.println("No networks");
  } else {
    display.print(n);
    display.println(" networks");
    display.println("---------------");
    
    for (int i = 0; i < n && i < 6; i++) {
      display.print(WiFi.SSID(i).substring(0, 10));
      display.print(" ");
      display.print(WiFi.RSSI(i));
      display.println("dBm");
    }
  }
  
  display.display();
  delay(5000);
}