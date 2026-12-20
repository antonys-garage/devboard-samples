/*
  WT32-SC01 v3.3 - Serial Video Player (MJPEG over Web Serial)
  Antony's Garage

  Pair with: video_sender.html (Chrome / Edge)

  Libraries : LovyanGFX
  Board     : ESP32 Dev Module
  Tools ->  Partition Scheme: pick one with FATFS
              16MB board : "16M Flash (3MB APP/9.9MB FATFS)"
              4MB board  : "Default 4MB with ffat (1.2MB APP/1.5MB FATFS)"
  Tools ->  USB CDC On Boot: n/a (uses the normal USB-serial chip)

  IMPORTANT: Serial is the data channel, so never Serial.print() debug text.
  BAUD here must match the baud selected in the web page.

  Modes
   - Stream : page sends frames live, device shows them (nothing stored)
   - Upload : page sends frames to flash, device loops them standalone
              (and auto-plays on every boot)
*/

#include <FFat.h>
#define LGFX_USE_V1
#include <LovyanGFX.hpp>

#define BAUD       921600      // match the web page (1500000 / 2000000 also work on most boards)
#define SCR_W      480
#define SCR_H      320
#define MAX_FRAME  30000       // bytes per JPEG frame
#define VIDEO_FILE "/video.mjpg"

#define PKT_ACK 0x06
// error codes (sent instead of ACK)
#define ERR_GENERIC 0x15
#define ERR_NOFS    0x11   // no FATFS partition / cannot open file
#define ERR_FULL    0x12   // storage full
#define ERR_WRITE   0x13   // flash write failed
#define ERR_RX      0x14   // bad/oversized/incomplete frame
#define ERR_NOVIDEO 0x16   // nothing stored

// ---------------- Display (WT32-SC01 v3.3) ----------------
class LGFX : public lgfx::LGFX_Device {
  lgfx::Panel_ST7796 _panel;
  lgfx::Bus_SPI      _bus;
  lgfx::Light_PWM    _light;
public:
  LGFX() {
    { auto c = _bus.config();
      c.spi_host = SPI2_HOST; c.spi_mode = 0;
      c.freq_write = 40000000; c.freq_read = 16000000;
      c.pin_sclk = 14; c.pin_mosi = 13; c.pin_miso = -1; c.pin_dc = 21;
      c.use_lock = true; c.dma_channel = SPI_DMA_CH_AUTO;
      _bus.config(c); _panel.setBus(&_bus); }
    { auto c = _panel.config();
      c.pin_cs = 15; c.pin_rst = 22; c.pin_busy = -1;
      c.panel_width = 320; c.panel_height = 480;
      c.offset_x = 0; c.offset_y = 0;
      c.readable = false; c.invert = false; c.rgb_order = false;
      c.dlen_16bit = false; c.bus_shared = false;
      _panel.config(c); }
    { auto c = _light.config();
      c.pin_bl = 23; c.invert = false; c.freq = 44100; c.pwm_channel = 7;
      _light.config(c); _panel.setLight(&_light); }
    setPanel(&_panel);
  }
};
LGFX tft;

// ---------------- State ----------------
uint8_t* fbuf;
File     vf;
bool     playing = false, uploading = false, fsOk = false;
uint8_t  vfps = 12;
uint32_t frameCount = 0;

inline void ack() { Serial.write(PKT_ACK); }
inline void nak(uint8_t code = ERR_GENERIC) { Serial.write(code); }

void message(const char* l1, const char* l2 = "") {
  tft.fillScreen(TFT_BLACK);
  tft.setTextColor(TFT_WHITE, TFT_BLACK);
  tft.setFont(&fonts::Font4);
  tft.setCursor(20, 120); tft.print(l1);
  tft.setFont(&fonts::Font2);
  tft.setTextColor(tft.color565(160, 160, 160), TFT_BLACK);
  tft.setCursor(20, 160); tft.print(l2);
}

bool readExact(uint8_t* b, size_t n, uint32_t timeoutMs = 2000) {
  size_t got = 0; uint32_t t = millis();
  while (got < n) {
    int a = Serial.available();
    if (a > 0) {
      got += Serial.readBytes(b + got, min((size_t)a, n - got));
      t = millis();
    } else if (millis() - t > timeoutMs) return false;
  }
  return true;
}

void drain(uint32_t n) {
  uint8_t tmp[256];
  while (n) { size_t c = min((uint32_t)sizeof(tmp), n); if (!readExact(tmp, c)) return; n -= c; }
}

