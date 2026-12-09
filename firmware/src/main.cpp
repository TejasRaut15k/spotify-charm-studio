#include <Arduino.h>
#include <WiFi.h>
#include <WiFiMulti.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>
#include <TJpg_Decoder.h>
#include <TFT_eSPI.h>
#include <Preferences.h>
#if __has_include("esp32-hal-alloc-ble-mem.h")
#include "esp32-hal-alloc-ble-mem.h"
#endif
#include <NimBLEDevice.h>
#include <time.h>
#include <sys/time.h>

// -------------------------------------------------------------
// SPOTIFY DECK - STANDALONE BAG CHARM EDITION + BLE APP HUB
// Connects directly to Phone Hotspot / Wi-Fi
// Downloads song metadata & real album art from Spotify Web API
// Companion Android App connects via NimBLE for Wi-Fi, remote & tuning
// -------------------------------------------------------------

TFT_eSPI tft = TFT_eSPI();
WiFiMulti* wifiMulti = nullptr;
WiFiClientSecure secureClient;
Preferences prefs;

// BLE GATT UUIDs (must match the Android Companion App)
#define BLE_DEVICE_NAME  "SpotifyCharm"
#define BLE_SERVICE_UUID "4fafc201-1fb5-459e-8fcc-c5c9c331914b"
#define BLE_CMD_UUID     "beb5483e-36e1-4688-b7f5-ea07361b26a8"
#define BLE_STATUS_UUID  "cba1d466-344c-4be3-ab3f-189f80dd7518"

// Hardware Push Button Pins
#define PIN_BOOT_BTN   0   // On-board BOOT button: Play / Pause toggle
#define PIN_BTN_NEXT   13  // Next track
#define PIN_BTN_PREV   14  // Prev track

// Apple / iOS Dark Palette (RGB565)
#define COLOR_BG            0x2124  // #202024 Deep Charcoal / Slate
#define COLOR_CARD_BG       0x2945  // #2C2C30 Card
#define COLOR_TEXT_WHITE    0xFFFF  // Crisp White
#define COLOR_TEXT_MUTED    0x8C71  // #8E8E93 iOS Secondary Grey
#define COLOR_BAR_BG        0x39E7  // #3A3A3C Progress bar background
#define COLOR_BAR_FILL      0xE71C  // #E5E5EA Bright Silver / White
#define COLOR_SPOTIFY_GREEN 0x1DB9  // Spotify Accent Green

// Layout (Landscape 320 x 240) for the 2.4-inch ST7789 TFT
#define SCREEN_W 320
#define SCREEN_H 240

// Album artwork on the left
#define ART_SIZE 156
#define ART_X 16
#define ART_Y 42
#define ART_RADIUS 8

// Track information and controls on the right
#define RIGHT_X 190
#define RIGHT_W (SCREEN_W - RIGHT_X - 12)
#define RIGHT_CX (RIGHT_X + RIGHT_W / 2)

// Status line (shown between the controls and the progress bar)
#define STATUS_Y 158

// Track State
struct TrackState {
  String title = "Not Playing";
  String artist = "Waiting";
  String album = "";
  String artUrl = "";
  String phoneArtUrl = "";
  int durationSec = 240;
  int progressSec = 0;
  bool isPlaying = false;
  bool hasArt = false;
  uint8_t artJpgScale = 2;
  uint32_t lastLocalTick = 0;
} track;

// Button debounce
unsigned long lastBootPress = 0;
unsigned long lastNextPress = 0;
unsigned long lastPrevPress = 0;
const unsigned long DEBOUNCE_MS = 400;

// Marquee scroll
int titleScrollOffset = 0;
unsigned long lastScrollTime = 0;
int scrollPauseCount = 0;
const int TITLE_WINDOW_CHARS = 14;

// Spotify API State & Tunable NVS Config
String accessToken = "";
unsigned long tokenExpiresAt = 0;
unsigned long nextPollAt = 0;                // Scheduled time for the next poll
unsigned long artRetryAt = 0;                // Earliest time to retry a failed artwork download
bool noDevice = false;                       // True when Spotify reports no active device
bool wifiWasUp = false;                      // Tracks Wi-Fi state changes
int lastHttpCode = 0;                        // Last Spotify HTTP code for app diagnostics

struct ThemePalette {
  uint16_t bg;
  uint16_t card;
  uint16_t text;
  uint16_t muted;
  uint16_t barBg;
  uint16_t barFill;
};

ThemePalette pal = {
  COLOR_BG,
  COLOR_CARD_BG,
  COLOR_TEXT_WHITE,
  COLOR_TEXT_MUTED,
  COLOR_BAR_BG,
  COLOR_BAR_FILL
};

struct CharmConfig {
  String ssid1 = "";
  String pass1 = "";
  String ssid2 = "";
  String pass2 = "";
  uint8_t themeId = 0; // 0..6 presets, 7=Custom
  String accentHex = "#1DB954";
  String bgHex = "#202024";
  String cardHex = "#2C2C30";
  String txtHex = "#FFFFFF";
  uint16_t accent565 = COLOR_SPOTIFY_GREEN;
  uint16_t scrollMs = 350;
  uint16_t pollMs = 2000;
  int8_t txDbm = 8; // 8 -> WIFI_POWER_8_5dBm default
  bool accentBar = true;
  bool clockIdle = true;
  long tzOffsetSec = 19800; // Default IST (+05:30); overridden by phone app sync
  String pin = "1234";      // 4-6 digit Charm PIN (saved in NVS)
} cfg;

bool clockModeActive = false;
int lastClockMinute = -1;
bool timeSynced = false;

// BLE State (thread-safe handoff from NimBLE callback -> Arduino loop)
NimBLEServer* pBleServer = nullptr;
NimBLECharacteristic* pStatusChar = nullptr;
portMUX_TYPE bleMux = portMUX_INITIALIZER_UNLOCKED;
String pendingBleCmd = "";
volatile bool bleClientConnected = false;
volatile bool blePushRequested = false;
volatile bool bleAuthed = false;
volatile unsigned long bleConnectedAt = 0;
unsigned long lastBleNotifyAt = 0;
unsigned long bootHoldStart = 0;
bool bootLongHandled = false;

uint16_t hexToRgb565(const String& hex) {
  if (hex.length() != 7 || hex[0] != '#') return COLOR_SPOTIFY_GREEN;
  long val = strtol(hex.c_str() + 1, nullptr, 16);
  uint8_t r = (val >> 16) & 0xFF;
  uint8_t g = (val >> 8) & 0xFF;
  uint8_t b = val & 0xFF;
  return tft.color565(r, g, b);
}

