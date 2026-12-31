// Kitchen Timers & Converter screen drawing and hit testing (320x240 landscape CYD).
#pragma once

#include <Arduino.h>
#include <TFT_eSPI.h>

#include "timer_logic.h"

namespace ktui {

constexpr int W = 320;
constexpr int H = 240;
constexpr int THEME_X = 272, THEME_Y = 3, THEME_W = 42, THEME_H = 18;
constexpr int CAL_X = 176, CAL_Y = 3, CAL_W = 34, CAL_H = 18;

enum class Screen { Home, Timer, Converter, Custom, Sleep };

struct Model {
  bool light = true;
  TimerState timers[3];
  int selected = 0;
  Screen screen = Screen::Home;
  Screen convReturn = Screen::Home;
  char customBuf[5] = "";
  int customUnit = 0;  // 0 = MIN, 1 = SEC, 2 = HRS
  int convCat = 0;     // 0 = TEMP, 1 = WEIGHT, 2 = VOLUME
  bool convSwap = false;
  char convInput[8] = "0";
  bool alarmActive = false;
  bool alarmPhase = false;
  uint8_t volume = 0;       // 0 = 25%, 1 = 50%, 2 = 100%
  uint8_t sleepMinutes = 5; // screen off timeout when no timer is active (1..30)
};

enum class TimerAct {
  None, StartPause, Clear, Custom, Converter,
  Add1m, Add5m, Add10m, Add30m, Add1h
};

void begin(TFT_eSPI* display);
void draw(const Model& m);
// Fast path for a running timer's once-per-second tick: repaints only the time text and
// progress bar (Home: all three cards; Timer: selected timer) instead of the whole screen.
void drawLiveValues(const Model& m);

bool themeHit(int x, int y);
bool calHit(int x, int y);
bool backHit(int x, int y);
bool homeConvHit(int x, int y);
bool homeVolHit(int x, int y);
bool homeSleepHit(int x, int y);
int homeCardHit(int x, int y);
bool sleepDecHit(int x, int y);
bool sleepIncHit(int x, int y);
bool sleepDoneHit(int x, int y);
TimerAct timerHit(int x, int y);
bool customUnitHit(int x, int y);
// Digit 0..9, 10 = DEL, 11 = OK, -1 = none.
int customKeyHit(int x, int y);
int convCatHit(int x, int y);
bool convSwapHit(int x, int y);
// Digit 0..9, 10 = '.', 11 = DEL, -1 = none.
int convKeyHit(int x, int y);

}  // namespace ktui
