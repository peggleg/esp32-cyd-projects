// Marine & Surf - ESP32-024 (2.4" CYD)
// Open-Meteo Marine (waves, swell, sea temperature) + Weather (wind, air temp).
#include <Arduino.h>
#include <TFT_eSPI.h>
#include <WiFi.h>
#include <time.h>

#include <cmath>
#include <cstdio>
#include <cstring>

#include "cyd_core.h"
#include "http.h"
#include "marine_logic.h"
#include "provisioning.h"
#include "ui.h"

namespace {

TFT_eSPI tft = TFT_eSPI();
marineui::Model g_model;
PortalSpec g_portal{"CYD-Marine", "cyd-marine", "CYD Marine & Surf"};

float g_lat = 0.0f;
float g_lon = -0.8130f;
char g_tzName[40] = "UTC";
uint32_t g_lastFetchMs = 0;
uint32_t g_lastDrawMs = 0;
String g_drawKey;
bool g_partial = false;

bool fetchAll() {
  const time_t now = time(nullptr);
  char url[460];
  snprintf(url, sizeof(url),
           "https://marine-api.open-meteo.com/v1/marine?latitude=%.4f&longitude=%.4f"
           "&current=wave_height,wave_period,wave_direction,swell_wave_height,swell_wave_period,"
           "swell_wave_direction,sea_surface_temperature"
           "&daily=wave_height_max,wave_period_max,swell_wave_height_max,wind_wave_height_max"
           "&timezone=auto&forecast_days=5",
           static_cast<double>(g_lat), static_cast<double>(g_lon));
  String body, err;
  int code = cyd::httpGet(url, body, err, 9000, 30000);
  bool marineOk = false;
  MarineData marine;
  if (code == 200 && parseMarine(body.c_str(), body.length(), marine)) {
    if (marine.valid) {
      marineOk = true;
      g_model.marine = marine;
      Serial.printf("[marine] wave %.2f m %.1f s dir %.0f, swell %.2f m %.1f s, sst %.1f C, days=%d\n",
                    static_cast<double>(marine.cur.waveH), static_cast<double>(marine.cur.wavePeriod),
                    static_cast<double>(marine.cur.waveDir), static_cast<double>(marine.cur.swellH),
                    static_cast<double>(marine.cur.swellPeriod), static_cast<double>(marine.cur.sstC),
                    marine.dayCount);
    } else {
      marineOk = true;  // API answered, but inland locations have no wave data
      g_model.marine = marine;
      Serial.println("[marine] no wave data at this location (coastal coordinates needed)");
    }
  } else {
    Serial.printf("[marine] fetch/parse failed: %d %s\n", code, err.c_str());
  }

  snprintf(url, sizeof(url),
           "https://api.open-meteo.com/v1/forecast?latitude=%.4f&longitude=%.4f"
           "&current=temperature_2m,wind_speed_10m,wind_direction_10m,wind_gusts_10m"
           "&timezone=auto",
           static_cast<double>(g_lat), static_cast<double>(g_lon));
  WindCurrent wind;
  bool windOk = false;
  code = cyd::httpGet(url, body, err, 9000, 20000);
  if (code == 200 && parseWind(body.c_str(), body.length(), wind)) {
    windOk = wind.valid;
    g_model.wind = wind;
    Serial.printf("[wind] %.0f km/h (gust %.0f) dir %.0f, air %.1f C\n",
                  static_cast<double>(wind.speedKmh), static_cast<double>(wind.gustKmh),
                  static_cast<double>(wind.dir), static_cast<double>(wind.tempC));
  } else {
    Serial.printf("[wind] fetch/parse failed: %d %s\n", code, err.c_str());
  }

  g_partial = !(marineOk && windOk);
  g_model.now = cyd::clockReady() ? now : 0;
  g_model.loading = false;
  g_model.haveMarine = marineOk;
  g_model.haveData = marineOk || windOk;
  if (g_model.haveData) {
    g_model.updatedAt = now;
    if (g_partial) {
      snprintf(g_model.message, sizeof(g_model.message), "Partial data - some feeds failed");
    } else if (!marine.valid) {
      snprintf(g_model.message, sizeof(g_model.message), "No sea data - set a coastal spot in SETUP");
    } else {
      g_model.message[0] = 0;
    }
  } else {
    snprintf(g_model.message, sizeof(g_model.message), "Open-Meteo unreachable - retrying");
  }
  return g_model.haveData;
}

void showPortal(const char* apName, const char* ip) {
  Serial.printf("[portal] AP '%s' at %s\n", apName ? apName : "?", ip ? ip : "?");
  marineui::drawPortal(apName, ip);
}

void handleTap() {
  int x = 0, y = 0;
  if (!cyd::tap(x, y)) return;
  if (marineui::calHit(x, y)) {
    cyd::recalibrateTouch();
    cyd::suppressTouch(350);
    g_drawKey = "";
    return;
  }
  if (marineui::themeHit(x, y)) {
    cyd::setLight(!cyd::isLight());
    g_model.light = cyd::isLight();
    cyd::suppressTouch(240);
    g_drawKey = "";
  }
}

void drawIfNeeded(bool force = false) {
  char key[260];
  snprintf(key, sizeof(key), "%ld|%d|%d|%d|%d|%ld|%.2f|%.2f|%.1f|%.1f|%s|%s",
           static_cast<long>(g_model.now / 60), g_model.haveData ? 1 : 0, g_model.haveMarine ? 1 : 0,
           g_model.loading ? 1 : 0, g_model.light ? 1 : 0, static_cast<long>(g_model.updatedAt),
           static_cast<double>(g_model.marine.cur.waveH), static_cast<double>(g_model.wind.speedKmh),
           static_cast<double>(g_model.marine.cur.sstC), static_cast<double>(g_model.marine.cur.wavePeriod),
           g_model.message, g_model.marine.dayCount > 0 ? "d" : "-");
  const uint32_t nowMs = millis();
  if (!force && g_drawKey == key) return;
  g_drawKey = key;
  g_lastDrawMs = nowMs;
  marineui::draw(g_model);
}

}  // namespace