void applyThemePack(uint8_t id) {
  cfg.themeId = (id <= 7) ? id : 0;
  switch (cfg.themeId) {
    case 1: // AMOLED Neon
      pal = {0x0000, 0x10A3, 0xFFFF, 0x738E, 0x2124, 0xE71C};
      break;
    case 2: // Midnight Violet
      pal = {0x1064, 0x18C7, 0xF79F, 0xA45F, 0x292A, 0xDF1F};
      break;
    case 3: // Sunset Synth
      pal = {0x1882, 0x28C3, 0xFFBE, 0xFDE9, 0x4145, 0xFEB5};
      break;
    case 4: // Paper Light
      pal = {0xF7BE, 0xE73C, 0x1082, 0x4A69, 0xCE79, 0x31C7};
      break;
    case 5: // Ocean Deep
      pal = {0x08B5, 0x1128, 0xF7DF, 0x7E9F, 0x19CB, 0xBF3F};
      break;
    case 6: // Emerald Forest
      pal = {0x08C2, 0x1144, 0xEFBF, 0x6F37, 0x1A06, 0xA79A};
      break;
    case 7: // Custom user colors
      pal = {
        hexToRgb565(cfg.bgHex),
        hexToRgb565(cfg.cardHex),
        hexToRgb565(cfg.txtHex),
        COLOR_TEXT_MUTED,
        hexToRgb565(cfg.cardHex),
        hexToRgb565(cfg.txtHex)
      };
      break;
    default: // 0: iOS Dark
      pal = {COLOR_BG, COLOR_CARD_BG, COLOR_TEXT_WHITE, COLOR_TEXT_MUTED, COLOR_BAR_BG, COLOR_BAR_FILL};
      break;
  }
}

void applyTxPower(int8_t dbm) {
  wifi_power_t pwr = WIFI_POWER_8_5dBm;
  if (dbm <= 2) pwr = WIFI_POWER_2dBm;
  else if (dbm <= 5) pwr = WIFI_POWER_5dBm;
  else if (dbm <= 7) pwr = WIFI_POWER_7dBm;
  else if (dbm <= 9) pwr = WIFI_POWER_8_5dBm;
  else pwr = WIFI_POWER_11dBm;
  WiFi.setTxPower(pwr);
}

void loadConfig() {
  prefs.begin("charm", true);
  if (prefs.isKey("s1")) cfg.ssid1 = prefs.getString("s1", "");
  if (prefs.isKey("p1")) cfg.pass1 = prefs.getString("p1", "");
  if (prefs.isKey("s2")) cfg.ssid2 = prefs.getString("s2", "");
  if (prefs.isKey("p2")) cfg.pass2 = prefs.getString("p2", "");
  if (prefs.isKey("tok")) accessToken = prefs.getString("tok", "");
  cfg.themeId = prefs.getUChar("theme", 0);
  cfg.accentHex = prefs.getString("accent", "#1DB954");
  cfg.bgHex = prefs.getString("bg", "#202024");
  cfg.cardHex = prefs.getString("card", "#2C2C30");
  cfg.txtHex = prefs.getString("txt", "#FFFFFF");
  cfg.scrollMs = constrain((int)prefs.getUShort("scroll", 350), 120, 800);
  cfg.pollMs = constrain((int)prefs.getUShort("poll", 2000), 1000, 5000);
  cfg.txDbm = constrain((int)prefs.getChar("tx", 8), 2, 11);
  cfg.accentBar = prefs.getBool("abar", true);
  cfg.clockIdle = prefs.getBool("clk", true);
  cfg.tzOffsetSec = prefs.getLong("tz", 19800);
  cfg.pin = prefs.getString("pin", "1234");
  prefs.end();
  applyThemePack(cfg.themeId);
  cfg.accent565 = hexToRgb565(cfg.accentHex);
}

void saveWifiSlot(int slot, const String& ssid, const String& pass) {
  prefs.begin("charm", false);
  if (slot == 2) {
    cfg.ssid2 = ssid;
    cfg.pass2 = pass;
    prefs.putString("s2", ssid);
    prefs.putString("p2", pass);
  } else {
    cfg.ssid1 = ssid;
    cfg.pass1 = pass;
    prefs.putString("s1", ssid);
    prefs.putString("p1", pass);
  }
  prefs.end();
}

void saveTuning() {
  prefs.begin("charm", false);
  prefs.putUChar("theme", cfg.themeId);
  prefs.putString("accent", cfg.accentHex);
  prefs.putString("bg", cfg.bgHex);
  prefs.putString("card", cfg.cardHex);
  prefs.putString("txt", cfg.txtHex);
  prefs.putUShort("scroll", cfg.scrollMs);
  prefs.putUShort("poll", cfg.pollMs);
  prefs.putChar("tx", cfg.txDbm);
  prefs.putBool("abar", cfg.accentBar);
  prefs.putBool("clk", cfg.clockIdle);
  prefs.putLong("tz", cfg.tzOffsetSec);
  prefs.putString("pin", cfg.pin);
  prefs.end();
}

void reloadWifiNetworks() {
  WiFi.disconnect(false);
  delete wifiMulti;
  wifiMulti = new WiFiMulti();
  if (cfg.ssid1.length() > 0) wifiMulti->addAP(cfg.ssid1.c_str(), cfg.pass1.c_str());
  if (cfg.ssid2.length() > 0) wifiMulti->addAP(cfg.ssid2.c_str(), cfg.pass2.c_str());
}

class CharmServerCallbacks : public NimBLEServerCallbacks {
  void onConnect(NimBLEServer* pServer) override {
    bleClientConnected = true;
    bleAuthed = false;
    bleConnectedAt = millis();
    lastBleNotifyAt = millis(); // Wait before first notify so Android finishes GATT setup cleanly
  }
  void onDisconnect(NimBLEServer* pServer) override {
    bleClientConnected = (pServer->getConnectedCount() > 0);
    if (!bleClientConnected) {
      bleAuthed = false;
    }
    NimBLEDevice::startAdvertising();
  }
};

class CharmCmdCallbacks : public NimBLECharacteristicCallbacks {
  void onWrite(NimBLECharacteristic* pCharacteristic) override {
    std::string val = pCharacteristic->getValue();
    if (val.empty()) return;
    portENTER_CRITICAL(&bleMux);
    pendingBleCmd = String(val.c_str());
    portEXIT_CRITICAL(&bleMux);
  }
};

void kickAllBleClients() {
  if (!pBleServer) return;
  std::vector<uint16_t> peers = pBleServer->getPeerDevices();
  for (uint16_t connId : peers) {
    pBleServer->disconnect(connId);
  }
  bleClientConnected = false;
  bleAuthed = false;
  NimBLEDevice::startAdvertising();
  Serial.println("[BLE] Disconnected all clients & restarted advertising");
}

