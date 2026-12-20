/*
  WT32-SC01 v3.3 - Tactical Radar & TCAS Avionics Console
  - Web Serial NVS Configuration Interface (GET_CFG, SET_CFG, REBOOT)
  - Preferences.h Persistent Storage for SSID, Password, Lat, Lon, Range, Brightness
  - Multi-theme display engine: Phosphor Green, Night Red, Glass Cyan
  - TCAS 60-second forward predictive vectors & collision conflict scan
  - Regional aeronautical waypoint markers (BAMBA, NOKA, TELAN, ALUVA)
  - Horizontal swipe / tap dual-mode touch engine across 3 pages:
      * Page 0: Tactical Surveillance Radar with TCAS alerts
      * Page 1: Drag-scrollable Telemetry Table
      * Page 2: Live Airspace Analytics & Fleet Metrics
  - Real-time dead-reckoning position extrapolation
  - Capacitive touch backlight slider (GPIO 23 PWM)
*/

#define LGFX_USE_V1
#include <LovyanGFX.hpp>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>
#include <Preferences.h>
#include <math.h>

// ================= NVS STORAGE & SETTINGS =================
Preferences prefs;

String g_ssid   = "YOUR_WIFI_SSID";
String g_pass   = "YOUR_WIFI_PASSWORD";
float  HOME_LAT = 9.94f;
float  HOME_LON = 76.35f;

const int      RANGES_KM[4] = {10, 25, 50, 100};
int            rangeIdx = 2;              // Default: 50 km
uint8_t        currentBrightness = 230;   // Default backlight
const uint32_t POLL_MS = 8000;            // Poll ADS-B feed every 8 s

#define SCREEN_ROTATION        3
#define TOUCH_OFFSET_ROTATION  0
// ==========================================================

class LGFX : public lgfx::LGFX_Device {
  lgfx::Panel_ST7796  _panel;
  lgfx::Bus_SPI       _bus;
  lgfx::Light_PWM     _light;
  lgfx::Touch_FT5x06  _touch;
public:
  LGFX() {
    { 
      auto c = _bus.config();
      c.spi_host = SPI2_HOST; c.spi_mode = 0;
      c.freq_write = 40000000; c.freq_read = 16000000;
      c.spi_3wire = false; c.use_lock = true; c.dma_channel = SPI_DMA_CH_AUTO;
      c.pin_sclk = 14; c.pin_mosi = 13; c.pin_miso = -1; c.pin_dc = 21;
      _bus.config(c); _panel.setBus(&_bus); 
    }
    { 
      auto c = _panel.config();
      c.pin_cs = 15; c.pin_rst = 22; c.pin_busy = -1;
      c.panel_width = 320; c.panel_height = 480;
      c.offset_x = 0; c.offset_y = 0; c.offset_rotation = 0;
      c.readable = false; c.invert = false; c.rgb_order = false;
      c.dlen_16bit = false; c.bus_shared = false;
      _panel.config(c); 
    }
    { 
      auto c = _light.config();
      c.pin_bl = 23; c.invert = false; c.freq = 1200; c.pwm_channel = 0;
      _light.config(c); _panel.setLight(&_light); 
    }
    { 
      auto c = _touch.config();
      c.x_min = 0; c.x_max = 319; c.y_min = 0; c.y_max = 479;
      c.pin_int = 39; c.bus_shared = false; c.offset_rotation = TOUCH_OFFSET_ROTATION;
      c.i2c_port = 1; c.i2c_addr = 0x38; c.pin_sda = 18; c.pin_scl = 19;
      c.freq = 400000;
      _touch.config(c); _panel.setTouch(&_touch); 
    }
    setPanel(&_panel);
  }
};

LGFX lcd;
LGFX_Sprite radar(&lcd);
LGFX_Sprite panelSprite(&lcd);
LGFX_Sprite tableSprite(&lcd);
LGFX_Sprite statsSprite(&lcd);

// ---------------- Data Structures ----------------
const int MAX_TRAIL = 4;

struct Breadcrumb {
  float lat, lon;
};

enum AirframeClass { AC_LIGHT, AC_NARROW, AC_WIDE };

struct Aircraft {
  char  icao[7];
  char  call[9];
  char  type[5];
  char  squawk[5];
  float lat, lon;
  float alt;          // metres
  float vel;          // m/s
  float trk;          // degrees
  float vr;           // m/s
  bool  ground;
  AirframeClass airClass;
  uint32_t lastSeenMs;
  Breadcrumb trail[MAX_TRAIL];
  uint8_t trailCount;
};

struct Waypoint {
  char name[6];
  float lat, lon;
};

const Waypoint WAYPOINTS[] = {
  {"BAMBA", 10.02f, 76.10f},
  {"NOKA",   9.55f, 76.60f},
  {"TELAN", 10.35f, 76.45f},
  {"ALUVA", 10.11f, 76.35f}
};
const int NUM_WAYPOINTS = sizeof(WAYPOINTS) / sizeof(WAYPOINTS[0]);

const int MAX_AC = 80;
Aircraft shared[MAX_AC];
int      sharedN = 0;
Aircraft ac[MAX_AC];
int      acN = 0;

SemaphoreHandle_t mtx;
volatile bool newData = false;
volatile bool forceRefresh = false;
char     statusMsg[40] = "online";
uint32_t lastOkMs = 0;
uint32_t lastReqMs = 0;
uint32_t retryAfterMs = 120000;

enum DisplayPage { PAGE_RADAR = 0, PAGE_TABLE = 1, PAGE_STATS = 2 };
DisplayPage currentPage = PAGE_RADAR;
const int NUM_PAGES = 3;

enum AltFilterMode { ALT_ALL, ALT_LOW_ONLY, ALT_HIGH_ONLY };
AltFilterMode altFilter = ALT_ALL;

enum RadarTheme { THEME_GREEN, THEME_NIGHT, THEME_GLASS };
RadarTheme currentTheme = THEME_GREEN;

// Touch State Tracking
int startTouchX = 0, startTouchY = 0;
int lastTouchY = 0, lastTouchX = 0;
bool isDraggingTable = false;
bool gestureDecided = false;
bool isHorizontalSwipe = false;
uint32_t touchStartTime = 0;

int tableScrollY = 0;

char selIcao[7] = "";
bool panelDirty = true;
bool proximityWarningActive = false;
bool tcasConflictActive = false;

void setStatus(const char* fmt, ...) {
  char b[40];
  va_list ap; va_start(ap, fmt);
  vsnprintf(b, sizeof(b), fmt, ap);
  va_end(ap);
  Serial.println(b);
  if (xSemaphoreTake(mtx, 100 / portTICK_PERIOD_MS)) {
    strlcpy(statusMsg, b, sizeof(statusMsg));
    xSemaphoreGive(mtx);
  }
}

