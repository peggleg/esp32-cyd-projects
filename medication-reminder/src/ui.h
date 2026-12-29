// Medication Reminder screen drawing (320x240 landscape CYD).
#pragma once

#include <Arduino.h>
#include <TFT_eSPI.h>

#include "med_logic.h"

namespace medui {

constexpr int W = 320;
constexpr int H = 240;
constexpr int THEME_X = 272, THEME_Y = 3, THEME_W = 42, THEME_H = 18;
constexpr int CAL_X = 176, CAL_Y = 3, CAL_W = 34, CAL_H = 18;
constexpr int SETUP_X = 8, SETUP_Y = 212, SETUP_W = 58, SETUP_H = 22;
constexpr int TAKEN_X = 236, TAKEN_Y = 84, TAKEN_W = 68, TAKEN_H = 26;
constexpr int SKIP_X = 164, SKIP_Y = 84, SKIP_W = 64, SKIP_H = 26;

struct Model {
  bool light = true;
  bool haveClock = false;
  time_t now = 0;
  char message[72] = "";
  Schedule sched;
  NextDose next;
  int todayIdx[kMaxReminders] = {0};
  int todayCount = 0;
  uint32_t statusDay[kMaxReminders] = {0};
  uint8_t statusVal[kMaxReminders] = {0};
};

void begin(TFT_eSPI* display);
void draw(const Model& m);
void drawBoot(const char* title, const char* subtitle);
void drawPortal(const char* apName, const char* ip);
void drawMessage(const char* title, const char* line1, const char* line2);

bool themeHit(int x, int y);
bool calHit(int x, int y);
bool setupHit(int x, int y);
bool takenHit(int x, int y);
bool skipHit(int x, int y);
// Row index (0..3) of the today list at (x, y), or -1.
int todayRowHit(int x, int y);

}  // namespace medui
