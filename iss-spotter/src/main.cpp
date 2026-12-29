// ISS Spotter - ESP32-024 (2.4" CYD)
// Predicts visible ISS passes for the home location from a keyless TLE feed.
#include <Arduino.h>
#include <ArduinoJson.h>
#include <Preferences.h>
#include <TFT_eSPI.h>
#include <WiFi.h>
#include <time.h>

#include <cmath>
#include <cstdio>
#include <cstring>

#include "cyd_core.h"
#include "http.h"
#include "iss_logic.h"
#include "provisioning.h"
#include "ui.h"

namespace {

TFT_eSPI tft = TFT_eSPI();
issui::Model g_model;
PortalSpec g_portal{"CYD-ISS", "cyd-iss", "CYD ISS Spotter"};

float g_lat = 0.0f;
float g_lon = -0.8130f;
char g_tzName[40] = "UTC";

char g_line1[80] = "";
char g_line2[80] = "";
time_t g_tleAt = 0;
uint32_t g_lastTleTryMs = 0;
time_t g_lastPredict = 0;
uint32_t g_lastDrawMs = 0;
String g_drawKey;

void loadTle() {
  Preferences prefs;
  if (!prefs.begin("cyd", true)) return;
  const String l1 = prefs.getString("iss_l1", "");
  const String l2 = prefs.getString("iss_l2", "");
  g_tleAt = static_cast<time_t>(prefs.getUInt("iss_ts", 0));
  prefs.end();
  if (l1.length() >= 60 && l2.length() >= 60) {
    snprintf(g_line1, sizeof(g_line1), "%s", l1.c_str());
    snprintf(g_line2, sizeof(g_line2), "%s", l2.c_str());
  }
}

void saveTle() {
  Preferences prefs;
  if (!prefs.begin("cyd", false)) return;
  prefs.putString("iss_l1", g_line1);
  prefs.putString("iss_l2", g_line2);
  prefs.putUInt("iss_ts", static_cast<uint32_t>(g_tleAt > 0 ? g_tleAt : 0));
  prefs.end();
}

bool fetchTle() {
  const char* url = "https://api.wheretheiss.at/v1/satellites/25544/tles";
  String body, err;
  const int code = cyd::httpGet(url, body, err);
  if (code != 200) {
    Serial.printf("[tle] fetch failed: %d %s\n", code, err.c_str());
    snprintf(g_model.message, sizeof(g_model.message), "TLE update failed (%s) - retrying",
             code > 0 ? (String("HTTP ") + code).c_str() : err.c_str());
    return false;
  }
  JsonDocument doc;
  const DeserializationError derr = deserializeJson(doc, body);
  const char* l1 = doc["line1"] | "";
  const char* l2 = doc["line2"] | "";
  if (derr || strlen(l1) < 60 || strlen(l2) < 60) {
    Serial.printf("[tle] bad response: %s\n", derr ? derr.c_str() : "missing lines");
    snprintf(g_model.message, sizeof(g_model.message), "Bad orbit data - retrying");
    return false;
  }
  snprintf(g_line1, sizeof(g_line1), "%s", l1);
  snprintf(g_line2, sizeof(g_line2), "%s", l2);
  g_tleAt = cyd::clockReady() ? time(nullptr) : 0;
  saveTle();
  g_model.haveTle = true;
  g_model.tleAt = g_tleAt;
  g_model.message[0] = 0;
  Serial.printf("[tle] ISS TLE updated (%u bytes, fetch time %ld)\n", static_cast<unsigned>(body.length()),
                static_cast<long>(g_tleAt));
  return true;
}

void predictNow(bool logIt) {
  if (!cyd::clockReady() || !g_line1[0]) return;
  const time_t now = time(nullptr);
  IssPassList list;
  uint32_t ms = 0;
  predictIssPasses(g_line1, g_line2, g_lat, g_lon, 100.0f, now, 72, 10.0f, list, &ms);
  g_model.passes = list;
  g_model.haveTle = true;
  g_model.tleAt = g_tleAt;
  g_model.loading = false;
  g_lastPredict = now;
  if (logIt) {
    Serial.printf("[pass] %d visible pass(es) in next 72h (%u ms)\n", list.count,
                  static_cast<unsigned>(ms));
    if (list.count > 0) {
      for (int i = 0; i < list.count && i < 3; ++i) {
        Serial.printf("[pass] #%d aos=%ld maxEl=%.1f azPeak=%.0f dur=%lds\n", i + 1,
                      static_cast<long>(list.passes[i].aos), list.passes[i].maxEl,
                      list.passes[i].azPeak, static_cast<long>(list.passes[i].los - list.passes[i].aos));
      }
    }
  }
}

void showPortal(const char* apName, const char* ip) {
  Serial.printf("[portal] AP '%s' at %s\n", apName ? apName : "?", ip ? ip : "?");
  issui::drawPortal(apName, ip);
}

void handleTap() {
  int x = 0, y = 0;
  if (!cyd::tap(x, y)) return;
  if (issui::calHit(x, y)) {
    cyd::recalibrateTouch();
    cyd::suppressTouch(350);
    g_drawKey = "";
    return;
  }
  if (issui::themeHit(x, y)) {
    cyd::setLight(!cyd::isLight());
    g_model.light = cyd::isLight();
    cyd::suppressTouch(240);
    g_drawKey = "";
  }
}

void drawIfNeeded(bool force = false) {
  char key[160];
  snprintf(key, sizeof(key), "%ld|%d|%d|%d|%ld|%s", static_cast<long>(g_model.now / 60),
           g_model.passes.count, g_model.haveTle ? 1 : 0, g_model.light ? 1 : 0,
           static_cast<long>(g_model.tleAt), g_model.message);
  const uint32_t nowMs = millis();
  if (!force && g_drawKey == key) return;
  g_drawKey = key;
  g_lastDrawMs = nowMs;
  issui::draw(g_model);
}

}  // namespace