// ---------------- NVS Preferences Handling ----------------
void loadSettings() {
  prefs.begin("radar_cfg", true);
  g_ssid   = prefs.getString("ssid", "Airtel_Saerah_5G");
  g_pass   = prefs.getString("pass", "Saerah@123");
  HOME_LAT = prefs.getFloat("lat", 9.94f);
  HOME_LON = prefs.getFloat("lon", 76.35f);
  int rVal = prefs.getInt("range", 50);
  currentBrightness = prefs.getInt("bright", 230);
  prefs.end();

  rangeIdx = 2;
  for (int i = 0; i < 4; i++) {
    if (RANGES_KM[i] == rVal) { rangeIdx = i; break; }
  }
}

void handleSerialCommands() {
  if (!Serial.available()) return;
  String line = Serial.readStringUntil('\n');
  line.trim();
  if (line.length() == 0) return;

  if (line == "GET_CFG") {
    JsonDocument doc;
    doc["ssid"]   = g_ssid;
    doc["pass"]   = g_pass;
    doc["lat"]    = HOME_LAT;
    doc["lon"]    = HOME_LON;
    doc["range"]  = RANGES_KM[rangeIdx];
    doc["bright"] = currentBrightness;
    serializeJson(doc, Serial);
    Serial.println();
  }
  else if (line == "REBOOT") {
    Serial.println("[SYS] Rebooting ESP32...");
    delay(200);
    ESP.restart();
  }
  else if (line.startsWith("{")) {
    JsonDocument doc;
    DeserializationError err = deserializeJson(doc, line);
    if (!err && doc["cmd"] == "SET_CFG") {
      prefs.begin("radar_cfg", false);
      if (doc["ssid"].is<const char*>()) prefs.putString("ssid", doc["ssid"].as<const char*>());
      if (doc["pass"].is<const char*>()) prefs.putString("pass", doc["pass"].as<const char*>());
      if (!doc["lat"].isNull())          prefs.putFloat("lat", doc["lat"].as<float>());
      if (!doc["lon"].isNull())          prefs.putFloat("lon", doc["lon"].as<float>());
      if (!doc["range"].isNull())        prefs.putInt("range", doc["range"].as<int>());
      if (!doc["bright"].isNull())       prefs.putInt("bright", doc["bright"].as<int>());
      prefs.end();

      Serial.println("[NVS] Configuration saved successfully.");
      loadSettings();
      lcd.setBrightness(currentBrightness);
      panelDirty = true;
    }
  }
}

AirframeClass classifyAirframe(const char* type) {
  if (type[0] == 0) return AC_NARROW;
  if (strstr(type, "77") || strstr(type, "78") || strstr(type, "35") || 
      strstr(type, "38") || strstr(type, "33") || strstr(type, "74")) {
    return AC_WIDE;
  }
  if (type[0] == 'C' && isdigit(type[1])) return AC_LIGHT;
  return AC_NARROW;
}

// ---------------- Networking (Core 0) ----------------
int fetchStates(WiFiClientSecure& c) {
  int nm = (int)ceilf(RANGES_KM[3] / 1.852f) + 1;
  char url[160];
  snprintf(url, sizeof(url), "https://api.adsb.lol/v2/point/%.4f/%.4f/%d", HOME_LAT, HOME_LON, nm);

  HTTPClient http;
  http.setReuse(false);
  http.setTimeout(15000);
  http.begin(c, url);
  http.setUserAgent("Mozilla/5.0 (ESP32; WT32-SC01)");
  http.addHeader("Accept", "application/json");

  lastReqMs = millis();
  int code = http.GET();

  if (code == 429) {
    retryAfterMs = 60000;
    setStatus("rate limited, wait 60s");
    http.end(); c.stop();
    return code;
  }
  if (code != 200) {
    setStatus("HTTP %d", code);
    http.end(); c.stop();
    return code;
  }

  JsonDocument filter;
  filter["ac"][0]["hex"]       = true;
  filter["ac"][0]["flight"]    = true;
  filter["ac"][0]["t"]         = true;
  filter["ac"][0]["squawk"]    = true;
  filter["ac"][0]["lat"]       = true;
  filter["ac"][0]["lon"]       = true;
  filter["ac"][0]["alt_baro"]  = true;
  filter["ac"][0]["alt_geom"]  = true;
  filter["ac"][0]["gs"]        = true;
  filter["ac"][0]["track"]     = true;
  filter["ac"][0]["baro_rate"] = true;

  JsonDocument doc;
  DeserializationError err = deserializeJson(doc, http.getStream(), DeserializationOption::Filter(filter));
  http.end(); c.stop();
  if (err) { setStatus("parse: %s", err.c_str()); return -100; }

  static Aircraft tmp[MAX_AC];
  int n = 0;
  JsonArray list = doc["ac"].as<JsonArray>();

  for (JsonVariant v : list) {
    if (n >= MAX_AC) break;
    JsonObject o = v.as<JsonObject>();
    if (o["lat"].isNull() || o["lon"].isNull()) continue;

    Aircraft& a = tmp[n];
    strlcpy(a.icao, o["hex"] | "", sizeof(a.icao));
    strlcpy(a.call, o["flight"] | "", sizeof(a.call));
    for (int i = strlen(a.call) - 1; i >= 0 && a.call[i] == ' '; i--) a.call[i] = 0;
    if (a.call[0] == 0) strlcpy(a.call, a.icao, sizeof(a.call));

    strlcpy(a.type, o["t"] | "", sizeof(a.type));
    strlcpy(a.squawk, o["squawk"] | "", sizeof(a.squawk));
    a.airClass = classifyAirframe(a.type);

    a.lat = o["lat"].as<float>();
    a.lon = o["lon"].as<float>();
    a.lastSeenMs = millis();

    JsonVariant ab = o["alt_baro"];
    a.ground = false;
    if (ab.is<const char*>())         { a.ground = true; a.alt = 0; }
    else if (!ab.isNull())            a.alt = ab.as<float>() * 0.3048f;
    else if (!o["alt_geom"].isNull()) a.alt = o["alt_geom"].as<float>() * 0.3048f;
    else                              a.alt = NAN;

    a.vel = (o["gs"] | 0.0f) * 0.514444f;
    a.trk = o["track"] | 0.0f;
    a.vr  = (o["baro_rate"] | 0.0f) / 196.85f;

    a.trailCount = 0;
    for (int j = 0; j < sharedN; j++) {
      if (strcmp(shared[j].icao, a.icao) == 0) {
        int copyCount = min((int)shared[j].trailCount, MAX_TRAIL - 1);
        for (int k = copyCount; k > 0; k--) a.trail[k] = shared[j].trail[k - 1];
        a.trail[0] = { shared[j].lat, shared[j].lon };
        a.trailCount = copyCount + 1;
        break;
      }
    }
    n++;
  }

  if (xSemaphoreTake(mtx, 200 / portTICK_PERIOD_MS)) {
    memcpy(shared, tmp, sizeof(Aircraft) * n);
    sharedN = n;
    lastOkMs = millis();
    xSemaphoreGive(mtx);
    newData = true;
  }
  setStatus("OK, %d aircraft", n);
  return 200;
}

