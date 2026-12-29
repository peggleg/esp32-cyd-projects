// Aurora & Space Weather - ESP32-024 (2.4" CYD)
// NOAA SWPC space weather (keyless) plus local cloud and darkness from Open-Meteo.
#include <Arduino.h>
#include <ArduinoJson.h>
#include <TFT_eSPI.h>
#include <WiFi.h>
#include <time.h>

#include <cmath>
#include <cstdio>
#include <cstring>

#include <astro.h>
#include "aurora_logic.h"
#include "cyd_core.h"
#include "http.h"
#include "provisioning.h"
#include "ui.h"

namespace {

TFT_eSPI tft = TFT_eSPI();
auroraui::Model g_model;
PortalSpec g_portal{"CYD-Aurora", "cyd-aurora", "CYD Aurora Watch"};

float g_lat = 0.0f;
float g_lon = -0.8130f;
char g_tzName[40] = "UTC";
uint32_t g_lastFetchMs = 0;
uint32_t g_lastDrawMs = 0;
String g_drawKey;
bool g_partial = false;

constexpr const char* kKpUrl =
    "https://services.swpc.noaa.gov/products/noaa-planetary-k-index-forecast.json";
constexpr const char* kWindUrl =
    "https://services.swpc.noaa.gov/products/summary/solar-wind-speed.json";
constexpr const char* kMagUrl =
    "https://services.swpc.noaa.gov/products/summary/solar-wind-mag-field.json";
constexpr const char* kFlareUrl =
    "https://services.swpc.noaa.gov/json/goes/primary/xray-flares-latest.json";

bool fetchCloud(float& pct) {
  char url[220];
  snprintf(url, sizeof(url),
           "https://api.open-meteo.com/v1/forecast?latitude=%.4f&longitude=%.4f"
           "&current=cloud_cover&timezone=GMT",
           static_cast<double>(g_lat), static_cast<double>(g_lon));
  String body, err;
  const int code = cyd::httpGet(url, body, err, 8000, 30000);
  if (code != 200) {
    Serial.printf("[cloud] fetch failed: %d %s\n", code, err.c_str());
    return false;
  }
  JsonDocument doc;
  if (deserializeJson(doc, body)) return false;
  if (!doc["current"]["cloud_cover"].is<float>() && !doc["current"]["cloud_cover"].is<int>()) {
    return false;
  }
  pct = doc["current"]["cloud_cover"].as<float>();
  return true;
}

bool fetchAll() {
  if (!cyd::clockReady()) return false;
  const time_t now = time(nullptr);
  String body, err;
  bool kpOk = false, windOk = false, bzOk = false, flareOk = false, cloudOk = false;

  // 1. Planetary K-index (observed + 3-hour forecast rows)
  int code = cyd::httpGet(kKpUrl, body, err, 9000, 20000);
  KpData kp;
  if (code == 200 && parseKpForecast(body.c_str(), body.length(), now, kp)) {
    kpOk = true;
    g_model.kp = kp;
    Serial.printf("[kp] now=%.2f (%s), next24h max=%.2f (%s), rows=%d\n",
                  static_cast<double>(kp.currentKp), kpDescription(kp.currentKp),
                  static_cast<double>(kp.next24MaxKp), kpDescription(kp.next24MaxKp), kp.count);
  } else {
    Serial.printf("[kp] fetch/parse failed: %d %s\n", code, err.c_str());
  }

  // 2. Solar wind speed
  code = cyd::httpGet(kWindUrl, body, err, 8000, 2000);
  if (code == 200) {
    const float v = parseSummaryValue(body.c_str(), body.length(), "proton_speed");
    if (!isnan(v)) {
      g_model.windKms = v;
      windOk = true;
      Serial.printf("[wind] %.0f km/s\n", static_cast<double>(v));
    }
  } else {
    Serial.printf("[wind] fetch failed: %d %s\n", code, err.c_str());
  }

  // 3. IMF Bz (GSM)
  code = cyd::httpGet(kMagUrl, body, err, 8000, 2000);
  if (code == 200) {
    const float bz = parseSummaryValue(body.c_str(), body.length(), "bz_gsm");
    if (!isnan(bz)) {
      g_model.bzNt = bz;
      bzOk = true;
      Serial.printf("[mag] Bz %.1f nT\n", static_cast<double>(bz));
    }
  } else {
    Serial.printf("[mag] fetch failed: %d %s\n", code, err.c_str());
  }

  // 4. Latest GOES X-ray flare class (e.g. B4.1, C2.0)
  code = cyd::httpGet(kFlareUrl, body, err, 8000, 4000);
  if (code == 200) {
    char cls[8] = "";
    if (parseSummaryString(body.c_str(), body.length(), "current_class", cls, sizeof(cls))) {
      snprintf(g_model.flare, sizeof(g_model.flare), "%s", cls);
      flareOk = true;
      Serial.printf("[xray] current class %s\n", cls);
    }
  } else {
    Serial.printf("[xray] fetch failed: %d %s\n", code, err.c_str());
  }

  // 5. Local cloud cover
  float cloud = NAN;
  cloudOk = fetchCloud(cloud);
  if (cloudOk) {
    g_model.cloudPct = cloud;
    Serial.printf("[cloud] %.0f%%\n", static_cast<double>(cloud));
  }

  g_partial = !(windOk && bzOk && flareOk && cloudOk);
  g_model.now = now;
  g_model.loading = false;
  g_model.haveData = kpOk;
  if (kpOk) {
    g_model.updatedAt = now;
    if (!g_partial) {
      g_model.message[0] = 0;
    } else {
      snprintf(g_model.message, sizeof(g_model.message), "partial data");
    }
    g_model.sunElevation = astro::sunPosition(now, g_lat, g_lon).elevationDeg;
    g_model.geomagLat = geomagneticLatitude(g_lat, g_lon);
    Serial.printf("[home] geomag lat %.1f, sun el %.1f, cloud %s\n",
                  static_cast<double>(g_model.geomagLat), static_cast<double>(g_model.sunElevation),
                  cloudOk ? "ok" : "--");
  } else if (!g_model.haveData) {
    g_model.loading = false;
    snprintf(g_model.message, sizeof(g_model.message), "no NOAA response");
  } else {
    snprintf(g_model.message, sizeof(g_model.message), "update failed");
  }
  return kpOk;
}

void showPortal(const char* apName, const char* ip) {
  Serial.printf("[portal] AP '%s' at %s\n", apName ? apName : "?", ip ? ip : "?");
  auroraui::drawPortal(apName, ip);
}

void handleTap() {
  int x = 0, y = 0;
  if (!cyd::tap(x, y)) return;
  if (auroraui::calHit(x, y)) {
    cyd::recalibrateTouch();
    cyd::suppressTouch(350);
    g_drawKey = "";
    return;
  }
  if (auroraui::themeHit(x, y)) {
    cyd::setLight(!cyd::isLight());
    g_model.light = cyd::isLight();
    cyd::suppressTouch(240);
    g_drawKey = "";
  }
}

void drawIfNeeded(bool force = false) {
  char key[200];
  snprintf(key, sizeof(key), "%ld|%d|%d|%d|%ld|%.1f|%.0f|%.1f|%s|%s|%.2f|%.2f|%.0f",
           static_cast<long>(g_model.now / 60), g_model.haveData ? 1 : 0, g_model.loading ? 1 : 0,
           g_model.light ? 1 : 0, static_cast<long>(g_model.updatedAt),
           static_cast<double>(g_model.kp.currentKp), static_cast<double>(g_model.windKms),
           static_cast<double>(g_model.bzNt), g_model.flare, g_model.message,
           static_cast<double>(g_model.cloudPct), static_cast<double>(g_model.sunElevation),
           static_cast<double>(g_model.geomagLat));
  const uint32_t nowMs = millis();
  if (!force && g_drawKey == key) return;
  g_drawKey = key;
  g_lastDrawMs = nowMs;
  auroraui::draw(g_model);
}

}  // namespace

