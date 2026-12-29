// Desktop preview: renders the firmware's real ui.cpp screens to PNG files.
// Build (from the project root):
//   g++ -std=gnu++17 -O1 -I tools/preview -I src -I .pio/libdeps/esp32dev/ArduinoJson/src ^
//       tools/preview/preview_main.cpp src/ui.cpp src/mapview.cpp src/geo.cpp src/aircraft.cpp ^
//       src/timezone.cpp src/roadcodec.cpp src/theme.cpp src/weather.cpp src/places.cpp ^
//       -o tools/preview/preview.exe
#define STB_IMAGE_IMPLEMENTATION
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb_image.h"
#include "stb_image_write.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>

#include "aircraft.h"
#include "geo.h"
#include "map.h"
#include "places.h"
#include "roads.h"
#include "settings.h"
#include "timezone.h"
#include "ui.h"
#include "weather.h"

namespace {

// Same home as the author's device (Aylesbury area) so the previews show the local map.
const float kHomeLat = 51.8161f;
const float kHomeLon = -0.8130f;

const char* const kFixture = R"JSON({
 "ac":[
  {"hex":"40838d","flight":"BAW676  ","r":"G-TTSK","t":"A20N","alt_baro":2400,"gs":128,"track":270,"baro_rate":1400,"squawk":"4726","category":"A3","desc":"AIRBUS A-320neo","ownOp":"British Airways","lat":51.823751,"lon":-0.813363},
  {"hex":"4ca294","flight":"EIN836  ","r":"EI-DEN","t":"A320","alt_baro":37000,"gs":485,"track":99.02,"baro_rate":64,"squawk":"3405","category":"A3","desc":"AIRBUS A-320","ownOp":"Aer Lingus","lat":51.804571,"lon":-0.924905},
  {"hex":"a1b2c3","flight":"DAL10   ","r":"N178DZ","t":"B763","alt_baro":12500,"gs":320,"track":315,"baro_rate":1800,"squawk":"7042","category":"A4","desc":"BOEING 767-300","ownOp":"Delta Air Lines","lat":51.7841,"lon":-0.768},
  {"hex":"b2c3d4","flight":"KLM88   ","r":"PH-BXA","t":"B738","alt_baro":28000,"gs":440,"track":40,"squawk":"2201","category":"A3","desc":"BOEING 737-800","ownOp":"KLM","lat":51.8661,"lon":-0.743},
  {"hex":"c3d4e5","flight":"RYR123  ","r":"EI-HEN","t":"B38M","alt_baro":36000,"gs":430,"track":190,"baro_rate":-64,"squawk":"5510","category":"A3","desc":"BOEING 737-8 MAX","ownOp":"Ryanair","lat":51.7461,"lon":-0.813},
  {"hex":"d4e5f6","flight":"VIR3    ","r":"G-VJAM","t":"A35K","alt_baro":41000,"gs":470,"track":240,"squawk":"4012","category":"A5","desc":"AIRBUS A-350-1000","ownOp":"Virgin Atlantic","lat":51.9661,"lon":-0.713},
  {"hex":"e5f6a7","flight":"TEST01  ","r":"G-CYDA","t":"C172","alt_baro":2200,"gs":95,"track":75,"squawk":"7000","category":"A1","lat":51.7861,"lon":-0.913},
  {"hex":"f6a7b8","flight":"COAST1  ","r":"G-HELI","t":"EC35","alt_baro":900,"gs":110,"track":20,"squawk":"1234","category":"A7","lat":51.8461,"lon":-0.863},
  {"hex":"a7b8c9","flight":"AFR12   ","r":"F-HBNB","t":"A320","alt_baro":19000,"gs":380,"track":305,"baro_rate":-1400,"squawk":"3345","category":"A3","lat":51.7261,"lon":-0.613},
  {"hex":"b8c9d0","flight":"EZY45   ","r":"G-EZAA","t":"A20N","alt_baro":33000,"gs":450,"track":150,"squawk":"6060","category":"A3","lat":51.9061,"lon":-0.983},
  {"hex":"c9d0e1","flight":"SQUID32 ","r":"GND","t":"GND","alt_baro":"ground","gs":1.9,"lat":51.822052,"lon":-0.854161},
  {"hex":"d0e1f2","flight":"DLH9    ","r":"D-AECA","t":"E190","alt_baro":9000,"gs":290,"track":350,"baro_rate":1500,"squawk":"1010","category":"A3","lat":51.6461,"lon":-0.863},
  {"hex":"e1f2a3","flight":"SAS54   ","r":"SE-ROA","t":"A20N","alt_baro":38000,"gs":460,"track":80,"squawk":"2452","category":"A3","lat":51.8461,"lon":-0.513},
  {"hex":"ffffff","flight":"FAR1    ","r":"G-FAR","t":"B77W","alt_baro":33000,"gs":450,"track":90,"lat":55.0,"lon":0.0},
  {"hex":"abc123","flight":"NOPOS   ","alt_baro":10000,"gs":200}
 ]
})JSON";