void netTask(void*) {
  WiFiClientSecure client;
  client.setInsecure();
  uint32_t nextPoll = 0;

  for (;;) {
    if (WiFi.status() != WL_CONNECTED) {
      setStatus("WiFi lost");
      WiFi.reconnect();
      vTaskDelay(5000 / portTICK_PERIOD_MS);
      continue;
    }

    bool wantRefresh = forceRefresh && (millis() - lastReqMs > 3000);
    if (wantRefresh || (int32_t)(millis() - nextPoll) >= 0) {
      forceRefresh = false;
      int code = fetchStates(client);
      if (code == 200)      nextPoll = millis() + POLL_MS;
      else if (code == 429) nextPoll = millis() + retryAfterMs;
      else                  nextPoll = millis() + 15000;
    }
    vTaskDelay(200 / portTICK_PERIOD_MS);
  }
}

// ---------------- Geometry & Projection ----------------
const int RC = 150, RR = 146;
const int RADAR_X = 4, RADAR_Y = 10;
const int PX = 312;

void toKm(float lat, float lon, float& x, float& y) {
  x = (lon - HOME_LON) * 111.32f * cosf(HOME_LAT * DEG_TO_RAD);
  y = (lat - HOME_LAT) * 110.57f;
}

bool projectCoords(float lat, float lon, int& px, int& py, float& distKm) {
  float x, y;
  toKm(lat, lon, x, y);
  distKm = sqrtf(x * x + y * y);
  float range = RANGES_KM[rangeIdx];
  if (distKm > range) return false;
  px = RC + (int)(x / range * RR);
  py = RC - (int)(y / range * RR);
  return true;
}

bool projectExtrapolated(const Aircraft& a, int& px, int& py, float& distKm) {
  float curLat = a.lat;
  float curLon = a.lon;

  if (!a.ground && a.vel > 5.0f) {
    float dt = (millis() - a.lastSeenMs) / 1000.0f;
    if (dt > 0.0f && dt < 20.0f) {
      float distanceMeters = a.vel * dt;
      float dNorth = distanceMeters * cosf(a.trk * DEG_TO_RAD);
      float dEast  = distanceMeters * sinf(a.trk * DEG_TO_RAD);
      curLat += (dNorth / 111139.0f);
      curLon += (dEast / (111139.0f * cosf(a.lat * DEG_TO_RAD)));
    }
  }
  return projectCoords(curLat, curLon, px, py, distKm);
}

bool passesFilter(const Aircraft& a) {
  if (altFilter == ALT_ALL) return true;
  float altFt = isnan(a.alt) ? 0 : (a.alt * 3.28084f);
  if (altFilter == ALT_LOW_ONLY) return (altFt <= 10000.0f);
  if (altFilter == ALT_HIGH_ONLY) return (altFt > 10000.0f);
  return true;
}

uint16_t altColor(const Aircraft& a) {
  if (a.ground) return TFT_DARKGREY;
  if (isnan(a.alt)) return TFT_WHITE;
  if (currentTheme == THEME_NIGHT) {
    if (a.alt < 1500) return lcd.color565(255, 30, 30);
    if (a.alt < 4500) return lcd.color565(255, 120, 0);
    if (a.alt < 8000) return lcd.color565(220, 180, 0);
    return lcd.color565(255, 220, 100);
  }
  if (a.alt < 1500) return TFT_RED;
  if (a.alt < 4500) return TFT_YELLOW;
  if (a.alt < 8000) return TFT_GREEN;
  return TFT_CYAN;
}

int findSelected() {
  if (selIcao[0] == 0) return -1;
  for (int i = 0; i < acN; i++) if (strcmp(ac[i].icao, selIcao) == 0) return i;
  return -1;
}

void drawScaledAirplane(LGFX_Sprite* spr, int cx, int cy, float trk, uint16_t col, AirframeClass cls) {
  float scale = (cls == AC_WIDE) ? 1.35f : (cls == AC_LIGHT ? 0.75f : 1.0f);
  float rad = trk * DEG_TO_RAD;
  float cosA = cosf(rad), sinA = sinf(rad);

  const struct { int8_t x, y; } basePts[] = {
    { 0, -8}, { 1, -2}, { 7,  1}, { 2,  2}, { 1,  5}, { 3,  7},
    { 0,  6}, {-3,  7}, {-1,  5}, {-2,  2}, {-7,  1}, {-1, -2}
  };

  int sx[12], sy[12];
  for (int i = 0; i < 12; i++) {
    float px = basePts[i].x * scale;
    float py = basePts[i].y * scale;
    sx[i] = cx + (int)roundf(px * cosA - py * sinA);
    sy[i] = cy + (int)roundf(px * sinA + py * cosA);
  }
  for (int i = 0; i < 12; i++) {
    spr->drawLine(sx[i], sy[i], sx[(i + 1) % 12], sy[(i + 1) % 12], col);
  }
  spr->fillCircle(cx, cy, (cls == AC_WIDE ? 3 : 2), col);
}

