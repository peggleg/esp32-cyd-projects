// Desktop preview for the Aurora & Space Weather screens. Build (from the project root):
//   g++ -std=gnu++17 -O1 -I ../../preview -I src -I ../../shared/cyd_core/src ^
//       -I .pio/libdeps/esp32dev/ArduinoJson/src tools/preview/preview_main.cpp src/ui.cpp ^
//       src/aurora_logic.cpp ../../shared/cyd_core/src/theme.cpp -o tools/preview/preview.exe
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb_image_write.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <ctime>

#include "TFT_eSPI.h"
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

auroraui::Model stormModel(time_t now, bool light) {
  auroraui::Model m;
  m.light = light;
  m.loading = false;
  m.haveData = true;
  m.now = now;
  m.updatedAt = now - 2 * 60;
  m.kp.count = 10;
  const float vals[10] = {2.33f, 2.67f, 3.33f, 5.33f, 5.67f, 6.33f, 5.0f, 4.33f, 3.67f, 3.0f};
  for (int i = 0; i < 10; ++i) {
    m.kp.pts[i].t = now - 4 * 3600 + i * 3 * 3600;
    m.kp.pts[i].kp = vals[i];
    m.kp.pts[i].observed = i < 4;
  }
  m.kp.currentKp = 5.33f;
  m.kp.next24MaxKp = 6.33f;
  m.windKms = 606.0f;
  m.bzNt = -7.0f;
  snprintf(m.flare, sizeof(m.flare), "B4.1");
  m.cloudPct = 35.0f;
  m.sunElevation = -42.0f;
  m.geomagLat = 53.8f;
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
  auroraui::begin(&tft);
  const time_t now = utc(2026, 12, 29, 22, 0);

  setLightTheme(true);
  auroraui::Model m = stormModel(now, true);
  auroraui::draw(m);
  savePng("tools/preview/out_aurora.png");

  setLightTheme(false);
  m.light = false;
  auroraui::draw(m);
  savePng("tools/preview/out_aurora_dark.png");

  setLightTheme(true);
  m = stormModel(now, true);
  m.kp.currentKp = 2.0f;
  m.kp.next24MaxKp = 2.33f;
  m.windKms = 380.0f;
  m.bzNt = 2.0f;
  snprintf(m.flare, sizeof(m.flare), "C1.2");
  m.sunElevation = 12.0f;
  m.cloudPct = 80.0f;
  auroraui::draw(m);
  savePng("tools/preview/out_aurora_quiet.png");
  return 0;
}
