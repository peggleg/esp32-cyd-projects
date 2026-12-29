// CYD Flight Radar - ESP32-024 (2.4" CYD) aircraft radar from the keyless adsb.fi feed.
#include <Arduino.h>
#include <LittleFS.h>
#include <Preferences.h>
#include <TFT_eSPI.h>
#include <WiFi.h>
#include <time.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <vector>

#include "aircraft.h"
#include "config.h"
#include "geo.h"
#include "map.h"
#include "photo.h"
#include "places.h"
#include "provisioning.h"
#include "roads.h"
#include "settings.h"
#include "source.h"
#include "timezone.h"
#include "ui.h"
#include "weather.h"

namespace {

TFT_eSPI tft = TFT_eSPI();

enum class View { Radar, List, Detail, Settings, Weather };

View g_view = View::Radar;
bool g_dirty = true;

std::vector<radar::Aircraft> g_aircraft;
radar::Aircraft g_selected;
bool g_photoPending = false;

float g_homeLat = 0.0f;
float g_homeLon = 0.0f;
settings::Values g_settings;  // units, refresh preset, radar distance preset (NVS-backed)

bool g_haveData = false;
uint32_t g_lastOkMs = 0;
uint32_t g_nextPollMs = 0;
int g_failures = 0;

int g_page = 0;
uint8_t g_settingsPage = 0;  // 0: radar/device, 1: weather units + appearance
uint32_t g_wifiArmedUntil = 0;

bool g_wasTouched = false;
uint32_t g_ignoreTouchUntil = 0;

weather::Data g_weather;
uint32_t g_nextWeatherMs = 0;
char g_placeName[28] = "";

constexpr uint32_t kWeatherIntervalMs = 15UL * 60UL * 1000UL;
constexpr uint32_t kWeatherRetryMs = 60UL * 1000UL;

float rangeKm() { return settings::rangeKm(g_settings); }
uint32_t pollIntervalMs() { return settings::refreshMs(g_settings); }

// Saves and applies changed settings: theme/units take effect at once; refetch polls the feed
// immediately for a new scope or cadence.
void applySettings(bool refetch) {
  saveSettings(g_settings);
  ui::setMiles(g_settings.miles);
  ui::setLight(g_settings.light);
  if (refetch) g_nextPollMs = millis();
  g_dirty = true;
}

// Nearest place name from the embedded map places, for the weather screen header.
void updatePlaceName() {
  const char* name = nearestPlaceName(mapBlobData(), mapBlobSize(), g_homeLat, g_homeLon, 25.0f);
  if (name && *name) {
    snprintf(g_placeName, sizeof(g_placeName), "%s", name);
  } else {
    snprintf(g_placeName, sizeof(g_placeName), "%.2f, %.2f", static_cast<double>(g_homeLat),
             static_cast<double>(g_homeLon));
  }
}

// Fetches the Open-Meteo forecast (synchronous HTTPS, like the feed poll). On failure the last
// reading stays on screen and the next attempt is a minute later.
void updateWeather() {
  weather::Data fresh;
  const uint32_t t0 = millis();
  if (weather::fetch(g_homeLat, g_homeLon, fresh)) {
    g_weather = fresh;
    g_nextWeatherMs = millis() + kWeatherIntervalMs;
    Serial.printf("[weather] %.1f C (feels %.1f), code %d, wind %.0f km/h %d deg, rain %.0f%% / %.1f mm, %u ms\n",
                  static_cast<double>(fresh.tempC), static_cast<double>(fresh.feelsC), fresh.code,
                  static_cast<double>(fresh.windKmh), fresh.windDirDeg, static_cast<double>(fresh.rainProb),
                  static_cast<double>(fresh.rainMm), static_cast<unsigned>(millis() - t0));
    g_dirty = true;
  } else {
    g_nextWeatherMs = millis() + kWeatherRetryMs;
    Serial.printf("[weather] fetch failed (%u ms)\n", static_cast<unsigned>(millis() - t0));
  }
}

char g_clock[8] = "--:--";
int g_lastClockMin = -1;
char g_tzName[40] = "UTC";  // detected from the home location, shown on the settings screen

// Sets the clock's time zone from the home coordinates (POSIX rule from the embedded tz blob,
// DST handled by the C library); falls back to UTC when no zone contains the point.
void applyTimezone() {
  const TimezoneHit hit = tz::lookup(g_homeLat, g_homeLon);
  const char* posix = hit.posix ? hit.posix : "UTC0";
  configTzTime(posix, "pool.ntp.org", "time.cloudflare.com", "time.google.com");
  snprintf(g_tzName, sizeof(g_tzName), "%s", hit.name ? hit.name : "UTC");
  g_lastClockMin = -1;
  Serial.printf("[tz] %s -> %s\n", g_tzName, posix);
  updatePlaceName();
}

// ---- OSM road cache -------------------------------------------------------

// Radius requested from Overpass: the current radar distance, capped at 50 km (a 50 mi scope
// shows downloaded roads only in its inner 50 km).
float roadRadiusKm() {
  const float r = rangeKm();
  return r > roads::kMaxFetchRadiusKm ? roads::kMaxFetchRadiusKm : r;
}

struct RoadProgressCtx {
  uint32_t startMs;
  uint32_t lastDrawMs;
};

void roadProgress(void* ctx, uint32_t bytesRead, uint32_t ways) {
  RoadProgressCtx* p = static_cast<RoadProgressCtx*>(ctx);
  const uint32_t now = millis();
  if (p->lastDrawMs != 0 && now - p->lastDrawMs < 300) return;
  p->lastDrawMs = now;
  ui::drawRoadsProgress(g_homeLat, g_homeLon, roadRadiusKm(), bytesRead, ways, (now - p->startMs) / 1000);
}

// Synchronous download with a progress screen. On failure the radar still starts (global map
// layers only) and the settings screen offers a retry.
bool fetchRoadsNow() {
  const float radius = roadRadiusKm();
  RoadProgressCtx ctx{millis(), 0};
  ui::drawRoadsProgress(g_homeLat, g_homeLon, radius, 0, 0, 0);
  Serial.printf("[roads] fetch %.1f km around %.5f, %.5f\n", radius, g_homeLat, g_homeLon);
  const uint32_t t0 = millis();
  const roads::FetchResult res = roads::fetch(g_homeLat, g_homeLon, radius, roadProgress, &ctx);
  if (res.ok) {
    Serial.printf("[roads] %u ways, %u KB stored%s, %u KB read, %u ms\n", static_cast<unsigned>(res.ways),
                  static_cast<unsigned>(res.storedBytes / 1024), res.truncated ? " (truncated)" : "",
                  static_cast<unsigned>(res.bytesRead / 1024), static_cast<unsigned>(millis() - t0));
    return true;
  }
  char msg[64];
  roads::errorText(res.error, res.httpCode, msg, sizeof(msg));
  Serial.printf("[roads] failed: %s (%u ms)\n", msg, static_cast<unsigned>(millis() - t0));
  ui::drawMessage("Roads not downloaded", msg, "Radar works without roads; retry in SETTINGS");
  delay(2400);
  return false;
}

// ---- touch calibration ----------------------------------------------------

constexpr const char* kTouchNs = "touch";

bool loadTouchCal(uint16_t cal[5]) {
  Preferences prefs;
  if (!prefs.begin(kTouchNs, false)) return false;  // read-write creates the namespace on first boot
  if (!prefs.isKey("cal") || !prefs.isKey("rot")) {
    prefs.end();
    return false;
  }
  const size_t len = prefs.getBytesLength("cal");
  const uint8_t rot = prefs.getUChar("rot", 0xFF);
  bool ok = (len == sizeof(uint16_t) * 5) && (rot == static_cast<uint8_t>(DISPLAY_ROTATION));
  if (ok) ok = prefs.getBytes("cal", cal, len) == len;
  prefs.end();
  return ok && cal[1] != 0 && cal[3] != 0;
}

void saveTouchCal(const uint16_t cal[5]) {
  Preferences prefs;
  if (!prefs.begin(kTouchNs, false)) return;
  prefs.putBytes("cal", cal, sizeof(uint16_t) * 5);
  prefs.putUChar("rot", static_cast<uint8_t>(DISPLAY_ROTATION));
  prefs.end();
}

void runCalibration() {
  Serial.println("[touch] calibration required, tap the 4 corner arrows");
  ui::drawCalibrationIntro();
  delay(1500);
  uint16_t cal[5] = {0, 0, 0, 0, 0};
  tft.calibrateTouch(cal, TFT_WHITE, TFT_BLACK, 24);
  tft.setTouch(cal);
  saveTouchCal(cal);
  Serial.printf("[touch] calibrated: x0=%u x1=%u y0=%u y1=%u flags=%u\n", cal[0], cal[1], cal[2],
                cal[3], cal[4]);
  ui::drawMessage("Touch calibrated", "Starting...", nullptr);
  delay(700);
}

// ---- feed polling ---------------------------------------------------------

void pollFeed() {
  char url[160];
  radar::buildAdsbUrl(url, sizeof(url), ADSB_API_BASE, g_homeLat, g_homeLon, rangeKm());

  String body, err;
  const int code = fetchAdsb(url, body, err);

  bool updated = false;
  if (code == 200) {
    std::vector<radar::Aircraft> fresh;
    radar::ParseStats stats;
    if (radar::parseAdsb(body.c_str(), body.length(), g_homeLat, g_homeLon, rangeKm(), fresh, &stats)) {
      g_aircraft = std::move(fresh);
      g_haveData = true;
      g_lastOkMs = millis();
      g_failures = 0;
      updated = true;
      Serial.printf("[feed] %u aircraft in range (%u in feed), free heap %u\n",
                    static_cast<unsigned>(stats.kept), static_cast<unsigned>(stats.inFeed),
                    static_cast<unsigned>(ESP.getFreeHeap()));
    } else {
      Serial.println("[feed] JSON parse failed");
    }
  } else {
    Serial.printf("[feed] error %d %s\n", code, err.c_str());
  }
  body = String();

  if (updated) {
    g_nextPollMs = millis() + pollIntervalMs();
  } else {
    g_failures++;
    // 429 = rate limited: back off politely; other failures retry slower each time, never
    // faster than the chosen refresh interval.
    uint32_t backoff =
        (code == 429) ? 60000u : static_cast<uint32_t>(std::min(60000, 10000 * g_failures));
    if (backoff < pollIntervalMs()) backoff = pollIntervalMs();
    g_nextPollMs = millis() + backoff;
  }

  if (g_view == View::Detail) {
    if (updated) {
      const radar::Aircraft* found = radar::findByHex(g_aircraft, g_selected.hex);
      if (found) {
        g_selected = *found;
        ui::drawDetailText(g_selected);
      }
    }
  } else {
    g_dirty = true;
  }
}

// ---- clock ----------------------------------------------------------------

void updateClock(uint32_t now) {
  static uint32_t lastCheck = 0;
  static bool checked = false;
  if (checked && now - lastCheck < 500) return;
  checked = true;
  lastCheck = now;

  struct tm t;
  if (!getLocalTime(&t, 0)) {
    if (strcmp(g_clock, "--:--") != 0) {
      strcpy(g_clock, "--:--");
      if (g_view == View::Radar) g_dirty = true;
    }
    return;
  }
  if (t.tm_min != g_lastClockMin) {
    g_lastClockMin = t.tm_min;
    snprintf(g_clock, sizeof(g_clock), "%02d:%02d", t.tm_hour, t.tm_min);
    if (g_view == View::Radar) g_dirty = true;
  }
}

// ---- photo ----------------------------------------------------------------

bool showSelectedPhoto() {
  std::vector<uint8_t> jpg;
  String photographer;
  PhotoResult res = getPhoto(g_selected.hex, jpg, photographer);
  if (res == PhotoResult::OK) {
    if (ui::drawPhoto(jpg, photographer.c_str())) {
      Serial.printf("[photo] %s shown\n", g_selected.hex);
      return true;
    }
    // Undecodable cached/downloaded bytes: drop the entry and try once more.
    Serial.println("[photo] decode failed, retrying once");
    photoDropCache(g_selected.hex);
    res = getPhoto(g_selected.hex, jpg, photographer);
    if (res == PhotoResult::OK && ui::drawPhoto(jpg, photographer.c_str())) {
      Serial.printf("[photo] %s shown after retry\n", g_selected.hex);
      return true;
    }
  }
  Serial.printf("[photo] %s not shown (result %d)\n", g_selected.hex, static_cast<int>(res));
  ui::drawPhotoPlaceholder(g_selected, res == PhotoResult::NONE ? "no photo available" : "photo unavailable");
  return false;
}

// ---- navigation -----------------------------------------------------------

void openDetail(const radar::Aircraft& a) {
  g_selected = a;
  g_view = View::Detail;
  g_photoPending = true;
  g_ignoreTouchUntil = millis() + 250;
  g_dirty = true;
}

// WiFi button on the settings screen: opens the existing CYD-Radar setup portal, then comes
// back to the settings screen.
void openWifiSetup() {
  g_wifiArmedUntil = 0;
  const bool ok = reopenSetupPortal([](const char* ap, const char* ip) { ui::drawPortalScreen(ap, ip); });
  if (!ok) {
    ui::drawMessage("Setup failed", "Restarting...", nullptr);
    delay(1500);
    ESP.restart();
  }
  loadLocation(g_homeLat, g_homeLon);
  applyTimezone();
  g_nextPollMs = 0;  // refresh immediately on the new network
  g_failures = 0;
  // A new location needs its own road extract; same location keeps the existing cache.
  if (!roads::coversLocation(g_homeLat, g_homeLon)) fetchRoadsNow();
  // Old weather belongs to the previous location; the loop fetches again for the new one.
  g_weather = weather::Data{};
  g_nextWeatherMs = 0;
  g_settingsPage = 0;
  g_wasTouched = false;
  g_ignoreTouchUntil = millis() + 400;
  g_view = View::Settings;
  g_dirty = true;
}

void handleTouch(uint32_t now) {
  uint16_t tx = 0, ty = 0;
  const bool pressed = tft.getTouch(&tx, &ty, 350) > 0;
  const bool tapped = pressed && !g_wasTouched && static_cast<int32_t>(now - g_ignoreTouchUntil) >= 0;
  g_wasTouched = pressed;
  if (!tapped) return;

  const int x = tx;
  const int y = ty;

  switch (g_view) {
    case View::Radar: {
      if (ui::hit(x, y, ui::LIST_BTN_X, ui::LIST_BTN_Y, ui::LIST_BTN_W, ui::LIST_BTN_H)) {
        g_view = View::List;
        g_page = 0;
        g_ignoreTouchUntil = now + 250;
        g_dirty = true;
        return;
      }
      if (ui::hit(x, y, ui::WX_BTN_X, ui::WX_BTN_Y, ui::WX_BTN_W, ui::WX_BTN_H)) {
        g_view = View::Weather;
        g_ignoreTouchUntil = now + 250;
        g_dirty = true;
        return;
      }
      if (ui::hit(x, y, ui::UNIT_BTN_X, ui::UNIT_BTN_Y, ui::UNIT_BTN_W, ui::UNIT_BTN_H)) {
        g_settings.miles = !g_settings.miles;
        applySettings(true);
        g_ignoreTouchUntil = now + 250;
        return;
      }
      // Tapping a flight's callsign/altitude tag opens it too, not just its icon.
      char tagHex[8];
      if (ui::radarTagAt(x, y, tagHex)) {
        const radar::Aircraft* tagged = radar::findByHex(g_aircraft, tagHex);
        if (tagged) {
          openDetail(*tagged);
          return;
        }
      }
      int best = -1;
      long bestD2 = 0;
      const float range = rangeKm();
      for (size_t i = 0; i < g_aircraft.size(); ++i) {
        const radar::Aircraft& a = g_aircraft[i];
        if (a.distanceKm > range) continue;
        const geo::Point p = geo::projectKm(a.lat, a.lon, g_homeLat, g_homeLon, range, ui::RADAR_R);
        const int px = ui::RADAR_CX + static_cast<int>(lroundf(p.x));
        const int py = ui::RADAR_CY + static_cast<int>(lroundf(p.y));
        const long dx = x - px;
        const long dy = y - py;
        const long d2 = dx * dx + dy * dy;
        if (d2 <= 20L * 20L && (best < 0 || d2 < bestD2)) {
          best = static_cast<int>(i);
          bestD2 = d2;
        }
      }
      if (best >= 0) openDetail(g_aircraft[best]);
      return;
    }

    case View::List: {
      if (ui::hit(x, y, ui::LIST_BACK_X, ui::LIST_BACK_Y, ui::LIST_BACK_W, ui::LIST_BACK_H)) {
        g_view = View::Radar;
        g_ignoreTouchUntil = now + 250;
        g_dirty = true;
        return;
      }
      if (ui::hit(x, y, ui::LIST_SETUP_X, ui::LIST_SETUP_Y, ui::LIST_SETUP_W, ui::LIST_SETUP_H)) {
        g_view = View::Settings;
        g_settingsPage = 0;
        g_wifiArmedUntil = 0;
        g_ignoreTouchUntil = now + 250;
        g_dirty = true;
        return;
      }
      if (ui::hit(x, y, ui::PAGE_PREV_X, ui::PAGE_BTN_Y, ui::PAGE_BTN_W, ui::PAGE_BTN_H)) {
        if (g_page > 0) {
          g_page--;
          g_dirty = true;
        }
        return;
      }
      if (ui::hit(x, y, ui::PAGE_NEXT_X, ui::PAGE_BTN_Y, ui::PAGE_BTN_W, ui::PAGE_BTN_H)) {
        const int pages =
            (static_cast<int>(g_aircraft.size()) + ui::ROWS_PER_PAGE - 1) / ui::ROWS_PER_PAGE;
        if (g_page + 1 < pages) {
          g_page++;
          g_dirty = true;
        }
        return;
      }
      if (y >= ui::ROW_Y0 && y < ui::ROW_Y0 + ui::ROWS_PER_PAGE * ui::ROW_H) {
        const int row = (y - ui::ROW_Y0) / ui::ROW_H;
        const int idx = g_page * ui::ROWS_PER_PAGE + row;
        if (idx >= 0 && idx < static_cast<int>(g_aircraft.size())) openDetail(g_aircraft[idx]);
      }
      return;
    }

    case View::Detail: {
      if (ui::hit(x, y, ui::DETAIL_BACK_X, ui::DETAIL_BACK_Y, ui::DETAIL_BACK_W, ui::DETAIL_BACK_H)) {
        g_view = View::Radar;
        g_ignoreTouchUntil = now + 250;
        g_dirty = true;
        return;
      }
      if (ui::hit(x, y, ui::DETAIL_LIST_X, ui::DETAIL_LIST_Y, ui::DETAIL_LIST_W, ui::DETAIL_LIST_H)) {
        int idx = -1;
        for (size_t i = 0; i < g_aircraft.size(); ++i) {
          if (strcmp(g_aircraft[i].hex, g_selected.hex) == 0) {
            idx = static_cast<int>(i);
            break;
          }
        }
        g_page = idx >= 0 ? idx / ui::ROWS_PER_PAGE : 0;
        g_view = View::List;
        g_ignoreTouchUntil = now + 250;
        g_dirty = true;
        return;
      }
      return;
    }

    case View::Settings: {
      const bool wasArmed = static_cast<int32_t>(now - g_wifiArmedUntil) < 0;
      g_wifiArmedUntil = 0;  // any tap other than the WiFi button cancels a pending confirm
      if (ui::hit(x, y, ui::SET_BACK_X, ui::SET_BACK_Y, ui::SET_BACK_W, ui::SET_BACK_H)) {
        g_view = View::List;
        g_settingsPage = 0;
        g_ignoreTouchUntil = now + 250;
        g_dirty = true;
        return;
      }
      if (ui::hit(x, y, ui::SET_PAGE_X, ui::SET_PAGE_Y, ui::SET_PAGE_W, ui::SET_PAGE_H)) {
        g_settingsPage = g_settingsPage == 0 ? 1 : 0;
        g_ignoreTouchUntil = now + 250;
        g_dirty = true;
        return;
      }
      if (g_settingsPage == 0) {
        if (ui::hit(x, y, ui::SET_WIFI_X, ui::SET_WIFI_Y, ui::SET_WIFI_W, ui::SET_WIFI_H)) {
          if (wasArmed) {
            openWifiSetup();
          } else {
            g_wifiArmedUntil = now + 4000;
            g_dirty = true;
          }
          return;
        }
        if (ui::hit(x, y, ui::SET_ROADS_X, ui::SET_ROADS_Y, ui::SET_ROADS_W, ui::SET_ROADS_H)) {
          fetchRoadsNow();
          g_ignoreTouchUntil = millis() + 350;
          g_dirty = true;
          return;
        }
        bool changed = false;
        for (int i = 0; i < settings::kRefreshPresetCount; ++i) {
          const int cx = ui::SET_CHIP_X0 + i * ui::SET_REFRESH_STEP;
          if (ui::hit(x, y, cx, ui::SET_REFRESH_Y, ui::SET_REFRESH_W, ui::SET_CHIP_H) &&
              g_settings.refreshIdx != i) {
            g_settings.refreshIdx = static_cast<uint8_t>(i);
            changed = true;
          }
        }
        for (int i = 0; i < settings::kRangePresetCount; ++i) {
          const int cx = ui::SET_CHIP_X0 + i * ui::SET_RANGE_STEP;
          if (ui::hit(x, y, cx, ui::SET_RANGE_Y, ui::SET_RANGE_W, ui::SET_CHIP_H) &&
              g_settings.rangeIdx != i) {
            g_settings.rangeIdx = static_cast<uint8_t>(i);
            changed = true;
          }
        }
        for (int i = 0; i < 2; ++i) {
          const int cx = ui::SET_CHIP_X0 + i * ui::SET_UNIT_STEP;
          if (ui::hit(x, y, cx, ui::SET_UNITS_Y, ui::SET_UNIT_W, ui::SET_CHIP_H) &&
              g_settings.miles != (i == 1)) {
            g_settings.miles = (i == 1);
            changed = true;
          }
        }
        if (changed) applySettings(true);
        else if (wasArmed) g_dirty = true;  // repaint "SURE? TAP AGAIN" back to "WiFi SETUP"
        return;
      }
      // Page 2: weather units (each independent) and appearance.
      bool changed = false;
      auto twoChipHit = [&](int rowY, int i) {
        return ui::hit(x, y, ui::SET_CHIP_X0 + i * ui::SET_UNIT_STEP, rowY, ui::SET_UNIT_W, ui::SET_CHIP_H);
      };
      if (twoChipHit(ui::SET_TEMP_Y, 0) && g_settings.fahrenheit) {
        g_settings.fahrenheit = false;
        changed = true;
      }
      if (twoChipHit(ui::SET_TEMP_Y, 1) && !g_settings.fahrenheit) {
        g_settings.fahrenheit = true;
        changed = true;
      }
      if (twoChipHit(ui::SET_WIND_Y, 0) && g_settings.mph) {
        g_settings.mph = false;
        changed = true;
      }
      if (twoChipHit(ui::SET_WIND_Y, 1) && !g_settings.mph) {
        g_settings.mph = true;
        changed = true;
      }
      if (twoChipHit(ui::SET_RAIN_Y, 0) && g_settings.inches) {
        g_settings.inches = false;
        changed = true;
      }
      if (twoChipHit(ui::SET_RAIN_Y, 1) && !g_settings.inches) {
        g_settings.inches = true;
        changed = true;
      }
      if (twoChipHit(ui::SET_APPEAR_Y, 0) && !g_settings.light) {
        g_settings.light = true;
        changed = true;
      }
      if (twoChipHit(ui::SET_APPEAR_Y, 1) && g_settings.light) {
        g_settings.light = false;
        changed = true;
      }
      if (changed) applySettings(false);
      return;
    }

    case View::Weather: {
      if (ui::hit(x, y, ui::WX_BACK_X, ui::WX_BACK_Y, ui::WX_BACK_W, ui::WX_BACK_H)) {
        g_view = View::Radar;
        g_ignoreTouchUntil = now + 250;
        g_dirty = true;
        return;
      }
      return;
    }
  }
}

void drawCurrent() {
  switch (g_view) {
    case View::Radar: {
      const long ageSec = g_haveData ? static_cast<long>((millis() - g_lastOkMs) / 1000) : -1;
      const int rssi = (WiFi.status() == WL_CONNECTED) ? WiFi.RSSI() : -127;
      ui::drawRadar(g_aircraft, g_homeLat, g_homeLon, rangeKm(), g_clock, g_haveData, ageSec, rssi,
                    settings::kRefreshPresetsSec[g_settings.refreshIdx], g_weather, g_settings);
      break;
    }
    case View::List: {
      const int pages = std::max(
          1, (static_cast<int>(g_aircraft.size()) + ui::ROWS_PER_PAGE - 1) / ui::ROWS_PER_PAGE);
      g_page = std::max(0, std::min(g_page, pages - 1));
      ui::drawList(g_aircraft, g_page);
      break;
    }
    case View::Detail:
      ui::drawDetail(g_selected, photoIsCached(g_selected.hex));
      break;
    case View::Settings: {
      char roadsLine[64];
      const bool roadsWarn = roads::statusText(g_homeLat, g_homeLon, roadRadiusKm(), roadsLine, sizeof(roadsLine));
      ui::drawSettings(g_settings, g_settingsPage, static_cast<int32_t>(millis() - g_wifiArmedUntil) < 0, g_tzName,
                       roadsLine, roadsWarn);
      break;
    }
    case View::Weather:
      ui::drawWeather(g_weather, g_settings, g_placeName);
      break;
  }
}

}  // namespace

