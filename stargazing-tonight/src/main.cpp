// Stargazing Tonight - ESP32-024 (2.4" CYD)
// Open-Meteo hourly cloud/visibility forecast scored against tonight's darkness and moon.
#include <Arduino.h>
#include <TFT_eSPI.h>
#include <WiFi.h>
#include <time.h>

#include <cmath>
#include <cstdio>
#include <cstring>

#include "cyd_core.h"
#include "http.h"
#include "provisioning.h"
#include "stargaze_logic.h"
#include "ui.h"

namespace {

TFT_eSPI tft = TFT_eSPI();
skyui::Model g_model;
PortalSpec g_portal{"CYD-Stars", "cyd-stars", "CYD Stargazing"};

float g_lat = 0.0f;
float g_lon = -0.8130f;
char g_tzName[40] = "UTC";
uint32_t g_lastFetchMs = 0;
uint32_t g_lastDrawMs = 0;
String g_drawKey;
bool g_havePlan = false;

bool fetchPlan() {
  if (!cyd::clockReady()) return false;
  char url[420];
  snprintf(url, sizeof(url),
           "https://api.open-meteo.com/v1/forecast?latitude=%.4f&longitude=%.4f"
           "&hourly=cloud_cover,cloud_cover_low,cloud_cover_mid,cloud_cover_high,visibility,"
           "relative_humidity_2m,dew_point_2m,temperature_2m,wind_speed_10m"
           "&timezone=GMT&forecast_days=2",
           static_cast<double>(g_lat), static_cast<double>(g_lon));
  String body, err;
  const int code = cyd::httpGet(url, body, err, 9000, 40000);
  const time_t now = time(nullptr);
  if (code != 200) {
    Serial.printf("[sky] fetch failed: %d %s\n", code, err.c_str());
    snprintf(g_model.message, sizeof(g_model.message), "Cloud forecast unavailable - retrying");
    if (!g_model.haveData) g_model.loading = false;
    return false;
  }
  SkyForecast f;
  if (!parseSkyForecast(body.c_str(), body.length(), f) || !cyd::clockReady()) {
    Serial.println("[sky] parse failed");
    snprintf(g_model.message, sizeof(g_model.message), "Bad forecast response - retrying");
    if (!g_model.haveData) g_model.loading = false;
    return false;
  }
  NightPlan plan;
  buildNightPlan(f, g_lat, g_lon, now, plan);
  g_model.plan = plan;
  g_model.now = now;
  g_model.updatedAt = now;
  g_model.loading = false;
  g_model.haveData = true;
  g_model.message[0] = 0;
  g_havePlan = true;
  char a[12], b[12];
  struct tm ta, tb;
#ifdef _WIN32
  localtime_s(&ta, &plan.bestStart);
  localtime_s(&tb, &plan.bestEnd);
#else
  localtime_r(&plan.bestStart, &ta);
  localtime_r(&plan.bestEnd, &tb);
#endif
  snprintf(a, sizeof(a), "%02d:%02d", ta.tm_hour, ta.tm_min);
  snprintf(b, sizeof(b), "%02d:%02d", tb.tm_hour, tb.tm_min);
  Serial.printf("[plan] %s, best score %.2f (%s-%s), bars=%d, dark=%d, moon=%s %.0f%%, moonrise=%ld\n",
                verdictName(plan.valid ? plan.verdict : -1), static_cast<double>(plan.bestScore), a, b,
                plan.barCount, plan.haveAstroDark ? 1 : 0, plan.moonPhase,
                static_cast<double>(plan.moonIllum * 100.0f), static_cast<long>(plan.moonrise));
  return true;
}

void showPortal(const char* apName, const char* ip) {
  Serial.printf("[portal] AP '%s' at %s\n", apName ? apName : "?", ip ? ip : "?");
  skyui::drawPortal(apName, ip);
}

void handleTap() {
  int x = 0, y = 0;
  if (!cyd::tap(x, y)) return;
  if (skyui::calHit(x, y)) {
    cyd::recalibrateTouch();
    cyd::suppressTouch(350);
    g_drawKey = "";
    return;
  }
  if (skyui::themeHit(x, y)) {
    cyd::setLight(!cyd::isLight());
    g_model.light = cyd::isLight();
    cyd::suppressTouch(240);
    g_drawKey = "";
  }
}

void drawIfNeeded(bool force = false) {
  char key[260];
  snprintf(key, sizeof(key), "%ld|%d|%d|%d|%ld|%d|%.2f|%ld|%ld|%d|%s|%.2f|%s", static_cast<long>(g_model.now / 60),
           g_model.haveData ? 1 : 0, g_model.loading ? 1 : 0, g_model.light ? 1 : 0,
           static_cast<long>(g_model.updatedAt), g_model.plan.valid ? 1 : 0,
           static_cast<double>(g_model.plan.bestScore), static_cast<long>(g_model.plan.bestStart),
           static_cast<long>(g_model.plan.bestEnd), g_model.plan.barCount, g_model.message,
           static_cast<double>(g_model.plan.moonIllum), g_model.plan.moonPhase);
  const uint32_t nowMs = millis();
  if (!force && g_drawKey == key) return;
  g_drawKey = key;
  g_lastDrawMs = nowMs;
  skyui::draw(g_model);
}

}  // namespace

