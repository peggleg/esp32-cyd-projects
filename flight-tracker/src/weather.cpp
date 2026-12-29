#include "weather.h"

#include <ArduinoJson.h>

#include <cmath>
#include <cstdio>
#include <cstring>

#include "geo.h"

namespace {

bool number(JsonVariantConst v, float& out) {
  if (v.is<float>() || v.is<int>() || v.is<long>()) {
    out = v.as<float>();
    return true;
  }
  return false;
}

// Extracts HH:MM from an ISO-like timestamp "YYYY-MM-DDTHH:MM" at offset 11.
bool clockFrom(const char* iso, uint8_t& h, uint8_t& m) {
  if (!iso || std::strlen(iso) < 16) return false;
  if (iso[13] != ':') return false;
  const int hh = (iso[11] - '0') * 10 + (iso[12] - '0');
  const int mm = (iso[14] - '0') * 10 + (iso[15] - '0');
  if (hh < 0 || hh > 23 || mm < 0 || mm > 59) return false;
  h = static_cast<uint8_t>(hh);
  m = static_cast<uint8_t>(mm);
  return true;
}

}  // namespace

void weather::buildUrl(char* out, size_t len, float lat, float lon) {
  std::snprintf(out, len,
                "https://api.open-meteo.com/v1/forecast?latitude=%.4f&longitude=%.4f"
                "&current=temperature_2m,relative_humidity_2m,apparent_temperature,is_day,precipitation,"
                "weather_code,wind_speed_10m,wind_direction_10m"
                "&hourly=temperature_2m,weather_code,precipitation_probability,is_day"
                "&daily=temperature_2m_max,temperature_2m_min,sunrise,sunset"
                "&timezone=auto&forecast_days=2"
                "&wind_speed_unit=kmh&temperature_unit=celsius&precipitation_unit=mm",
                static_cast<double>(lat), static_cast<double>(lon));
}

