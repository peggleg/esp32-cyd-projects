// Aurora & Space Weather: NOAA SWPC Kp parsing and viewing-outlook heuristics.
#pragma once

#include <cstddef>
#include <ctime>

struct KpPoint {
  time_t t = 0;
  float kp = 0.0f;
  bool observed = false;
};

struct KpData {
  KpPoint pts[32];
  int count = 0;
  float currentKp = 0.0f;
  time_t currentTime = 0;
  float next24MaxKp = 0.0f;
  time_t next24MaxTime = 0;
};

// Parses "YYYY-MM-DDTHH:MM:SS" (optional trailing Z) as UTC.
time_t parseIsoUtc(const char* s);

// Parses the NOAA SWPC planetary K-index forecast JSON (observed + predicted rows).
bool parseKpForecast(const char* json, size_t len, time_t now, KpData& out);

// Extracts a numeric or string field from a single-element summary JSON object,
// e.g. proton_speed from SWPC summary or current_class from xray-flares-latest.
float parseSummaryValue(const char* json, size_t len, const char* key);
bool parseSummaryString(const char* json, size_t len, const char* key, char* out, size_t outLen);

// Dipole geomagnetic latitude (degrees, negative south) from geographic coordinates.
float geomagneticLatitude(float lat, float lon);

enum class AuroraOutlook { Unlikely, Horizon, Overhead };
AuroraOutlook outlookFor(float geomagLatDeg, float kp);
const char* outlookName(AuroraOutlook outlook);

// NOAA G-scale badge ("G0".."G5") and plain description for a Kp value.
const char* gScaleFor(float kp);
const char* kpDescription(float kp);
