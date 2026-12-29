// Desktop preview for the Marine & Surf screens. Build (from the project root):
//   g++ -std=gnu++17 -O1 -I ../../preview -I src -I ../../shared/cyd_core/src ^
//       -I .pio/libdeps/esp32dev/ArduinoJson/src tools/preview/preview_main.cpp src/ui.cpp ^
//       src/marine_logic.cpp ../../shared/cyd_core/src/geo.cpp ^
//       ../../shared/cyd_core/src/theme.cpp -o tools/preview/preview.exe
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb_image_write.h"

#include <cstdio>
#include <cstdlib>
#include <ctime>

#include "TFT_eSPI.h"
#include "marine_logic.h"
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

marineui::Model makeModel(time_t now, bool light) {
  marineui::Model m;
  m.light = light;
  m.loading = false;
  m.haveData = true;
  m.haveMarine = true;
  m.now = now;
  m.updatedAt = now - 4 * 60;
  MarineData& d = m.marine;
  d.valid = true;
  d.cur.waveH = 1.6f;
  d.cur.wavePeriod = 9.0f;
  d.cur.waveDir = 270.0f;
  d.cur.swellH = 1.2f;
  d.cur.swellPeriod = 8.0f;
  d.cur.swellDir = 225.0f;
  d.cur.sstC = 11.7f;
  const float waves[5] = {0.9f, 1.4f, 2.7f, 3.4f, 2.1f};
  for (int i = 0; i < 5; ++i) {
    d.days[i].weekdayMon0 = (1 + i) % 7;  // 29 Dec 2026 is a Tuesday
    d.days[i].waveMax = waves[i];
    d.days[i].periodMax = 9.0f + i * 0.5f;
    d.days[i].swellMax = waves[i] * 0.7f;
    d.days[i].windWaveMax = waves[i] * 0.5f;
  }
  d.dayCount = 5;
  m.wind.valid = true;
  m.wind.speedKmh = 18.0f;
  m.wind.gustKmh = 29.0f;
  m.wind.dir = 315.0f;
  m.wind.tempC = 9.4f;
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
  marineui::begin(&tft);
  const time_t now = utc(2026, 12, 29, 17, 45);

  setLightTheme(true);
  marineui::Model m = makeModel(now, true);
  marineui::draw(m);
  savePng("tools/preview/out_marine.png");

  setLightTheme(false);
  m.light = false;
  marineui::draw(m);
  savePng("tools/preview/out_marine_dark.png");

  setLightTheme(true);
  m = makeModel(now, true);
  m.marine.cur.waveH = 0.2f;
  m.marine.cur.wavePeriod = 4.0f;
  m.marine.cur.swellH = 0.1f;
  m.marine.cur.swellPeriod = 4.0f;
  m.wind.speedKmh = 8.0f;
  marineui::draw(m);
  savePng("tools/preview/out_marine_flat.png");

  m = makeModel(now, true);
  m.haveMarine = false;
  m.marine = MarineData{};
  m.message[0] = 0;
  snprintf(m.message, sizeof(m.message), "No sea data - set a coastal spot in SETUP");
  marineui::draw(m);
  savePng("tools/preview/out_marine_inland.png");
  return 0;
}
