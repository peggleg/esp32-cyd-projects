// Kitchen Timers & Converter - ESP32-024 (2.4" CYD)
// Offline three-channel countdown timer plus oven/weight/volume converter.
#include <Arduino.h>
#include <TFT_eSPI.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>

#include <alarm_pattern.h>

#include "cyd_core.h"
#include "timer_logic.h"
#include "ui.h"

namespace {

TFT_eSPI tft = TFT_eSPI();
ktui::Model g_model;
String g_drawKey;
String g_liveKey;

// Kitchen alarm: triple beep every 30 s for up to 5 min after a timer finishes; visual
// pulse at ~2 Hz always runs alongside it.
ToneAlarm g_alarm;
bool g_toneSounding = false;
bool g_alarmEndLogged = false;

void stopTone() {
  if (g_toneSounding) {
    cyd::toneOff();
    g_toneSounding = false;
  }
}

uint32_t presetMs(ktui::TimerAct act) {
  switch (act) {
    case ktui::TimerAct::Add1m: return 60UL * 1000UL;
    case ktui::TimerAct::Add5m: return 5UL * 60UL * 1000UL;
    case ktui::TimerAct::Add10m: return 10UL * 60UL * 1000UL;
    case ktui::TimerAct::Add30m: return 30UL * 60UL * 1000UL;
    case ktui::TimerAct::Add1h: return 60UL * 60UL * 1000UL;
    default: return 0;
  }
}

void setInputDigit(const char* digit) {
  if (strlen(g_model.convInput) >= 6) return;
  if (strcmp(g_model.convInput, "0") == 0) {
    snprintf(g_model.convInput, sizeof(g_model.convInput), "%s", digit);
  } else {
    strncat(g_model.convInput, digit, sizeof(g_model.convInput) - strlen(g_model.convInput) - 1);
  }
}

void setInputDot() {
  if (strchr(g_model.convInput, '.')) return;
  if (strlen(g_model.convInput) >= 6) return;
  strncat(g_model.convInput, ".", sizeof(g_model.convInput) - strlen(g_model.convInput) - 1);
}

void inputDelete() {
  const size_t n = strlen(g_model.convInput);
  if (n <= 1) {
    snprintf(g_model.convInput, sizeof(g_model.convInput), "0");
  } else {
    g_model.convInput[n - 1] = 0;
    if (strcmp(g_model.convInput, "0") == 0) snprintf(g_model.convInput, sizeof(g_model.convInput), "0");
  }
}

void handleTap() {
  int x = 0, y = 0;
  if (!cyd::tap(x, y)) return;

  if (ktui::calHit(x, y)) {
    stopTone();
    cyd::recalibrateTouch();
    cyd::suppressTouch(350);
    g_model.light = cyd::isLight();
    g_drawKey = "";
    return;
  }
  if (ktui::themeHit(x, y)) {
    cyd::setLight(!cyd::isLight());
    g_model.light = cyd::isLight();
    cyd::suppressTouch(240);
    return;
  }

  if (g_model.screen == ktui::Screen::Home) {
    if (ktui::homeConvHit(x, y)) {
      g_model.convReturn = ktui::Screen::Home;
      g_model.screen = ktui::Screen::Converter;
      cyd::suppressTouch(240);
      return;
    }
    const int card = ktui::homeCardHit(x, y);
    if (card >= 0) {
      g_model.selected = card;
      g_model.screen = ktui::Screen::Timer;
      cyd::suppressTouch(240);
    }
    return;
  }

  if (ktui::backHit(x, y)) {
    if (g_model.screen == ktui::Screen::Custom) {
      g_model.screen = ktui::Screen::Timer;
    } else if (g_model.screen == ktui::Screen::Converter) {
      g_model.screen = g_model.convReturn;
    } else {
      g_model.screen = ktui::Screen::Home;
    }
    cyd::suppressTouch(240);
    return;
  }

  const uint32_t nowMs = millis();
  if (g_model.screen == ktui::Screen::Timer) {
    const ktui::TimerAct act = ktui::timerHit(x, y);
    if (act == ktui::TimerAct::None) return;
    TimerState& t = g_model.timers[g_model.selected];
    const uint32_t add = presetMs(act);
    if (add > 0) {
      timerAdd(t, add, nowMs);
      Serial.printf("[timer] %d +%lus -> total %lus\n", g_model.selected + 1,
                    static_cast<unsigned long>(add / 1000), static_cast<unsigned long>(t.totalMs / 1000));
    } else if (act == ktui::TimerAct::StartPause) {
      if (t.finished) {
        timerClear(t);
      } else {
        timerToggle(t, nowMs);
      }
      Serial.printf("[timer] %d %s (remaining %lus)\n", g_model.selected + 1,
                    t.running ? "started" : "paused/stopped", static_cast<unsigned long>(t.remainingMs / 1000));
    } else if (act == ktui::TimerAct::Clear) {
      timerClear(t);
    } else if (act == ktui::TimerAct::Custom) {
      g_model.customBuf[0] = 0;
      g_model.screen = ktui::Screen::Custom;
    } else if (act == ktui::TimerAct::Converter) {
      g_model.convReturn = ktui::Screen::Timer;
      g_model.screen = ktui::Screen::Converter;
    }
    cyd::suppressTouch(240);
    return;
  }

  if (g_model.screen == ktui::Screen::Custom) {
    if (ktui::customUnitHit(x, y)) {
      g_model.customUnit = (g_model.customUnit + 1) % 3;
      cyd::suppressTouch(240);
      return;
    }
    const int key = ktui::customKeyHit(x, y);
    if (key < 0) return;
    if (key == 10) {
      const size_t n = strlen(g_model.customBuf);
      if (n > 0) g_model.customBuf[n - 1] = 0;
    } else if (key == 11) {
      const int n = atoi(g_model.customBuf);
      if (n > 0) {
        const uint32_t mult = g_model.customUnit == 1 ? 1UL : (g_model.customUnit == 2 ? 3600UL : 60UL);
        timerAdd(g_model.timers[g_model.selected], static_cast<uint32_t>(n) * mult * 1000UL, nowMs);
        Serial.printf("[timer] %d custom +%ds\n", g_model.selected + 1, n * static_cast<int>(mult));
        g_model.customBuf[0] = 0;
        g_model.screen = ktui::Screen::Timer;
      }
    } else {
      const size_t n = strlen(g_model.customBuf);
      if (n < 3) {
        g_model.customBuf[n] = static_cast<char>('0' + key);
        g_model.customBuf[n + 1] = 0;
      }
    }
    cyd::suppressTouch(200);
    return;
  }

  if (g_model.screen == ktui::Screen::Converter) {
    const int cat = ktui::convCatHit(x, y);
    if (cat >= 0) {
      g_model.convCat = cat;
      cyd::suppressTouch(240);
      return;
    }
    if (ktui::convSwapHit(x, y)) {
      g_model.convSwap = !g_model.convSwap;
      cyd::suppressTouch(240);
      return;
    }
    const int key = ktui::convKeyHit(x, y);
    if (key < 0) return;
    if (key == 11) {
      inputDelete();
    } else if (key == 10) {
      setInputDot();
    } else {
      char d[2] = {static_cast<char>('0' + key), 0};
      setInputDigit(d);
    }
    cyd::suppressTouch(180);
  }
}

void drawIfNeeded(bool force = false) {
  // Full-draw key covers everything except the ticking time/progress values.
  char full[280];
  size_t off = 0;
  auto add = [&](const char* fmt, auto... args) {
    if (off >= sizeof(full)) return;
    const int w = snprintf(full + off, sizeof(full) - off, fmt, args...);
    if (w > 0) {
      off += static_cast<size_t>(w);
      if (off >= sizeof(full)) off = sizeof(full) - 1;
    }
  };
  add("%d|%d|%d|%d|%d|%s|%s|%d", static_cast<int>(g_model.screen), g_model.selected,
      g_model.light ? 1 : 0, g_model.convCat, g_model.convSwap ? 1 : 0, g_model.customBuf,
      g_model.convInput, g_model.customUnit);
  add("|%lu|%lu|%lu", static_cast<unsigned long>(g_model.timers[0].totalMs),
      static_cast<unsigned long>(g_model.timers[1].totalMs),
      static_cast<unsigned long>(g_model.timers[2].totalMs));
  add("|%d%d%d|%d%d%d|%d%d", g_model.timers[0].running ? 1 : 0, g_model.timers[1].running ? 1 : 0,
      g_model.timers[2].running ? 1 : 0, g_model.timers[0].finished ? 1 : 0,
      g_model.timers[1].finished ? 1 : 0, g_model.timers[2].finished ? 1 : 0,
      g_model.alarmActive ? 1 : 0, g_model.alarmPhase ? 1 : 0);

  char tstr[3][16];
  for (int i = 0; i < 3; ++i) formatTimer(g_model.timers[i].remainingMs, tstr[i], sizeof(tstr[i]));
  char live[64];
  snprintf(live, sizeof(live), "%s|%s|%s", tstr[0], tstr[1], tstr[2]);

  if (force || g_drawKey != full) {
    g_drawKey = full;
    g_liveKey = live;
    ktui::draw(g_model);  // full redraw only on structural changes
    return;
  }
  if ((g_model.screen == ktui::Screen::Home || g_model.screen == ktui::Screen::Timer) &&
      g_liveKey != live) {
    g_liveKey = live;
    ktui::drawLiveValues(g_model);  // once-per-second tick: small regions only, no screen flash
  }
}

}  // namespace