void setup() {
  Serial.begin(115200);
  delay(150);
  Serial.println("\n[boot] ISS Spotter (2.4 CYD)");

  cyd::initDisplay(&tft, false);
  issui::begin(&tft);
  g_model.light = cyd::isLight();
  issui::drawBoot("ISS Spotter", "Connecting to Wi-Fi...");

  ensureProvisioned(g_portal, showPortal);
  if (!loadLocation(g_lat, g_lon)) {
    Serial.println("[boot] location missing after provisioning");
  }
  snprintf(g_tzName, sizeof(g_tzName), "%s", cyd::applyTimezone(g_lat, g_lon));
  Serial.printf("[wifi] connected, ip %s, home %.5f, %.5f, tz %s\n",
                WiFi.localIP().toString().c_str(), static_cast<double>(g_lat),
                static_cast<double>(g_lon), g_tzName);

  issui::drawBoot("ISS Spotter", "Setting the clock...");
  const uint32_t clockStart = millis();
  while (!cyd::clockReady() && millis() - clockStart < 15000) delay(250);
  Serial.printf("[clock] ready=%d now=%ld\n", cyd::clockReady() ? 1 : 0,
                static_cast<long>(time(nullptr)));

  loadTle();
  g_model.light = cyd::isLight();
  g_model.haveTle = g_line1[0] != 0;
  g_model.tleAt = g_tleAt;
  if (g_line1[0]) {
    g_model.loading = true;
    predictNow(true);
  }
  const bool haveClock = cyd::clockReady();
  const bool tleStale = g_tleAt == 0 || !haveClock || time(nullptr) - g_tleAt >= 6 * 3600;
  if (!g_line1[0] || tleStale) {
    issui::drawBoot("ISS Spotter", "Updating orbit data...");
    if (fetchTle()) {
      predictNow(true);
    } else {
      g_model.loading = false;
    }
  }
  g_lastTleTryMs = millis();
  const bool haveClockAtBoot = cyd::clockReady();
  g_model.now = haveClockAtBoot ? time(nullptr) : 0;
  g_model.loading = !haveClockAtBoot || g_model.passes.count == 0;
  if (!haveClockAtBoot) snprintf(g_model.message, sizeof(g_model.message), "Waiting for network time...");
  drawIfNeeded(true);
  Serial.printf("[boot] done, free heap %u\n", static_cast<unsigned>(ESP.getFreeHeap()));
}

void loop() {
  static bool lastClockReady = cyd::clockReady();
  const bool haveClock = cyd::clockReady();
  if (haveClock != lastClockReady) {
    lastClockReady = haveClock;
    Serial.printf("[clock] ready=%d now=%ld\n", haveClock ? 1 : 0, static_cast<long>(time(nullptr)));
    g_drawKey = "";
    if (haveClock) g_lastPredict = 0;
  }
  g_model.now = haveClock ? time(nullptr) : 0;
  handleTap();

  const uint32_t nowMs = millis();
  const bool tleDue =
      haveClock && (g_tleAt == 0 || g_model.now - g_tleAt >= 6 * 3600 || !g_line1[0]);
  if (tleDue && nowMs - g_lastTleTryMs >= 60000) {
    g_lastTleTryMs = nowMs;
    Serial.println("[tle] refreshing orbit data");
    if (fetchTle()) {
      predictNow(true);
      g_drawKey = "";
    }
  }

  if (haveClock && (g_lastPredict == 0 || g_model.now - g_lastPredict >= 600)) {
    const bool first = g_lastPredict == 0;
    g_model.message[0] = 0;
    predictNow(first);
    g_drawKey = "";
  }

  drawIfNeeded();
  delay(20);
}