void initBLE() {
  NimBLEDevice::init(BLE_DEVICE_NAME);
  // Disable OS-level bonding so switching between laptop and Android never breaks GATT
  NimBLEDevice::setSecurityAuth(false, false, false);
  NimBLEDevice::setPower(ESP_PWR_LVL_P3);
  NimBLEDevice::setMTU(512);

  pBleServer = NimBLEDevice::createServer();
  pBleServer->setCallbacks(new CharmServerCallbacks());
  pBleServer->advertiseOnDisconnect(true);

  NimBLEService* pService = pBleServer->createService(BLE_SERVICE_UUID);
  NimBLECharacteristic* pCmdChar = pService->createCharacteristic(
    BLE_CMD_UUID,
    NIMBLE_PROPERTY::WRITE | NIMBLE_PROPERTY::WRITE_NR
  );
  pCmdChar->setCallbacks(new CharmCmdCallbacks());

  pStatusChar = pService->createCharacteristic(
    BLE_STATUS_UUID,
    NIMBLE_PROPERTY::READ | NIMBLE_PROPERTY::NOTIFY
  );
  pStatusChar->setValue("{\"boot\":true}");
  pService->start();

  NimBLEAdvertising* pAdv = NimBLEDevice::getAdvertising();
  pAdv->addServiceUUID(BLE_SERVICE_UUID);
  pAdv->setScanResponse(true);
  NimBLEDevice::startAdvertising();
  Serial.println("[BLE] Advertising as SpotifyCharm");
}

// TJpg_Decoder output callback
bool tft_output(int16_t x, int16_t y, uint16_t w, uint16_t h, uint16_t* bitmap) {
  if (y >= tft.height()) return 0;
  tft.pushImage(x, y, w, h, bitmap);
  return 1;
}

// Clip the 4 corners of the album art to make it smoothly rounded
void roundArtworkCorners() {
  int x = ART_X;
  int y = ART_Y;
  int s = ART_SIZE;
  int r = ART_RADIUS;

  tft.fillRect(x, y, r, 1, pal.bg);
  tft.fillRect(x, y + 1, r - 1, 1, pal.bg);
  tft.fillRect(x, y + 2, r - 2, 1, pal.bg);
  tft.fillRect(x, y + 3, r - 3, 1, pal.bg);

  tft.fillRect(x + s - r, y, r, 1, pal.bg);
  tft.fillRect(x + s - r + 1, y + 1, r - 1, 1, pal.bg);
  tft.fillRect(x + s - r + 2, y + 2, r - 2, 1, pal.bg);
  tft.fillRect(x + s - r + 3, y + 3, r - 3, 1, pal.bg);

  tft.fillRect(x, y + s - 1, r, 1, pal.bg);
  tft.fillRect(x, y + s - 2, r - 1, 1, pal.bg);
  tft.fillRect(x, y + s - 3, r - 2, 1, pal.bg);
  tft.fillRect(x, y + s - 4, r - 3, 1, pal.bg);

  tft.fillRect(x + s - r, y + s - 1, r, 1, pal.bg);
  tft.fillRect(x + s - r + 1, y + s - 2, r - 1, 1, pal.bg);
  tft.fillRect(x + s - r + 2, y + s - 3, r - 2, 1, pal.bg);
  tft.fillRect(x + s - r + 3, y + s - 4, r - 3, 1, pal.bg);
}

// Draw default sleek placeholder art (vinyl record)
void drawDefaultArtwork() {
  tft.fillRoundRect(ART_X, ART_Y, ART_SIZE, ART_SIZE, ART_RADIUS, pal.card);

  int cx = ART_X + ART_SIZE / 2;
  int cy = ART_Y + ART_SIZE / 2;
  tft.fillCircle(cx, cy, 48, 0x18C3);
  tft.drawCircle(cx, cy, 48, 0x31E7);
  tft.drawCircle(cx, cy, 30, pal.bg);
  tft.fillCircle(cx, cy, 12, pal.muted);
  tft.fillCircle(cx, cy, 4, TFT_BLACK);
}

// Draw top icons (Subtle speaker & Wi-Fi indicator)
void drawTopIcons() {
  if (clockModeActive) {
    tft.fillRect(16, 8, SCREEN_W - 24, 24, pal.bg);
    tft.setTextColor(pal.muted, pal.bg);
    tft.drawString("STANDBY CLOCK", 16, 14, 1);
  } else {
    tft.fillRect(RIGHT_X, 8, RIGHT_W + 4, 24, pal.bg);
    tft.setTextColor(pal.muted, pal.bg);
    tft.drawString("NOW PLAYING", RIGHT_X, 14, 1);
  }

  // BLE indicator dot (accent when companion app is connected)
  int bx = 262;
  int by = 14;
  if (bleClientConnected) {
    tft.fillCircle(bx, by + 5, 3, cfg.accent565);
  }

  // Speaker icon
  int sx = 276;
  int sy = 14;
  tft.fillRect(sx, sy + 2, 3, 4, pal.muted);
  tft.fillTriangle(sx + 3, sy + 2, sx + 3, sy + 5,
                   sx + 6, sy + 1, pal.muted);
  tft.fillTriangle(sx + 3, sy + 5, sx + 6, sy + 1,
                   sx + 6, sy + 6, pal.muted);
  tft.drawPixel(sx + 8, sy + 2, pal.muted);
  tft.drawPixel(sx + 8, sy + 3, pal.muted);
  tft.drawPixel(sx + 8, sy + 4, pal.muted);
  tft.drawPixel(sx + 8, sy + 5, pal.muted);

  // Wi-Fi indicator
  int wx = 298;
  int wy = 14;
  uint16_t wifiCol = (WiFi.status() == WL_CONNECTED)
                       ? cfg.accent565
                       : pal.muted;
  tft.fillCircle(wx + 2, wy + 5, 2, wifiCol);
  tft.drawCircle(wx + 2, wy + 5, 4, wifiCol);
}

// Draw a string centred in the right-hand column
void drawCenteredLine(const String& s, int y, uint8_t font) {
  int tw = tft.textWidth(s, font);
  int tx = RIGHT_CX - (tw / 2);
  if (tx < RIGHT_X) tx = RIGHT_X;
  tft.drawString(s, tx, y, font);
}

// Draw Song Title (clean, centered, with marquee scrolling if long)
void drawTrackTitle() {
  if (clockModeActive) return;
  String fullTitle = track.title;
  String displayTitle = fullTitle;

  if (fullTitle.length() > TITLE_WINDOW_CHARS) {
    int maxOffset = fullTitle.length() - TITLE_WINDOW_CHARS;
    int curOffset = min(titleScrollOffset, maxOffset);
    displayTitle = fullTitle.substring(curOffset,
                                       curOffset + TITLE_WINDOW_CHARS);
  }

  // Keep the title inside the right-hand column, even for wide characters.
  while (displayTitle.length() > 1 &&
         tft.textWidth(displayTitle, 2) > RIGHT_W - 8) {
    displayTitle.remove(displayTitle.length() - 1);
  }

  tft.fillRect(RIGHT_X, 44, RIGHT_W + 4, 30, pal.bg);
  tft.setTextColor(pal.text, pal.bg);
  drawCenteredLine(displayTitle, 50, 2);
}

// Draw Artist Name (clean, centered, muted grey)
void drawArtist() {
  if (clockModeActive) return;
  tft.fillRect(RIGHT_X, 78, RIGHT_W + 4, 24, pal.bg);
  tft.setTextColor(pal.muted, pal.bg);

  String displayArtist = track.artist;
  while (displayArtist.length() > 1 &&
         tft.textWidth(displayArtist, 2) > RIGHT_W - 8) {
    displayArtist.remove(displayArtist.length() - 1);
  }
  drawCenteredLine(displayArtist, 82, 2);
}

