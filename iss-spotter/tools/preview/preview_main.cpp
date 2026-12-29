// Desktop preview for the ISS Spotter screens. Build (from the project root):
//   g++ -std=gnu++17 -O1 -I ../preview -I src -I ../shared/cyd_core/src ^
//       tools/preview/preview_main.cpp src/ui.cpp ../shared/cyd_core/src/theme.cpp ^
//       ../shared/cyd_core/src/geo.cpp -o tools/preview/preview.exe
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

IssPass makePass(time_t aos, int durationMin, float maxEl, float azStart, float azPeak, float azStop) {
  IssPass p;
  p.aos = aos;
  p.los = aos + durationMin * 60;
  p.max = aos + durationMin * 30;
  p.maxEl = maxEl;
  p.azStart = azStart;
  p.azPeak = azPeak;
  p.azStop = azStop;
  for (int i = 0; i < kIssTrackPoints; ++i) {
    const float t = static_cast<float>(i) / (kIssTrackPoints - 1);
    float az, el;
    if (t < 0.5f) {
      const float u = t * 2.0f;
      az = azStart + (azPeak - azStart) * u;
      el = 10.0f + (maxEl - 10.0f) * sinf(u * 1.5707963f);
    } else {
      const float u = (t - 0.5f) * 2.0f;
      az = azPeak + (azStop - azPeak) * u;
      el = maxEl + (10.0f - maxEl) * (1.0f - cosf(u * 1.5707963f));
    }
    p.az[i] = az;
    p.el[i] = el;
  }
  return p;
}

issui::Model fixture(time_t now) {
  issui::Model m;
  m.now = now;
  m.haveTle = true;
  m.light = true;
  m.tleAt = now - 3 * 3600;
  m.passes.count = 2;
  m.passes.passes[0] = makePass(now + 22 * 60, 10, 42.0f, 225.0f, 156.0f, 77.0f);
  m.passes.passes[1] = makePass(now + 110 * 60, 6, 21.0f, 258.0f, 196.0f, 120.0f);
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
  issui::begin(&tft);
  const time_t now = utc(2026, 12, 29, 18, 20);
  issui::Model m = fixture(now);
  setLightTheme(true);
  issui::draw(m);
  savePng("tools/preview/out_iss.png");

  setLightTheme(false);
  m.light = false;
  issui::draw(m);
  savePng("tools/preview/out_iss_dark.png");

  // Active pass state, light theme.
  setLightTheme(true);
  m.light = true;
  m.now = m.passes.passes[0].aos + 5 * 60;
  issui::draw(m);
  savePng("tools/preview/out_iss_now.png");

  // No visible pass state.
  m.now = now;
  m.passes.count = 0;
  issui::draw(m);
  savePng("tools/preview/out_iss_none.png");
  return 0;
}