bool startPlayback() {
  if (vf) vf.close();
  if (!FFat.exists(VIDEO_FILE)) return false;
  vf = FFat.open(VIDEO_FILE, "r");
  if (!vf || vf.size() < 8) return false;
  vfps = vf.read();
  if (vfps < 1 || vfps > 60) vfps = 12;
  playing = true;
  return true;
}

void closeUpload() {
  if (uploading) { vf.close(); uploading = false; }
}

void playFrame() {
  uint32_t t0 = micros();
  uint32_t len = 0;
  if (vf.read((uint8_t*)&len, 4) != 4 || len == 0 || len > MAX_FRAME ||
      vf.read(fbuf, len) != len) {
    vf.seek(1);                       // loop from first frame (byte 0 = fps)
    return;
  }
  tft.drawJpg(fbuf, len, 0, 0, SCR_W, SCR_H);
  uint32_t period = 1000000UL / vfps;
  uint32_t used = micros() - t0;
  if (used < period) delay((period - used) / 1000);
}

void handlePacket() {
  if (Serial.peek() != 0xAA) { Serial.read(); return; }       // resync
  uint8_t h[7];
  if (!readExact(h, 7)) return;
  if (h[1] != 0x55) return;
  uint8_t  type = h[2];
  uint32_t len  = h[3] | (h[4] << 8) | (h[5] << 16) | ((uint32_t)h[6] << 24);

  if (len > MAX_FRAME) { drain(len); nak(ERR_RX); return; }
  if (len && !readExact(fbuf, len)) { nak(ERR_RX); return; }

  switch (type) {
    case 'H':                                   // hello
      ack(); break;

    case 'Q': {                                 // query free storage: ACK + 4 bytes (LE)
      uint32_t f = fsOk ? FFat.freeBytes() : 0;
      uint8_t out[5] = { PKT_ACK, (uint8_t)f, (uint8_t)(f >> 8), (uint8_t)(f >> 16), (uint8_t)(f >> 24) };
      Serial.write(out, 5);
      break;
    }

    case 'S':                                   // show one frame (stream mode)
      playing = false; closeUpload();
      ack();                                    // ack first so the PC can send the next frame while we decode
      tft.drawJpg(fbuf, len, 0, 0, SCR_W, SCR_H);
      break;

    case 'B':                                   // begin upload: payload = fps
      playing = false; closeUpload();
      if (!fsOk) { nak(ERR_NOFS); break; }
      vf = FFat.open(VIDEO_FILE, FILE_WRITE);
      if (!vf || len < 1) { nak(ERR_NOFS); break; }
      vfps = fbuf[0];
      vf.write(vfps);
      uploading = true; frameCount = 0;
      message("Receiving video...", "keep the page open");
      ack(); break;

    case 'A': {                                 // append frame
      if (!uploading) { nak(ERR_NOFS); break; }
      if (FFat.freeBytes() < len + 4096) { closeUpload(); nak(ERR_FULL); break; }
      uint32_t l = len;
      if (vf.write((uint8_t*)&l, 4) != 4 || vf.write(fbuf, len) != len) { closeUpload(); nak(ERR_WRITE); break; }
      frameCount++;
      ack(); break;
    }

    case 'E':                                   // end upload -> loop playback
      closeUpload();
      ack();
      if (!startPlayback()) message("Playback failed", "no valid video file");
      break;

    case 'P':                                   // play stored video
      closeUpload();
      if (startPlayback()) ack(); else { nak(ERR_NOVIDEO); message("No stored video", "upload one first"); }
      break;

    case 'X':                                   // stop
      playing = false; closeUpload();
      ack();
      message("Stopped", "waiting for video...");
      break;

    default: nak();
  }
}

void setup() {
  Serial.setRxBufferSize(40000);
  Serial.begin(BAUD);
  tft.init();
  tft.setRotation(3);
  tft.setBrightness(220);
  fbuf = (uint8_t*)malloc(MAX_FRAME);
  if (!fbuf) { message("Out of memory", ""); while (1) delay(1000); }

  fsOk = FFat.begin(true);               // true = format if empty
  if (fsOk && startPlayback()) return;        // autoplay stored video on boot
  message("WT32-SC01 Video Player", fsOk ? "waiting for video_sender.html ..." : "no FATFS partition - stream mode only");
}

void loop() {
  if (Serial.available()) handlePacket();
  else if (playing) playFrame();
  else delay(2);
}
