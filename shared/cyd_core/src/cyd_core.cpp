#include "cyd_core.h"

#include <Preferences.h>

#include <cstdio>
#include <cstring>

#include "theme.h"
#include "timezone.h"

namespace cyd {
namespace {

TFT_eSPI* g_tft = nullptr;
bool g_haveTouch = false;
bool g_light = true;
uint32_t g_suppressTapUntil = 0;
char g_tzName[40] = "UTC";

// Speaker amp input is GPIO26 on both CYD boards (P4 speaker socket).
constexpr int kTonePin = 26;
constexpr int kToneChannel = 7;
constexpr uint32_t kToneFreqHz = 2200;
bool g_toneReady = false;

void ensureToneReady() {
  if (g_toneReady) return;
  ledcSetup(kToneChannel, kToneFreqHz, 8);
  ledcAttachPin(kTonePin, kToneChannel);
  ledcWrite(kToneChannel, 0);
  g_toneReady = true;
}

bool loadTouchCal(uint16_t cal[5]) {
  Preferences prefs;
  if (!prefs.begin(kNvsTouch, true)) return false;
  if (!prefs.isKey("cal") || !prefs.isKey("rot")) {
    prefs.end();
    return false;
  }
  const size_t len = prefs.getBytesLength("cal");
  const uint8_t rot = prefs.getUChar("rot", 0xFF);
  bool ok = (len == sizeof(uint16_t) * 5) && (rot == static_cast<uint8_t>(kRotation));
  if (ok) ok = prefs.getBytes("cal", cal, len) == len;
  prefs.end();
  return ok && cal[1] != 0 && cal[3] != 0;
}

void saveTouchCal(const uint16_t cal[5]) {
  Preferences prefs;
  if (!prefs.begin(kNvsTouch, false)) return;
  prefs.putBytes("cal", cal, sizeof(uint16_t) * 5);
  prefs.putUChar("rot", static_cast<uint8_t>(kRotation));
  prefs.end();
}

bool runCalibration(TFT_eSPI* display, bool intro) {
  if (intro) {
    display->fillScreen(TFT_BLACK);
    display->setTextDatum(MC_DATUM);
    display->setTextColor(TFT_WHITE, TFT_BLACK);
    display->drawString("Touch calibration", kWidth / 2, 96, 4);
    display->drawString("Tap the corner arrows", kWidth / 2, 124, 2);
    delay(1400);
  }
  uint16_t cal[5] = {0, 0, 0, 0, 0};
  display->calibrateTouch(cal, TFT_WHITE, TFT_BLACK, 24);
  display->setTouch(cal);
  g_haveTouch = true;
  if (cal[1] == 0 || cal[3] == 0) {
    Serial.println("[touch] calibration produced empty values");
    return false;
  }
  saveTouchCal(cal);
  Serial.printf("[touch] calibrated: x0=%u x1=%u y0=%u y1=%u flags=%u\n", cal[0], cal[1], cal[2],
                cal[3], cal[4]);
  return true;
}

}  // namespace

TFT_eSPI* tft() { return g_tft; }

bool recalibrateTouch() {
  if (!g_tft) return false;
  const bool ok = runCalibration(g_tft, true);
  g_suppressTapUntil = millis() + 500;
  Serial.printf("[touch] recalibration %s\n", ok ? "saved" : "failed");
  return ok;
}

void initDisplay(TFT_eSPI* display, bool darkDefault) {
  g_tft = display;
  display->init();
  display->setRotation(kRotation);
  display->fillScreen(TFT_BLACK);

  Preferences prefs;
  bool light = !darkDefault;
  if (prefs.begin(kNvsSettings, true)) {
    if (prefs.isKey("light")) light = prefs.getUChar("light", 1) != 0;
    prefs.end();
  }
  g_light = light;
  setLightTheme(light);

  uint16_t cal[5] = {0, 0, 0, 0, 0};
  if (loadTouchCal(cal)) {
    display->setTouch(cal);
    g_haveTouch = true;
    Serial.println("[touch] calibration loaded");
  } else {
    Serial.println("[touch] calibration required, tap the 4 corner arrows");
    runCalibration(display, true);
    delay(200);
  }
  g_suppressTapUntil = millis() + 350;
}

bool isLight() { return g_light; }

void setLight(bool light, bool persist) {
  g_light = light;
  setLightTheme(light);
  if (!persist) return;
  Preferences prefs;
  if (prefs.begin(kNvsSettings, false)) {
    prefs.putUChar("light", light ? 1 : 0);
    prefs.end();
  }
}

void suppressTouch(uint32_t ms) { g_suppressTapUntil = millis() + ms; }

bool tap(int& x, int& y) {
  static bool wasDown = false;
  if (!g_tft) return false;
  uint16_t tx = 0, ty = 0;
  const bool down = g_tft->getTouch(&tx, &ty, 350) > 0;
  const bool tapped = down && !wasDown && static_cast<int32_t>(millis() - g_suppressTapUntil) >= 0;
  wasDown = down;
  if (!tapped) return false;
  x = tx;
  y = ty;
  return true;
}

uint8_t nvsU8(const char* key, uint8_t def) {
  Preferences prefs;
  if (!prefs.begin(kNvsSettings, true)) return def;
  const uint8_t v = prefs.getUChar(key, def);
  prefs.end();
  return v;
}

void setNvsU8(const char* key, uint8_t value) {
  Preferences prefs;
  if (!prefs.begin(kNvsSettings, false)) return;
  prefs.putUChar(key, value);
  prefs.end();
}

uint32_t nvsU32(const char* key, uint32_t def) {
  Preferences prefs;
  if (!prefs.begin(kNvsSettings, true)) return def;
  const uint32_t v = prefs.getUInt(key, def);
  prefs.end();
  return v;
}

void setNvsU32(const char* key, uint32_t value) {
  Preferences prefs;
  if (!prefs.begin(kNvsSettings, false)) return;
  prefs.putUInt(key, value);
  prefs.end();
}

const char* applyTimezone(float lat, float lon) {
  const TimezoneHit hit = tz::lookup(lat, lon);
  const char* posix = hit.posix ? hit.posix : "UTC0";
  configTzTime(posix, "pool.ntp.org", "time.cloudflare.com", "time.google.com");
  snprintf(g_tzName, sizeof(g_tzName), "%s", hit.name ? hit.name : "UTC");
  Serial.printf("[tz] %s -> %s\n", g_tzName, posix);
  return g_tzName;
}

bool clockReady() { return time(nullptr) > 1700000000; }

bool localNow(struct tm& out) {
  const time_t now = time(nullptr);
  if (now < 1700000000) return false;
  localtime_r(&now, &out);
  return true;
}

void toneOn(uint8_t duty) {
  ensureToneReady();
  ledcWrite(kToneChannel, duty);
}

void toneOff() {
  if (!g_toneReady) return;
  ledcWrite(kToneChannel, 0);
}

void setBacklight(bool on) {
#ifdef TFT_BL
  pinMode(TFT_BL, OUTPUT);
#ifdef TFT_BACKLIGHT_ON
  digitalWrite(TFT_BL, on ? TFT_BACKLIGHT_ON : !TFT_BACKLIGHT_ON);
#else
  digitalWrite(TFT_BL, on ? HIGH : LOW);
#endif
#else
  (void)on;
#endif
}

}  // namespace cyd
