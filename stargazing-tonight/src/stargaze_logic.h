// Stargazing Tonight: Open-Meteo hourly parsing, viewing score and night plan.
#pragma once

#include <cstddef>
#include <cstdint>
#include <ctime>

constexpr int kMaxForecastHours = 48;
constexpr int kMaxPlanBars = 12;

struct SkyHour {
  time_t t = 0;
  float cloud = 0.0f;      // total cloud cover %
  float cloudLow = 0.0f;
  float cloudMid = 0.0f;
  float cloudHigh = 0.0f;
  float visibilityM = 24000.0f;  // metres
  float humidity = 70.0f;        // %
  float dewPoint = 10.0f;        // C
  float temp = 12.0f;            // C
  float wind = 10.0f;            // km/h
};

struct SkyForecast {
  SkyHour hours[kMaxForecastHours];
  int count = 0;
};

// Parses Open-Meteo hourly JSON (timezone=GMT, times like "2026-12-29T22:00").
bool parseSkyForecast(const char* json, size_t len, SkyForecast& out);

// Weather-only stargazing score 0..1 (cloud, transparency/visibility, dew, wind).
float skyScore(const SkyHour& h);

struct SkyBar {
  time_t t = 0;
  float score = 0.0f;
  bool dark = false;
};

struct NightPlan {
  bool valid = false;       // false when there is no dark hour in the next 20h (polar day)
  float bestScore = 0.0f;   // 0..1
  int verdict = 0;          // 0 Poor, 1 Fair, 2 Good, 3 Great
  time_t bestStart = 0;
  time_t bestEnd = 0;
  SkyBar bars[kMaxPlanBars];
  int barCount = 0;

  bool haveAstroDark = false;
  time_t darkStart = 0;
  time_t darkEnd = 0;

  bool haveSun = false;
  time_t sunset = 0;
  time_t sunrise = 0;

  bool haveMoonRise = false;
  bool haveMoonSet = false;
  time_t moonrise = 0;
  time_t moonset = 0;
  float moonIllum = 0.0f;
  char moonPhase[24] = "";
};

// Builds tonight's viewing plan from the forecast. now is UTC unix time; local time comes
// from the TZ configured on the device (or TZ env on host tests).
void buildNightPlan(const SkyForecast& f, float lat, float lon, time_t now, NightPlan& out);

const char* verdictName(int v);  // "", "Poor", "Fair", "Good", "Great"
