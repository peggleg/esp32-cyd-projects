#include "places.h"

#include <cmath>
#include <cstring>

#include "geo.h"

namespace {

constexpr int kPlaceSection = 5;  // see tools/mapgen/build_map_data.py section order
constexpr float kQ = 0.0001f;     // place coordinates are degrees * 10000

uint16_t rd16(const uint8_t* p) { return static_cast<uint16_t>(p[0] | (static_cast<uint16_t>(p[1]) << 8)); }

uint32_t rd32(const uint8_t* p) {
  return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) |
         (static_cast<uint32_t>(p[2]) << 16) | (static_cast<uint32_t>(p[3]) << 24);
}

}  // namespace

const char* nearestPlaceName(const uint8_t* blob, size_t size, float lat, float lon, float maxKm,
                             float* outDistKm) {
  if (outDistKm) *outDistKm = -1.0f;
  if (!blob || size < 72 || maxKm <= 0.0f) return nullptr;
  const uint32_t count = rd32(blob + 8 + 8 * kPlaceSection);
  const uint32_t offset = rd32(blob + 12 + 8 * kPlaceSection);
  if (offset > size || count > (size - offset) / 16) return nullptr;
  const uint8_t* namesBase = blob + offset + count * 16;
  const uint8_t* const end = blob + size;
  if (namesBase > end) return nullptr;

  // Cheap degree gates before doing haversine on the candidates.
  const float latGate = maxKm / 110.0f + 0.02f;
  const float kx = 111.320f * cosf(lat * 0.0174532925f);
  const float lonGate = maxKm / (kx > 1.0f ? kx : 1.0f) + 0.02f;

  const char* best = nullptr;
  float bestKm = maxKm;
  for (uint32_t i = 0; i < count; ++i) {
    const uint8_t* e = blob + offset + i * 16;
    const float plat = static_cast<float>(static_cast<int32_t>(rd32(e))) * kQ;
    const float plon = static_cast<float>(static_cast<int32_t>(rd32(e + 4))) * kQ;
    if (fabsf(plat - lat) > latGate || fabsf(plon - lon) > lonGate) continue;
    (void)rd16(e + 12);  // population (unused here; map labels use it)
    const float d = geo::distanceKm(lat, lon, plat, plon);
    if (d > bestKm) continue;
    const uint32_t nameOff = rd32(e + 8);
    const uint8_t* name = namesBase + nameOff;
    if (name >= end || !*name) continue;
    best = reinterpret_cast<const char*>(name);
    bestKm = d;
  }
  if (best && outDistKm) *outDistKm = bestKm;
  return best;
}