void setup() {
  Serial.begin(115200);
  delay(150);
  Serial.println("\n[boot] Stargazing Tonight (2.4 CYD)");

  cyd::initDisplay(&tft, true);  // dark by default
  skyui::begin(&tft);
  g_model.light = cyd::isLight();
  skyui::drawBoot("Stargazing Tonight", "Connecting to Wi-Fi...");

  ensureProvisioned(g_portal, showPortal);
  if (!loadLocation(g_lat, g_lon)) Serial.println("[boot] location missing after provisioning");
  snprintf(g_tzName, sizeof(g_tzName), "%s", cyd::applyTimezone(g_lat, g_lon));
  Serial.printf("[wifi] connected, ip %s, home %.5f, %.5f, tz %s\n",
                WiFi.localIP().toString().c_str(), static_cast<double>(g_lat),
                static_cast<double>(g_lon), g_tzName);

  skyui::drawBoot("Stargazing Tonight", "Setting the clock...");
  const uint32_t clockStart = millis();
  while (!cyd::clockReady() && millis() - clockStart < 15000) delay(250);
  const bool clockAtBoot = cyd::clockReady();
  Serial.printf("[clock] ready=%d now=%ld\n", clockAtBoot ? 1 : 0,
                static_cast<long>(time(nullptr)));

  g_model.now = clockAtBoot ? time(nullptr) : 0;
  g_model.loading = true;
  if (clockAtBoot) {
    skyui::drawBoot("Stargazing Tonight", "Checking tonight's sky...");
    fetchPlan();
  }
  g_lastFetchMs = millis();
  drawIfNeeded(true);
  Serial.printf("[boot] done, free heap %u\n", static_cast<unsigned>(ESP.getFreeHeap()));
}

void loop() {
  static bool lastClockReady = cyd::clockReady();
  const bool clockNow = cyd::clockReady();
  if (clockNow != lastClockReady) {
    lastClockReady = clockNow;
    Serial.printf("[clock] ready=%d now=%ld\n", clockNow ? 1 : 0, static_cast<long>(time(nullptr)));
    g_drawKey = "";
    if (clockNow) g_lastFetchMs = 0;
  }
  g_model.now = clockNow ? time(nullptr) : 0;
  handleTap();

  const uint32_t nowMs = millis();
  if (clockNow) {
    const bool ok = g_model.haveData && g_model.message[0] == 0;
    const uint32_t interval = ok ? 1800000UL : 60000UL;
    if (g_lastFetchMs == 0 || nowMs - g_lastFetchMs >= interval) {
      g_lastFetchMs = nowMs;
      Serial.println("[sky] refreshing forecast");
      fetchPlan();
    }
  } else {
    g_model.loading = true;
  }
  drawIfNeeded();
  delay(20);
}
