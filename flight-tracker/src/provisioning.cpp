#include "provisioning.h"

#include <Preferences.h>
#include <WiFi.h>
#include <WiFiManager.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "config.h"
#include "geo.h"

namespace {

constexpr const char* kNs = "radar";
constexpr const char* kPortalIp = "192.168.4.1";

bool saveLocationFromStrings(const char* latStr, const char* lonStr) {
  if (!latStr || !lonStr) return false;
  char* endLat = nullptr;
  char* endLon = nullptr;
  const float lat = strtof(latStr, &endLat);
  const float lon = strtof(lonStr, &endLon);
  if (endLat == latStr || endLon == lonStr) return false;
  while (*endLat == ' ' || *endLat == '\t') endLat++;
  while (*endLon == ' ' || *endLon == '\t') endLon++;
  if (*endLat != 0 || *endLon != 0) return false;
  if (!geo::validLocation(lat, lon)) return false;

  Preferences prefs;
  if (!prefs.begin(kNs, false)) return false;
  prefs.putFloat("lat", lat);
  prefs.putFloat("lon", lon);
  prefs.end();
  return true;
}

// One blocking WiFiManager session. forced=false lets autoConnect reuse saved credentials
// and only raise the AP if they fail; forced=true always raises the setup AP.
bool portalPass(const PortalScreenFn& showPortalScreen, bool forced) {
  float lat = 0.0f, lon = 0.0f;
  char latBuf[16] = {0};
  char lonBuf[16] = {0};
  if (loadLocation(lat, lon)) {
    snprintf(latBuf, sizeof(latBuf), "%.5f", lat);
    snprintf(lonBuf, sizeof(lonBuf), "%.5f", lon);
  }

  WiFiManager* wm = new WiFiManager();
  wm->setDebugOutput(false);
  wm->setTitle("CYD Radar setup");
  wm->setHostname("cyd-radar");
  wm->setConnectTimeout(15);

  WiFiManagerParameter pLat("lat", "Home latitude (e.g. 51.4700)", latBuf, 15);
  WiFiManagerParameter pLon("lon", "Home longitude (e.g. -0.4500)", lonBuf, 15);
  wm->addParameter(&pLat);
  wm->addParameter(&pLon);

  wm->setAPCallback([&showPortalScreen](WiFiManager*) { showPortalScreen(SETUP_AP_NAME, kPortalIp); });
  wm->setSaveParamsCallback([&pLat, &pLon]() { saveLocationFromStrings(pLat.getValue(), pLon.getValue()); });

  const bool connected = forced ? wm->startConfigPortal(SETUP_AP_NAME, SETUP_AP_PASS)
                                : wm->autoConnect(SETUP_AP_NAME, SETUP_AP_PASS);
  delete wm;
  Serial.printf("[wifi] portal pass (%s) -> connected=%d, ip %s\n", forced ? "forced" : "auto",
                connected ? 1 : 0, WiFi.localIP().toString().c_str());
  return connected && WiFi.status() == WL_CONNECTED;
}

}  // namespace

bool loadLocation(float& lat, float& lon) {
  Preferences prefs;
  if (!prefs.begin(kNs, true)) return false;
  const bool stored = prefs.isKey("lat") && prefs.isKey("lon");
  lat = prefs.getFloat("lat", 0.0f);
  lon = prefs.getFloat("lon", 0.0f);
  prefs.end();
  return stored && geo::validLocation(lat, lon);
}

void ensureProvisioned(const PortalScreenFn& showPortalScreen) {
  WiFi.mode(WIFI_STA);

  // Saved credentials still valid: autoConnect returns quickly without opening the portal.
  bool connected = portalPass(showPortalScreen, false);

  float lat = 0.0f, lon = 0.0f;
  while (!(connected && loadLocation(lat, lon))) {
    // Either WiFi did not come up or the submitted location was missing/invalid.
    connected = portalPass(showPortalScreen, true);
  }
}

bool reopenSetupPortal(const PortalScreenFn& showPortalScreen) {
  const bool connected = portalPass(showPortalScreen, true);
  float lat = 0.0f, lon = 0.0f;
  return connected && loadLocation(lat, lon);
}

settings::Values loadSettings() {
  settings::Values v;
  Preferences prefs;
  if (prefs.begin(kNs, true)) {
    v.miles = prefs.getUChar("miles", 0) != 0;
    v.refreshIdx = prefs.getUChar("refresh", v.refreshIdx);
    v.rangeIdx = prefs.getUChar("range", v.rangeIdx);
    v.light = prefs.getUChar("light", 1) != 0;
    v.fahrenheit = prefs.getUChar("tempF", 0) != 0;
    v.mph = prefs.getUChar("windMph", 0) != 0;
    v.inches = prefs.getUChar("rainIn", 0) != 0;
    prefs.end();
  }
  return settings::sanitize(v);
}

void saveSettings(const settings::Values& values) {
  Preferences prefs;
  if (!prefs.begin(kNs, false)) return;
  prefs.putUChar("miles", values.miles ? 1 : 0);
  prefs.putUChar("refresh", values.refreshIdx);
  prefs.putUChar("range", values.rangeIdx);
  prefs.putUChar("light", values.light ? 1 : 0);
  prefs.putUChar("tempF", values.fahrenheit ? 1 : 0);
  prefs.putUChar("windMph", values.mph ? 1 : 0);
  prefs.putUChar("rainIn", values.inches ? 1 : 0);
  prefs.end();
}
