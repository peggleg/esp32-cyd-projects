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

  WiFiManager wm;
  wm.setDebugOutput(false);
  wm.setTitle(spec.title ? spec.title : "CYD setup");
  if (spec.hostname) wm.setHostname(spec.hostname);
  wm.setConnectTimeout(15);
  wm.setConfigPortalTimeout(timeoutSec);
  if (!spec.headHtml.empty()) wm.setCustomHeadElement(spec.headHtml.c_str());

  WiFiManagerParameter pLat("lat", "Home latitude (e.g. 51.4700)", latBuf, 15);
  WiFiManagerParameter pLon("lon", "Home longitude (e.g. -0.4500)", lonBuf, 15);
  wm.addParameter(&pLat);
  wm.addParameter(&pLon);

  // Project-specific fields (WiFiManagerParameter stores pointers to id/label, so keep the
  // strings alive in spec.fields while the portal runs).
  std::vector<WiFiManagerParameter*> params;
  params.reserve(spec.fields.size());
  for (const PortalField& f : spec.fields) {
    String def;
    if (f.load) f.load(def);
    auto* p = new WiFiManagerParameter(f.id.c_str(), f.label.c_str(), def.c_str(), f.length);
    wm.addParameter(p);
    params.push_back(p);
  }

  wm.setAPCallback([&showPortalScreen, &spec](WiFiManager*) {
    showPortalScreen(spec.apName, kPortalIp);
  });
  wm.setSaveParamsCallback([&]() {
    float a = 0.0f, b = 0.0f;
    if (validLocationStrings(pLat.getValue(), pLon.getValue(), a, b)) saveLocation(a, b);
    if (spec.saveFields) {
      std::vector<String> values;
      values.reserve(params.size());
      for (WiFiManagerParameter* p : params) values.push_back(String(p->getValue()));
      spec.saveFields(values);
    }
  });

  const bool connected = forced ? wm.startConfigPortal(spec.apName, nullptr)
                                : wm.autoConnect(spec.apName, nullptr);
  for (WiFiManagerParameter* p : params) delete p;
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
