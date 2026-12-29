// Marine & Surf: Open-Meteo marine/weather parsing, surf rating and unit helpers.
#pragma once

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <ctime>

struct MarineCurrent {
  float waveH = NAN;        // metres
  float wavePeriod = NAN;   // seconds
  float waveDir = NAN;      // degrees, direction waves come from
  float swellH = NAN;       // metres
  float swellPeriod = NAN;  // seconds
  float swellDir = NAN;     // degrees
  float sstC = NAN;         // sea surface temperature, Celsius
};

struct MarineDay {
  int weekdayMon0 = 0;      // 0 = Monday
  float waveMax = NAN;
  float periodMax = NAN;
  float swellMax = NAN;
  float windWaveMax = NAN;
};

struct MarineData {
  bool valid = false;       // true when current wave height is available (coastal spot)
  MarineCurrent cur;
  MarineDay days[5];
  int dayCount = 0;
};

struct WindCurrent {
  bool valid = false;
  float speedKmh = NAN;
  float gustKmh = NAN;
  float dir = NAN;          // degrees the wind comes from
  float tempC = NAN;
};

bool parseMarine(const char* json, size_t len, MarineData& out);
bool parseWind(const char* json, size_t len, WindCurrent& out);

enum class SurfRating { NoData, Flat, Choppy, Small, Fun, Clean, Big };
SurfRating rateSurf(float waveH, float windKmh, float periodS);
const char* surfRatingName(SurfRating r);

double metersToFeet(double m);
double cToF(double c);
double kmhToKnots(double kmh);