// Sample Open-Meteo response for the weather screen (values in metric; units converted).
const char* const kWeatherFixture = R"JSON({
  "latitude": 51.816, "longitude": -0.813, "utc_offset_seconds": 0, "timezone": "Europe/London",
  "current": {"time":"2026-12-28T11:05","interval":900,"temperature_2m":7.4,"relative_humidity_2m":86,
              "apparent_temperature":5.1,"is_day":1,"precipitation":0.2,"weather_code":3,
              "wind_speed_10m":14.8,"wind_direction_10m":225},
  "hourly": {
    "time": ["2026-12-28T09:00","2026-12-28T10:00","2026-12-28T11:00","2026-12-28T12:00",
             "2026-12-28T13:00","2026-12-28T14:00","2026-12-28T15:00"],
    "temperature_2m": [5.0,6.1,7.4,8.2,8.6,8.0,7.1],
    "weather_code": [3,3,3,61,61,80,3],
    "precipitation_probability": [10,20,30,55,70,40,15],
    "is_day": [1,1,1,1,1,1,1]
  },
  "daily": {"time":["2026-12-28","2026-12-29"],"temperature_2m_max":[9.3,8.9],
            "temperature_2m_min":[2.1,1.4],"sunrise":["2026-12-28T08:08","2026-12-29T08:09"],
            "sunset":["2026-12-28T16:01","2026-12-29T16:02"]}
})JSON";

void savePng(const char* path, TFT_eSPI& tft) {
  static unsigned char rgb[TFT_eSPI::W * TFT_eSPI::H * 3];
  for (int y = 0; y < TFT_eSPI::H; ++y) {
    for (int x = 0; x < TFT_eSPI::W; ++x) {
      const uint16_t c = tft.fb[y][x];
      const int r = ((c >> 11) & 0x1F) * 255 / 31;
      const int g = ((c >> 5) & 0x3F) * 255 / 63;
      const int b = (c & 0x1F) * 255 / 31;
      const int i = (y * TFT_eSPI::W + x) * 3;
      rgb[i] = static_cast<unsigned char>(r);
      rgb[i + 1] = static_cast<unsigned char>(g);
      rgb[i + 2] = static_cast<unsigned char>(b);
    }
  }
  stbi_write_png(path, TFT_eSPI::W, TFT_eSPI::H, 3, rgb, TFT_eSPI::W * 3);
  printf("wrote %s\n", path);
}

std::vector<uint8_t> readFile(const char* path) {
  std::ifstream f(path, std::ios::binary);
  return std::vector<uint8_t>(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
}

}  // namespace

// Host side of map.h: the preview reads the blob from disk instead of the linked binary.
const uint8_t* mapBlobData() {
  static std::vector<uint8_t> blob;
  if (blob.empty()) blob = readFile("src/map_data.bin");
  return blob.data();
}
size_t mapBlobSize() {
  mapBlobData();
  static size_t n = 0;
  if (n == 0) {
    std::ifstream f("src/map_data.bin", std::ios::binary | std::ios::ate);
    n = static_cast<size_t>(f.tellg());
  }
  return n;
}

// Host side of timezone.h: the time zone blob is read from disk as well.
const uint8_t* tzBlobData() {
  static std::vector<uint8_t> blob;
  if (blob.empty()) blob = readFile("src/tz_data.bin");
  return blob.data();
}
size_t tzBlobSize() {
  tzBlobData();
  static size_t n = 0;
  if (n == 0) n = readFile("src/tz_data.bin").size();
  return n;
}