void setup() {
  Serial.begin(115200);
  delay(150);
  Serial.println("\n[boot] Aurora & Space Weather (2.4 CYD)");

  cyd::initDisplay(&tft, false);
  auroraui::begin(&tft);
  g_model.light = cyd::isLight();
  auroraui::drawBoot("Aurora Watch", "Connecting to Wi-Fi...");

  ensureProvisioned(g_portal, showPortal);
  if (!loadLocation(g_lat, g_lon)) Serial.println("[boot] location missing after provisioning");
  snprintf(g_tzName, sizeof(g_tzName), "%s", cyd::applyTimezone(g_lat, g_lon));
  Serial.printf("[wifi] connected, ip %s, home %.5f, %.5f, tz %s\n",
                WiFi.localIP().toString().c_str(), static_cast<double>(g_lat),
                static_cast<double>(g_lon), g_tzName);

  auroraui::drawBoot("Aurora Watch", "Setting the clock...");
  const uint32_t clockStart = millis();
  while (!cyd::clockReady() && millis() - clockStart < 15000) delay(250);
  const bool clockAtBoot = cyd::clockReady();
  Serial.printf("[clock] ready=%d now=%ld\n", clockAtBoot ? 1 : 0,
                static_cast<long>(time(nullptr)));

  g_model.now = clockAtBoot ? time(nullptr) : 0;
  g_model.loading = true;
  if (clockAtBoot) {
    auroraui::drawBoot("Aurora Watch", "Fetching space weather...");
    fetchAll();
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
  if (clockNow && (g_lastFetchMs == 0 || nowMs - g_lastFetchMs >= (g_model.haveData && !g_partial ? 600000UL : 60000UL))) {
    g_lastFetchMs = nowMs;
    Serial.println("[noaa] refreshing space weather");
    fetchAll();
  }

  drawIfNeeded();
  delay(20);
}
