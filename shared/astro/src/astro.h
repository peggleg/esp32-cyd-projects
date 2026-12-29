// Sun and moon position, rise/set and twilight helpers. Pure maths, host-testable.
#pragma once

#include <ctime>

namespace astro {

struct SkyPos {
  float azimuthDeg = 0.0f;   // 0 = north, 90 = east
  float elevationDeg = -90.0f;
};

// Apparent solar position for a UTC time and observer location.
SkyPos sunPosition(time_t utc, float lat, float lon);
float sunElevation(time_t utc, float lat, float lon);

// Topocentric moon position (low-precision lunar theory, good to ~0.1-0.3 deg).
SkyPos moonPosition(time_t utc, float lat, float lon);
float moonIllumination(time_t utc);  // 0 = new, 1 = full
float moonAgeDays(time_t utc);       // 0..29.53
const char* moonPhaseName(time_t utc);

struct Window {
  bool valid = false;
  time_t start = 0;
  time_t end = 0;
  float seconds() const { return valid ? static_cast<float>(end - start) : 0.0f; }
};

// Sunrise and sunset (upper limb, -0.833 deg) within [localMidnightUtc, +24h).
bool sunRiseSet(time_t localMidnightUtc, float lat, float lon, time_t& rise, time_t& set);

// Longest stretch of astronomical darkness (sun below thresholdDeg, default -18) within
// the 24 hours starting at local noon.
Window darknessWindow(time_t localNoonUtc, float lat, float lon, float thresholdDeg = -18.0f);

// Moonrise and moonset within [localMidnightUtc, +24h).
bool moonRiseSet(time_t localMidnightUtc, float lat, float lon, time_t& rise, time_t& set);

}  // namespace astro