// Draw Media Controls: <<  || (or >)  >>
void drawControls() {
  if (clockModeActive) return;
  const int cy = 139;
  tft.fillRect(RIGHT_X, cy - 16, RIGHT_W + 4, 32, pal.bg);

  // Previous track
  const int px = RIGHT_X + 14;
  tft.fillTriangle(px + 4, cy - 6, px + 4, cy + 6,
                   px, cy, pal.text);
  tft.fillTriangle(px + 10, cy - 6, px + 10, cy + 6,
                   px + 6, cy, pal.text);

  // Play / pause
  const int cx = RIGHT_CX;
  if (track.isPlaying) {
    tft.fillRoundRect(cx - 6, cy - 10, 4, 20, 1, pal.text);
    tft.fillRoundRect(cx + 3, cy - 10, 4, 20, 1, pal.text);
  } else {
    tft.fillTriangle(cx - 5, cy - 10, cx - 5, cy + 10,
                     cx + 10, cy, pal.text);
  }

  // Next track
  const int nx = RIGHT_X + RIGHT_W - 20;
  tft.fillTriangle(nx, cy - 6, nx, cy + 6,
                   nx + 5, cy, pal.text);
  tft.fillTriangle(nx + 6, cy - 6, nx + 6, cy + 6,
                   nx + 11, cy, pal.text);
}

// Format seconds into M:SS or -M:SS
String formatTime(int sec, bool negative = false) {
  if (sec < 0) sec = 0;
  int m = sec / 60;
  int s = sec % 60;
  char buf[16];
  if (negative) {
    snprintf(buf, sizeof(buf), "-%d:%02d", m, s);
  } else {
    snprintf(buf, sizeof(buf), "%d:%02d", m, s);
  }
  return String(buf);
}

// Draw Progress Bar and Timers (Elapsed & -Remaining)
void drawProgress() {
  if (clockModeActive) return;
  const int barX = RIGHT_X + 5;
  const int barY = 184;
  const int barW = RIGHT_W - 10;
  const int barH = 5;

  tft.fillRoundRect(barX, barY, barW, barH, 2, pal.barBg);

  if (track.durationSec > 0) {
    int fillW = (track.progressSec * barW) / track.durationSec;
    if (fillW > barW) fillW = barW;
    if (fillW > 0) {
      uint16_t barCol = cfg.accentBar ? cfg.accent565 : pal.barFill;
      tft.fillRoundRect(barX, barY, fillW, barH, 2, barCol);
    }
  }

  tft.fillRect(barX - 2, 194, barW + 6, 18, pal.bg);
  tft.setTextColor(pal.muted, pal.bg);
  tft.drawString(formatTime(track.progressSec), barX, 197, 1);

  int remainSec = track.durationSec - track.progressSec;
  if (remainSec < 0) remainSec = 0;

  String remStr = formatTime(remainSec, true);
  int rw = tft.textWidth(remStr, 1);
  tft.drawString(remStr, barX + barW - rw, 197, 1);
}

// Draw the "No device connected / Searching..." status line
void drawStatus() {
  if (clockModeActive) return;
  tft.fillRect(RIGHT_X, STATUS_Y, RIGHT_W + 4, 22, pal.bg);
  if (!noDevice) return;

  tft.setTextColor(pal.muted, pal.bg);
  drawCenteredLine("No device connected", STATUS_Y, 1);
  drawCenteredLine("Searching...", STATUS_Y + 11, 1);
}

// Turn the no-device state on or off, redrawing only when it changes
void setNoDevice(bool value) {
  if (noDevice == value) return;
  noDevice = value;
  drawStatus();
}

