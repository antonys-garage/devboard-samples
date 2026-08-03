#include <WiFi.h>
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>

#define SCREEN_WIDTH 128
#define SCREEN_HEIGHT 64
#define OLED_RESET -1

const char* ssid     = "YOUR_WIFI_SSID";
const char* password = "YOUR_WIFI_PASSWORD";

Adafruit_SSD1306 display(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, OLED_RESET);

unsigned long startMillis;

void setup() {
  Serial.begin(115200);
  Wire.begin(5, 4);
  
  if(!display.begin(SSD1306_SWITCHCAPVCC, 0x3C)) {
    Serial.println(F("SSD1306 allocation failed"));
    for(;;);
  }
  
  WiFi.begin(ssid, password);
  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
  }
  
  startMillis = millis();
  
  display.clearDisplay();
  display.setTextSize(1);
  display.setTextColor(SSD1306_WHITE);
  display.setCursor(0, 20);
  display.println("System Monitor");
  display.display();
  delay(1500);
}

void loop() {
  display.clearDisplay();
  
  // Title
  display.setCursor(30, 0);
  display.println("SYS MONITOR");
  display.drawLine(0, 9, 127, 9, SSD1306_WHITE);
  
  // Free Heap
  display.setCursor(0, 12);
  display.print("Heap: ");
  display.print(ESP.getFreeHeap() / 1024);
  display.println(" KB");
  
  // CPU Temp (ESP32 internal)
  display.setCursor(0, 22);
  display.print("Temp: ");
  display.print(temperatureRead());
  display.println(" C");
  
  // WiFi RSSI
  display.setCursor(0, 32);
  display.print("RSSI: ");
  display.print(WiFi.RSSI());
  display.println(" dBm");
  
  // IP Address
  display.setCursor(0, 42);
  display.print("IP: ");
  display.println(WiFi.localIP().toString().substring(0, 14));
  
  // Uptime
  unsigned long uptime = (millis() - startMillis) / 1000;
  display.setCursor(0, 52);
  display.print("Up: ");
  display.print(uptime / 60);
  display.print("m ");
  display.print(uptime % 60);
  display.println("s");
  
  display.display();
  delay(2000);
}