// Host side of roads.h: if tools/preview/roads_demo.bin exists it is used as the runtime
// road cache (to check the CYDR renderer); otherwise the map layer draws the embedded sample
// roads since the preview has no flash partition.
namespace roads {
const std::vector<uint8_t>& demoBlob() {
  static std::vector<uint8_t> blob;
  static bool tried = false;
  if (!tried) {
    tried = true;
    blob = readFile("tools/preview/roads_demo.bin");
  }
  return blob;
}
const uint8_t* blob() {
  const std::vector<uint8_t>& b = demoBlob();
  return b.empty() ? nullptr : b.data();
}
size_t blobSize() { return demoBlob().size(); }
}  // namespace roads

int main() {
  TFT_eSPI tft;
  ui::begin(&tft);

  std::vector<radar::Aircraft> list;
  radar::ParseStats stats;
  if (!radar::parseAdsb(kFixture, strlen(kFixture), kHomeLat, kHomeLon, 50.0f, list, &stats)) {
    printf("fixture parse failed\n");
    return 1;
  }
  printf("parsed %u aircraft (%u in feed)\n", (unsigned)stats.kept, (unsigned)stats.inFeed);

  weather::Data wx;
  if (!weather::parse(kWeatherFixture, strlen(kWeatherFixture), wx)) {
    printf("weather fixture parse failed\n");
    return 1;
  }
  const char* place = nearestPlaceName(mapBlobData(), mapBlobSize(), kHomeLat, kHomeLon, 25.0f);
  printf("nearest place: %s\n", place ? place : "(none)");

  settings::Values sv;  // defaults: km, 5 s, 50 km, light, C / km/h / mm
  ui::setMiles(false);
  ui::setLight(true);

  // ---- light theme (default) ----
  ui::drawRadar(list, kHomeLat, kHomeLon, 50.0f, "14:32", true, 2, -58, 5, wx, sv);
  savePng("tools/preview/out_radar.png", tft);

  // Self-check (regression: tags were not tappable): every pixel of every drawn radar tag must
  // resolve to a flight, and some tag pixels must lie beyond the 20 px icon radius.
  {
    int tagPixels = 0, unresolved = 0, farFromIcon = 0;
    for (int y = 22; y < 220; ++y) {
      for (int x = 0; x < 320; ++x) {
        char hex[8];
        if (!ui::radarTagAt(x, y, hex)) continue;
        tagPixels++;
        const radar::Aircraft* a = radar::findByHex(list, hex);
        if (!a) {
          unresolved++;
          continue;
        }
        const geo::Point p = geo::projectKm(a->lat, a->lon, kHomeLat, kHomeLon, 50.0f, ui::RADAR_R);
        const float dx = x - (ui::RADAR_CX + p.x), dy = y - (ui::RADAR_CY + p.y);
        if (dx * dx + dy * dy > 20.0f * 20.0f) farFromIcon++;
      }
    }
    char hex[8];
    const bool emptyHit = ui::radarTagAt(2, 2, hex);
    printf("tag hit self-check: %d tag px, %d unresolved, %d beyond icon radius, empty-sky hit %d\n",
           tagPixels, unresolved, farFromIcon, emptyHit ? 1 : 0);
    if (tagPixels == 0 || unresolved != 0 || farFromIcon == 0 || emptyHit) {
      printf("FAIL: radar tag hit-test self-check\n");
      return 3;
    }
  }

  ui::drawRadar(list, kHomeLat, kHomeLon, 50.0f, "14:36", true, 63, -82, 5, wx, sv);
  savePng("tools/preview/out_radar_stale.png", tft);

  ui::drawList(list, 0);
  savePng("tools/preview/out_list.png", tft);

  ui::drawSettings(sv, 0, false, "Europe/London", "OSM roads: 50 km, 22,362 ways, 207 KB", false);
  savePng("tools/preview/out_settings.png", tft);
  ui::drawSettings(sv, 1, false, "Europe/London", "OSM roads: 50 km, 22,362 ways, 207 KB", false);
  savePng("tools/preview/out_settings_page2.png", tft);

  ui::drawRoadsProgress(kHomeLat, kHomeLon, 50.0f, 8650752, 12480, 21);
  savePng("tools/preview/out_roads_progress.png", tft);

  ui::drawWeather(wx, sv, place ? place : "Aylesbury");
  savePng("tools/preview/out_weather.png", tft);

  // Miles distance with Celsius weather (independent units), 15 s refresh, 10 mi scope.
  settings::Values svMiles = sv;
  svMiles.miles = true;
  svMiles.refreshIdx = 2;
  svMiles.rangeIdx = 1;  // 10 mi
  ui::setMiles(true);
  ui::drawSettings(svMiles, 0, false, "Europe/London", "OSM roads: 10 mi only - tap ROADS to update", true);
  savePng("tools/preview/out_settings_miles.png", tft);
  ui::drawRadar(list, kHomeLat, kHomeLon, settings::rangeKm(svMiles), "14:32", true, 2, -58, 15, wx, svMiles);
  savePng("tools/preview/out_radar_miles.png", tft);
  svMiles.fahrenheit = true;
  svMiles.mph = true;
  svMiles.inches = true;
  ui::drawWeather(wx, svMiles, place ? place : "Aylesbury");
  savePng("tools/preview/out_weather_imperial.png", tft);
  ui::setMiles(false);

  // Self-check: distance formatting in both units.
  {
    char d[16];
    ui::setMiles(false);
    ui::formatDistance(12.34f, d, sizeof(d));
    const bool kmOk = strcmp(d, "12.3 km") == 0;
    ui::setMiles(true);
    ui::formatDistance(50.0f, d, sizeof(d));
    const bool miOk = strcmp(d, "31.1 mi") == 0;
    ui::setMiles(false);
    printf("distance format self-check: km %d mi %d\n", kmOk ? 1 : 0, miOk ? 1 : 0);
    if (!kmOk || !miOk) {
      printf("FAIL: distance format self-check\n");
      return 4;
    }
  }

  // Self-check: time zone lookup from the fixture home coordinates.
  {
    const TimezoneHit hit = tz::lookup(kHomeLat, kHomeLon);
    const bool ok = hit.name && hit.posix && strcmp(hit.name, "Europe/London") == 0 &&
                    strcmp(hit.posix, "GMT0BST,M3.5.0/1,M10.5.0") == 0;
    printf("timezone self-check: %s\n", ok ? "ok" : "FAIL");
    if (!ok) return 5;
  }

  const radar::Aircraft* ein = radar::findByHex(list, "4ca294");
  if (!ein) return 2;

  ui::drawDetail(*ein, false);
  savePng("tools/preview/out_detail_loading.png", tft);

  const std::vector<uint8_t> jpg = readFile("tools/preview/sample_photo.jpg");
  if (ui::drawPhoto(jpg, "raymond")) {
    savePng("tools/preview/out_detail_photo.png", tft);
  } else {
    printf("drawPhoto failed (jpeg %u bytes)\n", (unsigned)jpg.size());
  }

  ui::drawDetail(*ein, true);
  ui::drawPhotoPlaceholder(*ein, "no photo available");
  savePng("tools/preview/out_detail_nophoto.png", tft);

  // Detail for the nearest aircraft (BAW676 has the longest operator strings).
  if (const radar::Aircraft* baw = radar::findByHex(list, "40838d")) {
    ui::drawDetail(*baw, false);
    savePng("tools/preview/out_detail_baw.png", tft);
  }

  // ---- dark theme ----
  ui::setLight(false);
  settings::Values svDark = sv;
  svDark.light = false;
  ui::drawRadar(list, kHomeLat, kHomeLon, 50.0f, "14:32", true, 2, -58, 5, wx, svDark);
  savePng("tools/preview/out_radar_dark.png", tft);
  ui::drawList(list, 0);
  savePng("tools/preview/out_list_dark.png", tft);
  ui::drawDetail(*ein, true);
  savePng("tools/preview/out_detail_dark.png", tft);
  ui::drawSettings(svDark, 0, false, "Europe/London", "OSM roads: 50 km, 22,362 ways, 207 KB", false);
  savePng("tools/preview/out_settings_dark.png", tft);
  ui::drawWeather(wx, svDark, place ? place : "Aylesbury");
  savePng("tools/preview/out_weather_dark.png", tft);

  // ---- setup / calibration screens (light) ----
  ui::setLight(true);
  ui::drawPortalScreen("CYD-Radar", "192.168.4.1");
  savePng("tools/preview/out_portal.png", tft);
  ui::drawCalibrationIntro();
  savePng("tools/preview/out_calibration.png", tft);

  std::vector<radar::Aircraft> empty;
  ui::drawRadar(empty, kHomeLat, kHomeLon, 50.0f, "14:32", true, 2, -58, 5, wx, sv);
  savePng("tools/preview/out_radar_empty.png", tft);

  // Weather placeholder state (before the first fetch).
  weather::Data noWx;
  ui::drawWeather(noWx, sv, place ? place : "Aylesbury");
  savePng("tools/preview/out_weather_loading.png", tft);

  return 0;
}