void setup() {
  Serial.begin(115200);
  delay(150);
  Serial.println("\n[boot] Kitchen Timers & Converter (2.4 CYD)");
  cyd::initDisplay(&tft, false);
  ktui::begin(&tft);
  g_model.light = cyd::isLight();
  g_model.screen = ktui::Screen::Home;
  g_drawKey = "";
  drawIfNeeded(true);
  Serial.printf("[boot] done, free heap %u\n", static_cast<unsigned>(ESP.getFreeHeap()));
}

void loop() {
  handleTap();
  const uint32_t nowMs = millis();
  bool newFinish = false;
  bool anyFinished = false;
  for (int i = 0; i < 3; ++i) {
    const bool wasFinished = g_model.timers[i].finished;
    timerTick(g_model.timers[i], nowMs);
    if (g_model.timers[i].finished && !wasFinished) {
      Serial.printf("[timer] %d finished\n", i + 1);
      newFinish = true;
    }
    if (g_model.timers[i].finished) anyFinished = true;
  }

  if (newFinish) {
    g_alarm.start(nowMs);
    g_alarmEndLogged = false;
    Serial.println("[alarm] timer finished - beep every 30 s, up to 5 min");
  }
  if (!anyFinished) {
    g_alarm.stop();
    stopTone();
    g_alarmEndLogged = false;
    g_model.alarmActive = false;
    g_model.alarmPhase = false;
  } else {
    const bool tone = g_alarm.update(nowMs);
    if (tone && !g_toneSounding) {
      cyd::toneOn();
      g_toneSounding = true;
    } else if (!tone && g_toneSounding) {
      stopTone();
    }
    g_model.alarmActive = g_alarm.active();
    g_model.alarmPhase = g_model.alarmActive && (((nowMs / 500u) & 1u) != 0);
    if (!g_alarm.active() && !g_alarmEndLogged) {
      g_alarmEndLogged = true;
      Serial.println("[alarm] 5-minute window ended");
    }
  }

  drawIfNeeded();
  delay(10);
}
