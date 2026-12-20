/*
  WT32-SC01 v3.3 - Flight Radar (adsb.lol, free, no account or API key)

  - Radar view with sweep, range rings, compass labels, altitude-coloured blips
    and a heading tick on every aircraft
  - Tap an aircraft to see callsign, altitude, speed, heading, vertical rate,
    distance, bearing, ICAO hex and aircraft type
  - Range buttons 10 / 25 / 50 / 100 km, REFRESH button
  - Networking runs in its own task, so the sweep never freezes during requests

  Libraries: LovyanGFX, ArduinoJson (version 7)
  Board: "ESP32 Wrover Kit (all versions)", PSRAM: Enabled, Flash 16MB
  Partition scheme: "16M with spiffs (6.25MB APP/3.43MB SPIFFS)"
*/
#define LGFX_USE_V1
#include <LovyanGFX.hpp>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>
#include <math.h>

// ================= SETTINGS =================
const char* WIFI_SSID = "YOUR_WIFI_SSID";
const char* WIFI_PASS = "YOUR_WIFI_PASSWORD";

const float HOME_LAT = 9.94f;             // Kochi area
const float HOME_LON = 76.35f;

const int      RANGES_KM[4] = {10, 25, 50, 100};
int            rangeIdx = 2;              // Start at 50 km
const uint32_t POLL_MS = 8000;            // Poll every 8 s

#define SCREEN_ROTATION        3          // 1 = landscape, 3 = inverted landscape
#define TOUCH_OFFSET_ROTATION  0          // FT5x06 coordinate rotation
// ============================================

class LGFX : public lgfx::LGFX_Device {
  lgfx::Panel_ST7796  _panel;
  lgfx::Bus_SPI       _bus;
  lgfx::Light_PWM     _light;
  lgfx::Touch_FT5x06  _touch;
public:
  LGFX() {
    { 
      auto c = _bus.config();
      c.spi_host = SPI2_HOST; 
      c.spi_mode = 0;
      c.freq_write = 40000000; 
      c.freq_read = 16000000;
      c.spi_3wire = false; 
      c.use_lock = true; 
      c.dma_channel = SPI_DMA_CH_AUTO;
      c.pin_sclk = 14; 
      c.pin_mosi = 13; 
      c.pin_miso = -1; 
      c.pin_dc = 21;
      _bus.config(c); 
      _panel.setBus(&_bus); 
    }
    { 
      auto c = _panel.config();
      c.pin_cs = 15; 
      c.pin_rst = 22; 
      c.pin_busy = -1;
      c.panel_width = 320; 
      c.panel_height = 480;
      c.offset_x = 0; 
      c.offset_y = 0; 
      c.offset_rotation = 0;
      c.readable = false; 
      c.invert = false; 
      c.rgb_order = false;
      c.dlen_16bit = false; 
      c.bus_shared = false;
      _panel.config(c); 
    }
    { 
      auto c = _light.config();
      c.pin_bl = 23; 
      c.invert = false; 
      c.freq = 1200;
      c.pwm_channel = 0;
      _light.config(c); 
      _panel.setLight(&_light); 
    }
    { 
      auto c = _touch.config();
      c.x_min = 0; 
      c.x_max = 319; 
      c.y_min = 0; 
      c.y_max = 479;
      c.pin_int = 39; 
      c.bus_shared = false; 
      c.offset_rotation = TOUCH_OFFSET_ROTATION;
      c.i2c_port = 1; 
      c.i2c_addr = 0x38; 
      c.pin_sda = 18; 
      c.pin_scl = 19;
      c.freq = 400000;
      _touch.config(c); 
      _panel.setTouch(&_touch); 
    }
    setPanel(&_panel);
  }
};

LGFX lcd;
LGFX_Sprite radar(&lcd);

// ---------------- data ----------------
struct Aircraft {
  char  icao[7];
  char  call[9];
  char  type[5];
  float lat, lon;
  float alt;      // metres, NAN if unknown
  float vel;      // m/s
  float trk;      // degrees, 0 = north
  float vr;       // m/s
  bool  ground;
};

const int MAX_AC = 80;
Aircraft shared[MAX_AC];
int      sharedN = 0;
Aircraft ac[MAX_AC];            // UI copy
int      acN = 0;

