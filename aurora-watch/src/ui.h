// Aurora & Space Weather screen drawing (320x240 landscape CYD).
#pragma once

#include <Arduino.h>
#include <TFT_eSPI.h>

#include "aurora_logic.h"

namespace auroraui {

constexpr int W = 320;
constexpr int H = 240;
constexpr int THEME_X = 272, THEME_Y = 3, THEME_W = 42, THEME_H = 18;
constexpr int CAL_X = 176, CAL_Y = 3, CAL_W = 34, CAL_H = 18;

struct Model {
  bool light = true;
  bool loading = true;
  bool haveData = false;
  time_t now = 0;
  time_t updatedAt = 0;
  char message[72] = "";
  KpData kp;
  float windKms = NAN;
  float bzNt = NAN;
  char flare[8] = "";
  float cloudPct = NAN;
  float sunElevation = -90.0f;
  float geomagLat = 0.0f;
};

void begin(TFT_eSPI* display);
void draw(const Model& m);
void drawBoot(const char* title, const char* subtitle);
void drawPortal(const char* apName, const char* ip);
bool themeHit(int x, int y);
bool calHit(int x, int y);

}  // namespace auroraui