void drawClockScreen(bool fullRedraw) {
  if (fullRedraw) {
    tft.fillScreen(pal.bg);
    drawTopIcons();
    tft.fillRoundRect(20, 40, SCREEN_W - 40, 150, 12, pal.card);
    tft.drawRoundRect(20, 40, SCREEN_W - 40, 150, 12, cfg.accent565);
  }

  time_t nowSec = time(nullptr);
  bool hasValidTime = (nowSec > 1700000000);
  struct tm tmLocal;
  if (hasValidTime) {
    nowSec += cfg.tzOffsetSec;
    gmtime_r(&nowSec, &tmLocal);
    timeSynced = true;
  }

  // Clear interior of hero clock card
  tft.fillRect(28, 50, SCREEN_W - 56, 130, pal.card);

  if (hasValidTime) {
    int hour24 = tmLocal.tm_hour;
    bool isPm = (hour24 >= 12);
    int hour12 = hour24 % 12;
    if (hour12 == 0) hour12 = 12;

    char timeBuf[10];
    snprintf(timeBuf, sizeof(timeBuf), "%02d:%02d", hour12, tmLocal.tm_min);

    int tw = tft.textWidth(timeBuf, 7);
    int tx = (SCREEN_W - tw) / 2 - 14;
    tft.setTextColor(pal.text, pal.card);
    tft.drawString(timeBuf, tx, 64, 7);

    tft.setTextColor(cfg.accent565, pal.card);
    tft.drawString(isPm ? "PM" : "AM", tx + tw + 8, 92, 4);

    static const char* DAYS[] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
    static const char* MONTHS[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
    char dateBuf[32];
    snprintf(dateBuf, sizeof(dateBuf), "%s, %02d %s %04d",
             DAYS[tmLocal.tm_wday % 7], tmLocal.tm_mday,
             MONTHS[tmLocal.tm_mon % 12], tmLocal.tm_year + 1900);
    int dw = tft.textWidth(dateBuf, 4);
    tft.setTextColor(pal.muted, pal.card);
    tft.drawString(dateBuf, (SCREEN_W - dw) / 2, 136, 4);

    lastClockMinute = tmLocal.tm_min;
  } else {
    tft.setTextColor(pal.text, pal.card);
    int tw = tft.textWidth("--:--", 7);
    tft.drawString("--:--", (SCREEN_W - tw) / 2, 68, 7);
    tft.setTextColor(pal.muted, pal.card);
    const char* waitMsg = "Syncing time via Wi-Fi / App...";
    int mw = tft.textWidth(waitMsg, 2);
    tft.drawString(waitMsg, (SCREEN_W - mw) / 2, 138, 2);
  }

  // Bottom status line
  tft.fillRect(20, 200, SCREEN_W - 40, 28, pal.bg);
  tft.setTextColor(pal.muted, pal.bg);
  String foot = (WiFi.status() == WL_CONNECTED)
                  ? ("Spotify Idle  |  " + WiFi.SSID())
                  : "Offline  |  Pair SpotifyCharm App";
  int fw = tft.textWidth(foot, 2);
  if (fw > SCREEN_W - 24) {
    foot = (WiFi.status() == WL_CONNECTED) ? "Spotify Idle" : "Offline • Pair App";
    fw = tft.textWidth(foot, 2);
  }
  tft.drawString(foot, (SCREEN_W - fw) / 2, 206, 2);
}

void setClockMode(bool active) {
  if (clockModeActive == active) return;
  clockModeActive = active;
  lastClockMinute = -1;
  if (clockModeActive) {
    drawClockScreen(true);
  } else {
    track.hasArt = false;
    track.artUrl = "";
    tft.fillScreen(pal.bg);
    drawDefaultArtwork();
    drawTopIcons();
    drawTrackTitle();
    drawArtist();
    drawControls();
    drawStatus();
    drawProgress();
  }
}

// Render complete standby / player UI
void renderFullUI() {
  if (clockModeActive) {
    drawClockScreen(true);
    return;
  }
  tft.fillScreen(pal.bg);
  if (!track.hasArt) {
    drawDefaultArtwork();
  }
  drawTopIcons();
  titleScrollOffset = 0;
  scrollPauseCount = 0;
  drawTrackTitle();
  drawArtist();
  drawControls();
  drawStatus();
  drawProgress();
}

// Download JPEG album art from URL and draw on screen.
// Returns true on success. On failure the placeholder is drawn.
bool downloadAndDrawArtwork(const String& url) {
  if (url.length() == 0) {
    track.hasArt = false;
    drawDefaultArtwork();
    return true;
  }

  Serial.println("[Art] Downloading JPEG: " + url);
  HTTPClient http;
  http.setTimeout(8000);
  http.setUserAgent("ESP32-SpotifyDeck/1.0");
  http.begin(secureClient, url);
  int httpCode = http.GET();

  bool ok = false;

  if (httpCode == 200) {
    int len = http.getSize();
    if (len > 0 && len < 48000) {
      uint8_t* buf = (uint8_t*)malloc(len);
      if (buf) {
        WiFiClient* stream = http.getStreamPtr();
        int bytesRead = 0;
        unsigned long startWait = millis();
        while (bytesRead < len && (millis() - startWait < 4000)) {
          if (stream->available()) {
            int r = stream->readBytes((char*)(buf + bytesRead), len - bytesRead);
            if (r > 0) bytesRead += r;
          } else {
            delay(5);
          }
        }

        if (bytesRead >= len) {
          tft.fillRoundRect(ART_X, ART_Y, ART_SIZE, ART_SIZE, ART_RADIUS, COLOR_CARD_BG);
          TJpgDec.setJpgScale(track.artJpgScale);
          TJpgDec.drawJpg(ART_X + 3, ART_Y + 3, buf, len);
          roundArtworkCorners();
          ok = true;
          Serial.println("[Art] Successfully rendered album cover!");
        } else {
          Serial.printf("[Art] Incomplete read: %d of %d bytes\n", bytesRead, len);
        }
        free(buf);
      }
    } else {
      Serial.printf("[Art] Unsupported size: %d bytes\n", len);
    }
  } else {
    Serial.printf("[Art] Failed, HTTP: %d\n", httpCode);
  }
  http.end();

  track.hasArt = ok;
  if (!ok) drawDefaultArtwork();
  return ok;
}

// Load saved access token from NVS flash (no hardcoded credentials)
bool loadStoredToken() {
  prefs.begin("charm", true);
  String tok = prefs.getString("tok", "");
  prefs.end();
  if (tok.length() > 0) {
    accessToken = tok;
    return true;
  }
  return false;
}

// Poll Spotify currently playing endpoint
void pollSpotify() {
  if (WiFi.status() != WL_CONNECTED) return;

  if (accessToken.length() == 0 && !loadStoredToken()) {
    return;
  }

  HTTPClient http;
  http.setTimeout(8000);
  http.setUserAgent("ESP32-SpotifyDeck/1.0");
  http.begin(secureClient, "https://api.spotify.com/v1/me/player");
  http.addHeader("Authorization", "Bearer " + accessToken);

  int httpCode = http.GET();
  lastHttpCode = httpCode;

  if (httpCode == 204) {
    // Nothing currently playing
    http.end();
    if (track.title != "Not Playing") {
      track.title = "Not Playing";
      track.artist = "Waiting";
      track.album = "";
      track.isPlaying = false;
      track.hasArt = false;
      track.artUrl = "";
      track.phoneArtUrl = "";
      if (cfg.clockIdle) {
        setClockMode(true);
      } else {
        renderFullUI();
      }
      blePushRequested = true;
    } else if (cfg.clockIdle && !clockModeActive) {
      setClockMode(true);
    }
    return;
  }

  if (httpCode == 200) {
    WiFiClient* stream = http.getStreamPtr();
    JsonDocument doc;
    JsonDocument filter;
    filter["is_playing"] = true;
    filter["progress_ms"] = true;
    filter["item"]["name"] = true;
    filter["item"]["duration_ms"] = true;
    filter["item"]["artists"][0]["name"] = true;
    filter["item"]["album"]["name"] = true;
    filter["item"]["album"]["images"][2]["url"] = true;
    filter["item"]["album"]["images"][1]["url"] = true;
    filter["item"]["album"]["images"][0]["url"] = true;

    DeserializationError err = deserializeJson(doc, *stream, DeserializationOption::Filter(filter));

    // Release the shared TLS connection before any artwork download
    http.end();

    if (!err) {
      setNoDevice(false);
      if (clockModeActive) {
        setClockMode(false);
      }

      String newTitle = doc["item"]["name"] | "Unknown Track";
      String newArtist = doc["item"]["artists"][0]["name"] | "Unknown Artist";
      String newAlbum = doc["item"]["album"]["name"] | "";
      int newDuration = (doc["item"]["duration_ms"] | 240000) / 1000;
      int newProgress = (doc["progress_ms"] | 0) / 1000;
      bool newIsPlaying = doc["is_playing"] | false;

      // Prefer Spotify's 300x300 image and decode it to about 150x150.
      // Fall back to 640x640 (scale 4) or 64x64 (scale 1) when needed.
      String newArtUrl = "";
      uint8_t newArtScale = 2;

      if (doc["item"]["album"]["images"][1]["url"]) {
        newArtUrl = doc["item"]["album"]["images"][1]["url"].as<String>();
        newArtScale = 2;
      } else if (doc["item"]["album"]["images"][0]["url"]) {
        newArtUrl = doc["item"]["album"]["images"][0]["url"].as<String>();
        newArtScale = 4;
      } else if (doc["item"]["album"]["images"][2]["url"]) {
        newArtUrl = doc["item"]["album"]["images"][2]["url"].as<String>();
        newArtScale = 1;
      }

      bool trackChanged = (newTitle != track.title || newArtist != track.artist);
      bool artChanged = (newArtUrl != track.artUrl);
      bool stateChanged = (newIsPlaying != track.isPlaying);

      track.title = newTitle;
      track.artist = newArtist;
      track.album = newAlbum;
      track.phoneArtUrl = newArtUrl;
      track.durationSec = newDuration;
      track.progressSec = newProgress;
      track.isPlaying = newIsPlaying;
      track.lastLocalTick = millis();

      if (trackChanged) {
        Serial.printf("[Track] '%s' - %s\n", track.title.c_str(), track.artist.c_str());
        titleScrollOffset = 0;
        scrollPauseCount = 0;
        drawTrackTitle();
        drawArtist();
        drawControls();
        drawProgress();
        blePushRequested = true;
      } else {
        if (stateChanged) {
          drawControls();
          blePushRequested = true;
        }
        drawProgress();
      }

      // Artwork is handled separately from the text so a failed download
      // is retried on a later poll (after a short delay), not dropped.
      if (artChanged && millis() >= artRetryAt) {
        track.artUrl = newArtUrl;
        track.artJpgScale = newArtScale;
        if (!downloadAndDrawArtwork(newArtUrl)) {
          track.artUrl = "";            // Forces a retry on the next poll
          artRetryAt = millis() + 5000; // Wait 5 s before retrying
        }
      }
    }
    return;
  }

  // Any other status: close the connection, then handle the error
  http.end();

  if (httpCode == 401) {
    Serial.println("[Spotify] 401 unauthorized");
  } else {
    Serial.printf("[Spotify] Poll response: %d\n", httpCode);
  }
}

// Send a playback command once and return the HTTP status
int doSpotifyRequest(const char* method, const String& url) {
  HTTPClient http;
  http.setTimeout(5000);
  http.setUserAgent("ESP32-SpotifyDeck/1.0");
  http.begin(secureClient, url);
  http.addHeader("Authorization", "Bearer " + accessToken);
  http.addHeader("Content-Length", "0"); // Spotify rejects bodiless PUT/POST without it

  int code = (strcmp(method, "PUT") == 0) ? http.PUT("") : http.POST("");
  http.end();
  return code;
}

// Send playback command to Spotify (play, pause, next, previous).
int sendSpotifyCommand(const char* endpoint, const char* method) {
  if (WiFi.status() != WL_CONNECTED || accessToken.length() == 0) return -1;

  String url = String("https://api.spotify.com/v1/me/player/") + endpoint;
  int code = doSpotifyRequest(method, url);

  lastHttpCode = code;
  blePushRequested = true;
  Serial.printf("[Cmd] %s -> %d\n", endpoint, code);
  return code;
}

// After a command, poll soon so the screen catches up without blocking
void handleCommandResult(int code) {
  if (code == 404) setNoDevice(true); // Spotify: no active device
  nextPollAt = millis() + 400;
}

// Check push buttons (BOOT short tap = Play/Pause; BOOT hold 2s = Reset/Kick BLE pair)
void checkButtons() {
  unsigned long now = millis();

  // 1. BOOT Button (GPIO 0, active LOW)
  if (digitalRead(PIN_BOOT_BTN) == LOW) {
    if (bootHoldStart == 0) {
      bootHoldStart = now;
      bootLongHandled = false;
    } else if (!bootLongHandled && (now - bootHoldStart >= 2000)) {
      bootLongHandled = true;
      kickAllBleClients();
      drawTopIcons();
    }
  } else if (bootHoldStart != 0) {
    if (!bootLongHandled && (now - bootHoldStart >= 40) && (now - lastBootPress > DEBOUNCE_MS)) {
      lastBootPress = now;
      bool wantPlay = !track.isPlaying;
      int code = sendSpotifyCommand(wantPlay ? "play" : "pause", "PUT");
      if (code == 200 || code == 204) {
        track.isPlaying = wantPlay;
        drawControls();
      }
      handleCommandResult(code);
    }
    bootHoldStart = 0;
    bootLongHandled = false;
  }

  // 2. Next Button (GPIO 13, active LOW)
  if (digitalRead(PIN_BTN_NEXT) == LOW && now - lastNextPress > DEBOUNCE_MS) {
    lastNextPress = now;
    handleCommandResult(sendSpotifyCommand("next", "POST"));
  }

  // 3. Prev Button (GPIO 14, active LOW)
  if (digitalRead(PIN_BTN_PREV) == LOW && now - lastPrevPress > DEBOUNCE_MS) {
    lastPrevPress = now;
    handleCommandResult(sendSpotifyCommand("previous", "POST"));
  }
}

void notifyBleJson(const String& json, bool forceNotify = false) {
  if (!pStatusChar) return;
  pStatusChar->setValue(json.c_str());
  if (!bleClientConnected && !forceNotify) return;

  uint16_t maxPayload = 180;
  if (pBleServer) {
    std::vector<uint16_t> peers = pBleServer->getPeerDevices();
    for (uint16_t connId : peers) {
      uint16_t mtu = pBleServer->getPeerMTU(connId);
      if (mtu > 3 && (mtu - 3) < maxPayload) {
        maxPayload = mtu - 3;
      }
    }
  }
  if (maxPayload < 20) maxPayload = 20;

  // Frame with STX (\x02) and ETX (\x03) so any MTU size reassembles cleanly
  String framed = String('\x02') + json + String('\x03');
  size_t total = framed.length();
  for (size_t offset = 0; offset < total; offset += maxPayload) {
    size_t len = min((size_t)maxPayload, total - offset);
    pStatusChar->notify((const uint8_t*)(framed.c_str() + offset), len);
    if (offset + len < total) delay(12);
  }
}

void publishScannedWifi() {
  if (!pStatusChar || !bleClientConnected) return;
  int n = WiFi.scanNetworks(false, false, false, 120);
  JsonDocument doc;
  JsonArray arr = doc["scan"].to<JsonArray>();

  for (int i = 0; i < n && arr.size() < 6; i++) {
    String s = WiFi.SSID(i);
    if (s.length() == 0) continue;
    bool dup = false;
    for (JsonVariant v : arr) {
      if (s == v.as<const char*>()) {
        dup = true;
        break;
      }
    }
    if (!dup) arr.add(s);
  }
  WiFi.scanDelete();

  String out;
  serializeJson(doc, out);
  notifyBleJson(out, true);
  Serial.println("[BLE] Wi-Fi scan sent: " + out);
}

void publishBleStatus() {
  if (!pStatusChar) return;
  JsonDocument doc;
  doc["title"] = track.title;
  doc["artist"] = track.artist;
  doc["album"] = track.album;
  String compactArt = track.phoneArtUrl;
  compactArt.replace("https://i.scdn.co/image/", "");
  doc["art"] = compactArt;
  doc["playing"] = track.isPlaying;
  doc["prog"] = track.progressSec;
  doc["dur"] = track.durationSec;
  doc["wifi"] = (WiFi.status() == WL_CONNECTED);
  doc["ssid"] = (WiFi.status() == WL_CONNECTED) ? WiFi.SSID() : "";
  doc["rssi"] = (WiFi.status() == WL_CONNECTED) ? WiFi.RSSI() : 0;
  doc["ip"] = (WiFi.status() == WL_CONNECTED) ? WiFi.localIP().toString() : "";
  doc["http"] = lastHttpCode;
  doc["noDev"] = noDevice;
  doc["theme"] = cfg.themeId;
  doc["accent"] = cfg.accentHex;
  if (cfg.themeId == 7) {
    doc["bg"] = cfg.bgHex;
    doc["card"] = cfg.cardHex;
    doc["txt"] = cfg.txtHex;
  }
  doc["scrollMs"] = cfg.scrollMs;
  doc["pollMs"] = cfg.pollMs;
  doc["txDbm"] = cfg.txDbm;
  doc["abar"] = cfg.accentBar;
  doc["clockIdle"] = cfg.clockIdle;
  doc["clockOn"] = clockModeActive;
  doc["s1"] = cfg.ssid1;
  doc["s2"] = cfg.ssid2;

  String out;
  serializeJson(doc, out);
  notifyBleJson(out);
}

void sendBleAuthError() {
  notifyBleJson("{\"authErr\":true}", true);
}

void processBleEvents() {
  static bool prevBleConn = false;
  if (bleClientConnected != prevBleConn) {
    prevBleConn = bleClientConnected;
    drawTopIcons();
  }

  unsigned long now = millis();
  // Auto-kick unauthenticated clients after 15 seconds so strangers can't squat on BLE
  if (bleClientConnected && !bleAuthed && (now - bleConnectedAt > 15000)) {
    Serial.println("[BLE] Unauthenticated timeout - kicking client");
    kickAllBleClients();
    drawTopIcons();
    return;
  }

  String raw = "";
  portENTER_CRITICAL(&bleMux);
  if (pendingBleCmd.length() > 0) {
    raw = pendingBleCmd;
    pendingBleCmd = "";
  }
  portEXIT_CRITICAL(&bleMux);

  if (raw.length() > 0) {
    Serial.println("[BLE] Cmd: " + raw);
    JsonDocument doc;
    if (!deserializeJson(doc, raw)) {
      String op = doc["op"] | "";
      String suppliedPin = doc["pin"] | "";
      if (suppliedPin != cfg.pin) {
        Serial.println("[BLE] Rejected cmd (wrong PIN)");
        sendBleAuthError();
        return;
      }
      bleAuthed = true;

      if (op == "auth") {
        blePushRequested = true;
      } else if (op == "set_pin") {
        String newPin = doc["newPin"] | "";
        if (newPin.length() >= 4 && newPin.length() <= 8) {
          cfg.pin = newPin;
          saveTuning();
          Serial.println("[BLE] Charm PIN updated");
        }
      } else if (op == "toggle") {
        bool wantPlay = !track.isPlaying;
        int code = sendSpotifyCommand(wantPlay ? "play" : "pause", "PUT");
        if (code == 200 || code == 204) {
          track.isPlaying = wantPlay;
          if (clockModeActive) setClockMode(false);
          else drawControls();
        }
        handleCommandResult(code);
      } else if (op == "play") {
        int code = sendSpotifyCommand("play", "PUT");
        if (code == 200 || code == 204) {
          track.isPlaying = true;
          if (clockModeActive) setClockMode(false);
          else drawControls();
        }
        handleCommandResult(code);
      } else if (op == "pause") {
        int code = sendSpotifyCommand("pause", "PUT");
        if (code == 200 || code == 204) {
          track.isPlaying = false;
          drawControls();
        }
        handleCommandResult(code);
      } else if (op == "next") {
        handleCommandResult(sendSpotifyCommand("next", "POST"));
      } else if (op == "prev") {
        handleCommandResult(sendSpotifyCommand("previous", "POST"));
      } else if (op == "wifi") {
        String ssid = doc["ssid"] | "";
        String pass = doc["pass"] | "";
        int slot = doc["slot"] | 1;
        if (ssid.length() > 0) {
          saveWifiSlot(slot, ssid, pass);
          reloadWifiNetworks();
          wifiWasUp = false;
          drawTopIcons();
        }
      } else if (op == "reset_wifi") {
        saveWifiSlot(1, "", "");
        saveWifiSlot(2, "", "");
        reloadWifiNetworks();
        wifiWasUp = false;
        drawTopIcons();
      } else if (op == "token") {
        String tok = doc["tok"] | "";
        if (tok.length() > 0) {
          accessToken = tok;
          prefs.begin("charm", false);
          prefs.putString("tok", tok);
          prefs.end();
          nextPollAt = millis();
        }
      } else if (op == "scan_wifi") {
        publishScannedWifi();
        return;
      } else if (op == "sync") {
        nextPollAt = millis();
        artRetryAt = 0;
      } else if (op == "time") {
        long epoch = doc["epoch"] | 0L;
        if (doc["tz"].is<long>()) {
          cfg.tzOffsetSec = doc["tz"].as<long>();
          saveTuning();
        }
        if (epoch > 1700000000L) {
          struct timeval tv = { (time_t)epoch, 0 };
          settimeofday(&tv, nullptr);
          timeSynced = true;
          lastClockMinute = -1;
          if (clockModeActive) drawClockScreen(false);
        }
      } else if (op == "clock") {
        bool show = doc["show"] | !clockModeActive;
        setClockMode(show);
      } else if (op == "tune") {
        bool themeChanged = false;
        if (doc["bg"].is<const char*>()) {
          cfg.bgHex = doc["bg"].as<String>();
          themeChanged = true;
        }
        if (doc["card"].is<const char*>()) {
          cfg.cardHex = doc["card"].as<String>();
          themeChanged = true;
        }
        if (doc["txt"].is<const char*>()) {
          cfg.txtHex = doc["txt"].as<String>();
          themeChanged = true;
        }
        if (doc["theme"].is<int>()) {
          uint8_t nextTheme = (uint8_t)constrain((int)doc["theme"], 0, 7);
          if (nextTheme != cfg.themeId || nextTheme == 7) {
            applyThemePack(nextTheme);
            themeChanged = true;
          }
        } else if (themeChanged && cfg.themeId == 7) {
          applyThemePack(7);
        }
        if (doc["accent"].is<const char*>()) {
          cfg.accentHex = doc["accent"].as<String>();
          cfg.accent565 = hexToRgb565(cfg.accentHex);
        }
        if (doc["scrollMs"].is<int>()) {
          cfg.scrollMs = constrain((int)doc["scrollMs"], 120, 800);
        }
        if (doc["pollMs"].is<int>()) {
          cfg.pollMs = constrain((int)doc["pollMs"], 1000, 5000);
        }
        if (doc["txDbm"].is<int>()) {
          cfg.txDbm = constrain((int)doc["txDbm"], 2, 11);
          applyTxPower(cfg.txDbm);
        }
        if (doc["abar"].is<bool>()) {
          cfg.accentBar = doc["abar"].as<bool>();
        }
        if (doc["clockIdle"].is<bool>()) {
          cfg.clockIdle = doc["clockIdle"].as<bool>();
          if (!cfg.clockIdle && clockModeActive) {
            setClockMode(false);
          } else if (cfg.clockIdle && track.title == "Not Playing" && !clockModeActive) {
            setClockMode(true);
          }
        }
        saveTuning();
        if (themeChanged) {
          track.hasArt = false;
          track.artUrl = "";
          renderFullUI();
          nextPollAt = millis();
        } else if (clockModeActive) {
          drawClockScreen(true);
        } else {
          drawTopIcons();
          drawProgress();
        }
      }
      blePushRequested = true;
    }
  }

  unsigned long nowNotify = millis();
  bool settled = (nowNotify - bleConnectedAt >= 700);
  if (settled && (blePushRequested || (bleClientConnected && bleAuthed && nowNotify - lastBleNotifyAt >= 2000))) {
    blePushRequested = false;
    lastBleNotifyAt = nowNotify;
    publishBleStatus();
  }
}

void updateStandbyClockTick() {
  if (!clockModeActive) return;
  static unsigned long lastTickCheck = 0;
  unsigned long now = millis();
  if (now - lastTickCheck < 1000) return;
  lastTickCheck = now;

  time_t nowSec = time(nullptr);
  if (nowSec > 1700000000) {
    nowSec += cfg.tzOffsetSec;
    struct tm tmLocal;
    gmtime_r(&nowSec, &tmLocal);
    if (!timeSynced || tmLocal.tm_min != lastClockMinute) {
      drawClockScreen(false);
    }
  }
}

void drawBootSplash() {
  tft.fillScreen(pal.bg);
  int cx = SCREEN_W / 2;
  int cy = 84;
  tft.fillCircle(cx, cy, 40, pal.card);
  tft.drawCircle(cx, cy, 40, cfg.accent565);
  tft.drawCircle(cx, cy, 24, pal.muted);
  tft.fillCircle(cx, cy, 10, cfg.accent565);

  const char* brand = "SPOTIFY CHARM";
  int bw = tft.textWidth(brand, 4);
  tft.setTextColor(pal.text, pal.bg);
  tft.drawString(brand, (SCREEN_W - bw) / 2, 138, 4);

  const char* creator = "Created by Tejas Raut";
  int cw = tft.textWidth(creator, 2);
  tft.setTextColor(pal.muted, pal.bg);
  tft.drawString(creator, (SCREEN_W - cw) / 2, 172, 2);

  const char* gh = "github.com/TejasRaut15k/spotify-charm-studio";
  int gw = tft.textWidth(gh, 1);
  tft.setTextColor(cfg.accent565, pal.bg);
  tft.drawString(gh, (SCREEN_W - gw) / 2, 202, 1);
}

void setup() {
  Serial.begin(115200);

  // Configure button pins with internal pullups
  pinMode(PIN_BOOT_BTN, INPUT_PULLUP);
  pinMode(PIN_BTN_NEXT, INPUT_PULLUP);
  pinMode(PIN_BTN_PREV, INPUT_PULLUP);

  // Load saved Wi-Fi & tuning config from NVS
  loadConfig();

  // Initialize display (locked landscape rotation=1)
  tft.init();
  tft.invertDisplay(false);
  tft.setRotation(1);  // Landscape: 320 x 240 on a 240 x 320 ST7789 panel

  // Initialize TJpg_Decoder
  TJpgDec.setJpgScale(2);
  TJpgDec.setSwapBytes(true);
  TJpgDec.setCallback(tft_output);

  // Show creator splash on power-on, then switch to Standby Clock / Player
  drawBootSplash();
  delay(1400);

  clockModeActive = cfg.clockIdle;
  renderFullUI();

  // Start BLE Companion App Hub early so phone can connect even before Wi-Fi
  initBLE();

  // Configure Wi-Fi networks (Phone Hotspot + optional Home Wi-Fi)
  WiFi.mode(WIFI_STA);
  WiFi.setSleep(false); // CRITICAL: Disable modem sleep to keep 3.3V voltage completely stable
  applyTxPower(cfg.txDbm); // CRITICAL: Cap TX power to eliminate current spikes that crash TFT charge pump!
  reloadWifiNetworks();

  // SSL Client configuration
  secureClient.setInsecure();
  secureClient.setTimeout(15);

  Serial.println("[Wi-Fi] Connecting...");
  int attempts = 0;
  while (wifiMulti->run() != WL_CONNECTED && attempts < 16) {
    processBleEvents();
    updateStandbyClockTick();
    delay(400);
    Serial.print(".");
    attempts++;
  }

  if (WiFi.status() == WL_CONNECTED) {
    Serial.println("\n[Wi-Fi] Connected! IP: " + WiFi.localIP().toString());
    wifiWasUp = true;
    configTime(0, 0, "pool.ntp.org", "time.nist.gov");
    drawTopIcons(); // Updates Wi-Fi dot to accent color
    pollSpotify();
    nextPollAt = millis() + cfg.pollMs;
    publishBleStatus();
  } else {
    Serial.println("\n[Wi-Fi] Still connecting in background (BLE ready)...");
  }
}

void loop() {
  // Always handle BLE app commands & status updates, even if Wi-Fi is down!
  processBleEvents();

  // Wi-Fi is down: freeze playback (no progress ticks, no marquee), update clock if active,
  // and keep retrying the connection without spamming the radio.
  if (WiFi.status() != WL_CONNECTED) {
    wifiWasUp = false;
    checkButtons(); // Allows 2s BOOT hold to kick stuck BLE clients even offline
    if (cfg.clockIdle && !clockModeActive && track.title == "Not Playing") {
      setClockMode(true);
    }
    updateStandbyClockTick();
    static unsigned long lastWifiCheck = 0;
    if (millis() - lastWifiCheck > 4000) {
      lastWifiCheck = millis();
      wifiMulti->run();
      drawTopIcons();
      blePushRequested = true;
    }
    delay(20);
    return;
  }

  // Wi-Fi just came back: resync NTP + timeline and poll right away
  if (!wifiWasUp) {
    wifiWasUp = true;
    configTime(0, 0, "pool.ntp.org", "time.nist.gov");
    track.lastLocalTick = millis();
    nextPollAt = millis();
    drawTopIcons();
    blePushRequested = true;
  }

  unsigned long now = millis();

  // 1. Check hardware buttons
  checkButtons();

  // 2. Poll Spotify (every cfg.pollMs, or sooner after a command)
  if ((long)(now - nextPollAt) >= 0) {
    nextPollAt = now + cfg.pollMs;
    pollSpotify();
  }

  // 3. Update Standby Clock if active
  if (clockModeActive) {
    updateStandbyClockTick();
    delay(20);
    return;
  }

  // 3. Smooth Marquee scrolling for long titles
  if (track.isPlaying && track.title.length() > TITLE_WINDOW_CHARS) {
    if (now - lastScrollTime >= cfg.scrollMs) {
      lastScrollTime = now;
      int maxOffset = track.title.length() - TITLE_WINDOW_CHARS;

      if (titleScrollOffset == 0 && scrollPauseCount < 4) {
        scrollPauseCount++;
      } else if (titleScrollOffset >= maxOffset && scrollPauseCount < 8) {
        scrollPauseCount++;
      } else {
        titleScrollOffset++;
        if (titleScrollOffset > maxOffset) {
          titleScrollOffset = 0;
          scrollPauseCount = 0;
        }
        drawTrackTitle();
      }
    }
  }

  // 4. Local timeline interpolation (ticks progress every 1s when playing)
  if (track.isPlaying) {
    if (now - track.lastLocalTick >= 1000) {
      track.lastLocalTick = now;
      if (track.progressSec < track.durationSec) {
        track.progressSec++;
        drawProgress();
      }
    }
  }

  delay(20);
}