SemaphoreHandle_t mtx;
volatile bool newData = false;
volatile bool forceRefresh = false;
char     statusMsg[40] = "starting";
uint32_t lastOkMs = 0;
uint32_t lastReqMs = 0;
uint32_t retryAfterMs = 120000;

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

// ---------------- adsb.lol networking (core 0 task) ----------------
int fetchStates(WiFiClientSecure& c) {
  int nm = (int)ceilf(RANGES_KM[3] / 1.852f) + 1;
  char url[160];
  snprintf(url, sizeof(url), "https://api.adsb.lol/v2/point/%.4f/%.4f/%d", HOME_LAT, HOME_LON, nm);

  HTTPClient http;
  http.setReuse(false);
  http.setTimeout(15000);
  http.begin(c, url);

  // Set standard headers to satisfy reverse proxy and prevent HTTP 426
  http.setUserAgent("Mozilla/5.0 (ESP32; WT32-SC01) ArduinoHTTPClient/1.0");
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
  filter["ac"][0]["lat"]       = true;
  filter["ac"][0]["lon"]       = true;
  filter["ac"][0]["alt_baro"]  = true;
  filter["ac"][0]["alt_geom"]  = true;
  filter["ac"][0]["gs"]        = true;
  filter["ac"][0]["track"]     = true;
  filter["ac"][0]["baro_rate"] = true;

  JsonDocument doc;
  DeserializationError err =
      deserializeJson(doc, http.getStream(), DeserializationOption::Filter(filter));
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
    a.lat = o["lat"].as<float>();
    a.lon = o["lon"].as<float>();

    JsonVariant ab = o["alt_baro"];
    a.ground = false;
    if (ab.is<const char*>())                 { a.ground = true; a.alt = 0; }
    else if (!ab.isNull())                    a.alt = ab.as<float>() * 0.3048f;
    else if (!o["alt_geom"].isNull())         a.alt = o["alt_geom"].as<float>() * 0.3048f;
    else                                      a.alt = NAN;

    a.vel = (o["gs"] | 0.0f) * 0.514444f;
    a.trk = o["track"] | 0.0f;
    a.vr  = (o["baro_rate"] | 0.0f) / 196.85f;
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
  setStatus("adsb.lol mode");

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

// ---------------- geometry ----------------
const int RC = 150, RR = 146;         // radar sprite centre and radius
const int RADAR_X = 4, RADAR_Y = 10; // sprite position on screen
const int PX = 312;                   // right panel start

void toKm(float lat, float lon, float& x, float& y) {
  x = (lon - HOME_LON) * 111.32f * cosf(HOME_LAT * DEG_TO_RAD);
  y = (lat - HOME_LAT) * 110.57f;
}

bool project(const Aircraft& a, int& px, int& py, float& distKm) {
  float x, y;
  toKm(a.lat, a.lon, x, y);
  distKm = sqrtf(x * x + y * y);
  float range = RANGES_KM[rangeIdx];
  if (distKm > range) return false;
  px = RC + (int)(x / range * RR);
  py = RC - (int)(y / range * RR);
  return true;
}

uint16_t altColor(const Aircraft& a) {
  if (a.ground) return TFT_DARKGREY;
  if (isnan(a.alt)) return TFT_WHITE;
  if (a.alt < 1500) return TFT_RED;
  if (a.alt < 4500) return TFT_YELLOW;
  if (a.alt < 8000) return TFT_GREEN;
  return TFT_CYAN;
}

char selIcao[7] = "";
bool panelDirty = true;

int findSelected() {
  if (selIcao[0] == 0) return -1;
  for (int i = 0; i < acN; i++) if (strcmp(ac[i].icao, selIcao) == 0) return i;
  return -1;
}

// Draws a rotated airplane silhouette centered at (cx, cy)
void drawAirplaneIcon(LGFX_Sprite& spr, int cx, int cy, float headingDeg, uint16_t color) {
  float rad = headingDeg * DEG_TO_RAD;
  float cosA = cosf(rad);
  float sinA = sinf(rad);

  // Local aircraft model polygon vertices (nose pointing up along -Y):
  // {x, y}: nose, right wingtip, right wing root, right stabilizer, tail tip, 
  //         left stabilizer, left wing root, left wingtip
  const struct { int8_t x, y; } pts[] = {
    { 0, -8},   // 0: Nose
    { 1, -2},   // 1: Right neck
    { 7,  1},   // 2: Right wing tip
    { 2,  2},   // 3: Right wing trailing base
    { 1,  5},   // 4: Right fuselage
    { 3,  7},   // 5: Right tailplane tip
    { 0,  6},   // 6: Tail tip / rudder base
    {-3,  7},   // 7: Left tailplane tip
    {-1,  5},   // 8: Left fuselage
    {-2,  2},   // 9: Left wing trailing base
    {-7,  1},   // 10: Left wing tip
    {-1, -2}    // 11: Left neck
  };

  const int numPts = sizeof(pts) / sizeof(pts[0]);
  int sx[numPts], sy[numPts];

  for (int i = 0; i < numPts; i++) {
    // 2D Rotation around origin and translate to (cx, cy)
    sx[i] = cx + (int)roundf(pts[i].x * cosA - pts[i].y * sinA);
    sy[i] = cy + (int)roundf(pts[i].x * sinA + pts[i].y * cosA);
  }

  // Draw aircraft polygon outline
  for (int i = 0; i < numPts; i++) {
    int next = (i + 1) % numPts;
    spr.drawLine(sx[i], sy[i], sx[next], sy[next], color);
  }

  // Fill fuselage core for high visibility against the dark background
  spr.fillCircle(cx, cy, 2, color);
}

void drawRadar(float sweepDeg) {
  uint16_t dim   = lcd.color565(0, 70, 0);
  uint16_t ring  = lcd.color565(0, 110, 0);
  radar.fillSprite(TFT_BLACK);
  radar.fillCircle(RC, RC, RR, lcd.color565(0, 14, 0));
  for (int i = 1; i <= 3; i++) radar.drawCircle(RC, RC, RR * i / 3, ring);
  radar.drawFastHLine(RC - RR, RC, 2 * RR, dim);
  radar.drawFastVLine(RC, RC - RR, 2 * RR, dim);

  // Sweep with fading trail
  for (int k = 14; k >= 0; k--) {
    float a = (sweepDeg - k * 2.5f) * DEG_TO_RAD;
    uint8_t g = (uint8_t)(220.0f * (1.0f - k / 15.0f));
    radar.drawLine(RC, RC, RC + (int)(RR * sinf(a)), RC - (int)(RR * cosf(a)), lcd.color565(0, g, 0));
  }

  radar.setFont(&fonts::DejaVu12);
  radar.setTextColor(lcd.color565(0, 180, 0));
  radar.setTextDatum(textdatum_t::middle_center);
  radar.drawString("N", RC, 8);
  radar.drawString("S", RC, 2 * RC - 8);
  radar.drawString("E", 2 * RC - 8, RC);
  radar.drawString("W", 8, RC);

  // Range ring distance markers (km)
  radar.setTextDatum(textdatum_t::top_left);
  radar.setTextColor(ring);
  char lab[8];
  for (int i = 1; i <= 3; i++) {
    snprintf(lab, sizeof(lab), "%d", RANGES_KM[rangeIdx] * i / 3);
    radar.drawString(lab, RC + 3, RC - RR * i / 3 + 1);
  }

  // Aircraft rendering
  int sel = findSelected();
  for (int i = 0; i < acN; i++) {
    int px, py; float d;
    if (!project(ac[i], px, py, d)) continue;
    uint16_t col = altColor(ac[i]);

    if (ac[i].ground) {
      // Small diamond for ground targets
      radar.fillTriangle(px, py - 3, px + 3, py, px - 3, py, col);
      radar.fillTriangle(px, py + 3, px + 3, py, px - 3, py, col);
    } else {
      // Directional airplane icon oriented to track heading
      drawAirplaneIcon(radar, px, py, ac[i].trk, col);
    }

    // Selection ring & callsign label
    if (i == sel) {
      radar.drawCircle(px, py, 11, TFT_WHITE);
      radar.setTextColor(TFT_WHITE);
      int lx = px + 12; 
      if (lx > 2 * RC - 60) lx = px - 60;
      int ly = py - 6;  
      if (ly < 2) ly = 2;
      radar.drawString(ac[i].call, lx, ly);
    }
  }

  // Home marker
  radar.fillCircle(RC, RC, 3, TFT_WHITE);
  radar.drawCircle(RC, RC, RR, lcd.color565(0, 170, 0));
  radar.pushSprite(RADAR_X, RADAR_Y);
}

// button rectangles
const int RBX[4] = {314, 396, 314, 396};
const int RBY[4] = {42, 42, 76, 76};
const int RBW = 78, RBH = 28;
const int RFX = 314, RFY = 286, RFW = 160, RFH = 28;

void drawPanel() {
  panelDirty = false;
  char st[40];
  uint32_t okMs;
  if (xSemaphoreTake(mtx, 50 / portTICK_PERIOD_MS)) {
    strlcpy(st, statusMsg, sizeof(st));
    okMs = lastOkMs;
    xSemaphoreGive(mtx);
  } else { return; }

  lcd.fillRect(PX, 0, 480 - PX, 320, TFT_BLACK);
  lcd.setFont(&fonts::DejaVu12);
  lcd.setTextDatum(textdatum_t::top_left);

  lcd.setTextColor(TFT_YELLOW, TFT_BLACK);
  lcd.setCursor(PX + 4, 4);
  lcd.print("FLIGHT RADAR");
  lcd.setTextColor(TFT_LIGHTGREY, TFT_BLACK);
  lcd.setCursor(PX + 4, 22);
  lcd.print(st);

  // range buttons
  const char* rl[4] = {"10 km", "25 km", "50 km", "100 km"};
  for (int i = 0; i < 4; i++) {
    uint16_t bg = (i == rangeIdx) ? TFT_DARKGREEN : TFT_DARKGREY;
    lcd.fillRoundRect(RBX[i], RBY[i], RBW, RBH, 6, bg);
    lcd.setTextColor(TFT_WHITE, bg);
    lcd.setTextDatum(textdatum_t::middle_center);
    lcd.drawString(rl[i], RBX[i] + RBW / 2, RBY[i] + RBH / 2);
  }
  lcd.setTextDatum(textdatum_t::top_left);

  // counts
  int inRange = 0;
  for (int i = 0; i < acN; i++) { int px, py; float d; if (project(ac[i], px, py, d)) inRange++; }
  lcd.setTextColor(TFT_WHITE, TFT_BLACK);
  lcd.setCursor(PX + 4, 112);
  lcd.printf("In range: %d  (box: %d)", inRange, acN);

  // selected aircraft
  int sel = findSelected();
  if (sel >= 0) {
    const Aircraft& a = ac[sel];
    float x, y; toKm(a.lat, a.lon, x, y);
    float dist = sqrtf(x * x + y * y);
    float brg = atan2f(x, y) * RAD_TO_DEG; if (brg < 0) brg += 360;
    lcd.setFont(&fonts::DejaVu18);
    lcd.setTextColor(TFT_CYAN, TFT_BLACK);
    lcd.setCursor(PX + 4, 130);
    lcd.print(a.call);
    lcd.setFont(&fonts::DejaVu12);
    lcd.setTextColor(TFT_WHITE, TFT_BLACK);
    int ty = 156;
    lcd.setCursor(PX + 4, ty);      if (isnan(a.alt)) lcd.print("Alt   n/a");
                                    else lcd.printf("Alt   %.0f ft", a.alt * 3.28084f);
    lcd.setCursor(PX + 4, ty + 16); lcd.printf("Spd   %.0f kt", a.vel * 1.94384f);
    lcd.setCursor(PX + 4, ty + 32); lcd.printf("Hdg   %.0f deg", a.trk);
    lcd.setCursor(PX + 4, ty + 48); lcd.printf("V/S   %+.0f fpm", a.vr * 196.85f);
    lcd.setCursor(PX + 4, ty + 64); lcd.printf("Dist  %.1f km", dist);
    lcd.setCursor(PX + 4, ty + 80); lcd.printf("Brg   %.0f deg", brg);
    lcd.setTextColor(TFT_DARKGREY, TFT_BLACK);
    lcd.setCursor(PX + 4, ty + 96); lcd.printf("%s %s%s", a.icao, a.type, a.ground ? " gnd" : "");
  } else {
    lcd.setTextColor(TFT_LIGHTGREY, TFT_BLACK);
    lcd.setCursor(PX + 4, 140);
    lcd.print("Tap an aircraft");
  }

  // legend
  lcd.setTextColor(TFT_LIGHTGREY, TFT_BLACK);
  lcd.setCursor(PX + 4, 262);
  lcd.print("km:");
  const uint16_t lc[4] = {TFT_RED, TFT_YELLOW, TFT_GREEN, TFT_CYAN};
  const char* ll[4] = {"1.5", "4.5", "8", "8+"};
  for (int i = 0; i < 4; i++) {
    int x0 = PX + 30 + i * 34;
    lcd.fillCircle(x0 + 3, 269, 3, lc[i]);
    lcd.setCursor(x0 + 8, 262);
    lcd.print(ll[i]);
  }

  // update age and credits
  lcd.setTextColor(TFT_LIGHTGREY, TFT_BLACK);
  lcd.setCursor(PX + 4, 274);
  if (okMs == 0) lcd.print("no data yet");
  else lcd.printf("upd %us ago  adsb.lol", (unsigned)((millis() - okMs) / 1000));

  // refresh button
  lcd.fillRoundRect(RFX, RFY, RFW, RFH, 6, TFT_NAVY);
  lcd.setTextColor(TFT_WHITE, TFT_NAVY);
  lcd.setTextDatum(textdatum_t::middle_center);
  lcd.drawString("REFRESH", RFX + RFW / 2, RFY + RFH / 2);
  lcd.setTextDatum(textdatum_t::top_left);
}

// ---------------- touch ----------------
bool inRect(int x, int y, int rx, int ry, int rw, int rh) {
  return x >= rx && x <= rx + rw && y >= ry && y <= ry + rh;
}

void handleTap(int x, int y) {
  Serial.printf("tap %d,%d\n", x, y);
  for (int i = 0; i < 4; i++) {
    if (inRect(x, y, RBX[i], RBY[i], RBW, RBH)) { rangeIdx = i; panelDirty = true; return; }
  }
  if (inRect(x, y, RFX, RFY, RFW, RFH)) {
    forceRefresh = true;
    setStatus("refresh requested");
    panelDirty = true;
    return;
  }
  // radar tap: pick nearest visible aircraft within 26 px
  int best = -1; float bestD = 26 * 26;
  for (int i = 0; i < acN; i++) {
    int px, py; float d;
    if (!project(ac[i], px, py, d)) continue;
    float dx = (px + RADAR_X) - x, dy = (py + RADAR_Y) - y;
    float dd = dx * dx + dy * dy;
    if (dd < bestD) { bestD = dd; best = i; }
  }
  if (best >= 0) strlcpy(selIcao, ac[best].icao, sizeof(selIcao));
  else selIcao[0] = 0;
  panelDirty = true;
}

// ---------------- setup / loop ----------------
void setup() {
  Serial.begin(115200);
  mtx = xSemaphoreCreateMutex();

  // Directly pull GPIO 23 HIGH to ensure backlight illuminates
  pinMode(23, OUTPUT);
  digitalWrite(23, HIGH);

  // Initialize display
  lcd.init();
  lcd.wakeup();
  lcd.setRotation(SCREEN_ROTATION);
  lcd.setBrightness(255);

  // Visual hardware test pulse
  lcd.fillScreen(TFT_BLUE);
  delay(300);
  lcd.fillScreen(TFT_BLACK);

  lcd.setFont(&fonts::DejaVu18);
  lcd.setTextColor(TFT_WHITE, TFT_BLACK);
  lcd.setCursor(10, 10);
  lcd.print("Flight radar: connecting WiFi...");

  // Setup PSRAM radar sprite
  radar.setPsram(true);
  radar.setColorDepth(16);
  if (!radar.createSprite(2 * RC, 2 * RC)) {
    Serial.println("Sprite allocation failed!");
    lcd.setCursor(10, 40);
    lcd.setTextColor(TFT_RED, TFT_BLACK);
    lcd.print("sprite alloc failed (PSRAM?)");
    while (true) delay(1000);
  }

  // Connect WiFi
  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASS);
  uint32_t t0 = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - t0 < 20000) {
    delay(250);
  }

  lcd.fillScreen(TFT_BLACK);

  // Launch network task on Core 0
  xTaskCreatePinnedToCore(netTask, "net", 24576, NULL, 1, NULL, 0);
  drawPanel();
}

void loop() {
  static float sweep = 0;
  static uint32_t lastFrame = 0, lastPanel = 0;
  static bool wasTouching = false;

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
  if (touching && !wasTouching) handleTap(tx, ty);
  wasTouching = touching;

  if (millis() - lastFrame >= 50) {
    lastFrame = millis();
    sweep += 5; if (sweep >= 360) sweep -= 360;
    drawRadar(sweep);
  }

  if (panelDirty || millis() - lastPanel > 1000) {
    lastPanel = millis();
    drawPanel();
  }
}