void setup() {
  Serial.begin(115200);
  delay(150);

  tft.init();
  tft.setRotation(DISPLAY_ROTATION);
  tft.fillScreen(TFT_BLACK);
  ui::begin(&tft);
  g_settings = loadSettings();
  ui::setMiles(g_settings.miles);
  ui::setLight(g_settings.light);
  Serial.printf("[settings] %s, refresh %us, range %d %s, %s theme, %s/%s/%s weather units\n",
                g_settings.miles ? "miles" : "km", settings::kRefreshPresetsSec[g_settings.refreshIdx],
                settings::kRangePresets[g_settings.rangeIdx], g_settings.miles ? "mi" : "km",
                g_settings.light ? "light" : "dark", g_settings.fahrenheit ? "F" : "C", g_settings.mph ? "mph" : "km/h",
                g_settings.inches ? "in" : "mm");
  Serial.printf("[boot] tft %dx%d, map data %u bytes, free heap %u\n", tft.width(), tft.height(),
                static_cast<unsigned>(mapBlobSize()), static_cast<unsigned>(ESP.getFreeHeap()));

  // Touch: calibrate on first boot, after a rotation change, or when a finger is held on
  // the glass while powering on.
  uint16_t cal[5];
  bool held = tft.getTouchRawZ() > TOUCH_HOLD_Z;
  if (held) {
    delay(40);
    held = tft.getTouchRawZ() > TOUCH_HOLD_Z;
  }
  if (held || !loadTouchCal(cal)) {
    runCalibration();
  } else {
    tft.setTouch(cal);
    Serial.println("[touch] calibration loaded");
  }

  photoCacheInit();

  ensureProvisioned([](const char* ap, const char* ip) {
    Serial.printf("[wifi] setup AP '%s' up, portal at http://%s\n", ap, ip);
    ui::drawPortalScreen(ap, ip);
  });
  if (!loadLocation(g_homeLat, g_homeLon)) {
    // ensureProvisioned only returns after a valid location is stored; defensive fallback.
    ui::drawMessage("Location missing", "Restarting setup...", nullptr);
    delay(1500);
    ESP.restart();
  }
  Serial.printf("[wifi] connected to '%s', ip %s, home %.5f, %.5f, free heap %u\n",
                WiFi.SSID().c_str(), WiFi.localIP().toString().c_str(), g_homeLat, g_homeLon,
                static_cast<unsigned>(ESP.getFreeHeap()));
  applyTimezone();
  if (!roads::coversLocation(g_homeLat, g_homeLon)) {
    fetchRoadsNow();
  } else {
    char roadsLine[64];
    roads::statusText(g_homeLat, g_homeLon, roadRadiusKm(), roadsLine, sizeof(roadsLine));
    Serial.printf("[roads] %s\n", roadsLine);
  }

  ui::drawMessage("CYD Flight Radar", "Connecting to the feed...", nullptr);
  g_nextPollMs = millis();
  g_nextWeatherMs = millis() + 800;  // fetch the forecast shortly after the radar appears
  g_wasTouched = true;  // ignore a lingering press
  g_ignoreTouchUntil = millis() + 500;
  g_view = View::Radar;
  g_dirty = false;
}

void loop() {
  const uint32_t now = millis();

  updateClock(now);
  handleTouch(now);

  if (g_view == View::Settings && g_wifiArmedUntil != 0 &&
      static_cast<int32_t>(now - g_wifiArmedUntil) >= 0) {
    g_wifiArmedUntil = 0;
    g_dirty = true;
  }

  if (g_dirty) {
    drawCurrent();
    g_dirty = false;
  }

  if (g_view == View::Detail && g_photoPending) {
    g_photoPending = false;
    showSelectedPhoto();
  }

  if (static_cast<int32_t>(now - g_nextPollMs) >= 0) {
    pollFeed();
  }

  if (WiFi.status() == WL_CONNECTED && static_cast<int32_t>(now - g_nextWeatherMs) >= 0) {
    updateWeather();
  }

  delay(5);
}