void runWiFiBootAnimation() {
  const int bx = 240, by = 160, br = 65;
  float sweepDeg = 0;
  float planeX = -20;
  uint32_t startAttempt = millis();

  WiFi.mode(WIFI_STA);
  WiFi.begin(g_ssid.c_str(), g_pass.c_str());

  lcd.fillScreen(TFT_BLACK);
  lcd.setTextDatum(textdatum_t::middle_center);
  lcd.setFont(&fonts::DejaVu18);
  lcd.setTextColor(lcd.color565(0, 220, 255), TFT_BLACK);
  lcd.drawString("AIRSPACE MONITOR", 240, 45);

  lcd.setFont(&fonts::DejaVu12);
  lcd.setTextColor(TFT_LIGHTGREY, TFT_BLACK);
  lcd.drawString("Connecting WiFi...", 240, 70);

  lcd.drawCircle(bx, by, br, lcd.color565(0, 100, 0));
  lcd.drawCircle(bx, by, br * 2 / 3, lcd.color565(0, 60, 0));
  lcd.drawCircle(bx, by, br / 3, lcd.color565(0, 40, 0));

  while (WiFi.status() != WL_CONNECTED) {
    handleSerialCommands();

    float sweepAngle = sweepDeg * DEG_TO_RAD;
    int sweepX = bx + (int)(br * sinf(sweepAngle));
    int sweepY = by - (int)(br * cosf(sweepAngle));
    lcd.drawLine(bx, by, sweepX, sweepY, lcd.color565(0, 255, 100));

    int planeY = 250 - (int)((planeX / 520.0f) * 110);
    float rad = 68.0f * DEG_TO_RAD;
    float cosA = cosf(rad), sinA = sinf(rad);
    const struct { int8_t x, y; } pts[] = {
      { 0, -8}, { 1, -2}, { 7,  1}, { 2,  2}, { 1,  5}, { 3,  7},
      { 0,  6}, {-3,  7}, {-1,  5}, {-2,  2}, {-7,  1}, {-1, -2}
    };
    int sx[12], sy[12];
    for (int i = 0; i < 12; i++) {
      sx[i] = (int)planeX + (int)roundf(pts[i].x * cosA - pts[i].y * sinA);
      sy[i] = planeY + (int)roundf(pts[i].x * sinA + pts[i].y * cosA);
    }
    for (int i = 0; i < 12; i++) {
      lcd.drawLine(sx[i], sy[i], sx[(i + 1) % 12], sy[(i + 1) % 12], TFT_YELLOW);
    }
    lcd.fillCircle((int)planeX, planeY, 2, TFT_YELLOW);

    delay(20);

    lcd.fillCircle((int)planeX, planeY, 12, TFT_BLACK);
    lcd.drawLine(bx, by, sweepX, sweepY, lcd.color565(0, 30, 0));

    sweepDeg += 5.0f;
    if (sweepDeg >= 360.0f) sweepDeg -= 360.0f;

    planeX += 3.5f;
    if (planeX > 500) planeX = -20;

    if (millis() - startAttempt > 25000) break;
  }

  lcd.setFont(&fonts::DejaVu12);
  lcd.setTextColor(TFT_GREEN, TFT_BLACK);
  lcd.drawString(WiFi.status() == WL_CONNECTED ? "CONNECTED!" : "OFFLINE / TIMEOUT", 240, 280);
  delay(400);
  lcd.fillScreen(TFT_BLACK);
}

// ---------------- Radar Scope & TCAS (Page 0) ----------------
void drawRadar(float sweepDeg) {
  uint16_t bgCircle, ringCol, crossCol, radialCol, textCol;
  if (currentTheme == THEME_NIGHT) {
    bgCircle  = lcd.color565(20, 2, 2);
    ringCol   = lcd.color565(110, 15, 15);
    crossCol  = lcd.color565(70, 10, 10);
    radialCol = lcd.color565(40, 5, 5);
    textCol   = lcd.color565(240, 80, 80);
  } else if (currentTheme == THEME_GLASS) {
    bgCircle  = lcd.color565(2, 10, 20);
    ringCol   = lcd.color565(15, 70, 120);
    crossCol  = lcd.color565(10, 45, 80);
    radialCol = lcd.color565(5, 25, 45);
    textCol   = lcd.color565(80, 180, 240);
  } else {
    bgCircle  = lcd.color565(0, 14, 0);
    ringCol   = lcd.color565(0, 110, 0);
    crossCol  = lcd.color565(0, 70, 0);
    radialCol = lcd.color565(0, 35, 0);
    textCol   = lcd.color565(0, 180, 0);
  }

  radar.fillSprite(TFT_BLACK);
  radar.fillCircle(RC, RC, RR, bgCircle);

  for (int deg = 30; deg < 360; deg += 30) {
    if (deg % 90 == 0) continue;
    float a = deg * DEG_TO_RAD;
    int x1 = RC + (int)((RR * 0.35f) * sinf(a));
    int y1 = RC - (int)((RR * 0.35f) * cosf(a));
    int x2 = RC + (int)(RR * sinf(a));
    int y2 = RC - (int)(RR * cosf(a));
    radar.drawLine(x1, y1, x2, y2, radialCol);
  }

  for (int i = 1; i <= 3; i++) radar.drawCircle(RC, RC, RR * i / 3, ringCol);
  radar.drawFastHLine(RC - RR, RC, 2 * RR, crossCol);
  radar.drawFastVLine(RC, RC - RR, 2 * RR, crossCol);

  radar.setFont(&fonts::DejaVu9);
  radar.setTextColor(radialCol);
  for (int w = 0; w < NUM_WAYPOINTS; w++) {
    int wx, wy; float wd;
    if (projectCoords(WAYPOINTS[w].lat, WAYPOINTS[w].lon, wx, wy, wd)) {
      radar.drawTriangle(wx, wy - 3, wx - 3, wy + 2, wx + 3, wy + 2, ringCol);
      radar.drawString(WAYPOINTS[w].name, wx + 4, wy - 4);
    }
  }

  if (proximityWarningActive && ((millis() / 250) % 2 == 0)) {
    radar.drawCircle(RC, RC, RR / 3, TFT_RED);
    radar.drawCircle(RC, RC, (RR / 3) + 1, TFT_RED);
  }

  for (int k = 14; k >= 0; k--) {
    float a = (sweepDeg - k * 2.5f) * DEG_TO_RAD;
    float fade = 1.0f - (k / 15.0f);
    uint16_t swCol = (currentTheme == THEME_NIGHT) ? lcd.color565((uint8_t)(220 * fade), 0, 0) :
                     (currentTheme == THEME_GLASS) ? lcd.color565(0, (uint8_t)(140 * fade), (uint8_t)(220 * fade)) :
                                                     lcd.color565(0, (uint8_t)(220 * fade), 0);
    radar.drawLine(RC, RC, RC + (int)(RR * sinf(a)), RC - (int)(RR * cosf(a)), swCol);
  }

  radar.setFont(&fonts::DejaVu12);
  radar.setTextColor(textCol);
  radar.setTextDatum(textdatum_t::middle_center);
  radar.drawString("N", RC, 8);
  radar.drawString("S", RC, 2 * RC - 8);
  radar.drawString("E", 2 * RC - 8, RC);
  radar.drawString("W", 8, RC);

  radar.setTextDatum(textdatum_t::top_left);
  radar.setTextColor(ringCol);
  char lab[8];
  for (int i = 1; i <= 3; i++) {
    snprintf(lab, sizeof(lab), "%d", RANGES_KM[rangeIdx] * i / 3);
    radar.drawString(lab, RC + 3, RC - RR * i / 3 + 1);
  }

  int sel = findSelected();
  bool proxAlert = false;
  bool tcasAlert = false;
  int planeScreenX[MAX_AC], planeScreenY[MAX_AC];
  bool planeVisible[MAX_AC];

  for (int i = 0; i < acN; i++) {
    planeVisible[i] = false;
    if (!passesFilter(ac[i])) continue;

    int px, py; float d;
    if (!projectExtrapolated(ac[i], px, py, d)) continue;
    planeScreenX[i] = px;
    planeScreenY[i] = py;
    planeVisible[i] = true;

    uint16_t col = altColor(ac[i]);

    if (!ac[i].ground && d <= 10.0f && ac[i].alt < 1524.0f && ac[i].vr < -1.0f) {
      proxAlert = true;
    }

    if (!ac[i].ground && ac[i].trailCount > 0) {
      int prevX = px, prevY = py;
      for (int t = 0; t < ac[i].trailCount; t++) {
        int tPx, tPy; float tD;
        if (projectCoords(ac[i].trail[t].lat, ac[i].trail[t].lon, tPx, tPy, tD)) {
          radar.drawCircle(tPx, tPy, 1, lcd.color565(60, 60, 60));
          radar.drawLine(prevX, prevY, tPx, tPy, crossCol);
          prevX = tPx; prevY = tPy;
        }
      }
    }

    if (!ac[i].ground && ac[i].vel > 15.0f) {
      float forwardDistMeters = ac[i].vel * 60.0f;
      float dN = forwardDistMeters * cosf(ac[i].trk * DEG_TO_RAD);
      float dE = forwardDistMeters * sinf(ac[i].trk * DEG_TO_RAD);
      float fLat = ac[i].lat + (dN / 111139.0f);
      float fLon = ac[i].lon + (dE / (111139.0f * cosf(ac[i].lat * DEG_TO_RAD)));
      int fPx, fPy; float fD;
      if (projectCoords(fLat, fLon, fPx, fPy, fD)) {
        radar.drawLine(px, py, fPx, fPy, lcd.color565(100, 100, 120));
        radar.drawCircle(fPx, fPy, 1, lcd.color565(140, 140, 160));
      }
    }

    if (ac[i].ground) {
      radar.fillTriangle(px, py - 3, px + 3, py, px - 3, py, col);
      radar.fillTriangle(px, py + 3, px + 3, py, px - 3, py, col);
    } else {
      drawScaledAirplane(&radar, px, py, ac[i].trk, col, ac[i].airClass);
    }

    if (i == sel) {
      radar.drawCircle(px, py, 11, TFT_WHITE);
      radar.setTextColor(TFT_WHITE);
      int lx = px + 12; if (lx > 2 * RC - 60) lx = px - 60;
      int ly = py - 6;  if (ly < 2) ly = 2;
      radar.drawString(ac[i].call, lx, ly);
    }
  }

  for (int i = 0; i < acN; i++) {
    if (!planeVisible[i] || ac[i].ground) continue;
    for (int j = i + 1; j < acN; j++) {
      if (!planeVisible[j] || ac[j].ground) continue;
      float dLat = (ac[i].lat - ac[j].lat) * 111.0f;
      float dLon = (ac[i].lon - ac[j].lon) * 111.0f * cosf(HOME_LAT * DEG_TO_RAD);
      float separationKm = sqrtf(dLat * dLat + dLon * dLon);
      float altDiffMeters = fabs(ac[i].alt - ac[j].alt);

      if (separationKm < 5.0f && altDiffMeters < 305.0f && !isnan(ac[i].alt) && !isnan(ac[j].alt)) {
        tcasAlert = true;
        if ((millis() / 200) % 2 == 0) {
          radar.drawLine(planeScreenX[i], planeScreenY[i], planeScreenX[j], planeScreenY[j], TFT_RED);
          radar.drawCircle(planeScreenX[i], planeScreenY[i], 12, TFT_RED);
          radar.drawCircle(planeScreenX[j], planeScreenY[j], 12, TFT_RED);
        }
      }
    }
  }

  proximityWarningActive = proxAlert;
  tcasConflictActive = tcasAlert;

  radar.fillCircle(RC, RC, 3, TFT_WHITE);
  radar.drawCircle(RC, RC, RR, textCol);
  radar.pushSprite(RADAR_X, RADAR_Y);
}

