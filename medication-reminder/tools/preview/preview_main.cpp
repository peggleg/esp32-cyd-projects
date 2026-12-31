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
  parseSchedule("Metformin 08:00 daily 2 tablets; Vitamin D 12:30 weekdays 1 capsule; Atorvastatin 20:00 daily 1 tablet", m.sched);
  m.next = nextDose(m.sched, now, m.statusDay, m.statusVal);
  m.todayCount = todaysDoses(m.sched, now, m.todayIdx, kMaxReminders);
  return m;
}

// Full 24-entry schedule for paging previews: every 15 min from 08:00 to 13:45, daily.
medui::Model makeManyModel(time_t now, bool light) {
  medui::Model m;
  m.light = light;
  m.haveClock = true;
  m.now = now;
  for (int i = 0; i < kMaxReminders; ++i) {
    Reminder r;
    snprintf(r.name, sizeof(r.name), "Med %02d", i + 1);
    r.hour = static_cast<uint8_t>(8 + (i * 15) / 60);
    r.minute = static_cast<uint8_t>((i * 15) % 60);
    r.days = 0x7F;
    r.doseTenths = static_cast<uint16_t>(((i % 3) + 1) * 10);
    r.doseUnit = static_cast<uint8_t>(DoseUnit::Tablet);
    setScheduleEntry(m.sched, -1, r);
  }
  for (int i = 0; i < 4; ++i) {
    m.statusDay[i] = 20261229;
    m.statusVal[i] = 1;
  }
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

  // Dose due (overdue), static and alarm-pulse states.
  setLightTheme(true);
  m = makeModel(utc(2026, 12, 29, 8, 25), true);
  medui::draw(m);
  savePng("tools/preview/out_med_due.png");
  m.alarmActive = true;
  m.alarmPhase = true;
  medui::draw(m);
  savePng("tools/preview/out_med_alarm.png");

  // Empty schedule.
  medui::Model empty;
  empty.light = true;
  empty.haveClock = true;
  empty.now = now;
  medui::draw(empty);
  savePng("tools/preview/out_med_empty.png");

  // On-device editor screens.
  setLightTheme(true);
  m = makeModel(now, true);
  m.screen = medui::Screen::List;
  medui::draw(m);
  savePng("tools/preview/out_med_list.png");

  // 24 entries: list paging (2/3 and 3/3) and TODAY card paging (2/6).
  const time_t manyNow = utc(2026, 12, 29, 9, 15);
  m = makeManyModel(manyNow, true);
  m.screen = medui::Screen::List;
  m.listPage = 1;
  medui::draw(m);
  savePng("tools/preview/out_med_list_page2.png");
  m.listPage = 2;
  medui::draw(m);
  savePng("tools/preview/out_med_list_page3.png");

  m = makeManyModel(manyNow, true);
  m.todayPage = 1;
  medui::draw(m);
  savePng("tools/preview/out_med_today_page2.png");

  m = makeModel(now, true);
  m.screen = medui::Screen::Edit;
  m.editIndex = 0;
  m.draft = m.sched.items[0];
  medui::draw(m);
  savePng("tools/preview/out_med_edit.png");

  m = makeModel(now, true);
  m.screen = medui::Screen::NamePad;
  m.editIndex = -1;
  m.draft = Reminder{};
  snprintf(m.draft.name, sizeof(m.draft.name), "VITAMIN D3");
  m.shift = true;
  medui::draw(m);
  savePng("tools/preview/out_med_name.png");
  m.shift = false;
  snprintf(m.draft.name, sizeof(m.draft.name), "Vitamin D3");
  medui::draw(m);
  savePng("tools/preview/out_med_name_lower.png");

  m = makeModel(now, true);
  m.screen = medui::Screen::TimePad;
  m.editIndex = -1;
  m.draft = Reminder{};
  snprintf(m.draft.name, sizeof(m.draft.name), "VITAMIN D3");
  snprintf(m.timeDigits, sizeof(m.timeDigits), "1230");
  medui::draw(m);
  savePng("tools/preview/out_med_time.png");

  m = makeModel(now, true);
  m.screen = medui::Screen::Days;
  m.editIndex = -1;
  m.draft = Reminder{};
  snprintf(m.draft.name, sizeof(m.draft.name), "VITAMIN D3");
  m.draft.days = 0x1F;
  medui::draw(m);
  savePng("tools/preview/out_med_days.png");

  // Dose picker and amount keypad.
  m = makeModel(now, true);
  m.screen = medui::Screen::Dose;
  m.editIndex = -1;
  m.draft = Reminder{};
  snprintf(m.draft.name, sizeof(m.draft.name), "Metformin");
  m.draft.doseTenths = 20;
  m.draft.doseUnit = static_cast<uint8_t>(DoseUnit::Tablet);
  medui::draw(m);
  savePng("tools/preview/out_med_dose.png");

  m = makeModel(now, true);
  m.screen = medui::Screen::DoseAmount;
  m.editIndex = -1;
  m.draft = Reminder{};
  snprintf(m.draft.name, sizeof(m.draft.name), "Metformin");
  snprintf(m.doseDigits, sizeof(m.doseDigits), "2.5");
  medui::draw(m);
  savePng("tools/preview/out_med_amount.png");
  return 0;
}