bool weather::parse(const char* json, size_t len, Data& out) {
  out = Data{};
  if (!json || len == 0) return false;

  JsonDocument filter;
  static const char* const kCurrent[] = {"time",          "temperature_2m", "relative_humidity_2m",
                                         "apparent_temperature", "is_day",  "precipitation",
                                         "weather_code",  "wind_speed_10m", "wind_direction_10m"};
  for (const char* k : kCurrent) filter["current"][k] = true;
  static const char* const kHourly[] = {"time", "temperature_2m", "weather_code", "precipitation_probability",
                                        "is_day"};
  for (const char* k : kHourly) filter["hourly"][k] = true;
  static const char* const kDaily[] = {"temperature_2m_max", "temperature_2m_min", "sunrise", "sunset"};
  for (const char* k : kDaily) filter["daily"][k] = true;

  JsonDocument doc;
  if (deserializeJson(doc, json, len, DeserializationOption::Filter(filter))) return false;

  const JsonObjectConst cur = doc["current"].as<JsonObjectConst>();
  if (cur.isNull()) return false;
  float v = 0.0f;
  if (!number(cur["temperature_2m"], v)) return false;
  out.tempC = v;
  if (number(cur["apparent_temperature"], v)) out.feelsC = v;
  else out.feelsC = out.tempC;
  if (number(cur["relative_humidity_2m"], v)) out.humidity = v;
  if (number(cur["precipitation"], v)) out.rainMm = v;
  if (number(cur["wind_speed_10m"], v)) out.windKmh = v < 0.0f ? 0.0f : v;
  if (number(cur["wind_direction_10m"], v)) out.windDirDeg = static_cast<int>(lroundf(v)) % 360;
  if (number(cur["weather_code"], v)) out.code = static_cast<int>(lroundf(v));
  if (number(cur["is_day"], v)) out.isDay = v != 0.0f;
  const char* curTime = cur["time"] | "";
  clockFrom(curTime, out.updatedH, out.updatedM);

  // Daily summary for today (first entry).
  const JsonObjectConst daily = doc["daily"].as<JsonObjectConst>();
  float f = 0.0f;
  if (number(daily["temperature_2m_max"][0], f)) out.maxC = f;
  if (number(daily["temperature_2m_min"][0], f)) out.minC = f;
  if (out.maxC == 0.0f && out.minC == 0.0f) {
    out.maxC = out.tempC;
    out.minC = out.tempC;
  }
  clockFrom(daily["sunrise"][0] | "", out.sunriseH, out.sunriseM);
  clockFrom(daily["sunset"][0] | "", out.sunsetH, out.sunsetM);

  // Hourly forecast: find the entry for the current hour, then take the next kMaxHours.
  const JsonObjectConst hourly = doc["hourly"].as<JsonObjectConst>();
  const JsonArrayConst hTime = hourly["time"].as<JsonArrayConst>();
  const JsonArrayConst hTemp = hourly["temperature_2m"].as<JsonArrayConst>();
  const JsonArrayConst hCode = hourly["weather_code"].as<JsonArrayConst>();
  const JsonArrayConst hIsDay = hourly["is_day"].as<JsonArrayConst>();
  const JsonArrayConst hProb = hourly["precipitation_probability"].as<JsonArrayConst>();
  int curIdx = -1;
  if (curTime[0] && hTime.size() > 0) {
    for (size_t i = 0; i < hTime.size(); ++i) {
      const char* t = hTime[i] | "";
      if (std::strncmp(t, curTime, 13) == 0) {
        curIdx = static_cast<int>(i);
        break;
      }
    }
  }
  if (curIdx >= 0) {
    float maxProb = 0.0f;
    if (curIdx < static_cast<int>(hProb.size()) && number(hProb[curIdx], f) && f > maxProb) maxProb = f;
    for (int k = 1; k <= kMaxHours; ++k) {
      const int idx = curIdx + k;
      if (idx >= static_cast<int>(hTime.size()) || idx >= static_cast<int>(hTemp.size())) break;
      const char* t = hTime[idx] | "";
      uint8_t hh = 0, mm = 0;
      if (!clockFrom(t, hh, mm)) continue;
      float tC = 0.0f;
      if (!number(hTemp[idx], tC)) continue;
      const int slot = out.hours;
      out.hour[slot] = hh;
      out.hourTempC[slot] = tC;
      float code = 0.0f;
      if (number(hCode[idx], code)) out.hourCode[slot] = static_cast<int>(lroundf(code));
      float day = 1.0f;
      if (number(hIsDay[idx], day)) out.hourIsDay[slot] = day != 0.0f;
      out.hours++;
      if (idx < static_cast<int>(hProb.size()) && number(hProb[idx], f) && f > maxProb) maxProb = f;
    }
    out.rainProb = maxProb;
  }
  out.valid = true;
  return true;
}

const char* weather::conditionText(int code) {
  switch (code) {
    case 0: return "Clear sky";
    case 1: return "Mainly clear";
    case 2: return "Partly cloudy";
    case 3: return "Overcast";
    case 45:
    case 48: return "Fog";
    case 51:
    case 53:
    case 55: return "Drizzle";
    case 56:
    case 57: return "Freezing drizzle";
    case 61:
    case 63:
    case 65: return "Rain";
    case 66:
    case 67: return "Freezing rain";
    case 71:
    case 73:
    case 75:
    case 77: return "Snow";
    case 80:
    case 81:
    case 82: return "Rain showers";
    case 85:
    case 86: return "Snow showers";
    case 95: return "Thunderstorm";
    case 96:
    case 99: return "Thunderstorm, hail";
    default: return "Unknown";
  }
}

weather::Icon weather::iconFor(int code, bool isDay) {
  switch (code) {
    case 0: return isDay ? kClearDay : kClearNight;
    case 1:
    case 2: return isDay ? kPartlyDay : kPartlyNight;
    case 45:
    case 48: return kFog;
    case 51:
    case 53:
    case 55:
    case 56:
    case 57: return kDrizzle;
    case 61:
    case 63:
    case 65:
    case 66:
    case 67:
    case 80:
    case 81:
    case 82: return kRain;
    case 71:
    case 73:
    case 75:
    case 77:
    case 85:
    case 86: return kSnow;
    case 95:
    case 96:
    case 99: return kStorm;
    default: return kCloud;
  }
}

void weather::windDirText(int deg, char out[3]) { geo::compassPoint(static_cast<float>(deg), out); }

float weather::toFahrenheit(float c) { return c * 9.0f / 5.0f + 32.0f; }

float weather::toMph(float kmh) { return kmh * 0.621371f; }

float weather::toInches(float mm) { return mm / 25.4f; }
