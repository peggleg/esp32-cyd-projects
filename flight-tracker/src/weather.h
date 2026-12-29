// Weather data model, Open-Meteo URL, JSON parsing and display helpers. Pure logic
// (host-tested); the HTTPS fetch lives in weather_http.cpp.
#pragma once

#include <cstddef>
#include <cstdint>

namespace weather {

enum Icon : uint8_t {
  kClearDay,
  kClearNight,
  kPartlyDay,
  kPartlyNight,
  kCloud,
  kFog,
  kDrizzle,
  kRain,
  kSnow,
  kStorm,
};

constexpr int kMaxHours = 3;

struct Data {
  bool valid = false;
  float tempC = 0.0f;
  float feelsC = 0.0f;
  float minC = 0.0f;
  float maxC = 0.0f;
  float windKmh = 0.0f;
  int windDirDeg = 0;
  float humidity = 0.0f;  // %
  float rainMm = 0.0f;    // current precipitation, mm
  float rainProb = 0.0f;  // highest precipitation probability in the next hours, %
  int code = 0;           // WMO weather code
  bool isDay = true;
  uint8_t updatedH = 0;  // local observation time
  uint8_t updatedM = 0;
  uint8_t sunriseH = 0, sunriseM = 0;
  uint8_t sunsetH = 0, sunsetM = 0;
  uint8_t hours = 0;  // number of forecast entries filled (0..kMaxHours)
  uint8_t hour[kMaxHours] = {0};
  float hourTempC[kMaxHours] = {0.0f};
  int hourCode[kMaxHours] = {0};
  bool hourIsDay[kMaxHours] = {true};
};

// Open-Meteo forecast URL (metric units; the UI converts for display).
void buildUrl(char* out, size_t len, float lat, float lon);

// Parses an Open-Meteo forecast response into `out` (metric values). False on bad input.
bool parse(const char* json, size_t len, Data& out);

const char* conditionText(int code);
Icon iconFor(int code, bool isDay);
void windDirText(int deg, char out[3]);

// Unit conversions for the independent weather unit settings.
float toFahrenheit(float c);
float toMph(float kmh);
float toInches(float mm);

// ESP32 HTTPS fetch (weather_http.cpp). Fills `out` on success.
bool fetch(float lat, float lon, Data& out);

}  // namespace weather