// ---------------- Scrollable Flight Table (Page 1) ----------------
void drawTableView() {
  const int rowH = 24;
  tableSprite.fillSprite(lcd.color565(10, 14, 18));

  tableSprite.fillRect(0, 0, 304, rowH, lcd.color565(20, 32, 45));
  tableSprite.setFont(&fonts::DejaVu12);
  tableSprite.setTextColor(TFT_CYAN, lcd.color565(20, 32, 45));
  tableSprite.setTextDatum(textdatum_t::middle_left);

  tableSprite.drawString("CALL",    6,   rowH / 2);
  tableSprite.drawString("ALT(ft)", 70,  rowH / 2);
  tableSprite.drawString("SPD(kt)", 138, rowH / 2);
  tableSprite.drawString("HDG",     198, rowH / 2);
  tableSprite.drawString("KM",      248, rowH / 2);

  int visibleRows = 0;
  int currentY = rowH - tableScrollY;

  for (int i = 0; i < acN; i++) {
    if (!passesFilter(ac[i])) continue;

    float x, y; toKm(ac[i].lat, ac[i].lon, x, y);
    float dist = sqrtf(x * x + y * y);

    if (dist <= RANGES_KM[rangeIdx]) {
      if (currentY + rowH >= rowH && currentY < 300) {
        uint16_t rowBg = (visibleRows % 2 == 0) ? lcd.color565(15, 20, 25) : lcd.color565(10, 14, 18);
        if (strcmp(ac[i].icao, selIcao) == 0) rowBg = lcd.color565(0, 50, 90);

        tableSprite.fillRect(0, currentY, 304, rowH - 1, rowBg);
        tableSprite.setTextColor(altColor(ac[i]), rowBg);

        tableSprite.drawString(ac[i].call, 6, currentY + rowH / 2);

        char buf[12];
        if (isnan(ac[i].alt)) strlcpy(buf, "---", sizeof(buf));
        else snprintf(buf, sizeof(buf), "%.0f", ac[i].alt * 3.28084f);
        tableSprite.drawString(buf, 70, currentY + rowH / 2);

        snprintf(buf, sizeof(buf), "%.0f", ac[i].vel * 1.94384f);
        tableSprite.drawString(buf, 138, currentY + rowH / 2);

        snprintf(buf, sizeof(buf), "%.0f", ac[i].trk);
        tableSprite.drawString(buf, 198, currentY + rowH / 2);

        snprintf(buf, sizeof(buf), "%.1f", dist);
        tableSprite.drawString(buf, 248, currentY + rowH / 2);
      }
      currentY += rowH;
      visibleRows++;
    }
  }

  int maxScroll = max(0, visibleRows * rowH - (300 - rowH));
  if (tableScrollY > maxScroll) tableScrollY = maxScroll;
  if (tableScrollY < 0) tableScrollY = 0;

  tableSprite.pushSprite(4, 10);
}

