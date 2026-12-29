#include "marine_logic.h"

#include <ArduinoJson.h>

#include <cmath>
#include <cstdio>
#include <cstring>

namespace {

long daysFromCivil(int y, int m, int d) {
  y -= m <= 2;
  const long era = (y >= 0 ? y : y - 399) / 400;
  const unsigned yoe = static_cast<unsigned>(y - era * 400);
  const unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return era * 146097 + static_cast<long>(doe) - 719468;
}

bool parseDate(const char* s, int& y, int& m, int& d) {
  if (!s) return false;
  return sscanf(s, "%d-%d-%d", &y, &m, &d) == 3 && m >= 1 && m <= 12 && d >= 1 && d <= 31;
}

float numOrNan(JsonVariantConst v) {
  if (v.isNull()) return NAN;
  if (v.is<float>() || v.is<int>() || v.is<double>()) return v.as<float>();
  return NAN;
}

float arrAt(JsonArrayConst arr, int i) {
  if (arr.isNull() || i < 0 || i >= static_cast<int>(arr.size())) return NAN;
  return numOrNan(arr[i]);
}

}  // namespace

bool parseMarine(const char* json, size_t len, MarineData& out) {
  out = MarineData{};
  if (!json || len == 0) return false;
  JsonDocument doc;
  if (deserializeJson(doc, json, len)) return false;
  JsonObjectConst cur = doc["current"].as<JsonObjectConst>();
  if (cur.isNull()) return false;
  out.cur.waveH = numOrNan(cur["wave_height"]);
  out.cur.wavePeriod = numOrNan(cur["wave_period"]);
  out.cur.waveDir = numOrNan(cur["wave_direction"]);
  out.cur.swellH = numOrNan(cur["swell_wave_height"]);
  out.cur.swellPeriod = numOrNan(cur["swell_wave_period"]);
  out.cur.swellDir = numOrNan(cur["swell_wave_direction"]);
  out.cur.sstC = numOrNan(cur["sea_surface_temperature"]);
  out.valid = std::isfinite(out.cur.waveH);

  JsonObjectConst daily = doc["daily"].as<JsonObjectConst>();
  if (!daily.isNull()) {
    JsonArrayConst times = daily["time"].as<JsonArrayConst>();
    JsonArrayConst wave = daily["wave_height_max"].as<JsonArrayConst>();
    JsonArrayConst period = daily["wave_period_max"].as<JsonArrayConst>();
    JsonArrayConst swell = daily["swell_wave_height_max"].as<JsonArrayConst>();
    JsonArrayConst windWave = daily["wind_wave_height_max"].as<JsonArrayConst>();
    if (!times.isNull()) {
      const int n = static_cast<int>(times.size());
      for (int i = 0; i < n && out.dayCount < 5; ++i) {
        if (!times[i].is<const char*>()) continue;
        int y, m, d;
        if (!parseDate(times[i].as<const char*>(), y, m, d)) continue;
        const long days = daysFromCivil(y, m, d);
        MarineDay& day = out.days[out.dayCount++];
        day.weekdayMon0 = static_cast<int>(((days % 7) + 7 + 3) % 7);  // 1970-01-01 = Thursday
        day.waveMax = arrAt(wave, i);
        day.periodMax = arrAt(period, i);
        day.swellMax = arrAt(swell, i);
        day.windWaveMax = arrAt(windWave, i);
      }
    }
  }
  return true;
}

bool parseWind(const char* json, size_t len, WindCurrent& out) {
  out = WindCurrent{};
  if (!json || len == 0) return false;
  JsonDocument doc;
  if (deserializeJson(doc, json, len)) return false;
  JsonObjectConst cur = doc["current"].as<JsonObjectConst>();
  if (cur.isNull()) return false;
  out.speedKmh = numOrNan(cur["wind_speed_10m"]);
  out.gustKmh = numOrNan(cur["wind_gusts_10m"]);
  out.dir = numOrNan(cur["wind_direction_10m"]);
  out.tempC = numOrNan(cur["temperature_2m"]);
  out.valid = std::isfinite(out.speedKmh);
  return out.valid || std::isfinite(out.tempC);
}

SurfRating rateSurf(float waveH, float windKmh, float periodS) {
  if (!std::isfinite(waveH)) return SurfRating::NoData;
  if (waveH < 0.3f) return SurfRating::Flat;
  const bool windKnown = std::isfinite(windKmh);
  if (windKnown && windKmh >= 28.0f) return SurfRating::Choppy;
  if (waveH >= 3.0f) return SurfRating::Big;
  if (waveH >= 0.8f && std::isfinite(periodS) && periodS >= 8.0f && (!windKnown || windKmh <= 18.0f)) {
    return SurfRating::Clean;
  }
  if (waveH < 0.8f) return SurfRating::Small;
  return SurfRating::Fun;
}

const char* surfRatingName(SurfRating r) {
  switch (r) {
    case SurfRating::Flat: return "Flat";
    case SurfRating::Choppy: return "Choppy";
    case SurfRating::Small: return "Small";
    case SurfRating::Fun: return "Fun";
    case SurfRating::Clean: return "Clean";
    case SurfRating::Big: return "Big";
    default: return "No sea data";
  }
}

double metersToFeet(double m) { return m * 3.280839895; }
double cToF(double c) { return c * 9.0 / 5.0 + 32.0; }
double kmhToKnots(double kmh) { return kmh / 1.852; }
