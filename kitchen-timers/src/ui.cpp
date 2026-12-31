#include "ui.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "converters.h"
#include "theme.h"

namespace ktui {
namespace {

TFT_eSPI* g_tft = nullptr;

constexpr int BACK_X = 6, BACK_Y = 2, BACK_W = 74, BACK_H = 20;
constexpr int HOME_CONV_X = 214, HOME_CONV_Y = 3, HOME_CONV_W = 48, HOME_CONV_H = 18;
constexpr int HOME_VOL_X = 238, HOME_VOL_Y = 214, HOME_VOL_W = 74, HOME_VOL_H = 22;
constexpr int HOME_SLEEP_X = 160, HOME_SLEEP_Y = 214, HOME_SLEEP_W = 74, HOME_SLEEP_H = 22;
constexpr int SLEEP_DEC_X = 20, SLEEP_DEC_Y = 116, SLEEP_DEC_W = 130, SLEEP_DEC_H = 44;
constexpr int SLEEP_INC_X = 170, SLEEP_INC_Y = 116, SLEEP_INC_W = 130, SLEEP_INC_H = 44;
constexpr int SLEEP_DONE_X = 8, SLEEP_DONE_Y = 182, SLEEP_DONE_W = 304, SLEEP_DONE_H = 34;

void text(const char* s, int x, int y, uint8_t font, uint16_t color, uint8_t datum = TL_DATUM) {
  g_tft->setTextFont(font);
  g_tft->setTextSize(1);
  g_tft->setTextDatum(datum);
  g_tft->setTextColor(color);
  g_tft->drawString(s, x, y);
}

void pill(int x, int y, int w, int h, const char* label, uint16_t fill, uint16_t line,
          uint16_t fg, uint8_t font = 2, bool border = true) {
  g_tft->fillRoundRect(x, y, w, h, 8, fill);
  if (border) g_tft->drawRoundRect(x, y, w, h, 8, line);
  const int ty = font == 2 ? (y + (h - 16) / 2 + 1) : (y + (h - 8) / 2 + 1);
  text(label, x + w / 2, ty, font, fg, TC_DATUM);
}

void bigTime(const char* s, int cx, int y, uint16_t color) {
  // Groups separated by ':'; colons are drawn as dots so classic Font 6 digits are enough.
  char groups[3][8] = {{0}};
  int ng = 0;
  const char* p = s;
  while (*p && ng < 3) {
    int i = 0;
    while (*p && *p != ':' && i < 7) groups[ng][i++] = *p++;
    groups[ng][i] = 0;
    ++ng;
    if (*p == ':') ++p;
  }
  g_tft->setTextFont(6);
  int widths[3] = {0, 0, 0};
  int total = 0;
  for (int i = 0; i < ng; ++i) {
    widths[i] = g_tft->textWidth(groups[i]);
    total += widths[i];
  }
  const int colonW = 14;
  const int nColons = ng > 1 ? ng - 1 : 0;
  total += nColons * colonW;
  int x = cx - total / 2;
  for (int i = 0; i < ng; ++i) {
    text(groups[i], x, y, 6, color);
    x += widths[i];
    if (i + 1 < ng) {
      g_tft->fillCircle(x + colonW / 2, y + 15, 2, color);
      g_tft->fillCircle(x + colonW / 2, y + 34, 2, color);
      x += colonW;
    }
  }
}

const char* customUnitLabel(int u) {
  if (u == 1) return "SEC";
  if (u == 2) return "HRS";
  return "MIN";
}

void convInfo(const Model& m, const char*& fromUnit, const char*& toUnit, double& result) {
  const double v = atof(m.convInput);
  if (m.convCat == 0) {
    if (!m.convSwap) {
      fromUnit = "C";
      toUnit = "F";
      result = conv::cToF(v);
    } else {
      fromUnit = "F";
      toUnit = "C";
      result = conv::fToC(v);
    }
  } else if (m.convCat == 1) {
    if (!m.convSwap) {
      fromUnit = "g";
      toUnit = "oz";
      result = conv::gramsToOunces(v);
    } else {
      fromUnit = "oz";
      toUnit = "g";
      result = conv::ouncesToGrams(v);
    }
  } else {
    if (!m.convSwap) {
      fromUnit = "ml";
      toUnit = "cup";
      result = conv::mlToCups(v);
    } else {
      fromUnit = "cup";
      toUnit = "ml";
      result = conv::cupsToMl(v);
    }
  }
}

void drawTopBar(const char* title) {
  const Palette& p = palette();
  g_tft->fillRect(0, 0, W, 24, p.bar);
  g_tft->fillRect(0, 23, W, 1, p.cardLine);
  text(title, 8, 5, 2, p.label);
}

void drawCalChip() {
  const Palette& p = palette();
  g_tft->fillRoundRect(CAL_X, CAL_Y, CAL_W, CAL_H, 6, p.btn);
  g_tft->drawRoundRect(CAL_X, CAL_Y, CAL_W, CAL_H, 6, p.btnLine);
  text("CAL", CAL_X + CAL_W / 2, CAL_Y + 5, 1, p.label, TC_DATUM);
}

void drawBackTitle(const char* title, const char* backLabel) {
  drawTopBar("");
  const Palette& p = palette();
  pill(BACK_X, BACK_Y, BACK_W, BACK_H, backLabel, p.btn, p.btnLine, p.label, 2);
  text(title, 92, 5, 2, p.label);
  drawCalChip();
}

void drawThemeChip(const Model& m) {
  const Palette& p = palette();
  g_tft->fillRoundRect(THEME_X, THEME_Y, THEME_W, THEME_H, 6, p.btn);
  g_tft->drawRoundRect(THEME_X, THEME_Y, THEME_W, THEME_H, 6, p.btnLine);
  text(m.light ? "DARK" : "LIGHT", THEME_X + THEME_W / 2, THEME_Y + 5, 1, p.label, TC_DATUM);
}

void drawKeypad(int topY, int keyH, int gapY, const char* const keys[12], int accentIdx) {
  const Palette& p = palette();
  const int xs[3] = {8, 112, 216};
  for (int i = 0; i < 12; ++i) {
    const int row = i / 3;
    const int col = i % 3;
    const int y = topY + row * (keyH + gapY);
    if (i == accentIdx) {
      pill(xs[col], y, 96, keyH, keys[i], p.accent, p.accent, p.onAccent, 2, false);
    } else {
      pill(xs[col], y, 96, keyH, keys[i], p.btn, p.btnLine, p.label, 2);
    }
  }
}

// Time text + progress bar of one Home card, repainted in place for the once-per-second tick.
void drawHomeTimerLive(const Model& m, int i) {
  const Palette& p = palette();
  const TimerState& t = m.timers[i];
  const int y = 30 + i * 62;
  const bool pulse = t.finished && m.alarmActive && m.alarmPhase;
  const uint16_t bg = pulse ? p.bad : p.card;
  // Clear only the right-hand time block (font 4 at y+13, right-aligned at W-16) and bar strip.
  g_tft->fillRect(176, y + 9, 132, 36, bg);
  char buf[20];
  formatTimer(t.remainingMs, buf, sizeof(buf));
  text(buf, W - 16, y + 13, 4, pulse ? p.onAccent : (t.finished ? p.bad : p.ink), TR_DATUM);
  g_tft->fillRect(16, y + 43, W - 32, 8, bg);
  if (t.totalMs > 0) {
    const int barW = W - 36;
    g_tft->fillRoundRect(18, y + 45, barW, 4, 2, pulse ? p.onAccent : p.panel);
    int fw = static_cast<int>(lroundf(static_cast<float>(barW) * t.remainingMs / t.totalMs));
    if (fw < 2 && t.remainingMs > 0) fw = 2;
    if (fw > barW) fw = barW;
    if (fw > 0) g_tft->fillRoundRect(18, y + 45, fw, 4, 2, pulse ? p.card : (t.finished ? p.bad : p.accent));
  }
}

// Big time + progress bar on the Timer screen, repainted in place for the once-per-second tick.
void drawTimerLive(const Model& m) {
  const Palette& p = palette();
  const TimerState& t = m.timers[m.selected];
  char buf[32];
  formatTimer(t.remainingMs, buf, sizeof(buf));
  g_tft->fillRect(60, 28, 200, 56, p.bg);
  bigTime(buf, W / 2, 32, t.finished ? p.bad : p.ink);
  g_tft->fillRect(14, 84, W - 28, 14, p.bg);
  const int barX = 16, barW = W - 32, barY = 88;
  g_tft->fillRoundRect(barX, barY, barW, 6, 3, p.panel);
  if (t.totalMs > 0) {
    int fw = static_cast<int>(lroundf(static_cast<float>(barW) * t.remainingMs / t.totalMs));
    if (fw > barW) fw = barW;
    if (fw > 0) g_tft->fillRoundRect(barX, barY, fw, 6, 3, t.finished ? p.bad : p.accent);
  }
}

void drawHome(const Model& m) {
  const Palette& p = palette();
  const char* title = "KITCHEN TIMERS";
  drawTopBar(title);
  drawThemeChip(m);
  drawCalChip();
  pill(HOME_CONV_X, HOME_CONV_Y, HOME_CONV_W, HOME_CONV_H, "CONVERT", p.btn, p.btnLine, p.label, 1);

  for (int i = 0; i < 3; ++i) {
    const TimerState& t = m.timers[i];
    const int y = 30 + i * 62;
    const bool pulse = t.finished && m.alarmActive && m.alarmPhase;
    g_tft->fillRoundRect(8, y, W - 16, 56, 10, pulse ? p.bad : p.card);
    g_tft->drawRoundRect(8, y, W - 16, 56, 10, t.finished ? p.bad : p.cardLine);
    char buf[20];
    snprintf(buf, sizeof(buf), "TIMER %d", i + 1);
    text(buf, 18, y + 7, 2, pulse ? p.onAccent : p.label);
    const char* state = "READY";
    uint16_t sc = pulse ? p.onAccent : p.faint;
    if (t.finished) {
      state = "TIME'S UP";
      sc = pulse ? p.onAccent : p.bad;
    } else if (t.running) {
      state = "RUNNING";
      sc = p.accent;
    } else if (t.remainingMs > 0) {
      state = "PAUSED";
      sc = p.warn;
    }
    text(state, 18, y + 29, 1, sc);
    drawHomeTimerLive(m, i);
  }
  static const uint8_t kVolPct[3] = {25, 50, 100};
  const uint8_t vi = m.volume < 3 ? m.volume : 0;
  char volBuf[16];
  snprintf(volBuf, sizeof(volBuf), "VOL %u%%", kVolPct[vi]);
  pill(HOME_VOL_X, HOME_VOL_Y, HOME_VOL_W, HOME_VOL_H, volBuf, p.btn, p.btnLine, p.label, 2);
  char sleepBuf[16];
  snprintf(sleepBuf, sizeof(sleepBuf), "SLEEP %um", m.sleepMinutes);
  pill(HOME_SLEEP_X, HOME_SLEEP_Y, HOME_SLEEP_W, HOME_SLEEP_H, sleepBuf, p.btn, p.btnLine, p.label, 2);
  text("Tap a timer to start", 8, 228, 1, p.faint);
}

void drawTimer(const Model& m) {
  const Palette& p = palette();
  char buf[32];
  snprintf(buf, sizeof(buf), "TIMER %d", m.selected + 1);
  drawBackTitle(buf, "< BACK");
  drawThemeChip(m);
  const TimerState& t = m.timers[m.selected];

  drawTimerLive(m);

  static const char* const kPresets[5] = {"+1m", "+5m", "+10m", "+30m", "+1h"};
  for (int i = 0; i < 5; ++i) pill(8 + i * 62, 102, 56, 30, kPresets[i], p.btn, p.btnLine, p.label, 2);

  if (t.finished) {
    const bool pulse = m.alarmActive && m.alarmPhase;
    pill(8, 138, W - 16, 36, "STOP ALARM", pulse ? p.ink : p.bad, pulse ? p.ink : p.bad, p.onAccent, 2, false);
    if (pulse) {
      for (int i = 0; i < 3; ++i) g_tft->drawRoundRect(1 + i, 1 + i, W - 2 - 2 * i, H - 2 - 2 * i, 10, p.bad);
    }
  } else {
    const bool canToggle = t.remainingMs > 0;
    const bool running = t.running;
    pill(8, 138, 186, 36, running ? "PAUSE" : "START",
         canToggle ? p.accent : p.btnDisabled, p.accent,
         canToggle ? p.onAccent : p.btnDisabledInk, 2, false);
    const bool canClear = t.totalMs > 0;
    pill(202, 138, 110, 36, "CLEAR", p.btn, p.btnLine, canClear ? p.label : p.btnDisabledInk, 2);
  }

  pill(8, 184, 186, 30, "CUSTOM TIME", p.btn, p.btnLine, p.label, 2);
  pill(202, 184, 110, 30, "CONVERTER", p.btn, p.btnLine, p.label, 2);
  text("Timers keep running while you use other screens", 8, 228, 1, p.faint);
}

void drawCustom(const Model& m) {
  const Palette& p = palette();
  drawBackTitle("CUSTOM TIME", "< BACK");
  drawThemeChip(m);

  g_tft->fillRoundRect(8, 28, W - 16, 46, 10, p.card);
  g_tft->drawRoundRect(8, 28, W - 16, 46, 10, p.cardLine);
  const char* digits = m.customBuf[0] ? m.customBuf : "0";
  text(digits, W / 2, 40, 4, p.ink, MC_DATUM);
  pill(210, 36, 90, 30, customUnitLabel(m.customUnit), p.accent, p.accent, p.onAccent, 2, false);

  static const char* const kKeys[12] = {"1", "2", "3", "4", "5", "6", "7", "8", "9", "DEL", "0", "OK"};
  drawKeypad(78, 32, 4, kKeys, 11);
  text("Tap the unit to switch MIN / SEC / HRS", 8, 228, 1, p.faint);
}

void drawConverter(const Model& m) {
  const Palette& p = palette();
  drawBackTitle("CONVERTER", "< BACK");
  drawThemeChip(m);

  static const char* const kCats[3] = {"TEMP", "WEIGHT", "VOLUME"};
  const int catX[3] = {8, 112, 216};
  for (int i = 0; i < 3; ++i) {
    if (i == m.convCat) pill(catX[i], 28, 96, 24, kCats[i], p.accent, p.accent, p.onAccent, 2, false);
    else pill(catX[i], 28, 96, 24, kCats[i], p.btn, p.btnLine, p.label, 2);
  }

  g_tft->fillRoundRect(8, 56, W - 16, 56, 10, p.card);
  g_tft->drawRoundRect(8, 56, W - 16, 56, 10, p.cardLine);
  const char* fromUnit = "";
  const char* toUnit = "";
  double result = 0.0;
  convInfo(m, fromUnit, toUnit, result);
  char val[40];
  snprintf(val, sizeof(val), "%s %s", m.convInput[0] ? m.convInput : "0", fromUnit);
  text(val, 14, 74, 4, p.ink);
  conv::formatNumber(result, val, sizeof(val));
  char val2[48];
  snprintf(val2, sizeof(val2), "%s %s", val, toUnit);
  text(val2, W - 14, 74, 4, p.accent, TR_DATUM);
  pill(138, 68, 44, 26, "SWAP", p.btn, p.btnLine, p.label, 1);

  static const char* const kKeys[12] = {"1", "2", "3", "4", "5", "6", "7", "8", "9", ".", "0", "DEL"};
  drawKeypad(118, 25, 1, kKeys, -1);
  text("US cup = 236.6 ml, 1 oz = 28.35 g", 8, 228, 1, p.faint);
}

void drawSleep(const Model& m) {
  const Palette& p = palette();
  drawBackTitle("SLEEP", "< BACK");
  drawThemeChip(m);
  g_tft->fillRoundRect(8, 36, W - 16, 68, 10, p.card);
  g_tft->drawRoundRect(8, 36, W - 16, 68, 10, p.cardLine);
  text("SCREEN OFF AFTER", W / 2, 46, 1, p.dim, TC_DATUM);
  char buf[24];
  snprintf(buf, sizeof(buf), "%u min", static_cast<unsigned>(m.sleepMinutes));
  text(buf, W / 2, 70, 4, p.ink, MC_DATUM);

  const bool canDec = m.sleepMinutes > 1;
  const bool canInc = m.sleepMinutes < 30;
  pill(SLEEP_DEC_X, SLEEP_DEC_Y, SLEEP_DEC_W, SLEEP_DEC_H, "-1 min",
       canDec ? p.btn : p.btnDisabled, p.btnLine, canDec ? p.label : p.btnDisabledInk, 2);
  pill(SLEEP_INC_X, SLEEP_INC_Y, SLEEP_INC_W, SLEEP_INC_H, "+1 min",
       canInc ? p.btn : p.btnDisabled, p.btnLine, canInc ? p.label : p.btnDisabledInk, 2);
  pill(SLEEP_DONE_X, SLEEP_DONE_Y, SLEEP_DONE_W, SLEEP_DONE_H, "DONE", p.accent, p.accent,
       p.onAccent, 2, false);
  text("1-30 min. Any timer with time left keeps it on.", W / 2, 226, 1, p.faint, TC_DATUM);
}

}  // namespace

void begin(TFT_eSPI* display) { g_tft = display; }

bool themeHit(int x, int y) {
  return x >= THEME_X && x < THEME_X + THEME_W && y >= THEME_Y && y < THEME_Y + THEME_H;
}
bool calHit(int x, int y) {
  return x >= CAL_X && x < CAL_X + CAL_W && y >= CAL_Y && y < CAL_Y + CAL_H;
}
bool backHit(int x, int y) { return x >= BACK_X && x < BACK_X + BACK_W && y >= BACK_Y && y < BACK_Y + BACK_H; }
bool homeConvHit(int x, int y) {
  return x >= HOME_CONV_X && x < HOME_CONV_X + HOME_CONV_W && y >= HOME_CONV_Y &&
         y < HOME_CONV_Y + HOME_CONV_H;
}
bool homeVolHit(int x, int y) {
  return x >= HOME_VOL_X && x < HOME_VOL_X + HOME_VOL_W && y >= HOME_VOL_Y &&
         y < HOME_VOL_Y + HOME_VOL_H;
}
bool homeSleepHit(int x, int y) {
  return x >= HOME_SLEEP_X && x < HOME_SLEEP_X + HOME_SLEEP_W && y >= HOME_SLEEP_Y &&
         y < HOME_SLEEP_Y + HOME_SLEEP_H;
}
bool sleepDecHit(int x, int y) {
  return x >= SLEEP_DEC_X && x < SLEEP_DEC_X + SLEEP_DEC_W && y >= SLEEP_DEC_Y &&
         y < SLEEP_DEC_Y + SLEEP_DEC_H;
}
bool sleepIncHit(int x, int y) {
  return x >= SLEEP_INC_X && x < SLEEP_INC_X + SLEEP_INC_W && y >= SLEEP_INC_Y &&
         y < SLEEP_INC_Y + SLEEP_INC_H;
}
bool sleepDoneHit(int x, int y) {
  return x >= SLEEP_DONE_X && x < SLEEP_DONE_X + SLEEP_DONE_W && y >= SLEEP_DONE_Y &&
         y < SLEEP_DONE_Y + SLEEP_DONE_H;
}
int homeCardHit(int x, int y) {
  if (x < 8 || x >= W - 8) return -1;
  for (int i = 0; i < 3; ++i) {
    const int top = 30 + i * 62;
    if (y >= top && y < top + 56) return i;
  }
  return -1;
}
TimerAct timerHit(int x, int y) {
  if (y >= 100 && y < 130) {
    for (int i = 0; i < 5; ++i) {
      const int bx = 8 + i * 62;
      if (x >= bx && x < bx + 56) {
        switch (i) {
          case 0: return TimerAct::Add1m;
          case 1: return TimerAct::Add5m;
          case 2: return TimerAct::Add10m;
          case 3: return TimerAct::Add30m;
          default: return TimerAct::Add1h;
        }
      }
    }
  }
  if (y >= 138 && y < 174) {
    if (x >= 202) return TimerAct::Clear;
    if (x >= 8) return TimerAct::StartPause;
  }
  if (y >= 184 && y < 214) {
    if (x >= 8 && x < 194) return TimerAct::Custom;
    if (x >= 202) return TimerAct::Converter;
  }
  return TimerAct::None;
}
bool customUnitHit(int x, int y) { return x >= 210 && x < 300 && y >= 36 && y < 66; }
int customKeyHit(int x, int y) {
  static const int kMap[12] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 0, 11};
  if (y < 78 || y >= 226) return -1;
  const int row = (y - 78) / 36;
  if (row < 0 || row > 3) return -1;
  const int col = x < 108 ? 0 : (x < 212 ? 1 : (x < 316 ? 2 : -1));
  if (col < 0) return -1;
  if (col == 0 && x < 8) return -1;
  if (col == 1 && x < 112) return -1;
  if (col == 2 && x < 216) return -1;
  return kMap[row * 3 + col];
}
int convCatHit(int x, int y) {
  if (y < 28 || y >= 52) return -1;
  if (x >= 8 && x < 104) return 0;
  if (x >= 112 && x < 208) return 1;
  if (x >= 216 && x < 312) return 2;
  return -1;
}
bool convSwapHit(int x, int y) { return x >= 138 && x < 182 && y >= 68 && y < 94; }
int convKeyHit(int x, int y) {
  static const int kMap[12] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 0, 11};
  if (y < 118 || y >= 222) return -1;
  const int row = (y - 118) / 26;
  if (row < 0 || row > 3) return -1;
  const int col = x < 108 ? 0 : (x < 212 ? 1 : (x < 316 ? 2 : -1));
  if (col < 0) return -1;
  if (col == 0 && x < 8) return -1;
  if (col == 1 && x < 112) return -1;
  if (col == 2 && x < 216) return -1;
  return kMap[row * 3 + col];
}

void draw(const Model& m) {
  if (!g_tft) return;
  const Palette& p = palette();
  g_tft->fillScreen(p.bg);
  switch (m.screen) {
    case Screen::Home: drawHome(m); break;
    case Screen::Timer: drawTimer(m); break;
    case Screen::Custom: drawCustom(m); break;
    case Screen::Converter: drawConverter(m); break;
    case Screen::Sleep: drawSleep(m); break;
  }
}

void drawLiveValues(const Model& m) {
  if (!g_tft) return;
  if (m.screen == Screen::Home) {
    for (int i = 0; i < 3; ++i) drawHomeTimerLive(m, i);
  } else if (m.screen == Screen::Timer) {
    drawTimerLive(m);
  }
}

}  // namespace ktui