// ---------------- Airspace Analytics Dashboard (Page 2) ----------------
void drawStatsView() {
  statsSprite.fillSprite(lcd.color565(8, 12, 16));

  statsSprite.fillRect(0, 0, 304, 26, lcd.color565(18, 28, 42));
  statsSprite.setFont(&fonts::DejaVu12);
  statsSprite.setTextColor(TFT_YELLOW, lcd.color565(18, 28, 42));
  statsSprite.setTextDatum(textdatum_t::middle_left);
  statsSprite.drawString("AIRSPACE ANALYTICS", 8, 13);

  int countLow = 0, countMid = 0, countHigh = 0;
  int wideCount = 0, narrowCount = 0, lightCount = 0;
  float maxSpeedKt = 0;
  char fastestCall[9] = "---";
  float totalSpeedKt = 0;
  int flyingCount = 0;
  float closestDist = 999.0f;
  char closestCall[9] = "---";

  for (int i = 0; i < acN; i++) {
    float x, y; toKm(ac[i].lat, ac[i].lon, x, y);
    float d = sqrtf(x * x + y * y);
    if (d > RANGES_KM[rangeIdx]) continue;

    if (!ac[i].ground && d < closestDist) {
      closestDist = d;
      strlcpy(closestCall, ac[i].call, sizeof(closestCall));
    }

    if (!ac[i].ground) {
      flyingCount++;
      float spdKt = ac[i].vel * 1.94384f;
      totalSpeedKt += spdKt;
      if (spdKt > maxSpeedKt) {
        maxSpeedKt = spdKt;
        strlcpy(fastestCall, ac[i].call, sizeof(fastestCall));
      }

      float ft = ac[i].alt * 3.28084f;
      if (ft < 10000.0f) countLow++;
      else if (ft <= 25000.0f) countMid++;
      else countHigh++;

      if (ac[i].airClass == AC_WIDE) wideCount++;
      else if (ac[i].airClass == AC_LIGHT) lightCount++;
      else narrowCount++;
    }
  }

  float avgSpeed = (flyingCount > 0) ? (totalSpeedKt / flyingCount) : 0;

  statsSprite.fillRect(6, 34, 292, 90, lcd.color565(14, 20, 28));
  statsSprite.drawRect(6, 34, 292, 90, lcd.color565(25, 38, 55));
  statsSprite.setTextColor(TFT_CYAN, lcd.color565(14, 20, 28));
  statsSprite.drawString("ALTITUDE BANDS", 12, 44);

  int maxBand = max(countLow, max(countMid, countHigh));
  if (maxBand == 0) maxBand = 1;

  const char* bLabels[3] = {"<10k ft", "10-25k", ">25k ft"};
  int bCounts[3] = {countLow, countMid, countHigh};
  uint16_t bCols[3] = {TFT_YELLOW, TFT_GREEN, TFT_CYAN};

  for (int b = 0; b < 3; b++) {
    int by = 60 + b * 18;
    statsSprite.setTextColor(TFT_WHITE, lcd.color565(14, 20, 28));
    statsSprite.drawString(bLabels[b], 12, by + 6);
    int barLen = (int)((bCounts[b] / (float)maxBand) * 160);
    statsSprite.fillRect(68, by, barLen, 12, bCols[b]);
    char cStr[8];
    snprintf(cStr, sizeof(cStr), "%d", bCounts[b]);
    statsSprite.drawString(cStr, 74 + barLen, by + 6);
  }

  statsSprite.fillRect(6, 130, 292, 60, lcd.color565(14, 20, 28));
  statsSprite.drawRect(6, 130, 292, 60, lcd.color565(25, 38, 55));
  statsSprite.setTextColor(TFT_CYAN, lcd.color565(14, 20, 28));
  statsSprite.drawString("AIRFRAME CLASSIFICATION", 12, 140);

  statsSprite.setTextColor(TFT_WHITE, lcd.color565(14, 20, 28));
  char classBuf[64];
  snprintf(classBuf, sizeof(classBuf), "Widebody (Heavy):  %d", wideCount);
  statsSprite.drawString(classBuf, 14, 158);
  snprintf(classBuf, sizeof(classBuf), "Narrowbody / Reg:  %d     Light: %d", narrowCount, lightCount);
  statsSprite.drawString(classBuf, 14, 174);

  statsSprite.fillRect(6, 196, 292, 98, lcd.color565(14, 20, 28));
  statsSprite.drawRect(6, 196, 292, 98, lcd.color565(25, 38, 55));
  statsSprite.setTextColor(TFT_CYAN, lcd.color565(14, 20, 28));
  statsSprite.drawString("FLEET PERFORMANCE", 12, 206);

  statsSprite.setTextColor(TFT_WHITE, lcd.color565(14, 20, 28));
  char statBuf[64];
  snprintf(statBuf, sizeof(statBuf), "Fastest:   %s @ %.0f kt", fastestCall, maxSpeedKt);
  statsSprite.drawString(statBuf, 14, 226);

  snprintf(statBuf, sizeof(statBuf), "Average Airspeed:   %.0f kt", avgSpeed);
  statsSprite.drawString(statBuf, 14, 244);

  if (closestDist < 900.0f) {
    snprintf(statBuf, sizeof(statBuf), "Nearest:   %s (%.1f km away)", closestCall, closestDist);
  } else {
    strlcpy(statBuf, "Nearest:   ---", sizeof(statBuf));
  }
  statsSprite.drawString(statBuf, 14, 262);

  statsSprite.pushSprite(4, 10);
}

// ---------------- Flicker-Free Panel Sprite ----------------
const int RBX[4] = {2, 84, 2, 84};
const int RBY[4] = {46, 46, 72, 72};
const int RBW = 78, RBH = 23;
const int TMX = 2, TMY = 172, TMW = 160, TMH = 22;
const int AFX = 2, AFY = 197, AFW = 160, AFH = 22;
const int PGX = 2, PGY = 222, PGW = 160, PGH = 22;
const int RFX = 2, RFY = 247, RFW = 160, RFH = 22;