void setup() {
  Serial.begin(115200);
  delay(150);
  Serial.println("\n[boot] Marine & Surf (2.4 CYD)");

  cyd::initDisplay(&tft, false);
  marineui::begin(&tft);
  g_model.light = cyd::isLight();
  marineui::drawBoot("Marine & Surf", "Connecting to Wi-Fi...");

  ensureProvisioned(g_portal, showPortal);
  if (!loadLocation(g_lat, g_lon)) Serial.println("[boot] location missing after provisioning");
  snprintf(g_tzName, sizeof(g_tzName), "%s", cyd::applyTimezone(g_lat, g_lon));
  Serial.printf("[wifi] connected, ip %s, spot %.5f, %.5f, tz %s\n",
                WiFi.localIP().toString().c_str(), static_cast<double>(g_lat),
                static_cast<double>(g_lon), g_tzName);

  g_model.now = cyd::clockReady() ? time(nullptr) : 0;
  g_model.loading = true;
  marineui::drawBoot("Marine & Surf", "Checking the sea...");
  fetchAll();
  g_lastFetchMs = millis();
  drawIfNeeded(true);
  Serial.printf("[boot] done, free heap %u\n", static_cast<unsigned>(ESP.getFreeHeap()));
}

void loop() {
  static bool lastClockReady = false;
  const bool clockNow = cyd::clockReady();
  if (clockNow != lastClockReady) {
    lastClockReady = clockNow;
    Serial.printf("[clock] ready=%d now=%ld\n", clockNow ? 1 : 0, static_cast<long>(time(nullptr)));
  }
  g_model.now = clockNow ? time(nullptr) : 0;
  handleTap();
  const uint32_t nowMs = millis();
  const bool ok = g_model.haveData && !g_partial;
  const uint32_t interval = ok ? 900000UL : 60000UL;
  if (nowMs - g_lastFetchMs >= interval) {
    g_lastFetchMs = nowMs;
    Serial.println("[marine] refreshing sea and wind");
    fetchAll();
  }
  drawIfNeeded();
  delay(20);
}
