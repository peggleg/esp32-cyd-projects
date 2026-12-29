// Desktop preview for the Medication Reminder screens. Build (from the project root):
//   g++ -std=gnu++17 -O1 -I ../../preview -I src -I ../../shared/cyd_core/src ^
//       tools/preview/preview_main.cpp src/ui.cpp src/med_logic.cpp ^
//       ../../shared/cyd_core/src/theme.cpp -o tools/preview/preview.exe
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb_image_write.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>

#include "TFT_eSPI.h"
#include "med_logic.h"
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

medui::Model makeModel(time_t now, bool light) {
  medui::Model m;
  m.light = light;
  m.haveClock = true;
  m.now = now;
  parseSchedule("Metformin 08:00 daily; Vitamin D 12:30 weekdays; Atorvastatin 20:00 daily", m.sched);
  m.next = nextDose(m.sched, now, m.statusDay, m.statusVal);
  m.todayCount = todaysDoses(m.sched, now, m.todayIdx, kMaxReminders);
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
  medui::begin(&tft);
  const time_t now = utc(2026, 12, 29, 7, 41);

  setLightTheme(true);
  medui::Model m = makeModel(now, true);
  medui::draw(m);
  savePng("tools/preview/out_med.png");

  setLightTheme(false);
  m.light = false;
  medui::draw(m);
  savePng("tools/preview/out_med_dark.png");

  // Dose due (overdue).
  setLightTheme(true);
  m = makeModel(utc(2026, 12, 29, 8, 25), true);
  medui::draw(m);
  savePng("tools/preview/out_med_due.png");

  // Empty schedule.
  medui::Model empty;
  empty.light = true;
  empty.haveClock = true;
  empty.now = now;
  medui::draw(empty);
  savePng("tools/preview/out_med_empty.png");
  return 0;
}