void drawPanel() {
  panelDirty = false;
  char st[40];
  if (xSemaphoreTake(mtx, 50 / portTICK_PERIOD_MS)) {
    strlcpy(st, statusMsg, sizeof(st));
    xSemaphoreGive(mtx);
  } else { return; }

  panelSprite.fillSprite(TFT_BLACK);
  panelSprite.setFont(&fonts::DejaVu12);
  panelSprite.setTextDatum(textdatum_t::top_left);

  if (tcasConflictActive && ((millis() / 300) % 2 == 0)) {
    panelSprite.setTextColor(TFT_RED, TFT_BLACK);
    panelSprite.drawString("TCAS CONFLICT!", 4, 4);
  } else {
    panelSprite.setTextColor(TFT_YELLOW, TFT_BLACK);
    panelSprite.drawString("FLIGHT RADAR", 4, 4);
  }

  for (int p = 0; p < NUM_PAGES; p++) {
    int dotX = 130 + p * 10;
    uint16_t dotCol = (p == (int)currentPage) ? TFT_CYAN : lcd.color565(40, 50, 60);
    panelSprite.fillCircle(dotX, 10, (p == (int)currentPage) ? 3 : 2, dotCol);
  }

  panelSprite.setTextColor(lcd.color565(120, 180, 255), TFT_BLACK);
  char locBuf[32];
  snprintf(locBuf, sizeof(locBuf), "LOC: %.2f N, %.2f E", HOME_LAT, HOME_LON);
  panelSprite.drawString(locBuf, 4, 18);

  panelSprite.setTextColor(TFT_LIGHTGREY, TFT_BLACK);
  panelSprite.drawString(st, 4, 31);

  const char* rl[4] = {"10 km", "25 km", "50 km", "100 km"};
  for (int i = 0; i < 4; i++) {
    uint16_t bg = (i == rangeIdx) ? TFT_DARKGREEN : TFT_DARKGREY;
    panelSprite.fillRoundRect(RBX[i], RBY[i], RBW, RBH, 4, bg);
    panelSprite.setTextColor(TFT_WHITE, bg);
    panelSprite.setTextDatum(textdatum_t::middle_center);
    panelSprite.drawString(rl[i], RBX[i] + RBW / 2, RBY[i] + RBH / 2);
  }
  panelSprite.setTextDatum(textdatum_t::top_left);

  int inRange = 0;
  for (int i = 0; i < acN; i++) {
    if (!passesFilter(ac[i])) continue;
    int px, py; float d;
    if (projectCoords(ac[i].lat, ac[i].lon, px, py, d)) inRange++;
  }
  panelSprite.setTextColor(TFT_WHITE, TFT_BLACK);
  char countBuf[32];
  snprintf(countBuf, sizeof(countBuf), "Tracked: %d (%d)", inRange, acN);
  panelSprite.drawString(countBuf, 4, 98);

  int sel = findSelected();
  if (sel >= 0) {
    const Aircraft& a = ac[sel];
    float x, y; toKm(a.lat, a.lon, x, y);
    float dist = sqrtf(x * x + y * y);
    float brg = atan2f(x, y) * RAD_TO_DEG; if (brg < 0) brg += 360;

    panelSprite.setFont(&fonts::DejaVu18);
    panelSprite.setTextColor(TFT_CYAN, TFT_BLACK);
    panelSprite.drawString(a.call, 4, 112);

    panelSprite.setFont(&fonts::DejaVu12);
    panelSprite.setTextColor(TFT_WHITE, TFT_BLACK);
    int ty = 130;

    char line[32];
    if (isnan(a.alt)) strlcpy(line, "Alt: n/a", sizeof(line));
    else snprintf(line, sizeof(line), "Alt: %.0f ft", a.alt * 3.28084f);
    panelSprite.drawString(line, 4, ty);

    snprintf(line, sizeof(line), "Spd: %.0f kt  %s", a.vel * 1.94384f, a.type);
    panelSprite.drawString(line, 4, ty + 12);

    snprintf(line, sizeof(line), "Dst: %.1f km  %.0f deg", dist, brg);
    panelSprite.drawString(line, 4, ty + 24);
  } else {
    panelSprite.setTextColor(TFT_LIGHTGREY, TFT_BLACK);
    if (currentPage == PAGE_RADAR) panelSprite.drawString("Tap an aircraft", 4, 120);
    else if (currentPage == PAGE_TABLE) panelSprite.drawString("Scroll / tap row", 4, 120);
    else panelSprite.drawString("Swipe left/right", 4, 120);
  }

  const char* themeLabels[3] = {"THEME: GREEN", "THEME: NIGHT", "THEME: GLASS"};
  panelSprite.fillRoundRect(TMX, TMY, TMW, TMH, 4, lcd.color565(60, 45, 20));
  panelSprite.setTextColor(TFT_WHITE, lcd.color565(60, 45, 20));
  panelSprite.setTextDatum(textdatum_t::middle_center);
  panelSprite.drawString(themeLabels[currentTheme], TMX + TMW / 2, TMY + TMH / 2);

  const char* altLabels[3] = {"ALT: ALL", "ALT: <10k", "ALT: >10k"};
  panelSprite.fillRoundRect(AFX, AFY, AFW, AFH, 4, lcd.color565(40, 50, 70));
  panelSprite.setTextColor(TFT_WHITE, lcd.color565(40, 50, 70));
  panelSprite.drawString(altLabels[altFilter], AFX + AFW / 2, AFY + AFH / 2);

  const char* pageLabels[3] = {"VIEW: RADAR", "VIEW: TABLE", "VIEW: STATS"};
  panelSprite.fillRoundRect(PGX, PGY, PGW, PGH, 4, lcd.color565(30, 80, 130));
  panelSprite.setTextColor(TFT_WHITE, lcd.color565(30, 80, 130));
  panelSprite.drawString(pageLabels[currentPage], PGX + PGW / 2, PGY + PGH / 2);

  panelSprite.fillRoundRect(RFX, RFY, RFW, RFH, 4, TFT_NAVY);
  panelSprite.setTextColor(TFT_WHITE, TFT_NAVY);
  panelSprite.drawString("REFRESH", RFX + RFW / 2, RFY + RFH / 2);

  panelSprite.setTextDatum(textdatum_t::top_left);
  panelSprite.setTextColor(TFT_DARKGREY, TFT_BLACK);
  panelSprite.drawString("BRIGHTNESS", 4, 274);
  panelSprite.drawRoundRect(2, 288, 160, 14, 3, TFT_DARKGREY);
  int fillW = (int)((currentBrightness / 255.0f) * 156);
  panelSprite.fillRect(4, 290, fillW, 10, lcd.color565(0, 180, 255));

  panelSprite.pushSprite(PX, 0);
}

// ---------------- Touch & Interaction Handlers ----------------
bool inRect(int x, int y, int rx, int ry, int rw, int rh) {
  return x >= rx && x <= rx + rw && y >= ry && y <= ry + rh;
}

void switchPage(int newPage) {
  if (newPage < 0) newPage = NUM_PAGES - 1;
  if (newPage >= NUM_PAGES) newPage = 0;
  if ((DisplayPage)newPage != currentPage) {
    currentPage = (DisplayPage)newPage;
    lcd.fillRect(0, 0, PX, 320, TFT_BLACK);
    panelDirty = true;
  }
}

