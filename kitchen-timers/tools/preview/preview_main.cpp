// Desktop preview for the Kitchen Timers & Converter screens. Build (from the project root):
//   g++ -std=gnu++17 -O1 -I ../preview -I src -I ../shared/cyd_core/src ^
//       tools/preview/preview_main.cpp src/ui.cpp src/timer_logic.cpp src/converters.cpp ^
//       ../shared/cyd_core/src/theme.cpp -o tools/preview/preview.exe
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb_image_write.h"

#include <cstdio>

#include "TFT_eSPI.h"
#include "theme.h"
#include "timer_logic.h"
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

ktui::Model makeModel(bool light) {
  ktui::Model m;
  m.light = light;
  TimerState& a = m.timers[0];
  timerAdd(a, 10UL * 60 * 1000, 0);
  a.running = true;
  a.lastTickMs = 0;
  a.remainingMs = 4 * 60 * 1000 + 32 * 1000;
  a.totalMs = 10 * 60 * 1000;
  TimerState& b = m.timers[1];
  timerAdd(b, 90UL * 60 * 1000, 0);
  b.remainingMs = 90UL * 60 * 1000;
  b.totalMs = 90UL * 60 * 1000;
  TimerState& c = m.timers[2];
  timerAdd(c, 5UL * 60 * 1000, 0);
  timerTick(c, 0);
  c.running = true;
  c.lastTickMs = 0;
  c.remainingMs = 5000;
  c.totalMs = 5 * 60 * 1000;
  timerTick(c, 5000);
  return m;
}

}  // namespace

int main() {
  ktui::begin(&tft);

  setLightTheme(true);
  ktui::Model m = makeModel(true);
  m.screen = ktui::Screen::Home;
  ktui::draw(m);
  savePng("tools/preview/out_timers_home.png");

  setLightTheme(false);
  m.light = false;
  ktui::draw(m);
  savePng("tools/preview/out_timers_home_dark.png");

  setLightTheme(true);
  m = makeModel(true);
  m.selected = 0;
  m.screen = ktui::Screen::Timer;
  ktui::draw(m);
  savePng("tools/preview/out_timers_running.png");

  m.selected = 2;
  ktui::draw(m);
  savePng("tools/preview/out_timers_done.png");

  // Alarm pulse state while timer 3 is finished.
  m.alarmActive = true;
  m.alarmPhase = true;
  ktui::draw(m);
  savePng("tools/preview/out_timers_alarm_timer.png");
  m.screen = ktui::Screen::Home;
  ktui::draw(m);
  savePng("tools/preview/out_timers_alarm.png");

  m = makeModel(true);
  m.selected = 1;
  m.screen = ktui::Screen::Custom;
  snprintf(m.customBuf, sizeof(m.customBuf), "7");
  m.customUnit = 0;
  ktui::draw(m);
  savePng("tools/preview/out_timers_custom.png");

  m = makeModel(true);
  m.screen = ktui::Screen::Converter;
  m.convCat = 0;
  m.convSwap = false;
  snprintf(m.convInput, sizeof(m.convInput), "180");
  ktui::draw(m);
  savePng("tools/preview/out_converter_temp.png");

  m.convCat = 1;
  m.convSwap = false;
  snprintf(m.convInput, sizeof(m.convInput), "500");
  ktui::draw(m);
  savePng("tools/preview/out_converter_weight.png");

  m.convCat = 2;
  m.convSwap = true;
  snprintf(m.convInput, sizeof(m.convInput), "2");
  ktui::draw(m);
  savePng("tools/preview/out_converter_cups.png");
  return 0;
}
