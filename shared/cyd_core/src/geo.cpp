#include "geo.h"

#include <cmath>
#include <cstring>

namespace geo {

namespace {
constexpr float kDegToRad = 0.017453292519943295f;
}

float distanceKm(float lat1, float lon1, float lat2, float lon2) {
  const float p1 = lat1 * kDegToRad;
  const float p2 = lat2 * kDegToRad;
  const float dp = (lat2 - lat1) * kDegToRad;
  const float dl = (lon2 - lon1) * kDegToRad;
  const float a = sinf(dp / 2) * sinf(dp / 2) + cosf(p1) * cosf(p2) * sinf(dl / 2) * sinf(dl / 2);
  return 2.0f * kEarthRadiusKm * atan2f(sqrtf(a), sqrtf(1.0f - a));
}

float bearingDeg(float lat1, float lon1, float lat2, float lon2) {
  const float p1 = lat1 * kDegToRad;
  const float p2 = lat2 * kDegToRad;
  const float dl = (lon2 - lon1) * kDegToRad;
  const float y = sinf(dl) * cosf(p2);
  const float x = cosf(p1) * sinf(p2) - sinf(p1) * cosf(p2) * cosf(dl);
  float b = atan2f(y, x) / kDegToRad;
  if (b < 0.0f) b += 360.0f;
  return b;
}

Point projectKm(float lat, float lon, float homeLat, float homeLon, float rangeKm, float radiusPx) {
  const float kmPerDegLat = 110.574f;
  const float kmPerDegLon = 111.320f * cosf(homeLat * kDegToRad);
  const float scale = radiusPx / rangeKm;
  Point p;
  p.x = (lon - homeLon) * kmPerDegLon * scale;
  p.y = -(lat - homeLat) * kmPerDegLat * scale;
  return p;
}

void compassPoint(float bearingDeg, char out[3]) {
  static const char* const names[8] = {"N", "NE", "E", "SE", "S", "SW", "W", "NW"};
  float b = fmodf(bearingDeg, 360.0f);
  if (b < 0.0f) b += 360.0f;
  const int i = static_cast<int>(floorf((b + 22.5f) / 45.0f)) % 8;
  std::strcpy(out, names[i]);
}

bool validLocation(float lat, float lon) {
  if (!(lat >= -90.0f && lat <= 90.0f)) return false;
  if (!(lon >= -180.0f && lon <= 180.0f)) return false;
  if (fabsf(lat) < 1e-6f && fabsf(lon) < 1e-6f) return false;
  return true;
}

}  // namespace geo