void handlePanelTap(int x, int y) {
  for (int i = 0; i < 4; i++) {
    if (inRect(x, y, PX + RBX[i], RBY[i], RBW, RBH)) { 
      rangeIdx = i; 
      panelDirty = true; 
      return; 
    }
  }

  if (inRect(x, y, PX + TMX, TMY, TMW, TMH)) {
    currentTheme = (RadarTheme)((currentTheme + 1) % 3);
    panelDirty = true;
    return;
  }

  if (inRect(x, y, PX + AFX, AFY, AFW, AFH)) {
    altFilter = (AltFilterMode)((altFilter + 1) % 3);
    panelDirty = true;
    return;
  }

  if (inRect(x, y, PX + PGX, PGY, PGW, PGH)) {
    switchPage((int)currentPage + 1);
    return;
  }

  if (inRect(x, y, PX + RFX, RFY, RFW, RFH)) {
    forceRefresh = true;
    setStatus("refreshing...");
    panelDirty = true;
    return;
  }
}

void handleViewportTap(int x, int y) {
  if (currentPage == PAGE_RADAR) {
    int best = -1; float bestD = 28 * 28;
    for (int i = 0; i < acN; i++) {
      if (!passesFilter(ac[i])) continue;
      int px, py; float d;
      if (!projectCoords(ac[i].lat, ac[i].lon, px, py, d)) continue;
      float dx = (px + RADAR_X) - x, dy = (py + RADAR_Y) - y;
      float dd = dx * dx + dy * dy;
      if (dd < bestD) { bestD = dd; best = i; }
    }
    if (best >= 0) strlcpy(selIcao, ac[best].icao, sizeof(selIcao));
    else selIcao[0] = 0;
    panelDirty = true;
  }
  else if (currentPage == PAGE_TABLE && y >= 34) {
    int clickedRow = (y - 34 + tableScrollY) / 24;
    int curIndex = 0;
    for (int i = 0; i < acN; i++) {
      if (!passesFilter(ac[i])) continue;
      float kx, ky; toKm(ac[i].lat, ac[i].lon, kx, ky);
      if (sqrtf(kx * kx + ky * ky) <= RANGES_KM[rangeIdx]) {
        if (curIndex == clickedRow) {
          strlcpy(selIcao, ac[i].icao, sizeof(selIcao));
          panelDirty = true;
          break;
        }
        curIndex++;
      }
    }
  }
}

// ---------------- Setup & Loop ----------------
void setup() {
  Serial.begin(115200);
  mtx = xSemaphoreCreateMutex();

  pinMode(23, OUTPUT);
  digitalWrite(23, HIGH);

  loadSettings();

  lcd.init();
  lcd.wakeup();
  lcd.setRotation(SCREEN_ROTATION);
  lcd.setBrightness(currentBrightness);

  radar.setPsram(true);
  radar.setColorDepth(16);
  radar.createSprite(2 * RC, 2 * RC);

  panelSprite.setPsram(true);
  panelSprite.setColorDepth(16);
  panelSprite.createSprite(480 - PX, 320);

  tableSprite.setPsram(true);
  tableSprite.setColorDepth(16);
  tableSprite.createSprite(304, 300);

  statsSprite.setPsram(true);
  statsSprite.setColorDepth(16);
  statsSprite.createSprite(304, 300);

  runWiFiBootAnimation();

  xTaskCreatePinnedToCore(netTask, "net", 24576, NULL, 1, NULL, 0);
  drawPanel();
}

void loop() {
  static float sweep = 0;
  static uint32_t lastFrame = 0, lastPanel = 0;
  static bool wasTouching = false;

  handleSerialCommands();

  if (newData) {
    if (xSemaphoreTake(mtx, 50 / portTICK_PERIOD_MS)) {
      memcpy(ac, shared, sizeof(Aircraft) * sharedN);
      acN = sharedN;
      newData = false;
      xSemaphoreGive(mtx);
      panelDirty = true;
    }
  }

  int32_t tx, ty;
  bool touching = lcd.getTouch(&tx, &ty);

  if (touching) {
    if (!wasTouching) {
      startTouchX = tx;
      startTouchY = ty;
      lastTouchX  = tx;
      lastTouchY  = ty;
      touchStartTime = millis();
      gestureDecided = false;
      isHorizontalSwipe = false;
      isDraggingTable = false;

      if (tx >= PX) {
        handlePanelTap(tx, ty);
      }
    } else {
      lastTouchX = tx;
      int dx = tx - startTouchX;
      int dy = ty - startTouchY;

      if (tx >= PX && inRect(tx, ty, PX + 2, 270, 160, 45)) {
        int relX = tx - (PX + 2);
        currentBrightness = constrain(map(relX, 0, 160, 30, 255), 30, 255);
        lcd.setBrightness(currentBrightness);
        panelDirty = true;
      }

      if (startTouchX < PX) {
        if (!gestureDecided && (abs(dx) > 15 || abs(dy) > 15)) {
          gestureDecided = true;
          if (abs(dx) > abs(dy) * 1.3f) {
            isHorizontalSwipe = true;
          } else if (currentPage == PAGE_TABLE) {
            isDraggingTable = true;
          }
        }

        if (isDraggingTable && currentPage == PAGE_TABLE) {
          int deltaY = lastTouchY - ty;
          if (abs(deltaY) > 0) {
            tableScrollY += deltaY;
            lastTouchY = ty;
            panelDirty = true;
          }
        }
      }
    }
  } else if (wasTouching) {
    if (startTouchX < PX) {
      int totalDx = lastTouchX - startTouchX;
      int totalDy = lastTouchY - startTouchY;

      if (isHorizontalSwipe || (abs(totalDx) > 40 && abs(totalDx) > abs(totalDy) * 1.5f)) {
        if (totalDx < -30) switchPage((int)currentPage + 1);
        else if (totalDx > 30) switchPage((int)currentPage - 1);
      } else if (!isDraggingTable && abs(totalDx) < 22 && abs(totalDy) < 22) {
        handleViewportTap(startTouchX, startTouchY);
      }
    }

    isDraggingTable = false;
    gestureDecided = false;
    isHorizontalSwipe = false;
  }

  wasTouching = touching;

  if (currentPage == PAGE_RADAR) {
    if (millis() - lastFrame >= 50) {
      lastFrame = millis();
      sweep += 5; if (sweep >= 360) sweep -= 360;
      drawRadar(sweep);
    }
  } else if (currentPage == PAGE_TABLE) {
    if (millis() - lastFrame >= 60) {
      lastFrame = millis();
      drawTableView();
    }
  } else if (currentPage == PAGE_STATS) {
    if (millis() - lastFrame >= 200) {
      lastFrame = millis();
      drawStatsView();
    }
  }

  if (panelDirty || millis() - lastPanel > 1000) {
    lastPanel = millis();
    drawPanel();
  }
}