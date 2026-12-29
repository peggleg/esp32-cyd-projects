// Desktop preview for the Stargazing Tonight screens. Build (from the project root):
//   g++ -std=gnu++17 -O1 -I ../../preview -I src -I ../../shared/cyd_core/src ^
//       -I ../../shared/astro/src -I .pio/libdeps/esp32dev/ArduinoJson/src ^
//       tools/preview/preview_main.cpp src/ui.cpp src/stargaze_logic.cpp ^
//       ../../shared/astro/src/astro.cpp ../../shared/cyd_core/src/theme.cpp ^
//       -o tools/preview/preview.exe
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb_image_write.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>

#include "TFT_eSPI.h"
#include "stargaze_logic.h"
#include "theme.h"
#include "ui.h"

namespace {

TFT_eSPI tft;

void savePng(const char* path) {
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

time_t utc(int y, int mo, int d, int h, int mi) {
  struct tm t {};
  t.tm_year = y - 1900;
  t.tm_mon = mo - 1;
  t.tm_mday = d;
  t.tm_hour = h;
  t.tm_min = mi;
#ifdef _WIN32
  return _mkgmtime(&t);
#else
  return timegm(&t);
#endif
}

SkyForecast makeForecast(time_t start, const float clouds[], int n) {
  SkyForecast f;
  for (int i = 0; i < n; ++i) {
    SkyHour& h = f.hours[f.count++];
    h.t = start + i * 3600;
    h.cloud = clouds[i];
    h.cloudLow = clouds[i] * 0.65f;
    h.cloudMid = clouds[i] * 0.8f;
    h.cloudHigh = clouds[i] * 0.9f;
    h.visibilityM = 24000.0f;
    h.humidity = 72.0f;
    h.dewPoint = 2.0f;
    h.temp = 5.0f;
    h.wind = 9.0f;
  }
  return f;
}

skyui::Model makeModel(time_t now, bool light) {
  static const float clouds[] = {80, 70, 55, 35, 12, 5, 8, 20, 42, 68, 84, 90, 78};
  const SkyForecast f = makeForecast(utc(2026, 12, 29, 18, 0), clouds, 13);
  skyui::Model m;
  m.light = light;
  m.loading = false;
  m.haveData = true;
  m.now = now;
  m.updatedAt = now - 3 * 60;
  buildNightPlan(f, 51.8161f, -0.8130f, now, m.plan);
  return m;
}

}  // namespace

int main() {
  #ifdef _WIN32
  _putenv_s("TZ", "UTC0");
  _tzset();
#else
  setenv("TZ", "UTC0", 1);
  tzset();
#endif
  skyui::begin(&tft);
  const time_t now = utc(2026, 12, 29, 21, 30);

  setLightTheme(false);
  skyui::Model m = makeModel(now, false);
  skyui::draw(m);
  savePng("tools/preview/out_stars.png");

  // Daylight, looking ahead to tonight.
  m = makeModel(utc(2026, 12, 29, 14, 0), false);
  skyui::draw(m);
  savePng("tools/preview/out_stars_day.png");

  setLightTheme(true);
  m = makeModel(now, true);
  skyui::draw(m);
  savePng("tools/preview/out_stars_light.png");
  return 0;
}
