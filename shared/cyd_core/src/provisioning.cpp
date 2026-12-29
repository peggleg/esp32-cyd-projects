#include "provisioning.h"

#include <Preferences.h>
#include <WiFi.h>
#include <WiFiManager.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "cyd_core.h"
#include "geo.h"

namespace {

constexpr const char* kPortalIp = "192.168.4.1";

bool validLocationStrings(const char* latStr, const char* lonStr, float& lat, float& lon) {
  if (!latStr || !lonStr) return false;
  char* endLat = nullptr;
  char* endLon = nullptr;
  lat = strtof(latStr, &endLat);
  lon = strtof(lonStr, &endLon);
  if (endLat == latStr || endLon == lonStr) return false;
  while (*endLat == ' ' || *endLat == '\t') endLat++;
  while (*endLon == ' ' || *endLon == '\t') endLon++;
  if (*endLat != 0 || *endLon != 0) return false;
  return geo::validLocation(lat, lon);
}

bool portalPass(const PortalSpec& spec, const PortalScreenFn& showPortalScreen, bool forced,
                uint32_t timeoutSec) {
  float lat = 0.0f, lon = 0.0f;
  char latBuf[16] = {0};
  char lonBuf[16] = {0};
  if (loadLocation(lat, lon)) {
    snprintf(latBuf, sizeof(latBuf), "%.5f", lat);
    snprintf(lonBuf, sizeof(lonBuf), "%.5f", lon);
  }

  char extraBuf[260] = {0};
  if (spec.extraLabel && spec.extraLength > 0) {
    String loaded;
    if (spec.loadExtra) spec.loadExtra(loaded);
    snprintf(extraBuf, sizeof(extraBuf), "%s", loaded.c_str());
    const int maxLen = spec.extraLength < static_cast<int>(sizeof(extraBuf)) - 1
                           ? spec.extraLength
                           : static_cast<int>(sizeof(extraBuf)) - 1;
    extraBuf[maxLen] = 0;
  }

  WiFiManager wm;
  wm.setDebugOutput(false);
  wm.setTitle(spec.title ? spec.title : "CYD setup");
  if (spec.hostname) wm.setHostname(spec.hostname);
  wm.setConnectTimeout(15);
  wm.setConfigPortalTimeout(timeoutSec);

  WiFiManagerParameter pLat("lat", "Home latitude (e.g. 51.4700)", latBuf, 15);
  WiFiManagerParameter pLon("lon", "Home longitude (e.g. -0.4500)", lonBuf, 15);
  wm.addParameter(&pLat);
  wm.addParameter(&pLon);

  WiFiManagerParameter* pExtra = nullptr;
  if (spec.extraLabel && spec.extraLength > 0) {
    pExtra = new WiFiManagerParameter("extra", spec.extraLabel, extraBuf, spec.extraLength);
    wm.addParameter(pExtra);
  }

  wm.setAPCallback([&showPortalScreen, &spec](WiFiManager*) {
    showPortalScreen(spec.apName, kPortalIp);
  });
  wm.setSaveParamsCallback([&]() {
    float a = 0.0f, b = 0.0f;
    if (validLocationStrings(pLat.getValue(), pLon.getValue(), a, b)) saveLocation(a, b);
    if (pExtra && spec.saveExtra) spec.saveExtra(pExtra->getValue());
  });

  const bool connected = forced ? wm.startConfigPortal(spec.apName, nullptr)
                                : wm.autoConnect(spec.apName, nullptr);
  if (pExtra) delete pExtra;
  Serial.printf("[wifi] portal (%s) -> connected=%d, ip %s\n", forced ? "forced" : "auto",
                connected ? 1 : 0, WiFi.localIP().toString().c_str());
  return connected && WiFi.status() == WL_CONNECTED;
}

}  // namespace

bool loadLocation(float& lat, float& lon) {
  {
    Preferences prefs;
    if (prefs.begin(cyd::kNvsSettings, true)) {
      const bool stored = prefs.isKey("lat") && prefs.isKey("lon");
      lat = prefs.getFloat("lat", 0.0f);
      lon = prefs.getFloat("lon", 0.0f);
      prefs.end();
      if (stored && geo::validLocation(lat, lon)) return true;
    }
  }
  // Compatibility with boards set up by the flight tracker firmware.
  {
    Preferences prefs;
    if (prefs.begin("radar", true)) {
      const bool stored = prefs.isKey("lat") && prefs.isKey("lon");
      lat = prefs.getFloat("lat", 0.0f);
      lon = prefs.getFloat("lon", 0.0f);
      prefs.end();
      return stored && geo::validLocation(lat, lon);
    }
  }
  return false;
}

bool saveLocation(float lat, float lon) {
  if (!geo::validLocation(lat, lon)) return false;
  Preferences prefs;
  if (!prefs.begin(cyd::kNvsSettings, false)) return false;
  prefs.putFloat("lat", lat);
  prefs.putFloat("lon", lon);
  prefs.end();
  return true;
}

void ensureProvisioned(const PortalSpec& spec, const PortalScreenFn& showPortalScreen) {
  WiFi.mode(WIFI_STA);
  bool connected = portalPass(spec, showPortalScreen, false, 0);
  float lat = 0.0f, lon = 0.0f;
  while (!(connected && loadLocation(lat, lon))) {
    connected = portalPass(spec, showPortalScreen, true, 0);
  }
}

bool reopenSetupPortal(const PortalSpec& spec, const PortalScreenFn& showPortalScreen,
                       uint32_t timeoutSec) {
  const bool connected = portalPass(spec, showPortalScreen, true, timeoutSec);
  float lat = 0.0f, lon = 0.0f;
  return connected && loadLocation(lat, lon);
}
