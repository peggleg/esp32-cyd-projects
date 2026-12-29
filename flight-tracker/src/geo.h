// Pure geometry helpers shared by firmware and host tests.
#pragma once

namespace geo {

constexpr float kEarthRadiusKm = 6371.0088f;

struct Point {
  float x;
  float y;
};

float distanceKm(float lat1, float lon1, float lat2, float lon2);
float bearingDeg(float lat1, float lon1, float lat2, float lon2);

// North-up equirectangular projection: pixel offset from the screen centre so
// that rangeKm reaches radiusPx. Accurate enough for a 50 km scope.
Point projectKm(float lat, float lon, float homeLat, float homeLon, float rangeKm, float radiusPx);

// 8-point compass abbreviation ("N", "NE", ...). out must hold 3 chars.
void compassPoint(float bearingDeg, char out[3]);

// Rejects out-of-range and unset (0, 0) coordinates.
bool validLocation(float lat, float lon);

}  // namespace geo
