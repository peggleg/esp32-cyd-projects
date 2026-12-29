// ISS Spotter screen drawing (320x240 landscape CYD).
#pragma once

#include <Arduino.h>
#include <TFT_eSPI.h>

#include "iss_logic.h"

namespace issui {

constexpr int W = 320;
constexpr int H = 240;
constexpr int THEME_X = 272, THEME_Y = 3, THEME_W = 42, THEME_H = 18;
constexpr int CAL_X = 176, CAL_Y = 3, CAL_W = 34, CAL_H = 18;

struct Model {
  bool light = true;
  bool haveTle = false;
  bool loading = false;
  time_t now = 0;       // UTC unix time
  time_t tleAt = 0;     // UTC unix time the TLE was fetched (0 unknown)
  char message[72] = "";
  IssPassList passes;
};

void begin(TFT_eSPI* display);
void draw(const Model& m);
void drawBoot(const char* title, const char* subtitle);
void drawPortal(const char* apName, const char* ip);
bool themeHit(int x, int y);
bool calHit(int x, int y);

}  // namespace issui
